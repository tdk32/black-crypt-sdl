#include "formats/ehb.h"

#include <cstddef>
#include <stdexcept>

namespace bc {

EhbPalette make_ehb_palette(std::span<const std::uint16_t, 32> colors) {
    EhbPalette out{};
    auto argb = [](std::uint32_t r, std::uint32_t g, std::uint32_t b) {
        return 0xFF000000u | (r * 17u << 16) | (g * 17u << 8) | (b * 17u);
    };
    for (std::size_t i = 0; i < 32; ++i) {
        const std::uint32_t r = (colors[i] >> 8) & 15u;
        const std::uint32_t g = (colors[i] >> 4) & 15u;
        const std::uint32_t b = colors[i] & 15u;
        out[i] = argb(r, g, b);
        out[i + 32] = argb(r >> 1, g >> 1, b >> 1);
    }
    return out;
}

std::vector<std::uint8_t> decode_planar(std::span<const std::uint8_t> data,
                                        int width, int height, int planes) {
    if (width <= 0 || height <= 0 || width % 8 != 0 || planes < 1 || planes > 6)
        throw std::invalid_argument("ungueltige Bildgroesse");
    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    const std::size_t n = static_cast<std::size_t>(planes);
    const std::size_t pitch = w / 8;
    const std::size_t plane_size = pitch * h;
    if (data.size() < plane_size * n) throw std::invalid_argument("zu wenig Bilddaten");

    std::vector<std::uint8_t> out(w * h);
    for (std::size_t p = 0; p < n; ++p)
        for (std::size_t y = 0; y < h; ++y)
            for (std::size_t x = 0; x < w; ++x) {
                const unsigned byte = data[p * plane_size + y * pitch + x / 8];
                const unsigned bit = (byte >> (7 - x % 8)) & 1u;
                out[y * w + x] = static_cast<std::uint8_t>(out[y * w + x] | (bit << p));
            }
    return out;
}

}  // namespace bc
