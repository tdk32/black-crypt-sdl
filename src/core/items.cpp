#include "core/items.h"

#include "core/characters.h"
#include "core/events.h"
#include "core/objects.h"
#include "formats/hunk.h"

namespace bc {
namespace {
constexpr int kItemNames = -0x7174;     // Zeiger auf die gemeinsamen Namen, Wort +2 des Gegenstands ist der Abstand
constexpr int kSpecialNames = -0x7844;  // Zeiger je Name, wenn Bit 15 gesetzt ist
constexpr int kSpellFailed = 0x1D39E, kWillNotGoIn = 0x1D74D, kHeal = 0x1D3AB;

std::int16_t s16(const GameState& s, int at) { return static_cast<std::int16_t>(s.u16(at)); }
void add8(GameState& s, int at, int d) { s.set8(at, static_cast<std::uint8_t>(s.u8(at) + d)); }

}  // namespace

std::uint32_t item_name(const GameState& s, std::uint16_t id) {
    const std::uint16_t name = s.u16(object_address(id) + 2);
    const std::uint32_t text = name & 0x8000 ? s.u32(kSpecialNames + 4 * (name & 0x7FFF)) : s.u32(kItemNames) + name;
    return text - kCodeBase;
}

void show_cursor_item(const World& w, bool announce) {
    GameState& s = w.state;
    const std::uint16_t item = s.u16(var::CursorItem);
    if (item == 0) {
        w.call(Open::SetCursor, {0});
    } else {
        const int at = object_address(item);
        const std::uint8_t type = s.u8(at + object::Type), value = s.u8(at + object::Value);
        const int gfx = s.u16(at);
        if (type == 5) w.call(Open::SetCursorStep, {gfx, (s.u16(at + object::WordC) - value) & 0xFFFF});
        else if (type == 0xE) w.call(Open::SetCursorStep, {gfx, (value - s.u16(at + object::Word10)) & 0xFFFF});
        else w.call(type == 6 ? Open::SetCursorKey : Open::SetCursor, {gfx});
        if (announce && s.u16(at + 2) != 0xFFFF) w.call(Open::Announce, {static_cast<std::int32_t>(item_name(s, item))});
        if (type == 0x2C) {
            cancel_events(s, 0x0B, 0, 0, 0);
            schedule_event(s, {0x0B, s.u32(var::Tick) + 1, 0, 0, 0, 0, 0});
        }
    }
    adjust_vitals(w, s.u16(var::CursorOwner), -1, -1, -1);
}

bool may_wear(const GameState& s, int k, std::uint16_t id) {
    return ((1 << (s.u16(character_address(k) + who::Class) & 63)) & s.u8(object_address(id) + 4)) != 0;
}

bool fits_inside(const World& w, std::uint16_t box, std::uint16_t added, std::uint16_t removed) {
    const GameState& s = w.state;
    std::uint16_t used = 0;
    const auto add = [&](std::uint16_t id, int sign) {
        if (id != 0) used = static_cast<std::uint16_t>(used + sign * item_weight(s, id).second);
    };
    int steps = 0;
    for (std::uint16_t id = s.u16(object_address(box) + object::WordC); id != 0 && steps < kObjectCount; ++steps) {
        add(id, 1);
        id = s.u16(object_address(id) + object::Next);
    }
    add(added, 1);
    add(removed, -1);
    if (s.u16(object_address(box) + object::WordE) >= used) return true;
    w.call(Open::ShowMessage, {kWillNotGoIn, 3, 0x12});
    return false;
}

int use_item(const World& w, const Choices& choices, int k, std::uint16_t id) {
    GameState& s = w.state;
    if ((square_type(square_at(s, s.u16(var::PartyX), s.u16(var::PartyY))) & kSquareSpellFails) != 0) {
        w.call(Open::ShowMessage, {kSpellFailed, 1, 0x12});
        return 1;
    }
    const int item = object_address(id), person = character_address(k);
    int done = 0;
    int effect = s.u16(item + object::WordE);
    if (effect == 0x95) effect = 0x80 + s.random.below16(10);
    if (effect >= 0x96 && effect < 0xAA && effect != 0x9E) {
        w.sound(7);
        w.call(Open::ShowSpell, {0x5B, 1, 0xD4, 4, 0});
        done = 1;
    }
    const std::uint32_t now = s.u32(var::Tick);
    const auto figure = static_cast<std::uint8_t>(k);
    const auto vitals = [&] { w.call(Open::DrawVitals, {k, 1}); };
    const auto recover = [&] {
        const int health = person + who::Health;
        s.set16(health, static_cast<std::uint16_t>(s.u16(health) + s.random.below16(16) + 2));
        if (s16(s, health) > s16(s, person + who::HealthMax)) s.set16(health, s.u16(person + who::HealthMax));
        vitals();
    };
    switch (effect - 0x80) {
    case 0x00: done = light(w); break;
    case 0x01: done = dispel_magic(w, 6); break;
    case 0x02: done = bolt(w, {0x0A, 8, 0x1C, kFire, 1}); break;
    case 0x03: done = bolt(w, {0x10, 6, 0x0F, kFire, 3}); break;
    case 0x04: done = heal(w, choices, 1, kHeal); break;
    case 0x05: done = bolt(w, {0x10, 6, 0x18, kFire, 3}); break;
    case 0x06: done = heal(w, choices, 2, kHeal); break;
    case 0x07: done = bolt(w, {0x10, 6, 0x15, kPlainBolt, 3}); break;
    case 0x08: done = bolt(w, {4, 8, 0x12, kPlainBolt, 3}); break;
    case 0x09: done = bolt(w, {0x0A, 0x64, 0x26, kQuake, 1}); break;
    case 0x0A:  // Nahrung und Wasser fuer alle
        w.sound(7);
        for (int i = 0; i < 4; ++i) {
            if (!is_alive(s, i)) continue;
            s.set16(character_address(i) + who::Food, 5000);
            s.set16(character_address(i) + who::Water, 5000);
        }
        done = 1;
        break;
    case 0x0B: done = raise_dead(w, choices); break;
    case 0x0C: done = bolt(w, {0xC8, 1, 0x25, kAgainstRock, 1}); break;
    case 0x0D: done = boss_protection(w); break;
    case 0x0E: done = boss_binding(w); break;
    case 0x0F: done = boss_opening(w); break;
    case 0x10: done = boss_banishing(w); break;
    case 0x16: case 0x1D: recover(); break;
    case 0x17:  // unverwundbar
        add8(s, person + who::Invulnerable, 1);
        schedule_event(s, {0x1E, now + 900, figure, 10, 0, 0, 0});
        break;
    case 0x18:
        if (s.u8(person + who::PoisonSafe) == 0) add8(s, person + who::Poison, 1);
        vitals();
        break;
    case 0x19: s.set8(person + who::Poison, 0); vitals(); break;
    case 0x1A: s.set8(person + who::Disease, 0); vitals(); break;
    case 0x1B:
        if (s.u8(person + who::DiseaseSafe) == 0) add8(s, person + who::Disease, 1);
        vitals();
        break;
    case 0x1C: {  // Staerke, loest eine fruehere Wirkung ab
        const std::uint8_t before = take_event(s, 0x1F, figure, 0);
        add8(s, person + who::Stats, 2 - before);
        if (before == 0) add8(s, person + who::StatBuffs, 1);
        schedule_event(s, {0x1F, now + 1800, figure, 0, 2, 0, 0});
        vitals();
        break;
    }
    case 0x1E: {  // Wasser
        const int water = person + who::Water;
        s.set16(water, static_cast<std::uint16_t>(s.u16(water) + s.u16(item + object::Word10)));
        if (s16(s, water) > 5000) s.set16(water, 5000);
        vitals();
        done = 1;
        break;
    }
    case 0x1F:  // Wasser atmen
        add8(s, person + who::WaterSafe, 1);
        schedule_event(s, {0x1E, now + 900, figure, 4, 0, 0, 0});
        break;
    default: break;
    }
    if (done != 0) {
        if (s.u8(item + object::Value) != 0xFF) add8(s, item + object::Value, -1);
        adjust_vitals(w, s.u16(var::CursorOwner), -1, 0, 0);
    }
    if (done == 2 || done == -2) choices.done(true, true);
    return done;
}

}  // namespace bc
