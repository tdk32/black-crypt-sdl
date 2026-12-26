#pragma once
// Aktionen: was Schalter, Bodenplatten, Tueren und Schloesser ausloesen. Belege: re/notes/regeln.md
#include "core/world.h"

namespace bc {

// S1+0xC4F6: einen Aktionsdatensatz (var::Actions) ausfuehren
void run_action(const World& world, std::uint8_t number);
// S1+0xCF34: Ausloeser dieses Typs auf einem Feld betaetigen. Fuehrt die naechste Stufe seiner
// Aktionskette aus; verzoegerte Aktionen gehen als Ereignis 0x28 in die Warteschlange.
void trigger(const World& world, int x, int y, std::uint8_t type);

// S1+0xC41A: alle Monster auf einem Feld samt Beute entfernen
void crush_monsters(GameState& state, int x, int y);
// S1+0x1734A: Sturzschaden der Gruppe
void fall_damage(const World& world);
// S1+0x4662: Rune unter der Gruppe wirkt und verschwindet. stepped_x: siehe actions.cpp
void set_off_rune(const World& world, int stepped_x);
// S1+0x58FA: Gruppe kann eine Zeit lang nichts tun
void hold_party(const World& world, int ticks);
// S1+0x16C62: andere Karte laden; Ort und Richtung der Gruppe stehen schon im Zustand
// S1+0x1A710: der Spielbildschirm nach dem Laden, einem Kartenwechsel oder dem Menue
void start_screen(const World& w);
void build_screen(const World& w);  // Steine, Farben, dann Ansicht und Paneel in Kacheln; Teil von +0x1A710 und +0x3B94
void enter_map(const World& world, int map);

}  // namespace bc
