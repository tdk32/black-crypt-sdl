#include "core/spells.h"

#include <algorithm>

#include "core/automap.h"
#include "core/characters.h"
#include "core/combat.h"
#include "core/events.h"
#include "core/monster_ai.h"
#include "core/monsters.h"
#include "core/objects.h"
#include "core/viewport.h"

namespace bc {
namespace {

constexpr std::uint8_t kNoSpell = 0xFF;
constexpr std::uint16_t kDeadFace = 7;
constexpr int kNobody = 4;
constexpr int kBonus = -0x7D1A;  // je Wert 1 bis 25 ein Wort
constexpr int kThing = var::ViewRegions + 14 + 8;  // was vor der Gruppe anzuklicken ist
constexpr int kReadablePlaque = 0x6A;
constexpr int kMessageTime = 0x12;
constexpr int kLongTime = 0x708, kVeryLongTime = 0xE10;  // Takte
constexpr int kWhom = -0x7170;  // Zeiger auf "CLICK ON THE PERSON / YOU WANT TO"; darunter steht der Zweck
constexpr int kCastLine = 0x1E70, kCastSpell = 0x1E86, kTotalDamage = 0x1E84;
// Texte, Offsets in S1
constexpr int kCure = 0x1D33D, kStrengthen = 0x1D342, kRaise = 0x1D358, kProtect = 0x1D35E, kNeedSight = 0x1D366, kTeleportFailed = 0x1D378;
constexpr int kCannotTeleport = 0x1D388, kSpellFailed = 0x1D39E, kHeal = 0x1D3AB, kRestore = 0x1A848, kShield = 0x1A89E;

enum Buff : std::uint8_t { Armour = 0, Possession = 0xD };  // Ereignis 0x1E: Platz hinter who::ArmourBuffs

std::int16_t s16(const GameState& s, int at) { return static_cast<std::int16_t>(s.u16(at)); }
std::int8_t s8(const GameState& s, int at) { return static_cast<std::int8_t>(s.u8(at)); }
void add8(GameState& s, int at, int d) { s.set8(at, static_cast<std::uint8_t>(s.u8(at) + d)); }
void add16(GameState& s, int at, int d) { s.set16(at, static_cast<std::uint16_t>(s.u16(at) + d)); }

class Magic {
public:
    Magic(const World& world, const Choices* choices = nullptr) : w(world), s(world.state), c(choices) {}

    const World& w;
    GameState& s;
    const Choices* c;

    std::uint32_t now() const { return s.u32(var::Tick); }
    int mode() const { return s.u16(var::ScreenMode); }
    int active() const { return s.u16(var::ActiveCharacter); }
    int place_of(int k) const { return s.u16(var::Places + 2 * k); }
    void fail(int text, int color) const { w.call(Open::ShowMessage, {text, color, kMessageTime}); }
    void picture(int number) const { w.call(Open::ShowSpell, {number, 0, 0, 0, s.u16(var::OnWater)}); }
    void flip() const { w.call(Open::FlipScreen); }
    void later(std::uint8_t type, int ticks, int a1 = 0, int a2 = 0, int a3 = 0, std::uint16_t word = 0) const {
        const auto byte = [](int v) { return static_cast<std::uint8_t>(v); };
        schedule_event(s, {type, now() + static_cast<std::uint32_t>(ticks), byte(a1), byte(a2), byte(a3), 0, word});
    }
    void show_view() const {
        w.call(Open::DrawView, {1});
        flip();
        w.call(Open::CopyView);
    }

    // Feld vor der Gruppe, falls keine Wand davor ist
    struct Square { bool open; int x, y; };
    Square ahead() const {
        const int x = s.u16(var::PartyX), y = s.u16(var::PartyY), facing = s.u16(var::Facing);
        if ((square_walls(square_at(s, x, y)) & (1 << facing)) != 0) return {false, x, y};
        const Offset d = facing_offset(facing);
        return {true, x + d.x, y + d.y};
    }
    void remove(std::uint16_t id, int x, int y) const {
        unlink_object(s, id, x, y);
        free_object(s, id);
    }

    // Platz waehlen lassen, Leuchten auf der Figur. Ergebnis: Platz oder 4
    int choose(int purpose) const {
        offer_places(s);
        s.set8(var::PickSlideOut, 0);
        return ask(purpose);
    }
    int ask(int purpose) const {
        s.set32(var::PickText, s.u32(kWhom));
        return c->person(purpose);
    }
    void glow(int place) const {
        const int at = var::PickRegions + 14 * place;
        w.sound(7);
        w.call(Open::ShowSpell, {0, 1, s.u16(at) - 10, s.u16(at + 2) - 10, 0});
    }
    int figure_at(int place) const { return s.u16(var::Order + 2 * place); }

    void clamp_health(int person) const {
        if (s16(s, person + who::Health) > s16(s, person + who::HealthMax)) s.set16(person + who::Health, s.u16(person + who::HealthMax));
    }

