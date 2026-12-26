#include "formats/fullscreen.h"

#include <array>
#include <cstddef>
#include <stdexcept>

#include "formats/big_endian.h"

namespace bc {
namespace {
constexpr std::size_t kBcdfrSize = 138560;
constexpr std::size_t kBcdfqSize = 87220;

struct Entry {
    std::size_t offset;
    int height;
    int planes;
    std::size_t palette_offset;  // Dateioffset in bcdfq
    std::size_t colors;
};

Entry entry_for(Fullscreen which) {
    switch (which) {
        case Fullscreen::Raven: return {0, 200, 4, 0x266, 16};
        case Fullscreen::Title: return {32000, 200, 6, 0x286, 32};
        case Fullscreen::Logo: return {80000, 44, 6, 0x286, 32};
        case Fullscreen::Plot: return {90560, 200, 6, 0x2C6, 32};
    }
    throw std::invalid_argument("unbekanntes Vollbild");
}
}  // namespace

IndexedImage load_fullscreen(Fullscreen which, std::span<const std::uint8_t> bcdfr,
                             std::span<const std::uint8_t> bcdfq) {
    if (bcdfr.size() != kBcdfrSize) throw std::runtime_error("bcdfr: unerwartete Groesse");
    if (bcdfq.size() != kBcdfqSize) throw std::runtime_error("bcdfq: unerwartete Groesse");

    const Entry e = entry_for(which);
    const BigEndianReader exe(bcdfq);
    std::array<std::uint16_t, 32> colors{};
    for (std::size_t i = 0; i < e.colors; ++i) colors[i] = exe.u16(e.palette_offset + i * 2);

    IndexedImage out;
    out.width = 320;
    out.height = e.height;
    out.palette = make_ehb_palette(colors);
    const std::size_t bytes = 40u * static_cast<std::size_t>(e.height) *
                              static_cast<std::size_t>(e.planes);
    out.pixels = decode_planar(bcdfr.subspan(e.offset, bytes), out.width, e.height, e.planes);
    return out;
}

}  // namespace bc
