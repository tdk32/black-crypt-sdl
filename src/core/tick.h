#pragma once
// Spieltakt des Originals (S1+0x8B2), im Spiel alle 160 ms (PAL). Belege: re/notes/regeln.md
#include "core/world.h"

namespace bc {

void run_tick(const World& world);

}  // namespace bc
