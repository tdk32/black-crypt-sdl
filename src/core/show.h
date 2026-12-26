#pragma once
// Intro (Programm bcdfq) und Abspann (bcdfu): Bildfolgen mit Musik. Belege: re/notes/intro.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "core/music.h"
#include "formats/hunk.h"

namespace bc {

class Show;

class ShowHost {
public:
    struct Input { bool left = false, right = false; };  // gedrueckte Maustasten
    virtual ~ShowHost() = default;
    virtual Input frame(const Show& show) = 0;           // 1/50 s zeigen
    virtual void play(const Music&) {}                   // von vorn; bei jedem Aufruf ein neues Stueck
    virtual void fade_music() {}                         // in 106 Bildern leiser
    virtual void stop_music() {}
};

class Show {
public:
    static constexpr int kWidth = 320, kHeight = 200;
    static constexpr std::size_t kScreen = 48000;        // sechs Ebenen

    std::span<const std::uint8_t> screen() const { return std::span(memory_).first(kScreen); }
    std::span<const std::uint16_t, 32> colors() const { return colors_; }
    const Paula& paula() const { return paula_; }        // zum Vergleich; hoerbar macht es der ShowHost
    std::vector<std::uint32_t> to_argb() const;

protected:
    // program: S1 mit Tabellen und Texten, S2 mit der Musik; pictures: bcdfr oder bcdfv, der Reihe nach gelesen
    Show(GameProgram program, std::vector<std::uint8_t> pictures, ShowHost& host);
    ~Show() = default;

    static constexpr std::size_t kBack = 0xBB80;         // zweites Bild im Speicher

    std::uint16_t word(std::size_t at) const;
    virtual void music_tick() {}
    void frame();
    void frames(int count) { while (count-- > 0) frame(); }
    std::span<std::uint8_t> part(std::size_t from, std::size_t count);
    void read(std::size_t to, std::size_t count);
    void unpack(std::size_t to, std::size_t count);      // so viele gepackte Bytes lesen
    void copy(std::size_t from, std::size_t to, std::size_t count);
    void clear(std::size_t from, std::size_t count);
    void show_colors(std::size_t palette);
    void fade_in(std::size_t palette, bool falling = false);
    void fade_out();
    void play(std::size_t module);
    void fade_music();
    void stop_music();
    int accent() const { return music_ ? music_->command(3) : 0; }
    // Ein Schritt der Rasterblende: jede vierte Zeile, darin die Punkte des Musters
    struct Weave { std::size_t from, to, bytes, rows, plane; unsigned pattern; };
    void weave(const Weave& w);

    GameProgram program_;
    std::vector<std::uint8_t> memory_;
    std::array<std::uint16_t, 32> colors_{}, shade_{};
    ShowHost::Input input_;
    bool visible_ = false;                               // es steht ein Bild mit Farben

private:
    ShowHost& host_;
    std::vector<std::uint8_t> pictures_;
    std::size_t position_ = 0;
    std::optional<Music> music_;                         // auch nach dem Anhalten: Das naechste Stueck uebernimmt die Spuren
    bool playing_ = false;
    Paula paula_;
    int timer_ = 0;
};

class Intro : public Show {
public:
    Intro(GameProgram bcdfq, std::vector<std::uint8_t> bcdfr, ShowHost& host) : Show(std::move(bcdfq), std::move(bcdfr), host) {}
    void run();

private:
    void music_tick() override;
    void pictures();
    void wait();        // +0x306
    void wait_click();
    void logo();        // +0x608

    int left_ = 0;      // +0x22, zaehlt mit der Musik
    bool stop_ = false; // +0x24
};

class Ending : public Show {
public:
    Ending(GameProgram bcdfu, std::vector<std::uint8_t> bcdfv, ShowHost& host) : Show(std::move(bcdfu), std::move(bcdfv), host) {}
    void run();

private:
    void tick();                                     // +0xEEA: jeder Bildwechsel
    void next() { frame(), tick(); }
    void wait_click(int tenths);                     // +0xA7A
    void wait(int tenths);                           // +0xA72
    void wait_accent();                              // +0xAF0
    void page(std::size_t palette, std::size_t text, std::size_t next);  // +0x9A8
    void scene(std::size_t text);                    // Bild einblenden, Text tippen
    void leave();                                    // +0xF1A, +0x106C
    void blend(std::size_t from);                    // +0xF38
    void type(std::size_t text);                     // +0x8E2
    void flash();                                    // +0x9E6
    void epilogue();                                  // +0x1218
    void epilogue_at(int y);                          // +0x1178

    int left_ = 0;         // +0x26
    bool clicked_ = false;  // +0x28
};

}  // namespace bc
