#include "core/sound.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "core/objects.h"

namespace bc {

Loudness loudness_at(const GameState& s, int x, int y) {
    constexpr int kFalloff = -0x7C32;  // 65 Bytes: Lautstaerke je Entfernung
    const int px = s.u16(var::PartyX), py = s.u16(var::PartyY), facing = s.u16(var::Facing);
    if (square_level(square_at(s, x, y)) != square_level(square_at(s, px, py))) return {};
    if (x == px && y == py) return {64, 64};
    const int dx = std::abs(x - px), dy = std::abs(y - py), longer = std::max(dx, dy);
    const int far = (longer * (longer + 1) >> 1) + std::min(dx, dy) - 1;
    const int volume = far < 0x41 ? s.u8(kFalloff + far) : 0;
    int right = 100, left = 100;  // Anteile in Prozent; die abgewandte Seite wird leiser
    if (facing == FaceNorth || facing == FaceSouth) {
        if (x > px) left = 100 * dy / (dx + dy);
        else if (x < px) right = 100 * dy / (dx + dy);
        if (facing == FaceSouth) std::swap(right, left);
    } else {
        if (y > py) right = 100 * dx / (dx + dy);
        else if (y < py) left = 100 * dx / (dx + dy);
        if (facing == FaceWest) std::swap(right, left);
    }
    return {volume * right / 100, volume * left / 100};
}

}  // namespace bc
