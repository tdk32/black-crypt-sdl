#include "platform/game.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "core/automap.h"
#include "core/characters.h"
#include "core/items.h"
#include "core/objects.h"
#include "core/party.h"
#include "core/viewport.h"
#include "formats/graphics.h"
#include "formats/hunk.h"

namespace bc::platform {
namespace {
constexpr std::uint64_t kTickMs = 8 * kFrameMs;  // Spieltakt
// Textseiten, Offsets in S1 von bcdft
constexpr std::size_t kBegin = 0x1D505, kResume = 0x1D549, kWriteProtected = 0x1D8EE, kCannotLoad = 0x1D954, kSaveBeforeEnding = 0x1D3B0;
}  // namespace

Game::Game(Shell& shell, bool ask_manual, bool amiga_pace)
    : shell_(shell), window_(shell.window), script_(shell.script), amiga_pace_(amiga_pace),
      program_(load_game_program(shell.originals.read("bcdft"))), graphics_(program_) {
    controls_.ask_manual = ask_manual;
    controls_.keys = shell.config.keys;
    std::ranges::copy(program_.variables, state_.bytes().begin());
    graphics_.load_interface(shell.originals.read("bcdfa"));
    screen_.fade = {true, 0};
    screen_.wait_frame = [this] { wait_for_frame(); };
    screen_.before_flip = [this](bool all) { spend(all); };
    screen_.sound = [this](int number) {
        shell_.audio.with([&](Mixer& m) { m.play(number, 64, 0), m.play(number, 64, 1); });
    };
}

// ---- Rahmen ----

void Game::load(const SaveFiles& files) {
    load_game(state_, portraits_, dungeons_, files.characters, files.dungeons, open_);
    graphics_.set_portraits(portraits_);
}

bool Game::load(char slot) {
    const auto files = shell_.saves.load(slot);
    if (!files) return false;
    // Ein beschaedigter Spielstand darf das laufende Spiel nicht mitreissen. Das Original raeumt es vor jedem
    // Laden ab und laesst es auch bei einem fehlenden Spielstand verloren gehen.
    const GameState state = state_;
    const Dungeons dungeons = dungeons_;
    const Portraits portraits = portraits_;
    try {
        load(*files);
        return true;
    } catch (const std::exception& e) {
        SDL_Log("Spielstand %c: %s", slot, e.what());
        state_ = state;
        dungeons_ = dungeons;
        portraits_ = portraits;
        if (!dungeons_.empty()) {
            graphics_.set_portraits(portraits_);
            const int map = state_.u16(var::Map);
            open(Open::LoadTileset, {map < 5 || map > 11 ? 1 : map == 5 ? 2 : 3});
            open(Open::LoadMonsterSet, {map});
        }
        return false;
    }
}

bool Game::load_or_ask(char slot) {
    for (;;) {
        if (slot != 0) {
            if (load(slot)) return true;
            page(kCannotLoad, true);
        }
        slot = shell_.menus.slot(Menus::Load);
        if (slot == 0) return false;
    }
}

bool Game::save() {
    for (;;) {
        const char slot = shell_.menus.slot(Menus::Save);
        if (slot == 0) return false;
        store_map(state_, dungeons_, false);  // +0x1900E
        if (shell_.saves.save(slot, {save_characters(state_, portraits_), dungeons_})) return true;
        SDL_Log("Spielstand %c: %s", slot, SDL_GetError());
        page(kWriteProtected, true);
    }
}

void Game::page(std::size_t text, bool hint) {
    shell_.menus.page(std::string_view(reinterpret_cast<const char*>(program_.code.data()), program_.code.size()).substr(text), hint);
}

void Game::play() {
    state_.set16(var::Finished, 0);
    state_.set16(var::Idle, 1);
    typing_ = false;
    inputs_.clear();
    controls_.timers.fill(0);
    controls_.expired.fill(false);
    trail_.fill({window_.mouse_x(), window_.mouse_y()});
    screen_.pointer_off = true;  // bis der Bildschirm aufgedeckt ist
    next_frame_ = SDL_GetTicks() + kFrameMs;
    try {
        start_screen(world_);
        controls_.run();
    } catch (const Quit&) {
        trail_.fill({window_.mouse_x(), window_.mouse_y()});  // der Gegenstand am Zeiger hat ihn eingeholt
        if (script_.stop) show();                             // fuer --shot
        throw;
    }
    if (state_.u16(var::Finished) != 3) open(Open::LeaveView, {});
    shell_.audio.with([](Mixer& m) { m.silence(); });
}

void Game::resume() {
    // Zurueck aus dem Menue stehen rechts wieder die Lagerfelder (+0xD4BC)
    constexpr int kCampButtons = -0x76DE, kButtonsLink = -0x74C0;
    state_.set16(var::MoveButtons, 1);
    state_.set32(kButtonsLink, kVariablesBase + static_cast<std::uint32_t>(GameState::kA4 + kCampButtons));
    play();
}

Game::End Game::run(const Start& start) {
    if (start.files) load(*start.files);
    else if (!load_or_ask(start.slot)) return End::MainMenu;
    if (start.place) {
        const int from = state_.u16(var::Map);
        if (start.place->map != from) change_map(state_, dungeons_, from, start.place->map, open_);
        state_.set16(var::ColorRamp, state_.u16(var::MapRamps + 2 * (start.place->map - 1)));
        state_.set16(var::PartyX, static_cast<std::uint16_t>(start.place->x));
        state_.set16(var::PartyY, static_cast<std::uint16_t>(start.place->y));
        state_.set16(var::Facing, static_cast<std::uint16_t>(start.place->facing));
    }
    if (!start.quick) page(kBegin);
    play();
    for (;;) {
        const int finished = state_.u16(var::Finished);
        if (finished == 2) shell_.menus.show(Menus::Failed);
        if (finished == 3) {  // +0x7E46
            page(kSaveBeforeEnding);
            save();
            shell_.ending();
        }
        if (finished != 1) return End::MainMenu;
        switch (shell_.menus.show(Menus::Game)) {
        case 1:
            if (load_or_ask(0)) page(kBegin), resume();
            break;
        case 2:
            if (save()) page(kResume), resume();
            break;
        case 3:
            if (save()) return End::Quit;
            break;
        case 4: return End::NewParty;
        case 5: resume(); break;
        case 6: return End::Quit;
        }
    }
}

// ---- Eingaben ----

Input Game::wait() {
    for (;;) {
        if (!script_.active) {
            pump();
            if (SDL_GetTicks() >= next_tick_) return {Input::Tick, 0, window_.mouse_x(), window_.mouse_y()};
        }
        if (!inputs_.empty()) {
            const Input in = inputs_.front();
            inputs_.pop_front();
            return in;
        }
        if (script_.active) {
            // Zwischen zwei Befehlen so viele Bilder, bis Tasten und Zauberbuch wieder frei sind
            if (controls_.timers[1] > 0 || controls_.timers[2] > 0 || screen_.book_moves()) next_frame();
            else next_command();
        } else if (SDL_GetTicks() >= next_frame_) {
            live_frame();
        } else {
            SDL_Delay(1);
        }
    }
}

void Game::flush() { std::erase_if(inputs_, [](const Input& in) { return in.kind != Input::Timer; }); }

// Buchstabe, Ziffer, Leertaste, \r, \b oder Esc als Taste des Amiga, nach der Tabelle des Spiels
void Game::type(char c) {
    constexpr int kLetters = -0x7BF1, kCount = 0x46;
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    for (int code = 0; code < kCount; ++code)
        if (c != 0 && state_.u8(kLetters + code) == static_cast<std::uint8_t>(c)) return press(code);
}

void Game::key_down(const SDL_KeyboardEvent& key) {
    // Gehaltene Taste: erst weiter, wenn die vorige abgearbeitet ist
    if (key.repeat && (!inputs_.empty() || state_.u16(var::KeysHead) != state_.u16(var::KeysTail) || controls_.timers[1] > 0)) return;
    if (typing_) return type(key.key == SDLK_KP_ENTER ? '\r' : key.key < 0x80 ? static_cast<char>(key.key) : '\0');
    if (key.key == SDLK_ESCAPE) return press(key::Escape);
    if (key.key >= SDLK_F1 && key.key <= SDLK_F5) return press(key::F1 + static_cast<int>(key.key - SDLK_F1));
    // Solange nichts eingestellt ist, drehen Pfeil links und rechts; im Original gehen sie seitwaerts
    const bool standard = controls_.keys == Configuration{}.keys;
    if (standard && key.key == SDLK_LEFT) return press(controls_.keys[4]);
    if (standard && key.key == SDLK_RIGHT) return press(controls_.keys[5]);
    if (const int code = amiga_key(key.scancode); std::ranges::count(controls_.keys, code) != 0) return press(code);
    if (key.key < 0x80 && std::string_view("wasdqe").find(static_cast<char>(key.key)) != std::string_view::npos) command(static_cast<char>(key.key));
}

void Game::pump() {
    SDL_Event e;
    while (window_.poll(e)) {
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT))
            click(e.button.button == SDL_BUTTON_RIGHT);
        if (e.type == SDL_EVENT_KEY_DOWN) key_down(e.key);
    }
}

