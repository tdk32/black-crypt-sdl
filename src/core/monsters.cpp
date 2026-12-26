#include "core/monsters.h"

#include <array>
#include <stdexcept>
#include <vector>

#include "core/events.h"
#include "core/objects.h"

namespace bc {
namespace {

int bit(int n) { return (n & 63) < 16 ? 1 << (n & 63) : 0; }  // wie asl.w auf ein Wort

void check_steps(int& steps) {
    if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
}

}  // namespace

int body_address(const GameState& s, std::uint16_t monster) {
    return object_address(s.u16(object_address(monster) + object::Word10));
}

int blocked(const GameState& s, int x, int y, std::uint8_t traits, std::uint8_t skills, int mode) {
    int steps = 0;
    for (std::uint16_t id = square_object(square_at(s, x, y)); id != 0; check_steps(steps)) {
        const int o = object_address(id);
        id = s.u16(o + object::Next);
        if ((s.u16(o) & 0x7FFF) == 0) continue;
        const bool active = s.u16(o + object::WordA) == 0;
        const std::uint16_t word_e = s.u16(o + object::WordE);
        const auto kind = static_cast<std::int16_t>(s.u16(o + object::Word10));
        const bool opens_doors = (skills & 1) != 0;
        int result = 0;
        switch (s.u8(o + object::Type)) {
        case 0x10: case 0x17: case 0x2F: result = active; break;
        case 0x11:
            if ((traits & 0x10) == 0 || word_e == 2) result = 1;
            if (mode == 1 && (word_e & 1) == 0 && !opens_doors) result = 1;
            if (mode == 2 && opens_doors && word_e == 0) result = 2;
            break;
        case 0x12: result = active && kind <= 3; break;
        case 0x14: result = active && (kind == 0 || (kind == 1 && (traits & 0x80) != 0)); break;
        case 0x1F: result = 1; break;
        default: break;
        }
        if (s.u8(o + object::Type) == 0x2F) result = 1;
        if (result != 0) return result;
    }
    return 0;
}

namespace {

void act_soon(const World& w, std::uint16_t monster, int x, int y) {
    GameState& s = w.state;
    const std::uint32_t due = s.u32(var::Tick) + s.random.below16(6) + 1;
    schedule_event(s, {1, due, static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y), 0, 0, monster});
}

// Nach find_path: hat das Monster die Gruppe bemerkt?
bool notices(const GameState& s) { return s.u8(var::PathLength) < 5 && s.u8(var::PathResult) != 3; }

void set_target(const World& w, std::uint16_t monster, int x, int y) {
    GameState& s = w.state;
    const int b = body_address(s, monster);
    s.set8(b + body::Distance, s.u8(var::PathLength));
    s.set16(b + body::TargetX, s.u16(var::PartyX));
    s.set16(b + body::TargetY, s.u16(var::PartyY));
    act_soon(w, monster, x, y);
    s.set8(b + body::Awake, 1);
}

void copy_object(GameState& s, std::uint16_t to, std::uint16_t from) {
    for (int i = 0; i < object::Size; i += 4) s.set32(object_address(to) + i, s.u32(object_address(from) + i));
}

// Fehlt am Kartenrand eine Wand, liest das Original fremden Speicher; hier endet der Weg dort.
bool outside(int x, int y) { return x < 0 || y < 0 || x >= kMapSize || y >= kMapSize; }

struct Field { int x, y, first; };  // first: Richtungsbits des ersten Schritts

}  // namespace

// Mikrosekunden, gemessen am Original in WinUAE (tools/measure_draw.py wege). Je Suche loescht es ein Feld von 4096 Bytes.
std::uint32_t GameState::Search::micros() const { return 15235 * count + 210 * fields + 283 * looks; }

std::uint8_t occupied_quarters(const GameState& s, int x, int y, std::uint16_t gfx) {
    std::uint8_t mask = 0;
    int steps = 0;
    for (std::uint16_t id = square_object(s.u32(cell_address(x, y))); id != 0; check_steps(steps)) {
        const int o = object_address(id);
        if ((s.u8(o) & 0x80) != 0) {
            const int quarter = s.u8(body_address(s, id) + body::Quarter);
            mask = static_cast<std::uint8_t>(mask | bit(quarter));
            if (s.u16(o) != gfx || quarter == kWholeSquare) mask = 0x1F;
        }
        id = s.u16(o + object::Next);
    }
    return mask;
}

