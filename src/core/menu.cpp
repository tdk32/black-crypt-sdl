#include "core/menu.h"

#include <algorithm>
#include <utility>

#include "formats/ehb.h"
#include "formats/hunk.h"

namespace bc {
namespace {
constexpr std::size_t kLetters = 0x18CE, kLetterSize = 48;  // je Zeichen 6 Ebenen zu 8 Bytes
constexpr std::size_t kMirrored = 0x24A8, kPlain = 0x25D4;  // Rahmen: x, y; 0xFF, n = weiter mit Zeichen n; 0xFF, 0 = Ende
constexpr std::size_t kColors = 0x2820;
constexpr int kBullet = 0x1C, kFirstRow = 8, kAnyClick = 10;

// Texte, Offsets in S1
constexpr std::size_t kMainMenu = 0x15B5, kLoadGame = 0x15BF, kCreate = 0x15C9, kConfigMenu = 0x15DA, kExit = 0x15ED, kGameMenu = 0x15FE,
    kSaveAndPlay = 0x1608, kSaveAndQuit = 0x1616, kResume = 0x1624, kSaveMenu = 0x1630, kCancelText = 0x1658, kLoadMenu = 0x168C,
    kKeyboard = 0x1747, kAsPointer = 0x175A, kSeparate = 0x1772, kSaveConfig = 0x178A, kLoadConfig = 0x179D, kCancelConfig = 0x17B0,
    kEscape = 0x17C5, kToMove = 0x17DB, kToTurn = 0x1824, kNoMessage = 0x17F2, kKeyUsed = 0x1831, kWriteProtected = 0x1861, kCannotRead = 0x187A, kContinue = 0x189D;
constexpr std::array<std::size_t, 5> kSaveAs{0x163A, 0x1649, 0x165F, 0x166E, 0x167D}, kLoadFrom{0x1696, 0x16A2, 0x16AE, 0x16BA, 0x16C6};
constexpr std::array<std::size_t, 4> kFailed{0x16D2, 0x16EF, 0x170F, 0x172B};
constexpr std::array<std::size_t, 6> kDirections{0x17E8, 0x1806, 0x1810, 0x181A, 0x1810, 0x181A};
}  // namespace

std::array<std::uint8_t, Configuration::kSize> Configuration::bytes() const {
    std::array<std::uint8_t, kSize> out{};
    std::ranges::copy(keys, out.begin());
    out[6] = hard_disk;
    out[7] = item_as_pointer;
    return out;
}

void Configuration::set(std::span<const std::uint8_t> file) {
    auto all = bytes();
    std::copy_n(file.begin(), std::min(file.size(), all.size()), all.begin());
    std::copy_n(all.begin(), keys.size(), keys.begin());
    hard_disk = all[6];
    item_as_pointer = all[7];
}

// ---- Bild ----

void MenuPicture::letter(int column, int row, int number) {
    // Wie im Original geht es rechts in der naechsten Zeile weiter; ausserhalb des Bildes faellt das Zeichen weg
    if (number < 0 || row < 0 || column < 0) return;
    const std::size_t from = kLetters + static_cast<std::size_t>(number) * kLetterSize;
    const std::size_t to = static_cast<std::size_t>(row) * 8 * kRow + static_cast<std::size_t>(column);
    if (to + 7 * kRow >= kPlane) return;
    for (std::size_t p = 0; p < 6; ++p)
        for (std::size_t y = 0; y < 8; ++y) planes_[p * kPlane + to + y * kRow] = code_.at(from + p * 8 + y);
}

void MenuPicture::heading(std::string_view text, int row) {
    int column = 20 - static_cast<int>(text.size() / 2);
    for (const char c : text) letter(column++, row, c - ' ');
}

void MenuPicture::line(std::string_view text, int row) {
    letter(9, row, kBullet);
    letter(10, row, kBullet);
    int column = 12;
    for (const char c : text) letter(column++, row, c - ' ');
}

void MenuPicture::frame() {
    for (const std::size_t list : {kMirrored, kPlain}) {
        int number = 0x23;
        for (std::size_t at = list;; at += 2) {
            const int x = code_.at(at), y = code_.at(at + 1);
            if (x >= 0x80) {
                if (y == 0) break;
                number = y;
                continue;
            }
            letter(x, y, number);
            if (list == kMirrored) letter(0x27 - x, y, number);
        }
    }
}

void MenuPicture::brighten() {
    for (std::size_t i = 0; i < colors_.size(); ++i) {
        const unsigned want = static_cast<unsigned>(code_.at(kColors + 2 * i) << 8 | code_.at(kColors + 2 * i + 1));
        for (const unsigned part : {0xF00u, 0xF0u, 0xFu})
            if ((colors_[i] & part) != (want & part)) colors_[i] = static_cast<std::uint16_t>(colors_[i] + (part & 0x111u));
    }
}

void MenuPicture::darken() {
    for (auto& color : colors_)
        for (const unsigned part : {0xF00u, 0xF0u, 0xFu})
            if ((color & part) != 0) color = static_cast<std::uint16_t>(color - (part & 0x111u));
}

std::string MenuPicture::text(std::size_t at) const { return code_text(code_, at); }

std::vector<std::uint32_t> MenuPicture::to_argb(int mouse_x, int mouse_y, std::span<const std::uint8_t> arrow) const {
    const EhbPalette palette = make_ehb_palette(colors_);
    std::vector<std::uint32_t> out;
    for (const std::uint8_t pixel : decode_planar(planes_, kWidth, kHeight, 6)) out.push_back(palette[pixel]);
    for (std::size_t i = 0; i < arrow.size(); ++i) {
        const int x = mouse_x + static_cast<int>(i % 16), y = mouse_y + static_cast<int>(i / 16);
        if (arrow[i] != 0 && x >= 0 && x < kWidth && y >= 0 && y < kHeight) out[static_cast<std::size_t>(y * kWidth + x)] = palette.at(arrow[i]);
    }
    return out;
}

// ---- Menues ----

int Menus::draw(Which which) {
    const auto rows = [&](std::size_t title, const auto& texts) {
        picture_.heading(picture_.text(title), 5);
        int row = kFirstRow;
        for (const std::size_t at : texts) picture_.line(picture_.text(at), std::exchange(row, row + 2));
        return (row - kFirstRow) / 2;
    };
    const auto slots = [&](std::size_t title, const std::array<std::size_t, 5>& t) {
        return rows(title, std::array{t[0], t[1], t[2], t[3], t[4], kCancelText});
    };
    switch (which) {
    // Das Original meldet hier 5 Zeilen. Wer die leere fuenfte anklickt, dem haengt es; der Port nimmt 4.
    case Main: return rows(kMainMenu, std::array{kLoadGame, kCreate, kConfigMenu, kExit});
    case Game: return rows(kGameMenu, std::array{kLoadGame, kSaveAndPlay, kSaveAndQuit, kCreate, kResume, kExit});
    case Save: return slots(kSaveMenu, kSaveAs);
    case Load: return slots(kLoadMenu, kLoadFrom);
    case Failed: {
        constexpr std::array kRows{10, 12, 14, 16};
        for (std::size_t i = 0; i < kFailed.size(); ++i) picture_.heading(picture_.text(kFailed[i]), kRows[i]);
        return kAnyClick;
    }
    }
    return 0;
}

int Menus::row_at(int x, int y, int count) {
    const int column = x >> 3, row = (y >> 3) - kFirstRow;
    if (column >= 9 && column <= 0x1F && (row & 1) == 0) {
        // Oberhalb der ersten Zeile rechnet das Original ohne Vorzeichen weiter und findet nichts
        return row >= 0 && row / 2 < count ? row / 2 + 1 : 0;
    }
    return count == kAnyClick ? 1 : 0;
}

int Menus::choose(int count) {
    for (;;) {
        const MenuHost::Click at = host_.click(picture_);
        if (const int row = row_at(at.x, at.y, count); row != 0) return row;
    }
}

void Menus::open() {
    picture_.frame();
    for (int step = 0; step < 16; ++step) {
        host_.frame(picture_);
        host_.frame(picture_);
        picture_.brighten();
    }
}

void Menus::close() {
    for (int step = 0; step < 16; ++step) {
        host_.frame(picture_);
        host_.frame(picture_);
        picture_.darken();
    }
    picture_.clear();
}

int Menus::show(Which which) {
    picture_.clear();
    const int count = draw(which);
    open();
    const int row = choose(count);
    close();
    return row;
}

char Menus::slot(Which which) {
    const int row = show(which);
    return row == kCancel ? '\0' : static_cast<char>('A' + row - 1);
}

void Menus::draw_page(std::string_view lines, bool hint) {
    int row = kFirstRow;
    while (!lines.empty() && lines[0] != '\0') {
        const std::string_view one = lines.substr(0, lines.find('\0'));
        picture_.heading(one, row++);
        lines.remove_prefix(std::min(one.size() + 1, lines.size()));
    }
    if (hint) picture_.heading(picture_.text(kContinue), 0x12);
}

void Menus::page(std::string_view lines, bool hint) {
    draw_page(lines, hint);
    open();
    choose(kAnyClick);
    close();
}

// ---- Konfiguration ----

void Menus::draw_configuration(const Configuration& config) {
    picture_.heading(picture_.text(kConfigMenu), 5);
    int row = kFirstRow;
    for (const std::size_t at : {kKeyboard, config.item_as_pointer != 0 ? kAsPointer : kSeparate, kSaveConfig, kLoadConfig, kCancelConfig})
        picture_.line(picture_.text(at), std::exchange(row, row + 2));
}

void Menus::choose_keys(Configuration& config) {
    const auto ask = [&](std::size_t number) {
        picture_.line(picture_.text(number < 4 ? kToMove : kToTurn) + picture_.text(kDirections[number]), 10);
    };
    close();
    picture_.heading(picture_.text(kKeyboard), 5);
    picture_.heading(picture_.text(kEscape), 0x12);
    ask(0);
    open();
    std::array<std::uint8_t, 6> keys{};
    std::size_t number = 0;
    bool cancelled = false;
    while (!cancelled && number < keys.size()) {
        picture_.heading(picture_.text(kNoMessage), 14);
        ask(number);
        for (;;) {
            const std::uint8_t code = host_.key(picture_);
            constexpr std::uint8_t kEsc = 0x45, kF1 = 0x50, kF5 = 0x54;
            if (code == kEsc) {
                cancelled = true;
                break;
            }
            const bool used = std::find(keys.begin(), keys.begin() + static_cast<std::ptrdiff_t>(number), code) != keys.begin() + static_cast<std::ptrdiff_t>(number);
            if (!used && (code < kF1 || code > kF5)) {
                keys[number++] = code;
                break;
            }
            picture_.heading(picture_.text(kKeyUsed), 14);
        }
    }
    if (!cancelled) config.keys = keys;
    close();
    draw_configuration(config);
    open();
}

void Menus::configure(Configuration& config, const ConfigurationFile& file) {
    const Configuration before = config;
    picture_.clear();
    draw_configuration(config);
    open();
    // Zeilen, die im Programm mit 0 getrennt hintereinander stehen, dann von vorn
    const auto failed = [&](std::size_t at) {
        std::string lines;
        for (std::string one = picture_.text(at); !one.empty(); one = picture_.text(at)) {
            at += one.size() + 1;
            lines += one + '\0';
        }
        page(lines, true);
        close();  // blendet das schon dunkle Bild noch einmal aus
        draw_configuration(config);
        open();
    };
    for (;;) switch (choose(6)) {
        case 1: choose_keys(config); break;
        case 2:
            config.item_as_pointer ^= 1;
            picture_.line(picture_.text(config.item_as_pointer != 0 ? kAsPointer : kSeparate), 10);
            break;
        case 3:
            close();
            if (file.write(config)) return;
            failed(kWriteProtected);
            break;
        case 4:
            close();
            if (const auto stored = file.read()) return config.set(*stored);
            failed(kCannotRead);
            break;
        case 5:
            close();
            config = before;
            return;
        default: break;
        }
}

}  // namespace bc
