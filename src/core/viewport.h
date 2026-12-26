#pragma once
// 3D-Ansicht nach DrawViewport (S1+0x02D46). Belege: re/notes/ansicht.md
#include <cstdint>

#include "core/canvas.h"
#include "core/game_state.h"

namespace bc {

struct View {
    ViewPixels pixels;
    // Zauberfeld im Bild: Tiefe 1 bis 3 (0 = keins) und Farbverlauf. Farbe 0x13 wandert dann.
    int field_depth = 0;
    bool field_second = false;
    Work work;  // Aufwand des Amiga fuer dieses Bild
};

// Zeichnet das Feld vor der Gruppe. Wie im Original aendert das den Spielzustand: Mausbereiche der Ansicht
// (var::ViewRegions), SpinObject, FlickerObject, Farbreihe und das Angriffsbild der Monster.
View draw_view(GameState& state, Graphics& graphics);

// Der Endgegner versinkt: Ansicht, davor sein Strudel und er selbst in Entfernung depth, gedreht um turn
View draw_boss(GameState& state, Graphics& graphics, int depth, int turn);

// Vor dem Zeichnen nach Schritt oder Drehung (Argument 0 des Originals, +0x2492A): Ansicht spiegeln
void flip_view(GameState& state);

}  // namespace bc
