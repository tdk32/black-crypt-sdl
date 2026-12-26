#include "core/monster_ai.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <stdexcept>
#include <utility>

#include "core/actions.h"
#include "core/characters.h"
#include "core/combat.h"
#include "core/events.h"
#include "core/monsters.h"
#include "core/objects.h"
#include "core/sound.h"
#include "formats/hunk.h"

namespace bc {
namespace {

constexpr int kScripts = -0x6EB4;       // Zeiger auf die Skripte
constexpr int kMorphScript = -0x708E;   // Skript 5: verschlingt eine Figur (Bild 0x80B7, danach 0x80B8)
constexpr int kPrisons = -0x7DB2;       // je Figur x und y ihres Kerkerfelds
constexpr int kResistance = -0x7D1A;
constexpr int kTaunts = -0x7848;        // Zeiger auf Texte
constexpr int kNobody = 4;              // Figur 4 gibt es nicht
constexpr int kEater = 0x80B7, kFedEater = 0x80B8, kAmbusher = 0x80B9;

std::int16_t s16(const GameState& s, int at) { return static_cast<std::int16_t>(s.u16(at)); }
std::int8_t s8(const GameState& s, int at) { return static_cast<std::int8_t>(s.u8(at)); }
void add8(GameState& s, int at, int d) { s.set8(at, static_cast<std::uint8_t>(s.u8(at) + d)); }
void add16(GameState& s, int at, int d) { s.set16(at, static_cast<std::uint16_t>(s.u16(at) + d)); }

enum class Outcome { Acted, Turned, Lost };  // Turned: nur gedreht, naechster Zug frueher; Lost: kein Weg, Monster schlaeft ein

struct Pair { int first = kNobody, second = kNobody; };

class Monster {
public:
    Monster(const World& world, std::uint16_t id, int x, int y)
        : w(world), s(world.state), id_(id), o(object_address(id)), b(body_address(world.state, id)), x_(x), y_(y) {}

    void act();
    void animate(int phase);

private:
    int px() const { return s.u16(var::PartyX); }
    int py() const { return s.u16(var::PartyY); }
    int gfx() const { return s.u16(o); }
    std::uint8_t traits() const { return s.u8(o + monster::Traits); }
    std::uint8_t skills() const { return s.u8(o + monster::Skills); }
    int quarter() const { return s.u8(b + body::Quarter); }
    int facing() const { return s.u8(b + body::Facing); }
    int wanted() const { return s.u8(b + body::Wanted); }
    int tries() const { return traits() >> 2 & 3; }
    int power() const { const int p = static_cast<std::uint16_t>(s16(s, b + body::HealthMax) / 10); return std::max(1, p); }
    void redraw() const { redraw_if_seen(s, x_, y_); }
    void distance(int d) const { s.set8(b + body::Distance, static_cast<std::uint8_t>(d)); }
    void turn_to(int dir) const { s.set8(b + body::Wanted, static_cast<std::uint8_t>(dir)); }
    void schedule(int type, int ticks, int phase = 0) const {
        schedule_event(s, {static_cast<std::uint8_t>(type), s.u32(var::Tick) + static_cast<std::uint32_t>(ticks), static_cast<std::uint8_t>(x_),
                           static_cast<std::uint8_t>(y_), static_cast<std::uint8_t>(phase), 0, id_});
    }

    void cry(bool walking) const;                         // +0x825C
    void show_step() const;                               // Ansicht sofort zeigen, wenn sie sich geaendert hat
    void open_door(int x, int y) const;                   // +0x9056
    void escape_routes(int to_x, int to_y) const;         // +0x8D7E
    void choose_route() const;                            // +0x937A
    void remember_party() const;
    Outcome step();                                       // +0x9116
    Outcome chase();                                      // +0x940C
    Outcome retreat(bool silent);                         // +0x9626
    Outcome approach(int way);                            // +0xA664
    Outcome assault(int way, bool turns, bool& done);     // +0x9D28
    Pair targets(int dir) const;                          // +0x96E8
    int target(int dir) const;                            // +0x97F0
    void touch(int kind, int dir);                        // +0x98A8
    void cast(int dir, int spell);                        // 2 bis 10 Geschosse, 11 laehmen, sonst touch
    bool hit(int dir);                                    // false = niemand in Reichweite
    void steal() const;                                   // +0xA906
    void jump_at_party();
    void teleport(int x, int y);
    void move_to(int x, int y);

