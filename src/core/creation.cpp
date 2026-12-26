#include "core/creation.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "core/mapstore.h"
#include "formats/ehb.h"

namespace bc {
namespace {
// Offsets im Code S1
constexpr std::size_t kColors = 0x416C, kPictures = 0x3602, kPictureSize = 28, kCycle = 0x28B0, kCycleAtNewPlace = 0x28CA,
    kBlink = 0x27AC, kCursorLines = 0x2818, kErrors = 0x1FCB;
// Offsets im Datenteil S2
constexpr std::size_t kAreas = 0x0, kLetters = 0xD2, kStatPlaces = 0x106, kArrows = 0x11E, kPersons = 0x146, kPersonSize = 0x26,
    kItems = 0x1DE, kItemSize = 20, kSpellPages = 0x382, kSpellPagesSize = 90, kHealth = 0x3DC;
// im Datensatz einer Figur: Name, dann Woerter
constexpr std::size_t kStats = 0xE, kFree = 0x18, kLowest = 0x1A, kPortrait = 0x24;
// Offsets in bcdfo
constexpr std::size_t kPortraitMask = 0, kPortraits = 0x60, kPortraitSize = 0x240, kFontMask = 0xA148, kFont = 0xA320;
constexpr int kLetterCount = 59;

constexpr int kStep = 49;  // Abstand der Figuren
constexpr int kNameLength = 12, kFreePoints = 5, kHighest = 20;
constexpr std::uint16_t kDark = 0x20;

std::uint16_t word(std::span<const std::uint8_t> data, std::size_t at) {
    if (at + 2 > data.size()) throw std::out_of_range("bcdfp: Tabelle zu kurz");
    return static_cast<std::uint16_t>(data[at] << 8 | data[at + 1]);
}
std::uint32_t long_word(std::span<const std::uint8_t> data, std::size_t at) { return static_cast<std::uint32_t>(word(data, at)) << 16 | word(data, at + 2); }
}  // namespace

Creation::Creation(GameProgram bcdfp, std::vector<std::uint8_t> bcdfo, CreationHost& host)
    : code_(std::move(bcdfp.code)), data_(std::move(bcdfp.variables)), pictures_(std::move(bcdfo)), host_(host), cycle_(kCycle) {
    cursor_.colors.fill(kDark);
    if (data_.size() < kHealth + 2 * 21 || pictures_.size() < kFont + kLetterCount * 48) throw std::runtime_error("bcdfp oder bcdfo ist unvollstaendig");
}

std::uint16_t Creation::u16(std::size_t at) const { return word(data_, at); }
void Creation::set16(std::size_t at, std::uint16_t value) {
    data_.at(at) = static_cast<std::uint8_t>(value >> 8);
    data_.at(at + 1) = static_cast<std::uint8_t>(value);
}
std::size_t Creation::person(int k) const { return kPersons + static_cast<std::size_t>(k) * kPersonSize; }
std::uint16_t Creation::stat(int k, int number) const { return u16(person(k) + kStats + 2 * static_cast<std::size_t>(number)); }
std::string Creation::name(int k) const {
    std::string out;
    for (std::size_t at = person(k); data_[at] != 0; ++at) out += static_cast<char>(data_[at]);
    return out;
}

// ---- Zeichnen ----

void Creation::picture(int number, int x, int y) {
    const std::size_t at = kPictures + static_cast<std::size_t>(number) * kPictureSize;
    const std::size_t from = long_word(code_, at + 2), size = long_word(code_, at + 6), extra = long_word(code_, at + 10);
    const int width = word(code_, at + 24), height = word(code_, at + 26);
    const auto row = static_cast<std::size_t>(width / 8);
    const bool shared = (code_.at(at + 22) & 2) != 0;  // eine Maske fuer mehrere Bilder
    const std::size_t mask = shared ? extra : from, image = shared ? from : from + size;
    const std::span<const std::uint8_t> all(pictures_);
    if (mask >= all.size() || image >= all.size()) throw std::out_of_range("bcdfo: Bild fehlt");
    page().stencil(all.subspan(image), row, all.subspan(mask), row, x, y, width, height);
}

void Creation::portrait(int number, int x, int y) {
    const std::span<const std::uint8_t> all(pictures_);
    page().stencil(all.subspan(kPortraits + static_cast<std::size_t>(number) * kPortraitSize), 4, all.subspan(kPortraitMask), 4, x, y, 32, 24);
}

void Creation::text(const std::string& line, int x, int y) {
    const std::span<const std::uint8_t> all(pictures_);
    for (const char c : line) {
        const std::size_t letter = static_cast<unsigned char>(c) - 0x20u;
        if (letter < kLetterCount) page().stencil(all.subspan(kFont + letter * 48), 1, all.subspan(kFontMask + letter * 8), 1, x, y, 8, 8);
        x += 8;
    }
}

void Creation::draw_gallery(int k) {
    for (int i = 0; i < 9; ++i) {
        const std::size_t at = kAreas + static_cast<std::size_t>(i) * 14;
        portrait(9 * k + i, u16(at), u16(at + 2));
    }
}

void Creation::draw_portrait(int k) { portrait(u16(person(k) + kPortrait), 0x96, kStep * k + 12); }

void Creation::draw_name(int k, bool cursor) {
    const std::string line = name(k);
    const int length = static_cast<int>(line.size()), x = 0xC6 + 4 * (kNameLength - length), y = kStep * k + 0x29;
    page().fill(0xC4, y, 0x68, 8, 0x28);
    text(line, x, y);
    if (cursor) page().fill(x + 8 * length + 1, y, 3, 7, Cursor::kColor);
}

void Creation::draw_stat(int k, int number) {
    constexpr int kEmpty = 12, kDigits = 13;
    const std::size_t place = kStatPlaces + 4 * static_cast<std::size_t>(number);
    const int x = u16(place) + 0x80, y = kStep * k + u16(place + 2) + 5, value = stat(k, number);
    if (value / 10 != 0) {
        picture(kDigits + value / 10, x, y);
        picture(kDigits + value % 10, x + 8, y);
    } else {
        picture(kEmpty, x, y);
        picture(kEmpty, x + 8, y);
        picture(kDigits + value % 10, x + 4, y);
    }
}

void Creation::draw_all() {
    constexpr int kSelected = 0x13;
    page().clear();
    picture(0, 0, 0x5A);
    for (const int y : {5, 0x36, 0x67, 0x98}) picture(1, 0x80, y);
    picture(2, 0, 0);
    picture(8, 0, 0x41);
    page().fill(0x95, 11, 33, 26, kSelected);
    for (int k = 0; k < 4; ++k) {
        draw_name(k, k == 0);
        draw_portrait(k);
        picture(4 + k, 0x96, kStep * k + 0x26);
        for (int i = 0; i <= kFreePoints; ++i) draw_stat(k, i);
    }
    draw_gallery(person_);
}

// ---- Bildwechsel ----

void Creation::blink(bool bright) {
    bright_ = bright;
    for (std::size_t i = 0; i < Cursor::kLines; ++i) cursor_.colors[i] = bright ? word(code_, kBlink + 2 * i) : kDark;
}

void Creation::vblank() {
    const CreationHost::Input in = host_.frame(*this);
    odd_ = !odd_;
    ++frames_;
    if (std::exchange(flipping_, false)) {
        shown_ = 1 - shown_;
        ++flips_;
        if (place_ >= 0) {
            cursor_.line = word(code_, kCursorLines + 2 * static_cast<std::size_t>(place_)) - 0x28;
            cursor_.placed = true;
            place_ = -1;
            cycle_ = kCycleAtNewPlace;
        }
    }
    if (cursor_.on) {
        if (--blink_left_ == 0) {
            blink(!bright_);
            blink_left_ = bright_ ? 26 : 15;
        }
        if (frames_ % 3 == 0) {
            if (word(code_, cycle_) == 0) cycle_ = kCycle;
            colors_[Cursor::kColor] = word(code_, cycle_);
            cycle_ += 2;
        }
    }
    const bool left = std::exchange(was_left_, in.left);
    if (listening_ && in.left && !left) {
        for (std::size_t at = kAreas;; at += 14) {
            const int x = u16(at), y = u16(at + 2);
            if (in.x >= x && in.y >= y && in.x < x + u16(at + 4) && in.y < y + u16(at + 6)) {
                events_.push_back({false, data_.at(at + 8), in.x, in.y});
                break;
            }
            if (long_word(data_, at + 10) == 0) break;
        }
    }
    if (in.key == CreationHost::kNoKey) return;
    const int code = in.key & 0x7F;
    const bool down = (in.key & 0x80) == 0;
    if (code >= 0x60 && code <= 0x67) {
        const auto bit = static_cast<std::uint8_t>(1 << (code - 0x60));
        shift_ = static_cast<std::uint8_t>(down ? shift_ | bit : shift_ & ~bit);
    } else if (down && listening_) {
        events_.push_back({true, code, in.x, in.y});
    }
}

void Creation::flip() {
    flipping_ = true;
    vblank();
}

void Creation::fade(bool rising) {
    for (int step = 0; step < 16; ++step) {
        do vblank(); while (!odd_);
        for (std::size_t i = 0; i < colors_.size(); ++i) {
            const unsigned want = rising ? word(code_, kColors + 2 * i) : 0u;
            for (const unsigned part : {0xF00u, 0xF0u, 0xFu}) {
                if ((colors_[i] & part) == (want & part)) continue;
                const unsigned one = part & 0x111u;
                colors_[i] = static_cast<std::uint16_t>(rising ? colors_[i] + one : colors_[i] - one);
            }
        }
    }
}

std::vector<std::uint32_t> Creation::to_argb(int mouse_x, int mouse_y, std::span<const std::uint8_t> arrow) const {
    const EhbPalette palette = make_ehb_palette(colors_);
    const std::vector<std::uint8_t> pixels = shown().all_pixels();
    std::vector<std::uint32_t> out(pixels.size());
    auto lines = colors_;
    for (std::size_t y = 0; y < kHeight; ++y) {
        const int line = static_cast<int>(y) - cursor_.line;
        // Nach der letzten der sieben Zeilen bleibt ihre Farbe bis zum unteren Rand
        if (cursor_.on && line >= 0) lines[Cursor::kColor] = cursor_.colors[static_cast<std::size_t>(std::min(line, Cursor::kLines - 1))];
        const EhbPalette here = cursor_.on ? make_ehb_palette(lines) : palette;
        for (std::size_t x = 0; x < kWidth; ++x) {
            const std::size_t at = y * kWidth + x;
            const std::ptrdiff_t dx = static_cast<std::ptrdiff_t>(x) - mouse_x, dy = static_cast<std::ptrdiff_t>(y) - mouse_y;
            const std::uint8_t point = dx >= 0 && dx < 16 && dy >= 0 && dy < static_cast<std::ptrdiff_t>(arrow.size() / 16)
                                           ? arrow[static_cast<std::size_t>(dy * 16 + dx)] : std::uint8_t{0};
            out[at] = here.at(point != 0 ? point : pixels[at]);
        }
    }
    return out;
}

// ---- Bedienung ----

void Creation::run() {
    draw_all();
    flip();
    copy();
    listening_ = true;
    fade(true);
    cursor_.on = true;
    place_ = 0;
    flip();
    events_.clear();
    waiting_ = true;
    constexpr int kDone = 15;
    for (;;) {
        while (events_.empty()) vblank();
        const Event e = events_.front();
        events_.pop_front();
        if (e.key) press(e.code);
        else if (e.code == kDone) break;
        else click(e);
    }
    waiting_ = false;
    draw_name(person_, false);
    flip();
    draw_name(person_, false);
    cursor_.on = false;
    fade(false);
}

void Creation::click(const Event& e) {
    if (e.code < 10) {
        set16(person(person_) + kPortrait, static_cast<std::uint16_t>(9 * person_ + e.code - 1));
        draw_portrait(person_);
        flip();
        draw_portrait(person_);
    } else if (e.code < 14) {
        if (e.code - 10 != person_) choose_person(e.code - 10);
        const int x = e.x - 0x80, y = e.y - kStep * person_ - 5;
        for (int i = 0; i < 10; ++i) {  // +0x1908: je Eigenschaft ein Pfeil hinunter und einer hinauf
            const std::size_t at = kArrows + 4 * static_cast<std::size_t>(i);
            if (x < u16(at) || y < u16(at + 2) || x > u16(at) + 13 || y > u16(at + 2) + 9) continue;
            change_stat(i / 2, i % 2 == 0 ? -1 : 1);
            break;
        }
        show();
    } else {
        choose_person((person_ + 1) & 3);
        show();
    }
}

void Creation::press(int code) {
    constexpr int kSpace = 0x40, kBackspace = 0x41, kReturn = 0x44, kDelete = 0x46, kUp = 0x4C, kDown = 0x4D;
    const std::string old = name(person_);
    if (code < kSpace) {
        for (std::size_t i = 0; i < 26; ++i)
            if (u16(kLetters + 2 * i) == code && old.size() != kNameLength) return rename(old + static_cast<char>('A' + i));
    } else if (code == kSpace) {
        if (!old.empty() && old.size() != kNameLength) rename(old + ' ');
    } else if (code == kBackspace || code == kDelete) {
        if (!old.empty()) rename((shift_ & 3) != 0 ? std::string() : old.substr(0, old.size() - 1));
    } else if (code == kReturn || code == kDown || code == kUp) {
        choose_person((person_ + (code == kUp ? 3 : 1)) & 3);
        show();
    }
}

void Creation::rename(const std::string& name) {
    std::ranges::copy(name, data_.begin() + static_cast<std::ptrdiff_t>(person(person_)));
    data_[person(person_) + name.size()] = 0;
    draw_name(person_, true);
    blink_left_ = 0x26;
    blink(true);
    flip();
    draw_name(person_, true);
}

void Creation::change_stat(int number, int by) {
    const std::size_t value = person(person_) + kStats + 2 * static_cast<std::size_t>(number), left = person(person_) + kFree;
    if (by > 0 ? u16(value) == kHighest || u16(left) == 0 : u16(value) == u16(value - kStats + kLowest)) return;
    set16(value, static_cast<std::uint16_t>(u16(value) + by));
    set16(left, static_cast<std::uint16_t>(u16(left) - by));
    draw_stat(person_, number);
    draw_stat(person_, kFreePoints);
}

void Creation::choose_person(int k) {
    page().fill(0x95, kStep * person_ + 11, 33, 26, 0x10);
    draw_portrait(person_);
    draw_name(person_, false);
    person_ = k;
    draw_name(person_, true);
    page().fill(0x95, kStep * person_ + 11, 33, 26, 0x13);
    draw_portrait(person_);
    draw_gallery(person_);
    picture(8 + person_, 0, 0x41);
}

// ---- Dateien ----

std::string_view Creation::disk_write_protected() const {
    return std::string_view(reinterpret_cast<const char*>(code_.data()), code_.size()).substr(kErrors);
}

std::vector<std::uint8_t> Creation::characters(std::span<const std::uint8_t> bcdfs) const {
    std::vector<std::uint8_t> out(120);  // Wartezeiten der Zauber
    const auto put = [&](std::size_t at, std::size_t size) {
        const auto part = std::span(data_).subspan(at, size);
        out.insert(out.end(), part.begin(), part.end());
    };
    const auto put16 = [&](unsigned value) { out.push_back(static_cast<std::uint8_t>(value >> 8)), out.push_back(static_cast<std::uint8_t>(value)); };
    // +0x186: Inhalt eines Behaelters, Behaelter darin gleich hinterher
    const auto item_at = [](unsigned number) { return kItems + number * kItemSize; };
    const auto is_container = [&](unsigned number) { return data_[item_at(number) + 5] == 0x13 || data_[item_at(number) + 5] == 0x23; };
    const auto contents = [&](auto& self, unsigned number) -> void {
        for (unsigned one = u16(item_at(number) + 0xC); one != 0; one = u16(item_at(one) + 0x12)) {
            put(item_at(one), kItemSize);
            if (is_container(one)) self(self, one);
        }
    };

    put(kSpellPages, kSpellPagesSize);
    for (int k = 0; k < 4; ++k) {
        // +0x22A, +0x816: Datensatz. Je Figur fuenf Gegenstaende ab 5k + 1
        std::array<std::uint8_t, 0xA8> record{};
        const auto byte = [&](std::size_t at, unsigned value) { record.at(at) = static_cast<std::uint8_t>(value); };
        const auto number = [&](std::size_t at, unsigned value) { byte(at, value >> 8), byte(at + 1, value); };
        const auto first = static_cast<unsigned>(5 * k);
        number(0, static_cast<unsigned>(k));
        std::ranges::copy(name(k), record.begin() + 2);
        number(0x1A, first + 5), number(0x24, first + 2), number(0x2C, first + 1), number(0x3A, first + 3);
        byte(0x44, 0xFF);
        byte(0x46, k == 0 ? 0u : first - 5), byte(0x47, record[0x46]), byte(0x48, 1);
        for (std::size_t i = 0; i < 5; ++i) byte(0x49 + i, 0xFF);
        number(0x4E, 20), number(0x50, 20), number(0x52, 5000), number(0x54, 5000), number(0x56, 10000);
        byte(0x5E, 1);
        constexpr std::array kOrder{0, 2, 1, 4, 3};
        for (std::size_t i = 0; i < kOrder.size(); ++i) byte(0x64 + i, stat(k, kOrder[i])), byte(0x6E + i, stat(k, kOrder[i]));
        const unsigned health = u16(kHealth + 2 * record[0x68]) + 8u;
        byte(0x62, health), byte(0x63, health);
        unsigned weight = 0;
        for (unsigned i = first + 1; i <= first + 5; ++i) weight += u16(item_at(i) + 8);
        number(0xA4, weight >> 16), number(0xA6, weight);
        out.insert(out.end(), record.begin(), record.end());

        const auto picture = std::span(pictures_).subspan(kPortraits + u16(person(k) + kPortrait) * kPortraitSize, kPortraitSize);
        out.insert(out.end(), picture.begin(), picture.end());
        const auto items = [&](std::size_t from, std::size_t count, bool always) {
            for (std::size_t i = 0; i < count; ++i) {
                const unsigned one = word(record, from + 2 * i);
                if (one == 0) continue;
                put(item_at(one), kItemSize);
                if (always || is_container(one)) contents(contents, one);
            }
        };
        items(0x16, 18, false);
        items(0x3A, 5, true);
    }
    // Rest wie in re/notes/spielstand.md, Abschnitt CHARACTERS 3 bis 5
    for (const unsigned value : {0u, 0u, 0u, 8u, 21u, 0u, 0u, 0u, 1u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}) put16(value);
    for (int twice = 0; twice < 2; ++twice)
        for (unsigned k = 0; k < 4; ++k) put16(k);
    constexpr std::size_t kTable = 4 * kMapCount;
    if (bcdfs.size() < kTable) throw std::runtime_error("bcdfs ist zu kurz");
    out.insert(out.end(), bcdfs.begin(), bcdfs.begin() + kTable);
    put16(0);  // keine Ereignisse
    return out;
}

std::vector<std::uint8_t> Creation::dungeons(std::span<const std::uint8_t> bcdfs) {
    constexpr std::size_t kTable = 4 * kMapCount;
    if (bcdfs.size() < kTable) throw std::runtime_error("bcdfs ist zu kurz");
    return {bcdfs.begin() + kTable, bcdfs.end()};
}

}  // namespace bc
