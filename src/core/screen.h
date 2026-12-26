#pragma once
// Der ganze Spielbildschirm: zwei Flaechen zu 320x200 (angezeigt und in Arbeit) und die Bausteine, aus denen das
// Original seine Paneele zusammensetzt. Belege: re/notes/paneele.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "core/canvas.h"
#include "core/wizard_map.h"
#include "formats/graphics.h"

namespace bc {

class Screen {
public:
    static constexpr int kWidth = 320, kHeight = 200;

    explicit Screen(Graphics& graphics) : g(graphics) {}

    Canvas& back() { return pages_[back_]; }
    const Canvas& back() const { return pages_[back_]; }
    Canvas& front() { return pages_[1 - back_]; }
    const Canvas& front() const { return pages_[1 - back_]; }

    void flip() {  // +0x203A0: Arbeitsflaeche zeigen, sobald der Strahl oben ist
        if (before_flip) before_flip(true);
        back_ = 1 - back_;
    }
    void flip_and_pause() {  // in Bildfolgen: Das Warten auf den Strahl ist hier die Pause danach
        if (before_flip) before_flip(false);
        back_ = 1 - back_;
        pause();
    }
    // Der Amiga braucht zum Zeichnen Zeit: Hier wartet die Plattform sie ab; leer = sofort
    std::function<void(bool)> before_flip;  // false: nur volle Bilder abwarten, den Rest uebernimmt die Pause
    Work view_work;                   // Ansichten, gezeichnet auf eigener Flaeche
    Work take_work();                 // alles seit dem letzten Aufruf
    void flip(int colors) { flip(); color_mode = colors; book_frame = 0, book_closing = false; }  // +0x231FC
    // Gezeigtes in die Arbeitsflaeche uebernehmen
    void copy_view() { back().copy_from(front(), 0, 0, 26, 140); }        // +0x249DA
    void copy_sheet() { back().copy_from(front(), 26, 0, 14, 144); }      // +0x24A1A
    void copy_panel() { back().copy_from(front(), 0, 142, 40, 58); }      // +0x24A34
    void copy_all() { back().copy_from(front(), 0, 0, 40, 200); }         // +0x24A4E
    void copy_sheet_and_panel() { copy_sheet(), copy_panel(); }           // +0x249F4
    void unroll();                                                        // +0x2376C: rechte Seite zeilenweise zeigen
    // Wartet einen Bildwechsel (1/50 s) und zeigt den Stand, fuer Bildfolgen; leer = sofort weiter
    std::function<void()> wait_frame;
    void pause() const { if (wait_frame) wait_frame(); }
    std::function<void(int)> sound;  // Geraeusch mitten in einer Bildfolge, auf beiden Seiten voll laut

    // Bilder und Listen aus den Tabellen des Spielcodes, Angaben als Offset in S1
    void sprite(std::size_t blit, int x, int y) { back().sprite(blit, x, y); }
    void sprite(std::size_t blit) { back().sprite(blit); }
    void sprites(std::size_t list);  // +0x23212: Bild, x, y; Ende mit 0
    void box(std::size_t at);        // +0x2139E: x, y, Breite, Hoehe, Farbe
    void boxes(std::size_t list);    // +0x21388: Ende mit negativem x

    // Texte. Kleine Schrift 4x5 in einer Farbe, grosse 8x8 mehrfarbig.
    void text(std::string_view what, int x, int y, int color);  // +0x20010 und +0x20082, auch +0x20110
    void big_text(std::string_view what, int x, int y);         // +0x20218

    // Gegenstaende, gfx = Bildnummer des Gegenstands
    void symbol(std::size_t number, int x, int y);                   // +0x20750
    void item(int gfx, int x, int y);                                // +0x205D4, 0 = leer
    void item(int gfx, int x, int y, int step) { symbol(static_cast<std::uint16_t>(symbol_of(gfx) + step), x, y); }  // +0x20674
    void key(int gfx, int x, int y);                                 // +0x2069E
    void large_item(int gfx, int x, int y);                          // +0x208C2
    void empty_hand(int kind, int x, int y);                         // +0x2062C
    void busy(int x, int y);                                         // +0x23E9C
    void portrait(int which, int x, int y);                          // +0x2482A, 0 bis 3 Figuren, 4 bis 7 Schaden
    void portrait_corner(int which, int x, int y);                   // +0x24092
    void armour(int number);                                         // +0x2083A: auf der Brust der Figur
    void worn(int gfx);                                              // +0x2080A
    // Jedes Bild (1/50 s): Zeichen im Paneel toter Figuren (+0x1EB88), Aufblaettern des Zauberbuchs (+0x1EA66)
    // Ergebnis: Das Buch ist gerade zugeklappt (Ereignis 0x400 des Originals)
    bool next_frame();
    void turn_book() { book_closing = true, book_frame = 0; }        // +0x247B8: Seite nach unten wegziehen
    bool book_moves() const;
    int symbol_of(int gfx) const;                                    // Tabelle +0x26EF2

    // Groessere Stuecke
    void clear_sheet();                   // +0x24ADE: rechts
    void clear_panel();                   // +0x24B2E: unten
    void backdrop();                      // +0x25C76: Steintafel rechts
    void stone(int row);                  // +0x236BA: niedrigere Steintafel ab dieser Zeile
    void leader(int place, bool on);      // +0x234C8: Kennzeichen des Anfuehrers
    void book_tabs(int page);             // +0x2478A
    void trunk(bool full);                // +0x23EFC: grosser Platz fuer die Truhe
    void tablet();                        // +0x2364C: Steintafel fuer Texte statt der Zauber
    void arrow(int which);                // +0x23230: Pfeilfeld, which gedrueckt (-1 = keiner)

    Graphics& g;
    // Was sonst noch in der Anzeigestruktur des Originals steht
    bool pointer_off = false;          // +0x1F7F0: kein Mauszeiger, waehrend der ganze Bildschirm wechselt
    int color_mode = 1;                // +0x490: 1 Gruppe, 2 Figur, 3 Zauberbuch
    int book_colors = 0;               // Figur, deren Farben im Zauberbuch gelten
    int book_frame = 0;                // Bilder seit dem Aufschlagen des Buchs
    bool book_closing = false;
    int book_top() const;              // Strahlzeile, ab der die Buchseite zu sehen ist
    int compass = 4;                   // +0x4A2: Richtung oder 4 = aus
    std::array<bool, 4> fallen{};      // +0x49E: Platz mit toter Figur
    Fade fade;                         // Farben des Spielbildschirms
    std::optional<WizardMap> map;      // Karte der Zauberersicht statt des Spiels
    struct Bubble {                    // Luftblase unter Wasser, 16x5 Punkte (+0x1EE12)
        bool on = false;
        int x = 0, y = -1, wait = 0, phase = 0;
    } bubble;
    int regions = 0;                   // +0x1FF9C: gueltige Mausbereiche (Anfang der Liste, A4-Offset)

private:
    std::array<Canvas, 2> pages_{Canvas(g), Canvas(g)};
    std::size_t back_ = 1;
    unsigned frame_ = 0;
};

// +0x28012: Zahl in so vielen Stellen, vorn Leerzeichen; 0 Stellen = so lang wie noetig
std::string number_text(int digits, std::uint32_t number);

}  // namespace bc
