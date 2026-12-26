#pragma once
// Objekte und Felder im Spielzustand. Belege: re/notes/regeln.md
#include <cstdint>

#include "core/game_state.h"

namespace bc {

namespace object {
constexpr int Gfx = 0, Type = 5, Slot = 6, Value = 7, WordA = 10, WordC = 12, WordE = 14, Word10 = 16, Next = 18;
constexpr int Size = 20;
}  // namespace object

// Felder: 4 Bit Art, 4 Bit 0xF, 4 Bit 0xF, 4 Bit Ebene, 4 Bit Waende, 12 Bit erstes Objekt
inline constexpr std::uint32_t kEmptySquare = 0x0FF00000;
inline constexpr int kMapSize = 64;
inline constexpr int kObjectCount = 700;  // Nummer 0 = keins

// Bits der Feldart
inline constexpr int kSquareWall = 1;
inline constexpr int kSquareDark = 2;
inline constexpr int kSquareSpellFails = 4;
inline constexpr int kSquareWater = 8;

// Bits der Waende
inline constexpr int kNorth = 1;
inline constexpr int kEast = 2;
inline constexpr int kSouth = 4;
inline constexpr int kWest = 8;

constexpr int square_type(std::uint32_t square) { return static_cast<int>(square >> 28); }
constexpr int square_level(std::uint32_t square) { return static_cast<int>(square >> 16 & 15); }
constexpr int square_walls(std::uint32_t square) { return static_cast<int>(square >> 12 & 15); }
constexpr std::uint16_t square_object(std::uint32_t square) { return static_cast<std::uint16_t>(square & 0xFFF); }

constexpr int object_address(int id) { return var::Objects + id * object::Size; }
constexpr int cell_address(int x, int y) { return var::Cells + (y * 64 + x) * 4; }

// Blickrichtungen der Gruppe
enum Facing { FaceNorth, FaceEast, FaceSouth, FaceWest };
struct Offset { int x, y; };
// S1+0x2B4: ein Schritt in diese Richtung
constexpr Offset facing_offset(int facing) {
    constexpr Offset k[4] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
    return k[facing & 3];
}

// x waechst nach Osten, y nach Norden. Wirft std::out_of_range ausserhalb der Karte.
std::uint32_t square_at(const GameState& state, int x, int y);
inline bool is_monster(const GameState& state, std::uint16_t id) { return (state.u8(object_address(id)) & 0x80) != 0; }
inline std::uint8_t object_type(const GameState& state, std::uint16_t id) {
    return state.u8(object_address(id) + object::Type);
}

// S1+0x6: ersten freien Datensatz nehmen, 0 = keiner mehr frei. Der Inhalt bleibt, wie er war.
std::uint16_t allocate_object(GameState& state);
// S1+0x27D28: erstes Objekt dieses Typs auf dem Feld (keine Monster), 0 = keins
std::uint16_t find_object(const GameState& state, int x, int y, std::uint8_t type);
// S1+0xFE: Objekt vom Feld nehmen
void unlink_object(GameState& state, std::uint16_t id, int x, int y);
// S1+0x74: Objekt an den Anfang eines Feldes legen
void link_object(GameState& state, std::uint16_t id, int x, int y);
// S1+0x46: Datensatz freigeben
void free_object(GameState& state, std::uint16_t id);

}  // namespace bc
