#include "core/combat.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include "core/characters.h"
#include "core/controls.h"
#include "core/events.h"
#include "core/items.h"
#include "core/monster_ai.h"
#include "core/monsters.h"
#include "core/objects.h"

namespace bc {
namespace {

constexpr int kStrengthBonus = -0x7D1A;   // je Wert 1 bis 25 ein Wort: Zuschlag auf Treffer und Schaden
constexpr int kHandSpeed = -0x7C9E;       // je Geschicklichkeit ein Wort: Zuschlag auf die Wartezeit
constexpr int kNoCharges = 0x1D7B6, kCannotUse = 0x1D7CD;
constexpr int kArrow = 0x25, kDart = 0x28, kBow = 0x24;
constexpr int kQuiver = 5, kDartPouch = 0x1C;  // Bilder der Behaelter
constexpr int kMirage = 0x80B1, kSeen = 0xC0;  // Trugbild und der Ring, der es entlarvt

std::int16_t s16(const GameState& s, int at) { return static_cast<std::int16_t>(s.u16(at)); }
std::int8_t s8(const GameState& s, int at) { return static_cast<std::int8_t>(s.u8(at)); }
void add8(GameState& s, int at, int d) { s.set8(at, static_cast<std::uint8_t>(s.u8(at) + d)); }
void add16(GameState& s, int at, int d) { s.set16(at, static_cast<std::uint16_t>(s.u16(at) + d)); }
int gfx_of(const GameState& s, std::uint16_t id) { return s.u16(object_address(id)); }

struct Point { int x, y; };
Point region(const GameState& s, int number) {
    const int at = var::PartyRegions + 14 * number;
    return {s.u16(at), s.u16(at + 2)};
}
int place_of(const GameState& s, int k) { return s.u16(var::Places + 2 * k); }
int strength_bonus(const GameState& s, int k) { return s16(s, kStrengthBonus + 2 * s8(s, character_address(k) + who::Stats)); }

struct Blow { int least = -1, range = -1, bonus = 0; };  // Schaden: least + Zufall(range); least -1 = wirkungslos
// S1+0xBDE8: Schaden einer Waffe (0 = Faust) gegen dieses Monster. slot: Lage des Angriffsfelds
Blow blow_of(const GameState& s, std::uint16_t target, int k, std::uint16_t weapon, Point slot) {
    Blow b;
    const int gfx = weapon == 0 ? 0 : gfx_of(s, weapon);
    if (weapon != 0) b.bonus = s16(s, object_address(weapon) + object::WordC);
    const auto set = [&](int least, int range) { b.least = least, b.range = range; };
    switch (gfx) {
    case 0x00: set(s.u16(character_address(k) + who::Class) == 0 ? 4 : 1, s.u8(character_address(k) + who::Level)), b.bonus = 0; break;
    case 0x01: case 0x06: case 0x59: set(1, 4); break;
    case 0x02: case 0x88: set(2, 5); break;
    case 0x03: case 0x89: case 0x8A: case 0x8B: set(2, 11); break;
    case 0x07: case 0x8D: case 0x8E: case 0x8F: set(1, 8); break;
    case 0x21: case 0x47: case 0xBB: set(4, 20); break;
    case 0x87: case 0x90: set(1, 6); break;
    case 0x8C: case 0xA4: set(2, 7); break;
    // DOOM HAMMER und STONE MACE fehlen in der Tabelle. Das Original nimmt, was vom Zeichnen der Hand noch auf dem
    // Stapel liegt, und das sind immer die Koordinaten des Angriffsfelds (re/notes/kampf.md).
    case 0x85: set(slot.y, 1); break;
    case 0x86: set(slot.x, slot.y); break;
    default: break;
    }
    const auto useless = [&] { set(-1, -1); };
    switch (gfx_of(s, target)) {
    case 0x804B: case 0x804C:
        if (gfx == 0x89) set(2 * b.least, 2 * b.range);
        break;
    case kMirage:
        if (!sees_through(s)) b.bonus -= 10;
        break;
    case 0x80BE:
        if (gfx != 0x70) useless();
        [[fallthrough]];  // so im Original: danach gilt auch noch die Regel fuer 0x80B2
    case 0x80B2:
        if (gfx != 0x8C) useless();
        else set(3 * b.least, 3 * b.range);
        break;
    case 0x80C5:
        if (gfx != 0xBB && gfx != 0x21 && gfx != 0x47) useless();
        break;
    default: break;
    }
    return b;
}

// Augenzahl (1 bis 20), die dieses Monster trifft
int needed_roll(const GameState& s, int k, std::uint16_t target, int bonus) {
    const int person = character_address(k);
    const int need = 7 - ((s.u8(person + who::Level) - 1) >> 1) - bonus - 2 * s8(s, person + who::HitBonus)
                     + s.u8(object_address(target) + monster::Armour);
    return std::clamp(static_cast<int>(static_cast<std::int16_t>(need)), 2, 20);
}

void bump_attack_count(GameState& s, std::uint16_t target) { add8(s, body_address(s, target) + body::Wait, 1); }

// S1+0x12BE0
enum Way { None = 0, Fist = 1, Strike = 2, Magic = 3, Shoot = 4, Wand = 5, Throw = 6 };
Way way_to_attack(const World& w, std::uint16_t item, int k, int hand) {
    GameState& s = w.state;
    if (hand == 0 && k != 0) return None;  // links schlaegt nur die erste Figur zu
    const bool strike = s.u16(var::EventKind) == Input::Left;
    if (item == 0) return strike && hand == 1 ? Fist : None;
    const int at = object_address(item);
    const int type = s.u8(at + object::Type);
    const bool enchanted = s16(s, at + object::WordE) >= 0x80;
    Way way = None;
    const auto magic = [&] {
        if (hand != 1) return;
        if (s.u8(at + object::Value) != 0) way = Magic;
        else w.call(Open::ShowMessage, {kNoCharges, 1, 0x12});
    };
    if (strike) {
        switch (type) {
        case 0: case 1: way = Strike; break;
        case 2: case 3: way = hand == 1 ? Strike : None; break;
        case 4: way = hand == 1 ? Wand : None; break;
        case 0x0D:
            if (s.u16(at + object::WordC) == 2 && enchanted) magic();
            break;
        case kBow: way = hand == 1 ? Shoot : None; break;
        case kArrow: case kDart: way = hand == 1 ? Throw : None; break;
        case 0x29: magic(); break;
        default: break;
        }
    } else if ((type <= 3 || type == 0x29) && enchanted) {
        magic();
    }
    if (way != None && !may_wear(s, k, item)) {
        way = None;
        for (int c = character_address(k) + who::Name; s.u8(c) != 0; ++c) s.text += static_cast<char>(s.u8(c));
        w.call(Open::ShowMessage, {kCannotUse, 4, 0x12});
    }
    return way;
}

void show(const World& w) { w.call(Open::FlipScreen); }

// S1+0x12E20: Hand leeren und das naechste Geschoss aus Koecher oder Pfeiltasche nachlegen
void reload(const World& w, int k, int slot, Point p, int pouch, int type, bool busy) {
    GameState& s = w.state;
    const int person = character_address(k);
    const std::uint16_t box = s.u16(person + who::Pouches + 2 * pouch);
    std::uint16_t next = 0;
    if (box != 0) {
        const int inside = object_address(box) + object::WordC;
        if (s.u16(inside) != 0 && gfx_of(s, box) == (type == kArrow ? kQuiver : kDartPouch)) {
            next = s.u16(inside);
            s.set16(inside, s.u16(object_address(next) + object::Next));
            s.set16(object_address(next) + object::Next, 0);
        }
    }
    const int hand = person + who::Items + 2 * slot;
    s.set32(person + who::Load, s.u32(person + who::Load) - item_weight(s, s.u16(hand)).weight);
    s.set16(hand, next);
    if (next != 0) w.call(Open::DrawHandItem, {next, p.x, p.y});
    else w.call(slot == 2 ? Open::DrawEmptyHand : Open::DrawSlot, {0, p.x, p.y});
    if (busy) w.call(Open::DrawBusyHand, {p.x, p.y});
    show(w);
    w.call(Open::CopyPanel);
}

// Trefferzeichen mit Schaden im Angriffsfeld
void show_hit(const World& w, int k, int hand, Point p, int damage) {
    w.call(Open::DrawHit, {p.x, p.y});
    w.call(Open::FormatNumber, {0, damage});
    w.state.set16(character_address(k) + who::HandBusy + 2 * hand, static_cast<std::uint16_t>(damage));
}

void hide_hit_later(const World& w, int k, int hand, int ticks) {
    const std::uint32_t due = w.state.u32(var::Tick) + static_cast<std::uint32_t>(ticks);
    schedule_event(w.state, {0x15, due, static_cast<std::uint8_t>(k), 0, static_cast<std::uint8_t>(hand), 0, 0});
}

// S1+0x1451E
void strike(const World& w, std::uint16_t weapon, int k, int hand, int place, int speed) {
    GameState& s = w.state;
    w.sound(9);
    const Offset step = facing_offset(s.u16(var::Facing));
    const int x = s.u16(var::PartyX) + step.x, y = s.u16(var::PartyY) + step.y;
    const FrontMonsters front = front_monsters(s, x, y);
    const std::uint16_t target = place == 0 || place == 3 ? front.left : front.right;
    if (target == 0) return;
    bump_attack_count(s, target);
    const Point p = region(s, 2 * place_of(s, k) + hand + 9);
    const Blow blow = blow_of(s, target, k, weapon, p);
    if (blow.least == -1) return;
    int bonus = strength_bonus(s, k);
    if (weapon == 0) bonus >>= 1;
    const int need = needed_roll(s, k, target, bonus);
    if (s.random.below8(20) + blow.bonus + 1 < need) return;
    const int at = object_address(target);
    if (s.u16(at) == kMirage && !sees_through(s)) {  // Trugbild verschwindet fuer einen Augenblick
        s.set16(at, 0x8000);
        w.call(Open::DrawView, {1});
        show(w);
    }
    const int damage = std::max(1, static_cast<int>(static_cast<std::int16_t>(s.random.below16(static_cast<std::uint16_t>(blow.range)) + blow.least + bonus + blow.bonus)));
    add16(s, at + monster::Health, -damage);
    show_hit(w, k, hand, p, damage);
    if (s.u16(var::Counter1E2E) != 0) speed = (speed >> 1) + 1;
    hide_hit_later(w, k, hand, std::min(5, speed));
    show(w);
    w.call(Open::CopyPanel);
    if (s.u16(at) == 0x8000) {
        w.call(Open::CopyView);
        s.set16(at, kMirage);
    }
    bury_monster(w, target, x, y, false);
}

// S1+0x17D2A: genug Erfahrung fuer eine neue Stufe?
void level_up(const World& w, int k) {
    GameState& s = w.state;
    const int person = character_address(k);
    int gained = 0;
    for (std::uint64_t wanted = 1ull << (s.u8(person + who::Level) + 7); s.u32(person + who::Experience) > wanted; wanted += wanted) {
        ++gained;
        const int more = s.random.below16(9) + s16(s, kStrengthBonus + 2 * s8(s, person + who::Stats + 3)) + 7;
        add16(s, person + who::Health, more);
        add16(s, person + who::HealthMax, more);
    }
    if (gained == 0) return;
    add8(s, person + who::Level, gained);
    for (int c = person + who::Name; s.u8(c) != 0; ++c) s.text += static_cast<char>(s.u8(c));
    if (gained > 1) w.call(Open::FormatNumber, {0, gained});
    w.call(Open::Announce, {0x1D8C7, gained, gained == 1 ? 0x1D8D0 : 0x1D8D8});
    const int mode = s.u16(var::ScreenMode);
    if (mode == 1) {
        w.call(Open::FormatNumber, {2, s.u8(person + who::Level)});
        const Point p = region(s, place_of(s, k) + 4);
        w.call(Open::FillBox, {p.x + 0xF, p.y + 0x12, 9, 5, 0});
        w.call(Open::DrawText, {var::NumberText, p.x + 0xF, p.y + 0x12, 0x17});
        w.call(Open::DrawVitals, {k, 1});
    } else if (mode == 3 && s.u16(var::ActiveCharacter) == k) {
        w.call(Open::DrawSpellBook);
        show(w);
        w.call(Open::CopyPanel);
    }
}

}  // namespace

bool sees_through(const GameState& s) {
    return gfx_of(s, s.u16(character_address(s.u16(var::CursorOwner)) + who::Items + 2 * 16)) == kSeen;
}


Flight trace_flight(const GameState& s, int range, int x, int y, int side, int facing) {
    // Viertel, an denen die Bahn vorbeifuehrt: erst das nahe, dann das ferne
    const int first = side == 0 ? (facing + 3) & 3 : side == 1 ? (facing + 2) & 3 : 5;
    const int second = side == 0 ? facing : side == 1 ? (facing + 1) & 3 : 5;
    Flight f;
    f.x = x, f.y = y;
    std::uint16_t id = 0;
    while (f.stopped == 0 && f.steps < range) {
        if ((square_walls(square_at(s, f.x, f.y)) & (1 << facing)) != 0) {
            f.stopped = 2;
            break;
        }
        const Offset d = facing_offset(facing);
        f.x += d.x, f.y += d.y;
        ++f.steps;
        int guard = 0;
        for (id = square_object(square_at(s, f.x, f.y)); id != 0 && f.stopped == 0;) {
            if (++guard > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
            const int o = object_address(id);
            const bool active = s.u16(o + object::WordA) == 0;
            bool stops = false;
            if (is_monster(s, id)) {
                const int quarter = s.u8(body_address(s, id) + body::Quarter);
                stops = quarter == kWholeSquare || quarter == first || quarter == second || side == 2;
            } else {
                switch (s.u8(o + object::Type)) {
                case 0x17: case 0x1F: stops = active; break;
                case 0x10: stops = active && s.u16(o + object::WordC) == 2; break;
                case 0x12: stops = active && s16(s, o + object::Word10) <= 3; break;
                case 0x11: stops = (s.u8(o + object::WordE + 1) & 1) == 0; break;
                default: break;
                }
            }
            if (stops) f.stopped = 1, f.hit = id;
            else id = s.u16(o + object::Next);
        }
    }
    // Steht das getroffene Monster hinten, faengt eins davor den Wurf ab
    if (is_monster(s, id) && s.u8(body_address(s, id) + body::Quarter) == second) {
        int guard = 0;
        for (id = s.u16(object_address(id) + object::Next); id != 0; id = s.u16(object_address(id) + object::Next)) {
            if (++guard > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
            if (is_monster(s, id) && s.u8(body_address(s, id) + body::Quarter) == first) f.hit = id;
        }
    }
    return f;
}

int throw_item(const World& w, std::uint16_t item, int k, int place, int bonus) {
    GameState& s = w.state;
    const int at = object_address(item), person = character_address(k);
    const int facing = s.u16(var::Facing), type = s.u8(at + object::Type);
    const int strength = static_cast<std::uint16_t>(s8(s, person + who::Stats));
    if (strength == 0) throw std::runtime_error("Kraft 0: das Original teilt hier durch null");
    const int range = 7 - std::clamp(static_cast<std::uint16_t>(s.u16(at + 8) * 7) / strength >> 4, 1, 6);
    s.set8(at + 4, static_cast<std::uint8_t>((s.u8(at + 4) & 0xF) + (16 << facing)));
    int side = ((place + 1) & 3) > 1 ? 1 : 0;
    const Flight flight = trace_flight(s, range, s.u16(var::PartyX), s.u16(var::PartyY), side, facing);
    if (flight.steps == 0) return 0;
    int x = flight.x, y = flight.y;

    const int near = std::min(flight.steps, 3);
    const int length = std::clamp(2 * (near - 1) + (near < range ? flight.stopped : 2), 1, 6);
    if (s.u16(var::CursorItem) == item) w.call(Open::SetCursor, {0});
    const bool dark = (square_type(square_at(s, s.u16(var::PartyX), s.u16(var::PartyY))) & kSquareDark) != 0 && s.u16(var::LightLeft) == 0;
    if (dark) w.call(Open::ClearView, {0});
    if (s.u16(var::ScreenReady) != 0 && !dark) {
        const bool arrow = type == kArrow, dart = type == kDart && s.u16(at + object::WordE) == 1;
        if (arrow || dart) {
            w.sound(0xB);
            w.call(Open::ShootFlight, {dart, length, side});
        } else {
            w.call(Open::ThrowFlight, {gfx_of(s, item), length, side});
        }
    }
    const int hit = object_address(flight.hit);
    const bool monster_hit = is_monster(s, flight.hit);
    const auto stick = [&] {  // bleibt im Monster stecken und wird zu seiner Beute
        s.set16(at + object::Next, s.u16(hit + monster::Loot));
        s.set16(hit + monster::Loot, item);
    };
    if (monster_hit && type == kArrow) {
        stick();
    } else {
        if (!monster_hit && s.u8(hit + object::Type) == 0x12 && s.u16(hit + object::Word10) == 1) x = s.u16(hit + object::WordC), y = s.u16(hit + object::WordE);
        // Offene Gruben und Teleporter geben den Gegenstand weiter
        std::uint16_t tail = 0;
        int guard = 0;
        for (bool moved = true; moved;) {
            moved = false;
            tail = 0;
            for (std::uint16_t id = square_object(square_at(s, x, y)); id != 0; id = s.u16(object_address(id) + object::Next)) {
                if (++guard > 4096) throw std::runtime_error("Gegenstand faellt ohne Ende");
                const int o = object_address(id);
                if (s.u8(o + object::Type) == 0x14 && s.u16(o + object::Word10) == 0 && s.u16(o + object::WordA) == 0)
                    moved = true, x = s.u16(o + object::WordC), y = s.u16(o + object::WordE);
                tail = id;
            }
        }
        s.set16(at + object::Next, 0);
        if (tail == 0) s.set32(cell_address(x, y), (s.u32(cell_address(x, y)) & 0xFFFFF000u) + item);
        else s.set16(object_address(tail) + object::Next, item);
        if (flight.stopped == 1) side = 3 - side;
        const int front = (side + facing) & 3;
        s.set8(at + 4, static_cast<std::uint8_t>((s.u8(at + 4) & 0xF) + (16 << ((front + 3) & 3)) + (16 << front)));
        w.call(Open::DrawView, {1});
        show(w);
        w.call(Open::CopyView);
        if (!is_monster(s, flight.hit) || type != kDart) return 1;
    }
    bump_attack_count(s, flight.hit);
    const Blow blow = blow_of(s, flight.hit, k, item, {});
    const int luck = strength_bonus(s, k);
    const int need = needed_roll(s, k, flight.hit, luck);
    const int roll = s.random.below8(20) + blow.bonus + bonus + 1;
    if (static_cast<std::int16_t>(roll) < need || blow.least == -1) return 1;
    const int damage = std::max(1, static_cast<int>(static_cast<std::int16_t>(s.random.below16(static_cast<std::uint16_t>(blow.range)) + blow.least + luck + blow.bonus + bonus)));
    add16(s, hit + monster::Health, -damage);
    bury_monster(w, flight.hit, x, y, false);
    return damage + 0x100;
}

void attack(const World& w, const Choices& choices, int place, const WandMenu& use_wand) {
    GameState& s = w.state;
    const int k = s.u16(var::Order + 2 * place), person = character_address(k);
    if (s.u8(person + who::BusyMask) == 3 || s.u16(person + who::Health) == 0) return;
    // Die hintere Reihe schlaegt nur zu, wenn der Platz vor ihr leer ist
    const bool front_free = place < 2 || !is_alive(s, s.u16(var::Order + 2 * (place == 2 ? 1 : 0)));
    const int hand = s.u8(person + who::BusyMask) != 1 ? 1 : 0;
    const std::uint16_t item = s.u16(person + who::Items + 2 * (3 - hand));
    const Way way = way_to_attack(w, item, k, hand);
    if (way == None || (way <= Strike && !front_free)) return;

    int speed = 5;
    if (item != 0) speed = std::max<int>(5, static_cast<std::int16_t>(s.u16(object_address(item) + 8) / 0x17 + s16(s, kHandSpeed + 2 * s8(s, person + who::Dexterity))));
    const Point p = region(s, 2 * place + hand + 9);
    const auto twice = [&](Open what, std::initializer_list<std::int32_t> arguments) {
        w.call(what, arguments);
        show(w);
        w.call(what, arguments);
    };
    if (way < Shoot) twice(Open::DrawHandItemBusy, {item, p.x, p.y});
    const auto wall_ahead = [&] {
        return (square_walls(square_at(s, s.u16(var::PartyX), s.u16(var::PartyY))) & (1 << s.u16(var::Facing))) != 0;
    };
    const int at = object_address(item);
    bool done = true;
    const auto shoot = [&](std::uint16_t missile, int bonus, int ticks) {
        const int result = throw_item(w, missile, k, place_of(s, k), bonus);
        if ((result & 0x100) == 0) return;
        show_hit(w, k, hand, p, result & 0xFF);
        show(w);
        w.call(Open::CopyPanel);
        hide_hit_later(w, k, hand, ticks);
    };
    if (wall_ahead() && way != Magic && way != Wand) {
        if (way <= Strike) w.sound(9);
    } else if (way <= Strike) {
        strike(w, item, k, hand, place, speed);
    } else if (way == Magic) {
        if (use_item(w, choices, k, item) < 0) {
            done = false;
            if (is_alive(s, k)) twice(Open::DrawHandItem, {item, p.x, p.y});
        }
    } else if (way == Shoot) {
        const std::uint16_t arrow = s.u16(person + who::Items + 2 * 3);
        if (arrow != 0 && s.u8(object_address(arrow) + object::Type) == kArrow && s.u8(person + who::BusyMask) == 0) {
            reload(w, k, 3, {p.x - 0x19, p.y}, 2, kArrow, false);
            twice(Open::DrawHandItemBusy, {item, p.x, p.y});
            shoot(arrow, s16(s, at + object::WordC), 3);
            speed = 3;
        } else {
            done = false;
        }
    } else if (way == Wand) {
        const int gfx = s.u16(at);
        twice(Open::DrawItemStep, {gfx, p.x, p.y, 1});
        if (use_wand(item)) {
            twice(Open::DrawItemStep, {gfx, p.x, p.y, 0});
            if (s.u16(at + object::WordC) == 0 && s.u16(at + object::WordE) == 0) {  // letzte Ladung: zerfaellt
                free_object(s, item);
                change_load(w, k, 0, item);
                s.set16(person + who::Items + 2 * (3 - hand), 0);
                for (int i = 0; i < 2; ++i) {
                    w.call(Open::DrawEmptyHand, {0, p.x, p.y});
                    w.call(Open::DrawBusyHand, {p.x, p.y});
                    if (i == 0) show(w);
                }
            } else {
                twice(Open::DrawHandItemBusy, {item, p.x, p.y});
            }
            speed = 0xC;
        } else {
            done = false;
            if (is_alive(s, k)) twice(Open::DrawItemStep, {gfx, p.x, p.y, 0});
        }
    } else {
        reload(w, k, 2, p, 3, kDart, true);
        shoot(item, 0, speed);
    }
    if (!done) return;
    if (s.u16(var::Counter1E2E) != 0) speed = (speed >> 1) + 1;
    const std::uint32_t due = s.u32(var::Tick) + static_cast<std::uint32_t>(speed);
    schedule_event(s, {0x14, due, static_cast<std::uint8_t>(k), 0, static_cast<std::uint8_t>(hand), static_cast<std::uint8_t>(2 - hand), 0});
    add8(s, person + who::BusyMask, 2 - hand);
    adjust_vitals(w, k, -4, -2, -1);
}

void bury_monster(const World& w, std::uint16_t id, int x, int y, bool dissolve) {
    GameState& s = w.state;
    const int o = object_address(id);
    const std::uint16_t second = s.u16(o + object::Word10);
    const int b = object_address(second);
    if (s.u16(o) == 0x80C5 && s16(s, o + monster::Health) < 50) {  // der Endgegner stirbt nicht durch Waffen
        if (s.u16(var::BossStage) == 0) s.set16(var::BossStage, 1);
        s.set16(o + monster::Health, 49);
    }
    if (s16(s, o + monster::Health) >= 1) return;
    if (const int script = monster_script(s, s.u16(o + monster::Script)); s.u8(script) == 0x15) {  // verwandelt sich statt zu sterben
        s.set16(b + body::Script, s.u16(script + 4));
        return;
    }
    w.sound(0);
    const int facing = s.u16(var::Facing);
    int quarter = s.u8(b + body::Quarter);
    if (quarter != kWholeSquare) quarter = (quarter + 4 - facing) & 3;
    const int distance = std::abs(x - s.u16(var::PartyX)) + std::abs(y - s.u16(var::PartyY));
    const auto redraw = [&] { w.call(Open::DrawView, {1}); };
    if (!dissolve) {
        redraw();
        w.call(Open::WipeView, {1});
        unlink_object(s, id, x, y);
        redraw();
        w.call(Open::WipeView, {1});
    } else {
        unlink_object(s, id, x, y);
        redraw();
        w.call(Open::DissolveMonster, {s.u16(o), distance, quarter, 2});
    }
    std::uint16_t tail = last_object(s, x, y);
    int guard = 0;
    for (std::uint16_t item = s.u16(o + monster::Loot); item != 0;) {
        if (++guard > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
        const std::uint16_t next = s.u16(object_address(item) + object::Next);
        place_object(w, tail, item, x, y);
        item = next;
    }
    free_object(s, second);
    free_object(s, id);
    cancel_monster(s, id);
    redraw();
    show(w);
    w.call(Open::CopyView);
    wake_monsters(w);
    // Erst jetzt, die freien Datensaetze gelten noch: jede lebende Figur zieht ihre Erfahrung selbst
    for (int k = 0; k < 4; ++k) {
        if (!is_alive(s, k)) continue;
        const int one = s.random.below16(s.u16(b + body::HealthMax)), two = s.random.below16(s.u8(o + monster::Armour));
        const int experience = character_address(k) + who::Experience;
        s.set32(experience, s.u32(experience) + static_cast<std::uint16_t>(one + two + s.u16(b + body::ExtraExperience)));
        level_up(w, k);
    }
}

}  // namespace bc
