#include "core/tick.h"

#include <algorithm>
#include <array>
#include <stdexcept>

#include "core/actions.h"
#include "core/characters.h"
#include "core/events.h"
#include "core/monster_ai.h"
#include "core/monsters.h"
#include "core/objects.h"

namespace bc {
namespace {

class Ticker {
public:
    explicit Ticker(const World& world) : w(world), s(world.state) {}
    void run();

private:
    const World& w;
    GameState& s;
    std::uint32_t tick = 0;

    void open(Open routine, std::initializer_list<std::int32_t> arguments = {}) { w.open(routine, arguments); }

    static int person(int k) { return character_address(k); }
    static std::int16_t sword(std::uint16_t v) { return static_cast<std::int16_t>(v); }
    void add8(int at, int d) { s.set8(at, static_cast<std::uint8_t>(s.u8(at) + d)); }
    void add16(int at, int d) { s.set16(at, static_cast<std::uint16_t>(s.u16(at) + d)); }
    bool alive(int k) const { return is_alive(s, k); }
    bool resting() const { return s.u16(var::Resting) != 0; }
    int place(int k) const { return s.u16(var::Places + 2 * k); }
    bool place_rests(int k) const { return s.u8(var::RestingPlaces + place(k)) == 1; }
    bool page_rests(int page) const {
        const int at = var::RestingPlaces + place(page);
        return at < static_cast<int>(GameState::kSize) - GameState::kA4 && s.u8(at) == 1;
    }
    bool awake_or_resting(int k) const { return !resting() || place_rests(k); }
    int mode() const { return s.u16(var::ScreenMode); }
    bool adventure() const { return mode() == 1 || mode() == 10; }
    void damage(int k, int amount, int kind) { damage_character(w, k, static_cast<std::uint16_t>(amount), kind, true); }

    struct Point { int x, y; };
    Point region(int table, int index) const { return {s.u16(table + index * 14), s.u16(table + index * 14 + 2)}; }

