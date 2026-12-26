#pragma once
// Spielstaende des Originals: CHARACTERS<Buchstabe> und OrigDungeons<Buchstabe>.
// Belege: re/notes/spielstand.md
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "core/game_state.h"
#include "core/mapstore.h"

namespace bc {

// Bilder der vier Figuren zu 0x240 Bytes. Sie liegen im Original ausserhalb des Variablenbereichs.
inline constexpr std::size_t kPortraitSize = 0x240;
using Portraits = std::array<std::uint8_t, 4 * kPortraitSize>;

// S1+0x194F4 und S1+0x272: Ausgangslage vor dem Laden
void reset_game(GameState& state);
// Inhalt von CHARACTERS schreiben (S1+0x19630) und lesen (S1+0x19E00), jeweils ohne Karte
std::vector<std::uint8_t> save_characters(GameState& state, const Portraits& portraits);
void load_characters(GameState& state, Portraits& portraits, std::span<const std::uint8_t> file);

// Ganzer Spielstand: danach steht die Karte im Spielzustand
void load_game(GameState& state, Portraits& portraits, Dungeons& dungeons, std::span<const std::uint8_t> characters,
               std::span<const std::uint8_t> orig_dungeons, const OpenCall& open);

}  // namespace bc
