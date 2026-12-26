#include "core/automap.h"

#include <cstdint>

#include "core/objects.h"

namespace bc {
namespace {
constexpr std::uint32_t kSign = 0x0FF00000;
// Zeichen der Karte
enum Sign { Wall = 0, StairsA = 1, StairsB = 2, DoorA = 3, DoorB = 4, DoorC = 5, DoorD = 6, Barrier = 7, Pit = 8, Teleporter = 9,
            WallKindTwo = 0xA, WallKindThree = 0xB, Fountain = 0xC, PlateA = 0xD, PlateB = 0xE, Free = 0xF, Dark = 0x10,
            FalseWall = 0x15, Turner = 0x16, Altar = 0x17 };

Offset step(int x, int y, int direction) {
    if (direction == 4) return {x, y};  // das Feld selbst
    const Offset d = facing_offset(direction);
    return {x + d.x, y + d.y};
}

// Das Original prueft den Rand hier nicht; ausserhalb der Karte schreibt der Port nichts
bool on_map(Offset p) { return p.x >= 0 && p.y >= 0 && p.x < kMapSize && p.y < kMapSize; }

void write(GameState& s, Offset p, int sign) {
    const int at = cell_address(p.x, p.y);
    s.set32(at, (s.u32(at) & ~kSign) + (static_cast<std::uint32_t>(sign) << 20));
}

bool is_false_wall(const GameState& s, int at) {
    return (s.u16(at) & 0x7FFF) != 0 && s.u8(at + object::Type) == 0x10 && s.u16(at + object::WordA) == 0 && s.u16(at + object::WordC) == 1;
}

// S1+0x369E: Waende rund um ein auffaelliges Feld. Beim fuenften Durchgang prueft das Original ein Bit der Ebene.
void show_walls_around(GameState& s, Offset p) {
    for (int direction = 0; direction <= 4; ++direction) {
        const Offset to = step(p.x, p.y, direction);
        if (!on_map(to)) continue;
        if ((square_at(s, p.x, p.y) & 0x1000u << direction) != 0) {
            write(s, to, Wall);
            continue;
        }
        for (std::uint16_t id = square_object(square_at(s, to.x, to.y)); id != 0; id = s.u16(object_address(id) + object::Next))
            if (is_false_wall(s, object_address(id))) write(s, to, FalseWall);
    }
}

// Zeichen fuer das, was auf dem Feld liegt. Dunkle Felder verraet die Karte auch hinter einer Wand.
int sign_of(GameState& s, Offset p, bool behind_wall) {
    int sign = behind_wall || (square_type(square_at(s, p.x, p.y)) & kSquareWall) != 0 ? Wall : Free;
    if ((square_type(square_at(s, p.x, p.y)) & kSquareDark) != 0) sign = Dark;
    for (std::uint16_t id = square_object(square_at(s, p.x, p.y)); id != 0 && sign != Wall; id = s.u16(object_address(id) + object::Next)) {
        const int at = object_address(id);
        if ((s.u16(at) & 0x7FFF) == 0) continue;
        const bool active = s.u16(at + object::WordA) == 0;
        const int c = s.u16(at + object::WordC), e = s.u16(at + object::WordE), kind = s.u16(at + object::Word10);
        switch (s.u8(at + object::Type)) {
        case 0x10:
            if (!active) break;
            if (c == 1) sign = FalseWall;
            if (c != 2 && c != 3) break;
            sign = c == 2 ? WallKindTwo : WallKindThree;
            show_walls_around(s, p);
            break;
        case 0x11: {
            if (sign != Free) break;
            const bool open = (e & 1) != 0;
            sign = (s.u8(at + 4) & 0x10) != 0 ? (open ? DoorC : DoorD) : open ? DoorA : DoorB;
            show_walls_around(s, p);
            break;
        }
        case 0x12: {
            constexpr int kSigns[5] = {Teleporter, Teleporter, StairsA, StairsB, Turner};
            if (!active || kind >= 5) break;
            sign = kSigns[kind];
            show_walls_around(s, p);
            break;
        }
        case 0x14:
            if (kind == 0 && active) sign = Pit;
            show_walls_around(s, p);
            break;
        case 0x17:
            if (active) sign = Barrier;
            show_walls_around(s, p);
            break;
        case 0x1E:
            if (s.u8(at + object::Value) != 0 || !active) break;
            if (e == 0) sign = PlateA;
            else if (c != 0) sign = PlateB;
            break;
        case 0x1F:
            sign = e == 0 ? Fountain : Altar;
            show_walls_around(s, p);
            break;
        default: break;
        }
    }
    return sign;
}
}  // namespace

void reveal_map(GameState& s) {
    if (s.u16(var::WizardSight) == 0) return;
    const int x = s.u16(var::PartyX), y = s.u16(var::PartyY);
    for (int direction = 0; direction <= 4; ++direction) {
        const Offset to = step(x, y, direction);
        if (!on_map(to)) continue;
        const bool wall = direction < 4 && (square_at(s, x, y) & 0x1000u << direction) != 0;
        write(s, to, sign_of(s, to, wall));
    }
}

}  // namespace bc