    const World& w;
    GameState& s;
    std::uint16_t id_;
    int o, b;
    int x_, y_;
};

void Monster::cry(bool walking) const {
    if (s.u16(var::Resting) == 2) return;
    const Loudness l = loudness_at(s, x_, y_);
    const Open what = walking ? Open::MonsterStep : Open::MonsterCry;
    w.call(what, {gfx() & 0xFF, l.right, 2});
    w.call(what, {gfx() & 0xFF, l.left, 3});
}

void Monster::show_step() const {
    if (s.u8(var::RedrawView) == 0) return;
    w.call(Open::DrawView, {1});
    w.call(Open::WipeView, {1});
    s.set8(var::RedrawView, 0);
}

void Monster::open_door(int x, int y) const {
    const int door = object_address(find_object(s, x, y, 0x11));
    const std::uint8_t before = s.u8(var::RedrawView);
    s.set8(var::RedrawView, 0);
    redraw_if_seen(s, x, y);
    const bool seen = s.u8(var::RedrawView) != 0;
    if (seen) {
        refresh_screen(w);
        s.set16(door + object::WordE, 1);
        w.call(Open::DrawView, {1});
    } else {
        s.set8(var::RedrawView, before);
        s.set16(door + object::WordE, 1);
    }
    w.sound_at(0, x, y);
    if (seen) w.call(Open::WipeView, {0});
}

void Monster::escape_routes(int to_x, int to_y) const {
    const int q = quarter();
    const auto figure = static_cast<std::uint16_t>(gfx());
    s.set32(var::PathDirections, 0);
    s.set8(var::PathResult, 3);
    s.set8(var::PathBits, 0);
    s.set8(var::PathCount, 0);
    for (int dir = 0; dir < 4; ++dir) {
        const bool front = q == dir || ((q + 3) & 3) == dir;
        bool open = false;
        if (q != kWholeSquare && !front) {  // im eigenen Feld nach vorn ruecken
            const int side = ((q + 1) & 3) == dir ? (q + 1) & 3 : (q + 3) & 3;
            open = (occupied_quarters(s, x_, y_, figure) & (1 << side)) == 0;
        } else {
            if ((square_walls(square_at(s, x_, y_)) & (1 << dir)) != 0) continue;
            const Offset d = facing_offset(dir);
            const int x = x_ + d.x, y = y_ + d.y;
            if (x == to_x && y == to_y) continue;
            const int closed = blocked(s, x, y, traits(), skills(), 1);
            const int others = occupied_quarters(s, x, y, figure);
            const int side = q == dir ? (q + 3) & 3 : (q + 1) & 3;
            const bool full = q == kWholeSquare ? others != 0 : (others & (1 << side)) != 0;
            open = closed == 0 && !full;
        }
        if (!open) continue;
        s.set8(var::PathResult, 2);
        s.set8(var::PathBits, static_cast<std::uint8_t>(s.u8(var::PathBits) | 1 << dir));
    }
    const auto list = [&](int bits) {
        for (int dir = 0; dir < 4; ++dir) {
            if ((bits & (1 << dir)) == 0) continue;
            s.set8(var::PathDirections + s.u8(var::PathCount), static_cast<std::uint8_t>(dir));
            add8(s, var::PathCount, 1);
        }
    };
    if (s.u8(var::PathResult) != 3) list(s.u8(var::PathBits));
    s.set8(var::PathLength, static_cast<std::uint8_t>(std::abs(px() - x_) + std::abs(py() - y_)));
}

void Monster::choose_route() const {
    const int count = s.u8(var::PathCount);
    int way = -1;
    for (int i = 0; i < count; ++i)
        if (s.u8(var::PathDirections + i) == facing()) way = facing();  // am liebsten geradeaus
    if (way < 0) way = s.u8(var::PathDirections + s.random.below16(static_cast<std::uint16_t>(count)));
    turn_to(way);
}

void Monster::remember_party() const {
    distance(s.u8(var::PathLength));
    s.set16(b + body::TargetX, s.u16(var::PartyX));
    s.set16(b + body::TargetY, s.u16(var::PartyY));
}

void Monster::move_to(int x, int y) {
    unlink_object(s, id_, x_, y_);
    x_ = x, y_ = y;
    link_object(s, id_, x_, y_);
    redraw();
}

Outcome Monster::step() {
    const bool slow = (traits() & 0x20) != 0;  // muss sich erst drehen
    if (wanted() == kNoTurn) return Outcome::Acted;
    if (facing() != wanted() && slow) {
        if (((facing() + 4 - wanted()) & 3) != 2) s.set8(b + body::Facing, static_cast<std::uint8_t>(wanted()));
        else s.set8(b + body::Facing, static_cast<std::uint8_t>((facing() + (s.random.next() <= 0x7F ? 3 : 1)) & 3));
        redraw();
        return Outcome::Turned;
    }
    s.set8(b + body::Facing, static_cast<std::uint8_t>(wanted()));
    const int dir = facing(), q = quarter();
    bool leaves = true;
    if (q != kWholeSquare) {
        const bool right = ((q + 1) & 3) == dir, back = ((q + 2) & 3) == dir;
        const int to = right ? q + 1 : back || q == dir ? q + 3 : q + 1;
        leaves = !right && !back;
        if (!leaves && blocked(s, x_, y_, traits(), skills(), 2) == 2) open_door(x_, y_);
        s.set8(b + body::Quarter, static_cast<std::uint8_t>(to & 3));
    }
    redraw();
    if (!leaves) return Outcome::Acted;
    const Offset d = facing_offset(dir);
    const int x = x_ + d.x, y = y_ + d.y;
    if (x == px() && y == py()) return Outcome::Acted;
    int closed = blocked(s, x, y, traits(), skills(), 2);
    if (closed == 2 && quarter() == kWholeSquare) {
        open_door(x, y);
        closed = 0;
    }
    if (closed != 1) move_to(x, y);
    return Outcome::Acted;
}

Outcome Monster::chase() {
    if (wanted() == kNoTurn || facing() == wanted()) {
        find_path(s, id_, x_, y_, px(), py());
        if (s.u8(var::PathResult) == 3) return Outcome::Lost;
        if (s.u8(b + body::Awake) == 1) remember_party();
        const int toward = s.u8(var::PathBits);
        escape_routes(px(), py());
        const int all = s.u8(var::PathBits);
        const int away = (all & ~toward) != 0 ? all & ~toward : all;  // moeglichst nicht auf die Gruppe zu
        if (s.u8(var::PathResult) != 3) {
            s.set8(var::PathCount, 0);
            for (int dir = 0; dir < 4; ++dir) {
                if ((away & (1 << dir)) == 0) continue;
                s.set8(var::PathDirections + s.u8(var::PathCount), static_cast<std::uint8_t>(dir));
                add8(s, var::PathCount, 1);
            }
            choose_route();
        } else {
            distance(s.u8(var::PathLength));
            turn_to(kNoTurn);
        }
    }
    const Outcome result = step();
    cry(true);
    return result;
}

Outcome Monster::retreat(bool silent) {
    escape_routes(px(), py());
    if (s.u8(b + body::Awake) == 1) remember_party();
    if (s.u8(var::PathResult) == 3) {
        distance(s.u8(var::PathLength));
        turn_to(kNoTurn);
        return Outcome::Acted;
    }
    choose_route();
    const Outcome result = step();
    if (!silent) cry(true);
    return result;
}

Outcome Monster::approach(int way) {
    if (wanted() == kNoTurn || facing() == wanted()) {
        find_path(s, id_, x_, y_, px(), py());
        if (s.u8(var::PathResult) == 3) {  // nicht zu erreichen: dorthin, wo sie zuletzt war
            distance(s.u8(var::PathLength));
            s.set8(b + body::Awake, 2);
            find_path(s, id_, x_, y_, s.u16(b + body::TargetX), s.u16(b + body::TargetY));
            if (s.u8(var::PathResult) != 2) return Outcome::Lost;
        } else {
            s.set8(b + body::Awake, 1);
            remember_party();
        }
        const int first = s.u8(var::PathDirections);
        bool done = false;
        if (s.u8(var::PathResult) == 1 && ((traits() & 0x20) == 0 || facing() == first)) {
            turn_to(kNoTurn);
            s.set8(b + body::Facing, static_cast<std::uint8_t>(first));
            const Outcome result = assault(way, true, done);
            redraw();
            return result;
        }
        const int dx = px() - x_, dy = py() - y_;
        if ((dx == 0 || dy == 0) && std::abs(dx) + std::abs(dy) < 4 && (skills() & 4) != 0 && s.u8(b + body::Awake) == 1) {
            const Outcome result = assault(way, false, done);
            if (done) return result;
        }
        choose_route();
    }
    const Outcome result = step();
    cry(true);
    return result;
}

Pair Monster::targets(int dir) const {
    const auto at = [&](int place) { return static_cast<int>(s.u16(var::Order + 2 * (place & 3))); };
    const int side = dir + 4 - s.u16(var::Facing);
    const auto pick = [&](int near, int behind) { return is_alive(s, at(near)) ? at(near) : is_alive(s, at(behind)) ? at(behind) : kNobody; };
    return {pick(side + 3, side + 4), pick(side + 2, side + 5)};
}

int Monster::target(int dir) const {
    const Pair t = targets(dir);
    const int q = quarter();
    if (q != kWholeSquare) return q == dir ? t.first : ((q + 3) & 3) == dir ? t.second : kNobody;
    if (t.first == kNobody) return t.second;
    if (t.second == kNobody) return t.first;
    return s.random.below16(2) == 0 ? t.first : t.second;
}

void Monster::touch(int kind, int dir) {
    int k = target(dir);
    if (k == kNobody) return;
    redraw();
    s.set8(b + body::Pose, 1);
    cry(false);
    refresh_screen(w);
    schedule(5, 2);
    const auto person = [&](int field) { return character_address(k) + field; };
    if (s.random.below8(100) < static_cast<std::uint16_t>(s8(s, person(who::Bonus69)))) return;
    if (s.u8(person(who::ArmourBuffs + 1)) != 0 && s.random.below8(100) > 50) return;
    switch (kind) {
    case 12: {  // verschlingt eine Figur ganz und nimmt ihre Gestalt an
        if (gfx() != kEater) return;
        Pair t = targets(dir);
        if (s.random.below16(100) > 50) std::swap(t.first, t.second);
        const auto edible = [&](int who) { return who != kNobody && s.u8(character_address(who) + who::StatusBuff8F) == 0; };
        k = edible(t.first) ? t.first : edible(t.second) ? t.second : kNobody;
        if (k == kNobody) return;
        const std::uint16_t remains = make_remains(s, k);
        s.set16(object_address(remains) + object::Next, s.u16(o + monster::Loot));
        s.set16(o + monster::Loot, remains);
        damage_character(w, k, s.u16(person(who::Health)), 4, false);
        s.set16(o, kFedEater);
        s.set16(b + body::HealthMax, 150);
        s.set16(o + monster::Health, 150);
        s.set8(kMorphScript, 0x15);
        s.set16(kMorphScript + 4, 10);
        redraw();
        refresh_screen(w);
        return;
    }
    case 13: {  // sperrt eine Figur ein
        if (s.u8(person(who::PrisonSafe)) != 0) return;
        damage_character(w, k, s.u16(person(who::Health)), 4, false);
        const int prison = object_address(find_object(s, s.u8(kPrisons + 2 * k), s.u8(kPrisons + 2 * k + 1), 0x2F));
        s.set16(prison + object::WordE, static_cast<std::uint16_t>(k));
        s.set16(prison + object::WordA, 0);
        redraw();
        refresh_screen(w);
        return;
    }
    case 14:
        if (s.u8(person(who::DiseaseSafe)) != 0) return;
        if (static_cast<std::uint16_t>(s.random.below16(20) + 20 - s16(s, kResistance + 2 * s8(s, person(who::Stats + 3)))) <= 30) return;
        add8(s, person(who::Disease), 1);
        return damage_character(w, k, static_cast<std::uint16_t>(s.random.below16(10) + 1), 6, true);
    case 15:
        if (s.u8(person(who::PoisonSafe)) != 0) return;
        add8(s, person(who::Poison), 1);
        return damage_character(w, k, static_cast<std::uint16_t>(s.random.below16(10) + 1), 5, true);
    default: return;
    }
}

void Monster::cast(int dir, int spell) {
    if (spell == 11) {
        hold_party(w, 0x12);
        add8(s, o + monster::Charges, -1);
        return;
    }
    if (spell > 11) return touch(spell, dir);
    struct Bolt { int least, range, picture, shield; };
    constexpr std::array<Bolt, 9> kBolts{{{2, 4, 6, 12}, {4, 7, 6, 12}, {5, 11, 6, 12}, {10, 16, 6, 12}, {20, 31, 6, 12},
                                         {2, 4, 7, 11}, {4, 7, 7, 11}, {10, 16, 7, 11}, {20, 31, 7, 11}}};
    const Bolt& bolt = kBolts.at(static_cast<std::size_t>(spell - 2));
    redraw();
    s.set8(b + body::Pose, 1);
    cry(false);
    refresh_screen(w);
    const auto effect = [&](int picture) { w.call(Open::ShowSpell, {picture, 0, 0, 0, s.u16(var::OnWater)}); };
    if (facing() == ((s.u16(var::Facing) + 2) & 3)) effect(0x23);  // kommt von vorn: das Geschoss ist zu sehen
    effect(bolt.picture);
    const Pair t = targets(dir);
    for (const int k : {t.first, t.second}) {
        if (k == kNobody) continue;
        s.random.below16(100);  // zieht das Original, ohne es zu verwenden
        // Auch bei der zweiten Figur zaehlt hier der Schutz der ersten, so im Original
        if (s.u8(character_address(t.first) + who::ArmourBuffs + 1) != 0 && s.random.below8(100) <= 50) continue;
        const int person = character_address(k);
        if (s.u8(person + who::ArmourBuffs + bolt.shield) != 0) continue;
        if (s.random.below8(100) < static_cast<std::uint16_t>(s8(s, person + who::Bonus69))) continue;
        damage_character(w, k, static_cast<std::uint16_t>(s.random.below16(static_cast<std::uint16_t>(bolt.range)) + bolt.least + power()), 4, true);
    }
    redraw();
    s.set8(b + body::Pose, 0);
    refresh_screen(w);
}

bool Monster::hit(int dir) {
    const int k = target(dir);
    if (k == kNobody) return false;
    redraw();
    s.set8(b + body::Pose, 1);
    cry(false);
    schedule(5, 2);
    const int need = std::clamp(s8(s, character_address(k) + who::Armour) + 8 - ((power() - 1) >> 1) - tries(), 2, 20);
    if (s.random.below8(20) + 1 >= need)
        damage_character(w, k, static_cast<std::uint16_t>(s.random.below16(static_cast<std::uint16_t>(4 * power())) + power()), 4, true);
    return true;
}

Outcome Monster::assault(int way, bool turns, bool& done) {
    done = false;
    const int dx = px() - x_, dy = py() - y_, ax = std::abs(dx), ay = std::abs(dy), far = ax + ay;
    const bool straight = dx == 0 || dy == 0;
    if (ax == ay) return Outcome::Acted;
    const int dir = ax > ay ? (dx > 0 ? 1 : 3) : dy > 0 ? 0 : 2;
    if (dx >= 4 || dy >= 4) return Outcome::Lost;  // nach Westen und Sueden fehlt die Pruefung im Original
    if (turns && (traits() & 0x20) == 0) s.set8(b + body::Facing, static_cast<std::uint8_t>(dir));
    if (facing() != dir && !turns) return Outcome::Acted;
    if (s.u8(b + body::Awake) == 1) remember_party();
    // Welche Haelfte des Feldes der Schuss nimmt, liest das Original aus einer nie gesetzten Variablen. Beim Schuss selbst
    // steht dort immer 0; vor dem Umdrehen auch anderes (re/notes/kampf.md).
    const auto reaches = [&] { return trace_flight(s, far, x_, y_, dir <= 1 ? 0 : 1, dir).steps == far; };
    if (facing() != dir) {
        if (straight && !reaches()) return Outcome::Lost;
        turn_to(dir);
        const Outcome result = step();
        cry(true);
        done = true;
        return result;
    }
    bool close = (skills() & 2) != 0 && far == 1 && (way == 2 || way == 4);
    bool ranged = (skills() & 4) != 0 && straight && (way == 3 || way == 4 || way == 12);
    if (gfx() == kAmbusher && s.u8(b + body::Counters) == 0) {
        s.set8(b + body::Counters, 1);  // der erste Angriff kommt immer
    } else {
        const bool eater = gfx() == kEater || gfx() == kFedEater;
        if (s.random.next() < static_cast<std::uint16_t>(255 / (tries() + 1) - (eater ? 30 : 0))) return Outcome::Acted;
        if (!close && !ranged) return Outcome::Acted;
        if (s.random.next() < static_cast<std::uint16_t>(255 / (close + ranged + 1) - (gfx() == kFedEater ? 30 : 0))) return Outcome::Acted;
    }
    if (close && ranged && s.random.next() > 0x7F) ranged = false;

    // Eine offene Tafel oder Schriftrolle schliesst sich
    if (const int page = s.u8(var::SheetPage); page >= 1 && page <= 3) {
        s.set8(var::SheetPage, 0);
        if (page == 2) s.set8(var::PanelChanged, 1);
        if (page == 3) w.call(Open::DrawInventory, {1, 0});
        w.call(Open::CloseDialog, {page});
    }
    if (s.u16(var::Resting) != 0) s.set8(var::PanelChanged, 1);

    if (!ranged) {
        done = hit(dir);
        return Outcome::Acted;
    }
    if (!reaches()) return Outcome::Acted;
    // Bit 2 bis 11 Zauber (nur mit Ladungen), 12 bis 15 Beruehrungen (nur auf Tuchfuehlung)
    std::array<int, 16> known{};
    std::size_t count = 0;
    for (int bit = s.u8(o + monster::Charges) != 0 ? 2 : 12; bit <= (far == 1 ? 15 : 11); ++bit)
        if ((s.u16(o + monster::Attacks) & (1 << bit)) != 0) known.at(count++) = bit;
    if (count == 0) return Outcome::Acted;
    int spell = known.at(s.random.below16(static_cast<std::uint16_t>(count)));
    if (gfx() == kEater && far == 1) spell = 12;
    cast(dir, spell);
    done = true;
    return Outcome::Acted;
}

void Monster::steal() const {
    const int k = target(facing());
    if (k == kNobody) return;
    const int person = character_address(k);
    std::uint16_t item = 0;
    for (const int slot : {2, 3}) {
        const int hand = person + who::Items + 2 * slot;
        const std::uint16_t held = s.u16(hand);
        const int type = s.u8(object_address(held) + object::Type);
        if (held == 0 || type == 6 || type == 0x2B || type == 0x26) continue;  // Schluessel, Opfergaben und Gebeine nicht
        apply_item(w, k, 0, slot, Equip::Off);
        s.set16(hand, 0);
        item = held;
        break;
    }
    if (item == 0) return;
    change_load(w, k, 0, item);
    s.set16(object_address(item) + object::Next, s.u16(o + monster::Loot));
    s.set16(o + monster::Loot, item);
    const int mode = s.u16(var::ScreenMode);
    const bool shown = s.u16(var::ShownCharacter) == k;
    if ((mode == 1 || mode == 10) && s.u16(var::Resting) == 0) {
        w.call(Open::DrawPartyPanel, {1, 1});
        s.set8(var::RedrawPanel, 1);
    } else if (mode == 2 && shown) {
        w.call(Open::DrawInventory, {1, 0});
        s.set8(var::RedrawSheet, 1);
    } else if (mode == 4 && shown) {
        w.call(Open::DrawCharacterSheet, {0});
        s.set8(var::RedrawSheet, 1);
    }
}

// Befehl 9: durch die Gruppe hindurch auf die andere Seite, Gesicht zu ihr
void Monster::jump_at_party() {
    refresh_screen(w);
    turn_to(s.u8(var::PathDirections + s.random.below16(s.u8(var::PathCount))));
    s.set8(b + body::Facing, static_cast<std::uint8_t>((wanted() + 2) & 3));
    redraw();
    unlink_object(s, id_, x_, y_);
    const Offset d = facing_offset(wanted());
    x_ = px() + d.x, y_ = py() + d.y;
    redraw();
    if (const std::uint16_t door = find_object(s, x_, y_, 0x11); door != 0 && s.u16(object_address(door) + object::WordE) == 0)
        s.set16(object_address(door) + object::WordE, 1);
    link_object(s, id_, x_, y_);
    redraw();
    turn_to(facing());
    show_step();
    distance(1);
}

void Monster::teleport(int x, int y) {
    refresh_screen(w);
    redraw();
    unlink_object(s, id_, x_, y_);
    show_step();
    x_ = x, y_ = y;
    redraw();
    link_object(s, id_, x_, y_);
    show_step();
    distance(std::abs(px() - y_) + std::abs(py() - y_));  // zweimal y, so im Original
}

void Monster::act() {
    if (gfx() == 0x80C5 && s.u16(var::BossStage) >= 3) s.set16(var::BossStage, 2);
    const int script = monster_script(s, s.u16(o + monster::Script));
    int line = s.u16(b + body::Script);
    Outcome result = Outcome::Acted;
    std::uint32_t wait = 0;
    const int speed = s.u8(o + monster::Speed) & 0x7F;
    for (int guard = 0; wait == 0; ++guard) {
        if (guard > 1000) throw std::runtime_error("Monsterskript ohne Wartezeit");
        const int at = script + 6 * line, code = s.u8(at), number = s.u8(at + 1);
        const std::uint16_t value = s.u16(at + 2), other = s.u16(at + 4);
        const int counter = b + body::Counters + number;
        const auto compare = [&](int what) {  // S1+0xA8BA: Bit 15 groesser, 14 gleich, 13 kleiner
            const int with = value & 0x1FFF;
            line = ((value & 0x8000) != 0 && what > with) || ((value & 0x4000) != 0 && what == with) || ((value & 0x2000) != 0 && what < with) ? other : line + 1;
        };
        switch (code) {
        case 2: case 3: case 4: {  // angreifen; value 1 = vorher hinlaufen
            bool done = false;
            result = value == 1 ? approach(code) : assault(code, true, done);
            ++line;
            break;
        }
        case 5: wait = value; ++line; break;
        case 6: wait = static_cast<std::uint32_t>(speed); ++line; break;
        case 9: {
            const std::uint8_t q = s.u8(b + body::Quarter);
            s.set8(b + body::Quarter, kWholeSquare);
            const int from_x = std::exchange(x_, px()), from_y = std::exchange(y_, py());
            escape_routes(px(), py());
            x_ = from_x, y_ = from_y;
            s.set8(b + body::Quarter, q);
            if (s.u8(var::PathCount) == 0) {
                wait = static_cast<std::uint32_t>(speed);
            } else {
                jump_at_party();
                ++line;
            }
            break;
        }
        case 10: teleport(number, value); ++line; break;
        case 11: result = chase(); ++line; break;
        case 13:  // heilt sich
            if (s.u8(o + monster::Charges) != 0 && (s.u16(o + monster::Attacks) & 3) != 0
                && static_cast<std::int16_t>(s.u16(b + body::HealthMax) - 5) > s16(s, o + monster::Health)) {
                const int amount = (s.u16(o + monster::Attacks) & 2) != 0 ? 20 : 10;
                add16(s, o + monster::Health, s.random.below16(static_cast<std::uint16_t>(amount)) + amount / 2);
                if (s16(s, o + monster::Health) > s16(s, b + body::HealthMax)) s.set16(o + monster::Health, s.u16(b + body::HealthMax));
                add8(s, o + monster::Charges, -1);
            }
            ++line;
            break;
        case 14: line = other; break;
        case 16: s.set8(counter, static_cast<std::uint8_t>(value)); ++line; break;
        case 18: add8(s, counter, value); ++line; break;
        case 19: add8(s, counter, -value); ++line; break;
        case 22: {  // noch bei Kraeften?
            const int most = s16(s, b + body::HealthMax);
            if (most == 0) throw std::runtime_error("Monster ohne Lebenspunkte");
            line = s16(s, o + monster::Health) * 100 / most >= 10 * (traits() & 3) ? other : line + 1;
            break;
        }
        case 25: line = std::abs(px() - x_) + std::abs(py() - y_) == 1 ? line + 1 : other; break;
        case 28: compare(s.u8(b + body::Distance)); break;
        case 29: compare(s.u8(counter)); break;
        case 30: result = retreat(number != 0); ++line; break;
        case 33: steal(); ++line; break;
        case 34: s.set16(o, value); s.set8(o + monster::Charges, 20); ++line; break;
        case 36: s.set16(b + body::HealthMax, value); s.set16(o + monster::Health, value); ++line; break;
        case 39:
            if (value != 0) w.call(Open::ShowMessage, {static_cast<std::int32_t>(s.u32(kTaunts + 4 * (value - 1)) - kCodeBase), 0, 0x12});
            ++line;
            break;
        case 40: s.set8(script, 0x14); ++line; break;                                // stirbt von jetzt an wirklich
        case 41: s.set8(script, 0x15); s.set16(script + 4, other); ++line; break;    // verwandelt sich beim Tod
        case 43: wait = static_cast<std::uint32_t>(2 * speed); ++line; break;
        case 255:  // streift umher, bis es die Gruppe bemerkt oder die Geduld verliert
            add8(s, b + body::Wait, -1);
            if (s.u8(b + body::Wait) == 0) {
                s.set8(b + body::Step, 0);
                result = Outcome::Lost;
                ++line;
                break;
            }
            find_path(s, id_, x_, y_, px(), py());
            if (s.u8(var::PathResult) == 3) {
                ++line;
                break;
            }
            line = 1;
            s.set16(o + monster::Script, s.u8(b + body::Step));
            s.set8(b + body::Step, 0);
            s.set8(b + body::Wait, 0);
            wait = 1;
            break;
        default: throw std::runtime_error("unbekannter Befehl im Monsterskript");
        }
        line &= 0xFFFF;
    }
    s.set16(b + body::Script, static_cast<std::uint16_t>(line));
    if (result == Outcome::Turned) wait = (wait >> 1) + 1;
    if (result == Outcome::Lost && (gfx() == kEater || gfx() == kFedEater)) {  // gibt nie auf
        result = Outcome::Acted;
        distance(10);
    }
    if (result == Outcome::Lost) s.set8(b + body::Awake, 0);
    else schedule(1, static_cast<int>(wait));
}

void Monster::animate(int phase) {
    const int pose = b + body::Pose;
    if (s.u8(pose) == 0) return;
    if (gfx() == 0x80B3 && phase <= 1) {  // drei Bilder: ausholen, zuschlagen, zurueck
        add8(s, pose, phase == 0 ? 1 : -1);
        schedule(5, 2, phase + 1);
    } else if (gfx() == 0x80C5 && phase == 0) {
        add8(s, pose, 1);
        schedule(5, 2, 1);
        if (s.u16(var::Resting) != 2) {
            const Loudness l = loudness_at(s, x_, y_);
            w.call(Open::MonsterCry, {0xA, l.right, 2});
            w.call(Open::MonsterCry, {0xA, l.left, 3});
        }
    } else {
        s.set8(pose, 0);
    }
    redraw();
}

}  // namespace

int monster_script(const GameState& s, int number) {
    return static_cast<int>(static_cast<std::int64_t>(s.u32(kScripts + 4 * number)) - kVariablesBase) - GameState::kA4;
}

void cancel_monster(GameState& s, std::uint16_t id) {
    int guard = 0;
    for (std::uint8_t node = s.u8(var::EventHead); node != kNoEvent;) {
        if (++guard > kNoEvent) throw std::runtime_error("Ereignisliste ist beschaedigt");
        const std::uint8_t next = s.u8(event_address(node) + event_node::Next);
        if (s.u16(event_address(node) + event_node::Word) == id) remove_event(s, node);
        node = next;
    }
}

void monster_act(const World& w, std::uint16_t id, int x, int y) { Monster(w, id, x, y).act(); }
void monster_animate(const World& w, std::uint16_t id, int x, int y, int phase) { Monster(w, id, x, y).animate(phase); }

}  // namespace bc
