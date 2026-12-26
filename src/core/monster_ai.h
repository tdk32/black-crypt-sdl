#pragma once
// Verhalten der Monster: kleine Skripte aus dem Spielcode, dazu laufen, zuschlagen, schiessen, stehlen, fliehen.
// Belege: re/notes/kampf.md
#include "core/world.h"

namespace bc {

// Ereignis 1 (S1+0xAAFC): Das Monster fuehrt sein Skript bis zur naechsten Wartezeit aus
void monster_act(const World& world, std::uint16_t id, int x, int y);
// Ereignis 5 (S1+0xB486): naechstes Bild einer Angriffsbewegung
void monster_animate(const World& world, std::uint16_t id, int x, int y, int phase);

// Anfang eines Skripts (A4-Offset). Befehle zu 6 Bytes: Nummer, Byte, zwei Woerter
int monster_script(const GameState& state, int number);
// S1+0xB25A: alles streichen, was fuer dieses Monster noch ansteht
void cancel_monster(GameState& state, std::uint16_t id);

}  // namespace bc