// Eine Bewegungstaste oder ein Buchstabe aus --do; false = unbekannt
bool Game::command(char letter) {
    constexpr char kMoves[] = "swadqe";  // Reihenfolge wie Controls::keys
    for (std::size_t i = 0; i < controls_.keys.size(); ++i)
        if (letter == kMoves[i]) return press(controls_.keys[i]), true;
    if (letter >= '1' && letter <= '5') return press(key::F1 + letter - '1'), true;
    if (letter == 'x') return press(key::Escape), true;
    if (letter == 'o') return toggle_door(), true;
    if (letter == 'k') return remove_monsters(), true;
    return false;
}

void Game::next_command() {
    film();
    if (script_.ended()) {
        next_frame_ = SDL_GetTicks() + kFrameMs;
        return restart_timer();
    }
    const std::string& text = script_.text;
    const char letter = text[script_.at];
    bool right = false;
    int to_x = 0, to_y = 0;
    if (script_.click(right, to_x, to_y)) {
        window_.point(to_x, to_y);
        return click(right);
    }
    ++script_.at;
    if (letter == '"') {
        const std::size_t end = std::min(text.find('"', script_.at), text.size());
        for (const char c : text.substr(script_.at, end - script_.at)) type(c);
        if (end < text.size()) type('\r');
        script_.at = std::min(end + 1, text.size());
    } else if (letter == 'z') {  // Zauberersicht an
        state_.set16(var::WizardSight, 1);
        reveal_map(state_);
    } else if (letter == 't') {
        inputs_.push_back({Input::Tick, 0, window_.mouse_x(), window_.mouse_y()});
    } else if (!command(letter)) {
        throw std::runtime_error(std::string("--do: unbekannter Befehl ") + letter);
    }
}

