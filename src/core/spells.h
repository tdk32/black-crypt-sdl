#pragma once
// Zauber: was sie bewirken, wenn eine Figur sie spricht oder ein Gegenstand sie ausloest. Belege: re/notes/magie.md
#include <functional>

#include "core/world.h"

namespace bc {

// Wofuer Zauber den Spieler brauchen. Die Bedienung stellt es bereit, die Tests geben Antworten vor.
struct Choices {
    std::function<int(int purpose)> person;  // +0x10852: Platz 0 bis 3 oder 4 = keiner; purpose: dritte Zeile der Tafel, Text in S1
    std::function<int()> square;             // +0x3B94: Feld als x << 8 | y oder 0
    std::function<void()> plaque;            // +0x15D82(1): Tafel vor der Gruppe lesen
    // Feld rechts wieder mit der gewaehlten Figur; buttons: samt Pfeilen und Kompass; slide: zeilenweise einblenden
    std::function<void(bool buttons, bool slide)> done;
};

// Die Ergebnisse der Zauber: 1 = gewirkt, 2 = gewirkt und das Feld rechts ist noch neu zu zeichnen,
// 0 = gewirkt und alles gezeichnet, -1 und -2 = nicht gewirkt, der Zauber bleibt bereit
int dispel_magic(const World& world, int power);                              // S1+0x4C46
int heal(const World& world, const Choices& choices, int strength, int purpose);  // S1+0x5070
int light(const World& world);                                                // S1+0x58C6
int raise_dead(const World& world, const Choices& choices);                   // S1+0x5CFA
// S1+0x6D9A: Geschoss. Schaden base + Zufall(range + 1); picture: erstes von drei Effektbildern
struct Bolt { int base, range, picture, kind, distance; };
constexpr int kPlainBolt = 1, kAgainstRock = 0x64, kAgainstBoss = 0x65, kQuake = 0x66, kFire = 0x67;  // kFire: nicht unter Wasser
int bolt(const World& world, const Bolt& b);
// Die vier Schritte gegen den Endgegner, je ein Gegenstand
int boss_protection(const World& world);  // S1+0x78DA
int boss_binding(const World& world);     // S1+0x79C2
int boss_opening(const World& world);     // S1+0x7B2E
int boss_banishing(const World& world);   // S1+0x7C40

// S1+0x7044: bereiten Zauber der gewaehlten Figur sprechen, line 0 bis 4
void cast_spell(const World& world, const Choices& choices, int line);
// Zweiter Teil von S1+0x10BCE: Ladung eines Zauberstabs. charge: Bit 0 bis 14 in Wort +12, 16 bis 30 in Wort +14
int wand_spell(const World& world, const Choices& choices, int charge, int power);

// S1+0x100EA: Auswahltafel mit allen Lebenden; Ergebnis: wie viele
int offer_places(GameState& state);

}  // namespace bc
