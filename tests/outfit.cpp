#include "outfit.h"

#include <algorithm>
#include <stdexcept>

#include "core/characters.h"
#include "core/events.h"
#include "core/items.h"
#include "core/objects.h"

namespace bc {
namespace {
constexpr int kPeople = 4, kGroups = 3, kSlots = 6, kPouches = 4;  // der fuenfte Behaelter ist die Truhe
constexpr int kStatBonus = -0x7D1A, kSlotKinds = -0x7FFE;
constexpr int kPair = 0x2A, kHand = 0xFE, kAnything = 0xFE, kNothing = 0xFF, kNoSpell = 0xFF;
constexpr int kShield = 8, kPotion = 5, kFood = 0xE, kPage = 0xC, kSmallBag = 0x13, kTool = 0x29, kTablet = 0x30;
constexpr int kTrunkA = 0x1A, kTrunkB = 0xAA, kTrueSight = 0xC0;
constexpr std::array kArtifacts{0x21, 0x47, 0xBB, 0xE5};

struct Candidate {
    std::uint16_t id;                 // 0 = erst noch anlegen
    const ItemRecord* record;
};

class Outfitter {
public:
    Outfitter(const World& world, const Finds& finds) : w(world), s(world.state), finds_(finds) {}

    std::vector<std::string> run() {
        for (const std::uint16_t id : finds_.held) pool_.push_back({id, nullptr});
        for (const ItemRecord& r : finds_.spare) pool_.push_back({0, &r});
        // Gegenstand 0x2C am Mauszeiger, Hand bereit, Schlag und Trefferanzeige vorbei: Reste der Pruefpartie
        for (const int event : {0x0B, 0x14, 0x15, 0x16}) cancel_events(s, static_cast<std::uint8_t>(event), kAnyValue, kAnyValue, kAnyValue);
        for (int k = 0; k < kPeople; ++k) undress(k);
        for (int k = 0; k < kPeople; ++k) grow(k), learn(k);
        for (int group = 0; group < kGroups; ++group)
            for (int slot = 0; slot < kSlots; ++slot)
                for (const int k : {0, 1, 3, 2}) wear(k, group, slot);
        bags();
        pack();
        return std::move(out_);
    }

private:
    int u8(const Candidate& c, int at) const { return c.id != 0 ? s.u8(object_address(c.id) + at) : (*c.record)[static_cast<std::size_t>(at)]; }
    int u16(const Candidate& c, int at) const { return u8(c, at) << 8 | u8(c, at + 1); }
    int type(const Candidate& c) const { return u8(c, object::Type); }
    bool allowed(const Candidate& c, int k) const { return ((1 << s.u16(character_address(k) + who::Class)) & u8(c, 4)) != 0; }

    std::uint16_t make(const Candidate& c) {
        if (c.id != 0) return s.set16(object_address(c.id) + object::Next, 0), c.id;
        const std::uint16_t id = allocate_object(s);
        if (id == 0) throw std::runtime_error("kein Datensatz mehr frei");
        for (int i = 0; i < object::Size; ++i) s.set8(object_address(id) + i, (*c.record)[static_cast<std::size_t>(i)]);
        return id;
    }

    void undress(int k) {
        const int at = character_address(k);
        const auto give_back = [&](int place) {
            const std::uint16_t id = s.u16(place);
            s.set16(place, 0);
            if (id != 0) pool_.push_back({id, nullptr});
            return id;
        };
        for (int group = 0; group < kGroups; ++group)
            for (int slot = 0; slot < kSlots; ++slot) apply_item(w, k, group, slot, Equip::Off), give_back(at + who::Items + 12 * group + 2 * slot);
        for (int i = 0; i <= kPouches; ++i) {
            const std::uint16_t box = give_back(at + who::Pouches + 2 * i);
            if (box == 0) continue;
            for (std::uint16_t in = s.u16(object_address(box) + object::WordC); in != 0; in = s.u16(object_address(in) + object::Next)) pool_.push_back({in, nullptr});
            s.set16(object_address(box) + object::WordC, 0);
        }
        s.set32(at + who::Load, 0);
        s.set8(at + who::OpenPouch, 0xFF);
    }