// ---- Zeit und Bild ----

void Game::restart_timer() { next_tick_ = SDL_GetTicks() + kTickMs; }

// Ein Bild weiter (1/50 s): Farbwechsel, Laufschrift, kleine Bildfolgen, Zeitgeber
void Game::next_frame() {
    ++frame_;
    trail_[frame_ % trail_.size()] = {window_.mouse_x(), window_.mouse_y()};
    if (panels_.next_frame()) inputs_.push_back({Input::BookTurned, 0, window_.mouse_x(), window_.mouse_y()});
    messages_.next_frame();
    controls_.frame();
    for (std::size_t i = 0; i < controls_.expired.size(); ++i)
        if (std::exchange(controls_.expired[i], false)) inputs_.push_back({Input::Timer, static_cast<int>(i), window_.mouse_x(), window_.mouse_y()});
}

void Game::live_frame() {
    for (int i = 0; i < 10 && SDL_GetTicks() >= next_frame_; ++i, next_frame_ += kFrameMs) next_frame();
    next_frame_ = std::max(next_frame_, SDL_GetTicks());
    show();
}

// Das Original wartet auf Blitter und CPU und stellt seinen Zeitgeber erst danach neu: Je mehr zu zeichnen ist, desto laenger
// dauert ein Spieltakt. Belege und Messung: re/notes/tempo.md
void Game::spend(bool flip) {
    constexpr std::uint32_t kFrame = 1000 * static_cast<std::uint32_t>(kFrameMs);
    take_debt();
    if (script_.active || !amiga_pace_) debt_ = 0;
    while (debt_ >= (flip ? 1 : kFrame)) wait_for_frame();  // ein Bildwechsel wartet auch den Rest des Bildes ab
}

