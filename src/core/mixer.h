#pragma once
// Tonausgabe: die vier Kanaele des Amiga (Paula) und die Tonroutinen des Spiels. Belege: re/notes/ton.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/game_state.h"

namespace bc {

// Vier Kanaele, die Speicherbloecke mit 8-Bit-Werten endlos wiederholen. 0 und 3 links, 1 und 2 rechts.
class Paula {
public:
    static constexpr double kClock = 3546895.0;  // Takte je Sekunde (PAL)
    struct Registers {
        std::uint32_t at = 0;                        // Byte im Speicher
        std::uint16_t words = 0, period = 0, volume = 0;
        bool on = false;                             // DMA
        bool operator==(const Registers&) const = default;
    };

    std::vector<std::uint8_t> memory;

    void start(std::size_t channel);                 // DMA an: Anfang und Laenge gelten ab sofort ...
    void stop(std::size_t channel);
    Registers& operator[](std::size_t channel) { return registers_.at(channel); }  // ... spaetere Aenderungen erst beim Wiederholen
    const Registers& operator[](std::size_t channel) const { return registers_.at(channel); }

    struct Position { std::uint32_t at, bytes; };    // naechstes Byte und wie viele bis zum Wiederholen
    Position position(std::size_t channel) const { return {voices_.at(channel).at, voices_.at(channel).left}; }

    // Links und rechts abwechselnd, -1 bis 1
    void render(std::span<float> out, int rate);

private:
    struct Voice {
        std::uint32_t at = 0, left = 0;  // naechstes Byte, Bytes bis zum Wiederholen
        double wait = 0;                 // Takte bis dahin
        float value = 0;
    };
    float next(std::size_t channel, double ticks);

    std::array<Registers, 4> registers_{};
    std::array<Voice, 4> voices_{};
    struct Side { double smooth = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0; };  // Speicher der beiden Tiefpaesse
    std::array<Side, 2> sides_{};
};

// Geraeusche des Spiels: Auftraege, die das Original in jedem Bildwechsel an die Tonkanaele weitergibt (+0x1EEF0)
class Mixer {
public:
    // code: Spielcode mit den Tabellen, samples: Puffer 0x28 (Klaenge aus bcdfa, ab 0x70AE die der Monster)
    void load(std::span<const std::uint8_t> code, std::span<const std::uint8_t> samples);

    void play(int number, int volume, int channel);  // +0x26C64
    void step(int gfx, int volume, int channel);     // +0x26CEE: Monster geht
    void cry(int gfx, int volume, int channel);      // +0x26E44: Monster greift an
    // +0x4AE: Geraeusch 0 bis 13 auf beiden Seiten, mit Ort je nach Lage zur Gruppe
    void play(const GameState& state, int number, bool at_place, int x, int y);
    void frame();                                    // jeder Bildwechsel (1/50 s)
    void silence();                                  // alles aus

    Paula paula;
    static constexpr std::uint32_t kSilence = 0;     // Stelle der Stille im Speicher, dahinter die Klaenge
    static constexpr std::uint32_t kSamples = 64;

private:
    void monster(std::size_t table, int gfx, int volume, int channel);
    void set(std::size_t entry, int volume, int channel);
    std::uint16_t word(std::size_t at) const;

    struct Order {
        int state = -1;  // 2 = anhalten, 1 = starten, 0 = danach Stille wiederholen
        std::size_t entry = 0;  // Tabelleneintrag: Stelle, Laenge in Worten, Periode
        std::uint16_t volume = 0;
    };
    std::array<Order, 4> orders_{};
    std::vector<std::uint8_t> code_;
};

}  // namespace bc
