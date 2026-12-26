#include "platform/shell.h"

#include <stdexcept>
#include <utility>

#include "core/controls.h"
#include "core/panels.h"
#include "formats/graphics.h"
#include "formats/hunk.h"

namespace bc::platform {

std::optional<SaveFiles> SaveFolder::load(char slot) const {
    try {
        return SaveFiles{read_file(path_ + "CHARACTERS" + slot), read_file(path_ + "OrigDungeons" + slot)};
    } catch (const std::runtime_error&) {
        return std::nullopt;
    }
}

bool SaveFolder::save(char slot, const SaveFiles& files) const {
    return SDL_CreateDirectory(path_.c_str()) && write_file(path_ + "OrigDungeons" + slot, files.dungeons) &&
           write_file(path_ + "CHARACTERS" + slot, files.characters);
}

std::optional<Bytes> SaveFolder::configuration() const {
    const std::string path = path_ + "Configuration.dat";
    return exists(path) ? std::optional(read_file(path)) : std::nullopt;
}

bool SaveFolder::save_configuration(const Configuration& config) const {
    return SDL_CreateDirectory(path_.c_str()) && write_file(path_ + "Configuration.dat", config.bytes());
}

Shell::Shell(Window& w, Script& s, Audio& a, const GameFiles& data, const std::string& save_dir)
    : window(w), script(s), audio(a), originals(data), saves(save_dir), menus(load_program(data.read("BlackCrypt")).code, *this) {
    Graphics graphics(load_game_program(data.read("bcdft")));
    graphics.load_interface(data.read("bcdfa"));
    arrow_ = mouse_arrow(graphics);
    if (const auto own = saves.configuration()) config.set(*own);
    else if (data.has("Configuration.dat")) config.set(data.read("Configuration.dat"));
}

void Shell::configure() {
    menus.configure(config, {[this] { return saves.configuration(); }, [this](const Configuration& c) { return saves.save_configuration(c); }});
}

void Shell::show(const MenuPicture& picture) { show(picture.to_argb(window.mouse_x(), window.mouse_y(), arrow_)); }

void Shell::show(Picture out) {
    out.resize(static_cast<std::size_t>(kWidth * kHeight), 0xFF000000u);
    window.show(out);
}

void Shell::frame(const MenuPicture& picture) {
    if (script.active) return;
    SDL_Event e;
    while (window.poll(e)) {}
    show(picture);
    SDL_Delay(static_cast<std::uint32_t>(kFrameMs));
}

MenuHost::Click Shell::click(const MenuPicture& picture) {
    show(picture);
    if (script.active && !script.ended()) {
        bool right = false;
        int x = 0, y = 0;
        if (!script.click(right, x, y)) throw std::runtime_error("--do: im Menue geht nur @x,y");
        window.point(x, y);
        return {x, y};
    }
    for (;;) {
        SDL_Event e;
        while (window.poll(e))
            if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) return {window.mouse_x(), window.mouse_y()};
        show(picture);
        SDL_Delay(static_cast<std::uint32_t>(kFrameMs));
    }
}

std::uint8_t Shell::key(const MenuPicture& picture) {
    if (script.active && !script.ended()) return bc::key::Escape;  // --do kennt hier keine Tasten
    for (;;) {
        SDL_Event e;
        while (window.poll(e)) {
            if (e.type != SDL_EVENT_KEY_DOWN || e.key.repeat) continue;
            if (const int code = amiga_key(e.key.scancode); code >= 0) return static_cast<std::uint8_t>(code);
        }
        show(picture);
        SDL_Delay(static_cast<std::uint32_t>(kFrameMs));
    }
}

// ---- Gruppenerstellung ----

Creation Shell::creation() { return Creation(load_program(originals.read("bcdfp")), originals.read("bcdfo"), *this); }

SaveFiles Shell::files(const Creation& creation) const {
    const Bytes bcdfs = originals.read("bcdfs");
    return {creation.characters(bcdfs), Creation::dungeons(bcdfs)};
}

SaveFiles Shell::ready_party() { return files(creation()); }

char Shell::create_party() {
    Creation party = creation();
    keys_.clear();
    pressed_ = false;
    window.point(Creation::kMouseX, Creation::kMouseY);
    party.run();
    for (;;) {
        const char slot = menus.slot(Menus::Save);
        if (slot == 0 || saves.save(slot, files(party))) return slot;
        SDL_Log("Spielstand %c: %s", slot, SDL_GetError());
        menus.page(party.disk_write_protected(), true);
    }
}

