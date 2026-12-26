#pragma once
// Monster: Platz auf dem Feld, Wegsuche, Aufwachen und Erscheinen. Belege: re/notes/regeln.md
#include "core/world.h"

namespace bc {

// Zweiter Datensatz eines Monsters, seine Nummer steht in Wort 0x10 des ersten
namespace body {
constexpr int TargetX = 0, TargetY = 2, Script = 4, ExtraExperience = 6, HealthMax = 8, Pose = 0xA, Quarter = 0xB, Facing = 0xC, Wanted = 0xD;
constexpr int Distance = 0xE, Counters = 0xF, Step = 0x11, Wait = 0x12, Awake = 0x13;  // Awake: 1 sieht die Gruppe, 2 sucht sie
}  // namespace body
namespace monster {  // erster Datensatz, soweit nicht wie bei Gegenstaenden
constexpr int Armour = 2, Traits = 3, Speed = 5, Skills = 6, Charges = 7, Health = 8, Loot = 10, Attacks = 12, Script = 14;
}  // namespace monster
constexpr int kWholeSquare = 4;  // Viertel eines grossen Monsters
constexpr int kNoTurn = 4;       // body::Wanted: keine neue Richtung

int body_address(const GameState& state, std::uint16_t monster);
// S1+0x8532: ist das Feld fuer dieses Monster versperrt? mode 1: Tueren auch, 2: Ergebnis 2 = Tuer, die es oeffnen kann
int blocked(const GameState& state, int x, int y, std::uint8_t traits, std::uint8_t skills, int mode);

// S1+0x8458: belegte Viertel (Bit 0 bis 3), 0x1F = von einer anderen Art oder einem grossen Monster besetzt
std::uint8_t occupied_quarters(const GameState& state, int x, int y, std::uint16_t gfx);
// S1+0x866C: kuerzeste Wege des Monsters von x, y nach to_x, to_y. Ergebnis in var::Path*
void find_path(GameState& state, std::uint16_t monster, int x, int y, int to_x, int to_y);
// S1+0x8388: neu zeichnen, wenn das Feld im Blick der Gruppe liegt
void redraw_if_seen(GameState& state, int x, int y);
// S1+0xBAA6: Monster auf ein Feld setzen, 0 = kein Platz. existing = 0: Kopie des Monsters, das in
// Zeile 0, Spalte source als Vorlage steht.
std::uint16_t spawn_monster(const World& world, int source, int x, int y, std::uint16_t existing, bool scan);
// S1+0xB614: Monster bis 3 Felder um die Gruppe aufwecken, eins aus einem Nest (Typ 0x2E) erscheinen lassen
void wake_monsters(const World& world);

struct FrontMonsters { std::uint16_t left, right; };
// S1+0xB308: die der Gruppe naechsten Monster auf einem Feld
FrontMonsters front_monsters(const GameState& state, int x, int y);

}  // namespace bc
