#pragma once
// Das laufende Spiel: verbindet die Regeln mit Fenster, Uhr und Menues
#include <deque>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <string>

#include "core/actions.h"
#include "core/colors.h"
#include "core/controls.h"
#include "core/messages.h"
#include "core/panels.h"
#include "core/objects.h"
#include "core/savegame.h"
#include "core/screen.h"
#include "platform/shell.h"

namespace bc::platform {

struct Place { int map, x, y, facing; };

class Game : private InputSource {
public:
    Game(Shell& shell, bool ask_manual, bool amiga_pace);

    // Womit es losgeht: ein Platz des Lademenues oder fertige Dateien
    struct Start {
        char slot = 0;
        std::optional<SaveFiles> files{};
        std::optional<Place> place{};  // --view: ohne Textseite gleich dorthin
        bool quick = false;          // ohne Textseite
    };
    enum class End { MainMenu, NewParty, Quit };
    End run(const Start& start);  // +0xD40C

private:
    // ---- Rahmen: Spielstaende und Spielmenue ----
    bool load(char slot);                             // +0x19E00
    void load(const SaveFiles& files);
    bool load_or_ask(char slot);                      // +0x19D28, slot 0 = gleich das Lademenue; false = abgebrochen
    bool save();                                      // Speichermenue, bis es gelingt; false = abgebrochen
    void page(std::size_t text, bool hint = false);   // Texte aus dem Spielcode
    void play();                                      // +0x1A710, +0xD6D8, +0x1A68A
    void resume();

    // ---- Eingaben ----
    Input wait() override;
    void flush() override;
    void typing(bool on) override { typing_ = on; }   // solange eine Antwort getippt wird, sind alle Tasten Buchstaben
    void type(char c);
    void press(int code) { inputs_.push_back({Input::Key, code, window_.mouse_x(), window_.mouse_y()}); }
    void click(bool right) { inputs_.push_back({right ? Input::Right : Input::Left, 0, window_.mouse_x(), window_.mouse_y()}); }
    void pump();
    void key_down(const SDL_KeyboardEvent& key);
    bool command(char letter);
    void next_command();

    // ---- Zeit und Bild ----
    void restart_timer();
    void next_frame();
    void live_frame();
    void show();
    void wait_for_frame();
    void spend(bool flip);        // wartet, solange der Amiga noch zeichnen wuerde
    void take_debt();
    void count_tick();
    int pace_ticks_ = 0, pace_lost_ = 0;
    std::uint64_t pace_begin_ = 0;
    std::uint32_t debt_ = 0;      // Mikrosekunden, die er seit dem letzten Bildwechsel noch braucht
    Picture picture() const;
    void film();
    std::ofstream film_;
    Picture filmed_;
    std::string title() const;

    // ---- Pruefhilfen, kein Originalverhalten ----
    void toggle_door();
    void remove_monsters();
    void draw();
    Offset ahead() const;

    int x() const { return state_.u16(var::PartyX); }
    int y() const { return state_.u16(var::PartyY); }
    void open(Open what, std::initializer_list<std::int32_t> arguments);

    Shell& shell_;
    Window& window_;
    Script& script_;
    bool amiga_pace_;
    bool typing_ = false;
    std::deque<Input> inputs_;
    std::uint64_t next_tick_ = 0, next_frame_ = 0;
    GameState state_;
    Dungeons dungeons_;
    Portraits portraits_{};
    GameProgram program_;
    Graphics graphics_;
    Screen screen_{graphics_};
    Panels panels_{state_, screen_};
    MessageLine messages_;
    unsigned frame_ = 0;
    struct Point { int x, y; };
    std::array<Point, 4> trail_{};  // Mausweg: Der getrennt gezeigte Gegenstand folgt dem Pfeil mit 3 Bildern Abstand (+0x1F718)
    OpenCall open_ = [this](Open what, std::initializer_list<std::int32_t> arguments) { open(what, arguments); };
    World world_{state_, dungeons_, open_};
    Controls controls_{world_, panels_, screen_, *this};
};

}  // namespace bc::platform
