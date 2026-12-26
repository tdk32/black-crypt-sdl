#include "core/show.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "formats/ehb.h"
#include "formats/graphics.h"

namespace bc {
namespace {
constexpr std::size_t kRow = 40, kPlane = 8000;
constexpr std::size_t kMemory = 0x1D000;

// Farbanteile um eins auf das Ziel zu, wie im Original ohne auf die Richtung zu achten
void approach(std::array<std::uint16_t, 32>& colors, std::span<const std::uint16_t, 32> want, bool falling) {
    for (std::size_t i = 0; i < colors.size(); ++i)
        for (const unsigned part : {0xF00u, 0xF0u, 0xFu}) {
            if ((colors[i] & part) == (want[i] & part)) continue;
            const unsigned one = part & 0x111u;
            colors[i] = static_cast<std::uint16_t>(falling ? colors[i] - one : colors[i] + one);
        }
}
}  // namespace

Show::Show(GameProgram program, std::vector<std::uint8_t> pictures, ShowHost& host)
    : program_(std::move(program)), memory_(kMemory), host_(host), pictures_(std::move(pictures)) {}

std::uint16_t Show::word(std::size_t at) const {
    return static_cast<std::uint16_t>(program_.code.at(at) << 8 | program_.code.at(at + 1));
}

void Show::frame() {
    input_ = host_.frame(*this);
    if (!playing_) return;
    constexpr int kRate = 50;
    for (timer_ += Music::kTimerClock; timer_ >= kRate * music_->timer(); timer_ -= kRate * music_->timer()) {
        music_tick();
        music_->tick(paula_), music_->start(paula_);  // zaehlt nur Bilder; den Abstand hoert man beim ShowHost
    }
}

std::span<std::uint8_t> Show::part(std::size_t from, std::size_t count) {
    if (from > memory_.size() || count > memory_.size() - from) throw std::out_of_range("Bild ist zu gross");
    return std::span(memory_).subspan(from, count);
}

void Show::read(std::size_t to, std::size_t count) {
    if (count > pictures_.size() - position_) throw std::runtime_error("Bilddatei ist zu kurz");
    std::ranges::copy(std::span(pictures_).subspan(position_, count), part(to, count).begin());
    position_ += count;
}

void Show::unpack(std::size_t to, std::size_t count) {
    if (count > pictures_.size() - position_) throw std::runtime_error("Bilddatei ist zu kurz");
    std::size_t used = 0;
    const auto out = unpack_rle(std::span<const std::uint8_t>(pictures_).subspan(position_, count), used);
    std::ranges::copy(out, part(to, out.size()).begin());
    position_ += count;
}

void Show::copy(std::size_t from, std::size_t to, std::size_t count) {
    std::ranges::copy(part(from, count), part(to, count).begin());
}

void Show::clear(std::size_t from, std::size_t count) { std::ranges::fill(part(from, count), std::uint8_t{0}); }

void Show::show_colors(std::size_t palette) {
    for (std::size_t i = 0; i < colors_.size(); ++i) colors_[i] = word(palette + 2 * i);
}

void Show::fade_in(std::size_t palette, bool falling) {
    std::array<std::uint16_t, 32> want{};
    for (std::size_t i = 0; i < want.size(); ++i) want[i] = word(palette + 2 * i);
    for (int step = 0; step < 16; ++step) {
        frames(2);
        approach(shade_, want, falling);
        colors_ = shade_;
    }
    visible_ = true;
}

void Show::fade_out() {
    for (int step = 0; step < 16; ++step) {
        frames(2);
        approach(shade_, std::array<std::uint16_t, 32>{}, true);
        colors_ = shade_;
    }
    visible_ = false;
}

void Show::play(std::size_t module) {
    Music next(std::span<const std::uint8_t>(program_.variables).subspan(module));
    if (music_) next.follow(*music_);
    music_ = std::move(next);
    playing_ = true;
    paula_ = {};
    music_->begin(paula_);
    host_.play(*music_);
    timer_ = 0;
}

void Show::fade_music() {
    host_.fade_music();
    for (int i = 0; i < 106; ++i) {
        frame();
        if (playing_) music_->fade(paula_);
    }
}

void Show::stop_music() {
    host_.stop_music();
    playing_ = false;
    for (std::size_t c = 0; c < 4; ++c) paula_.stop(c);
}

void Show::weave(const Weave& w) {
    const std::uint8_t patterns[2]{static_cast<std::uint8_t>(w.pattern >> 8), static_cast<std::uint8_t>(w.pattern)};
    for (std::size_t p = 0; p < 6; ++p)
        for (std::size_t y = 0; y < w.rows; ++y)
            for (std::size_t x = 0; x < w.bytes; ++x) {
                const std::uint8_t mask = patterns[x % 2];
                std::uint8_t& out = memory_.at(p * kPlane + w.to + 4 * kRow * y + x);
                out = static_cast<std::uint8_t>((memory_.at(w.from + p * w.plane + 4 * w.bytes * y + x) & mask) | (out & ~mask));
            }
}

std::vector<std::uint32_t> Show::to_argb() const {
    const EhbPalette palette = make_ehb_palette(colors_);
    std::vector<std::uint32_t> out;
    for (const std::uint8_t pixel : decode_planar(screen(), kWidth, kHeight, 6)) out.push_back(palette[pixel]);
    return out;
}

// ---- Intro ----

void Intro::music_tick() {
    if (input_.left) stop_ = true;
    if (left_ > 0) --left_;
}

void Intro::wait() {
    while (left_ > 0 && !stop_) frame();
}

void Intro::wait_click() {
    while (!stop_) frame();
}

void Intro::run() {
    constexpr std::size_t kMusic = 4;
    play(kMusic);
    pictures();
    if (visible_) fade_out();
    fade_music();
    stop_music();
}

void Intro::pictures() {
    constexpr std::size_t kRavenColors = 0x242, kTitleColors = 0x262, kStoryColors = 0x2A2;
    read(kBack, 4 * kPlane);  // die Schrift "Raven" hat nur vier Ebenen
    copy(kBack, 0, 4 * kPlane);
    fade_in(kRavenColors);
    left_ = 500;
    if (stop_) return;
    read(kBack, kScreen);
    wait();
    if (stop_) return;
    fade_out();
    copy(kBack, 0, kScreen);
    fade_in(kTitleColors);
    if (stop_) return;
    left_ = 165;
    read(kBack, 6 * 44 * kRow);
    wait();
    if (stop_) return;
    logo();
    read(kBack, kScreen);
    wait_click();
    fade_out();
    copy(kBack, 0, kScreen);
    fade_in(kStoryColors);
    stop_ = false;
    wait_click();
}

void Intro::logo() {
    constexpr std::size_t kPlaces = 0x6BA, kPatterns = 0x6FA;
    for (std::size_t i = 0; i < 16; ++i) {
        frames(2);
        weave({kBack + word(kPlaces + 4 * i + 2), word(kPlaces + 4 * i), kRow, 11, 44 * kRow, word(kPatterns + 2 * i)});
    }
}

// ---- Abspann ----

namespace {
constexpr std::size_t kFontAt = 0x1A5E0, kTextAt = 0x11940, kBlankAt = 0x17700, kNextAt = 0xBB80;
constexpr std::size_t kTextTop = 135, kTextRows = 55, kTextBytes = 32;  // Feld mit dem getippten Text
}  // namespace

void Ending::tick() {
    if (input_.left || input_.right) clicked_ = true;
    if (left_ > 0) --left_;
}

void Ending::wait_click(int tenths) {
    left_ = 5 * tenths;
    while (left_ > 0 && !clicked_) next();
}

void Ending::wait(int tenths) {
    left_ = 5 * tenths;
    while (left_ > 0) next();
}

void Ending::wait_accent() {
    while (accent() != 0xF) next();
}

void Ending::blend(std::size_t from) {
    constexpr std::size_t kPlaces = 0xFEC, kPatterns = 0x102C, kSizes = 0x104C, kBytes = 20, kPictureRows = 99;
    for (std::size_t i = 0; i < 16; ++i) {
        // Das Original wartet nur, bis der Strahl unter dem Bild ist; drei Schritte passen in diese Zeit (gerechnet)
        if (i % 3 == 0) next();
        weave({from + word(kPlaces + 4 * i + 2), word(kPlaces + 4 * i), kBytes, static_cast<std::size_t>(word(kSizes + 2 * i) >> 6),
               kPictureRows * kBytes, word(kPatterns + 2 * i)});
    }
}

void Ending::type(std::size_t at) {
    while (program_.code.at(at) < 0x80) {
        std::size_t to = program_.code[at] + program_.code.at(at + 1) * kRow;
        for (at += 2; program_.code.at(at) != 0; ++at, ++to) {
            const std::size_t letter = kFontAt + (program_.code[at] - 0x20u) * 48;
            for (std::size_t p = 0; p < 6; ++p)
                for (std::size_t y = 0; y < 8; ++y) memory_.at(p * kPlane + to + y * kRow) = memory_.at(letter + 8 * p + y);
            for (int i = 0; i < 3; ++i) next();
        }
        ++at;
    }
}

void Ending::scene(std::size_t text) {
    blend(kNextAt);
    type(text);
    for (std::size_t p = 0; p < 6; ++p)
        for (std::size_t y = 0; y < kTextRows; ++y)
            copy(p * kPlane + (kTextTop + y) * kRow + 4, kTextAt + (p * kTextRows + y) * kTextBytes, kTextBytes);
}

void Ending::leave() {
    constexpr std::size_t kLines = 0x109A;
    blend(kBlankAt);
    for (std::size_t at = kLines;; at += 2) {
        next();
        const std::size_t top = word(at);
        if (top == 0) return;
        for (std::size_t p = 0; p < 6; ++p)
            for (std::size_t y = top; y < kTextTop + kTextRows; ++y)
                copy(kTextAt + (p * kTextRows + y - top) * kTextBytes, p * kPlane + y * kRow + 4, kTextBytes);
    }
}

void Ending::page(std::size_t palette, std::size_t text, std::size_t next_picture) {
    show_colors(palette);
    scene(text);
    unpack(kNextAt, next_picture);
    clicked_ = false;
    wait_click(120);
    leave();
}

void Ending::flash() {
    constexpr std::size_t kNormal = 0x508, kBright = 0x548;
    show_colors(kBright);
    wait(2);
    show_colors(kNormal);
    wait(5);
}

void Ending::epilogue_at(int y) {
    constexpr int kRows = 153, kBottom = 200;
    constexpr std::size_t kBytes = 30, kShift = 5, kTo = 4 * kPlane + 4;
    const int skip = std::max(-y, 0), top = std::max(y, 0), rows = std::min(kRows - skip, kBottom - top);
    unsigned before = 0;  // die Verschiebung laeuft ueber die Zeilenenden weiter
    for (int j = 0; j < rows; ++j)
        for (std::size_t x = 0; x < kBytes; ++x) {
            const unsigned one = memory_.at(kNextAt + static_cast<std::size_t>(skip + j) * kBytes + x);
            memory_.at(kTo + static_cast<std::size_t>(top + j) * kRow + x) = static_cast<std::uint8_t>((before << 8 | one) >> kShift);
            before = one;
        }
}

void Ending::epilogue() {
    clicked_ = false;
    for (int y = 199; y != -153 && !clicked_; --y) {
        for (int i = 0; i < 6; ++i) next();
        epilogue_at(y);
    }
    while (!clicked_) next();
}

void Ending::run() {
    // Musik: Reise, Schlusstext, Truemmer
    constexpr std::size_t kJourney = 4, kEpilogue = 0x6280, kFinale = 0x1A1A0;
    unpack(0, 0x4EB0);
    fade_in(0x388);
    play(kJourney);
    unpack(kNextAt, 0x5067);
    clicked_ = false;
    wait_click(200);
    fade_out();
    copy(kNextAt, 0, kScreen);
    clear(kBlankAt, 21840);
    read(kFontAt, 0xB10);
    unpack(kNextAt, 0x2500);
    fade_in(0x3C8);
    page(0x3C8, 0x5C8, 0x2A6B);
    page(0x3C8, 0x64A, 0x26E5);
    page(0x3C8, 0x6BB, 0x279C);
    page(0x448, 0x708, 0x1AD2);
    page(0x448, 0x723, 0x2074);
    page(0x4C8, 0x743, 0x1D80);
    page(0x448, 0x75E, 0x2688);
    page(0x408, 0x77B, 0x266E);
    page(0x488, 0x809, 0x267D);
    show_colors(0x488);
    scene(0x853);
    clicked_ = false;
    wait_click(120);
    leave();
    fade_out();
    fade_music();
    stop_music();

    clear(0, kScreen);
    unpack(0, 0x6754);
    read(kNextAt, 0x678C);
    play(kFinale);
    fade_in(0x508);
    wait_accent();
    flash();
    wait_accent();
    flash();
    wait_accent();
    // +0xEB4: weiss, dann das letzte Bild
    shade_.fill(0xFFF);
    colors_ = shade_;
    std::size_t used = 0;
    const auto last = unpack_rle(std::span<const std::uint8_t>(memory_).subspan(kNextAt), used);
    std::ranges::copy(last, part(0, last.size()).begin());
    clear(4 * kPlane, kPlane);
    fade_in(0x588, true);
    wait_accent();
    stop_music();
    wait(5);
    play(kEpilogue);
    unpack(kNextAt, 0xA81);
    epilogue();
    fade_out();
    fade_music();
    stop_music();
}

}  // namespace bc
