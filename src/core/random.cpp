#include "core/random.h"

namespace bc {

std::uint8_t Random::next() {
    // Das X-Flag ist vor dem ersten addx gesetzt, daher immer +1; dessen Uebertrag geht in die zweite Summe
    const unsigned sum = state[1] + state[4] + 1u;
    const auto value = static_cast<std::uint8_t>(sum + state[5] + (sum >> 8));
    for (std::size_t i = 5; i > 0; --i) state[i] = state[i - 1];
    state[0] = value;
    state[1] = value;
    return value;
}

void Random::seed(std::uint32_t time) {
    // Das Original wollte wohl alle vier Bytes summieren, schiebt mit lsr.b aber nur das unterste heraus
    for (unsigned steps = (time & 0xFF) + 1; steps > 0; --steps) next();
}

std::uint16_t Random::below8(std::uint16_t n) {
    return n == 0 ? std::uint16_t{0} : static_cast<std::uint16_t>(next() % n);
}

std::uint16_t Random::below16(std::uint16_t n) {
    if (n == 0) return 0;
    const unsigned low = next();
    const unsigned high = next();
    return static_cast<std::uint16_t>((high << 8 | low) % n);
}

}  // namespace bc
