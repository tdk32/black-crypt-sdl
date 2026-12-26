#pragma once
// Gruppenerstellung (Programm bcdfp): vier Figuren mit Bild, Namen und Eigenschaften, danach der erste Spielstand.
// Belege: re/notes/gruppe.md
#include <array>
#include <cstdint>
#include <deque>
#include <span>
#include <string>
#include <vector>

#include "core/canvas.h"
#include "formats/hunk.h"

namespace bc {

class Creation;

class CreationHost {
public:
    struct Input {
        int x, y;               // Mauszeiger im Bild
        bool left;              // linke Maustaste gedrueckt
        std::uint8_t key;       // Amiga-Nummer, Bit 7 = losgelassen, 0xFF = keine
    };
    static constexpr std::uint8_t kNoKey = 0xFF;
    virtual ~CreationHost() = default;
    virtual Input frame(const Creation& creation) = 0;  // 1/50 s zeigen, dann der Stand der Eingaben
};

class Creation {
public:
    static constexpr int kWidth = 320, kHeight = 200;
    static constexpr int kMouseX = 123, kMouseY = 70;  // hier steht der Zeiger zu Beginn

    Creation(GameProgram bcdfp, std::vector<std::uint8_t> bcdfo, CreationHost& host);

    void run();                                // +0x14DA bis +0x3F36: bis zum Knopf DONE

    // +0x102E: die beiden Dateien des neuen Spiels. bcdfs = 13 Kartenanfaenge, dann die Karten
    std::vector<std::uint8_t> characters(std::span<const std::uint8_t> bcdfs) const;
    static std::vector<std::uint8_t> dungeons(std::span<const std::uint8_t> bcdfs);

    // Texte fuer die Fehlerseiten des Hauptmenues, wie Menus::page sie erwartet
    std::string_view disk_write_protected() const;

    const Planes& shown() const { return pages_[shown_]; }
    bool waiting() const { return waiting_; }  // jetzt gelten Eingaben; vorher gehen sie verloren
    unsigned flips() const { return flips_; }  // Bildwechsel bisher
    std::span<const std::uint16_t, 32> colors() const { return colors_; }
    // Farbe 0x13 wechselt in den sieben Zeilen der Namen, der Strich blinkt
    struct Cursor {
        static constexpr int kColor = 0x13, kLines = 7;
        bool on = false;
        bool placed = false;     // im ersten Bild stehen alle sieben Farben noch in derselben Zeile, alle dunkel
        int line = 0x51 - 0x28;  // erste Bildzeile
        std::array<std::uint16_t, kLines> colors{};
    };
    const Cursor& cursor() const { return cursor_; }
    std::vector<std::uint32_t> to_argb(int mouse_x, int mouse_y, std::span<const std::uint8_t> arrow) const;  // arrow wie bei MenuPicture

private:
    struct Event { bool key; int code, x, y; };

    // Zahlen im Datenteil, Offset ab S2
    std::uint16_t u16(std::size_t at) const;
    void set16(std::size_t at, std::uint16_t value);
    std::size_t person(int k) const;
    std::uint16_t stat(int k, int number) const;
    std::string name(int k) const;

    Planes& page() { return pages_[1 - shown_]; }
    void picture(int number, int x, int y);    // +0x3886
    void portrait(int number, int x, int y);   // +0x38A4
    void text(const std::string& line, int x, int y);  // +0x342A
    void flip();                               // +0x3572
    void copy() { page() = shown(); }          // +0x3A54
    void show() { place_ = person_, flip(), copy(); }
    void vblank();                             // +0x26EE
    void fade(bool rising);                    // +0x3F36
    void blink(bool bright);

    void draw_all();                           // +0x14DA
    void draw_gallery(int k);                  // +0x1668: neun Bilder zur Auswahl
    void draw_portrait(int k);                 // +0x16CA
    void draw_name(int k, bool cursor);        // +0x1BEC
    void draw_stat(int k, int number);         // +0x1AD2
    void choose_person(int k);                 // +0x176A
    void click(const Event& e);
    void press(int code);
    void change_stat(int number, int by);      // +0x196E, +0x1A1E
    void rename(const std::string& name);

    std::vector<std::uint8_t> code_, data_, pictures_;
    CreationHost& host_;
    std::array<Planes, 2> pages_;
    std::size_t shown_ = 0;
    unsigned flips_ = 0;
    std::array<std::uint16_t, 32> colors_{};
    Cursor cursor_;
    int place_ = -1;            // +0x42C: beim naechsten Bildwechsel den Strich zu dieser Figur
    bool flipping_ = false;     // +0x3E5
    bool odd_ = false;          // +0x459
    std::uint16_t frames_ = 0, blink_left_ = 30;
    bool bright_ = false;
    std::size_t cycle_;         // +0x438: naechste Farbe
    bool listening_ = false, waiting_ = false, was_left_ = false;
    std::uint8_t shift_ = 0;    // +0xCA
    std::deque<Event> events_;
    int person_ = 0;            // A4-0x71CC
};

}  // namespace bc