    // Verzauberung der Ruestung, loest eine fruehere ab
    void change_armour(int k, int amount) const {
        const int person = character_address(k);
        const std::uint8_t before = take_event(s, 0x1E, static_cast<std::uint8_t>(k), Armour);
        add8(s, person + who::Armour, amount - before);
        if (before == 0) add8(s, person + who::ArmourBuffs + Armour, 1);
    }
    void draw_armour(int k, int place, int box) const {
        w.call(Open::DrawCharacterStats, {k, place});
        const int at = var::PartyRegions + 14 * (box + 4), x = s16(s, at) + 0x25, y = s16(s, at + 2) + 0x12;
        w.call(Open::FillBox, {x, y, 0xC, 5, 0});
        w.call(Open::FormatNumber, {3, s8(s, character_address(k) + who::Armour)});
        w.call(Open::DrawText, {var::NumberText, x, y, 0x17});
    }

    int cure(int field) const {  // S1+0x52D6 und +0x540E
        const int place = choose(kCure);
        if (place >= kNobody) return -2;
        glow(place);
        s.set8(character_address(figure_at(place)) + field, 0);
        return 2;
    }

    int restore() const {  // S1+0x51DE
        const int place = choose(kRestore);
        if (place >= kNobody) return -2;
        glow(place);
        const int k = figure_at(place), person = character_address(k);
        s.set16(person + who::Health, s.u16(person + who::HealthMax));
        w.call(Open::DrawVitals, {k, 1});
        return 2;
    }

    int shield(int power, int purpose) const {  // S1+0x54E2
        const int place = choose(purpose);
        if (place >= kNobody) return -2;
        const int k = figure_at(place), amount = power > 5 ? ((power - 4) >> 1) + 1 : 1;
        change_armour(k, amount);
        glow(place);
        draw_armour(k, place, place);
        flip();
        w.call(Open::CopyPanel);
        later(0x1E, kLongTime, k, Armour, amount);
        return 2;
    }

    int shield_all(int base, int least_level) const {  // S1+0x66E2
        const int level = s.u8(character_address(active()) + who::Level);
        const int amount = level >= least_level ? ((level + 1 - least_level) >> 1) + base : base;
        for (int k = 0; k < 4; ++k) {
            if (!is_alive(s, k)) continue;
            change_armour(k, amount);
            if (mode() == 1) draw_armour(k, place_of(k), k);  // so im Original: Die Zahl steht beim Platz mit der Nummer der Figur
            else if (k == active()) w.call(Open::DrawCharacterStats, {k, 4});
            later(0x1E, kLongTime, k, Armour, amount);
        }
        w.sound(7);
        flip();
        w.call(Open::CopyPanel);
        return 1;
    }

    int strengthen(int amount) const {  // S1+0x5710
        const int place = choose(kStrengthen);
        if (place >= kNobody) return -2;
        const int k = figure_at(place), person = character_address(k);
        const std::uint8_t before = take_event(s, 0x1F, static_cast<std::uint8_t>(k), 0);
        add8(s, person + who::Stats, amount - before);
        if (before == 0) add8(s, person + who::StatBuffs, 1);
        glow(place);
        later(0x1F, kLongTime, k, 0, amount);
        return 2;
    }

    int protect_mind() const {  // S1+0x61B0
        const int place = choose(kProtect);
        if (place >= kNobody) return -2;
        const int k = figure_at(place);
        const std::uint8_t before = take_event(s, 0x1E, static_cast<std::uint8_t>(k), Possession);
        glow(place);
        if (before == 0) add8(s, character_address(k) + who::StatusBuff8F, 1);
        later(0x1E, kLongTime, k, Possession, 1);
        w.call(Open::DrawCharacterStats, {k, place});
        flip();
        w.call(Open::CopyPanel);
        return 2;
    }

    // Die vordersten Monster auf einem Feld, links und rechts; ein grosses nur einmal
    template <class Do>
    void each_in_front(int x, int y, const Do& act) const {
        const FrontMonsters front = front_monsters(s, x, y);
        if (front.left != 0) act(front.left);
        if (front.right != 0 && front.right != front.left) act(front.right);
    }
    void bother(std::uint16_t monster) const { add8(s, body_address(s, monster) + body::Wait, 1); }

    // Ein Monster vergisst, was es vorhat, und ruht 200 Takte
    void hold_monster(std::uint16_t id, const Square& at) const {
        cancel_monster(s, id);
        later(1, 200, at.x, at.y, 0, id);
        const int pose = body_address(s, id) + body::Pose;
        if (s.u8(pose) == 0) return;
        s.set8(pose, 0);
        show_view();
    }
    int bind_monsters(int k) const {  // S1+0x4A4E
        w.sound(0);
        picture(0x21);
        const Square to = ahead();
        if (!to.open) return 1;
        each_in_front(to.x, to.y, [&](std::uint16_t id) {
            bother(id);
            const int level = s.u8(character_address(k) + who::Level);
            const int chance = std::clamp((s16(s, body_address(s, id) + body::HealthMax) / 10 - level) * 20 + 50, 0, 100);
            if (s.random.below16(100) > chance) hold_monster(id, to);
        });
        return 1;
    }

