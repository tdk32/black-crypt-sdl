// Vergleicht den Port mit Laeufen der Originalroutinen (tools/oracle.py). Nach jedem Schritt muss
// der ganze Variablenbereich Byte fuer Byte gleich sein.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/actions.h"
#include "core/characters.h"
#include "core/combat.h"
#include "core/controls.h"
#include "core/creation.h"
#include "core/events.h"
#include "core/game_state.h"
#include "core/items.h"
#include "core/menu.h"
#include "core/mixer.h"
#include "core/monster_ai.h"
#include "core/monsters.h"
#include "core/objects.h"
#include "core/panels.h"
#include "core/party.h"
#include "core/savegame.h"
#include "core/screen.h"
#include "core/show.h"
#include "core/spells.h"
#include "core/tick.h"
#include "core/viewport.h"
#include "formats/big_endian.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using Args = std::vector<std::uint32_t>;

struct Call {
    std::uint32_t routine;
    std::vector<std::int32_t> arguments;
    bool operator==(const Call&) const = default;
};
using Calls = std::vector<Call>;

void print(const char* title, const Calls& calls, std::size_t from) {
    std::printf("  %s:", title);
    for (std::size_t i = from < 3 ? 0 : from - 3; i < calls.size() && i < from + 6; ++i) {
        std::printf(" S1+%x(", static_cast<unsigned>(calls[i].routine));
        for (const auto a : calls[i].arguments) std::printf("%d,", static_cast<int>(a));
        std::printf(")");
    }
    std::printf(" (%zu Aufrufe, Unterschied ab %zu)\n", calls.size(), from);
}

std::uint32_t crc32(std::span<const std::uint8_t> data, std::uint32_t before = 0) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            t[i] = i;
            for (int k = 0; k < 8; ++k) t[i] = (t[i] & 1 ? 0xEDB88320u : 0u) ^ (t[i] >> 1);
        }
        return t;
    }();
    std::uint32_t crc = ~before;
    for (const auto b : data) crc = table[(crc ^ b) & 255u] ^ (crc >> 8);
    return ~crc;
}

struct World {
    bc::GameState state;
    bc::Dungeons dungeons;
    bc::Portraits portraits{};
    // Nur fuer die Ansichten: Originaldateien und daraus geladene Grafik
    std::filesystem::path originals;
    std::optional<bc::Graphics> graphics;
    Bytes code;  // Spielcode, fuer Texte
    Bytes picture;
    std::optional<bc::Screen> screen;  // ganzer Bildschirm, zeichnet in graphics
    std::optional<bc::Panels> panels;
    std::array<std::uint16_t, 10> timers{};
    bc::Mixer mixer;
    bool playing = false;  // Spielzuege mit Bild: offene Aufrufe laden und zeichnen
};

Bytes read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Datei fehlt: " + path.string());
    Bytes data(static_cast<std::size_t>(std::filesystem::file_size(path)));
    in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return data;
}

Bytes original(const World& world, char letter) { return read_file(world.originals / (std::string("bcdf") + letter)); }
void load_tiles(World& world, int set) { world.graphics.value().load_tiles(original(world, static_cast<char>('w' + set)), set); }
void load_monsters(World& world, int map) { world.graphics.value().load_monsters(original(world, static_cast<char>('a' + map)), map); }

std::string code_text(World& world, std::size_t offset) {
    if (world.code.empty()) world.code = bc::load_game_program(original(world, 't')).code;
    return bc::code_text(world.code, offset);
}

void load_graphics(World& world, int map) {
    if (!world.graphics) {
        world.graphics.emplace(bc::load_game_program(original(world, 't')));
        world.graphics->load_interface(original(world, 'a'));
    }
    load_tiles(world, map < 5 || map > 11 ? 1 : map == 5 ? 2 : 3);
    load_monsters(world, map);
}

void draw(World& world) {
    const bc::View view = bc::draw_view(world.state, world.graphics.value());
    world.picture.assign(view.pixels.begin(), view.pixels.end());
}

