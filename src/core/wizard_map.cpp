#include "core/wizard_map.h"

#include <algorithm>

#include "core/objects.h"

namespace bc {
namespace {
constexpr int kParts = 0xB4;
constexpr std::size_t kStone = 0x7350, kLetters = 0x73A0;
constexpr std::uint32_t kLevel = 0xF0000, kUnseen = 0xFF00000;
}  // namespace

std::uint16_t Fade::apply(std::uint16_t color) const {
    int out = 0;
    for (int shift = 0; shift < 12; shift += 4) {
        const int part = color >> shift & 15;
        out |= (rising ? std::min(part, steps) : std::max(part - steps, 0)) << shift;
    }
    return static_cast<std::uint16_t>(out);
}

WizardMap::WizardMap(const GameState& s, const Graphics& g) {
    const auto parts = g.buffer(kParts);
    for (std::size_t y = 0; y < 20; ++y)
        for (std::size_t x = 0; x < 16; ++x)
            for (std::size_t p = 0; p < 2; ++p)
                stone_[16 * y + x] |= static_cast<std::uint8_t>((parts[kStone + 40 * p + 2 * y + x / 8] >> (7 - x % 8) & 1) << p);

    const auto square = [&](int x, int y) { return square_at(s, x, y); };
    const int party_x = s.u16(var::PartyX), party_y = s.u16(var::PartyY);
    const std::uint32_t level = square(party_x, party_y) & kLevel;
    const auto seen = [&](int x, int y) { return (square(x, y) & kLevel) == level && (square(x, y) & kUnseen) != kUnseen; };
    int right = 0, bottom = 0;
    left_ = top_ = kMapSize;
    for (int x = 0; x < kMapSize; ++x)
        for (int y = 0; y < kMapSize; ++y)
            if (seen(x, y)) {
                left_ = std::min(left_, x), right = std::max(right, x);
                top_ = std::min(top_, y), bottom = std::max(bottom, y);
            }
    if (left_ == kMapSize) left_ = right = party_x, top_ = bottom = party_y;
    column_ = 40 - (right - left_) / 2;
    line_ = 25 + (bottom - top_) / 2;
    for (int y = top_; y <= bottom; ++y)
        for (int x = left_; x <= right; ++x)
            if (seen(x, y)) letter(g, static_cast<int>((square(x, y) & kUnseen) >> 20), column_ + x - left_, line_ - (y - top_));
    letter(g, s.u16(var::Facing) + 0x11, column_ + party_x - left_, line_ - (party_y - top_));
}

void WizardMap::letter(const Graphics& g, int number, int column, int line) {
    if (column < 0 || column >= kColumns || line < 0 || line >= kLines) return;
    const auto image = g.buffer(kParts).subspan(kLetters + 24 * static_cast<std::size_t>(number), 24);
    for (std::size_t y = 0; y < 8; ++y)
        for (std::size_t x = 0; x < 8; ++x) {
            int color = 0;
            for (std::size_t p = 0; p < 3; ++p) color |= (image[8 * p + y] >> (7 - x) & 1) << p;
            front_[(static_cast<std::size_t>(line) * 8 + y) * kWidth + static_cast<std::size_t>(column) * 8 + x] = static_cast<std::uint8_t>(color);
        }
}

int WizardMap::shown(int x, int y, int mouse_x, int mouse_y) const {
    // +0x1F482: Der Ausschnitt rollt mit der Maus, der Stein halb so schnell und nur seitlich
    if (const int color = color_at(x + mouse_x + 1, std::min(y + mouse_y, kHeight - 1)); color != 0) return color;
    const int stone = stone_at(x + 1 + (mouse_x >> 1 & 15), y);
    return stone == 0 ? 0 : 8 + stone;
}

int WizardMap::square(int mouse_x, int mouse_y) const {
    const int x = (mouse_x >> 2) - column_ + left_, y = line_ - (mouse_y >> 2) + top_;
    return x <= 0 || x >= kMapSize - 1 || y <= 0 || y >= kMapSize - 1 ? 0 : x << 8 | y;
}

}  // namespace bc
