#include "core/colors.h"

#include <algorithm>
#include <array>
#include <optional>

#include "formats/ehb.h"

namespace bc {
namespace {
constexpr int kFirstLine = 0x28;  // Bildschirmzeile der obersten Bildzeile
constexpr std::size_t kRows = Screen::kHeight;

// Was der Copper vor einer Zeile an Farben setzt
struct Change { int color; std::uint16_t value; };
using Program = std::array<std::vector<Change>, kRows>;

void at_line(Program& program, int line, int color, std::uint16_t value) {
    const int row = std::max(line - kFirstLine, 0);
    if (row < Screen::kHeight) program[static_cast<std::size_t>(row)].push_back({color, value});
}

void view_colors(Program& program, const View& view, const GameState& state, const Graphics& g, unsigned frame) {
    if (view.field_depth != 0) {  // +0x1EB2A, +0x1ECC2
        constexpr int kFirst[3] = {0x33, 0x3D, 0x42}, kStep[3] = {4, 3, 2};
        constexpr std::size_t kWave = 0x1ED04, kWaveLength = 112;
        const int d = view.field_depth - 1;
        const std::size_t at = (view.field_second ? 0x1E240u : 0x1E178u) + 2u * g.u8(kWave + frame % kWaveLength);
        for (int i = 0; i < 25; ++i) at_line(program, kFirst[d] + i * kStep[d], 0x13, g.u16(at + 2 * static_cast<std::size_t>(i)));
    } else if (state.under_water) {  // +0x25436, +0x1ED78
        constexpr std::size_t kWave = 0x1EDC8, kColors = 0x1E308;
        constexpr int kWaveLength = 0x4A;
        int phase = kWaveLength - 1 - static_cast<int>(frame % kWaveLength), last = kFirstLine;
        for (int i = 0; i < 20; ++i) {
            const int wave = static_cast<std::int8_t>(g.u8(kWave + static_cast<std::size_t>(phase)));
            last = std::max(last, std::clamp(0x1C + 8 * i + wave, 0x27, 0xB4));
            at_line(program, last, 0x13, g.u16(kColors + 2 * static_cast<std::size_t>(i)));
            phase = phase > 0 ? phase - 1 : kWaveLength - 1;
        }
    } else if (state.u16(var::Map) == 5) {  // Himmel +0x25488
        for (int i = 0; i < 20; ++i) at_line(program, kFirstLine + i, 0x13, g.u16(0x254D2 + 2 * static_cast<std::size_t>(i)));
    }
}

// Zweite Farbliste ab Zeile 0xB6, je nach Bildschirm (+0x1EAB2 bis +0x1EB28)
void panel_colors(Program& program, int mode, const Graphics& g) {
    for (const int first : {0xBA, 0xD5}) {
        if (mode == 1)  // +0x1E33A: Verlaeufe der beiden Zeilen des Gruppenpaneels
            for (int i = 0; i < 24; ++i) {
                const auto k = 2 * static_cast<std::size_t>(i);
                at_line(program, first + i, 0x1A, g.u16(0x1E3CE + k));
                at_line(program, first + i, 0x1B, g.u16(0x1E3FE + k));
                if (i < 6) at_line(program, first + i, 0x13, g.u16(0x1E42E + k));
            }
        if (mode == 2)  // +0x1E43A
            for (int i = 0; i < 26; ++i) at_line(program, first + i, 0x1A, g.u16(0x1E49A + 2 * static_cast<std::size_t>(i)));
    }
}
}  // namespace

std::vector<std::uint32_t> screen_to_argb(const Screen& screen, const View& view, const GameState& state,
                                          const DungeonColors& colors, unsigned frame, int mouse_x, int mouse_y,
                                          std::span<const Pointer> pointers) {
    const Graphics& g = screen.g;
    Program program;
    view_colors(program, view, state, g, frame);
    panel_colors(program, screen.color_mode, g);
    // Zauberbuch (+0x1E4CE): eigene Farben 0 bis 15; bis zur Buchseite, die von unten hochfaehrt, ist alles Farbe 1
    int book_from = Screen::kHeight;
    if (screen.color_mode == 3) {
        for (int i = 0; i < 16; ++i)
            at_line(program, 0xB6, i, screen.fade.apply(g.u16(0x1E560 + 32 * static_cast<std::size_t>(std::max(screen.book_colors, 1) - 1) + 2 * static_cast<std::size_t>(i))));
        book_from = screen.book_top() - kFirstLine;
    }
    const std::vector<std::uint8_t> pixels = screen.front().all_pixels();
    std::vector<std::uint32_t> out(pixels.size());
    const Fade fade = screen.map ? screen.map->fade : screen.fade;
    if (screen.map) program = {};
    DungeonColors now = colors;
    for (std::size_t i = 0; i < now.size(); ++i) now[i] = fade.apply(screen.map ? g.u16(WizardMap::kColors + 2 * i) : now[i]);
    EhbPalette palette = make_ehb_palette(now);
    for (std::size_t y = 0; y < kRows; ++y) {
        if (!program[y].empty()) {
            for (const Change& c : program[y]) now[static_cast<std::size_t>(c.color)] = c.value;
            palette = make_ehb_palette(now);
        }
        const bool plain = !screen.map && screen.color_mode == 3 && y >= 0xB6 - kFirstLine && static_cast<int>(y) < book_from;
        // Die Buchseite beginnt nach dem Hochfahren immer mit ihrer ersten Zeile
        const std::size_t from = screen.color_mode == 3 && static_cast<int>(y) >= book_from ? 144 + y - static_cast<std::size_t>(book_from) : y;
        for (std::size_t x = 0; x < Screen::kWidth; ++x)
            out[y * Screen::kWidth + x] = palette[screen.map ? static_cast<std::size_t>(screen.map->shown(static_cast<int>(x), static_cast<int>(y), mouse_x, mouse_y))
                                                  : plain ? 1 : pixels[from * Screen::kWidth + x]];
        const Screen::Bubble& bubble = screen.bubble;
        if (const int line = static_cast<int>(y) - bubble.y; bubble.on && !screen.map && bubble.wait == 0 && line >= 0 && line < 5)
            for (int i = 0; i < 16; ++i) {
                constexpr std::size_t kLow = 0x7230, kHigh = 0x7290;  // zwei gekoppelte Sprites
                const auto bit = [&](std::size_t at) { return g.buffer(0xB4)[at + 4 * static_cast<std::size_t>(line) + static_cast<std::size_t>(i / 8)] >> (7 - i % 8) & 1; };
                const int color = bit(kLow) | bit(kLow + 2) << 1 | bit(kHigh) << 2 | bit(kHigh + 2) << 3;
                if (color != 0 && bubble.x + i >= 0 && bubble.x + i < Screen::kWidth)
                    out[y * Screen::kWidth + static_cast<std::size_t>(bubble.x + i)] = palette[static_cast<std::size_t>(16 + color)];
            }
        for (const Pointer& pointer : pointers) {
            const int row = static_cast<int>(y) - pointer.y;
            for (int i = 0; i < pointer.width && row >= 0; ++i) {
                const auto at = static_cast<std::size_t>(row * pointer.width + i);
                const int x = pointer.x + i;
                if (at < pointer.pixels.size() && pointer.pixels[at] != 0 && x >= 0 && x < Screen::kWidth)
                    out[y * Screen::kWidth + static_cast<std::size_t>(x)] = palette[pointer.pixels[at]];
            }
        }
    }
    return out;
}

}  // namespace bc