    // Tafeln (Typ 0x30) lesen wie in Controls::read_tablet, dann die Lebenspunkte zur Stufe
    void grow(int k) {
        const int at = character_address(k);
        int extra = 0;
        std::erase_if(pool_, [&](const Candidate& c) {
            const int effect = u16(c, object::WordE), amount = u16(c, object::Word10);
            if (type(c) != kTablet || u8(c, object::Value) != k || effect > 6) return false;
            if (effect == 5) {
                const int level = s.u8(at + who::Level);
                s.set32(at + who::Experience, s.u32(at + who::Experience) + (1u << (level + 7)));
                s.set8(at + who::Level, static_cast<std::uint8_t>(level + 1));
            } else if (effect == 6) {
                extra += amount;
            } else {
                for (const int field : {who::Stats, who::Strength}) s.set8(at + field + effect, static_cast<std::uint8_t>(s.u8(at + field + effect) + amount));
            }
            return true;
        });
        // Je Stufe Zufall(9) + 7 + Zuschlag; hier der Mittelwert
        const int bonus = static_cast<std::int16_t>(s.u16(kStatBonus + 2 * s.u8(at + who::Stats + 3)));
        const int health = finds_.health + extra + (s.u8(at + who::Level) - 1) * (11 + bonus);
        for (const int field : {who::Health, who::HealthMax}) s.set16(at + field, static_cast<std::uint16_t>(health));
        s.set16(at + who::Food, 5000), s.set16(at + who::Water, 5000), s.set16(at + who::Energy, 10000);
        for (const int field : {who::Poison, who::Disease, who::HurtCount, who::BusyMask}) s.set8(at + field, 0);
        note(k, "Stufe " + std::to_string(s.u8(at + who::Level)) + ", " + std::to_string(health) + " Lebenspunkte");
    }

    // Zauberseiten lernen wie Controls::learn_page, dann fuenf Zauber bereit machen
    void learn(int k) {
        if (k == 0) return;
        const int at = character_address(k), first = s.u8(at + who::FirstPage);
        const auto entry = [](int page) { return var::SpellPages + 6 * page; };
        std::erase_if(pool_, [&](const Candidate& c) {
            if (type(c) != kPage || u16(c, object::WordE) != k) return false;
            int open = first, page = first;
            while (open != kNoSpell && s.u8(entry(open) + 1) != 0) open = s.u16(entry(open) + 4);
            while (page != kNoSpell && s.u8(entry(page)) != u16(c, object::WordC)) page = s.u16(entry(page) + 4);
            if (open == kNoSpell || page == kNoSpell || s.u8(entry(page) + 1) != 0) return true;  // kennt sie schon
            s.set8(entry(open) + 1, 1);
            const std::uint8_t number = s.u8(entry(open));
            const std::uint16_t spells = s.u16(entry(open) + 2);
            s.set8(entry(open), s.u8(entry(page))), s.set16(entry(open) + 2, s.u16(entry(page) + 2));
            s.set8(entry(page), number), s.set16(entry(page) + 2, spells);
            return true;
        });
        std::set<int> known;
        for (int page = first; page != kNoSpell; page = s.u16(entry(page) + 4))
            if (s.u8(entry(page) + 1) != 0)
                for (int spell = s.u16(entry(page) + 2); spell != kNoSpell; spell = s.u8(var::SpellBook + 8 * spell + 7)) known.insert(spell);
        // Heilen und Angriff zuerst, dann Licht; Nummern wie in cast_spell
        static constexpr std::array<std::array<int, 10>, 3> kWanted{{{9, 3, 11, 39, 7, 38, 1, 5, 0, 13},
                                                                     {16, 17, 14, 47, 49, 23, 12, 13, 15, 22},
                                                                     {31, 59, 30, 57, 29, 53, 28, 33, 32, 25}}};
        int slot = 0;
        for (int i = 0; i < 5; ++i) s.set8(at + who::Prepared + i, kNoSpell);
        for (const int spell : kWanted[static_cast<std::size_t>(k - 1)])
            if (slot < 5 && known.contains(spell) && s.u8(var::SpellBook + 8 * spell + 6) <= s.u8(at + who::Level))
                s.set8(at + who::Prepared + slot++, static_cast<std::uint8_t>(spell));
        note(k, std::to_string(known.size()) + " Zauber bekannt, " + std::to_string(slot) + " bereit");
    }

    // ---- Anziehen ----

    // Mittlerer Schaden, Tabelle wie in combat.cpp (S1+0xBDE8)
    int weapon_score(const Candidate& c, int k) const {
        const auto mean = [](int gfx) {
            switch (gfx) {
            case 0x02: case 0x88: return 9;
            case 0x03: case 0x89: case 0x8A: case 0x8B: return 14;
            case 0x07: case 0x8D: case 0x8E: case 0x8F: return 9;
            case 0x21: case 0x47: return 27;
            case 0x87: case 0x90: return 7;
            case 0x8C: case 0xA4: return 10;
            case 0x85: case 0x86: return 60;  // DOOM HAMMER, STONE MACE: re/notes/kampf.md
            case 0x01: case 0x06: case 0x59: return 5;
            default: return 0;
            }
        };
        const int base = mean(u16(c, object::Gfx));
        return base == 0 ? 0 : base + 2 * static_cast<std::int16_t>(u16(c, object::WordC)) + enchantment(c, k);
    }

