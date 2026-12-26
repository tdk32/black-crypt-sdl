#include "core/mapstore.h"

#include <algorithm>
#include <stdexcept>

#include "core/events.h"
#include "core/objects.h"

namespace bc {
namespace {

using Bytes = std::vector<std::uint8_t>;
constexpr int kActionSize = 8, kActionNext = 7;
constexpr int kMaxDepth = 64;

int action_address(std::uint8_t id) { return var::Actions + id * kActionSize; }

std::span<std::uint8_t> range(GameState& state, int at, int size) {
    return state.bytes().subspan(static_cast<std::size_t>(at + GameState::kA4), static_cast<std::size_t>(size));
}

void put(Bytes& out, std::span<const std::uint8_t> data) { out.insert(out.end(), data.begin(), data.end()); }
void put32(Bytes& out, std::uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(v >> shift));
}

void check_steps(int& steps) {
    if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
}

bool has_actions(std::uint8_t type) {
    return type == 0x0F || type == 0x16 || type == 0x1D || type == 0x1E || type == 0x1F || type == 0x21;
}

std::uint16_t second_record(const GameState& state, std::uint16_t id) {
    const std::uint16_t second = state.u16(object_address(id) + object::Word10);
    if (second >= kObjectCount) throw std::runtime_error("Monster ohne gueltigen Zweitdatensatz");
    return second;
}

std::uint16_t new_object(GameState& state) {
    // Das Original liest ohne freien Datensatz stillschweigend falsch weiter
    const std::uint16_t id = allocate_object(state);
    if (id == 0 || id >= kObjectCount) throw std::runtime_error("kein Objekt mehr frei");
    return id;
}

int contents_address(const GameState& state, std::uint16_t id) {
    return object_address(id) + (is_monster(state, id) ? object::WordA : object::WordC);
}

// S1+0x18F9E: wann das Monster wieder handelt, 0 = kein Ereignis
std::uint32_t monster_due(const GameState& state, std::uint16_t id) {
    int steps = 0;
    for (std::uint8_t at = state.u8(var::EventHead); at != kNoEvent; at = state.u8(event_address(at) + event_node::Next)) {
        check_steps(steps);
        const int node = event_address(at);
        if (state.u8(node + event_node::Type) == 1 && state.u16(node + event_node::Word) == id) {
            const std::uint32_t due = state.u32(node + event_node::Due);
            if (due != 0) return due;
        }
    }
    return 0;
}

// S1+0x18F32
void pack_actions(GameState& state, std::uint16_t id, Bytes& out) {
    const std::uint8_t first = state.u8(object_address(id) + object::WordC + 1);
    int steps = 0;
    for (std::uint8_t at = first; at != 0;) {
        check_steps(steps);
        put(out, range(state, action_address(at), kActionSize));
        at = state.u8(action_address(at) + kActionNext);
        if (at == first) break;
    }
}

// S1+0x18764
void unpack_actions(GameState& state, std::uint16_t id, ByteSource& in) {
    const int word = object_address(id) + object::WordC;
    const int head = action_address(0) + kActionNext;
    const std::uint8_t first_new = state.u8(head);
    const std::uint8_t first = state.u8(word + 1);
    std::uint8_t before = 0;
    for (std::uint8_t next = first; next != 0;) {
        const std::uint8_t at = state.u8(head);
        state.set8(head, state.u8(action_address(at) + kActionNext));
        std::ranges::copy(in.take(kActionSize), range(state, action_address(at), kActionSize).begin());
        next = state.u8(action_address(at) + kActionNext);
        state.set8(action_address(at) + kActionNext, 0);
        if (before != 0) state.set8(action_address(before) + kActionNext, at);
        before = at;
        if (next == first) {  // Ringliste
            state.set8(action_address(at) + kActionNext, first_new);
            break;
        }
    }
    if (state.u16(word) != 0) state.set16(word, first_new);
}

void read_object(GameState& state, std::uint16_t id, ByteSource& in) {
    std::ranges::copy(in.take(object::Size), range(state, object_address(id), object::Size).begin());
}

// Zweitdatensatz eines Monsters
std::uint16_t read_second(GameState& state, std::uint16_t id, ByteSource& in) {
    const std::uint16_t second = new_object(state);
    state.set16(object_address(id) + object::Word10, second);
    read_object(state, second, in);
    state.set8(object_address(second) + object::WordA, 0);
    return second;
}

// Folgeobjekt bekommt ebenfalls eine neue Nummer
std::uint16_t next_object(GameState& state, std::uint16_t id) {
    const int next = object_address(id) + object::Next;
    if (state.u16(next) == 0) return 0;
    const std::uint16_t fresh = new_object(state);
    state.set16(next, fresh);
    return fresh;
}

void pack_contents(GameState& state, std::uint16_t id, bool release, Bytes& out, int depth) {
    if (depth > kMaxDepth) throw std::runtime_error("Behaelter zu tief verschachtelt");
    int steps = 0;
    for (std::uint16_t at = state.u16(contents_address(state, id)); at != 0;) {
        check_steps(steps);
        put(out, range(state, object_address(at), object::Size));
        if (is_monster(state, at)) {
            const std::uint16_t second = second_record(state, at);
            put(out, range(state, object_address(second), object::Size));
            if (release) free_object(state, second);
        }
        if (is_container(object_type(state, at)) || is_monster(state, at)) pack_contents(state, at, release, out, depth + 1);
        const std::uint16_t next = state.u16(object_address(at) + object::Next);
        if (release) free_object(state, at);
        at = next;
    }
}

void unpack_contents(GameState& state, std::uint16_t id, ByteSource& in, int depth) {
    if (depth > kMaxDepth) throw std::runtime_error("Behaelter zu tief verschachtelt");
    const int word = contents_address(state, id);
    if (state.u16(word) == 0) return;
    const std::uint16_t first = new_object(state);
    state.set16(word, first);
    for (std::uint16_t at = first; at != 0; at = next_object(state, at)) {
        read_object(state, at, in);
        if (is_monster(state, at)) state.set8(object_address(read_second(state, at, in)) + object::Next + 1, 0);
        if (is_container(object_type(state, at)) || is_monster(state, at)) unpack_contents(state, at, in, depth + 1);
    }
}

void unpack_square(GameState& state, int x, int y, std::uint32_t elapsed, ByteSource& in) {
    std::uint32_t square = in.u32();
    std::uint16_t id = 0;
    if (square_object(square) != 0) {
        id = new_object(state);
        square = (square & 0xFFFFF000u) + id;
    }
    state.set32(cell_address(x, y), square);
    for (; id != 0; id = next_object(state, id)) {
        read_object(state, id, in);
        if (is_monster(state, id)) {
            const std::uint16_t second = read_second(state, id, in);
            if (state.u8(object_address(second) + object::Next + 1) != 0)
                schedule_event(state, {1, in.u32() + elapsed, static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y), 0, 0, id});
        }
        const std::uint8_t type = object_type(state, id);
        if (is_container(type) || is_monster(state, id)) unpack_contents(state, id, in, 0);
        else if (has_actions(type)) unpack_actions(state, id, in);
    }
}

