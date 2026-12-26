#include "core/game_state.h"

#include <string>
#include <stdexcept>

namespace bc {

std::size_t GameState::index(int a4, std::size_t count) {
    const long long at = static_cast<long long>(a4) + kA4;
    if (at < 0 || static_cast<std::size_t>(at) + count > kSize)
        throw std::out_of_range("Zugriff ausserhalb des Spielzustands: A4" + std::to_string(a4));
    return static_cast<std::size_t>(at);
}

std::uint16_t GameState::u16(int a4) const {
    const std::size_t i = index(a4, 2);
    return static_cast<std::uint16_t>(bytes_[i] << 8 | bytes_[i + 1]);
}

std::uint32_t GameState::u32(int a4) const {
    (void)index(a4, 4);
    return static_cast<std::uint32_t>(u16(a4)) << 16 | u16(a4 + 2);
}

void GameState::set16(int a4, std::uint16_t value) {
    const std::size_t i = index(a4, 2);
    bytes_[i] = static_cast<std::uint8_t>(value >> 8);
    bytes_[i + 1] = static_cast<std::uint8_t>(value);
}

void GameState::set32(int a4, std::uint32_t value) {
    (void)index(a4, 4);
    set16(a4, static_cast<std::uint16_t>(value >> 16));
    set16(a4 + 2, static_cast<std::uint16_t>(value));
}

}  // namespace bc
