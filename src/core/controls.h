#pragma once
// Bedienung: Hauptschleife des Spiels und was Klicks und Tasten auf jedem Bildschirm tun.
// Belege: re/notes/bedienung.md
#include <array>
#include <cstdint>

#include "core/panels.h"
#include "core/screen.h"
#include "core/spells.h"
#include "core/world.h"

namespace bc {

struct Input {
    enum Kind { Tick = 1, Left = 2, Right = 4, Key = 8, RightOutside = 0x80, BookTurned = 0x400, Timer = 0x800 };
    int kind = Tick;
    int code = 0;      // Taste (Amiga-Nummer) oder Zeitgeber
    int x = 0, y = 0;  // Maus, 320x200
};

// Woher die Eingaben kommen: Fenster, Aufzeichnung oder Test. Auch Auswahltafeln warten hier auf die naechste.
class InputSource {
public:
    virtual ~InputSource() = default;
    virtual Input wait() = 0;     // +0x1FD06. Darf eine Ausnahme werfen, um das Spiel zu verlassen
    virtual void flush() {}       // +0x1FE12: wartende Klicks und Tasten verwerfen
    virtual void typing(bool) {}  // Raetsel: Tasten sind jetzt Buchstaben (Amiga-Nummern unter 0x46)
};

namespace key {
constexpr int Escape = 0x45, F1 = 0x50, F5 = 0x54;
}

class Controls {
public:
    Controls(const World& world, Panels& panels, Screen& screen, InputSource& input)
        : w(world), s(world.state), panels_(panels), screen_(screen), input_(input) {}

    void run();                       // +0xD6D8: bis var::Finished gesetzt ist
    void frame();                     // jedes Bild (1/50 s): Zeitgeber herunterzaehlen

    // Tasten fuer zurueck, vor, links, rechts, links drehen, rechts drehen (Konfiguration, +0x58)
    std::array<std::uint8_t, 6> keys{0x4D, 0x4C, 0x4F, 0x4E, 0x46, 0x5F};
    // Zeitgeber in Bildern: 1 = Tastensperre, 2 = gedrueckter Pfeil. Abgelaufen meldet die Quelle Input::Timer.
    std::array<std::uint16_t, 10> timers{};
    std::array<bool, 10> expired{};
    // Fragen zum Handbuch (Kopierschutz). false: gelten beim Anklicken sofort als beantwortet, kein Originalverhalten
    bool ask_manual = true;

private:
    void next();                      // naechste Eingabe nach var::EventKind ...
    void dispatch();
    void show_party() { panels_.party(false, true); }
    void show_inventory() { panels_.inventory(false, 1); }
    void switch_screen();             // Rechtsklick daneben
    void close_dialog();              // Tafel weg

    void press(int finish);           // +0xD93E
    void press_queued();              // +0xD9E0
    void act_on_key(int finish);      // +0xDAB4
    void show_arrow(int which);       // +0xDA6C

    void party_click(int area);       // +0xE190
    void inventory_click(int area);   // +0xF0D6
    void book_click(int area);        // +0xF548
    void sheet_click(int area);       // +0xFC18
    void view_click(int area);        // +0xDC70

    void lead(int place);
    void tell_status(int k, int number);           // +0xE01E
    void prepare_spell(int line);
    void turn_page(int page, int number);

    // controls_items.cpp
    void swap_worn(int k, int group, int slot);    // +0xE56A
    void eat();                                    // +0xECF0
    void learn_page();                             // +0xF3A0
    void click_pouch(int number);                  // +0x12128
    void click_slot(int number);                   // +0x11D04
    void store(int number);                        // +0x128F6
    void take_page_or_open_book();

    // controls_camp.cpp
    int pick_place(bool restore);                  // +0x10852, 4 = keiner
    void swap_places();                            // +0x1017E
    void rest();                                   // +0x1038E
    void party_again();                            // Gruppenpaneel neu, ohne die rechte Seite

    int wizard_map();                              // +0x3B94: angeklicktes Feld als x << 8 | y oder 0 (controls_map.cpp)

    // controls_magic.cpp
    Choices choices();
    void cast(int line);                           // +0x7044
    bool use_wand(std::uint16_t item);             // +0x10BCE: Ladung waehlen und ausloesen

    // controls_texts.cpp
    int show_text(int entry, bool answer);         // +0x15C36, Ergebnis: Zeile des Eingabefelds
    void read_plaque(bool by_magic);               // +0x15D82
    void answer_riddle();                          // +0x15F4C
    void read_scroll();                            // +0x163E6
    void use_eye();                                // +0x16502: Ort ansagen oder Steintafel anwenden

    void say(int text, int color) { w.call(Open::ShowMessage, {text, color, 0x12}); }
    int event(int what) const { return static_cast<std::int16_t>(s.u16(what)); }
    int shown() const { return s.u16(var::ShownCharacter); }
    std::uint16_t held() const { return s.u16(var::CursorItem); }
    void hold(std::uint16_t item) { s.set16(var::CursorItem, item); }

    const World& w;
    GameState& s;
    Panels& panels_;
    Screen& screen_;
    InputSource& input_;
};

}  // namespace bc
