#pragma once
// Paneele des Spielbildschirms: Gruppe, Inventar, Charakterbogen, Zauberbuch. Belege: re/notes/paneele.md
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include "core/game_state.h"
#include "core/party.h"
#include "core/screen.h"
#include "core/transitions.h"
#include "core/viewport.h"
#include "core/world.h"

namespace bc {

// Mauszeiger: Pfeil, 16 breit und 18 hoch, Farbnummern 16 bis 31, 0 = durchsichtig
std::vector<std::uint8_t> mouse_arrow(const Graphics& g);

class Panels {
public:
    Panels(GameState& state, Screen& screen) : s(state), screen_(screen) {}

    // Fuehrt aus, was die Regeln anzeigen lassen. false = gehoert nicht zu den Paneelen oder zur Ansicht.
    bool handle(Open what, std::initializer_list<std::int32_t> arguments);

    void view(bool step);                         // +0x02D46; step: nach Schritt oder Drehung sofort zeigen
    void party(bool hands_only, bool show);       // +0x148C8
    void inventory(bool part, int pick);          // +0x14DAC; part: nur in die Arbeitsflaeche, ohne Behaelter
    void pouches(bool pick);                      // +0x15102; pick: ersten vollen Behaelter oeffnen
    void pouch_content();                         // +0x11FDC
    void book_page();                             // +0x152D8
    void book(bool hidden, bool copy);            // +0x1546C
    void character_sheet(bool part);              // +0x154C2
    void choose(int k);                           // +0x0FDD8: Figur im Feld rechts, 4 = nur neu zeichnen
    void status(int k, int place);                // +0x0FD40
    void vitals(int k, bool show);                // +0x170A8
    void hand_item(int id, int x, int y);         // +0x03EBE
    void hand_item_busy(int id, int x, int y);    // +0x03FF2
    void compass(int direction, bool draw);       // +0x23CF4

    const View& last_view() const { return view_; }

    struct Point { int x, y; };
    Point region(int list, int number) const;        // linke obere Ecke eines Mausbereichs
    int health(int k) const;
    void mouse(int list);                            // +0x1FF9C: diese Mausbereiche gelten ab jetzt
    int area(int x, int y, bool right_button) const;  // Nummer des Bereichs oder kNoArea
    void ring(int gfx);                              // +0x20718
    void weight(int used);                           // +0x24272
    void label(const std::string& text, int x, int y);  // Beschriftung im Feld rechts
    void spell_name(int spell, int line);            // bereiter Zauber im Feld rechts
    void clear_view();                               // +0x230A0
    void slide_buttons(bool camp);                   // +0x23D4E: Pfeile gegen das Lagerfeld tauschen
    void party_frame();                              // +0x23306
    void buttons();                                  // +0x23736
    void pick_frame();                               // +0x10852, Bildteil: Auswahl eines Platzes
    void turn_book();                                // +0x247B8
    int engraved(std::uint32_t text, int lines, int y);  // Zeilen auf der Steintafel, Ergebnis: naechste Zeile
    int purpose = 0;                                 // Auswahltafel fuer Zauber: Text der dritten Zeile
    void parchment();                                // +0x24428: leere Schriftrolle
    void written(const std::string& text, int y);    // mittig darauf
    void unroll_parchment();                         // +0x24468
    void scroll(int entry);                          // beschriebene Rolle, entry = {Zeilen, Zeiger}
    std::string code_text(std::size_t offset) const;  // Text im Spielcode
    std::string pointed_text(int a4) const;          // Zeiger im Variablenbereich auf einen Text im Spielcode
    bool next_frame();                               // jedes Bild; true = Ereignis BookTurned
    Transitions& transitions() { return transitions_; }
    void bubbles(bool on);                           // +0x1EEB8: Luftblasen; verbraucht eine Zufallszahl

    // Text einer Meldung: GameState::text, dann der aus dem Spielcode
    std::string message(int offset);
    std::string announcement(std::initializer_list<std::int32_t> arguments);  // Open::Announce

    // Gegenstand am Mauszeiger: 24x24 Punkte, Farbnummern 16 bis 31, 0 = durchsichtig; leer = keiner
    const std::vector<std::uint8_t>& cursor() const { return cursor_; }

private:
    std::string string_at(int a4) const;             // Text im Variablenbereich
    void face(int k, Point at);                      // Portraet oder Schaden mit Zahl
    void set_cursor(int gfx, int step, bool key);
    void damage_number(Point at, int kind, std::uint16_t amount);
    void shadowed(const std::string& text, int x, int y, int color);  // auf dem Charakterbogen
    void draw_compass();
    void fallen_member(int place);
    void fallen_name(int k, int place);              // Tote: Grabplatte mit Namen und Totenkopf
    void character_died(int k, bool was_active);
    void name_boxes();                               // leert Name und Zauberliste rechts
    void name_plate(int k, int look);
    void figure(int k, int group);                   // +0x241BC und +0x24340
    void figure_buttons(int k);
    void bar(int which, int percent);
    void portrait_corners();

    GameState& s;
    Screen& screen_;
    Graphics& g = screen_.g;
    Transitions transitions_{screen_, s.random};
    View view_;
    std::string number_;   // zuletzt mit FormatNumber erzeugter Text
    std::optional<Point> damage_at_;  // letztes Schadens- oder Trefferbild, die Zahl dazu folgt mit FormatNumber
    int damage_kind_ = 0;             // 0 = Treffer im Angriffsfeld
    std::vector<std::uint8_t> cursor_;
    std::vector<MouseArea> areas_;
};

}  // namespace bc
