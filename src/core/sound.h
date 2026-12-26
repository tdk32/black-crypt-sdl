#pragma once
// Wie laut ein Geraeusch an einer Stelle der Karte bei der Gruppe ankommt. Belege: re/notes/kampf.md
#include "core/game_state.h"

namespace bc {

struct Loudness {
    int right = 0, left = 0;  // Lautstaerke der beiden Seiten, 0 bis 64
};
// S1+0x2FE; null auf einer anderen Ebene der Karte
Loudness loudness_at(const GameState& state, int x, int y);

}  // namespace bc
