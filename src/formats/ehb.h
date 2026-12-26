#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace bc {

using EhbPalette = std::array<std::uint32_t, 64>;  // 0xAARRGGBB

// 32 Amiga-Farben ($0RGB) -> 64 EHB-Farben; 32..63 haben halbe Helligkeit.
EhbPalette make_ehb_palette(std::span<const std::uint16_t, 32> colors);

// 1 bis 6 nacheinander gespeicherte Bitebenen -> ein Farbindex (0..63) pro Pixel.
// Die Breite muss ein Vielfaches von 8 sein.
std::vector<std::uint8_t> decode_planar(std::span<const std::uint8_t> data,
                                         int width, int height, int planes);

}  // namespace bc
