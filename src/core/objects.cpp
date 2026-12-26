#include "core/objects.h"

#include <stdexcept>

namespace bc {
namespace {

void check_steps(int& steps) {
    if (++steps > 4096) throw std::runtime_error("Objektliste ist beschaedigt");
}

}  // namespace

std::uint32_t square_at(const GameState& state, int x, int y) {
    if (x < 0 || y < 0 || x >= kMapSize || y >= kMapSize) throw std::out_of_range("Feld ausserhalb");
    return state.u32(cell_address(x, y));
}

std::uint16_t allocate_object(GameState& state) {
    const int head = object_address(0) + object::Next;
    const std::uint16_t id = state.u16(head);
    state.set16(head, state.u16(object_address(id) + object::Next));
    state.set16(object_address(id) + object::Next, 0);
    return id;
}

std::uint16_t find_object(const GameState& state, int x, int y, std::uint8_t type) {
    // Index und Objektadresse rechnet das Original hier mit 16 Bit und Vorzeichen
    auto id = static_cast<std::uint16_t>(state.u32(var::Cells + static_cast<std::int16_t>((y * 64 + x) * 4)) & 0xFFF);
    for (int steps = 0; id != 0; check_steps(steps)) {
        const int at = var::Objects + static_cast<std::int16_t>(id * object::Size);
        if ((state.u8(at + object::Gfx) & 0x80) == 0 && state.u8(at + object::Type) == type) return id;
        id = state.u16(at + object::Next);
    }
    return 0;
}

void unlink_object(GameState& state, std::uint16_t id, int x, int y) {
    const int cell = cell_address(x, y);
    const std::uint32_t square = state.u32(cell);
    auto at = static_cast<std::uint16_t>(square & 0xFFF);
    std::uint16_t before = 0;
    for (int steps = 0; at != 0 && at != id; check_steps(steps)) {
        before = at;
        at = state.u16(object_address(at) + object::Next);
    }
    if (at == 0) return;
    const std::uint16_t next = state.u16(object_address(id) + object::Next);
    if (before == 0) state.set32(cell, (square & 0xFFFFF000u) + next);
    else state.set16(object_address(before) + object::Next, next);
}

void link_object(GameState& state, std::uint16_t id, int x, int y) {
    const int cell = cell_address(x, y);
    const std::uint32_t square = state.u32(cell);
    state.set16(object_address(id) + object::Next, square_object(square));
    state.set32(cell, (square & 0xFFFFF000u) + id);
}

void free_object(GameState& state, std::uint16_t id) {
    // Der Listenkopf ist der Nachfolger des unbenutzten Objekts 0
    state.set16(object_address(id) + object::Next, state.u16(object_address(0) + object::Next));
    state.set16(object_address(0) + object::Next, id);
}

}  // namespace bc