    int dismiss_monsters() const {  // S1+0x6902
        w.sound(0);
        const Square to = ahead();
        if (!to.open) return 1;
        each_in_front(to.x, to.y, [&](std::uint16_t id) {
            bother(id);
            const int at = object_address(id), gfx = s.u16(at);
            if (gfx == 0x80B2 || gfx == 0x80BE || gfx == 0x80C5) return;
            const int level = s.u8(character_address(active()) + who::Level);
            const int need = std::clamp(7 - ((level - 1) >> 1) + s.u8(at + monster::Armour), 2, 20);
            if (s.random.below8(20) + 1 < need) return;
            s.set16(at + monster::Health, 0);
            bury_monster(w, id, to.x, to.y, true);
        });
        return 1;
    }

    template <class Fits>
    int remove_ahead(std::uint8_t type, int number, const Fits& fits) const {
        const Square to = ahead();
        const std::uint16_t id = to.open ? find_object(s, to.x, to.y, type) : std::uint16_t{0};
        const bool found = id != 0 && fits(object_address(id));
        if (found) remove(id, to.x, to.y);
        w.sound(0);
        picture(number);
        if (found) show_view();
        return 1;
    }

    int remove_glyph(int power) const {  // S1+0x4E0A
        return remove_ahead(0x10, 0x1E, [&](int at) { return s.u16(at + object::WordC) == 3 && s.u16(at + object::WordE) <= power; });
    }
    int remove_trap() const {  // S1+0x60BE
        return remove_ahead(0x1E, 0x1D, [&](int at) { return s.u16(at + object::WordE) == 1; });
    }

    // S1+0x4F18. Vor einer Wand setzt das Original kein Ergebnis: Es gilt, was vorher im Register stand, der Bonus der Figur
    int create_wall(int power, int bonus) const {
        const Square to = ahead();
        if (!to.open) return bonus;
        const std::uint32_t square = square_at(s, to.x, to.y);
        if (square_object(square) != 0) return -1;
        const std::uint16_t id = allocate_object(s);
        const int at = object_address(id);
        s.set16(at, 1);
        s.set16(at + object::WordA, 0);
        s.set8(at + object::Type, 0x10);
        s.set16(at + object::WordC, 1);
        s.set16(at + object::WordE, 1);
        s.set8(at + 4, 0);
        s.set32(cell_address(to.x, to.y), (square & 0xFFFFF000u) + id);
        show_view();
        w.sound(0);
        later(0x22, static_cast<std::uint16_t>(power * 180), to.x, to.y);
        return 1;
    }

    int create_food(int power) const {  // S1+0x5952
        const int x = s.u16(var::PartyX), y = s.u16(var::PartyY);
        std::uint16_t tail = last_object(s, x, y);
        for (int n = (power + 2) / 3 * 2; n > 0; --n) {
            const std::uint16_t id = allocate_object(s);
            const int at = object_address(id);
            s.set16(at, 0x15);
            s.set16(at + 2, 0x8005);
            s.set8(at + 4, 0x0F);
            s.set8(at + object::Type, 0x0E);
            s.set16(at + 8, 100);
            s.set16(at + object::WordA, 0x4B);
            s.set16(at + object::WordC, 0);
            s.set16(at + object::WordE, 450);
            s.set16(at + object::Word10, 2);
            s.set8(at + object::Value, 2);
            place_object(w, tail, id, x, y);
        }
        w.call(Open::DrawView, {1});
        w.sound(0);
        flip();
        w.call(Open::CopyView);
        return 1;
    }

    int sustain() const {  // S1+0x5A6C
        for (int k = 0; k < 4; ++k) {
            if (!is_alive(s, k)) continue;
            s.set16(character_address(k) + who::Food, 5000);
            s.set16(character_address(k) + who::Water, 5000);
            if (mode() == 1) w.call(Open::DrawVitals, {k, 0});
        }
        if (mode() == 1) {
            flip();
            w.call(Open::CopyPanel);
        }
        w.sound(7);
        return 1;
    }

    int wizard_sight() const {  // S1+0x5B10
        for (int k = 0; k < 4; ++k) {
            if (!is_alive(s, k)) continue;
            add8(s, character_address(k) + who::SightBuffs, 1);
            add16(s, var::WizardSight, 1);
        }
        if (mode() == 1) {
            for (int k = 0; k < 4; ++k)
                if (is_alive(s, k)) w.call(Open::DrawCharacterStats, {k, place_of(k)});
            flip();
            w.call(Open::CopyPanel);
        } else {
            w.call(Open::DrawCharacterStats, {active(), 4});
            flip();
            w.call(Open::CopySheet);
        }
        w.sound(0);
        reveal_map(s);
        later(0x21, kVeryLongTime);
        return 1;
    }