// Spielzuege und Regeln. Ergebnis: Pruefsumme ueber Rueckgabewert, Zufall, Spiegelung und Bild
std::uint32_t play(World& world, const bc::World& game, const Args& a, const auto& word) {
    bc::GameState& state = world.state;
    const auto number = [&](std::size_t i) { return static_cast<int>(static_cast<std::int16_t>(word(i))); };
    // Die beiden letzten Angaben beantworten, was ein Zauber fragt: welche Person, welches Feld
    const bc::Choices choices{.person = [&](int) { return static_cast<int>(a.at(a.size() - 2)); },
                              .square = [&] { return static_cast<int>(a.back()); },
                              .plaque = [&] { game.call(bc::Open::ReadPlaque, {1}); },
                              .done = [](bool, bool) {}};
    int result = 0;
    switch (a.at(0)) {
    case 0: bc::run_action(game, static_cast<std::uint8_t>(a.at(1))); break;
    case 1: bc::trigger(game, number(1), number(2), static_cast<std::uint8_t>(a.at(3))); break;
    case 2: bc::wake_monsters(game); break;
    case 3: bc::find_path(state, word(1), number(2), number(3), number(4), number(5)); break;
    case 4: bc::adjust_vitals(game, number(1), number(2), number(3), number(4)); break;
    case 5: bc::damage_character(game, number(1), word(2), number(3), a.at(4) != 0); break;
    case 6: bc::apply_item(game, number(1), number(2), number(3), static_cast<bc::Equip>(a.at(4))); break;
    case 7: result = bc::change_load(game, number(1), word(2), word(3)); break;
    case 8: bc::move_party(game, static_cast<bc::Direction>(a.at(1))); break;
    case 9: bc::turn_party(game, number(1)); break;
    case 10: bc::click_view(game, number(1), 0); break;
    case 11: bc::run_tick(game); break;
    case 12: result = bc::area_at(state, bc::var::PartyRegions, number(1), number(2), a.at(3) != 0); break;
    case 13: bc::set_off_rune(game, number(1)); break;
    case 14: bc::attack(game, choices, number(1), [](std::uint16_t) { return false; }); break;
    case 15: result = bc::throw_item(game, word(1), number(2), number(3), number(4)); break;
    case 16: bc::monster_act(game, word(1), number(2), number(3)); break;
    case 17: bc::monster_animate(game, word(1), number(2), number(3), number(4)); break;
    case 18: bc::bury_monster(game, word(1), number(2), number(3), a.at(4) != 0); break;
    case 19: bc::cast_spell(game, choices, number(1)); break;
    case 20: result = bc::use_item(game, choices, number(1), word(2)); break;
    default: throw std::runtime_error("unbekannter Spielzug");
    }
    Bytes all{static_cast<std::uint8_t>(result), state.mirrored, static_cast<std::uint8_t>(state.monster_jitter)};
    all.insert(all.end(), state.random.state.begin(), state.random.state.end());
    all.insert(all.end(), world.picture.begin(), world.picture.end());
    return crc32(all);
}

// Beide Flaechen mit dem Muster aus tools/oracle.py fuellen
void fill_pages(World& world, std::uint32_t seed) {
    if (!world.screen) {
        world.graphics->set_portraits(world.portraits);
        world.screen.emplace(world.graphics.value());
        world.panels.emplace(world.state, *world.screen);
    }
    bc::Screen& screen = *world.screen;
    screen.color_mode = 0;
    screen.compass = 4;
    screen.fallen.fill(false);
    world.timers.fill(0);
    world.panels->handle(bc::Open::SetCursor, {0});
    for (std::uint32_t page = 0; page < 2; ++page) {
        for (std::uint32_t p = 0; p < 6; ++p)
            for (std::uint32_t i = 0; i < 8000; ++i)
                screen.back().byte(p, i, static_cast<std::uint8_t>((i * 0x9E37 + seed * 0x3D + page * 7919 + p * 104729) >> 5));
        screen.flip();
    }
}

std::uint32_t panel(World& world, const Args& a) {
    const auto number = [&](std::size_t i) { return static_cast<int>(static_cast<std::int16_t>(a.at(i))); };
    bc::Screen& screen = world.screen.value();
    bc::Panels& panels = world.panels.value();
    screen.color_mode = 0;
    switch (a.at(0)) {
    case 0x148C8: panels.party(a.at(1) != 0, a.at(2) != 0); break;
    case 0x14DAC: panels.inventory(a.at(1) != 0, number(2)); break;
    case 0x15102: panels.pouches(a.at(1) != 0); break;
    case 0x11FDC: panels.pouch_content(); break;
    case 0x152D8: panels.book_page(); break;
    case 0x1546C: panels.book(a.at(1) != 0, a.at(2) != 0); break;
    case 0x154C2: panels.character_sheet(a.at(1) != 0); break;
    case 0xFDD8: panels.choose(number(1)); break;
    case 0xFD40: panels.status(number(1), number(2)); break;
    case 0x170A8: panels.vitals(number(1), a.at(2) != 0); break;
    case 0x3EBE: panels.hand_item(number(1), number(2), number(3)); break;
    case 0x3FF2: panels.hand_item_busy(number(1), number(2), number(3)); break;
    case 0x23CF4: panels.compass(number(1), a.at(2) != 0); break;
    default: throw std::runtime_error("unbekanntes Paneel");
    }
    world.picture = screen.front().all_pixels();
    std::ranges::copy(screen.back().all_pixels(), std::back_inserter(world.picture));
    Bytes all = world.picture;
    all.push_back(static_cast<std::uint8_t>(screen.regions >> 8));
    all.push_back(static_cast<std::uint8_t>(screen.regions));
    for (const bool fallen : screen.fallen) all.push_back(fallen);
    all.push_back(0);
    all.push_back(static_cast<std::uint8_t>(screen.color_mode));
    return crc32(all);
}

