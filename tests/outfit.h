#pragma once
// Kein Originalverhalten: stattet die Gruppe des Pruefspielers so aus, wie es ein Spieler mit denselben Funden taete.
// Fuer die Spielstaende zum Probespielen, siehe re/notes/durchspielen.md
#include <array>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "core/world.h"

namespace bc {

using ItemRecord = std::array<std::uint8_t, 20>;  // Datensatz eines Gegenstands, ohne Inhalt

struct Finds {
    std::vector<std::uint16_t> held;      // Gegenstaende der Partie
    std::vector<ItemRecord> spare;        // was der Pruefspieler weggeworfen hat; entsteht nur neu, wenn es gebraucht wird
    std::set<std::uint16_t> important;    // davon noch gebraucht: Schluessel und was in Nischen gehoert
    int health = 20;                      // Lebenspunkte einer neuen Figur
    bool water = false;                   // Karte unter Wasser
    std::function<std::string(std::uint16_t)> name;
};

// Ergebnis: je Zeile eine Meldung; Wichtiges, das nicht in die Taschen passte, beginnt mit "FEHLT"
std::vector<std::string> outfit(const World& world, const Finds& finds);
// Die 25 freien Eigenschaftspunkte der Gruppenerstellung je Klasse sinnvoll verteilen
void spend_points(GameState& state);

}  // namespace bc
