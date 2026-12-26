#include "core/canvas.h"

#include <algorithm>
#include <stdexcept>

namespace bc {
namespace {
// Aufbau der 28-Byte-Beschreibung
constexpr std::size_t kSlot = 0, kFrom = 2, kPlaneSize = 6, kMaskFrom = 0xA, kSize = 0xE, kModulo = 0x10, kX = 0x12,
                      kY = 0x14, kFlags = 0x16, kWidth = 0x18, kHeight = 0x1A;
constexpr int kClip = 1, kOwnMask = 2, kMirror = 4;
constexpr std::size_t kScratchFrom = 0x2710;
constexpr std::size_t kMirrorCopy = 0x24C52, kGreyTable = 0x27FCE, kEffectOffsets = 0x2594A, kFrameOffsets = 0x25C56;
constexpr std::size_t kPieces = 0x1D9E6;

unsigned word(std::span<const std::uint8_t> s, std::ptrdiff_t at) {
    // Der Blitter liest am rechten Rand ein Wort zu viel; die Maske verdeckt es
    if (at < 0 || at + 1 >= std::ssize(s)) return 0;
    const auto i = static_cast<std::size_t>(at);
    return static_cast<unsigned>(s[i]) << 8 | s[i + 1];
}
}  // namespace

void Work::add(const Work& o) {
    views += o.views, moved += o.moved, blits += o.blits, masked += o.masked, copies += o.copies, copied += o.copied;
    mirrored += o.mirrored, recolored += o.recolored, dotted += o.dotted;
}

// Mikrosekunden je Einheit, gemessen am Original in WinUAE (tools/measure_draw.py)
std::uint32_t Work::micros() const {
    const double sum = 1381.0 * blits + 1.66 * masked + 0.967 * moved + 3009.0 * copies + 4.46 * copied + 6.93 * mirrored + 201.3 * recolored +
                       24.3 * dotted - 11070.0 * views;
    return static_cast<std::uint32_t>(std::max(sum, 0.0));
}

namespace {
std::uint32_t count(std::ptrdiff_t n) { return static_cast<std::uint32_t>(std::max<std::ptrdiff_t>(n, 0)); }
}  // namespace

void Canvas::draw(const Masked& m) {
    ++work.blits;
    work.masked += count(std::ptrdiff_t{6} * m.words * m.rows);
    for (int p = 0; p < 6; ++p) {
        std::ptrdiff_t mask = m.mask, data = m.data + p * m.plane, at = m.at;
        auto& plane = planes_[static_cast<std::size_t>(p)];
        unsigned old_mask = 0, old_data = 0;
        for (int y = 0; y < m.rows; ++y, mask += m.step, data += m.step, at += m.row)
            for (int x = 0; x < m.words; ++x) {
                unsigned a = word(m.source, mask + 2 * x);
                const unsigned b = word(m.source, data + 2 * x);
                if (x == 0) a &= m.first_word;
                if (x == m.words - 1) a = 0;
                const unsigned cover = (old_mask << 16 | a) >> m.shift & 0xFFFF;
                const unsigned color = (old_data << 16 | b) >> m.shift & 0xFFFF;
                old_mask = a;
                old_data = b;
                const std::ptrdiff_t to = (at & ~std::ptrdiff_t{1}) + 2 * x;  // der Blitter kennt nur gerade Adressen
                if (to < 0 || to + 1 >= std::ssize(plane)) continue;
                const auto i = static_cast<std::size_t>(to);
                const unsigned now = (word(plane, to) & ~cover) | (color & cover);
                plane[i] = static_cast<std::uint8_t>(now >> 8);
                plane[i + 1] = static_cast<std::uint8_t>(now);
            }
    }
}

void Canvas::sprite(std::size_t blit, int x, int y) {
    g_.set16(blit + kX, static_cast<std::uint16_t>(x));
    g_.set16(blit + kY, static_cast<std::uint16_t>(y));
    sprite(blit);
}

void Canvas::sprite(std::size_t blit) {
    const int flags = g_.u8(blit + kFlags);
    if (flags & kClip) return draw_clipped(blit);
    const bool own_mask = (flags & kOwnMask) != 0;
    const auto from = static_cast<std::ptrdiff_t>(g_.u32(blit + kFrom));
    const auto plane = static_cast<std::ptrdiff_t>(g_.u32(blit + kPlaneSize));
    const int size = g_.u16(blit + kSize), words = size & 63;
    const int x = g_.i16(blit + kX), y = g_.i16(blit + kY);
    draw({g_.buffer(g_.u16(blit + kSlot)), own_mask ? static_cast<std::ptrdiff_t>(g_.u32(blit + kMaskFrom)) : from,
          own_mask ? from : from + plane, plane, 2 * words - 2, words, size >> 6, x & 15, 0xFFFF, y * kRow + (x >> 3),
          2 * words + g_.i16(blit + kModulo)});
}

void Canvas::draw_clipped(std::size_t blit) {  // +0x24D46
    const int flags = g_.u8(blit + kFlags);
    const bool own_mask = (flags & kOwnMask) != 0;
    const auto from = static_cast<std::ptrdiff_t>(g_.u32(blit + kFrom));
    const auto plane = static_cast<std::ptrdiff_t>(g_.u32(blit + kPlaneSize));
    const int x = g_.i16(blit + kX), y = g_.i16(blit + kY);
    const int width = g_.i16(blit + kWidth), height = g_.i16(blit + kHeight);
    std::ptrdiff_t at = std::max(y, 0) * kRow + (std::max(x, 0) >> 3);
    int skip_rows = 0, skip_bytes = 0, rows = height, visible = width, shift = 0;
    unsigned first_word = 0xFFFF;
    if (y < 0) {
        skip_rows = -y;
        rows = height + y;
    } else {
        rows = height - std::max(0, y + height - kViewHeight);
    }
    if (rows <= 0) return;
    if (x < 0) {
        if (width <= -x) return;
        const int bits = -x & 15;
        if (bits != 0) {
            at -= 2;
            first_word = 0xFFFFu >> bits;
            shift = 16 - bits;
        }
        skip_bytes = -x / 16 * 2;
        visible = width - -x / 16 * 16;
    } else {
        shift = x & 15;
        const int over = x + width - (kViewWidth - 1);
        if (over > 0) {
            if (width <= over) return;
            visible = width - (over & ~15);
        }
    }
    const std::ptrdiff_t skip = static_cast<std::ptrdiff_t>(width / 8) * skip_rows + skip_bytes;
    const int words = visible / 16 + 1, hidden = (width - visible) / 8;
    draw({g_.buffer(g_.u16(blit + kSlot)),
          (own_mask ? static_cast<std::ptrdiff_t>(g_.u32(blit + kMaskFrom)) : from) + skip,
          (own_mask ? from : from + plane) + skip, plane, 2 * words + hidden - 2, words, rows, shift, first_word, at,
          2 * words + g_.i16(blit + kModulo) + hidden});
}

void Canvas::sprite_mirrored(std::size_t blit) {
    if (!(g_.u8(blit + kFlags) & kMirror)) return sprite(blit);
    for (std::size_t i = 0; i < 28; ++i) g_.set8(kMirrorCopy + i, g_.u8(blit + i));
    work.mirrored += g_.u16(blit + kWidth) / 8u * g_.u16(blit + kHeight) * 7u;
    mirror_rows(std::span<const std::uint8_t>(g_.buffer(g_.u16(blit + kSlot))).subspan(g_.u32(blit + kFrom)),
                g_.buffer(Graphics::kScratch).subspan(kScratchFrom), g_.u16(blit + kWidth) / 8u, g_.u16(blit + kHeight) * 7u);
    g_.set16(kMirrorCopy + kSlot, Graphics::kScratch);
    g_.set32(kMirrorCopy + kFrom, kScratchFrom);
    sprite(kMirrorCopy);
}

void Canvas::sprite_recolored(std::size_t blit, int x, int y) {
    const auto from = std::span<const std::uint8_t>(g_.buffer(g_.u16(blit + kSlot))).subspan(g_.u32(blit + kFrom));
    const auto to = g_.buffer(Graphics::kScratch).subspan(kScratchFrom);
    const std::size_t plane = g_.u32(blit + kPlaneSize);
    if (from.size() < 7 * plane || to.size() < 7 * plane) throw std::out_of_range("Monsterbild");
    work.recolored += count(static_cast<std::ptrdiff_t>(plane));
    if (g_.u8(blit + kFlags) & kMirror) work.mirrored += count(static_cast<std::ptrdiff_t>(7 * plane));
    if (g_.u8(blit + kFlags) & kMirror) mirror_rows(from, to, g_.u16(blit + kWidth) / 8u, g_.u16(blit + kHeight) * 7u);
    else std::ranges::copy(from.first(7 * plane), to.begin());
    for (std::size_t i = 0; i < plane; ++i) {
        std::array<unsigned, 6> out{};
        for (int bit = 7; bit >= 0; --bit) {
            std::size_t color = 0;
            for (std::size_t p = 0; p < 6; ++p) color |= static_cast<std::size_t>(to[(p + 1) * plane + i] >> bit & 1) << p;
            const unsigned grey = g_.u8(kGreyTable + color);
            for (std::size_t p = 0; p < 6; ++p) out[p] |= (grey >> p & 1) << bit;
        }
        for (std::size_t p = 0; p < 6; ++p) to[(p + 1) * plane + i] = static_cast<std::uint8_t>(out[p]);
    }
    const std::uint16_t slot = g_.u16(blit + kSlot);
    const std::uint32_t offset = g_.u32(blit + kFrom);
    g_.set16(blit + kSlot, Graphics::kScratch);
    g_.set32(blit + kFrom, kScratchFrom);
    sprite(blit, x, y);
    g_.set16(blit + kSlot, slot);
    g_.set32(blit + kFrom, offset);
}

void Canvas::piece(std::size_t offset) {
    const std::size_t d = kPieces + offset;
    const auto source = g_.buffer(g_.u16(d));
    const std::size_t from = g_.u32(d + 2) + g_.u16(d + 0xE), at = g_.u16(d + 0x10);
    const std::size_t width = g_.u16(d + 6) + 1u, rows = g_.u16(d + 8) + 1u;
    const std::size_t step = width + g_.u16(d + 0xA), row = width + g_.u16(d + 0xC);
    ++work.copies;
    work.copied += count(static_cast<std::ptrdiff_t>(6 * rows * (width / 2)));
    // Die Ebenen liegen lueckenlos hintereinander
    for (std::size_t p = 0; p < 6; ++p)
        for (std::size_t y = 0; y < rows; ++y)
            std::ranges::copy(source.subspan(from + (p * rows + y) * step, width),
                              std::span(planes_[p]).subspan(at + y * row, width).begin());
}

void Canvas::copy(int slot, std::size_t from, std::size_t at, std::size_t row_bytes, std::size_t rows, bool mirrored,
                  std::size_t picture_rows) {
    const auto source = std::span<const std::uint8_t>(g_.buffer(slot)).subspan(from);
    if (mirrored) {
        work.mirrored += count(static_cast<std::ptrdiff_t>(6 * rows * row_bytes));
    } else {
        ++work.copies;
        work.copied += count(static_cast<std::ptrdiff_t>(3 * rows * row_bytes));
    }
    for (std::size_t p = 0; p < 6; ++p)
        for (std::size_t y = 0; y < rows; ++y) {
            const auto line = source.subspan((p * (picture_rows ? picture_rows : rows) + y) * row_bytes, row_bytes);
            const auto to = std::span(planes_[p]).subspan(at + y * kRow, row_bytes);
            if (mirrored) mirror_rows(line, to, row_bytes, 1);
            else std::ranges::copy(line, to.begin());
        }
}

void Canvas::sprite_row(std::size_t blit, int row, int x, int y) {
    const auto from = static_cast<std::ptrdiff_t>(g_.u32(blit + kFrom)), plane = static_cast<std::ptrdiff_t>(g_.u32(blit + kPlaneSize));
    const int bytes = g_.u16(blit + kWidth) / 8;
    const std::ptrdiff_t skip = static_cast<std::ptrdiff_t>(row) * bytes;
    // Links ueber den Rand: Das Original rechnet dann eine Adresse in der naechsten Bitebene aus (Fehler, siehe
    // re/notes/kampf.md), hier wird abgeschnitten.
    if (x <= -16) return;
    if (x < 0) {
        draw({g_.buffer(g_.u16(blit + kSlot)), from + skip, from + plane + skip, plane, bytes, bytes / 2 + 1, 1, x & 15,
              0xFFFFu >> -x, y * kRow - 2, kRow});
        return;
    }
    draw({g_.buffer(g_.u16(blit + kSlot)), from + skip, from + plane + skip, plane, bytes, bytes / 2 + 1, 1, x & 15, 0xFFFF, y * kRow + (x >> 3), kRow});
}

void Canvas::effect(int shape, int frame, int x, int y, bool watery) {
    const auto from = static_cast<std::ptrdiff_t>(g_.u32(kEffectOffsets + 4 * static_cast<std::size_t>(shape))) + 14 +
                      g_.u16(kFrameOffsets + 2 * static_cast<std::size_t>(frame));
    const std::ptrdiff_t at = y * kRow + (x >> 3);
    if (!watery) return draw({g_.buffer(Graphics::kEffectShapes), from, from + 0x20, 0x20, 2, 2, 16, x & 15, 0xFFFF, at, kRow});
    // Raster unter Wasser. Das Original nimmt fuer die ungeraden Zeilen die Maske der Zeile darueber.
    const unsigned raster = y & 1 ? 0xDDDD : 0x7777;
    draw({g_.buffer(Graphics::kEffectShapes), from, from + 0x20, 0x20, 4, 2, 8, x & 15, raster, at, 2 * kRow});
    draw({g_.buffer(Graphics::kEffectShapes), from, from + 0x22, 0x20, 4, 2, 8, x & 15, raster ^ 0xAAAA, at + kRow, 2 * kRow});
}

void Planes::set(int x, int y, int color) {
    const std::ptrdiff_t at = y * kRow + (x >> 3);
    if (at < 0 || at >= static_cast<std::ptrdiff_t>(kPlane)) return;
    const auto bit = static_cast<std::uint8_t>(0x80 >> (x & 7));
    for (std::size_t p = 0; p < 6; ++p) {
        std::uint8_t& b = planes_[p][static_cast<std::size_t>(at)];
        b = static_cast<std::uint8_t>(color >> p & 1 ? b | bit : b & ~bit);
    }
}

void Planes::fill(int x, int y, int width, int height, int color) {
    work.dotted += count(std::ptrdiff_t{height} * (width / 16 + 1));
    for (int j = y; j < y + height; ++j)
        for (int i = x; i < x + width; ++i) set(i, j, color);
}

void Canvas::checker(int x, int y, int height, int color) {
    work.dotted += count(height);
    for (int j = 0; j < (height & ~1); ++j)
        for (int i = j & 1; i < 16; i += 2) set(x + i, y + j, color);
}

void Canvas::water() {
    work.dotted += kViewHeight * kViewWidth / 16;
    for (int y = 0; y < kViewHeight; ++y)
        for (int x = y & 1 ? 2 : 0; x < kViewWidth; x += 4) set(x, y, 0x13);
}

void Canvas::clear_rows(int first, int count) {
    ++work.copies;
    work.copied += static_cast<std::uint32_t>(3 * count * kRow);
    for (auto& plane : planes_)
        std::fill_n(plane.begin() + first * kRow, count * kRow, std::uint8_t{0});
}

void Planes::stencil(std::span<const std::uint8_t> image, std::size_t row, std::span<const std::uint8_t> cover, std::size_t cover_row,
                     int x, int y, int width, int height) {
    const auto w = static_cast<std::size_t>(width), h = static_cast<std::size_t>(height);
    ++work.blits;
    work.masked += count(std::ptrdiff_t{6} * height * (width / 16 + 1));
    if (image.size() < 6 * h * row || (!cover.empty() && cover.size() < h * cover_row))
        throw std::out_of_range("Bild ausserhalb des Puffers bei " + std::to_string(x) + "," + std::to_string(y));
    for (std::size_t j = 0; j < h; ++j)
        for (std::size_t i = 0; i < w; ++i) {
            const auto bit = [&](std::span<const std::uint8_t> s, std::size_t at) { return s[at + i / 8] >> (7 - i % 8) & 1; };
            if (!cover.empty() && !bit(cover, j * cover_row)) continue;
            int color = 0;
            for (std::size_t p = 0; p < 6; ++p) color |= bit(image, (p * h + j) * row) << p;
            set(x + static_cast<int>(i), y + static_cast<int>(j), color);
        }
}

void Canvas::stencil(const Part& image, const Part* mask, int x, int y, int width, int height) {
    const auto part = [&](const Part& one) {
        const auto all = std::span<const std::uint8_t>(g_.buffer(one.slot));
        if (all.size() <= one.from) throw std::out_of_range("Symbol ausserhalb des Puffers: " + std::to_string(one.slot) + "+" + std::to_string(one.from));
        return all.subspan(one.from);
    };
    Planes::stencil(part(image), image.row, mask ? part(*mask) : std::span<const std::uint8_t>{}, mask ? mask->row : 0, x, y, width, height);
}

void Canvas::copy_from(const Canvas& other, std::size_t x, std::size_t y, std::size_t bytes, std::size_t rows) {
    work.moved += count(static_cast<std::ptrdiff_t>(3 * bytes * rows));
    for (std::size_t p = 0; p < 6; ++p)
        for (std::size_t at = y * kRow + x; at < (y + rows) * kRow; at += kRow)
            std::ranges::copy(std::span(other.planes_[p]).subspan(at, bytes), std::span(planes_[p]).subspan(at, bytes).begin());
}

void Canvas::put(const ViewPixels& view) {
    for (std::size_t i = 0; i < view.size(); ++i)
        set(static_cast<int>(i % kViewWidth), static_cast<int>(i / kViewWidth), view[i]);
}

std::vector<std::uint8_t> Planes::all_pixels() const {
    std::vector<std::uint8_t> out(8 * kPlane);
    for (std::size_t p = 0; p < 6; ++p)
        for (std::size_t i = 0; i < out.size(); ++i)
            out[i] = static_cast<std::uint8_t>(out[i] | (planes_[p][i / 8] >> (7 - i % 8) & 1) << p);
    return out;
}

ViewPixels Canvas::pixels() const {
    ViewPixels out{};
    for (std::size_t p = 0; p < 6; ++p)
        for (std::size_t i = 0; i < out.size(); ++i) {
            const std::size_t x = i % kViewWidth, y = i / kViewWidth;
            out[i] = static_cast<std::uint8_t>(out[i] | (planes_[p][y * kRow + x / 8] >> (7 - x % 8) & 1) << p);
        }
    return out;
}

}  // namespace bc
