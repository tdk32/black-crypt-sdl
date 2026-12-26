#include "core/screen.h"

#include <algorithm>
#include <vector>

namespace bc {
namespace {
// Puffer der Anzeigestruktur
constexpr int kMasks = 0, kPanelParts = 0xB4, kSymbols = 0xD4, kHands = 0xD8, kLargeItems = 0xDC, kFonts = 0xE0;
constexpr std::size_t kSymbolMask = 0x3F44, kLargeMask = 0x48D8, kSymbolSize = 0x1B0, kLargeSize = 0x2B8;
constexpr std::size_t kSmallFont = 0x200, kBigMask = 0x3D8, kBigFont = 0x5B0;
constexpr std::size_t kSymbolTable = 0x26EF2, kLargeTable = 0x270CA, kListBase = 0x1D9E6;
constexpr std::size_t kPortraits = 0x2484A, kEmptySlot = 0x209BE, kBusy = 0x23EB2;
}  // namespace

void Screen::sprites(std::size_t list) {
    for (; g.u16(list) != 0; list += 6) sprite(kListBase + g.u16(list), g.i16(list + 2), g.i16(list + 4));
}

void Screen::box(std::size_t at) {
    back().fill(g.i16(at), g.i16(at + 2), g.i16(at + 4), g.i16(at + 6), g.i16(at + 8));
}

void Screen::boxes(std::size_t list) {
    do box(list);
    while (g.i16(list += 10) >= 0);
}

void Screen::text(std::string_view what, int x, int y, int color) {
    const auto font = std::span<const std::uint8_t>(g.buffer(kFonts)).subspan(kSmallFont);
    // Zeichen mit gerader Nummer schreiben alle 8 Punkte ihrer Zeile, das naechste kommt in die rechten 4 dazu
    for (std::size_t i = 0; i < what.size(); ++i) {
        const std::size_t glyph = 8u * static_cast<std::uint8_t>(what[i] - 0x20);
        if (glyph + 5 > font.size()) continue;
        for (std::size_t row = 0; row < 5; ++row)
            for (int bit = 0; bit < (i % 2 == 0 ? 8 : 4); ++bit)
                if (font[glyph + row] >> (7 - bit) & 1)
                    back().dot(x + 4 * static_cast<int>(i) + bit, y + static_cast<int>(row), color);
    }
}

void Screen::big_text(std::string_view what, int x, int y) {
    const std::span<const std::uint8_t> font = g.buffer(kFonts);
    for (std::size_t i = 0; i < what.size(); ++i) {
        const std::size_t glyph = static_cast<std::uint8_t>(what[i] - 0x20);
        if (kBigFont + 48 * glyph + 48 > font.size()) continue;
        const Canvas::Part mask{kFonts, kBigMask + 8 * glyph, 1};
        back().stencil({kFonts, kBigFont + 48 * glyph, 1}, &mask, x + 8 * static_cast<int>(i), y, 8, 8);
    }
}

namespace {
constexpr std::size_t kBookUp = 0x24816, kBookDown = 0x247D2;  // Strahlzeilen, Ende mit 0
int slide_length(const Graphics& g, std::size_t table) {
    int n = 0;
    while (g.u8(table + static_cast<std::size_t>(n)) != 0) ++n;
    return n;
}
}  // namespace

bool Screen::book_moves() const {
    return color_mode == 3 && (book_closing || book_frame < slide_length(g, kBookUp));
}

int Screen::book_top() const {
    const std::size_t table = book_closing ? kBookDown : kBookUp;
    return g.u8(table + static_cast<std::size_t>(std::min(book_frame, slide_length(g, table) - 1)));
}

bool Screen::next_frame() {
    ++frame_;
    ++book_frame;
    if (color_mode == 3) return book_closing && book_frame == slide_length(g, kBookDown);
    if (color_mode != 1) return false;
    for (std::size_t place = 0; place < 4; ++place) {
        if (!fallen[place]) continue;
        const unsigned step = (g.u8(0x1EC28 + place) + 60 - frame_ % 60) % 60;
        const std::size_t shape = 0x6E40 + 0x30u * g.u8(0x1EC2C + step), at = g.u16(0x1ECBA + 2 * place);
        for (std::size_t p = 0; p < 6; ++p)
            for (std::size_t row = 0; row < 7; ++row)
                pages_[1 - back_].byte(p, at + 40 * row, g.buffer(kPanelParts)[shape + 8 * p + row]);
    }
    return false;
}

int Screen::symbol_of(int gfx) const { return g.u8(kSymbolTable + static_cast<std::size_t>(gfx)); }

void Screen::symbol(std::size_t number, int x, int y) {
    const Canvas::Part mask{kMasks, kSymbolMask, 4};
    back().stencil({kSymbols, number * kSymbolSize, 3}, &mask, x, y, 24, 24);
}

void Screen::item(int gfx, int x, int y) {
    const auto number = static_cast<std::int16_t>(gfx);
    if (number == 0) return sprite(kEmptySlot, x - 1, y - 3);
    symbol(static_cast<std::size_t>(number > 0 ? symbol_of(number) : -number - 1), x, y);
}

void Screen::key(int gfx, int x, int y) {
    symbol(0x26, x, y);
    // Der Bart liegt als 8 Punkte breiter Streifen ueber dem Symbol
    const std::span<const std::uint8_t> head = g.buffer(kPanelParts).subspan(0x7CA0 + static_cast<std::size_t>(gfx - 0xC8) * 0x54, 0x54);
    const auto mask = std::span<const std::uint8_t>(g.buffer(kMasks)).subspan(kSymbolMask, 96);
    for (std::size_t row = 0; row < 14; ++row)
        for (std::size_t bit = 0; bit < 8; ++bit) {
            if (!(mask[(5 + row) * 4 + 1] >> (7 - bit) & 1)) continue;
            int color = 0;
            for (std::size_t p = 0; p < 6; ++p) color |= (head[p * 14 + row] >> (7 - bit) & 1) << p;
            back().dot(x + 8 + static_cast<int>(bit), y + 5 + static_cast<int>(row), color);
        }
}

void Screen::large_item(int gfx, int x, int y) {
    const Canvas::Part mask{kMasks, kLargeMask, 4};
    back().stencil({kLargeItems, g.u8(kLargeTable + static_cast<std::size_t>(gfx)) * kLargeSize, 4}, &mask, x - 4, y - 2, 32, 29);
}

void Screen::empty_hand(int kind, int x, int y) {
    const Canvas::Part mask{kMasks, kSymbolMask, 4};
    back().stencil({kHands, static_cast<std::size_t>(kind) * kSymbolSize, 3}, &mask, x, y, 24, 24);
}

void Screen::busy(int x, int y) { sprite(kBusy, x, y); }

void Screen::portrait(int which, int x, int y) { sprite(kPortraits + 28 * static_cast<std::size_t>(which), x, y); }

void Screen::portrait_corner(int which, int x, int y) {
    const std::size_t blit = kPortraits + 28 * static_cast<std::size_t>(which);
    g.set32(blit + 0xA, 0x12D0);  // andere Deckmaske
    sprite(blit, x - 4, y - 1);
    g.set32(blit + 0xA, 0x1330);
}

void Screen::armour(int number) {
    back().stencil({kLargeItems, static_cast<std::size_t>(number) * kLargeSize, 4}, nullptr, 250, 33, 32, 29);
}

void Screen::worn(int gfx) {
    const auto number = static_cast<std::int16_t>(gfx);
    armour(number > 0 ? g.u8(kLargeTable + static_cast<std::size_t>(number)) : number < 0);
}

void Screen::clear_sheet() {
    back().fill(208, 0, 2, 142, 0);
    back().fill(210, 0, 110, 142, 0x36);
}

void Screen::clear_panel() { back().fill(0, 142, 320, 58, 0x36); }

void Screen::backdrop() { back().copy(kPanelParts, 0x3480, 26, 14, 141); }

void Screen::stone(int row) {
    const std::size_t at = static_cast<std::size_t>(row) * 40 + 26;
    back().copy(kPanelParts, 0x62C4, at, 14, 23);
    back().copy(kPanelParts, 0x3480 + 78 * 14, at + 23 * 40, 14, 63, false, 141);
}

void Screen::leader(int place, bool on) {
    const std::size_t at = 0x234F4 + 4 * static_cast<std::size_t>(place);
    sprite(on ? 0x20D06 : 0x20CEA, g.i16(at), g.i16(at + 2));
}

void Screen::book_tabs(int page) {
    sprite(0x20F36);
    sprite(0x20F52 + 28 * static_cast<std::size_t>(page - 1));
}

void Screen::trunk(bool full) {
    box(full ? 0x23F52 : 0x23F48);
    back().copy(kPanelParts, full ? 0x7940 : 0x75E0, 0x1B32, 6, 24);
}

void Screen::tablet() {
    clear_sheet();
    box(0x2368A);
    box(0x23694);
    sprite(0x20A2E, 0xDB, 0x69);
    sprite(0x2369E);
    stone(0xB);
}

Work Screen::take_work() {
    Work all = std::exchange(view_work, {});
    for (Canvas& page : pages_) all.add(std::exchange(page.work, {}));
    return all;
}

void Screen::arrow(int which) {
    sprite(0x21112);
    if (which >= 0) sprite(0x2325E + 28 * static_cast<std::size_t>(which));
}

void Screen::unroll() {
    for (std::size_t first = 0; first < 6; ++first) {
        for (std::size_t y = first; y < 144; y += 6) pages_[1 - back_].copy_from(back(), 26, y, 14, 1);
        pause();
    }
}

std::string number_text(int digits, std::uint32_t number) {
    std::string text;
    std::size_t used = 0;
    for (std::uint32_t power = 1'000'000; power != 0; power /= 10) {
        // Ab zehn Millionen (auch negative Werte) laeuft die erste Stelle wie im Original ueber '9' hinaus
        const char digit = static_cast<char>('0' + number / power);
        number %= power;
        const bool blank = used == 0 && digit == '0' && power != 1;
        used += !blank;
        text += blank ? ' ' : digit;
    }
    const std::size_t length = digits == 0 ? used : static_cast<std::size_t>(digits);
    return length <= text.size() ? text.substr(text.size() - length) : text + std::string(length - text.size(), ' ');
}

}  // namespace bc