void find_path(GameState& s, std::uint16_t monster, int x, int y, int to_x, int to_y) {
    const int o = object_address(monster);
    const int quarter = s.u8(body_address(s, monster) + body::Quarter);
    const std::uint8_t traits = s.u8(o + 3), skills = s.u8(o + 6);
    const std::uint16_t gfx = s.u16(o);
    const int reach = 3 * ((traits >> 2 & 3) + 1);

    s.set32(var::PathDirections, 0);
    s.set8(var::PathResult, 3);
    s.set8(var::PathBits, 0);
    s.set8(var::PathCount, 0);
    std::array<std::uint8_t, kMapSize * kMapSize> seen{};
    const auto mark = [&](int fx, int fy) -> std::uint8_t& { return seen.at(static_cast<std::size_t>(fy * kMapSize + fx)); };
    const auto wall = [&](int fx, int fy, int dir) { return (square_walls(square_at(s, fx, fy)) & (1 << dir)) != 0; };
    const auto found = [&](int bits, int result, int length) {
        s.set8(var::PathBits, static_cast<std::uint8_t>(s.u8(var::PathBits) | bits));
        s.set8(var::PathResult, static_cast<std::uint8_t>(result));
        s.set8(var::PathLength, static_cast<std::uint8_t>(length));
    };
    mark(x, y) = 1;
    ++s.search.count;

    // Erster Schritt: Hier zaehlt, in welchem Viertel das Monster steht
    std::vector<Field> next;
    for (int dir = 0; dir < 4; ++dir) {
        if (wall(x, y, dir)) continue;
        const Offset d = facing_offset(dir);
        const int nx = x + d.x, ny = y + d.y;
        const bool front = quarter == dir || ((quarter + 3) & 3) == dir;
        const bool behind = quarter != kWholeSquare && !front;  // muss erst nach vorn ruecken
        int side = 0, others = 0;
        bool stuck = false;
        if (behind) {
            others = occupied_quarters(s, x, y, gfx);
            side = ((quarter + 1) & 3) == dir ? (quarter + 1) & 3 : (quarter + 3) & 3;
            stuck = (others & (1 << side)) != 0;
        }
        const bool detour = behind && (others & (1 << ((side + 2) & 3))) == 0;
        if (nx == to_x && ny == to_y && (!stuck || detour)) {
            int way = dir;
            if (stuck) way = ((quarter + 1) & 3) == dir ? (dir + 1) & 3 : (dir + 3) & 3;
            found(1 << way, behind ? 2 : 1, 1);
            continue;
        }
        if (outside(nx, ny)) continue;
        const int closed = blocked(s, nx, ny, traits, skills, 1);
        others = occupied_quarters(s, nx, ny, gfx);
        if (quarter == kWholeSquare) {
            if (others != 0) stuck = true;
        } else if (front) {
            side = quarter == dir ? (quarter + 3) & 3 : (quarter + 1) & 3;
            if ((others & (1 << side)) != 0) stuck = true;
        }
        if (closed != 0 || stuck) continue;
        mark(nx, ny) = 1;
        next.push_back({nx, ny, 1 << dir});
    }

    std::vector<Field> current;
    for (int length = 1; !next.empty() && length <= reach && s.u8(var::PathResult) == 3;) {
        current.swap(next);
        next.clear();
        ++length;
        for (const Field& from : current) {
            ++s.search.fields;
            for (int dir = 0; dir < 4; ++dir) {
                if (wall(from.x, from.y, dir)) continue;
                ++s.search.looks;
                const Offset d = facing_offset(dir);
                const int nx = from.x + d.x, ny = from.y + d.y;
                if (nx == to_x && ny == to_y) {
                    found(from.first, 2, length);
                    continue;
                }
                if (outside(nx, ny) || blocked(s, nx, ny, traits, skills, 0) != 0) continue;
                if (mark(nx, ny) == length) {
                    for (Field& other : next) {
                        if (other.x != nx || other.y != ny) continue;
                        other.first |= from.first;
                        break;
                    }
                } else if (mark(nx, ny) == 0) {
                    mark(nx, ny) = static_cast<std::uint8_t>(length);
                    next.push_back({nx, ny, from.first});
                }
            }
        }
    }
    if (s.u8(var::PathResult) == 3) return;
    for (int dir = 0; dir < 4; ++dir) {
        if ((s.u8(var::PathBits) & (1 << dir)) == 0) continue;
        const std::uint8_t count = s.u8(var::PathCount);
        s.set8(var::PathDirections + count, static_cast<std::uint8_t>(dir));
        s.set8(var::PathCount, static_cast<std::uint8_t>(count + 1));
    }
}

