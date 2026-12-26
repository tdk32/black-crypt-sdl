#pragma once
// Vollbilder aus bcdfr; die Paletten dazu liegen im Overlay bcdfq.
// Belege: re/notes/bcdfr.md
#include <cstdint>
#include <span>
#include <vector>

#include "formats/ehb.h"

namespace bc {

enum class Fullscreen { Raven, Title, Logo, Plot };

struct IndexedImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;  // Farbnummern 0..63
    EhbPalette palette{};
};

// Wirft std::runtime_error, wenn eine Datei nicht die bekannte Groesse hat.
IndexedImage load_fullscreen(Fullscreen which, std::span<const std::uint8_t> bcdfr,
                             std::span<const std::uint8_t> bcdfq);

}  // namespace bc
