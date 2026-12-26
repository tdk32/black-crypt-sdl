#include "core/party.h"

#include <stdexcept>

#include "core/actions.h"
#include "core/automap.h"
#include "core/characters.h"
#include "core/combat.h"
#include "core/items.h"
#include "core/monsters.h"
#include "core/objects.h"
#include "core/viewport.h"
#include "formats/hunk.h"

namespace bc {
namespace {

// Meldungen, Offsets in S1
constexpr int kDoorWillNotClose = 0x1D6FE, kDoorLocked = 0x1D716, kNotInAlcove = 0x1D729, kKeyDoesNotFit = 0x1D8A0;

Offset party_square(const GameState& s) { return {s.u16(var::PartyX), s.u16(var::PartyY)}; }
Offset square_ahead(const GameState& s) {
    const Offset p = party_square(s), d = facing_offset(s.u16(var::Facing));
    return {p.x + d.x, p.y + d.y};
}
bool wall_ahead(const GameState& s) {
    const Offset p = party_square(s);
    return (square_walls(square_at(s, p.x, p.y)) & (1 << (s.u16(var::Facing) & 3))) != 0;
}
void place_party(GameState& s, Offset p) {
    s.set16(var::PartyX, static_cast<std::uint16_t>(p.x));
    s.set16(var::PartyY, static_cast<std::uint16_t>(p.y));
}

enum class Step { Free, Blocked, Pit, Stairs, Turner, Rune, Plate, Field, Monster, Teleporter };

// S1+0x27BAA: Das erste wirksame Objekt auf dem Feld der Gruppe entscheidet. Gruben, Treppen und
// Teleporter versetzen und drehen sie sofort.
Step enter_square(const World& w) {
    GameState& s = w.state;
    const Offset p = party_square(s);
    int steps = 0;
    for (std::uint16_t id = square_object(square_at(s, p.x, p.y)); id != 0;) {
        if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
        const int o = object_address(id);
        id = s.u16(o + object::Next);
        if ((s.u8(o) & 0x80) != 0) return Step::Monster;
        const bool active = s.u16(o + object::WordA) == 0;
        const int kind = s.u16(o + object::Word10), type = s.u8(o + object::Type);
        switch (type) {
        case 0x11:
            if ((s.u8(o + object::WordE + 1) & 1) == 0) return Step::Blocked;
            break;
        case 0x14: case 0x12:
            if (!active) break;
            if (s.u16(var::Idle) != 1) return Step::Blocked;
            if (type == 0x14 && kind == 1) break;  // Loch in der Decke
            // Hier traegt das Original in die Karte ein (+0x27C52), aber mit falschem A4: ohne Wirkung
            if (kind != 4) place_party(s, {s.u16(o + object::WordC), s.u16(o + object::WordE)});
            s.set16(var::Facing, static_cast<std::uint16_t>((s.u16(o + 8) + s.u16(var::Facing)) & 3));
            if (type == 0x14) return Step::Pit;
            return kind == 2 || kind == 3 ? Step::Stairs : kind == 4 ? Step::Turner : Step::Teleporter;
        case 0x17: case 0x2F:
            if (active) return Step::Blocked;
            break;
        case 0x10:
            if (!active) break;
            if (s.u16(o + object::WordC) == 3) return Step::Rune;
            if (s.u16(o + object::WordC) == 2) return Step::Field;
            break;
        case 0x1E:
            if (active) return Step::Plate;
            break;
        case 0x1F: return Step::Blocked;
        default: break;
        }
    }
    return Step::Free;
}

void draw_compass(const World& w) {
    GameState& s = w.state;
    if (s.u16(var::ScreenMode) == 1 && s.u16(var::CompassLeft) != 0) w.call(Open::DrawCompass, {s.u16(var::Facing), 1});
}

void take_stairs(const World& w, Offset stepped) {
    GameState& s = w.state;
    const std::uint16_t stairs = find_object(s, stepped.x, stepped.y, 0x12);
    if (const std::uint8_t map = s.u8(object_address(stairs) + object::Value); map != 0) {
        enter_map(w, map);
        return;
    }
    const Offset p = party_square(s);
    const int water = (square_type(square_at(s, p.x, p.y)) & kSquareWater) != 0 ? 1 : 0;
    if (water != s.u16(var::OnWater)) {
        w.call(Open::WaterChange, {0});
        w.call(Open::FlipScreen);
        w.call(Open::WipeWater);
    }
    flip_view(s);
    w.call(Open::DrawView, {1});
    w.call(Open::WipeStairs);
}

// S1+0x11502: Gegenstand aus einem Viertel aufnehmen oder den am Mauszeiger dort ablegen
void swap_item(const World& w, int side, Offset at, std::uint16_t alcove) {
    GameState& s = w.state;
    std::uint16_t found = 0, before = 0, last = 0, pit = 0;
    int steps = 0;
    for (std::uint16_t id = square_object(square_at(s, at.x, at.y)); id != 0; id = s.u16(object_address(id) + object::Next)) {
        if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
        const int o = object_address(id);
        const std::uint8_t type = s.u8(o + object::Type);
        if ((s.u8(o + 4) & 0xF0) == side && type != 0x16) {
            found = id;
            before = last;
        }
        if (type == 0x14 && s.u16(o + object::Word10) == 0 && s.u16(o + object::WordA) == 0) pit = id;
        last = id;
    }
    const auto set_first = [&](Offset p, std::uint16_t id) {
        const int cell = cell_address(p.x, p.y);
        s.set32(cell, (s.u32(cell) & 0xFFFFF000u) + id);
    };
    const auto show = [&] {
        w.call(Open::DrawView, {1});
        if (s.u16(var::CursorItem) != 0) show_cursor_item(w, true);
        else w.call(Open::SetCursor, {0});
        w.call(Open::FlipScreen);
        w.call(Open::CopyView);
    };
    const auto effort = [&] { adjust_vitals(w, s.u16(var::CursorOwner), -1, 0, 0); };

    const std::uint16_t held = s.u16(var::CursorItem);
    const std::uint16_t item = held != 0 ? held : found;
    if (item == 0) return;
    const int o = object_address(item);
    if (held == 0) {
        const std::uint16_t next = s.u16(o + object::Next);
        if (before != 0) s.set16(object_address(before) + object::Next, next);
        else set_first(at, next);
        s.set16(o + object::Next, 0);
        s.set16(var::CursorItem, item);
        show();
        effort();
    } else {
        if (pit != 0) {  // faellt durch
            at = {s.u16(object_address(pit) + object::WordC), s.u16(object_address(pit) + object::WordE)};
            last = last_object(s, at.x, at.y);
        }
        if (last != 0) s.set16(object_address(last) + object::Next, item);
        else set_first(at, item);
        s.set16(o + object::Next, 0);
        s.set8(o + 4, static_cast<std::uint8_t>((s.u8(o + 4) & 0xF) + side));
        s.set16(var::CursorItem, 0);
        if (pit == 0) {
            const std::uint16_t weight = item_weight(s, item).weight;
            show();
            if (weight >= 300 && alcove == 0) {  // schwer genug fuer eine Bodenplatte
                s.set8(var::RedrawView, 1);
                trigger(w, at.x, at.y, 0x1E);
            }
        } else {
            w.call(Open::SetCursor, {0});
        }
        effort();
    }

    if (alcove == 0) return;
    // Nische als Ausloeser: 1 = Ablegen, 2 = Ablegen eines bestimmten Gegenstands, 3 und 4 = Entnehmen
    const int n = object_address(alcove), when = s.u16(n + object::WordE);
    if (when == 0 || s.u16(n + object::WordC) == 0) return;
    const bool wanted = s.u8(n + object::Value) == s.u16(o);
    if (held == 0 ? when == 3 || (when == 4 && wanted) : when == 1 || (when == 2 && wanted)) {
        const Offset p = party_square(s);
        trigger(w, p.x, p.y, 0x16);
    }
}

}  // namespace

void turn_party(const World& w, int delta) {
    GameState& s = w.state;
    s.set16(var::Facing, static_cast<std::uint16_t>((s.u16(var::Facing) + delta) & 3));
    for (int k = 0; k < 4; ++k) adjust_vitals(w, k, -1, -1, -1);
    draw_compass(w);
    w.call(Open::DrawView, {0});
    draw_compass(w);
}

void move_party(const World& w, Direction direction) {
    GameState& s = w.state;
    const int travel = (s.u16(var::Facing) + static_cast<int>(direction)) & 3;
    const Offset from = party_square(s), d = facing_offset(travel), stepped{from.x + d.x, from.y + d.y};
    const std::uint32_t old_square = square_at(s, from.x, from.y);
    if ((square_walls(old_square) & (1 << travel)) != 0) {
        w.sound(8);
        return;
    }
    place_party(s, stepped);
    const Step step = enter_square(w);
    if (step == Step::Blocked || step == Step::Field || step == Step::Monster) {
        place_party(s, from);
        if (step != Step::Monster) w.sound(8);
        if (step == Step::Field) w.call(Open::ShowField, {1});
        return;
    }
    draw_compass(w);
    switch (step) {
    case Step::Pit: {
        const Offset landed = party_square(s);
        place_party(s, stepped);
        w.call(Open::DrawView, {0});
        w.call(Open::FallOut);
        fall_damage(w);
        flip_view(s);
        place_party(s, landed);
        w.call(Open::DrawView, {1});
        w.call(Open::FallIn);
        break;
    }
    case Step::Stairs: take_stairs(w, stepped); break;
    case Step::Teleporter: case Step::Turner:
        if (step == Step::Teleporter) w.sound(13);
        flip_view(s);
        w.call(Open::DrawView, {1});
        w.call(Open::WipeTeleport);
        break;
    default: {
        // Zwischen hell und dunkel blendet das Original ueber, ausser mit Licht
        const Offset p = party_square(s);
        const bool same = ((old_square ^ square_at(s, p.x, p.y)) & 0x20000000u) == 0;
        if (same || s.u16(var::LightLeft) != 0) {
            w.call(Open::DrawView, {0});
        } else {
            flip_view(s);
            w.call(Open::DrawView, {1});
            w.call(Open::WipeView, {0});
        }
        break;
    }
    }
    if (step == Step::Rune) {
        set_off_rune(w, stepped.x);
    } else if (step == Step::Plate) {
        const Offset p = party_square(s);
        trigger(w, p.x, p.y, 0x1E);
    }
    draw_compass(w);
    for (int k = 0; k < 4; ++k) {  // schwere Last macht muede
        const auto load = static_cast<std::int32_t>(s.u32(character_address(k) + who::Load));
        adjust_vitals(w, k, static_cast<std::int16_t>(-1 - (load >> 11)), -1, -1);
    }
    wake_monsters(w);
    reveal_map(w.state);
}

void click_door(const World& w) {
    GameState& s = w.state;
    if (s.u16(var::Idle) == 0) return;
    const Offset at = square_ahead(s);
    std::uint16_t door = 0, lever = 0;
    int steps = 0;
    for (std::uint16_t id = square_object(square_at(s, at.x, at.y)); id != 0; id = s.u16(object_address(id) + object::Next)) {
        if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
        const std::uint8_t type = object_type(s, id);
        if (type == 0x11) door = id;
        else if (type == 0x0F) lever = id;
    }
    if (door == 0) return;
    const int d = object_address(door), l = object_address(lever);
    const auto pull = [&](int down) { if (lever != 0) s.set16(l + 2, static_cast<std::uint16_t>(down)); };
    const auto effort = [&] { adjust_vitals(w, s.u16(var::CursorOwner), -2, -1, -1); };
    const Offset p = party_square(s);
    const bool dark = (square_type(square_at(s, p.x, p.y)) & kSquareDark) != 0;
    const bool outside = s.u16(var::Map) == 5;  // dort und auf Wasser ohne Tueranimation
    const auto slide = [&](Open how) {
        if (dark) {
            w.call(Open::WaitFrames, {10});
        } else if (outside || s.u16(var::OnWater) != 0) {
            w.sound(0);
            w.call(Open::WipeView, {0});
        } else {
            w.sound(3);
            w.call(how, {s.u16(d + object::Gfx)});
        }
    };
    // Ohne Hebel liest das Original hier Objekt 0
    const auto report = [&](int when) {
        if (s.u16(l + object::WordC) != 0 && (s.u8(l + object::WordE + 1) & when) != 0) trigger(w, at.x, at.y, 0x0F);
    };

    pull(1);
    const std::uint16_t position = s.u16(d + object::WordE);
    if (position == 0) {
        effort();
        w.call(Open::DrawView, {1});
        w.call(Open::FlipScreen);
        s.set16(d + object::WordE, 1);
        w.call(Open::DrawView, {1});
        slide(Open::OpenDoor);
        if (!outside && s.u16(var::OnWater) == 0) w.sound(1);
        report(1);
        wake_monsters(w);
    } else if (position == 1) {
        if (occupied_quarters(s, at.x, at.y, 0) != 0) {
            pull(0);
            w.call(Open::ShowMessage, {kDoorWillNotClose, 3, 0x12});
            return;
        }
        effort();
        w.call(Open::DrawView, {1});
        w.call(Open::FlipScreen);
        w.call(Open::CopyView);
        s.set16(d + object::WordE, 0);
        if (outside || s.u16(var::OnWater) == 1) w.call(Open::DrawView, {1});
        slide(Open::CloseDoor);
        report(2);
    } else {
        w.call(Open::ShowMessage, {kDoorLocked, 3, 0x12});
    }
    pull(0);
    w.call(Open::DrawView, {1});
    w.call(Open::FlipScreen);
    w.call(Open::CopyView);
    reveal_map(w.state);
}

void use_key(const World& w) {
    GameState& s = w.state;
    const std::uint16_t key = s.u16(var::CursorItem);
    if (key == 0 || object_type(s, key) != 6) return;
    w.sound(6);
    const Offset at = square_ahead(s);
    const std::uint16_t lock = find_object(s, at.x, at.y, 0x22);
    if (lock == 0) return;
    const int l = object_address(lock);
    if (s.u16(l + object::WordC) != s.u16(object_address(key) + object::WordC) || s.u16(l + object::WordE) == 0) {
        w.call(Open::ShowMessage, {kKeyDoesNotFit, 3, 0x12});
        return;
    }
    s.set16(l + object::WordE, static_cast<std::uint16_t>(s.u16(l + object::WordE) - 1));
    free_object(s, key);
    s.set16(var::CursorItem, 0);
    w.call(Open::SetCursor, {0});
    if (s.u16(l + object::WordE) != 0) {  // weitere Schluessel noetig
        adjust_vitals(w, s.u16(var::CursorOwner), -2, -1, -1);
        return;
    }
    std::uint16_t door = square_object(square_at(s, at.x, at.y));
    while (door != 0 && object_type(s, door) != 0x11) door = s.u16(object_address(door) + object::Next);
    s.set16(object_address(door) + object::WordE, 0);  // ohne Tuer trifft es Objekt 0
    click_door(w);
}

void click_floor(const World& w, int quarter) {
    GameState& s = w.state;
    Offset at = party_square(s);
    if (quarter > 1) {
        if (wall_ahead(s)) return;
        at = square_ahead(s);
        const FrontMonsters near = front_monsters(s, at.x, at.y);
        if (s.u16(var::CursorItem) == 0) {  // wer dort steht, laesst nichts wegnehmen
            for (const std::uint16_t id : {near.left, near.right})
                if (id != 0 && (s.u8(object_address(id) + 3) & 0x80) == 0) return;
        }
    }
    const int side = (s.u16(var::Facing) + quarter) & 3;
    swap_item(w, ((1 << side) + (1 << ((side + 3) & 3))) << 4, at, 0);
}

void click_alcove(const World& w) {
    GameState& s = w.state;
    if (!wall_ahead(s)) return;
    if (const std::uint16_t item = s.u16(var::CursorItem); item != 0 && s.u16(object_address(item)) == 0x1A) {
        w.call(Open::ShowMessage, {kNotInAlcove, 3, 0x12});
        return;
    }
    const Offset p = party_square(s);
    const int side = 0x10 << s.u16(var::Facing);
    int steps = 0;
    for (std::uint16_t id = square_object(square_at(s, p.x, p.y)); id != 0; id = s.u16(object_address(id) + object::Next)) {
        if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
        const int o = object_address(id);
        if (s.u8(o + object::Type) != 0x16 || (s.u8(o + 4) & 0xF0) != side) continue;
        swap_item(w, side, p, id);
        return;
    }
}

std::vector<MouseArea> mouse_areas(const GameState& s, int head) {
    std::vector<MouseArea> areas;
    int at = head;
    for (int steps = 0; steps < 200; ++steps) {
        const auto word = [&](int i) { return static_cast<int>(static_cast<std::int16_t>(s.u16(at + i))); };
        areas.push_back({word(0), word(2), word(4), word(6), static_cast<std::int8_t>(s.u8(at + 8)), s.u8(at + 9)});
        const std::uint32_t next = s.u32(at + 10);
        if (next == 0) return areas;
        at = static_cast<int>(next - kVariablesBase) - GameState::kA4;
    }
    throw std::runtime_error("Liste der Mausbereiche ist beschaedigt");
}

int area_at(const std::vector<MouseArea>& areas, int x, int y, bool right_button) {
    const int button = right_button ? 0x80 : 0x20;
    for (const MouseArea& a : areas)
        if ((a.buttons & button) != 0 && x >= a.x && y >= a.y && x < a.x + a.width && y < a.y + a.height) return a.id;
    return kNoArea;
}

int area_at(const GameState& s, int head, int x, int y, bool right_button) { return area_at(mouse_areas(s, head), x, y, right_button); }

void use_fountain(const World& w) {
    GameState& s = w.state;
    const Offset p = square_ahead(s);
    const std::uint16_t fountain = find_object(s, p.x, p.y, 0x1F), item = s.u16(var::CursorItem);
    if (fountain == 0 || item == 0) return;
    const int at = object_address(fountain), hand = object_address(item);
    constexpr int kFlask = 0x12, kFilled = 0x1D588, kEndless = 0xFF, kWater = 0x9E, kContent = 8;
    if (s.u16(at + object::WordE) == 0) {  // Flasche fuellen
        if (s.u8(at + object::Value) == 0 || s.u16(hand) != kFlask) return;
        s.set8(hand + object::Value, s.u8(hand + object::WordC + 1));
        s.set16(hand + object::WordE, s.u16(at + kContent));
        show_cursor_item(w, false);
        w.call(Open::ShowMessage, {kFilled, 2, 0x12});
        if (s.u8(at + object::Value) == kEndless) return;
        s.set8(at + object::Value, static_cast<std::uint8_t>(s.u8(at + object::Value) - 1));
        if (s.u8(at + object::Value) != 0) return;
        s.set8(at + object::Value, kEndless);  // danach gibt er nur noch Wasser
        s.set16(at + kContent, kWater);
        return;
    }
    // Etwas Passendes hineinwerfen: Bit fuer Bit, bis die Aktionskette alles hat
    if (s.u8(hand + object::Type) != 0x2B || s.u16(hand + object::WordC) != s.u16(at + object::WordE) || s.u16(at + object::WordC) == 0) return;
    const int bit = s.u16(hand + object::WordE) & 63;
    s.set8(at + object::Value, static_cast<std::uint8_t>(s.u8(at + object::Value) | (bit < 16 ? 1 << bit : 0)));
    free_object(s, item);
    s.set16(var::CursorItem, 0);
    w.call(Open::DrawView, {1});
    show_cursor_item(w, false);
    w.call(Open::FlipScreen);
    w.call(Open::CopyView);
    trigger(w, p.x, p.y, 0x1F);
}

void click_view(const World& w, int what, int mouse_x) {
    GameState& s = w.state;
    switch (what) {
    case area::Door: click_door(w); break;
    case area::NearLeft: click_floor(w, 0); break;
    case area::NearRight: click_floor(w, 1); break;
    case area::FarLeft: click_floor(w, 3); break;
    case area::FarRight: click_floor(w, 2); break;
    case area::Alcove: click_alcove(w); break;
    case area::Plaque: w.call(Open::ReadPlaque, {0}); break;
    case area::Lock: use_key(w); break;
    case area::Ahead:
        if (const std::uint16_t item = s.u16(var::CursorItem); item != 0 && throw_item(w, item, s.u16(var::CursorOwner), mouse_x >= 0x68, 0) != 0) {
            s.set16(var::CursorItem, 0);
            adjust_vitals(w, s.u16(var::CursorOwner), -4, -2, -1);
        }
        break;
    case area::Switch: {
        adjust_vitals(w, s.u16(var::CursorOwner), -2, -1, -1);
        const Offset p = party_square(s);
        trigger(w, p.x, p.y, 0x1D);
        break;
    }
    case area::Fountain: use_fountain(w); break;
    case area::Riddle: w.call(Open::AnswerPlaque); break;
    default: break;
    }
}

}  // namespace bc