bool belongs_to_map(std::uint8_t event_type) { return event_type == 0x22 || event_type == 0x28 || event_type == 0x29; }

std::size_t map_start(const GameState& state, int map) {
    if (map < 1 || map > kMapCount) throw std::out_of_range("Kartennummer");
    return state.u32(var::MapOffsets + (map - 1) * 4);
}

}  // namespace

std::span<const std::uint8_t> ByteSource::take(std::size_t count) {
    if (count > data_.size()) throw std::out_of_range("Kartendaten sind zu kurz");
    const auto out = data_.first(count);
    data_ = data_.subspan(count);
    return out;
}

std::uint16_t ByteSource::u16() {
    const auto b = take(2);
    return static_cast<std::uint16_t>(b[0] << 8 | b[1]);
}

std::uint32_t ByteSource::u32() {
    const std::uint32_t high = u16();
    return high << 16 | u16();
}

bool is_container(std::uint8_t type) { return type == 0x13 || type == 0x23; }

void clear_map(GameState& state, bool objects) {
    for (int y = 0; y < kMapSize; ++y)
        for (int x = 0; x < kMapSize; ++x) state.set32(cell_address(x, y), kEmptySquare);
    state.set16(object_address(0) + object::Gfx, 0);
    state.set8(object_address(0) + object::Type, 0xFF);
    if (objects)
        for (int id = 0; id < kObjectCount; ++id)
            state.set16(object_address(id) + object::Next, static_cast<std::uint16_t>(id + 1 < kObjectCount ? id + 1 : 0));
    for (int id = 0; id < 256; ++id)
        state.set8(var::Actions + id * kActionSize + kActionNext, static_cast<std::uint8_t>(id + 1));
}

void pack_contents(GameState& state, std::uint16_t id, bool release, Bytes& out) { pack_contents(state, id, release, out, 0); }
void unpack_contents(GameState& state, std::uint16_t id, ByteSource& in) { unpack_contents(state, id, in, 0); }

