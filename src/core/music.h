#pragma once
// Musik in Intro und Abspann: Module im Format MMD0 (MED), Spieler nach bcdfq +0xAD4. Belege: re/notes/intro.md
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "core/mixer.h"

namespace bc {

class Music {
public:
    static constexpr std::uint32_t kSilence = 4;  // so viele Nullen liegen im Tonspeicher vor dem Modul
    static constexpr int kTimerClock = 709379;    // Takte des CIA je Sekunde (PAL)

    explicit Music(std::span<const std::uint8_t> module);  // wirft std::runtime_error, wenn es kein MMD0 ist

    void begin(Paula& paula);        // +0x11EC
    void follow(const Music& before) { tracks_ = before.tracks_; }  // vor begin(): Die Spuren behalten ihren Stand
    void tick(Paula& paula);         // +0xAD4: jeder Zeitgeber-Interrupt; haelt die Stimmen mit neuen Noten an
    void start(Paula& paula);        // +0x86A: startet sie, im Original kDelay Sekunden spaeter
    static constexpr double kDelay = 0.0018;  // Warteschleife +0x834 und Rechenzeit, in WinUAE gemessen (1,3 bis 2,2 ms)
    void fade(Paula& paula);         // +0x314: ein Bild von 106 beim Ausblenden
    int timer() const { return kTempo / tempo_ + 1; }  // Takte bis zum naechsten tick
    int command(std::size_t track) const { return tracks_.at(track).command; }

private:
    static constexpr int kTempo = 470000;
    static constexpr std::size_t kTracks = 4;

    std::uint8_t u8(std::size_t at) const;
    std::uint16_t u16(std::size_t at) const { return static_cast<std::uint16_t>(u8(at) << 8 | u8(at + 1)); }
    std::uint32_t u32(std::size_t at) const { return static_cast<std::uint32_t>(u16(at)) << 16 | u16(at + 2); }
    void row(Paula& paula);
    void note(Paula& paula, std::size_t channel, int pitch);  // +0x74E

    struct Track {
        std::uint8_t instrument = 0, volume = 0, command = 0, value = 0;
        int loudness = 0;               // +0x10: Lautstaerke der Spur, 256 = voll
        std::uint32_t loop = 0;         // danach endlos: Stelle und Laenge in Worten
        std::uint16_t loop_words = 0;
        bool started = false;
    };
    std::array<Track, kTracks> tracks_{};
    std::vector<std::uint8_t> data_;
    std::size_t song_ = 0, blocks_ = 0, samples_ = 0;
    int tempo_ = 1, speed_ = 1, counter_ = 0, row_ = 0, position_ = 0;
};

// Ein Modul zu Ton machen, unabhaengig von der Zahl der Bilder
class Jukebox {
public:
    void play(const Music& music);
    void fade() { fading_ = 106; }
    void stop();
    bool active() const { return !music_.empty(); }
    void render(std::span<float> out, int rate);  // wie Paula::render

private:
    std::vector<Music> music_;  // keins oder eins
    Paula paula_;
    double until_tick_ = 0, until_start_ = 0, until_frame_ = 0;  // Sekunden
    bool waiting_ = false;                        // angehaltene Stimmen sind noch zu starten
    int fading_ = 0;
};

}  // namespace bc