void Game::take_debt() { debt_ += screen_.take_work().micros() + std::exchange(state_.search, {}).micros(); }

// Zum Pruefen (--pace sekunden), Gegenstueck zu tools/measure_tick.py: Takte zaehlen, waehrend niemand sterben kann
void Game::count_tick() {
    if (script_.pace <= 0 || script_.active) return;
    constexpr std::uint16_t kFull = 300;
    int lost = 0;
    for (int k = 0; k < 4; ++k) {
        const int at = character_address(k) + who::Health;
        lost += kFull - static_cast<std::int16_t>(state_.u16(at));
        state_.set16(at, kFull), state_.set16(at + 2, kFull);
    }
    const std::uint64_t now = SDL_GetTicks();
    if (pace_ticks_++ == 0) pace_begin_ = now, pace_lost_ = lost = 0;
    pace_lost_ += lost;
    if (now - pace_begin_ < 1000u * static_cast<unsigned>(script_.pace)) return;
    const int ticks = pace_ticks_ - 1;
    std::printf("%d Takte in %.1f s = %.1f ms je Takt, Schaden %d\n", ticks, static_cast<double>(now - pace_begin_) / 1000,
                static_cast<double>(now - pace_begin_) / ticks, pace_lost_);
    throw Quit{};
}

// Mitten in einer Bildfolge
void Game::wait_for_frame() {
    take_debt();
    debt_ -= std::min(debt_, 1000 * static_cast<std::uint32_t>(kFrameMs));
    if (script_.active) return next_frame(), film();
    while (SDL_GetTicks() < next_frame_) SDL_Delay(1);
    pump();
    live_frame();
}

void Game::show() {
    window_.title(title());
    window_.show(picture());
}

// Zum Pruefen (--film): jedes Bild anhaengen, das anders aussieht als das vorige
void Game::film() {
    if (script_.film.empty()) return;
    if (!film_.is_open()) film_.open(script_.film, std::ios::binary);
    Picture now = picture();
    if (now == filmed_) return;
    for (const std::uint32_t color : now)
        for (int shift = 16; shift >= 0; shift -= 8) film_.put(static_cast<char>(color >> shift));
    filmed_ = std::move(now);
}

Picture Game::picture() const {
    std::vector<Pointer> pointers;  // leer, solange der Bildschirm wechselt
    const int at_x = window_.mouse_x(), at_y = window_.mouse_y();
    const bool replaces = shell_.config.item_as_pointer != 0 && !panels_.cursor().empty();
    if (!screen_.pointer_off && !panels_.cursor().empty()) {
        const Point item = replaces ? Point{at_x, at_y} : trail_[(frame_ + 1) % trail_.size()];
        pointers.push_back({panels_.cursor(), 24, item.x - 12, item.y - 12});
    }
    if (!screen_.pointer_off && !replaces) pointers.push_back({mouse_arrow(graphics_), 16, at_x, at_y});
    const int ramp = state_.u16(var::ColorRamp);  // aus dem Spielstand; ist er beschaedigt, die erste
    Picture out = screen_to_argb(screen_, panels_.last_view(), state_, load_dungeon_colors(program_.code, ramp < kRampCount ? ramp : 0), frame_,
                                 at_x, at_y, pointers);
    out.resize(static_cast<std::size_t>(kWidth * kHeight), 0xFF000000u);
    // Bei Farbblenden schliesst sich die Textzeile von oben her und oeffnet sich wieder (+0x26936)
    const Fade& fade = screen_.fade;
    const int hidden = std::clamp(fade.rising ? 8 - fade.steps : fade.steps > 8 ? 8 : fade.steps - 1, 0, 8);
    const std::vector<std::uint32_t> line = messages_.to_argb(graphics_);
    std::copy(line.begin() + hidden * kWidth, line.end(), out.begin() + (MessageLine::kRow + hidden) * kWidth);
    return out;
}

