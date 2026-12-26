#pragma once
// Grafikspeicher wie im Original: Puffer fuer Oberflaeche, Kachelsatz und Monster, dazu die Zeichentabellen
// aus dem Spielcode. Belege: re/notes/ansicht.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "formats/hunk.h"

namespace bc {

// RLE der Disketten 2 und 3: 0 = Ende, Bit 0 gesetzt = n Bytes kopieren, sonst Fuellbyte n-mal.
// Liest ab pos und setzt pos hinter das Endezeichen.
std::vector<std::uint8_t> unpack_rle(std::span<const std::uint8_t> data, std::size_t& pos);

class Graphics {
public:
    // Puffernummer = Stelle des Zeigers in der Anzeigestruktur des Originals (A5)
    static constexpr int kSprites = 0x38, kEffectShapes = 0x2C, kScratch = 0xAC, kWalls = 0xB0,
                         kDoorSide = 0xB8, kFountain = 0xC8, kEffectScripts = 0xE8;

    explicit Graphics(const GameProgram& program);

    // Alle Lader werfen std::runtime_error oder std::out_of_range bei beschaedigten Daten.
    void load_interface(std::span<const std::uint8_t> bcdfa);
    void load_tiles(std::span<const std::uint8_t> file, int set);     // 1 = bcdfx, 2 = bcdfy, 3 = bcdfz
    void load_monsters(std::span<const std::uint8_t> file, int map);  // 1 = bcdfb ... 13 = bcdfn

    void set_portraits(std::span<const std::uint8_t> portraits);      // aus dem Spielstand, 0x900 Bytes

    int map() const { return map_; }            // zuletzt geladene Karte 1..13
    int tile_kind() const { return tile_kind_; }  // 0..2, waehlt Tabellen (+0x21FCE)

    std::span<const std::uint8_t> buffer(int slot) const { return buffers_.at(index(slot)); }
    std::span<std::uint8_t> buffer(int slot) { return buffers_.at(index(slot)); }

    // Tabellen: Offset im Spielcode S1. Das Original legt dort auch Zwischenwerte ab.
    std::uint8_t u8(std::size_t at) const { return code_.at(at); }
    std::uint16_t u16(std::size_t at) const { return static_cast<std::uint16_t>(u8(at) << 8 | u8(at + 1)); }
    std::int16_t i16(std::size_t at) const { return static_cast<std::int16_t>(u16(at)); }
    std::uint32_t u32(std::size_t at) const { return static_cast<std::uint32_t>(u16(at)) << 16 | u16(at + 2); }
    void set8(std::size_t at, std::uint8_t value) { code_.at(at) = value; }
    void set16(std::size_t at, std::uint16_t value);
    void set32(std::size_t at, std::uint32_t value);

private:
    static std::size_t index(int slot);
    std::size_t load(std::span<const std::uint8_t> file, std::size_t directory);

    std::vector<std::uint8_t> code_;
    std::array<std::vector<std::uint8_t>, 47> buffers_;
    int map_ = 0;
    int tile_kind_ = 0;
};

// Bytes spiegeln: aus w/8 Bytes je Zeile die Zeile rueckwaerts
void mirror_rows(std::span<const std::uint8_t> from, std::span<std::uint8_t> to, std::size_t bytes_per_row, std::size_t rows);

// Farben des Spielbildschirms aus dem Spielcode; ramp waehlt die Steinfarbe (var::ColorRamp)
inline constexpr int kRampCount = 12;
using DungeonColors = std::array<std::uint16_t, 32>;  // Amiga-Farben 0x0RGB
DungeonColors load_dungeon_colors(std::span<const std::uint8_t> code, int ramp);

}  // namespace bc