    void draw_stats(int k) { open(Open::DrawCharacterStats, {k, place(k)}); }
    void draw_party_stats();
    void timers();
    void vitals();
    void decay();
    void afflictions();
    void recharge();
    void animate();
    void events(std::uint8_t at);
    void dispatch(int node);
    void hand_ready(int k, int hand, int mask);
    void swing_done(int k, int hand);
    void hurt_done(int k);
    void armour_done(int k, int kind, int amount);
    void party_buff_done(int field, int counter);
};

void Ticker::timers() {
    if (s.u16(var::LightLeft) != 0) {
        add16(var::LightLeft, -1);
        if (s.u16(var::LightLeft) == 0) s.set8(var::RedrawView, 1);
    }
    if (s.u16(var::HoldLeft) != 0) {
        add16(var::HoldLeft, -1);
        if (s.u16(var::HoldLeft) == 0 && adventure()) {
            open(Open::DrawPartyPanel, {1, 1});
            s.set8(var::RedrawPanel, 1);
        }
    }
}

void Ticker::vitals() {
    const bool on_water = (s.u8(cell_address(s.u16(var::PartyX), s.u16(var::PartyY))) & 0x80) != 0;
    const auto in_water = [&](int k) { return on_water && s.u8(person(k) + who::WaterSafe) == 0; };
    if (resting()) {
        for (int k = 0; k < 4; ++k) {
            if (!alive(k) || !place_rests(k)) continue;
            const int heal = s.u8(person(k) + who::Level) * (in_water(k) ? 1 : 2);
            add16(person(k) + who::Health, heal);
            if (sword(s.u16(person(k) + who::Health)) > sword(s.u16(person(k) + who::HealthMax)))
                s.set16(person(k) + who::Health, s.u16(person(k) + who::HealthMax));
        }
    }
    for (int k = 0; k < 4; ++k) {
        if (!alive(k)) continue;
        adjust_vitals(w, k, resting() && place_rests(k) ? 0x7D : 0, -1, -1);
        if (s.u8(person(k) + who::Regeneration) != 0 && (tick & 0x200) == 0
            && sword(s.u16(person(k) + who::Health)) < sword(s.u16(person(k) + who::HealthMax)))
            add16(person(k) + who::Health, 1);
        if (in_water(k)) damage(k, s.random.below16(5) + 1, 4);
        else open(Open::DrawVitals, {k, 0});
    }
}

// Zeitlich begrenzte Verzauberungen verlieren eine Ladung
void Ticker::decay() {
    constexpr std::array<std::uint8_t, 18> kFading{0, 1, 2, 3, 7, 8, 9, 10, 11, 13, 21, 25, 26, 27, 28, 36, 42, 45};
    bool any = false;
    for (int k = 0; k < 4; ++k) {
        for (int group = 0; group < 3; ++group) {
            for (int slot = 0; slot < 6; ++slot) {
                const int id = s.u16(person(k) + who::Items + group * 12 + slot * 2);
                if (id == 0) continue;
                const int item = object_address(id);
                const int charges = s.u8(item + object::Value);
                if (std::ranges::find(kFading, s.u8(item + object::Type)) == kFading.end() || charges == 0
                    || charges == 0xFF || sword(s.u16(item + object::WordE)) >= 0x80)
                    continue;
                if (charges == 1) {
                    apply_item(w, k, group, slot, Equip::Fades);
                    any = true;
                }
                add8(item + object::Value, -1);
            }
        }
        // any gilt auch fuer alle folgenden Figuren, nicht nur fuer die betroffene
        if (!any) continue;
        if (adventure() && k == 3) {
            open(Open::DrawPartyPanel, {1, 1});
            s.set8(var::RedrawPanel, 1);
        } else if (mode() == 3 && k == s.u16(var::ActiveCharacter)) {
            open(Open::DrawCharacterStats, {k, 4});
            s.set8(var::RedrawSheet, 1);
        } else if (mode() == 4 && k == s.u16(var::ShownCharacter)) {
            open(Open::DrawCharacterSheet, {1});
            s.set8(var::RedrawSheet, 1);
        }
    }
}

void Ticker::afflictions() {
    if ((tick & 0x1FF) == 0x100 || (resting() && (tick & 0x1F) == 0x10)) {
        for (int k = 0; k < 4; ++k) {
            const int disease = s.u8(person(k) + who::Disease);
            if (alive(k) && disease != 0 && awake_or_resting(k)) damage(k, disease, 6);
        }
    }
    if ((tick & 0xFF) == 0x80 || (resting() && (tick & 0xF) == 8)) {
        for (int k = 0; k < 4; ++k) {
            const int poison = s.u8(person(k) + who::Poison);
            if (alive(k) && poison != 0 && awake_or_resting(k))
                damage(k, s.random.below16(static_cast<std::uint16_t>(poison * 10)) + 1, 5);
        }
    }
    // Der zweite Fall tritt nie ein: hierher kommt man nur, wenn tick & 7 gleich 0 ist
    if ((tick & 0x7F) == 0x40 || (resting() && (tick & 7) == 5)) {
        for (int k = 0; k < 4; ++k) {
            if (!alive(k) || !awake_or_resting(k)) continue;
            for (const int field : {who::Food, who::Water}) {
                const int left = sword(s.u16(person(k) + field));
                if (left < 2000) damage(k, 2 - left / 2000, 4);
            }
        }
    }
}

void Ticker::recharge() {
    for (int page = 0; page < 15; ++page) {
        const auto shown = [&] { return s.u8(person(s.u16(var::ShownCharacter)) + who::Page) == page; };
        bool ready = false;
        int steps = 0;
        for (int spell = s.u16(var::SpellPages + page * 6 + 2); spell != 0xFF;) {
            if (++steps > 256) throw std::runtime_error("Zauberliste ist beschaedigt");
            const int at = var::SpellBook + spell * 8;
            if (s.u16(at + 4) != 0 && (!shown() || s.u16(var::Idle) != 0)) {
                add16(at + 4, -1);
                // Fehler des Originals: nimmt hier die Seite als Figurnummer
                // und liest beim Rasten sogar hinter seinen Variablen; dort steht hier nie eine 1.
                if (resting() && page_rests(page)) add16(at + 4, -1);
                if (sword(s.u16(at + 4)) <= 0) {
                    s.set16(at + 4, 0);
                    ready = true;
                }
            }
            spell = s.u8(at + 7);
        }
        if (ready && shown()) s.set8(var::RedrawBook, 1);
    }
}

void Ticker::animate() {
    if (const int id = s.u16(var::SpinObject); id != 0) {
        const int at = object_address(id) + object::Value;
        s.set8(at, (s.u8(at) + 1) & 3);
        s.set8(var::RedrawView, 1);
    }
    if (const int id = s.u16(var::FlickerObject); id != 0) {
        const int at = object_address(id);
        s.set16(at + object::Word10, (s.u16(at + object::Word10) + 1) & 3);
        if (s.u16(at + object::Word10) == 0) s.set16(at + 2, s.random.below16(10));
        s.set8(var::RedrawView, 1);
    }
    if (s.u16(var::BossStage) == 4) {
        s.set16(var::BossFrame, (s.u16(var::BossFrame) + 1) & 3);
        s.set8(var::RedrawView, 1);
    }
}

void Ticker::hand_ready(int k, int hand, int mask) {
    add8(person(k) + who::BusyMask, -mask);
    if (!alive(k) || s.u16(var::HoldLeft) != 0) return;
    const int item = s.u16(person(k) + who::Items + (3 - hand) * 2);
    if (adventure()) {
        const Point p = region(var::PartyRegions, hand + place(k) * 2 + 9);
        open(item == 0 ? Open::DrawEmptyHand : Open::DrawHandItem, {item, p.x, p.y});
        s.set8(var::RedrawPanel, 1);
    } else if (mode() == 2 && s.u16(var::ShownCharacter) == k && s.u8(person(k) + 0x45) == 0
               && s.u8(var::SheetPage) == 0) {
        const Point p = region(var::SheetRegions, 5 - hand);
        open(item == 0 ? Open::DrawEmptyHand : Open::DrawHandItem, {item, p.x, p.y});
        s.set8(var::RedrawSheet, 1);
    }
}

void Ticker::swing_done(int k, int hand) {
    s.set16(person(k) + who::HandBusy + 2 * hand, 0);
    if (!adventure() || !alive(k)) return;
    const int item = s.u16(person(k) + who::Items + (3 - hand) * 2);
    const Point p = region(var::PartyRegions, hand + place(k) * 2 + 9);
    // Ausgegraut, solange die Hand noch nicht wieder bereit ist; bei gelaehmter Gruppe zaehlt nur BusyMask
    const bool grey = ((2 - hand) & s.u8(person(k) + who::BusyMask)) != 0 || s.u16(var::HoldLeft) == 0;
    if (item == 0) {
        open(Open::DrawEmptyHand, {0, p.x, p.y});
        if (grey) open(Open::DrawBusyHand, {p.x, p.y});
    } else {
        open(grey ? Open::DrawHandItemBusy : Open::DrawHandItem, {item, p.x, p.y});
    }
    s.set8(var::RedrawPanel, 1);
}

void Ticker::hurt_done(int k) {
    add8(person(k) + who::HurtCount, -1);
    if (s.u8(person(k) + who::HurtCount) != 0 || !alive(k)) return;
    if (adventure()) {
        const Point p = region(var::PartyRegions, place(k) + 0x11);
        open(Open::DrawPortrait, {p.x, p.y, k});
        s.set8(var::RedrawPanel, 1);
    } else if ((mode() == 2 || mode() == 4) && s.u16(var::ShownCharacter) == k && s.u8(var::SheetPage) != 3) {
        open(Open::DrawPortrait, {s.u16(-0x743E) + 1, s.u16(-0x743C) + 1, k});
        s.set8(var::RedrawSheet, 1);
    } else if (mode() == 3 && s.u16(var::ActiveCharacter) == k) {
        open(Open::DrawPortrait, {s.u16(-0x728C), s.u16(-0x728A), k});
        s.set8(var::RedrawSheet, 1);
    }
    s.set8(person(k) + who::HurtKind, 0);
    s.set16(person(k) + who::LastDamage, 0);
}

void Ticker::armour_done(int k, int kind, int amount) {
    add8(person(k) + who::ArmourBuffs + kind, -1);
    if (kind == 0) add8(person(k) + who::Armour, -amount);
    if (!alive(k)) return;
    if (adventure()) {
        if (!resting()) {
            const Point p = region(var::PartyRegions, place(k) + 4);
            open(Open::FillBox, {p.x + 0x25, p.y + 0x12, 0xC, 5, 0});
            open(Open::FormatNumber, {3, static_cast<std::int8_t>(s.u8(person(k) + who::Armour))});
            open(Open::DrawText, {var::NumberText, p.x + 0x25, p.y + 0x12, 0x17});
        }
        draw_stats(k);
        s.set8(var::RedrawPanel, 1);
    } else if (mode() == 3 && s.u16(var::ActiveCharacter) == k) {
        open(Open::DrawCharacterStats, {k, 4});
        s.set8(var::RedrawSheet, 1);
    }
}

void Ticker::draw_party_stats() {
    if (adventure()) {
        for (int k = 0; k < 4; ++k)
            if (alive(k)) draw_stats(k);
        s.set8(var::RedrawPanel, 1);
    } else if (mode() == 3) {
        open(Open::DrawCharacterStats, {s.u16(var::ActiveCharacter), 4});
        s.set8(var::RedrawSheet, 1);
    }
}

void Ticker::party_buff_done(int field, int counter) {
    for (int k = 0; k < 4; ++k) {
        if (!alive(k) || s.u8(person(k) + field) == 0) continue;
        add8(person(k) + field, -1);
        add16(counter, -1);
    }
}

void Ticker::dispatch(int node) {
    const std::uint8_t type = s.u8(node + 4), a1 = s.u8(node + 5), a2 = s.u8(node + 6);
    const std::uint8_t a3 = s.u8(node + 7), a4 = s.u8(node + 8);
    switch (type) {
    case 0x01: monster_act(w, s.u16(node + 10), a1, a2); break;
    case 0x05: monster_animate(w, s.u16(node + 10), a1, a2, a3); break;
    case 0x0A: open(Open::PlaySound, {4, 0, 0, 0}); break;
    case 0x0B: {  // Gegenstand am Mauszeiger, der seinen Traeger verletzt
        const int item = s.u16(var::CursorItem);
        if (item == 0 || s.u8(object_address(item) + object::Type) != 0x2C) break;
        schedule_event(s, {0x0B, tick + 8, 0, 0, 0, 0, 0});
        const int owner = s.u16(var::CursorOwner);
        const int hand = s.u16(person(owner) + who::RightHand);
        if (hand == 0 || s.u16(object_address(hand) + object::Gfx) != 0xA9) damage(owner, 1, 4);
        break;
    }
    case 0x14: hand_ready(a1, a3, a4); break;
    case 0x15: swing_done(a1, a3); break;
    case 0x16: hurt_done(a1); break;
    case 0x1E: armour_done(a1, a2, a3); break;
    case 0x1F:
        add8(person(a1) + who::Stats + a2, -a3);
        add8(person(a1) + who::StatBuffs + a2, -1);
        if (mode() == 4 && s.u16(var::ShownCharacter) == a1) {
            open(Open::DrawCharacterSheet, {1});
            s.set8(var::RedrawSheet, 1);
        }
        break;
    case 0x20:
        add16(var::CompassLeft, -1);
        if (s.u16(var::CompassLeft) != 0) break;
        if (mode() == 1 && s.u8(var::SheetPage) == 0) {
            open(Open::DrawCompass, {4, 1});
            s.set8(var::RedrawSheet, 1);
        } else {
            open(Open::DrawCompass, {4, 0});
        }
        break;
    case 0x21:
        party_buff_done(who::SightBuffs, var::WizardSight);
        draw_party_stats();
        break;
    case 0x22: {  // erschaffene Wand verschwindet
        const std::uint16_t id = find_object(s, a1, a2, 0x10);
        if (id != 0 && s.u16(object_address(id) + object::WordC) == 1 && s.u16(object_address(id) + object::WordE) == 1) {
            unlink_object(s, id, a1, a2);
            free_object(s, id);
            s.set8(var::RedrawView, 1);
        }
        open(Open::PlaySound, {0xA, 1, a1, a2});
        break;
    }
    case 0x23:
        party_buff_done(who::TrapBuffs, var::DetectTraps);
        if (s.u16(var::DetectTraps) == 0) {
            s.set8(var::RedrawView, 1);
            draw_party_stats();
        }
        break;
    case 0x24: add16(var::Counter1E2E, -1); break;
    case 0x25:
        for (int k = 0; k < 4; ++k) {
            const int at = person(k) + who::Bonus69;
            if (static_cast<std::int8_t>(s.u8(at)) <= 0x4A) continue;
            add8(at, -0x4B);
            if (!adventure() || !alive(k)) continue;
            draw_stats(k);
            s.set8(var::RedrawPanel, 1);
        }
        s.set16(var::BossStage, 1);
        s.set8(var::RedrawView, 1);
        break;
    case 0x28: {  // verzoegerte Aktion
        const int number = s.u8(var::Actions + 7);
        const int at = var::Actions + number * 8;
        s.set8(at, a4);
        s.set8(at + 2, a1);
        s.set8(at + 3, a2);
        s.set8(at + 6, a3);
        run_action(w, static_cast<std::uint8_t>(number));
        break;
    }
    case 0x29:
        if (const int id = find_object(s, a1, a2, a3); id != 0) add16(object_address(id) + object::WordA, -1);
        break;
    default: break;
    }
}

void Ticker::events(std::uint8_t at) {
    // Nur Ereignisse, die genau jetzt faellig sind: ein ueberfaelliges haelt alle folgenden auf
    for (int guard = 0;; ++guard) {
        const int node = var::EventNodes + at * 12;
        if (at == kNoEvent || s.u32(node) != tick) break;
        if (guard > 1000) throw std::runtime_error("Ereignisliste ist beschaedigt");
        dispatch(node);
        const std::uint8_t next = s.u8(node + 9);
        s.set8(var::EventHead, next);
        s.set8(node + 9, s.u8(var::EventFree));
        s.set8(var::EventFree, at);
        at = next;
    }
}

void Ticker::run() {
    if (s.u16(var::Running) == 0) return;
    tick = s.u32(var::Tick) + 1;
    s.set32(var::Tick, tick);
    // Das Original liest den Listenanfang schon hier. Was wake_monsters davor einreiht, geht verloren,
    // sobald im selben Takt ein Ereignis faellig ist.
    const std::uint8_t first = s.u8(var::EventHead);
    for (const int flag : {var::RedrawSheet, var::RedrawPanel, var::RedrawBook, var::RedrawView}) s.set8(flag, 0);
    timers();
    if ((tick & 0xF) == 0) wake_monsters(w);
    if ((tick & 0xF) == 0 || (resting() && (tick & 7) == 0)) {
        vitals();
        if ((tick & 0x3F) == 0x20 && !resting()) decay();
        afflictions();
    }
    recharge();
    animate();
    events(first);
    refresh_screen(w);
    open(Open::RestartTimer);
}

}  // namespace

void run_tick(const World& world) { Ticker(world).run(); }

}  // namespace bc