std::string Game::title() const {
    static const char* const kNames[4] = {"Nord", "Ost", "Sued", "West"};
    return "Black Crypt SDL - Karte " + std::to_string(state_.u16(var::Map)) + ", Ebene " +
           std::to_string(square_level(square_at(state_, x(), y()))) + ", Feld " + std::to_string(x()) + "/" + std::to_string(y()) + " " +
           kNames[state_.u16(var::Facing) & 3];
}

// ---- Pruefhilfen: Tuer davor auf oder zu, Monster davor entfernen ----

void Game::toggle_door() {
    const auto [to_x, to_y] = ahead();
    const std::uint16_t door = find_object(state_, to_x, to_y, 0x11);
    if (door == 0) return;
    const int at = object_address(door) + object::WordE + 1;
    state_.set8(at, state_.u8(at) ^ 1);
    draw();
}

void Game::remove_monsters() {
    const auto [to_x, to_y] = ahead();
    crush_monsters(state_, to_x, to_y);
    draw();
}

void Game::draw() {
    panels_.view(false);
    screen_.flip();
    screen_.copy_view();
}

Offset Game::ahead() const {
    const auto d = facing_offset(state_.u16(var::Facing));
    return {std::clamp(x() + d.x, 0, kMapSize - 1), std::clamp(y() + d.y, 0, kMapSize - 1)};
}

void Game::open(Open what, std::initializer_list<std::int32_t> arguments) {
    const auto* a = arguments.begin();
    const int number = arguments.size() == 0 ? 0 : *a;
    using enum Open;
    switch (what) {
    case LoadTileset: graphics_.load_tiles(shell_.originals.read(std::string("bcdf") + static_cast<char>('w' + number)), number); break;
    case LoadMonsterSet: graphics_.load_monsters(shell_.originals.read(std::string("bcdf") + static_cast<char>('a' + number)), number);
        // dabei kommen auch die Klaenge der Monster
        shell_.audio.with([&](Mixer& m) { m.load(program_.code, graphics_.buffer(0x28)); });
        break;
    case PlaySound: shell_.audio.with([&](Mixer& m) { m.play(state_, number, a[1] != 0, a[2], a[3]); }); break;
    case MonsterStep: shell_.audio.with([&](Mixer& m) { m.step(number, a[1], a[2]); }); break;
    case MonsterCry: shell_.audio.with([&](Mixer& m) { m.cry(number, a[1], a[2]); }); break;
    case ShowMessage: messages_.show(panels_.message(number), a[1], a[2]); break;
    case Announce: messages_.announce(panels_.announcement(arguments)); break;
    case RestartTimer: spend(false), restart_timer(), count_tick(); break;
    case WaitFrames:
        for (int i = 0; i <= number; ++i) screen_.pause();
        break;
    case LeaveView:
        panels_.handle(what, arguments);
        messages_ = {};  // +0x1F194
        break;
    case SetRamp: case SaveForEnding: break;  // wirken ueber ColorRamp und Finished
    default:
        if (panels_.handle(what, arguments)) break;
        SDL_Log("Aufruf %#x hat keine Wirkung", static_cast<unsigned>(what));
        if (script_.active) throw std::logic_error("unbehandelter Aufruf");
    }
}

}  // namespace bc::platform