// Hauptschleife mit aufgezeichneten Eingaben. Danach verlaesst sie das Spiel, vorher eine offene Platzauswahl.
class Recorded : public bc::InputSource {
public:
    Recorded(bc::GameState& state, const Args& events) : state_(state), events_(events) {}
    bc::Controls* controls = nullptr;
    const bc::Screen* screen = nullptr;
    std::uint32_t map = 0;  // Pruefsumme der zuletzt gezeigten Karte der Zauberersicht und aller Auswahltafeln
    Bytes choices;
    int count = 0;
    bc::Input wait() override {
        if (screen->map) {
            Bytes all = screen->map->front();
            for (int y = 0; y < 20; ++y)
                for (int x = 0; x < 16; ++x) all.push_back(static_cast<std::uint8_t>(screen->map->stone_at(x, y)));
            map = crc32(all);
        } else if (state_.u16(bc::var::ScreenMode) == 10 || state_.u8(0x1A26) != 0) {  // Auswahltafel, Schriftrolle, Raetsel
            Bytes all;
            for (int shift = 24; shift >= 0; shift -= 8) all.push_back(static_cast<std::uint8_t>(map >> shift));
            const Bytes shown = screen->front().all_pixels();
            all.insert(all.end(), shown.begin(), shown.end());
            map = crc32(all);
            // zur Fehlersuche: die wievielte Auswahltafel statt der Endbilder verglichen wird
            if (const char* which = std::getenv("BC_CHOICES"); which != nullptr && count++ <= std::atoi(which)) choices = shown;
        }
        if (at_ == events_.size()) {
            if (state_.u16(bc::var::ScreenMode) == 10) return {bc::Input::RightOutside, 0, 0, 0};
            state_.set16(bc::var::Finished, 1);
            return {0x200, 0, 0, 0};
        }
        const auto next = [&] { return static_cast<int>(events_.at(at_++)); };
        const bc::Input in{next(), next(), next(), next()};
        if (std::getenv("BC_TRACE") != nullptr)  // zur Fehlersuche
            std::printf("  Bildschirm %d, zuletzt %x/%x, jetzt %x/%x bei %d,%d\n", state_.u16(bc::var::ScreenMode), state_.u16(bc::var::EventKind),
                        state_.u16(bc::var::EventData), in.kind, in.code, in.x, in.y);
        if (in.kind == bc::Input::Timer) controls->timers.at(static_cast<std::size_t>(in.code)) = 0;
        // Klicks daneben sind 0x20 und 0x80; hier findet der Port selbst heraus, was getroffen ist
        return {in.kind == 0x20 ? static_cast<int>(bc::Input::Left) : in.kind == 0x80 ? static_cast<int>(bc::Input::Right) : in.kind, in.code, in.x, in.y};
    }

private:
    bc::GameState& state_;
    const Args& events_;
    std::size_t at_ = 0;
};

// Uebergaenge: Pruefsumme jedes gezeigten Bildes, zuletzt beide Flaechen mit dem Zufall
std::uint32_t effect(World& world, const Args& a, Bytes& all) {
    if (std::getenv("BC_TRACE") != nullptr) std::printf("  Folge %x %d\n", a.at(0), a.at(1)), std::fflush(stdout);
    bc::Screen& screen = world.screen.value();
    const auto add = [&](const Bytes& what) {
        const std::uint32_t sum = crc32(what);
        for (int shift = 24; shift >= 0; shift -= 8) all.push_back(static_cast<std::uint8_t>(sum >> shift));
    };
    const auto planes = [](const bc::Canvas& page, Bytes& to) {
        for (std::size_t p = 0; p < 6; ++p) to.insert(to.end(), page.plane(p).begin(), page.plane(p).begin() + 8000);
    };
    screen.wait_frame = [&] {
        Bytes shown;
        planes(screen.front(), shown);
        add(shown);
    };
    screen.sound = [&](int number) {
        for (const int channel : {0, 1}) all.insert(all.end(), {0x50, static_cast<std::uint8_t>(number), 64, static_cast<std::uint8_t>(channel)});
    };
    if (a.at(0) == 0x26ADA) world.panels->transitions().cover();
    else if (a.at(0) == 0x26BA0) world.panels->transitions().stones();
    else {
        std::array<std::int32_t, 5> v{};
        for (std::size_t i = 1; i < a.size(); ++i) v.at(i - 1) = static_cast<std::int32_t>(a[i]);
        world.panels->handle(static_cast<bc::Open>(a.at(0)), {v[0], v[1], v[2], v[3], v[4]});
    }
    screen.wait_frame = nullptr;
    screen.sound = nullptr;
    Bytes last;
    planes(screen.front(), last), planes(screen.back(), last);
    std::ranges::copy(world.state.random.state, std::back_inserter(last));
    add(last);
    return 0;
}