    int detect_traps(int power) const {  // S1+0x641E
        later(0x23, static_cast<std::uint16_t>(power * 360));
        w.call(Open::DrawView, {1});  // noch ohne die Fallen, die der Zauber zeigt
        const bool panel = mode() == 1 || mode() == 10;
        for (int k = 0; k < 4; ++k) {
            if (!is_alive(s, k)) continue;
            add8(s, character_address(k) + who::TrapBuffs, 1);
            add16(s, var::DetectTraps, 1);
            if (panel) w.call(Open::DrawCharacterStats, {k, place_of(k)});
            else w.call(Open::DrawCharacterStats, {active(), 4});
        }
        w.sound(0);
        flip();
        w.call(Open::CopyView);
        w.call(panel ? Open::CopyPanel : Open::CopySheet);
        return 1;
    }

    int compass() const {  // S1+0x5868
        add16(s, var::CompassLeft, 1);
        if (mode() == 1) {
            w.call(Open::DrawCompass, {s.u16(var::Facing), 1});
            flip();
            w.call(Open::DrawCompass, {s.u16(var::Facing), 1});
        }
        w.sound(0);
        later(0x20, kVeryLongTime);
        return 1;
    }

    int haste(int power) const {  // S1+0x6518
        add16(s, var::Counter1E2E, 1);
        later(0x24, static_cast<std::uint16_t>(power * 120));
        w.sound(7);
        return 1;
    }

    int purge_poison() const {  // S1+0x53AA
        for (int k = 0; k < 4; ++k)
            if (is_alive(s, k)) s.set8(character_address(k) + who::Poison, 0);
        w.sound(7);
        return 1;
    }

    int reveal_truth() const {  // S1+0x6C92: falsche Schriftrollen in den Haenden zerfallen
        w.sound(0);
        for (int k = 0; k < 4; ++k) {
            if (!is_alive(s, k)) continue;
            for (int slot = 2; slot < 4; ++slot) {
                const int hand = character_address(k) + who::Items + 2 * slot;
                const std::uint16_t item = s.u16(hand);
                if (item == 0 || object_type(s, item) != 0x18 || s.u16(object_address(item) + object::WordE) != 1) continue;
                change_load(w, k, 0, item);
                free_object(s, item);
                s.set16(hand, 0);
            }
        }
        if (mode() == 1) {
            w.call(Open::DrawPartyPanel, {1, 1});
            flip();
            w.call(Open::CopyPanel);
        }
        return 2;
    }

    void forget_cast_spell() const {  // die uebrigen bereiten Zauber ruecken auf
        const int prepared = character_address(active()) + who::Prepared;
        for (int i = s.u8(kCastLine); i < 4; ++i) s.set8(prepared + i, s.u8(prepared + i + 1));
        s.set8(prepared + 4, kNoSpell);
    }

    int read_rune() const {  // S1+0x655C
        w.sound(0);
        if (s.u8(kThing) != kReadablePlaque) return 1;
        c->plaque();
        forget_cast_spell();
        return 0;
    }

    int refresh() const {  // S1+0x660C: Zauber bis Stufe 4 sind sofort wieder bereit
        int steps = 0;
        for (int page = s.u8(character_address(active()) + who::FirstPage); page != 0xFF; page = s.u16(var::SpellPages + 6 * page + 4)) {
            if (s.u8(var::SpellPages + 6 * page + 1) == 0) continue;
            for (int spell = s.u8(var::SpellPages + 6 * page + 3); spell != kNoSpell && ++steps < 256; spell = s.u8(var::SpellBook + 8 * spell + 7))
                if (s.u8(var::SpellBook + 8 * spell + 6) <= 4) s.set16(var::SpellBook + 8 * spell + 4, 0);
        }
        w.sound(7);
        if (mode() == 3) {
            w.call(Open::DrawSpellBook);
            flip();
            w.call(Open::CopyPanel);
        }
        return 1;
    }

    int teleport() const {  // S1+0x6AF0
        const auto no = [&](int text) { return fail(text, 4), -2; };
        if (s.u16(var::WizardSight) == 0) return no(kNeedSight);
        const int chosen = c->square();
        const int x = chosen >> 8, y = chosen & 0xFF;
        if (chosen == 0 || (square_at(s, x, y) & 0x0FF00000u) != 0x00F00000u) return no(kCannotTeleport);  // nur auf freien Boden
        for (std::uint16_t id = square_object(square_at(s, x, y)); id != 0; id = s.u16(object_address(id) + object::Next)) {
            const bool on = s.u16(object_address(id) + object::WordA) == 0;
            bool taken = is_monster(s, id);
            if (!taken) switch (object_type(s, id)) {
                case 0x11: taken = true; break;
                case 0x10: case 0x12: case 0x17: case 0x1F: case 0x2F: taken = on; break;
                default: break;
                }
            if (taken) return no(kTeleportFailed);
        }
        s.set16(var::PartyX, static_cast<std::uint16_t>(x));
        s.set16(var::PartyY, static_cast<std::uint16_t>(y));
        flip_view(s);
        w.call(Open::DrawView, {1});
        w.call(Open::WipeView, {0});
        wake_monsters(w);
        reveal_map(s);
        return 2;
    }

