#pragma once
// Karte der Zauberersicht (+0x3B94): die gesehenen Felder der Ebene in 8x8-Zeichen auf 656x400 Punkten. Der
// Bildschirm zeigt einen Ausschnitt, der dem Mauszeiger folgt; dahinter liegt Stein. Belege: re/notes/uebergaenge.md
#include <array>
#include <cstdint>
#include <vector>

#include "core/game_state.h"
#include "formats/graphics.h"

namespace bc {

// Farbblende: aufsteigend waechst jeder Anteil bis zu seinem Wert, absteigend faellt er, je Stufe um 1
struct Fade {
    static constexpr int kFull = 16;
    bool rising = true;
    int steps = kFull;
    std::uint16_t apply(std::uint16_t color) const;
};

class WizardMap {
public:
    Fade fade{true, 0};
    static constexpr int kWidth = 656, kHeight = 400, kColumns = kWidth / 8, kLines = kHeight / 8;

    WizardMap(const GameState& state, const Graphics& g);

    // Punkt der Karte: Farbe 1 bis 7, 0 = durchsichtig; dahinter der Stein mit den Farben 9 bis 11, 0 = Rand
    int color_at(int x, int y) const { return front_[static_cast<std::size_t>(y * kWidth + x)]; }
    int stone_at(int x, int y) const { return stone_[static_cast<std::size_t>(y % 20 * 16 + x % 16)]; }
    const std::vector<std::uint8_t>& front() const { return front_; }

    // Farbe an dieser Stelle des Bildschirms, wenn die Maus auf mouse_x, mouse_y steht
    int shown(int x, int y, int mouse_x, int mouse_y) const;
    // Angeklicktes Feld als x << 8 | y, 0 = ausserhalb
    int square(int mouse_x, int mouse_y) const;

    static constexpr std::size_t kColors = 0x1E886;  // 32 Farben im Spielcode

private:
    void letter(const Graphics& g, int number, int column, int line);

    std::vector<std::uint8_t> front_ = std::vector<std::uint8_t>(static_cast<std::size_t>(kWidth * kHeight));
    std::array<std::uint8_t, 320> stone_{};  // 16x20, wiederholt sich
    int left_ = 0, top_ = 0;     // erstes Feld der Ebene
    int column_ = 0, line_ = 0;  // sein Platz auf der Karte; hoehere y stehen weiter oben
};

}  // namespace bc
