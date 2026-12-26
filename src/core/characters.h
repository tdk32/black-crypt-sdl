#pragma once
// Figuren: Nahrung, Wasser, Energie, Last, Schaden und Tod. Belege: re/notes/regeln.md
#include "core/world.h"

namespace bc {

// Felder einer Figur
namespace who {
constexpr int Size = 0xA8;
constexpr int Class = 0, Name = 2;  // Wort; Text mit 0 am Ende
constexpr int Items = 0x16;        // 3 Gruppen zu 6 Woertern
constexpr int RightHand = 0x26;
constexpr int Pouches = 0x3A;      // 5 Woerter
constexpr int OpenPouch = 0x44, Group = 0x45;  // offener Behaelter oder 0xFF; gezeigte Gruppe 0 bis 2
constexpr int FirstPage = 0x46, Page = 0x47, BookPage = 0x48, Prepared = 0x49;  // Seite in SpellPages, ihr Bild, 5 bereite Zauber (0xFF = keiner)
constexpr int Health = 0x4E, HealthMax = 0x50, Food = 0x52, Water = 0x54, Energy = 0x56;
constexpr int HandBusy = 0x58, LastDamage = 0x5C;
constexpr int Level = 0x5E, BusyMask = 0x5F, HurtCount = 0x60, HurtKind = 0x61, Armour = 0x62, ArmourBase = 0x63;
constexpr int Stats = 0x64, Dexterity = 0x68;
constexpr int Bonus69 = 0x69, SpellPower = 0x6A, SpellBonus = 0x6B, HitBonus = 0x6C, Regeneration = 0x6D, Strength = 0x6E;  // Strength: Traglast in 1000
constexpr int StatBuffs = 0x78, ArmourBuffs = 0x82, TrapBuffs = 0x84, SightBuffs = 0x85, WaterSafe = 0x86, PrisonSafe = 0x87, DiseaseSafe = 0x88;
constexpr int Levitating = 0x8A, PoisonSafe = 0x8B, Invulnerable = 0x8C, StatusBuff8F = 0x8F, SlowHunger = 0x90;
constexpr int Disease = 0x97, Poison = 0x9A;
constexpr int Experience = 0xA0;   // 32 Bit
constexpr int Load = 0xA4;         // 32 Bit: getragenes Gewicht
}  // namespace who

constexpr int character_address(int k) { return var::Characters + k * who::Size; }
bool is_alive(const GameState& state, int k);

// S1+0x17EEA. Unter 1000 Energie sinken Werte und Ruestung.
void adjust_vitals(const World& world, int k, int energy, int food, int water);
// S1+0x17686. amount ohne Vorzeichen: 0xFFFF toetet immer. remains: beim Tod bleiben Gebeine liegen.
void damage_character(const World& world, int k, std::uint16_t amount, int kind, bool remains);
// S1+0x175C4: neues Objekt, die Gebeine einer Figur
std::uint16_t make_remains(GameState& state, int k);
// S1+0x4600: jede Figur mit mehr als 1 LP nimmt base + Zufall(bound)
void damage_party(const World& world, std::uint16_t base, std::uint16_t bound, int kind);

enum class Equip { On, Off, Fades };  // Fades: nur die Verzauberung endet
// S1+0x18088: Wirkung eines getragenen Gegenstands an- oder abschalten
void apply_item(const World& world, int k, int group, int slot, Equip what);

struct Weight { std::uint16_t weight, second; };
// S1+0x11992, mit Inhalt von Behaeltern
Weight item_weight(const GameState& state, std::uint16_t id);
// S1+0x126D2: Last um zwei Gegenstaende (0 = keiner) aendern; false und Meldung, wenn es zu viel wird
bool change_load(const World& world, int k, std::uint16_t added, std::uint16_t removed);

// S1+0x1744A: Gegenstand oder Monster ans Ende eines Feldes legen. tail = bisher letztes Objekt, 0 = keins
void place_object(const World& world, std::uint16_t& tail, std::uint16_t id, int x, int y);
// Letztes Objekt eines Feldes oder 0
std::uint16_t last_object(const GameState& state, int x, int y);

}  // namespace bc
