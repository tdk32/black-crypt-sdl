#pragma once
// Kampf der Gruppe: zuschlagen, schiessen, werfen; Treffer, Tod der Monster, Beute und Erfahrung.
// Belege: re/notes/kampf.md
#include <functional>

#include "core/spells.h"
#include "core/world.h"

namespace bc {

// S1+0x435C: Flugbahn ab x, y in Richtung facing. side: 0 linke, 1 rechte Haelfte des Feldes, 2 ganze Breite
struct Flight {
    int steps = 0;             // betretene Felder
    int stopped = 0;           // 0 = Reichweite erschoepft, 1 = von hit, 2 = von einer Wand
    std::uint16_t hit = 0;     // Hindernis, 0 = keins
    int x = 0, y = 0;          // wo die Bahn endet
};
Flight trace_flight(const GameState& state, int range, int x, int y, int side, int facing);

// S1+0x13F10: Gegenstand fliegt. place: Platz in der Aufstellung oder 0/1 = linke/rechte Haelfte.
// Ergebnis: 0 = kein Platz, 1 = geflogen, 0x100 + Schaden = Monster getroffen
int throw_item(const World& world, std::uint16_t item, int k, int place, int bonus);

// S1+0x10BCE: Zauberstab, Auswahl der Ladung. true = angewendet
using WandMenu = std::function<bool(std::uint16_t item)>;
// S1+0x13768: Klick auf das Angriffsfeld eines Platzes. Links schlaegt die Figur zu, rechts wirkt der Gegenstand
void attack(const World& world, const Choices& choices, int place, const WandMenu& use_wand);
// Traegt die Figur, die gerade handelt, den Ring gegen Trugbilder?
bool sees_through(const GameState& state);

// S1+0x7ED0: Monster pruefen, ob es tot ist; dann Beute, Erfahrung. dissolve: loest sich auf (Zauber)
void bury_monster(const World& world, std::uint16_t id, int x, int y, bool dissolve);

}  // namespace bc