std::uint32_t clicks(World& world, const bc::World& game, const Args& a, Bytes& all) {
    bc::Screen& screen = world.screen.value();
    Recorded input(world.state, a);
    bc::Controls controls(game, world.panels.value(), screen, input);
    input.controls = &controls;
    input.screen = &screen;
    controls.timers = world.timers;
    controls.run();
    // Zwischenspeicher fuer Texte (und Monsternester) und Dateinamen leert auch oracle.py nach jedem Aufruf
    for (int i = 0; i < 64; ++i) world.state.set8(0x1DAC + i, 0);
    world.timers = controls.timers;
    world.picture = screen.front().all_pixels();
    std::ranges::copy(screen.back().all_pixels(), std::back_inserter(world.picture));
    if (!input.choices.empty()) world.picture = input.choices;
    const auto word = [&](int v) { all.push_back(static_cast<std::uint8_t>(v >> 8)), all.push_back(static_cast<std::uint8_t>(v)); };
    word(screen.regions);
    for (const bool fallen : screen.fallen) all.push_back(fallen);
    word(screen.color_mode);
    for (std::size_t i = 1; i < world.timers.size(); ++i) word(world.timers[i]);
    all.push_back(world.state.mirrored);
    all.push_back(static_cast<std::uint8_t>(world.state.monster_jitter));
    std::ranges::copy(world.state.random.state, std::back_inserter(all));
    std::ranges::copy(world.panels->cursor(), std::back_inserter(all));
    word(static_cast<int>(input.map >> 16)), word(static_cast<int>(input.map & 0xFFFF));
    return crc32(world.picture);
}

// Was tools/oracle.py beim Klickvergleich festhaelt (CLICK_OPEN); alles andere zeichnet der Port wie das Original.
bool stays_open(bc::Open open) {
    using enum bc::Open;
    constexpr bc::Open kAll[] = {PlaySound, MonsterCry, MonsterStep, WaitFrames,
                                 Announce, ShowMessage, RestartTimer, ShowSpell, SetRamp};
    return std::ranges::find(kAll, open) != std::end(kAll);
}

// Menues: Pruefsumme der Farben vor jedem Bildwechsel und des ganzen Bildes vor jedem Ereignis. Sind die Ereignisse
// verbraucht, bricht der Lauf ab wie im Emulator.
class MenuRun : public bc::MenuHost {
public:
    explicit MenuRun(std::span<const std::uint32_t> events) : events_(events) {}
    struct Over {};
    std::uint32_t log = 0;
    std::size_t used = 0;
    void frame(const bc::MenuPicture& picture) override { note('F', picture); }
    Click click(const bc::MenuPicture& picture) override {
        const std::uint32_t event = next(picture, false);
        return {static_cast<std::int16_t>(event >> 16), static_cast<std::int16_t>(event)};
    }
    std::uint8_t key(const bc::MenuPicture& picture) override { return static_cast<std::uint8_t>(next(picture, true)); }

private:
    void note(char kind, const bc::MenuPicture& picture) {
        Bytes all{static_cast<std::uint8_t>(kind)};
        for (const std::uint16_t color : picture.colors()) all.push_back(static_cast<std::uint8_t>(color >> 8)), all.push_back(static_cast<std::uint8_t>(color));
        if (kind == 'W') all.insert(all.end(), picture.planes().begin(), picture.planes().end());
        log = crc32(all, log);
    }
    std::uint32_t next(const bc::MenuPicture& picture, bool key) {
        for (;;) {
            note('W', picture);
            if (used == events_.size()) throw Over{};
            const std::uint32_t event = events_[used++];
            if ((event >> 31 != 0) == key) return event;
        }
    }
    std::span<const std::uint32_t> events_;
};

std::uint32_t menus(World& world, const Args& a, const Bytes& given, Bytes& written) {
    MenuRun host(std::span(a).subspan(4));
    bc::Menus menus(bc::load_program(read_file(world.originals / "BlackCrypt")).code, host);
    bc::Configuration config;
    if (a.at(0) != 1) config.set(std::span(given).first(bc::Configuration::kSize));
    Bytes stored;
    int row = 0;
    bool done = true;
    try {
        if (a[0] == 0) row = menus.show(static_cast<bc::Menus::Which>(a.at(1)));
        if (a[0] == 1) menus.page(std::string_view(reinterpret_cast<const char*>(given.data()), given.size()), a.at(1) != 0);
        if (a[0] == 2) menus.configure(config, {[&]() -> std::optional<Bytes> {
                                                    return given.size() > 9 ? std::optional(Bytes(given.begin() + 9, given.end())) : std::nullopt;
                                                },
                                                [&](const bc::Configuration& c) {
                                                    const auto bytes = c.bytes();
                                                    if (given.at(8) != 0) stored.assign(bytes.begin(), bytes.end());
                                                    return given.at(8) != 0;
                                                }});
    } catch (const MenuRun::Over&) {
        done = false;
    }
    if (done != (a.at(2) != 0) || host.used != a.at(3)) throw std::runtime_error("Menue endet anders");
    if (a[0] != 1) {
        const auto bytes = config.bytes();
        written.assign(bytes.begin(), bytes.end());
        written.insert(written.end(), stored.begin(), stored.end());
    }
    Bytes all;
    for (int shift = 24; shift >= 0; shift -= 8) all.push_back(static_cast<std::uint8_t>(host.log >> shift));
    all.push_back(static_cast<std::uint8_t>(row >> 8)), all.push_back(static_cast<std::uint8_t>(row));
    return crc32(all);
}

