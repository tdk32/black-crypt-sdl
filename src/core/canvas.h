#pragma once
// Zeichenflaeche der 3D-Ansicht: 6 Bitebenen und die Kopierwege des Originals (Blitter und CPU).
// Belege: re/notes/ansicht.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "formats/graphics.h"

namespace bc {

inline constexpr int kViewWidth = 208;
inline constexpr int kViewHeight = 140;
using ViewPixels = std::array<std::uint8_t, kViewWidth * kViewHeight>;  // Farbnummern 0..63

// Was der Amiga beim Zeichnen zu tun hat. Daraus rechnet core/pace.h die Zeit, die er dafuer braucht.
struct Work {
    std::uint32_t views = 0;          // ganze Ansichten
    std::uint32_t blits = 0;          // Bilder mit Maske, je 6 Ebenen
    std::uint32_t masked = 0;         // ... Woerter ueber alle Ebenen
    std::uint32_t moved = 0;          // Woerter, die der Blitter zwischen den Bildflaechen kopiert
    std::uint32_t copies = 0;         // volle Bilder, kopiert die CPU
    std::uint32_t copied = 0;         // ... Woerter ueber alle Ebenen
    std::uint32_t mirrored = 0;       // Bytes, die die CPU spiegelt
    std::uint32_t recolored = 0;      // Bytes je Ebene, die die CPU umfaerbt (tote Monster)
    std::uint32_t dotted = 0;         // Punkte und Flaechen, die die CPU setzt, in Zeilen zu 16 Punkten

    void add(const Work& other);
    std::uint32_t micros() const;     // so lange braucht ein A500 dafuer, siehe re/notes/tempo.md
};

// Sechs Bitebenen zu 320x200. Ueber den rechten Rand hinaus geht es wie im Original in der naechsten Zeile weiter.
class Planes {
public:
    void clear() { for (auto& one : planes_) one.assign(one.size(), 0); }
    void fill(int x, int y, int width, int height, int color);  // +0x2139E
    void dot(int x, int y, int color) { set(x, y, color); }
    // Bild aus 6 Ebenen hintereinander, Zeilen zu row Bytes; cover: Maske mit gleichen Zeilen, leer = ganz decken
    void stencil(std::span<const std::uint8_t> image, std::size_t row, std::span<const std::uint8_t> cover, std::size_t cover_row,
                 int x, int y, int width, int height);
    std::span<std::uint8_t> plane(std::size_t p) { return planes_.at(p); }  // 40 Bytes je Zeile
    std::span<const std::uint8_t> plane(std::size_t p) const { return planes_.at(p); }
    std::vector<std::uint8_t> all_pixels() const;  // 320x200
    Work work;

protected:
    static constexpr int kRow = 40, kRows = 200;
    static constexpr std::size_t kPlane = kRow * kRows;
    void set(int x, int y, int color);

    std::array<std::vector<std::uint8_t>, 6> planes_ = [] {
        std::array<std::vector<std::uint8_t>, 6> p;
        for (auto& one : p) one.resize(kPlane);
        return p;
    }();
};

class Canvas : public Planes {
public:
    explicit Canvas(Graphics& graphics) : g_(graphics) {}

    void clear_rows(int first, int count);
    // Volle Bilder in 6 Ebenen: from = Offset im Puffer, at = Zieloffset im Bild, Zeilen zu 40 Bytes
    void copy(int slot, std::size_t from, std::size_t at, std::size_t row_bytes, std::size_t rows, bool mirrored = false,
              std::size_t picture_rows = 0);  // picture_rows: Hoehe im Puffer, wenn sie von rows abweicht
    // Mit Deckmaske (28-Byte-Beschreibung in den Tabellen): an x/y, oder wo die Beschreibung es angibt
    void sprite(std::size_t blit, int x, int y);
    void sprite(std::size_t blit);
    void sprite_mirrored(std::size_t blit);  // vorher spiegeln, wenn die Beschreibung es verlangt (+0x24C00)
    // Tote Monster: Umfaerben nach Tabelle +0x27FCE, dann wie sprite (+0x22B8A)
    void sprite_recolored(std::size_t blit, int x, int y);
    // 18-Byte-Beschreibung relativ zu +0x1D9E6: Bild ohne Maske (+0x24F0A)
    void piece(std::size_t offset);
    // Eine Zeile eines Bildes mit Maske (+0x22AE4), fuer gestauchte Bilder
    void sprite_row(std::size_t blit, int row, int x, int y);
    // Einzelbild eines Effekts, 16x16 mit Maske (+0x25B06); watery: nur jeder zweite Punkt, im Wechsel der Zeilen
    void effect(int shape, int frame, int x, int y, bool watery = false);
    // 16 Punkte breites Schachbrettmuster (+0x21236)
    void checker(int x, int y, int height, int color);
    // Wasser: jeder vierte Punkt in Farbe 0x13 (+0x212EC)
    void water();

    // Bausteine der Paneele
    struct Part {  // Bild in Puffer slot ab from, Zeilen zu row Bytes; Ebenen lueckenlos hintereinander
        int slot;
        std::size_t from, row;
    };
    void stencil(const Part& image, const Part* mask, int x, int y, int width, int height);
    void byte(std::size_t plane, std::size_t at, std::uint8_t value) { planes_.at(plane).at(at) = value; }
    // Rechteck aus einer anderen Flaeche, x und Breite in Bytes (+0x2494A)
    void copy_from(const Canvas& other, std::size_t x, std::size_t y, std::size_t bytes, std::size_t rows);
    void put(const ViewPixels& view);

    ViewPixels pixels() const;

private:
    struct Masked {
        std::span<const std::uint8_t> source;
        std::ptrdiff_t mask, data, plane, step;  // Anfang von Maske und Daten, Ebenenabstand, Zeilenabstand
        int words, rows, shift;
        unsigned first_word;
        std::ptrdiff_t at, row;  // Ziel und Zeilenabstand im Bild
    };
    void draw(const Masked& m);
    void draw_clipped(std::size_t blit);

    Graphics& g_;
};

}  // namespace bc
