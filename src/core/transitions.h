#pragma once
// Uebergaenge der Ansicht und des ganzen Bildschirms als Bildfolgen: Blenden, Tueren, Sturz, Treppen, Ruetteln.
// Jedes Bild steht 1/50 s (Screen::pause). Belege: re/notes/uebergaenge.md
#include "core/random.h"
#include "core/screen.h"

namespace bc {

class Transitions {
public:
    Transitions(Screen& screen, Random& random) : screen_(screen), random_(random) {}

    // Die Ansicht in der Arbeitsflaeche ersetzt die gezeigte
    void sparkle(bool quick = false);  // +0x237CE und +0x237E0: Punkt fuer Punkt, 16 Schritte oder 8
    void shake(bool blocked);        // +0x23958: 0 = lang, sonst kurz (Zauberfeld)
    void fall_out();                 // +0x23AC0: das Gezeigte rutscht nach oben weg, danach schwarz
    void fall_in();                  // +0x23B28: das Neue faellt herein und federt nach
    void door(int gfx, bool open);   // +0x262CC und +0x262C2
    void stairs();                   // +0x2658C: Zeile fuer Zeile in zufaelliger Folge; verbraucht Zufall des Spiels
    // Etwas bewegt sich vor der Ansicht in der Arbeitsflaeche; danach zeigen beide Flaechen sie wieder ohne es
    void throw_item(int gfx, int length, bool right);            // +0x219B6: Gegenstand fliegt 1 bis 6 Felder weit
    void shoot(int kind, int length, bool right);                // +0x21A78: 0 Pfeil, 1 Wurfpfeil
    void dissolve(int gfx, int distance, int quarter, int look);  // +0x227DA: besiegtes Monster sinkt zusammen
    void effect(int number, bool sheet, int x, int y, bool watery);  // +0x255DA; sheet: im Feld rechts statt in der Ansicht
    // Der ganze Bildschirm in 100 Kacheln
    void leave() { show(), screen_.pointer_off = true, cover(), fade(false); }  // Beginn von +0x1A68A und +0x3B94
    void fade(bool rising);          // +0x26936: alle Farben in 16 Stufen von Schwarz oder nach Schwarz
    void cover();                    // +0x26ADA: mit Steinen zudecken
    void stones();                   // +0x26BA0: lauter Steine in die Arbeitsflaeche
    void reveal();                   // +0x26BCC: die Arbeitsflaeche aufdecken, danach ist der Zeiger wieder da (+0x1A7C0)

private:
    void show() { screen_.flip_and_pause(); }  // +0x203A0 wartet auf den Bildwechsel
    void stone(int column, int row) { screen_.sprite(0x210DA, 32 * column, 20 * row); }
    void shift(const Canvas& from, int across);       // Ansicht seitlich versetzt, der Rand wird schwarz
    void drop(const Canvas& from, int down);          // Ansicht senkrecht versetzt

    struct Point { int x, y; };
    Point flight_at(int step, bool right) const;      // Bahn +0x21A48

    Screen& screen_;
    Random& random_;
};

}  // namespace bc