    int enchantment(const Candidate& c, int k) const {
        if (u8(c, object::Value) == 0) return 0;
        const int effect = u16(c, object::WordE), amount = static_cast<std::int16_t>(u16(c, object::Word10));
        if (effect <= 9) return amount < 0 ? -200 : effect == 5 ? 4 : 3 * amount;
        if (effect == 0x14) return 10 * amount;
        if (effect == 0x18) return !finds_.water ? 3 : s.u8(character_address(k) + who::WaterSafe) == 0 ? 300 : 0;  // atmet unter Wasser
        if (effect == 0x1A) return 15;
        return effect == 0x1D || effect > 0x22 ? 0 : 5;
    }

    // Zauberstab, der ein Geschoss wirft, fuer die hintere Reihe
    int wand_score(const Candidate& c) const {
        const int effect = u16(c, object::WordE) - 0x80;
        if (type(c) != kTool || u8(c, object::Value) == 0) return 0;
        return effect == 3 || effect == 5 || effect == 7 || effect == 8 ? 50 + u8(c, object::Value) % 50 : 0;
    }

    int score(const Candidate& c, int k, int group, int slot) const {
        const int fits = s.u8(kSlotKinds + 6 * group + slot), t = type(c);
        if (!allowed(c, k) || fits == kNothing) return 0;
        if (fits == kHand) {
            if (slot == 3) return t == kShield ? 10 * u16(c, object::WordC) + enchantment(c, k) : 0;
            return std::max(t <= 3 ? weapon_score(c, k) : 0, k >= 2 ? wand_score(c) : 0);
        }
        return t == fits ? 10 * u16(c, object::WordC) + enchantment(c, k) : 0;
    }

    void wear(int k, int group, int slot) {
        if (s.u8(kSlotKinds + 6 * group + slot) == kPair && slot == 3) return;
        const int at = character_address(k);
        auto best = pool_.end();
        int most = 0;
        for (auto it = pool_.begin(); it != pool_.end(); ++it)
            if (const int now = score(*it, k, group, slot); now > most && !too_heavy(k, *it)) most = now, best = it;
        if (best == pool_.end()) return;
        const std::uint16_t id = make(*best);
        pool_.erase(best);
        change_load(w, k, id, 0);
        s.set16(at + who::Items + 12 * group + 2 * slot, id);
        apply_item(w, k, group, slot, Equip::On);
        note(k, "traegt " + finds_.name(id));
    }

    // ein Viertel der Kraft bleibt fuer das Gepaeck
    int room(int k, int percent) const { return s.u8(character_address(k) + who::Strength) * 10 * percent - static_cast<int>(s.u32(character_address(k) + who::Load)); }
    bool too_heavy(int k, const Candidate& c) const { return u16(c, 8) > room(k, 75); }

    // ---- Taschen ----

    int width(const Candidate& c) const { return u16(c, object::Word10); }
    bool trunk(const Candidate& c) const { return u16(c, object::Gfx) == kTrunkA || u16(c, object::Gfx) == kTrunkB; }
    bool precious(const Candidate& c) const {
        const int gfx = u16(c, object::Gfx);
        if (c.id != 0 && finds_.important.contains(c.id)) return true;
        return (type(c) == kTablet && u16(c, object::WordE) >= 10) || gfx == kTrueSight || std::ranges::find(kArtifacts, gfx) != kArtifacts.end();
    }

    void bags() {
        for (int i = 0; i < kPouches; ++i)
            for (int k = 0; k < kPeople; ++k) {
                auto best = pool_.end();
                for (auto it = pool_.begin(); it != pool_.end(); ++it)
                    if (type(*it) == kSmallBag && u8(*it, object::Value) == kAnything && !precious(*it) && (best == pool_.end() || width(*it) > width(*best))) best = it;
                if (best == pool_.end()) return;
                const std::uint16_t id = make(*best);
                pool_.erase(best);
                change_load(w, k, id, 0);
                s.set16(character_address(k) + who::Pouches + 2 * i, id);
            }
    }