void redraw_if_seen(GameState& s, int x, int y) {
    if (s.u8(var::RedrawView) != 0) return;
    // Drei Felder tief, je eins nach links und rechts
    const int facing = s.u16(var::Facing);
    const Offset ahead = facing_offset(facing), right = facing_offset(facing + 1);
    const int dx = x - s.u16(var::PartyX), dy = y - s.u16(var::PartyY);
    const int depth = dx * ahead.x + dy * ahead.y, side = dx * right.x + dy * right.y;
    if (depth >= 1 && depth <= 3 && side >= -1 && side <= 1) s.set8(var::RedrawView, 1);
}

std::uint16_t spawn_monster(const World& w, int source, int x, int y, std::uint16_t existing, bool scan) {
    GameState& s = w.state;
    const std::uint16_t first = square_object(s.u32(cell_address(x, y)));
    std::uint16_t id = existing, second = 0;
    if (existing != 0) {
        second = s.u16(object_address(id) + object::Word10);
    } else {
        const std::uint16_t model = square_object(s.u32(cell_address(source, 0)));
        const std::uint16_t model_second = s.u16(object_address(model) + object::Word10);
        id = allocate_object(s);
        second = allocate_object(s);
        copy_object(s, id, model);
        s.set16(object_address(id) + object::Word10, second);
        copy_object(s, second, model_second);
    }
    const int at = object_address(id);
    const std::uint8_t taken = occupied_quarters(s, x, y, s.u16(at));
    const bool large = (s.u8(at + 6) & 8) != 0;
    if (large ? taken != 0 : taken >= 0xF) {
        free_object(s, id);
        free_object(s, second);
        return 0;
    }
    int quarter = kWholeSquare;
    if (!large) {
        std::array<int, 4> free{};
        std::size_t count = 0;
        for (int i = 0; i < 4; ++i)
            if ((taken & (1 << i)) == 0) free[count++] = i;
        quarter = free.at(s.random.below16(static_cast<std::uint16_t>(count)));
    }
    s.set8(object_address(second) + body::Quarter, static_cast<std::uint8_t>(quarter));
    if (existing == 0) {
        s.set16(at + object::Next, first);
        const int cell = cell_address(x, y);
        s.set32(cell, (s.u32(cell) ^ first) + id);
        // Beute mitkopieren; ihre Reihenfolge kehrt sich dabei um
        std::uint16_t item = s.u16(at + object::WordA);
        s.set16(at + object::WordA, 0);
        for (int steps = 0; item != 0; check_steps(steps)) {
            const std::uint16_t copy = allocate_object(s);
            copy_object(s, copy, item);
            s.set16(object_address(copy) + object::Next, s.u16(at + object::WordA));
            s.set16(at + object::WordA, copy);
            item = s.u16(object_address(item) + object::Next);
        }
    }
    redraw_if_seen(s, x, y);
    if (scan) wake_monsters(w);
    return id;
}