    void revive(int k) const {  // S1+0x5C06
        const int person = character_address(k);
        s.set16(person + who::Health, static_cast<std::uint16_t>(s16(s, person + who::HealthMax) / 10 + 1));
        for (int i = 0; i < 5; ++i) s.set8(person + who::Prepared + i, kNoSpell);
        for (int i = 0; i < 15; ++i) {
            s.set8(person + 0x91 + i, 0);
            s.set8(person + who::ArmourBuffs + i, 0);
        }
        for (int i = 0; i < 10; ++i) {
            s.set8(person + who::Stats + i, s.u8(person + who::Strength + i));
            s.set8(person + who::StatBuffs + i, 0);
        }
        if (s16(s, person + who::Energy) < 1000) s.set16(person + who::Energy, 1000);
        const auto armour = static_cast<std::uint8_t>(s.u16(kBonus + 2 * s8(s, person + who::Dexterity)) + 6);
        s.set8(person + who::ArmourBase, armour);
        s.set8(person + who::Armour, armour);
        s.set32(person + who::Load, 0);
        s.set8(person + who::OpenPouch, 0xFF);
        s.set8(person + who::HurtCount, 0);
        s.set8(person + who::HurtKind, 0);
        s.set16(person + who::LastDamage, 0);
        s.set32(person + who::HandBusy, 0);
        s.set8(person + who::BusyMask, 0);
    }

    int stone_to_flesh() const {  // S1+0x62D0: befreit eine versteinerte Figur
        const Square to = ahead();
        const std::uint16_t id = to.open ? find_object(s, to.x, to.y, 0x2F) : std::uint16_t{0};
        const int at = object_address(id);
        const bool found = id != 0 && s16(s, at + object::WordE) <= 3 && s.u16(at + object::WordA) == 0;
        if (found) {
            revive(s16(s, at + object::WordE));
            s.set16(at + object::WordE, 4);
            s.set16(at + object::WordA, 1);
        }
        w.sound(0);
        picture(0x25);
        if (found) {
            w.call(Open::DrawView, {1});
            w.call(Open::DrawPartyPanel, {1, 1});
            flip();
            w.call(Open::CopyPanel);
            w.call(Open::CopyView);
        }
        return 1;
    }

