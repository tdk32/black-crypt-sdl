#pragma once
// Ereigniswarteschlange des Originals: nach Faelligkeit sortierte Liste. Belege: re/notes/regeln.md
#include "core/game_state.h"

namespace bc {

constexpr std::uint8_t kNoEvent = 0x96;   // zugleich Anzahl der Knoten (150)
constexpr std::uint8_t kAnyValue = 0xFF;  // Platzhalter bei cancel_events

// Aufbau eines Knotens
namespace event_node {
constexpr int Due = 0, Type = 4, A1 = 5, A2 = 6, A3 = 7, A4 = 8, Next = 9, Word = 10;
constexpr int Size = 12;
}  // namespace event_node
constexpr int event_address(std::uint8_t node) { return var::EventNodes + node * event_node::Size; }

struct Event {
    std::uint8_t type;
    std::uint32_t due;  // Spieltakt
    std::uint8_t a1, a2, a3, a4;
    std::uint16_t word;
};

// S1+0x272: alle Knoten frei
void clear_events(GameState& state);
// S1+0x5EA. Gleich faellige Ereignisse behalten ihre Reihenfolge. Wie im Original ohne Pruefung,
// ob noch ein Knoten frei ist: der 151. ueberschreibt die Variablen ab EventFree.
void schedule_event(GameState& state, const Event& event);
// S1+0x55E
void remove_event(GameState& state, std::uint8_t node);
// S1+0x714: entfernt alle passenden; 0xFF bei a1..a3 passt immer
void cancel_events(GameState& state, std::uint8_t type, std::uint8_t a1, std::uint8_t a2, std::uint8_t a3);

// S1+0x49B4: erstes Ereignis fuer a1/a2 streichen, Ergebnis ist sein a3 (0 = keins)
std::uint8_t take_event(GameState& state, std::uint8_t type, std::uint8_t a1, std::uint8_t a2);

}  // namespace bc