void wake_monsters(const World& w) {
    GameState& s = w.state;
    constexpr int kNests = 0x1A28 + 900;  // das Original merkt sich die Nester hinter dem Dateinamen
    int monsters = 0, nests = 0;
    for (int dy = -3; dy <= 3; ++dy) {
        for (int dx = -3; dx <= 3; ++dx) {
            const int x = s.u16(var::PartyX) + dx, y = s.u16(var::PartyY) + dy;
            if (x <= 0 || y <= 0 || x >= 63 || y >= 63) continue;
            int steps = 0;
            for (std::uint16_t id = square_object(square_at(s, x, y)); id != 0;
                 id = s.u16(object_address(id) + object::Next), check_steps(steps)) {
                const int o = object_address(id);
                if ((s.u8(o) & 0x80) == 0) {
                    if (s.u8(o + object::Type) != 0x2E) continue;
                    s.set8(kNests + 2 * nests, static_cast<std::uint8_t>(x));
                    s.set8(kNests + 2 * nests + 1, static_cast<std::uint8_t>(y));
                    ++nests;
                    continue;
                }
                ++monsters;
                const int b = body_address(s, id);
                if (s.u8(b + body::Awake) != 0) continue;
                find_path(s, id, x, y, s.u16(var::PartyX), s.u16(var::PartyY));
                if (s.u16(o) == 0x804F) {  // bemerkt die Gruppe immer
                    s.set8(var::PathResult, 2);
                    s.set8(var::PathLength, 2);
                }
                if (notices(s)) {
                    set_target(w, id, x, y);
                } else if (s.u16(o + object::WordE) != 1) {
                    s.set8(b + body::Step, s.u8(o + object::WordE + 1));
                    s.set8(b + body::Wait, 0x96);
                    s.set16(b + body::Script, 1);
                    s.set16(o + object::WordE, 10);
                    s.set8(b + body::Awake, 1);
                    act_soon(w, id, x, y);
                }
            }
        }
    }
    if (nests == 0) return;

    const int pick = kNests + 2 * s.random.below16(static_cast<std::uint16_t>(nests));
    const int x = static_cast<std::int8_t>(s.u8(pick)), y = static_cast<std::int8_t>(s.u8(pick + 1));
    const std::uint16_t nest = find_object(s, x, y, 0x2E);
    if (nest == 0) return;
    const int n = object_address(nest);
    if (static_cast<std::int16_t>(s.u16(n + object::WordC)) <= 0) return;  // Vorrat erschoepft
    if (const std::uint8_t pause = s.u8(n + object::Value); pause != 0) {
        s.set8(n + object::Value, static_cast<std::uint8_t>(pause - 1));
        return;
    }
    if (s.u16(n + object::WordE) < monsters) return;
    const std::uint8_t redraw = s.u8(var::RedrawView);
    s.set8(var::RedrawView, 0);
    redraw_if_seen(s, x, y);
    if (s.u8(var::RedrawView) == 0) {  // nur ausser Sicht
        s.set8(n + object::Value, static_cast<std::uint8_t>(s.random.below16(30) + 30));
        s.set16(n + object::WordC, static_cast<std::uint16_t>(s.u16(n + object::WordC) - 1));
        const std::uint16_t monster = spawn_monster(w, s.u16(n + object::Word10), x, y, 0, false);
        find_path(s, monster, x, y, s.u16(var::PartyX), s.u16(var::PartyY));
        // Bewusst anders als S1+0xB9B4: Ist das Feld besetzt, ist monster 0. Das Original weckt dann "Monster 0", ueberschreibt
        // damit die Liste der freien Datensaetze und haengt sich wenige Takte spaeter auf (re/notes/durchspielen.md).
        if (notices(s) && monster != 0) set_target(w, monster, x, y);
    }
    s.set8(var::RedrawView, redraw);
}

FrontMonsters front_monsters(const GameState& s, int x, int y) {
    std::array<std::uint16_t, 5> at{};
    int steps = 0;
    for (std::uint16_t id = square_object(s.u32(cell_address(x, y))); id != 0; check_steps(steps)) {
        if (is_monster(s, id)) at.at(s.u8(body_address(s, id) + body::Quarter)) = id;
        id = s.u16(object_address(id) + object::Next);
    }
    if (at[4] != 0) return {at[4], at[4]};
    const std::size_t facing = s.u16(var::Facing) & 3;
    const auto first_of = [&](std::size_t a, std::size_t b) { return at[a & 3] != 0 ? at[a & 3] : at[b & 3]; };
    return {first_of(facing + 3, facing), first_of(facing + 2, facing + 1)};
}

}  // namespace bc