    // Der Endgegner vor der Gruppe oder 0
    std::uint16_t boss_ahead(const Square& to) const {
        const std::uint16_t id = to.open ? front_monsters(s, to.x, to.y).left : std::uint16_t{0};
        return id != 0 && s.u16(object_address(id)) == 0x80C5 ? id : std::uint16_t{0};
    }
};

}  // namespace

int offer_places(GameState& s) {
    constexpr std::uint8_t kChoosable = 3;  // Bit 0 waehlbar, Bit 1 hell
    s.set8(var::PickSlideOut, 1);
    s.set8(var::PickSlideIn, 1);
    s.set8(var::PickMode, 0);
    int alive = 0;
    for (int place = 0; place < 4; ++place) {
        const std::uint16_t k = s.u16(var::Order + 2 * place);
        const bool lives = is_alive(s, k);
        s.set16(var::PickPlaces + 2 * place, lives ? k : kDeadFace);
        s.set8(var::RestingPlaces + place, lives ? kChoosable : 0);
        alive += lives;
    }
    return alive;
}

int dispel_magic(const World& w, int power) {
    const Magic m(w);
    GameState& s = w.state;
    const auto field_at = [&](int x, int y) {  // Zauberfeld
        const std::uint16_t id = find_object(s, x, y, 0x10);
        return id != 0 && s.u16(object_address(id) + object::WordC) == 2 ? id : std::uint16_t{0};
    };
    const Magic::Square to = m.ahead();
    std::uint16_t id = to.open ? field_at(to.x, to.y) : std::uint16_t{0};
    const bool found = id != 0 && s.u16(object_address(id) + object::WordE) <= power;
    w.sound(0);
    m.picture(0x24);
    if (!found) return 1;
    // Verkettete Felder verschwinden mit
    for (int x = to.x, y = to.y; id != 0;) {
        const int next_x = s.u16(object_address(id) + object::Word10), next_y = s.u8(object_address(id) + object::Value);
        m.remove(id, x, y);
        x = next_x, y = next_y;
        id = x != 0 || y != 0 ? field_at(x, y) : std::uint16_t{0};
    }
    m.show_view();
    return 1;
}

int heal(const World& w, const Choices& choices, int strength, int purpose) {
    const Magic m(w, &choices);
    GameState& s = w.state;
    const int place = m.choose(purpose);
    if (place >= kNobody) return -2;
    m.glow(place);
    const int k = m.figure_at(place), person = character_address(k);
    add16(s, person + who::Health, s.random.below16(static_cast<std::uint16_t>(strength << 4)) + (2 << strength));
    m.clamp_health(person);
    w.call(Open::DrawVitals, {k, 1});
    return 2;
}

int light(const World& w) {
    add16(w.state, var::LightLeft, 120);
    Magic(w).show_view();
    w.sound(0);
    return 1;
}

int raise_dead(const World& w, const Choices& choices) {
    const Magic m(w, &choices);
    GameState& s = w.state;
    offer_places(s);
    s.set8(var::PickSlideOut, 0);
    // Zur Wahl stehen die Gebeine in den Haenden der Lebenden
    struct Remains { std::uint16_t item = 0; int slot = 0; } found[4];
    int count = 0;
    for (int place = 0; place < 4; ++place) {
        const int k = m.figure_at(place);
        for (const int slot : {3, 2}) {
            if (!is_alive(s, k)) break;
            const std::uint16_t item = s.u16(character_address(k) + who::Items + 2 * slot);
            if (item == 0 || object_type(s, item) != 0x26 || s16(s, object_address(item) + object::WordC) >= 4) continue;
            found[place] = {item, slot};
            break;
        }
        const bool any = found[place].item != 0;
        s.set16(var::PickPlaces + 2 * place, any ? s.u16(object_address(found[place].item) + object::WordC) : std::uint16_t{0x8000});
        s.set8(var::RestingPlaces + place, any ? 3 : 0);
        count += any;
    }
    if (count == 0) return -2;
    s.set8(var::PickSlideOut, 0);
    const int place = m.ask(kRaise);
    if (place >= kNobody) return -2;
    const Remains& bones = found[place];
    const int dead = s16(s, object_address(bones.item) + object::WordC);
    s.set16(character_address(m.figure_at(place)) + who::Items + 2 * bones.slot, 0);
    change_load(w, place, 0, bones.item);  // so im Original: der Platz statt der Figur
    free_object(s, bones.item);
    m.revive(dead);
    m.glow(place);
    w.call(Open::DrawPartyPanel, {1, 1});
    m.flip();
    w.call(Open::CopyPanel);
    return 2;
}

int bolt(const World& w, const Bolt& b) {
    const Magic m(w);
    GameState& s = w.state;
    const int x = s.u16(var::PartyX), y = s.u16(var::PartyY);
    const Flight flight = trace_flight(s, b.distance, x, y, 2, s.u16(var::Facing));
    if (b.kind == kQuake) {
        w.sound(0xC);
        w.call(Open::ShowField, {0});
    } else {
        if (b.kind == kFire && (square_type(square_at(s, x, y)) & kSquareWater) != 0 && s.u16(var::Map) != 3) {
            m.fail(kSpellFailed, 1);
            return 1;
        }
        w.sound(0);
        m.picture(b.picture + std::max(flight.steps, 1) - 1);
    }
    if (flight.steps == 0) return 1;
    // Beide Ziele stehen fest, bevor das erste stirbt
    const FrontMonsters front = front_monsters(s, flight.x, flight.y);
    s.set16(kTotalDamage, 0);
    const auto hit = [&](std::uint16_t id) {
        const int at = object_address(id), gfx = s.u16(at);
        m.bother(id);
        const bool hurts = gfx == 0x80B1   ? sees_through(s) && b.kind != kAgainstRock && b.kind != kAgainstBoss
                           : gfx == 0x80B2 ? false
                           : gfx == 0x80BE ? b.kind == kAgainstRock
                           : gfx == 0x80C5 ? b.kind == kAgainstBoss
                                           : b.kind != kAgainstRock && b.kind != kAgainstBoss;
        if (!hurts) return;
        const int damage = s.random.below16(static_cast<std::uint16_t>(b.range + 1)) + b.base;
        add16(s, kTotalDamage, damage);
        add16(s, at + monster::Health, -damage);
        bury_monster(w, id, flight.x, flight.y, false);
    };
    if (front.left != 0) hit(front.left);
    if (front.right != 0 && front.right != front.left) hit(front.right);
    return 1;
}

// ---- Der Endgegner. var::BossStage zaehlt mit, wie weit die Gruppe ist ----

int boss_protection(const World& w) {
    const Magic m(w);
    GameState& s = w.state;
    if (s.u16(var::BossStage) == 0) return 1;
    constexpr int kProtection = 0x4B;
    for (int k = 0; k < 4; ++k) {
        if (!is_alive(s, k)) continue;
        const int bonus = character_address(k) + who::Bonus69;
        if (s8(s, bonus) < kProtection) add8(s, bonus, kProtection);
        w.call(Open::DrawCharacterStats, {k, m.place_of(k)});
    }
    if (s.u16(var::BossStage) == 1) s.set16(var::BossStage, 2);
    w.sound(0);
    m.flip();
    w.call(Open::CopyPanel);
    cancel_events(s, 0x25, 0, 0, 0);
    m.later(0x25, 200);
    return 1;
}

int boss_binding(const World& w) {
    const Magic m(w);
    GameState& s = w.state;
    if (s.u16(var::BossStage) != 2) return 1;
    w.sound(0);
    m.picture(0x21);
    const Magic::Square to = m.ahead();
    if (const std::uint16_t boss = m.boss_ahead(to); boss != 0) {
        s.set16(var::BossStage, 3);
        m.bother(boss);
        m.hold_monster(boss, to);
    }
    return 1;
}

int boss_opening(const World& w) {
    const Magic m(w);
    GameState& s = w.state;
    if (s.u16(var::BossStage) != 3) return 1;
    w.sound(0);
    m.picture(0x21);
    if (const std::uint16_t boss = m.boss_ahead(m.ahead()); boss != 0) {
        s.set16(var::BossStage, 4);
        m.bother(boss);
        m.show_view();
    }
    return 1;
}

int boss_banishing(const World& w) {
    const Magic m(w);
    GameState& s = w.state;
    if (s.u16(var::BossStage) != 4) return 1;
    w.sound(0);
    m.picture(0x5E);
    const Magic::Square to = m.ahead();
    const std::uint16_t boss = m.boss_ahead(to);
    if (boss == 0) return 1;
    const std::uint16_t second = s.u16(object_address(boss) + object::Word10);
    unlink_object(s, boss, to.x, to.y);
    // Er dreht sich um sich selbst und versinkt dabei in der Ferne
    int turn = s.u8(object_address(second) + body::Facing) - s.u16(var::Facing);
    for (int depth = 1; depth <= 3; ++depth) {
        for (int i = 0; i < 4; ++i) {
            ++turn;
            w.call(Open::DrawView, {1});
            w.call(Open::FillBox, {0x28, 9, 0x7F, 0x5E, 0});
            s.set16(var::BossFrame, (s.u16(var::BossFrame) + 1) & 3);
            w.call(Open::DrawBoss, {0x80C5, depth, 0, kWholeSquare, turn & 3});
            m.flip();
        }
    }
    free_object(s, boss);
    free_object(s, second);
    cancel_monster(s, boss);
    constexpr int kExitX = 12, kExitY = 17;  // hier oeffnet sich der Ausgang
    s.set16(object_address(find_object(s, kExitX, kExitY, 0x12)) + object::WordA, 0);
    m.show_view();
    s.set16(var::BossStage, 5);
    w.call(Open::LeaveView);
    w.call(Open::SaveForEnding);
    s.set16(var::Finished, 3);
    return 1;
}

// ---- Zauberbuch und Zauberstaebe ----

void cast_spell(const World& w, const Choices& choices, int line) {
    const Magic m(w, &choices);
    GameState& s = w.state;
    const int active = m.active(), person = character_address(active);
    const int spell = s.u8(person + who::Prepared + line);
    s.set8(kCastLine, static_cast<std::uint8_t>(line));
    s.set8(kCastSpell, static_cast<std::uint8_t>(spell));
    if (spell == kNoSpell) return;
    // Macht aus Stufe und Verzauberung, dazu der Bonus der Eigenschaft, aus der die Klasse zaubert
    const int power = static_cast<std::uint8_t>(s.u8(person + who::Level) + s8(s, person + who::SpellPower));
    const int twice = power > 3 ? 2 * power - 4 : 2;
    const int kind = s.u16(person + who::Class);
    const int bonus = s16(s, kBonus + 2 * s8(s, person + who::Stats + (kind == 1 || kind == 3 ? 1 : 2)));
    const auto shot = [&](int base, int range, int picture, int what = kPlainBolt, int distance = 3) {
        return bolt(w, {static_cast<std::int16_t>(base), range, picture, what, distance});
    };
    const auto cast = [&]() -> int {
        switch (spell) {
        case 0x00: return shot(bonus + 8, 8, 0x47);                                // POISON CLOUD
        case 0x01: case 0x20: return light(w);                                     // LIGHT
        case 0x02: case 0x33: return m.reveal_truth();                             // REVEAL TRUTH, DISPEL ILLUSION
        case 0x03: return heal(w, choices, 1, kHeal);                              // HEALING I
        case 0x04: return raise_dead(w, choices);                                  // RAISE DEAD
        case 0x05: case 0x36: return m.cure(who::Poison);                          // CURE POISON
        case 0x06: return m.cure(who::Disease);                                    // CURE DISEASE
        case 0x07: return m.restore();                                             // RESTORE
        case 0x08: return shot(bonus + twice, 6, 0x15);                            // CHANT OF ORLIN
        case 0x09: return heal(w, choices, 2, kHeal);                              // HEALING II
        case 0x0A: return m.create_food(power);                                    // CREATE FOOD
        case 0x0B: return shot(bonus + 20, 60, 0x56);                              // GODS FURY
        case 0x0C: return m.wizard_sight();                                        // WIZARD SIGHT
        case 0x0D: return m.compass();                                             // COMPASS
        case 0x0E: return shot(bonus + twice, 6, 0x0F, kFire);                     // FIREBALL
        case 0x0F: return m.shield(power, kShield);                                // SHIELD
        case 0x10: return shot(bonus + 10, 90, 0x2C);                              // DEATH STORM
        case 0x11: {                                                               // LIFESTEALER
            const int result = shot(bonus + 8, 24, 0x41);
            const int gained = static_cast<std::uint16_t>(s.u16(kTotalDamage) * 3) / 10;
            s.set16(kTotalDamage, static_cast<std::uint16_t>(gained));
            add16(s, person + who::Health, gained);
            m.clamp_health(person);
            w.call(Open::DrawVitals, {active, 1});
            return result;
        }
        case 0x12: return m.teleport();                                            // TELEPORT
        case 0x13: return m.detect_traps(power);                                   // DETECT TRAP
        case 0x14: return m.strengthen(2);                                         // STRENGTH
        case 0x15: return m.remove_glyph(power);                                   // REMOVE GLYPH
        case 0x16: case 0x18: return dispel_magic(w, power);                       // DISPEL MAGIC
        case 0x17: return shot(bonus + 4, 8, 0x12);                                // FREEZE
        case 0x19: return shot(bonus + twice, 6, 0x53);                            // CHAOS
        case 0x1A: return m.read_rune();                                           // READ RUNE
        case 0x1B: return m.shield(power, kProtect);                               // PROTECTION
        case 0x1C: return shot(bonus + twice, 6, 0x18, kFire);                     // STONE FIRE
        case 0x1D: return shot(bonus + twice, 10, 0x3B, kFire);                    // FIRE WIND
        case 0x1E: return shot(bonus + 5, 45, 0x38, kFire);                        // FIRE VORTEX
        case 0x1F: return shot(bonus + 10, 100, 0x35, kFire);                      // FIRE MAELSTROM
        case 0x21: return shot(bonus + twice, 6, 0x1B, kFire, 1);                  // SWARM
        case 0x22: return m.dismiss_monsters();                                    // DISMISS
        case 0x23: return shot(10 * power + bonus + 20, 50, 0x32);                 // DISRUPT
        case 0x24: return shot(bonus + 4, 8, 0x4D);                                // RUNE OF PAIN
        case 0x25: return shot(bonus + 20, 80, 0x4A);                              // RUNE OF DEATH
        case 0x26: return shot(bonus + 10, 15, 0x50);                              // VORPAL AIR
        case 0x27: return shot(bonus + 10, 40, 0x2F);                              // DIETY STRIKE
        case 0x28: return m.sustain();                                             // SUSTENANCE
        case 0x29: return m.remove_trap();                                         // REMOVE TRAP
        case 0x2A: return m.purge_poison();                                        // POISON PURGE
        case 0x2B: return m.bind_monsters(active);                                 // BINDING
        case 0x2C: return m.create_wall(power, bonus);                             // CREATE WALL
        case 0x2D: return m.shield_all(2, 6);                                      // ETHEREAL SHIELD
        case 0x2E: return m.refresh();                                             // REFRESH
        case 0x2F: return shot(bonus + 5, 45, 0x0C);                               // LIGHTNING FIELD
        case 0x30: return m.haste(power);                                          // HASTE
        case 0x31: return shot(bonus + twice, 18, 0x44);                           // MIND STRIKE
        case 0x32: return shot(bonus + 50, 20, 0x29);                              // DEATH
        case 0x34: return shot(bonus + (power < 7 ? 8 : 3 * power - 10), 8, 0x1C, kFire, 1);  // PESTILENCE
        case 0x35: return heal(w, choices, 1, kCure);                              // CURE WOUNDS
        case 0x37: return shot(bonus + 40, 0, 0x09);                               // CHANT OF DOOM
        case 0x38: return m.shield_all(1, 4);                                      // SHADOW SHIELD
        case 0x39: return shot(bonus + 5, 70, 0x3E);                               // ICE STRIKE
        case 0x3A: return shot(2 * twice + bonus + 10, 30, 0x26);                  // BLAST OF COLD
        case 0x3B: return shot(bonus + 10, 100, 0x26, kQuake, 1);                  // QUAKE
        default: return bonus;
        }
    };
    bool ready = true;
    if ((square_type(square_at(s, s.u16(var::PartyX), s.u16(var::PartyY))) & kSquareSpellFails) != 0) {
        m.fail(kSpellFailed, 1);
        ready = false;
    }
    const int result = ready ? cast() : 1;
    if (result == 0) return;
    // S1+0x4876 (gewirkt) und S1+0x4960
    if (result > 0) m.forget_cast_spell();
    const bool slide = result > 1 || result < -1;
    choices.done(m.mode() == 1, slide);
    if (!slide) {
        m.flip();
        w.call(Open::CopySheet);
    }
    if (result > 0) adjust_vitals(w, active, -6, -1, -2);
}

int wand_spell(const World& w, const Choices& choices, int charge, int power) {
    const Magic m(w, &choices);
    switch (charge) {
    case 0x03: case 0x04: case 0x05: return raise_dead(w, choices);
    case 0x06: case 0x07: case 0x08: return m.remove_glyph(power);
    case 0x09: case 0x0A: case 0x0B: return heal(w, choices, 2, kCure);
    case 0x0C: case 0x0D: case 0x0E: return m.detect_traps(power);
    case 0x10: case 0x11: case 0x12: return m.cure(who::Poison);
    case 0x13: return bolt(w, {10, 100, 0x26, kQuake, 1});
    case 0x14: case 0x15: case 0x16: return m.remove_trap();
    case 0x17: case 0x18: case 0x19: return m.stone_to_flesh();
    case 0x1A: case 0x1B: case 0x1C: return m.protect_mind();
    case 0x1D: case 0x1E: return m.teleport();
    default: return dispel_magic(w, power);
    }
}

}  // namespace bc
