#include "platform/window.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace bc::platform {

void fail(const std::string& what) { throw std::runtime_error(what + ": " + SDL_GetError()); }

Bytes read_file(const std::string& path) {
    std::size_t size = 0;
    void* data = SDL_LoadFile(path.c_str(), &size);
    if (!data) fail(path);
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    Bytes out(bytes, bytes + size);
    SDL_free(data);
    return out;
}

bool exists(const std::string& path) { return SDL_GetPathInfo(path.c_str(), nullptr); }

bool write_file(const std::string& path, std::span<const std::uint8_t> data) {
    const std::string fresh = path + ".neu";
    return SDL_SaveFile(fresh.c_str(), data.data(), data.size()) && SDL_RenamePath(fresh.c_str(), path.c_str());
}

int amiga_key(SDL_Scancode code) {
    struct Key { SDL_Scancode from; int to; };
    static constexpr Key kKeys[] = {
        {SDL_SCANCODE_GRAVE, 0x00}, {SDL_SCANCODE_1, 0x01}, {SDL_SCANCODE_2, 0x02}, {SDL_SCANCODE_3, 0x03}, {SDL_SCANCODE_4, 0x04},
        {SDL_SCANCODE_5, 0x05}, {SDL_SCANCODE_6, 0x06}, {SDL_SCANCODE_7, 0x07}, {SDL_SCANCODE_8, 0x08}, {SDL_SCANCODE_9, 0x09},
        {SDL_SCANCODE_0, 0x0A}, {SDL_SCANCODE_MINUS, 0x0B}, {SDL_SCANCODE_EQUALS, 0x0C}, {SDL_SCANCODE_KP_0, 0x0F},
        {SDL_SCANCODE_Q, 0x10}, {SDL_SCANCODE_W, 0x11}, {SDL_SCANCODE_E, 0x12}, {SDL_SCANCODE_R, 0x13}, {SDL_SCANCODE_T, 0x14},
        {SDL_SCANCODE_Y, 0x15}, {SDL_SCANCODE_U, 0x16}, {SDL_SCANCODE_I, 0x17}, {SDL_SCANCODE_O, 0x18}, {SDL_SCANCODE_P, 0x19},
        {SDL_SCANCODE_LEFTBRACKET, 0x1A}, {SDL_SCANCODE_RIGHTBRACKET, 0x1B}, {SDL_SCANCODE_KP_1, 0x1D}, {SDL_SCANCODE_KP_2, 0x1E},
        {SDL_SCANCODE_KP_3, 0x1F}, {SDL_SCANCODE_A, 0x20}, {SDL_SCANCODE_S, 0x21}, {SDL_SCANCODE_D, 0x22}, {SDL_SCANCODE_F, 0x23},
        {SDL_SCANCODE_G, 0x24}, {SDL_SCANCODE_H, 0x25}, {SDL_SCANCODE_J, 0x26}, {SDL_SCANCODE_K, 0x27}, {SDL_SCANCODE_L, 0x28},
        {SDL_SCANCODE_SEMICOLON, 0x29}, {SDL_SCANCODE_APOSTROPHE, 0x2A}, {SDL_SCANCODE_BACKSLASH, 0x2B}, {SDL_SCANCODE_KP_4, 0x2D},
        {SDL_SCANCODE_KP_5, 0x2E}, {SDL_SCANCODE_KP_6, 0x2F}, {SDL_SCANCODE_NONUSBACKSLASH, 0x30}, {SDL_SCANCODE_Z, 0x31},
        {SDL_SCANCODE_X, 0x32}, {SDL_SCANCODE_C, 0x33}, {SDL_SCANCODE_V, 0x34}, {SDL_SCANCODE_B, 0x35}, {SDL_SCANCODE_N, 0x36},
        {SDL_SCANCODE_M, 0x37}, {SDL_SCANCODE_COMMA, 0x38}, {SDL_SCANCODE_PERIOD, 0x39}, {SDL_SCANCODE_SLASH, 0x3A},
        {SDL_SCANCODE_KP_PERIOD, 0x3C}, {SDL_SCANCODE_KP_7, 0x3D}, {SDL_SCANCODE_KP_8, 0x3E}, {SDL_SCANCODE_KP_9, 0x3F},
        {SDL_SCANCODE_SPACE, 0x40}, {SDL_SCANCODE_BACKSPACE, 0x41}, {SDL_SCANCODE_TAB, 0x42}, {SDL_SCANCODE_KP_ENTER, 0x43},
        {SDL_SCANCODE_RETURN, 0x44}, {SDL_SCANCODE_ESCAPE, 0x45}, {SDL_SCANCODE_DELETE, 0x46}, {SDL_SCANCODE_KP_MINUS, 0x4A},
        {SDL_SCANCODE_UP, 0x4C}, {SDL_SCANCODE_DOWN, 0x4D}, {SDL_SCANCODE_RIGHT, 0x4E}, {SDL_SCANCODE_LEFT, 0x4F},
        {SDL_SCANCODE_F1, 0x50}, {SDL_SCANCODE_F2, 0x51}, {SDL_SCANCODE_F3, 0x52}, {SDL_SCANCODE_F4, 0x53}, {SDL_SCANCODE_F5, 0x54},
        {SDL_SCANCODE_F6, 0x55}, {SDL_SCANCODE_F7, 0x56}, {SDL_SCANCODE_F8, 0x57}, {SDL_SCANCODE_F9, 0x58}, {SDL_SCANCODE_F10, 0x59},
        {SDL_SCANCODE_NUMLOCKCLEAR, 0x5A}, {SDL_SCANCODE_SCROLLLOCK, 0x5B}, {SDL_SCANCODE_KP_DIVIDE, 0x5C},
        {SDL_SCANCODE_KP_MULTIPLY, 0x5D}, {SDL_SCANCODE_KP_PLUS, 0x5E}, {SDL_SCANCODE_INSERT, 0x5F}, {SDL_SCANCODE_END, 0x5F},
        {SDL_SCANCODE_HELP, 0x5F}, {SDL_SCANCODE_LSHIFT, 0x60}, {SDL_SCANCODE_RSHIFT, 0x61}, {SDL_SCANCODE_CAPSLOCK, 0x62},
        {SDL_SCANCODE_LCTRL, 0x63}, {SDL_SCANCODE_LALT, 0x64}, {SDL_SCANCODE_RALT, 0x65}};
    const auto* found = std::ranges::find(kKeys, code, &Key::from);
    return found == std::end(kKeys) ? -1 : found->to;
}