// Gruppenerstellung: Eingaben je Bild, siehe creation_steps in tools/oracle.py
struct CreationRun : bc::CreationHost {
    explicit CreationRun(const Bytes& given) : inputs(given) {}
    const Bytes& inputs;
    std::size_t at = 0;
    unsigned flips = 0;
    std::uint32_t log = 0;

    Input frame(const bc::Creation& c) override {
        note_page(c);
        Bytes state;
        const auto put = [&](unsigned value) { state.push_back(static_cast<std::uint8_t>(value >> 8)), state.push_back(static_cast<std::uint8_t>(value)); };
        for (const unsigned shift : {8u, 0u})
            for (const std::uint16_t color : c.colors()) state.push_back(static_cast<std::uint8_t>(color >> shift));
        if (c.cursor().on)
            for (unsigned i = 0; i < 7; ++i) {
                put((static_cast<unsigned>(c.cursor().line) + 0x28 + (c.cursor().placed ? i : 0)) << 8 | 0x0F), put(0xFFFE);
                put(0x1A6), put(c.cursor().colors[i]);
            }
        log = crc32(state, log);
        if (std::getenv("BC_TRACE") != nullptr) {
            std::printf("Bild %d %08x ", static_cast<int>(at / 4), static_cast<unsigned>(log));
            for (const std::uint8_t b : state) std::printf("%02x", static_cast<unsigned>(b));
            std::printf("\n");
        }
        if (at + 4 > inputs.size()) throw std::runtime_error("Gruppenerstellung laeuft zu lange");
        std::uint32_t in = 0;
        for (int i = 0; i < 4; ++i) in = in << 8 | inputs[at++];
        return {static_cast<int>(in >> 17), static_cast<int>(in >> 9 & 0xFF), (in >> 8 & 1) != 0, static_cast<std::uint8_t>(in)};
    }
    void note_page(const bc::Creation& c) {
        if (std::exchange(flips, c.flips()) == c.flips()) return;
        for (std::size_t p = 0; p < 6; ++p) log = crc32(c.shown().plane(p), log);
        if (const char* trace = std::getenv("BC_TRACE"); trace != nullptr && at / 4 == static_cast<std::size_t>(std::atoi(trace))) {
            std::ofstream out("build/seite_port.bin", std::ios::binary);
            for (std::size_t p = 0; p < 6; ++p) out.write(reinterpret_cast<const char*>(c.shown().plane(p).data()), 8000);
        }
    }
};

std::uint32_t create_party(World& world, const Bytes& given, Bytes& written) {
    CreationRun host(given);
    bc::Creation creation(bc::load_program(original(world, 'p')), original(world, 'o'), host);
    creation.run();
    if (host.at != given.size()) throw std::runtime_error("Gruppenerstellung endet zu frueh");
    written = creation.characters(original(world, 's'));
    return host.log;
}

// Intro und Abspann, siehe show_steps in tools/oracle.py
struct ShowRun : bc::ShowHost {
    explicit ShowRun(const Bytes& given) : inputs(given) {}
    const Bytes& inputs;
    std::size_t at = 0;
    std::uint32_t log = 0;