Bytes pack_map(GameState& state, bool release) {
    Bytes out;
    put32(out, state.u32(var::Tick));
    const int last_row = static_cast<std::int8_t>(state.u8(var::LastRow));
    if (last_row >= kMapSize) throw std::runtime_error("Karte hat zu viele Zeilen");
    out.push_back(state.u8(var::LastRow));
    for (int y = 0; y <= last_row; ++y) {
        int first = kMapSize, last = -1;  // leere Zeile: 64 bis -1
        for (int x = 0; x < kMapSize; ++x)
            if (state.u32(cell_address(x, y)) != kEmptySquare) {
                first = std::min(first, x);
                last = x;
            }
        out.push_back(static_cast<std::uint8_t>(first));
        out.push_back(static_cast<std::uint8_t>(last));
        for (int x = first; x <= last; ++x) {
            const std::uint32_t square = state.u32(cell_address(x, y));
            put32(out, square);
            int steps = 0;
            for (std::uint16_t id = square_object(square); id != 0;) {
                check_steps(steps);
                put(out, range(state, object_address(id), object::Size));
                if (is_monster(state, id)) {
                    const std::uint16_t second = second_record(state, id);
                    put(out, range(state, object_address(second), object::Size));
                    if (state.u8(object_address(second) + object::Next + 1) != 0) put32(out, monster_due(state, id));
                    if (release) free_object(state, second);
                }
                const std::uint8_t type = object_type(state, id);
                if (is_container(type) || is_monster(state, id)) pack_contents(state, id, release, out);
                else if (has_actions(type)) pack_actions(state, id, out);
                const std::uint16_t next = state.u16(object_address(id) + object::Next);
                if (release) free_object(state, id);
                id = next;
            }
        }
    }
    const std::size_t count_at = out.size();
    out.insert(out.end(), 2, 0);
    unsigned count = 0;
    int steps = 0;
    for (std::uint8_t at = state.u8(var::EventHead); at != kNoEvent;) {
        check_steps(steps);
        const int node = event_address(at);
        const std::uint8_t type = state.u8(node + event_node::Type);
        const std::uint8_t next = state.u8(node + event_node::Next);
        if (belongs_to_map(type)) {
            put(out, range(state, node, event_node::Size));
            ++count;
        }
        if (release && (belongs_to_map(type) || type == 1 || type == 5)) remove_event(state, at);
        at = next;
    }
    out[count_at] = static_cast<std::uint8_t>(count >> 8);
    out[count_at + 1] = static_cast<std::uint8_t>(count);
    return out;
}

void unpack_map(GameState& state, std::span<const std::uint8_t> packed) {
    ByteSource in(packed);
    clear_map(state, false);
    const std::uint32_t clock = in.u32();
    const std::uint32_t now = state.u32(var::Tick);
    // Liegt die Karte in der Zukunft, rechnet das Original mit einem zufaelligen Registerwert
    const std::uint32_t elapsed = clock <= now ? now - clock : 0;
    state.set8(var::LastRow, in.u8());
    const int last_row = static_cast<std::int8_t>(state.u8(var::LastRow));
    if (last_row >= kMapSize) throw std::runtime_error("Karte hat zu viele Zeilen");
    for (int y = 0; y <= last_row; ++y) {
        const int first = static_cast<std::int8_t>(in.u8());
        const int last = static_cast<std::int8_t>(in.u8());
        if (first <= last && (first < 0 || last >= kMapSize)) throw std::runtime_error("Karte hat ungueltige Spalten");
        for (int x = first; x <= last; ++x) unpack_square(state, x, y, elapsed, in);
    }
    if (clock > now) return;
    for (unsigned count = in.u16(); count != 0; --count) load_event(state, in, elapsed);
}

void load_event(GameState& state, ByteSource& in, std::uint32_t elapsed) {
    const std::uint32_t due = in.u32();
    const auto b = in.take(event_node::Size - 4);
    schedule_event(state, {b[0], due + elapsed, b[1], b[2], b[3], b[4], static_cast<std::uint16_t>(b[6] << 8 | b[7])});
}

void store_map(GameState& state, Dungeons& dungeons, bool release) {
    const Bytes packed = pack_map(state, release);
    const std::size_t start = map_start(state, state.u16(var::Map));
    if (start > dungeons.size()) throw std::out_of_range("Offsettabelle der Karten ist ungueltig");
    dungeons.resize(std::max(dungeons.size(), start + packed.size()));
    std::ranges::copy(packed, dungeons.begin() + static_cast<std::ptrdiff_t>(start));
}

void change_map(GameState& state, Dungeons& dungeons, int from, int to, const OpenCall& open) {
    if (from >= 0) store_map(state, dungeons, true);
    const std::size_t start = map_start(state, to);
    if (start >= dungeons.size()) throw std::out_of_range("Offsettabelle der Karten ist ungueltig");
    state.set16(var::Map, static_cast<std::uint16_t>(to));
    // Bis zum Ende der Datei statt nur bis zur naechsten Karte: Eine uebergrosse Karte bleibt so lesbar
    unpack_map(state, std::span<const std::uint8_t>(dungeons).subspan(start));
    const auto set = [](int map) { return map < 5 || map > 11 ? 1 : map == 5 ? 2 : 3; };
    if (from == -1 || set(from) != set(to)) open(Open::LoadTileset, {set(to)});
    open(Open::LoadMonsterSet, {to});
    if (to < 13) state.set16(var::BossStage, 0);
}

}  // namespace bc
