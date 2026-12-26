#pragma once
// Farben des Spielbildschirms. Das Original wechselt sie mit dem Copper mitten im Bild. Belege: re/notes/paneele.md
#include <cstdint>
#include <span>
#include <vector>

#include "core/game_state.h"
#include "core/screen.h"
#include "core/viewport.h"
#include "formats/graphics.h"

namespace bc {

// Mauszeiger: Farben 16 bis 31 der Zeile, in der er steht, 0 = durchsichtig
struct Pointer {
    std::vector<std::uint8_t> pixels;
    int width = 0, x = 0, y = 0;
};

// Angezeigte Flaeche in 0xAARRGGBB, 320x200. frame zaehlt Bilder zu 1/50 s: Farbe 0x13 wechselt in der Ansicht je
// Zeile und wandert auf Wasser und in Zauberfeldern; auf Karte 5 ist sie der Himmel.
std::vector<std::uint32_t> screen_to_argb(const Screen& screen, const View& view, const GameState& state,
                                          const DungeonColors& colors, unsigned frame, int mouse_x, int mouse_y,
                                          std::span<const Pointer> pointers);  // spaetere liegen vorn

}  // namespace bc
