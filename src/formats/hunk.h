#pragma once
// Spielcode bcdft: ein gepacktes Amiga-Programm. Belege: re/notes/spielstand.md
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace bc {

// Ladeadressen wie in tools/unpack_bcdft.py; Zeiger in den Daten zeigen dorthin.
inline constexpr std::uint32_t kCodeBase = 0x80058;
inline constexpr std::uint32_t kVariablesBase = 0xA8B70;

struct GameProgram {
    std::vector<std::uint8_t> code;       // S1: Programm, Texte und Tabellen
    std::vector<std::uint8_t> variables;  // S2: Anfangswerte des Variablenbereichs
};

// Die uebrigen Programme (BlackCrypt, bcdfp, bcdfq, bcdfu) sind nicht gepackt. Hunk 0 ist der Code, alle anderen liegen mit
// 4 Bytes Abstand hintereinander dahinter, Zeiger schon eingesetzt: gleich mit tools/load_hunks.py.
GameProgram load_program(std::span<const std::uint8_t> file);

// Text im Spielcode, endet mit 0. offset 0 = leer
std::string code_text(std::span<const std::uint8_t> code, std::size_t offset);

// Wirft std::runtime_error oder std::out_of_range bei beschaedigten Daten.
GameProgram load_game_program(std::span<const std::uint8_t> bcdft);

}  // namespace bc
