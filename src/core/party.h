#pragma once
// Was die Gruppe tut: gehen, drehen, in die Ansicht klicken. Ort und Richtung stehen im Spielzustand
// (var::Map, PartyX, PartyY, Facing). Belege: re/notes/regeln.md
#include <vector>

#include "core/world.h"

namespace bc {

enum class Direction { Forward, Right, Backward, Left };

// S1+0x16CC4: ein Schritt mit allem, was er ausloest (Platten, Runen, Gruben, Teleporter, Treppen)
void move_party(const World& world, Direction direction);
void turn_party(const World& world, int delta);  // S1+0x1702A, -1 links, +1 rechts

// Bereiche der Ansicht (Art-Byte der Mausbereiche)
namespace area {
constexpr int Door = 0x64, NearLeft = 0x65, NearRight = 0x66, FarLeft = 0x67, FarRight = 0x68, Alcove = 0x69;
constexpr int Plaque = 0x6A, Lock = 0x6B, Ahead = 0x6C, Switch = 0x6D, Fountain = 0x6E, Riddle = 0x6F;
}  // namespace area

// S1+0x1F028: Nummer des Bereichs unter dem Mauszeiger. Folgt der verketteten Liste ab head.
inline constexpr int kNoArea = 0x100;
struct MouseArea { int x, y, width, height, id, buttons; };
// S1+0x1FF9C: Abschrift der Liste. Danach zaehlt nur sie, auch wenn sich die Bereiche im Spielzustand aendern.
std::vector<MouseArea> mouse_areas(const GameState& state, int head);
int area_at(const std::vector<MouseArea>& areas, int x, int y, bool right_button);
int area_at(const GameState& state, int head, int x, int y, bool right_button);
// S1+0xDC70: Linksklick in die Ansicht. mouse_x entscheidet beim Werfen ueber die Seite.
void click_view(const World& world, int area, int mouse_x);

void click_door(const World& world);                       // S1+0x1110A: Hebel oder Kette
void use_key(const World& world);                          // S1+0x16AA8: Schluessel am Schloss
void click_floor(const World& world, int quarter);         // S1+0x11ADA: nah 0 links, 1 rechts; davor 3, 2
void click_alcove(const World& world);                     // S1+0x11BE6
void use_fountain(const World& world);                     // S1+0xDD8E

}  // namespace bc
