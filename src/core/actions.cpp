#include "core/actions.h"

#include <algorithm>
#include <stdexcept>

#include "core/automap.h"
#include "core/characters.h"
#include "core/events.h"
#include "core/items.h"
#include "core/mapstore.h"
#include "core/monster_ai.h"
#include "core/monsters.h"
#include "core/objects.h"
#include "core/viewport.h"

namespace bc {
namespace {

constexpr int kPartyHeld = 0x1D34D;  // "PARTY HELD"

// Aktionsdatensatz
namespace action {
constexpr int Code = 0, Stage = 1, X = 2, Y = 3, Count = 4, Delay = 5, Value = 6, Next = 7;
}  // namespace action
int action_address(std::uint8_t number) { return var::Actions + 8 * number; }

void place_party(GameState& s, int x, int y) {
    s.set16(var::PartyX, static_cast<std::uint16_t>(x));
    s.set16(var::PartyY, static_cast<std::uint16_t>(y));
}

// S1+0xC2DA: Grube geht auf. Gegenstaende und die Gruppe fallen zum Ziel.
void open_pit(const World& w, std::uint16_t pit, int x, int y) {
    GameState& s = w.state;
    const int to_x = s.u16(object_address(pit) + object::WordC), to_y = s.u16(object_address(pit) + object::WordE);
    int steps = 0;
    for (std::uint16_t id = square_object(s.u32(cell_address(x, y))); id != 0;) {
        if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
        const int o = object_address(id);
        const std::uint16_t next = s.u16(o + object::Next);
        const int quarter = s.u8(o + 4) & 0xF0;
        if ((s.u16(o) & 0x7FFF) != 0 && (quarter == 0x90 || quarter == 0x30 || quarter == 0x60 || quarter == 0xC0)) {
            s.set8(var::RedrawView, 1);
            unlink_object(s, id, x, y);
            link_object(s, id, to_x, to_y);
        }
        id = next;
    }
    if (s.u16(var::PartyX) != x || s.u16(var::PartyY) != y) return;
    refresh_screen(w);
    w.call(Open::FallOut);
    place_party(s, to_x, to_y);
    fall_damage(w);
    flip_view(s);
    w.call(Open::DrawView, {1});
    w.call(Open::FallIn);
    wake_monsters(w);
    reveal_map(w.state);
}

}  // namespace

void hold_party(const World& w, int ticks) {
    GameState& s = w.state;
    s.set16(var::HoldLeft, static_cast<std::uint16_t>(s.u16(var::HoldLeft) + ticks));
    if (const int mode = s.u16(var::ScreenMode); mode == 1 || mode == 10) {
        w.call(Open::DrawPartyPanel, {1, 1});
        s.set8(var::RedrawPanel, 1);
    }
    w.call(Open::ShowMessage, {kPartyHeld, 1, 0x12});
    s.set16(var::KeysHead, 0);
    s.set16(var::KeysTail, 0);
}

namespace {

// S1+0xC052: alle lassen fallen, was sie in den Haenden halten, auch den Gegenstand am Mauszeiger
void drop_hands(const World& w, int x, int y) {
    GameState& s = w.state;
    std::uint16_t tail = last_object(s, x, y);
    for (int k = 0; k < 4; ++k) {
        if (!is_alive(s, k)) continue;
        for (int slot = 2; slot <= 3; ++slot) {
            const int at = character_address(k) + who::Items + 2 * slot;
            const std::uint16_t item = s.u16(at);
            if (item == 0) continue;
            apply_item(w, k, 0, slot, Equip::Off);
            s.set16(at, 0);
            change_load(w, 0, 0, item);  // Fehler des Originals: entlastet immer die erste Figur
            place_object(w, tail, item, x, y);
        }
    }
    switch (s.u16(var::ScreenMode)) {
    case 1:
        w.call(Open::DrawPartyPanel, {1, 1});
        s.set8(var::RedrawPanel, 1);
        break;
    case 2:
        w.call(Open::DrawInventory, {0, 0});
        s.set8(var::RedrawPanel, 1);
        s.set8(var::RedrawSheet, 1);
        break;
    case 4:
        w.call(Open::DrawBelongings, {0});
        s.set8(var::RedrawPanel, 1);
        break;
    case 10: s.set8(var::PanelChanged, 1); break;
    default: break;
    }
    if (const std::uint16_t item = s.u16(var::CursorItem); item != 0) {
        place_object(w, tail, item, x, y);
        s.set16(var::CursorItem, 0);
        w.call(Open::SetCursor, {0});
    }
    s.set8(var::RedrawView, 1);
}

// S1+0xC236 und +0xC288: Feuer- und Eisfalle
void spring_trap(const World& w, int picture, int strength) {
    refresh_screen(w);
    w.sound(10);
    w.call(Open::ShowSpell, {picture, 0, 0, 0, w.state.u16(var::OnWater)});
    damage_party(w, 5, static_cast<std::uint16_t>(5 * strength), 4);
}

// 0 = umschalten, 1 und 2 = fester Wert
int choose(int now, int which, int first, int second) { return which == 0 ? now ^ 1 : which == 1 ? first : second; }

}  // namespace

void refresh_screen(const World& w) {
    GameState& s = w.state;
    const auto on = [&](int flag) { return s.u8(flag) != 0; };
    if (on(var::RedrawView)) {
        w.call(Open::DrawView, {1});
        reveal_map(w.state);
    }
    if (on(var::RedrawBook) && s.u16(var::ScreenMode) == 3) w.call(Open::DrawSpellBook);
    if (on(var::RedrawView) || on(var::RedrawPanel) || on(var::RedrawBook) || on(var::RedrawSheet)) w.call(Open::FlipScreen);
    if (on(var::RedrawView)) w.call(Open::CopyView);
    if (on(var::RedrawPanel) || on(var::RedrawBook)) w.call(Open::CopyPanel);
    if (on(var::RedrawSheet)) w.call(Open::CopySheet);
    for (const int flag : {var::RedrawSheet, var::RedrawPanel, var::RedrawBook, var::RedrawView}) s.set8(flag, 0);
}

void crush_monsters(GameState& s, int x, int y) {
    int steps = 0;
    for (std::uint16_t id = square_object(s.u32(cell_address(x, y))); id != 0;) {
        if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
        const int o = object_address(id);
        const std::uint16_t next = s.u16(o + object::Next);
        if (is_monster(s, id)) {
            const std::uint16_t second = s.u16(o + object::Word10);
            unlink_object(s, id, x, y);
            for (std::uint16_t item = s.u16(o + object::WordA); item != 0;) {
                const std::uint16_t after = s.u16(object_address(item) + object::Next);
                free_object(s, item);
                item = after;
                if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
            }
            // Bewusst anders als S1+0xC41A: Dort bleiben die Ereignisse des Monsters stehen, und was den Datensatz danach
            // bekommt, handelt als Monster; das Original kann sich daran aufhaengen (re/notes/durchspielen.md).
            cancel_monster(s, id);
            free_object(s, id);
            free_object(s, second);
        }
        id = next;
    }
}

void fall_damage(const World& w) {
    GameState& s = w.state;
    w.call(Open::ClearView, {0});
    w.call(Open::FlipScreen);
    w.call(Open::ClearView, {0});
    for (int k = 0; k < 4; ++k) {
        const int at = character_address(k);
        if (!is_alive(s, k) || s.u8(at + who::Levitating) != 0) continue;
        s.set8(var::RedrawView, 0);
        const int dexterity = static_cast<std::int8_t>(s.u8(at + who::Dexterity));
        const int bound = dexterity > 15 ? dexterity - 10 : dexterity + 5;
        const int amount = s.random.below16(static_cast<std::uint16_t>(bound)) + 5;
        damage_character(w, k, static_cast<std::uint16_t>(amount), 4, true);
    }
    s.set8(var::RedrawView, 0);
    refresh_screen(w);
}

void set_off_rune(const World& w, int stepped_x) {
    GameState& s = w.state;
    for (const int flag : {var::RedrawSheet, var::RedrawPanel, var::RedrawBook, var::RedrawView}) s.set8(flag, 0);
    const int x = s.u16(var::PartyX), y = s.u16(var::PartyY);
    const std::uint16_t rune = find_object(s, x, y, 0x10);
    const int o = object_address(rune);
    const int kind = s.u16(o + object::Word10), strength = s.u16(o + object::WordE);
    w.sound(10);
    w.call(Open::ShowSpell, {static_cast<std::uint16_t>(kind + 4), 0, 0, 0, s.u16(var::OnWater)});

    // Bei unbekannter Art (kommt in den Karten nicht vor) rechnet das Original mit Resten aus dem
    // Bewegungscode weiter: 0xFFFF Schaden, Zufallsgrenze ist die Spalte
    auto base = static_cast<std::uint16_t>(0xFFFF), bound = static_cast<std::uint16_t>(stepped_x);
    bool done = false;
    const auto health = [&](int k) { return static_cast<std::int16_t>(s.u16(character_address(k) + who::Health)); };
    if (kind == 1 && strength != 0) {
        bound = 0;  // toetet alle
    } else if (kind == 1) {  // alle auf 1 LP
        for (int k = 0; k < 4; ++k)
            if (health(k) > 1) damage_character(w, k, static_cast<std::uint16_t>(health(k) - 1), 4, true);
        done = true;
    } else if (kind == 2 || kind == 3) {  // Feuer, Eis
        base = 5;
        bound = static_cast<std::uint16_t>(5 * strength);
    } else if (kind == 4) {  // Giftwolke
        for (int k = 0; k < 4; ++k) {
            const int at = character_address(k);
            if (health(k) <= 1 || s.u8(at + who::PoisonSafe) != 0) continue;
            const int amount = s.random.below16(10) + 1;
            s.set8(at + who::Poison, static_cast<std::uint8_t>(s.u8(at + who::Poison) + 1));
            damage_character(w, k, static_cast<std::uint16_t>(amount), 5, true);
        }
        done = true;
    }
    unlink_object(s, rune, x, y);
    free_object(s, rune);
    s.set16(var::SpinObject, 0);
    if (done) refresh_screen(w);
    else damage_party(w, base, bound, 4);
}

void build_screen(const World& w) {
    w.call(Open::StoneTiles);
    w.call(Open::FlipScreen);
    w.call(Open::Fade, {0, 1});
    w.call(Open::ClearPage);
    w.call(Open::DrawView, {1});
    w.call(Open::DrawPartyPanel, {0, 0});
    w.call(Open::WipeBlocks);
}

void start_screen(const World& w) {
    GameState& s = w.state;
    for (const int at : {var::OnWater, var::KeysHead, var::KeysTail}) s.set16(at, 0);
    s.set16(var::ScreenMode, 1);
    w.call(Open::ShowWithColors, {1});
    build_screen(w);
    show_cursor_item(w, false);
    wake_monsters(w);
    w.call(Open::RestartTimer);
}

void enter_map(const World& w, int map) {
    GameState& s = w.state;
    w.call(Open::LeaveView);
    s.set16(var::ColorRamp, s.u16(var::MapRamps + 2 * (map - 1)));
    change_map(s, w.dungeons, s.u16(var::Map), map, w.open);
    start_screen(w);
}

void run_action(const World& w, std::uint8_t number) {
    GameState& s = w.state;
    const int at = action_address(number);
    const int x = s.u8(at + action::X), y = s.u8(at + action::Y), value = s.u8(at + action::Value);
    const std::uint8_t code = s.u8(at + action::Code);
    const auto redraw = [&] { s.set8(var::RedrawView, 1); };
    // Zustand der ersten Einrichtung dieses Typs; f liefert den neuen Wert
    const auto change = [&](int type, int field, auto f) -> std::uint16_t {
        const std::uint16_t id = find_object(s, x, y, static_cast<std::uint8_t>(type));
        if (id != 0) s.set16(object_address(id) + field, static_cast<std::uint16_t>(f(s.u16(object_address(id) + field))));
        return id;
    };
    // Saeule, Zauberfeld, Grube: 0 = wirksam und zerquetscht Monster, 1 = weg
    const auto obstacle = [&](int type, int which, bool pit = false) {
        const std::uint16_t id = change(type, object::WordA, [&](int v) { return choose(v, which, 0, 1); });
        if (id == 0) return;
        if (which != 2 && s.u16(object_address(id) + object::WordA) == 0) {
            crush_monsters(s, x, y);
            if (pit) open_pit(w, id, x, y);
        }
        redraw();
    };
    const auto square = [&](auto f) { s.set32(cell_address(x, y), f(s.u32(cell_address(x, y)))); };

    switch (code) {
    case 0x00: square([](std::uint32_t v) { return v ^ 0x40000000u; }); break;  // Zauber scheitern hier
    case 0x01: square([](std::uint32_t v) { return v | 0x40000000u; }); break;
    case 0x02: square([](std::uint32_t v) { return v & ~0x40000000u; }); break;
    case 0x03: case 0x04: case 0x05: obstacle(0x17, code - 0x03); break;
    case 0x06: case 0x07: case 0x08: obstacle(0x14, code - 0x06, true); break;
    case 0x09: case 0x0A: case 0x0B:  // Teleporter
        if (change(0x12, object::WordA, [&](int v) { return choose(v, code - 0x09, 0, 1); }) != 0) redraw();
        break;
    // Bit 1 sperrt einen Ausloeser
    case 0x0C: change(value, object::WordA, [](int v) { return v ^ 2; }); break;
    case 0x0D: case 0x16: change(value, object::WordA, [](int v) { return v & ~2; }); break;
    case 0x0E: case 0x17: change(value, object::WordA, [](int v) { return v | 2; }); break;
    case 0x0F: case 0x10: case 0x11: {  // Waende
        const std::uint32_t wall = (value & 63) < 32 ? 0x1000u << (value & 63) : 0;
        square([&](std::uint32_t v) { return code == 0x0F ? v ^ wall : code == 0x10 ? v | wall : v & ~wall; });
        redraw();
        break;
    }
    case 0x12: spawn_monster(w, value, x, y, 0, true); break;
    case 0x13: hold_party(w, value); break;
    case 0x14: drop_hands(w, x, y); break;
    case 0x15:  // Gruppe versetzen, auf Wunsch auf eine andere Karte
        refresh_screen(w);
        place_party(s, x, y);
        if (value != 0) {
            enter_map(w, value);
        } else {
            flip_view(s);
            w.call(Open::DrawView, {1});
            w.call(Open::WipeView, {0});
        }
        wake_monsters(w);
        reveal_map(w.state);
        break;
    case 0x18: case 0x19: case 0x1A: {  // Tuer umschalten, auf, zu
        const std::uint16_t id = change(0x11, object::WordE, [&](int v) { return code == 0x18 ? v ^ 1 : (v & 0xFE) + (code == 0x19); });
        if (id == 0) break;
        if ((s.u16(object_address(id) + object::WordE) & 1) == 0) crush_monsters(s, x, y);
        redraw();
        break;
    }
    case 0x1C: spring_trap(w, 6, value); break;
    case 0x1D: spring_trap(w, 7, value); break;
    case 0x1E:  // wie 0x15 mit value 0, dazu neue Farbreihe
        refresh_screen(w);
        w.call(Open::ClearView, {0});
        w.call(Open::WipeView, {0});
        s.set16(var::ColorRamp, static_cast<std::uint16_t>(value));
        w.call(Open::SetRamp, {value});
        place_party(s, x, y);
        flip_view(s);
        w.call(Open::DrawView, {1});
        w.call(Open::WipeView, {0});
        wake_monsters(w);
        reveal_map(w.state);
        break;
    case 0x1F:
        s.set16(var::ColorRamp, static_cast<std::uint16_t>(value));
        w.call(Open::SetRamp, {value});
        break;
    case 0x20: case 0x21: case 0x22: obstacle(0x10, code - 0x20); break;
    case 0x23:
        crush_monsters(s, x, y);
        redraw();
        break;
    default: break;
    }
    // Das Original liest die Nummer hier neu: Nach einem Kartenwechsel steht dort eine andere Aktion
    const std::uint8_t after = s.u8(at + action::Code);
    if ((after >= 0x03 && after <= 0x08) || (after >= 0x0F && after <= 0x11) || (after >= 0x18 && after <= 0x1A)
        || (after >= 0x20 && after <= 0x23))
        w.sound_at(10, x, y);
}

void trigger(const World& w, int x, int y, std::uint8_t type) {
    GameState& s = w.state;
    const std::uint16_t id = find_object(s, x, y, type);
    const int o = object_address(id);
    if (id == 0 || s.u16(o + object::WordA) != 0) return;  // gesperrt oder wartet noch
    const auto is = [&](int wanted) { return s.u8(o + object::Type) == wanted; };
    constexpr int kPressed = 8;
    if (is(0x1D)) {
        s.set16(o + kPressed, static_cast<std::uint16_t>(1 - s.u16(o + kPressed)));
        w.call(Open::DrawView, {1});
        w.call(Open::FlipScreen);
        w.call(Open::CopyView);
    }
    if (is(0x1E)) s.set16(o + kPressed, static_cast<std::uint16_t>(1 - s.u16(o + kPressed)));

    auto stage = static_cast<std::uint8_t>(s.u8(o + object::Word10 + 1) + 1);
    const std::uint8_t first = s.u8(o + object::WordC + 1);
    std::uint8_t current = first, longest = 0;
    bool more = true;
    for (const int flag : {var::RedrawSheet, var::RedrawPanel, var::RedrawBook}) s.set8(flag, 0);
    if (!is(0x1E) || s.u8(o + object::Value) != 1) w.sound(5);
    const auto field = [&](int which) { return action_address(current) + which; };
    const std::uint32_t tick = s.u32(var::Tick);

    for (int guard = 0; current != 0 && more && s.u8(field(action::Stage)) == stage; ++guard) {
        if (guard > 256) throw std::runtime_error("Aktionskette ist beschaedigt");
        const auto count = static_cast<std::int8_t>(s.u8(field(action::Count)));
        if (count != 0) {  // negativ = beliebig oft
            if (count > 0) s.set8(field(action::Count), static_cast<std::uint8_t>(count - 1));
            const std::uint8_t delay = s.u8(field(action::Delay));
            if (delay == 0) {
                run_action(w, current);
            } else {
                schedule_event(s, {0x28, tick + delay, s.u8(field(action::X)), s.u8(field(action::Y)),
                                   s.u8(field(action::Value)), s.u8(field(action::Code)), 0});
                longest = std::max(longest, delay);
            }
        }
        current = s.u8(field(action::Next));
        if (current == first) more = false;
    }
    if (longest != 0 && !is(0x1F)) {  // so lange gesperrt, Ereignis 0x29 hebt das auf
        schedule_event(s, {0x29, tick + longest, static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y),
                           s.u8(o + object::Type), 0, 0});
        s.set16(o + object::WordA, static_cast<std::uint16_t>(s.u16(o + object::WordA) + 1));
    }
    if (!more || (current != 0 && s.u8(field(action::Stage)) <= stage)) stage = 0;
    s.set16(o + object::WordC, current);
    s.set16(o + object::Word10, stage);
    refresh_screen(w);
}

}  // namespace bc