    Input frame(const bc::Show& show) override {
        Bytes colors, sound;
        const auto put = [&](std::uint32_t value, int bytes) { while (bytes-- > 0) sound.push_back(static_cast<std::uint8_t>(value >> 8 * bytes)); };
        for (const std::uint16_t color : show.colors()) colors.push_back(static_cast<std::uint8_t>(color >> 8)), colors.push_back(static_cast<std::uint8_t>(color));
        for (std::size_t c = 0; c < 4; ++c) {
            const bc::Paula::Registers& r = show.paula()[c];
            const auto begun = show.paula().position(c);
            put(begun.at, 4), put(begun.bytes, 4), put(r.at, 4);
            put(r.words, 2), put(r.period, 2), put(r.volume, 2), put(r.on, 1);
        }
        log = crc32(sound, crc32(show.screen(), crc32(colors, log)));
        if (const char* trace = std::getenv("BC_TRACE"); trace != nullptr) {
            std::printf("Bild %d %08x %02x%02x %08x", static_cast<int>(at), static_cast<unsigned>(log), colors[2], colors[3], static_cast<unsigned>(crc32(show.screen())));
            for (std::size_t c = 0; c < 4; ++c)
                std::printf(" (%u %u %d) %u %u %u %u", show.paula().position(c).at, show.paula().position(c).bytes, show.paula()[c].on,
                            show.paula()[c].at, show.paula()[c].words, show.paula()[c].period, show.paula()[c].volume);
            std::printf("\n");
            std::fflush(stdout);
            if (at == static_cast<std::size_t>(std::atoi(trace)))
                std::ofstream("build/seite_port.bin", std::ios::binary).write(reinterpret_cast<const char*>(show.screen().data()), 48000);
        }
        if (at == inputs.size()) throw std::runtime_error("Bildfolge laeuft zu lange");
        const std::uint8_t in = inputs[at++];
        return {(in & 1) != 0, (in & 2) != 0};
    }
};

std::uint32_t show(World& world, const Args& a, const Bytes& given) {
    ShowRun host(given);
    if (a.at(0) == 0) bc::Intro(bc::load_program(original(world, 'q')), original(world, 'r'), host).run();
    else bc::Ending(bc::load_program(original(world, 'u')), original(world, 'v'), host).run();
    if (host.at != given.size()) throw std::runtime_error("Bildfolge endet zu frueh");
    return host.log;
}

// Tonauftraege: nach jedem die vier Kanaele, wie das Original sie im Bildwechsel setzt. Art 0 = Karte laden, 1 = Bildwechsel
std::uint32_t sounds(World& world, const Args& a, const Bytes& given) {
    if (a.at(0) == 0) {
        load_graphics(world, static_cast<int>(a.at(1)));
        world.mixer = {};
        world.mixer.load(given, world.graphics->buffer(0x28));
        return crc32(world.graphics->buffer(0x28));
    }
    const auto number = [&](std::size_t i) { return static_cast<int>(a.at(i)); };
    bc::Mixer& m = world.mixer;
    if (a[0] == 1) m.frame();
    if (a[0] == 2) m.play(number(1), number(2), number(3));
    if (a[0] == 3) m.step(number(1), number(2), number(3));
    if (a[0] == 4) m.cry(number(1), number(2), number(3));
    if (a[0] == 5) m.play(world.state, number(1), number(2) != 0, number(3), number(4));
    Bytes all;
    for (std::size_t c = 0; c < 4; ++c) {
        const bc::Paula::Registers& r = m.paula[c];
        const std::uint32_t at = r.at < bc::Mixer::kSamples ? 0xFFFFFFu : r.at - bc::Mixer::kSamples;
        const std::uint32_t lengths = static_cast<std::uint32_t>(r.words) << 16 | r.period;
        for (const int shift : {16, 8, 0}) all.push_back(static_cast<std::uint8_t>(at >> shift));
        for (const int shift : {24, 16, 8, 0}) all.push_back(static_cast<std::uint8_t>(lengths >> shift));
        all.push_back(static_cast<std::uint8_t>(r.volume)), all.push_back(r.on);
    }
    return crc32(all);
}