Window::Window() {
    if (!SDL_Init(SDL_INIT_VIDEO)) fail("SDL_Init");
    if (!SDL_CreateWindowAndRenderer("Black Crypt SDL", kWidth * 3, kHeight * 3, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN, &window_, &renderer_)) fail("Fenster");
    texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kWidth, kHeight);
    if (!texture_) fail("Textur");
    SDL_HideCursor();  // das Spiel zeichnet seinen Zeiger selbst
}

Window::~Window() {
    SDL_DestroyTexture(texture_);
    SDL_DestroyRenderer(renderer_);
    SDL_DestroyWindow(window_);
    SDL_Quit();
}

int Window::largest_size() const {
    SDL_Rect room{};
    if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window_), &room)) return Display::kMaxSize;
    int top = 0, left = 0, bottom = 0, right = 0;
    SDL_GetWindowBordersSize(window_, &top, &left, &bottom, &right);
    return std::clamp(std::min((room.w - left - right) / kWidth, (room.h - top - bottom) / kHeight), 1, Display::kMaxSize);
}

void Window::set_display(const Display& display) {
    display_ = display;
    // Ganze Vielfache mit harten Kanten; sonst mischt PIXELART nur die Raender der Punkte
    SDL_SetRenderLogicalPresentation(renderer_, kWidth, kHeight, display.fill ? SDL_LOGICAL_PRESENTATION_LETTERBOX : SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
    SDL_SetTextureScaleMode(texture_, display.fill ? SDL_SCALEMODE_PIXELART : SDL_SCALEMODE_NEAREST);
    if (!SDL_SetWindowFullscreen(window_, display.fullscreen)) SDL_Log("Vollbild: %s", SDL_GetError());
    SDL_ShowWindow(window_);
    SDL_SyncWindow(window_);
    if (!display.fullscreen && display.size != window_size_) {
        window_size_ = display_.size = std::min(display.size, largest_size());
        SDL_RestoreWindow(window_);
        SDL_SetWindowSize(window_, kWidth * display_.size, kHeight * display_.size);
        const auto middle = static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetDisplayForWindow(window_)));
        SDL_SetWindowPosition(window_, middle, middle);
        SDL_SyncWindow(window_);
    }
}