CreationHost::Input Shell::frame(const Creation& creation) {
    const auto type = [&](SDL_Scancode key) {
        const auto code = static_cast<std::uint8_t>(amiga_key(key));
        keys_.push_back(code), keys_.push_back(code | 0x80);
    };
    bool clicked = false;  // auch wenn die Taste im selben Bild schon wieder oben ist
    if (script.active) {
        if (pressed_) {
            pressed_ = false;
        } else if (creation.waiting() && keys_.empty()) {
            if (script.stop) show(creation.to_argb(window.mouse_x(), window.mouse_y(), arrow_));  // fuer --shot
            bool right = false;
            int x = 0, y = 0;
            if (script.ended()) {
            } else if (script.click(right, x, y)) {
                window.point(x, y);
                pressed_ = true;
            } else if (script.text[script.at] == '"') {
                for (++script.at; script.at < script.text.size() && script.text[script.at] != '"'; ++script.at) {
                    const char c = script.text[script.at];
                    if (c == ' ') type(SDL_SCANCODE_SPACE);
                    if (c >= 'A' && c <= 'Z') type(static_cast<SDL_Scancode>(SDL_SCANCODE_A + (c - 'A')));
                }
                if (script.at < script.text.size()) ++script.at, type(SDL_SCANCODE_RETURN);
            } else {
                throw std::runtime_error("--do: in der Gruppenerstellung gehen nur @x,y und \"TEXT\"");
            }
        }
    } else {
        SDL_Event e;
        while (window.poll(e)) {
            if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) pressed_ = clicked = true;
            if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) pressed_ = false;
            if ((e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP) || e.key.repeat) continue;
            // Buchstaben nach der Beschriftung der Tastatur, alles andere nach der Lage
            const SDL_Keycode letter = e.key.key;
            const auto key = letter >= 'a' && letter <= 'z' ? static_cast<SDL_Scancode>(SDL_SCANCODE_A + static_cast<int>(letter - 'a')) : e.key.scancode;
            if (const int code = amiga_key(key); code >= 0) keys_.push_back(static_cast<std::uint8_t>(e.type == SDL_EVENT_KEY_UP ? code | 0x80 : code));
        }
        show(creation.to_argb(window.mouse_x(), window.mouse_y(), arrow_));
        SDL_Delay(static_cast<std::uint32_t>(kFrameMs));
    }
    CreationHost::Input in{window.mouse_x(), window.mouse_y(), pressed_ || clicked, kNoKey};
    if (!keys_.empty()) in.key = keys_.front(), keys_.pop_front();
    return in;
}

// ---- Intro und Abspann ----

void Shell::run_show(auto&& show) {
    pressed_ = false;
    next_frame_ = SDL_GetTicks();
    try {
        show.run();
    } catch (...) {
        stop_music();
        throw;
    }
}

void Shell::intro() { run_show(Intro(load_program(originals.read("bcdfq")), originals.read("bcdfr"), *this)); }
void Shell::ending() { run_show(Ending(load_program(originals.read("bcdfu")), originals.read("bcdfv"), *this)); }

ShowHost::Input Shell::frame(const Show& picture) {
    show(picture.to_argb());
    if (script.frames > 0 && --script.frames == 0) throw Quit{};
    // Fester Takt, damit Bild und Musik zusammenbleiben; nach einer langen Pause nicht aufholen
    const std::uint64_t now = SDL_GetTicks();
    next_frame_ += kFrameMs;
    if (next_frame_ > now) SDL_Delay(static_cast<std::uint32_t>(next_frame_ - now));
    else if (now - next_frame_ > 500) next_frame_ = now;
    bool clicked = false;
    SDL_Event e;
    while (window.poll(e)) {
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) pressed_ = clicked = true;
        if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) pressed_ = false;
        const bool modifier = e.type == SDL_EVENT_KEY_DOWN && e.key.scancode >= SDL_SCANCODE_LCTRL && e.key.scancode <= SDL_SCANCODE_RGUI;
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && !modifier) clicked = true;  // Alt allein ist noch kein Tastendruck
    }
    return {pressed_ || clicked, false};
}

}  // namespace bc::platform
