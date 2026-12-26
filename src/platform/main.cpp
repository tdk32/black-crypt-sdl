// Programmstart: Intro, Hauptmenue, Spiel. Steuerung: README.md
// Aufruf: black-crypt [Datenordner] [--load .../CHARACTERSA] [--view karte,x,y,richtung] [--menu] [--saves ordner]
//                     [--do befehle] [--intro] [--ending] [--frames n] [--smoke] [--shot datei.bmp] [--film datei] [--display vollbild,groesse,fuellend]
// Datenordner: ausgepackte Dateien oder Diskettenabbilder; ohne Angabe sucht das Spiel selbst (game_files.cpp)
// --load und --view springen gleich ins Spiel, --menu ins Hauptmenue, --ending zeigt den Abspann;
// --frames n hoert nach so vielen Bildern von Intro oder Abspann auf. --smoke und --shot hoeren nach den Befehlen auf.
// --pace n spielt n Sekunden ohne Eingaben, fuellt die Lebenspunkte auf und nennt die Dauer eines Spieltakts.
// --film schreibt bei --do jedes neue Bild mit, auch mitten in Bildfolgen: 320x200 Punkte zu 3 Bytes RGB.
// befehle, zum Pruefen: w a s d q e o k 1 bis 5 wie die Tasten, x = Esc, t = ein Takt,
// z = Zauberersicht an, @x,y = Linksklick, !x,y = Rechtsklick,
// "WORT" = tippen und Eingabetaste (ohne zweites " nur tippen). Einstellungen: black-crypt.cfg im Arbeitsordner oder neben der EXE, siehe README.md
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "core/mapstore.h"
#include "formats/fullscreen.h"
#include "platform/game.h"
#include "platform/game_files.h"
#include "platform/settings.h"
#include "platform/shell.h"
#include "platform/window.h"

namespace {
using namespace bc::platform;

// CHARACTERSA gehoert zu OrigDungeonsA im selben Ordner
SaveFiles read_save(const std::string& path) {
    const auto slash = path.find_last_of("/\\");
    const std::string folder = slash == std::string::npos ? "" : path.substr(0, slash + 1);
    return {read_file(path), read_file(folder + "OrigDungeons" + path.back())};
}

Picture title_screen(const GameFiles& files) {
    const auto im = bc::load_fullscreen(bc::Fullscreen::Title, files.read("bcdfr"), files.read("bcdfq"));
    Picture out(static_cast<std::size_t>(kWidth * kHeight), 0xFF000000u);
    const std::size_t n = std::min(im.pixels.size(), out.size());
    for (std::size_t i = 0; i < n; ++i) out[i] = im.palette[im.pixels[i]];
    return out;
}

struct Options {
    bool menu = false, intro = false, ending = false;
    std::string data_dir, save_dir, shot, load;
    std::optional<Place> place;
    std::optional<Display> display;  // --display, geht vor black-crypt.cfg
    Script script;
    bool direct() const { return place || !load.empty() || (!script.text.empty() && !menu); }
};

Game::End run_game(Shell& shell, const Settings& settings, const Game::Start& start) {
    return Game(shell, settings.ask_manual, settings.amiga_pace).run(start);
}

void run(Window& window, Options& options) {
    const Settings settings = read_settings();
    // Bei --do gilt die Einstellung nicht, damit Bildschirmfotos immer gleich gross sind
    window.set_display(options.display ? *options.display : options.script.active ? Display{} : settings.display);
    if (!options.display && !options.script.active)
        window.display_changed = [path = settings.path](const Display& d) {
            if (!save_display(path, d)) SDL_Log("%s: %s", path.c_str(), SDL_GetError());
        };
    const GameFiles files(options.data_dir);
    if (options.save_dir.empty()) options.save_dir = program_dir() + "spielstaende/";
    else if (options.save_dir.back() != '/' && options.save_dir.back() != '\\') options.save_dir += '/';
    Script& script = options.script;
    const bool plain = !options.direct() && !options.menu && !options.ending;  // Start wie im Original
    if (plain && !options.intro && script.stop) {
        window.show(title_screen(files));
        throw Quit{};
    }

    Audio audio(settings.sound && !script.active);
    Shell shell(window, script, audio, files, options.save_dir);
    if (options.ending) shell.ending();
    else if (options.intro || (plain && settings.intro)) shell.intro();
    auto end = Game::End::MainMenu;
    if (options.direct()) {
        Game::Start start{.files = options.load.empty() ? shell.ready_party() : read_save(options.load)};
        start.place = options.place;
        start.quick = true;
        end = run_game(shell, settings, start);
    }
    for (;;) {
        // +0x656: Hauptmenue
        int choice = end == Game::End::NewParty ? 2 : end == Game::End::Quit ? 4 : shell.menus.show(bc::Menus::Main);
        end = Game::End::MainMenu;
        if (choice == 1) {
            if (const char slot = shell.menus.slot(bc::Menus::Load); slot != 0) end = run_game(shell, settings, {.slot = slot});
        } else if (choice == 2) {
            if (const char slot = shell.create_party(); slot != 0) end = run_game(shell, settings, {.slot = slot});
        } else if (choice == 3) {
            shell.configure();
        } else {
            return;
        }
    }
}
}  // namespace

int main(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool more = i + 1 < argc;
        if (arg == "--smoke") options.script.stop = true;
        else if (arg == "--menu") options.menu = true;
        else if (arg == "--intro") options.intro = true;
        else if (arg == "--ending") options.ending = true;
        else if (arg == "--frames" && more) options.script.frames = std::max(1, std::atoi(argv[++i]));
        else if (arg == "--pace" && more) options.script.pace = std::atoi(argv[++i]);
        else if (arg == "--shot" && more) options.shot = argv[++i], options.script.stop = true;
        else if (arg == "--film" && more) options.script.film = argv[++i];
        else if (arg == "--load" && more && argv[i + 1][0] != '\0') options.load = argv[++i];
        else if (arg == "--saves" && more && argv[i + 1][0] != '\0') options.save_dir = argv[++i];
        else if (arg == "--do" && more) options.script.text = argv[++i];
        else if (arg == "--view" && more) {
            Place p{};
            if (std::sscanf(argv[++i], "%d,%d,%d,%d", &p.map, &p.x, &p.y, &p.facing) != 4 ||
                p.map < 1 || p.map > bc::kMapCount || p.facing < 0 || p.facing > 3) {
                SDL_Log("--view erwartet karte,x,y,richtung (Richtung 0 bis 3)");
                return 2;
            }
            options.place = p;
        } else if (arg == "--display" && more) {
            int full = 0, fill = 0;
            Display d;
            if (std::sscanf(argv[++i], "%d,%d,%d", &full, &d.size, &fill) != 3 || d.size < 1 || d.size > Display::kMaxSize) {
                SDL_Log("--display erwartet vollbild,groesse,fuellend (0 oder 1, 1 bis 20, 0 oder 1)");
                return 2;
            }
            d.fullscreen = full != 0, d.fill = fill != 0;
            options.display = d;
        } else options.data_dir = arg;
    }
    options.script.active = options.script.stop || !options.script.text.empty();
    const bool stop = options.script.stop;
    std::optional<Window> window;
    try {
        window.emplace();
        try {
            run(*window, options);
        } catch (const Quit&) {
        }
        if (!options.shot.empty()) window->save_shot(options.shot);
        return 0;
    } catch (const std::exception& e) {
        SDL_Log("%s", e.what());
        if (!stop && window) window->tell(e.what(), SDL_MESSAGEBOX_ERROR);
        return 1;
    }
}
