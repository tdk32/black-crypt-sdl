#pragma once
// Fenster, Dateien und die Befehle aus --do
#include <SDL3/SDL.h>

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace bc::platform {

inline constexpr int kWidth = 320;
inline constexpr int kHeight = 210;             // Bild zu 200 Zeilen, darunter die Textzeile
inline constexpr std::uint64_t kFrameMs = 20;   // Bildwechsel des Amiga (PAL)
using Picture = std::vector<std::uint32_t>;
using Bytes = std::vector<std::uint8_t>;

[[noreturn]] void fail(const std::string& what);  // mit der Meldung von SDL
Bytes read_file(const std::string& path);
bool exists(const std::string& path);
bool write_file(const std::string& path, std::span<const std::uint8_t> data);  // erst daneben schreiben, dann umbenennen

struct Quit {};  // Programm verlassen, aus jeder Tiefe

// Tastennummer des Amiga fuer eine Taste an derselben Stelle, -1 = keine. Help liegt auf Einfg und Ende.
int amiga_key(SDL_Scancode code);

// Wie das Bild auf den Bildschirm kommt
struct Display {
    static constexpr int kMaxSize = 20;
    bool fullscreen = false;
    int size = 3;       // Fenster: so viele Bildpunkte je Punkt des Spiels
    bool fill = false;  // so gross wie moeglich statt nur ganze Vielfache; Seitenverhaeltnis bleibt
};

class Window {
public:
    Window();
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void show(const Picture& picture);
    void save_shot(const std::string& path);  // zuletzt gezeigtes Bild als BMP
    void title(const std::string& text);
    void set_display(const Display& display);  // zu grosse Fenster werden kleiner
    std::function<void(const Display&)> display_changed;  // nach F11, F12, Alt+Eingabe, Strg+Plus, Strg+Minus
    // Naechstes Ereignis, Mausangaben schon in Bildpunkten des Spiels. Schliessen des Fensters wirft Quit.
    // Tasten fuer die Anzeige kommen hier nicht heraus.
    bool poll(SDL_Event& e);
    void point(int x, int y);                 // Mauszeiger, Grenzen wie im Original
    int mouse_x() const { return mouse_x_; }
    int mouse_y() const { return mouse_y_; }
    void tell(const char* text, std::uint32_t kind = SDL_MESSAGEBOX_INFORMATION) { SDL_ShowSimpleMessageBox(kind, "Black Crypt SDL", text, window_); }

private:
    void draw();
    bool display_key(const SDL_KeyboardEvent& key);
    int largest_size() const;

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* texture_ = nullptr;
    std::string title_;
    Display display_;
    int window_size_ = 3;  // tatsaechlich eingestellt; im Vollbild erst danach
    int mouse_x_ = 100, mouse_y_ = 70;
};

// Befehle aus --do. Solange welche da sind, laufen Spiel und Menues ohne zu warten.
struct Script {
    std::string text;
    bool stop = false;    // danach aufhoeren statt weiterspielen
    std::size_t at = 0;
    bool active = false;
    std::string film;     // jedes neue Bild mitschreiben, siehe Game::film
    int pace = 0;         // so viele Sekunden lang Takte zaehlen, siehe Game::count_tick
    int frames = 0;       // nach so vielen Bildern von Intro oder Abspann aufhoeren, 0 = nie

    // Ueberspringt Leerzeichen. true = fertig; mit stop wirft es dann Quit
    bool ended();
    // Liest @x,y oder !x,y
    bool click(bool& right, int& x, int& y);
};

}  // namespace bc::platform