    bool store(int k, const Candidate& c, int percent) {
        if (u16(c, 8) > room(k, percent)) return false;
        const int at = character_address(k);
        if (trunk(c)) {
            if (s.u16(at + who::Pouches + 2 * kPouches) != 0) return false;
            const std::uint16_t id = make(c);
            if (!change_load(w, k, id, 0)) return false;
            s.set16(at + who::Pouches + 2 * kPouches, id);
            return true;
        }
        for (int i = 0; i <= kPouches; ++i) {  // auch die Truhe, wenn sie genau solche Dinge aufnimmt (Idole)
            const std::uint16_t box = s.u16(at + who::Pouches + 2 * i);
            if (box == 0) continue;
            if (const int only = s.u8(object_address(box) + object::Value); only != kAnything && only != type(c)) continue;
            const int b = object_address(box), wide = s.u16(b + object::Word10);
            std::set<int> used;
            for (std::uint16_t in = s.u16(b + object::WordC); in != 0; in = s.u16(object_address(in) + object::Next)) used.insert(s.u8(object_address(in) + object::Slot));
            int slot = 0;
            while (slot < 16 && ((slot & 7) >= wide || used.contains(slot))) ++slot;
            if (slot == 16) continue;
            const std::uint16_t id = make(c);
            if (!fits_inside(w, box, id, 0) || !change_load(w, k, id, 0)) {
                if (c.id == 0) free_object(s, id);
                continue;
            }
            s.set16(object_address(id) + object::Next, s.u16(b + object::WordC));
            s.set8(object_address(id) + object::Slot, static_cast<std::uint8_t>(slot));
            s.set16(b + object::WordC, id);
            return true;
        }
        return false;
    }

    void pack() {
        int turn = 0;
        const auto put = [&](const Candidate& c, int percent) {
            for (int i = 0; i < kPeople; ++i)
                if (store((turn + i) % kPeople, c, percent)) {
                    turn = (turn + i + 1) % kPeople;
                    return true;
                }
            return false;
        };
        int important = 0, handy = 0;
        std::ranges::stable_partition(pool_, [&](const Candidate& c) { return trunk(c); });
        std::set<const Candidate*> stored;
        for (const Candidate& c : pool_)
            if (precious(c)) {
                stored.insert(&c);
                if (put(c, 100)) ++important;
                else out_.push_back("FEHLT: " + finds_.name(make(c)));
            }
        // Vorrat: Art, Bildnummer (-1 = jede), Anzahl
        struct Want { int type, gfx, count; };
        const std::array<Want, 14> kWants{{{kPotion, 0x17, finds_.water ? 8 : 2}, {kPotion, 0x64, 4}, {kPotion, 0x18, 3}, {kPotion, 0x16, 3}, {kPotion, 0x62, 2},
                                           {0x26, 0xC, 2}, {kTablet, -1, 4}, {kPotion, 0x12, 2}, {kTool, -1, 8}, {kFood, 0x15, 4}, {kPotion, 0x63, 2}, {kPotion, 0x19, 1}, {kFood, -1, 3}, {4, 0xD, 4}}};
        for (const Want& want : kWants) {
            int left = want.count;
            for (const Candidate& c : pool_) {
                if (left == 0) break;
                if (stored.contains(&c) || type(c) != want.type || (want.gfx >= 0 && u16(c, object::Gfx) != want.gfx)) continue;
                if (put(c, 80)) --left, ++handy, stored.insert(&c);
            }
        }
        out_.push_back("Gepaeck: " + std::to_string(important) + " Aufgabenstuecke, " + std::to_string(handy) + " Vorraete");
    }

    // ---- Meldungen ----

    void note(int k, const std::string& what) { out_.push_back("Figur " + std::to_string(k + 1) + ": " + what); }

    const World& w;
    GameState& s;
    const Finds& finds_;
    std::vector<Candidate> pool_;
    std::vector<std::string> out_;
};
}  // namespace

void spend_points(GameState& s) {
    // Reihenfolge der Werte: Kraft, Weisheit, Intelligenz, Konstitution, Geschick
    struct Goal { int stat, value; };
    constexpr std::array<std::array<Goal, 4>, kPeople> kGoals{{{{{0, 18}, {3, 18}, {4, 20}, {0, 20}}}, {{{1, 18}, {3, 17}, {0, 16}, {4, 20}}},
                                                               {{{2, 18}, {3, 17}, {4, 18}, {0, 12}}}, {{{1, 18}, {3, 18}, {4, 18}, {0, 12}}}}};
    for (int k = 0; k < kPeople; ++k) {
        const int at = character_address(k);
        int left = 25;
        for (const Goal& goal : kGoals[static_cast<std::size_t>(k)]) {
            const int now = s.u8(at + who::Stats + goal.stat), more = std::clamp(goal.value - now, 0, left);
            left -= more;
            for (const int field : {who::Stats, who::Strength}) s.set8(at + field + goal.stat, static_cast<std::uint8_t>(s.u8(at + field + goal.stat) + more));
            if (goal.stat != 4) continue;
            const int armour = s.u16(kStatBonus + 2 * (now + more)) - s.u16(kStatBonus + 2 * now);
            for (const int field : {who::Armour, who::ArmourBase}) s.set8(at + field, static_cast<std::uint8_t>(s.u8(at + field) + armour));
        }
    }
}

std::vector<std::string> outfit(const World& world, const Finds& finds) { return Outfitter(world, finds).run(); }

}  // namespace bc