bool Window::display_key(const SDL_KeyboardEvent& key) {
    Display next = display_;
    const bool control = (key.mod & SDL_KMOD_CTRL) != 0 && (key.mod & SDL_KMOD_ALT) == 0;
    if (key.key == SDLK_F11 || (key.key == SDLK_RETURN && (key.mod & SDL_KMOD_ALT) != 0)) next.fullscreen = !next.fullscreen;
    else if (key.key == SDLK_F12) next.fill = !next.fill;
    else if (control && (key.key == SDLK_PLUS || key.key == SDLK_EQUALS || key.key == SDLK_KP_PLUS)) ++next.size;
    else if (control && (key.key == SDLK_MINUS || key.key == SDLK_KP_MINUS)) --next.size;
    else return false;
    if (key.type != SDL_EVENT_KEY_DOWN || key.repeat) return true;
    if (next.size != display_.size && (next.fullscreen || next.size < 1 || next.size > largest_size())) return true;
    set_display(next);
    if (display_changed) display_changed(display_);
    return true;
}

void Window::draw() {
    SDL_RenderClear(renderer_);
    SDL_RenderTexture(renderer_, texture_, nullptr, nullptr);
}

void Window::show(const Picture& picture) {
    if (picture.size() != static_cast<std::size_t>(kWidth * kHeight)) throw std::logic_error("Bild in falscher Groesse");
    SDL_UpdateTexture(texture_, nullptr, picture.data(), kWidth * 4);
    draw();
    SDL_RenderPresent(renderer_);
}

void Window::save_shot(const std::string& path) {
    draw();
    SDL_Surface* surface = SDL_RenderReadPixels(renderer_, nullptr);
    const bool ok = surface && SDL_SaveBMP(surface, path.c_str());
    SDL_DestroySurface(surface);
    if (!ok) fail("Bildschirmfoto");
}

void Window::title(const std::string& text) {
    if (text != title_) SDL_SetWindowTitle(window_, text.c_str());
    title_ = text;
}

bool Window::poll(SDL_Event& e) {
    do {
        if (!SDL_PollEvent(&e)) return false;
        if (e.type == SDL_EVENT_QUIT) throw Quit{};
    } while ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && display_key(e.key));
    SDL_ConvertEventToRenderCoordinates(renderer_, &e);
    if (e.type == SDL_EVENT_MOUSE_MOTION) point(static_cast<int>(e.motion.x), static_cast<int>(e.motion.y));
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) point(static_cast<int>(e.button.x), static_cast<int>(e.button.y));
    return true;
}

void Window::point(int x, int y) {
    mouse_x_ = std::clamp(x, 0, 0x13C);  // +0x1F4E2
    mouse_y_ = std::clamp(y, 0, 0xC4);
}

bool Script::ended() {
    while (at < text.size() && text[at] == ' ') ++at;
    if (at < text.size()) return false;
    active = false;
    if (stop) throw Quit{};
    return true;
}

bool Script::click(bool& right, int& x, int& y) {
    int used = 0;
    if (at >= text.size() || (text[at] != '@' && text[at] != '!') || std::sscanf(text.c_str() + at + 1, "%d,%d%n", &x, &y, &used) != 2) return false;
    right = text[at] == '!';
    at += static_cast<std::size_t>(used) + 1;
    return true;
}

}  // namespace bc::platform
