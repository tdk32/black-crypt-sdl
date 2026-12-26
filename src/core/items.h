#pragma once
// Gegenstaende benutzen: Mauszeiger, Traenke und Zaubergegenstaende. Belege: re/notes/bedienung.md
#include "core/spells.h"
#include "core/world.h"

namespace bc {

std::uint32_t item_name(const GameState& state, std::uint16_t id);  // Text, Offset in S1
// S1+0x4130: Gegenstand am Mauszeiger zeigen; announce: seinen Namen in die Laufschrift
void show_cursor_item(const World& world, bool announce);
// S1+0x12FEA: Trank oder Zaubergegenstand. Ergebnis 0 = nichts geschehen, keine Ladung verbraucht (1 auch, wenn Zauber hier nicht gelingen);
// abgebrochene Zauber (-2) kosten wie im Original eine Ladung
int use_item(const World& world, const Choices& choices, int k, std::uint16_t id);
// S1+0x12B8C: darf die Klasse dieser Figur den Gegenstand tragen?
bool may_wear(const GameState& state, int k, std::uint16_t id);
// S1+0x12818: passt added in den Behaelter, wenn removed (0 = nichts) herauskommt? Sonst Meldung
bool fits_inside(const World& world, std::uint16_t box, std::uint16_t added, std::uint16_t removed);

}  // namespace bc
