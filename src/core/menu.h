#pragma once
// Menues des Hauptprogramms BlackCrypt: Hauptmenue, Spielmenue, Speichern, Laden, Konfiguration, Textseiten.
// Belege: re/notes/menues.md
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bc {

// Inhalt von Configuration.dat, 8 Bytes
struct Configuration {
    std::array<std::uint8_t, 6> keys{0x4D, 0x4C, 0x4F, 0x4E, 0x46, 0x5F};  // wie Controls::keys
    std::uint8_t hard_disk = 0;        // im Port immer wie 1: fuenf Spielstaende, kein Diskettenwechsel
    std::uint8_t item_as_pointer = 0;  // Gegenstand am Mauszeiger ersetzt den Pfeil

    static constexpr std::size_t kSize = 8;
    std::array<std::uint8_t, kSize> bytes() const;
    void set(std::span<const std::uint8_t> file);  // zu kurze Dateien aendern nur den Anfang, wie Read im Original
};

// Bild der Menues: 6 Ebenen zu 320x200, Schrift und Rahmen aus dem Programm
class MenuPicture {
public:
    static constexpr int kWidth = 320, kHeight = 200;

    explicit MenuPicture(std::vector<std::uint8_t> code) : code_(std::move(code)) {}  // S1 von BlackCrypt

    void clear() { planes_.fill(0); }
    void heading(std::string_view text, int row);  // +0xBCC: mittig
    void line(std::string_view text, int row);     // +0xB56: mit Zeichen davor ab Spalte 9
    void frame();                                  // +0x2442
    void brighten();                               // +0x2790: ein Schritt von 16
    void darken();                                 // +0x2712
    std::string text(std::size_t at) const;

    std::span<const std::uint8_t> planes() const { return planes_; }
    std::span<const std::uint16_t, 32> colors() const { return colors_; }
    std::vector<std::uint32_t> to_argb(int mouse_x, int mouse_y, std::span<const std::uint8_t> arrow) const;  // arrow: 16 breit, 0 = leer

private:
    static constexpr std::size_t kRow = 40, kPlane = kRow * 200;
    void letter(int column, int row, int number);  // +0x23DE

    std::vector<std::uint8_t> code_;
    std::array<std::uint8_t, 6 * kPlane> planes_{};
    std::array<std::uint16_t, 32> colors_{};
};

// Fenster oder Test: zeigt das Bild und liefert die Eingaben
class MenuHost {
public:
    struct Click { int x, y; };
    virtual ~MenuHost() = default;
    virtual void frame(const MenuPicture& picture) = 0;       // 1/50 s zeigen
    virtual Click click(const MenuPicture& picture) = 0;      // auf die linke Maustaste warten
    virtual std::uint8_t key(const MenuPicture& picture) = 0;  // auf eine Taste warten (Amiga-Nummer)
};

class Menus {
public:
    enum Which { Main = 1, Game = 2, Save = 3, Load = 4, Failed = 6 };
    static constexpr int kCancel = 6;  // letzte Zeile von Save und Load

    Menus(std::vector<std::uint8_t> code, MenuHost& host) : picture_(std::move(code)), host_(host) {}

    int show(Which which);                           // +0xF40: gewaehlte Zeile ab 1
    char slot(Which which);                          // Save oder Load: Buchstabe A bis E, 0 = abgebrochen
    // +0x14B4: Zeilen mittig ab Zeile 8, jede endet mit 0, nach der letzten noch eine 0. hint: "CLICK TO CONTINUE" darunter
    void page(std::string_view lines, bool hint);

    // +0x12E6: Konfigurationsmenue; die Datei lesen (leer = geht nicht) und schreiben (false = geht nicht) andere
    struct ConfigurationFile {
        std::function<std::optional<std::vector<std::uint8_t>>()> read;
        std::function<bool(const Configuration&)> write;
    };
    void configure(Configuration& config, const ConfigurationFile& file);

    // +0xE4A: angeklickte Zeile ab 1, 0 = daneben. count = 10: jeder Klick zaehlt
    static int row_at(int x, int y, int count);
    MenuPicture& picture() { return picture_; }

    int draw(Which which);                           // nur zeichnen; Ergebnis: Anzahl der Zeilen
    void draw_page(std::string_view lines, bool hint);
    void draw_configuration(const Configuration& config);

private:
    void open();   // +0xC2C: Rahmen, einblenden
    void close();  // +0xC3C: ausblenden, leeren
    int choose(int count);
    void choose_keys(Configuration& config);  // +0x103C

    MenuPicture picture_;
    MenuHost& host_;
};

}  // namespace bc