std::uint32_t run(World& world, int routine, const Args& a, const Bytes& given, Bytes& written, Calls& calls) {
    bc::GameState& state = world.state;
    const bc::OpenCall note = [&](bc::Open open, std::initializer_list<std::int32_t> arguments) {
        const int first = arguments.size() == 0 ? 0 : *arguments.begin();
        if ((open == bc::Open::CharacterDied || open == bc::Open::CloseDialog || open == bc::Open::SaveForEnding) && (routine != 19 || open == bc::Open::SaveForEnding)) return;  // Hinweis des Ports fuer die Paneele, kein eigener Aufruf
        if (routine == 19 && std::getenv("BC_TRACE") != nullptr) std::printf("    S1+%x(%d)\n", static_cast<unsigned>(open), first);
        if (routine == 19 && !stays_open(open)) {
            if (open == bc::Open::LoadTileset) load_tiles(world, first);
            else if (open == bc::Open::LoadMonsterSet) load_monsters(world, first);
            else if (!world.panels->handle(open, arguments)) calls.push_back({static_cast<std::uint32_t>(open), arguments});
            return;
        }
        calls.push_back({static_cast<std::uint32_t>(open), arguments});
        if (open == bc::Open::ShowMessage || open == bc::Open::Announce) {  // verglichen wird der Text
            std::string text = std::exchange(state.text, {}) + code_text(world, static_cast<std::size_t>(*arguments.begin()));
            if (open == bc::Open::Announce && arguments.size() == 3) {
                if (arguments.begin()[1] != 1) text += std::to_string(arguments.begin()[1]);
                text += code_text(world, static_cast<std::size_t>(arguments.begin()[2]));
                calls.back().arguments.resize(1);
            }
            calls.back().arguments[0] = static_cast<std::int32_t>(crc32(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size())));
        }
        if (!world.playing) return;
        if (open == bc::Open::LoadTileset) load_tiles(world, first);
        if (open == bc::Open::LoadMonsterSet) load_monsters(world, first);
        if (open == bc::Open::DrawView) {
            if (first == 0) bc::flip_view(state);
            draw(world);
        }
    };
    const bc::World game{state, world.dungeons, note};
    const auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(a.at(i)); };
    const auto word = [&](std::size_t i) { return static_cast<std::uint16_t>(a.at(i)); };
    switch (routine) {
    case 1:
        for (std::size_t i = 0; i < 6; ++i)
            state.random.state[i] = static_cast<std::uint8_t>(i < 2 ? a.at(0) >> (8 - 8 * i) : a.at(1) >> (40 - 8 * i));
        return 0;
    case 2: state.random.seed(a.at(0)); return 0;
    case 3: return state.random.below8(word(0));
    case 4: return state.random.below16(word(0));
    case 5:
        bc::schedule_event(state, {byte(0), a.at(1), byte(2), byte(3), byte(4), byte(5), word(6)});
        return 0;
    case 6: bc::remove_event(state, byte(0)); return 0;
    case 7: bc::cancel_events(state, byte(0), byte(1), byte(2), byte(3)); return 0;
    case 8:
        bc::run_tick(game);
        return state.random.state[0] * 0x1000000u + state.random.state[1] * 0x10000u + state.random.state[2] * 0x100u + state.random.state[3];
    case 9: world.dungeons = given; return 0;
    case 10: {
        const Bytes maps = world.dungeons;
        bc::load_game(state, world.portraits, world.dungeons, given, maps, note);
        written.assign(world.portraits.begin(), world.portraits.end());
        return crc32(world.dungeons);
    }
    case 11: written = bc::save_characters(state, world.portraits); return 0;
    case 12: bc::store_map(state, world.dungeons, a.at(0) != 0); return crc32(world.dungeons);
    case 13:
        bc::change_map(state, world.dungeons, static_cast<std::int32_t>(a.at(0)), word(1), note);
        return crc32(world.dungeons);
    case 14:
        load_graphics(world, static_cast<int>(a.at(0)));
        world.playing = a.size() > 1;
        state.under_water = a.size() > 2 && a[2] != 0;
        return 0;
    case 15: {
        if (a.at(0) != 0) bc::flip_view(state);
        draw(world);
        return crc32(world.picture);
    }
    case 16: return play(world, game, a, word);
    case 17: fill_pages(world, a.at(0)); return 0;
    case 18: return panel(world, a);
    case 19: return clicks(world, game, a, written);
    case 20: return effect(world, a, written);
    case 21: return menus(world, a, given, written);
    case 23: return create_party(world, given, written);
    case 24: return show(world, a, given);
    case 22: return sounds(world, a, given);
    default: throw std::runtime_error("unbekannte Routine");
    }
}

