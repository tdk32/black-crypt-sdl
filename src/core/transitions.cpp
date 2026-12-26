#include "core/transitions.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <numeric>
#include <utility>
#include <vector>

namespace bc {
namespace {
constexpr std::size_t kRow = 40, kViewBytes = 26, kPlanes = 6;
constexpr int kRows = 140;
constexpr int kPatterns = 4;
constexpr std::size_t kTiles = 0x26B3C;  // 100 Bytes: Spalte und Zeile der Kacheln in der Reihenfolge der Blende

std::uint8_t mix(std::uint8_t mask, std::uint8_t on, std::uint8_t off) { return static_cast<std::uint8_t>((mask & on) | (~mask & off)); }
}  // namespace

void Transitions::sparkle(bool quick) {
    const Canvas next = screen_.back();
    const std::size_t steps = quick ? 8 : 16, lines = quick ? 2 : 4, starts = quick ? 0x23928 : 0x238C8, patterns = quick ? 0x23948 : 0x23908;
    screen_.copy_view();
    for (std::size_t i = 0; i < steps; ++i) {
        const std::size_t first = screen_.g.u16(starts + 4 * i), pattern = screen_.g.u16(patterns + 2 * i);
        for (std::size_t p = 0; p < kPlanes; ++p) {
            const auto to = screen_.back().plane(p);
            const auto from = next.plane(p);
            for (std::size_t row = 0; row < kRows / lines; ++row)
                for (std::size_t x = 0; x < kViewBytes; ++x) {
                    const std::size_t at = first + lines * kRow * row + x;
                    to[at] = mix(static_cast<std::uint8_t>(x % 2 == 0 ? pattern >> 8 : pattern), from[at], to[at]);
                }
        }
        show();
        screen_.copy_view();
        show();
    }
}

Transitions::Point Transitions::flight_at(int step, bool right) const {
    const std::size_t at = 0x21A48 + 2 * static_cast<std::size_t>(step);
    const int x = screen_.g.u8(at);
    return {right ? x : 0xCF - x, screen_.g.u8(at + 1)};
}

void Transitions::throw_item(int gfx, int length, bool right) {
    Graphics& g = screen_.g;
    const std::size_t shape = g.u8(0x26FDE + static_cast<std::size_t>(gfx));
    if (shape == 0xFF) return;  // hat kein Flugbild; das Original wirft so etwas nicht
    constexpr std::size_t kBlit = 0x24BDC;
    const Canvas behind = screen_.back();
    for (int i = 0; i < 4 * length; ++i) {
        const std::size_t size = i < 4 ? 0 : i < 12 ? 1 : 2, image = 0x271B6 + 30 * shape + 10 * size, middle = 0x27774 + 12 * shape + 4 * size;
        for (const auto [to, from] : {std::pair{4u, 0u}, {8u, 2u}, {0xEu, 4u}, {0x10u, 6u}}) g.set16(kBlit + to, g.u16(image + from));
        g.set8(kBlit + 0x19, g.u8(image + 8)), g.set8(kBlit + 0x1B, g.u8(image + 9));
        const Point at = flight_at(i, right);
        screen_.sprite(kBlit, at.x - g.i16(middle), at.y - g.i16(middle + 2));
        show();
        screen_.back().copy_from(behind, 0, 0, kViewBytes, kRows);
    }
    show();
    screen_.copy_view();
}

void Transitions::shoot(int kind, int length, bool right) {
    const Graphics& g = screen_.g;
    const bool arrow = kind == 0;  // fliegt doppelt so schnell
    const Canvas behind = screen_.back();
    for (int i = 0; i < (arrow ? 2 : 4) * length; ++i) {
        const int size = i < (arrow ? 2 : 4) ? 0 : i < (arrow ? 6 : 12) ? 1 : 2;
        const auto image = static_cast<std::size_t>((right ? 0x21BC4 : 0x21B1C) + 0x54 * kind + 28 * size);
        const auto middle = static_cast<std::size_t>(0x21C6C + 12 * kind + 4 * size);
        const Point at = flight_at(arrow ? 2 * i : i, right);
        screen_.sprite(image, at.x - g.i16(middle), at.y - g.i16(middle + 2));
        show();
        screen_.back().copy_from(behind, 0, 0, kViewBytes, kRows);
    }
    show();
    screen_.copy_view();
}

void Transitions::dissolve(int gfx, int distance, int quarter, int look) {
    const Graphics& g = screen_.g;
    gfx &= 0x7FFF;
    if (gfx == 0xB9) return sparkle(true);
    if (--distance < 0) return;
    std::size_t model = 0;  // welches der drei Monster dieser Karte (+0x2201C)
    while (model < 2 && g.u16(0x2223E + 2 * model) != gfx) ++model;
    const auto index = 12 * model + static_cast<std::size_t>(4 * distance + look);
    const std::size_t image = 0x22244 + 28 * index, middle = 0x22724 + 4 * index;
    const auto place = static_cast<std::size_t>(quarter == 4 ? 0x220A8 + 12 * distance + 4 : 0x21D8C + 48 * distance + 16 + 4 * quarter);
    if (quarter != 4 && g.i16(place + 2) < 0) return;  // dort nicht zu sehen
    const int x = g.i16(place) - g.i16(middle), y = std::max(0, g.i16(place + 2) - g.i16(middle + 2));
    const int full = g.u16(image + 0x1A);
    const Canvas behind = screen_.back();
    for (int i = 0; i < (full - 8) / 8; ++i) {
        screen_.back().copy_from(behind, 0, 0, kViewBytes, kRows);
        const int height = full - 8 * (i + 1);
        const std::uint32_t step = static_cast<std::uint32_t>(full / height) << 16 | static_cast<std::uint32_t>(full % height * 0x10000 / height);
        std::uint32_t from = 0;
        for (int row = 0; row < height; ++row, from += step) screen_.back().sprite_row(image, static_cast<int>(from >> 16), x, y + 4 * i + row);
        show();
    }
    screen_.back().copy_from(behind, 0, 0, kViewBytes, kRows);
    screen_.pause();
    show();
    screen_.copy_view();
}

void Transitions::effect(int number, bool sheet, int left, int top, bool watery) {
    // Teilchen: Form, Einzelbild, Lage und ein Skript, das beide je Bild aendert
    struct Particle {
        std::size_t script = 0;
        int shape = 0, frame = 0, x = 0, y = 0;
        bool alive = false;
    };
    constexpr int kEffects = 0xE8, kScripts = 0xEC;
    const Graphics& g = screen_.g;
    const auto list = g.buffer(kEffects), scripts = g.buffer(kScripts);
    std::size_t at = g.u32(0x2598A + 4 * static_cast<std::size_t>(number));
    const int births = list[at + 1], wait = list[at + 3];
    at += 4;
    std::array<Particle, 20> all{};
    const std::size_t x = sheet ? 26 : 0, width = sheet ? 14 : kViewBytes;
    const Canvas behind = screen_.back();
    std::size_t next = 0;
    bool busy = true;
    for (int turn = 0; busy; ++turn) {
        if (turn <= births) {
            for (; list[at] < 0x80; at += 6) {
                Particle& p = all[next];
                p = {g.u32(0x258C2 + list[at + 2]) + 14, list[at], list[at + 1], list[at + 3], list[at + 4], true};
                next = (next + 1) % all.size();
            }
            ++at;
        }
        screen_.back().copy_from(behind, x, 0, width, kRows);
        screen_.pause();
        busy = turn < births;
        for (std::size_t i = 0; i < all.size(); ++i) {
            Particle& p = all[(next + i) % all.size()];
            if (!p.alive) continue;
            busy = true;
            screen_.back().effect(p.shape, p.frame, left + p.x, top + p.y, watery);
            const int code = scripts[p.script], limit = g.u8(0x258B2 + static_cast<std::size_t>(p.shape));
            if (code == 0x3C) p.alive = false;
            else if (code == 0x40) p.alive = ++p.frame != limit;
            else if (code == 0x44) p.alive = --p.frame >= 0;
            else if (code < 0x80) p.frame = code / 4, p.alive = p.frame != limit;
            p.x += static_cast<std::int8_t>(scripts[p.script + 1]);
            p.y += static_cast<std::int8_t>(scripts[p.script + 2]);
            p.script += 3;
            if (p.x < 0 || p.x > 0xC0 || p.y < 0 || p.y > 0x7C) p.alive = false;
        }
        show();
        for (int i = 0; i < wait; ++i) screen_.pause();
    }
    screen_.copy_all();
}

void Transitions::shift(const Canvas& from, int across) {
    for (std::size_t p = 0; p < kPlanes; ++p) {
        const auto to = screen_.back().plane(p);
        const auto old = from.plane(p);
        for (int y = 0; y < kRows; ++y)
            for (int x = 0; x < static_cast<int>(8 * kViewBytes); x += 8) {
                // 8 Punkte ab x - across, ausserhalb der Ansicht schwarz
                const auto byte = [&](int column) {
                    return column < 0 || column >= static_cast<int>(kViewBytes) ? 0u : old[static_cast<std::size_t>(y) * kRow + static_cast<std::size_t>(column)];
                };
                const int start = x - across + 64;
                const int column = start / 8 - 8;
                const unsigned two = byte(column) << 8 | byte(column + 1);
                to[static_cast<std::size_t>(y) * kRow + static_cast<std::size_t>(x / 8)] = static_cast<std::uint8_t>(two >> (8 - start % 8));
            }
    }
}

void Transitions::shake(bool blocked) {
    const Canvas view = screen_.back();
    for (std::size_t at = blocked ? 0x239F4 : 0x239A8; screen_.g.u8(at) < 0x80; ++at) {
        shift(view, screen_.g.u8(at) - 0xF);
        show();
    }
    screen_.back().copy_from(view, 0, 0, kViewBytes, kRows);
    show();
    screen_.copy_view();
}

void Transitions::drop(const Canvas& from, int down) {
    for (std::size_t p = 0; p < kPlanes; ++p)
        for (int y = 0; y < kRows; ++y)
            for (std::size_t x = 0; x < kViewBytes; ++x) {
                const int row = y - down;
                screen_.back().plane(p)[static_cast<std::size_t>(y) * kRow + x] =
                    row < 0 || row >= kRows ? std::uint8_t{0} : from.plane(p)[static_cast<std::size_t>(row) * kRow + x];
            }
}

void Transitions::fall_out() {
    const Canvas view = screen_.back();
    for (std::size_t at = 0x23B00; screen_.g.u16(at) != 0xF00; at += 2) {
        drop(view, screen_.g.i16(at));
        show();
    }
    screen_.back().fill(0, 0, 8 * kViewBytes, kRows, 0);
    show();
    screen_.copy_view();
}

void Transitions::fall_in() {
    const Canvas view = screen_.back();
    for (std::size_t at = 0x23B8E; screen_.g.u16(at) != 0xF00; at += 2) {
        if (screen_.g.u16(at) == 0 && screen_.sound) screen_.sound(8);  // die Gruppe schlaegt auf
        drop(view, screen_.g.i16(at));
        show();
    }
    screen_.back().copy_from(view, 0, 0, kViewBytes, kRows);
    show();
    screen_.copy_view();
}

void Transitions::door(int gfx, bool open) {
    constexpr int kLeaf = 0xC;
    constexpr std::size_t kLeft = 8, kTop = 18, kWidth = 10, kHeight = 92, kSize = kWidth * kHeight, kFrame = 0xA61C, kLintel = 23 * kWidth;
    const std::size_t blit = gfx == 0x35 ? 0x261D2 : 0x261EE;
    const std::size_t image = screen_.g.u32(blit + 2), mask = screen_.g.u32(blit + 0xA);
    const auto buffer = std::span<const std::uint8_t>(screen_.g.buffer(kLeaf));
    const Canvas behind = screen_.back();  // Durchgang ohne Tuerblatt
    std::size_t list = open ? 0x26432 : 0x26456;
    const auto next = [&] { return static_cast<std::int8_t>(screen_.g.u8(list++)); };
    for (;;) {
        for (int height = next(); height >= 0; height = next()) {
            screen_.back().copy_from(behind, kLeft, kTop, kWidth, kHeight);
            const std::size_t rows = static_cast<std::size_t>(height), hidden = kHeight - rows;
            for (std::size_t p = 0; height != 0 && p < kPlanes; ++p) {
                const auto to = screen_.back().plane(p);
                const auto old = behind.plane(p);
                for (std::size_t i = 0; i < kSize; ++i) {
                    std::uint8_t& out = to[(kTop + i / kWidth) * kRow + kLeft + i % kWidth];
                    if (const std::size_t from = i + hidden * kWidth; from < kSize) out = mix(buffer[mask + from], buffer[image + p * kSize + from], out);
                    if (i < kLintel) out = mix(buffer[kFrame + i], old[(kTop + i / kWidth) * kRow + kLeft + i % kWidth], out);  // der Sturz steht davor
                }
            }
            show();
        }
        if (next() < 0) break;
        if (screen_.sound) screen_.sound(2);  // die Tuer schlaegt an
    }
    screen_.copy_view();
}

void Transitions::stairs() {
    // Reihenfolge der Zeilen wie +0x26760: 135 gezogene, dann die uebrigen von unten nach oben
    std::vector<int> order;
    std::array<bool, 144> used{};
    while (order.size() < 135) {
        const int row = random_.next() % kRows;
        if (!used[static_cast<std::size_t>(row)]) order.push_back(row), used[static_cast<std::size_t>(row)] = true;
    }
    for (int row = kRows - 1; row >= 0; --row)
        if (!used[static_cast<std::size_t>(row)]) order.push_back(row);

    // Je Bild kommen zwei Zeilen dazu; jede loest sich in acht Schritten auf (Muster in den Masken ab 0x1C4E)
    constexpr int kSteps = 78, kPhases = 8;
    const auto masks = std::span<const std::uint8_t>(screen_.g.buffer(kPatterns)).subspan(0x1C4E, kPhases * kViewBytes);
    for (int step = 0; step < kSteps; ++step) {
        screen_.pause();
        for (int phase = 0; phase < kPhases; ++phase)
            for (int pair = 0; pair < 2; ++pair) {
                const int number = 2 * (step - phase) + pair;
                if (number < 0 || number >= kRows) continue;
                const std::size_t row = static_cast<std::size_t>(order[static_cast<std::size_t>(number)]);
                for (std::size_t p = 0; p < kPlanes; ++p)
                    for (std::size_t x = 0; x < kViewBytes; ++x) {
                        std::uint8_t& out = screen_.front().plane(p)[row * kRow + x];
                        out = mix(masks[static_cast<std::size_t>(phase) * kViewBytes + x], screen_.back().plane(p)[row * kRow + x], out);
                    }
            }
    }
}

void Transitions::fade(bool rising) {
    Fade& now = screen_.map ? screen_.map->fade : screen_.fade;
    now = {rising, 0};
    while (now.steps < Fade::kFull) {
        screen_.pause();
        screen_.pause();
        ++now.steps;
    }
}

void Transitions::cover() {
    for (std::size_t i = 0; i < 100; i += 4) {
        const auto four = [&] {
            for (std::size_t k = i; k < i + 4; ++k) stone(screen_.g.u8(kTiles + k) >> 4, screen_.g.u8(kTiles + k) & 15);
        };
        four();
        show();
        four();
    }
}

void Transitions::stones() {
    for (int i = 0; i < 100; ++i) stone(i % 10, i / 10);
}

void Transitions::reveal() {
    for (std::size_t i = 100; i > 0; i -= 4) {
        screen_.pause();
        for (std::size_t k = i; k > i - 4; --k) {
            const std::size_t tile = screen_.g.u8(kTiles + k - 1);
            screen_.front().copy_from(screen_.back(), 4 * (tile >> 4), 20 * (tile & 15), 4, 20);
        }
    }
    screen_.pointer_off = false;
}

}  // namespace bc
