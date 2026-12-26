#include "core/characters.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

#include "core/automap.h"
#include "core/events.h"
#include "core/monsters.h"
#include "core/objects.h"

namespace bc {
namespace {

constexpr int kHasDied = 0x1D8C1;   // hinter dem Namen
constexpr int kTooHeavy = 0x1D77B;  // "YOU WOULD BE CARRYING TOO MUCH WEIGHT"

std::int16_t s16(const GameState& s, int at) { return static_cast<std::int16_t>(s.u16(at)); }
std::int8_t s8(const GameState& s, int at) { return static_cast<std::int8_t>(s.u8(at)); }
void add8(GameState& s, int at, int d) { s.set8(at, static_cast<std::uint8_t>(s.u8(at) + d)); }
void add16(GameState& s, int at, int d) { s.set16(at, static_cast<std::uint16_t>(s.u16(at) + d)); }

// Ruestung durch Geschicklichkeit, Tabelle im Original bei A4-0x7D1A
int dexterity_armour(const GameState& s, int person) { return s16(s, -0x7D1A + 2 * s8(s, person + who::Dexterity)); }

}  // namespace

std::uint16_t make_remains(GameState& s, int k) {
    const std::uint16_t id = allocate_object(s);
    const int at = object_address(id);
    s.set8(at + 4, 0);
    s.set8(at + object::Type, 0x26);
    s.set16(at + object::WordC, static_cast<std::uint16_t>(k));
    s.set16(at + object::Gfx, 0xC);
    for (const int field : {static_cast<int>(object::Next), static_cast<int>(object::WordA), 8}) s.set16(at + field, 0);
    s.set16(at + 2, 0x8000);
    return id;
}

namespace {

void die(const World& w, int k, bool remains) {
    GameState& s = w.state;
    const int at = character_address(k);
    refresh_screen(w);
    w.sound(4);
    for (int c = at + who::Name; s.u8(c) != 0; ++c) s.text += static_cast<char>(s.u8(c));
    w.call(Open::Announce, {kHasDied});
    s.set16(at + who::Health, 0);

    const int x = s.u16(var::PartyX), y = s.u16(var::PartyY);
    std::uint16_t tail = last_object(s, x, y);
    s.set32(at + who::Load, 0);
    s.set8(at + who::OpenPouch, 0xFF);
    add16(s, var::WizardSight, -s.u8(at + who::SightBuffs));
    add16(s, var::DetectTraps, -s.u8(at + who::TrapBuffs));
    const auto drop = [&](int slot) {
        const std::uint16_t item = s.u16(slot);
        if (item == 0) return;
        s.set16(slot, 0);
        place_object(w, tail, item, x, y);
    };
    for (int i = 0; i < 18; ++i) drop(at + who::Items + 2 * i);
    for (int i = 0; i < 5; ++i) drop(at + who::Pouches + 2 * i);
    if (remains) place_object(w, tail, make_remains(s, k), x, y);
    s.set8(var::RedrawView, 1);

    if (s.u16(var::CursorOwner) == k) {
        s.set16(var::CursorOwner, 4);  // niemand
        for (int place = 3; place >= 0; --place) {
            const int other = s.u16(var::Order + 2 * place);
            if (is_alive(s, other)) s.set16(var::CursorOwner, static_cast<std::uint16_t>(other));
        }
    }
    const bool was_active = s.u16(var::ActiveCharacter) == k;
    if (was_active) {
        s.set16(var::ActiveCharacter, 0);
        for (int i = 1; i < 4; ++i)
            if (is_alive(s, i)) s.set16(var::ActiveCharacter, static_cast<std::uint16_t>(i));
    }
    w.call(Open::CharacterDied, {k, was_active});
    const int mode = s.u16(var::ScreenMode);
    if (mode == 1 || mode == 10) {
        s.set8(var::RedrawSheet, 1);
        s.set8(var::RedrawPanel, 1);
        const int region = var::PartyRegions + (s.u16(var::Places + 2 * k) + 0x11) * 14;
        w.call(Open::DrawPortrait, {s.u16(region), s.u16(region + 2), 7});
        s.set8(var::PanelChanged, 1);
    } else if (s.u16(var::ShownCharacter) == k || (was_active && mode == 3)) {
        w.call(Open::DrawPartyPanel, {0, 1});
    } else if (mode >= 2 && mode <= 4) {
        s.set8(var::RedrawSheet, 1);
    }
    if (!is_alive(s, 0) && !is_alive(s, 1) && !is_alive(s, 2) && !is_alive(s, 3)) s.set16(var::Finished, 2);

    int guard = 0;
    for (std::uint8_t node = s.u8(var::EventHead); node != kNoEvent;) {
        if (++guard > kNoEvent) throw std::runtime_error("Ereignisliste ist beschaedigt");
        const int e = event_address(node);
        const std::uint8_t next = s.u8(e + event_node::Next);
        constexpr std::array<std::uint8_t, 6> kPersonal{0x14, 0x15, 0x16, 0x1E, 0x1F, 0x25};
        if (std::ranges::find(kPersonal, s.u8(e + event_node::Type)) != kPersonal.end() && s.u8(e + event_node::A1) == k)
            remove_event(s, node);
        node = next;
    }
}

}  // namespace

bool is_alive(const GameState& s, int k) { return s16(s, character_address(k) + who::Health) > 0; }

std::uint16_t last_object(const GameState& s, int x, int y) {
    std::uint16_t last = 0;
    int steps = 0;
    for (std::uint16_t id = square_object(s.u32(cell_address(x, y))); id != 0; id = s.u16(object_address(id) + object::Next)) {
        if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
        last = id;
    }
    return last;
}

void place_object(const World& w, std::uint16_t& tail, std::uint16_t id, int x, int y) {
    GameState& s = w.state;
    const int at = object_address(id);
    s.set16(at + object::Next, 0);
    bool fits = true;
    if ((s.u8(at) & 0x80) == 0) {
        // Bodenviertel: zwei benachbarte Richtungsbits
        const int side = (s.random.below16(4) + s.u16(var::Facing)) & 3;
        const int bits = (1 << side) + (1 << ((side + 3) & 3));
        s.set8(at + 4, static_cast<std::uint8_t>((s.u8(at + 4) & 0xF) + (bits << 4)));
    } else {
        fits = spawn_monster(w, 0, x, y, id, true) != 0;
    }
    if (fits) {
        if (tail == 0) s.set32(cell_address(x, y), (s.u32(cell_address(x, y)) & 0xFFFFF000u) + id);
        else s.set16(object_address(tail) + object::Next, id);
    }
    tail = id;
}

void adjust_vitals(const World& w, int k, int energy, int food, int water) {
    GameState& s = w.state;
    const int at = character_address(k);
    if (!is_alive(s, k)) return;
    const int before = s16(s, at + who::Energy);
    if (s.u8(at + who::SlowHunger) != 0) food = (food >> 1) + 1;
    const auto add = [&](int field, int amount, int top) {
        add16(s, at + field, amount);
        const int value = std::clamp<int>(s16(s, at + field), 0, top);
        s.set16(at + field, static_cast<std::uint16_t>(value));
        return value;
    };
    const int now = add(who::Energy, energy, 10000);
    add(who::Food, food, 5000);
    add(who::Water, water, 5000);
    if ((now < 1000) == (before < 1000)) return;

    const int armour = s.u8(at + who::Armour);  // ohne Vorzeichen verglichen, wie im Original
    const std::uint8_t first = s.u8(at + who::Stats), dexterity = s.u8(at + who::Dexterity);
    const auto shift = [&](int d) {
        add8(s, at + who::Stats, d);
        add8(s, at + who::Dexterity, d);
    };
    shift(before < 1000 ? 1 : 0);
    add8(s, at + who::Armour, -dexterity_armour(s, at));
    shift(now < 1000 ? -1 : 0);
    add8(s, at + who::Armour, dexterity_armour(s, at));
    if (armour != s8(s, at + who::Armour) || first != s.u8(at + who::Stats) || dexterity != s.u8(at + who::Dexterity))
        w.call(Open::DrawVitals, {k, 0});
}

void damage_character(const World& w, int k, std::uint16_t amount, int kind, bool remains) {
    GameState& s = w.state;
    const int at = character_address(k);
    if (s.u8(at + who::Invulnerable) != 0) return;
    adjust_vitals(w, k, -3, -2, -3);
    const int place = s.u16(var::Places + 2 * k);
    if (amount >= s.u16(at + who::Health)) {
        die(w, k, remains);
        return;
    }
    add16(s, at + who::Health, -amount);
    s.set8(at + who::HurtKind, static_cast<std::uint8_t>(kind));
    s.set16(at + who::LastDamage, amount);
    add8(s, at + who::HurtCount, 1);
    const std::uint32_t tick = s.u32(var::Tick);
    schedule_event(s, {0x0A, tick + 2, 0, 0, 0, 0, 0});
    schedule_event(s, {0x16, tick + 5, static_cast<std::uint8_t>(k), 0, 0, 0, 0});

    const int mode = s.u16(var::ScreenMode);
    int x = 0, y = 0;
    if (mode == 1 || mode == 10) {
        x = s.u16(var::PartyRegions + (place + 0x11) * 14);
        y = s.u16(var::PartyRegions + (place + 0x11) * 14 + 2);
        s.set8(var::RedrawPanel, 1);
    } else if ((mode == 2 || mode == 4) && s.u16(var::ShownCharacter) == k && s.u8(var::SheetPage) == 0) {
        x = s.u16(-0x743E) + 1;
        y = s.u16(-0x743C) + 1;
        s.set8(var::RedrawSheet, 1);
    } else if (mode == 3 && s.u16(var::ActiveCharacter) == k) {
        x = s.u16(-0x728C);
        y = s.u16(-0x728A);
        s.set8(var::RedrawSheet, 1);
    }
    if (x == 0 && y == 0) return;
    w.call(Open::DrawVitals, {k, 0});
    w.call(Open::DrawPortrait, {x, y, kind});
    w.call(Open::FormatNumber, {0, amount});
}

void damage_party(const World& w, std::uint16_t base, std::uint16_t bound, int kind) {
    for (int k = 0; k < 4; ++k) {
        if (s16(w.state, character_address(k) + who::Health) <= 1) continue;
        damage_character(w, k, static_cast<std::uint16_t>(w.state.random.below16(bound) + base), kind, true);
    }
    refresh_screen(w);
}

void apply_item(const World& w, int k, int group, int slot, Equip what) {
    GameState& s = w.state;
    const int at = character_address(k);
    const std::uint16_t id = s.u16(at + who::Items + group * 12 + slot * 2);
    if (id == 0) return;
    const int item = object_address(id);
    const std::uint8_t type = s.u8(item + object::Type);
    int armour = 0, amount = 0, effect = 0xFFFF, charges = 0;
    // Welcher Gegenstandstyp an welchen Platz gehoert: Tabelle am Anfang des Variablenbereichs
    const std::uint8_t fits = s.u8(-0x7FFE + group * 6 + slot);
    if (fits == type || (fits == 0xFE && group == 0 && slot == 3 && type == 8) || type <= 3 || type == 0x24) {
        switch (type) {
        case 0: case 1: case 2: case 3: case 0x24:  // Waffen
            effect = s.u16(item + object::WordE);
            charges = s.u8(item + object::Value);
            amount = 1;
            break;
        case 7: case 8: case 9: case 10: case 11: case 0x15: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x2A: case 0x2D:
            armour = s.u16(item + object::WordC);
            effect = s.u16(item + object::WordE);
            amount = s.u16(item + object::Word10);
            charges = s.u8(item + object::Value);
            break;
        // Fuer Typ 0x0D hat das Original einen eigenen Zweig, aber kein Platz nimmt ihn an
        default: break;
        }
    }
    const int sign = what == Equip::On ? 1 : -1;
    if (what != Equip::Fades)
        for (const int field : {who::Armour, who::ArmourBase}) add8(s, at + field, sign * armour);
    if (charges == 0) return;
    if (effect <= 9) {
        const auto dexterity = [&](int d) {
            if (effect != 4) return;
            for (const int field : {who::Armour, who::ArmourBase}) add8(s, at + field, d * dexterity_armour(s, at));
        };
        dexterity(-1);
        add8(s, at + who::Stats + effect, sign * amount);
        dexterity(1);
    } else if (effect >= 0x14 && effect <= 0x22 && effect != 0x1D) {
        const int buffs = at + who::ArmourBuffs + effect - 0x14;
        if (what == Equip::On) add8(s, buffs, 1);
        else if (s.u8(buffs) != 0) add8(s, buffs, -1);
        if (effect == 0x14) add8(s, at + who::Armour, sign * amount);
    }
    if (effect == 0x17) {
        if (what == Equip::On) {
            add16(s, var::WizardSight, 1);
            reveal_map(w.state);
        } else if (s.u16(var::WizardSight) != 0) {
            add16(s, var::WizardSight, -1);
        }
    }
    if (effect == 0x16) add16(s, var::DetectTraps, sign);
}

Weight item_weight(const GameState& s, std::uint16_t id) {
    if (id == 0) return {0, 0};
    const int at = object_address(id);
    Weight sum{s.u16(at + 8), s.u16(at + object::WordA)};
    const std::uint8_t type = s.u8(at + object::Type);
    if (type != 0x13 && type != 0x23) return sum;
    int steps = 0;
    for (std::uint16_t in = s.u16(at + object::WordC); in != 0; in = s.u16(object_address(in) + object::Next)) {
        if (++steps > kObjectCount) throw std::runtime_error("Objektliste ist beschaedigt");
        const Weight one = item_weight(s, in);
        sum.weight = static_cast<std::uint16_t>(sum.weight + one.weight);
        if (type == 0x13) sum.second = static_cast<std::uint16_t>(sum.second + one.second);
    }
    return sum;
}

bool change_load(const World& w, int k, std::uint16_t added, std::uint16_t removed) {
    GameState& s = w.state;
    const int at = character_address(k);
    const auto load = static_cast<std::int32_t>(s.u32(at + who::Load)
        + static_cast<std::uint32_t>(static_cast<std::int16_t>(item_weight(s, added).weight))
        - static_cast<std::uint32_t>(static_cast<std::int16_t>(item_weight(s, removed).weight)));
    if (load > static_cast<std::int16_t>(s8(s, at + who::Strength) * 1000)) {
        w.call(Open::ShowMessage, {kTooHeavy, 1, 0x12});
        return false;
    }
    s.set32(at + who::Load, static_cast<std::uint32_t>(std::max(load, 0)));
    return true;
}

}  // namespace bc
