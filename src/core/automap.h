#pragma once
#include "core/game_state.h"

namespace bc {

// S1+0x382A: mit Zauberersicht das eigene Feld und die vier Nachbarn in die Karte eintragen (Bits 0x0FF00000 der
// Felder: Nummer des Zeichens, 0xFF = noch nicht gesehen)
void reveal_map(GameState& state);

}  // namespace bc
