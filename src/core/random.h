#pragma once
// Zufallsgenerator des Originals. Belege: re/notes/regeln.md
#include <array>
#include <cstdint>

namespace bc {

class Random {
public:
    std::array<std::uint8_t, 6> state{0x2D, 0x14, 0xCA, 0x66, 0x59, 0xAF};

    std::uint8_t next();                       // S1+0x26854
    void seed(std::uint32_t time);             // S1+0x26888
    std::uint16_t below8(std::uint16_t n);     // S1+0x268BA: Byte % n, 0 bei n = 0
    std::uint16_t below16(std::uint16_t n);    // S1+0x268CC: Wort % n, 0 bei n = 0
};

}  // namespace bc