bool check(const std::filesystem::path& path, const std::filesystem::path& originals) {
    const Bytes data = read_file(path);
    const bc::BigEndianReader r(data);
    if (r.u32(0) != 0x42434F33) throw std::runtime_error("falsches Dateiformat");
    World world;
    world.originals = originals;
    bc::GameState& state = world.state;
    Bytes want(bc::GameState::kSize);
    std::size_t at = 4;
    int steps = 0, wrong = 0;
    for (; at < data.size(); ++steps) {
        const int routine = r.u8(at);
        Args args(r.u8(at + 1));
        at += 2;
        for (auto& arg : args) { arg = r.u32(at); at += 4; }
        const bool has_result = r.u8(at) != 0;
        const std::uint32_t result = r.u32(at + 1);
        at += 5;
        const auto blob = [&] {
            const std::size_t size = r.u32(at);
            if (size > data.size() - at - 4) throw std::out_of_range("Vorgaben abgeschnitten");
            const auto from = data.begin() + static_cast<std::ptrdiff_t>(at + 4);
            at += 4 + size;
            return Bytes(from, from + static_cast<std::ptrdiff_t>(size));
        };
        const Bytes given = blob(), want_file = blob();
        Bytes written;
        const int count = r.u16(at);
        at += 2;
        for (int i = 0; i < count; ++i, at += 3) want.at(r.u16(at)) = r.u8(at + 2);
        Calls want_calls(r.u16(at)), calls;
        at += 2;
        for (auto& call : want_calls) {
            call.routine = r.u32(at);
            call.arguments.resize(r.u8(at + 4));
            at += 5;
            for (auto& arg : call.arguments) { arg = static_cast<std::int32_t>(r.u32(at)); at += 4; }
        }
        if (routine == 0) {
            std::ranges::copy(want, state.bytes().begin());
            if (!given.empty()) std::ranges::copy(given, world.portraits.begin());
            continue;
        }
        const auto fail = [&] {
            std::printf("FEHLER %s Schritt %d, Routine %d(", path.filename().string().c_str(), steps, routine);
            for (const auto arg : args) std::printf("%d,", static_cast<int>(arg));
            std::printf(") Feld %d,%d Richtung %d: ", state.u16(bc::var::PartyX), state.u16(bc::var::PartyY), state.u16(bc::var::Facing));
        };
        std::uint32_t got = 0;
        try {
            got = run(world, routine, args, given, written, calls);
        } catch (const std::exception& e) {
            fail();
            std::printf("%s\n", e.what());
            print("bis dahin", calls, 0);
            return false;
        }
        if (calls != want_calls) {
            const auto from = static_cast<std::size_t>(std::ranges::mismatch(calls, want_calls).in1 - calls.begin());
            fail();
            std::printf("andere Aufrufe\n");
            print("Port", calls, from);
            print("Original", want_calls, from);
            return false;
        }
        if (written != want_file && (routine >= 21 || given.empty() || given == world.picture)) {
            const auto from = std::ranges::mismatch(written, want_file).in1 - written.begin();
            fail();
            std::printf("Datei (%zu statt %zu Bytes) anders ab %td:", written.size(), want_file.size(), from);
            for (std::size_t i = static_cast<std::size_t>(from); i < std::min({written.size(), want_file.size(), static_cast<std::size_t>(from) + 8}); ++i)
                std::printf(" %02x/%02x", written[i], want_file[i]);
            std::printf("\n");
            return false;
        }
        if (routine >= 15 && routine < 21 && !given.empty() && given != world.picture) {  // Vorgaben mit BC_PICTURES: Bilder ablegen
            const auto differ = std::ranges::count_if(std::views::iota(std::size_t{0}, given.size()),
                                                      [&](std::size_t i) { return given[i] != world.picture[i]; });
            std::printf("%s Schritt %d: %d Punkte anders, Feld %d/%d Richtung %d\n", path.filename().string().c_str(), steps, static_cast<int>(differ),
                        state.u16(bc::var::PartyX), state.u16(bc::var::PartyY), state.u16(bc::var::Facing));
            std::ofstream out(path.string() + "." + std::to_string(steps) + ".raw", std::ios::binary);
            for (const Bytes* one : {&given, &std::as_const(world.picture)})
                out.write(reinterpret_cast<const char*>(one->data()), static_cast<std::streamsize>(one->size()));
            if (++wrong == 6) return false;
            continue;
        }
        if (has_result && got != result) {
            fail();
            std::printf("Ergebnis %u statt %u\n", got, result);
            return false;
        }
        if (std::memcmp(state.bytes().data(), want.data(), want.size()) == 0) continue;
        const auto [a, b] = std::ranges::mismatch(state.bytes(), want);
        if (b != want.end()) {
            const auto offset = static_cast<int>(b - want.begin()) - bc::GameState::kA4;
            fail();
            std::printf("A4%+d ist %02x statt %02x\n", offset, *a, *b);
            return false;
        }
    }
    std::printf("%s: %d Schritte gleich mit dem Original\n", path.filename().string().c_str(), steps);
    return steps > 0 && wrong == 0;
}

}  // namespace

int main(int argc, char** argv) {
    const std::filesystem::path folder = argc > 1 ? argv[1] : "";
    bool good = true;
    try {
        std::vector<std::string> names{"random", "events", "tick", "saves", "menus", "sound", "creation", "show"};
        for (int n = 1; n <= 6; ++n) names.push_back("panels0" + std::to_string(n));
        names.insert(names.end(), {"effects04", "effects05", "effects08", "effects13"});
        for (const std::string part : {"clicks", "views", "rules", "play", "fight", "magic"})
            for (int map = 1; map <= 13; ++map) names.push_back(part + (map < 10 ? "0" : "") + std::to_string(map));
        int checked = 0;
        for (const auto& name : names) {
            if (argc > 3 && !name.starts_with(argv[3])) continue;  // nur einen Teil pruefen
            ++checked;
            const auto path = folder / (name + ".bin");
            if (!std::filesystem::exists(path)) {
                std::printf("%s fehlt: tools/oracle.py ausfuehren\n", name.c_str());
                return 77;
            }
            good = check(path, argc > 2 ? argv[2] : "original/amiga") && good;
        }
        if (checked == 0) throw std::runtime_error("kein Teil passt zu diesem Namen");
    } catch (const std::exception& e) {
        std::printf("FEHLER: %s\n", e.what());
        return 1;
    }
    return good ? 0 : 1;
}
