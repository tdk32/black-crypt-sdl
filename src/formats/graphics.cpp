#include "formats/graphics.h"

#include <algorithm>
#include <stdexcept>

#include "formats/big_endian.h"

namespace bc {
namespace {
constexpr std::size_t kChipSizes = 0x1DA02, kFastSizes = 0x1DA7E;  // Puffergroessen, 32 Bit, 0 = Ende
constexpr std::size_t kInterfaceDirectory = 0x1DC54;
constexpr std::size_t kTileDirectory[3] = {0x1DE10, 0x1DE5A, 0x1DE86};
constexpr std::size_t kTileKinds = 0x21FCE, kFountainSizes = 0x21FE8, kSoundSizes = 0x22002;
constexpr std::size_t kMonsterTable = 0x2223A, kMonsterTableSize = 0x57A;
constexpr std::size_t kMonsterBlits = 0x22244, kFountainBlits = 0x253C6;

std::span<const std::uint8_t> part(std::span<const std::uint8_t> file, std::size_t& pos, std::size_t size) {
    if (size > file.size() - pos) throw std::runtime_error("Grafikdatei zu kurz");
    const auto out = file.subspan(pos, size);
    pos += size;
    return out;
}

void put(std::span<const std::uint8_t> from, std::span<std::uint8_t> to) {
    if (from.size() > to.size()) throw std::runtime_error("Grafikblock zu gross");
    std::ranges::copy(from, to.begin());
}
}  // namespace

std::vector<std::uint8_t> unpack_rle(std::span<const std::uint8_t> data, std::size_t& pos) {
    const BigEndianReader in(data);
    std::vector<std::uint8_t> out;
    for (;;) {
        const std::uint8_t control = in.u8(pos++);
        if (control == 0) return out;
        const std::size_t count = control >> 1;
        if (count == 0) throw std::runtime_error("RLE: Laenge 0");
        if (control & 1) {
            for (std::size_t i = 0; i < count; ++i) out.push_back(in.u8(pos++));
        } else {
            out.insert(out.end(), count, in.u8(pos++));
        }
    }
}

void mirror_rows(std::span<const std::uint8_t> from, std::span<std::uint8_t> to, std::size_t bytes_per_row, std::size_t rows) {
    if (from.size() < bytes_per_row * rows || to.size() < bytes_per_row * rows) throw std::out_of_range("Spiegeln");
    for (std::size_t y = 0; y < rows; ++y)
        for (std::size_t x = 0; x < bytes_per_row; ++x) {
            unsigned b = from[y * bytes_per_row + x];
            b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
            b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
            b = (b & 0xAA) >> 1 | (b & 0x55) << 1;
            to[y * bytes_per_row + bytes_per_row - 1 - x] = static_cast<std::uint8_t>(b);
        }
}

std::size_t Graphics::index(int slot) {
    if (slot >= 0 && slot < 0x78 && slot % 4 == 0) return static_cast<std::size_t>(slot / 4);
    if (slot >= 0xAC && slot < 0xF0 && slot % 4 == 0) return static_cast<std::size_t>(30 + (slot - 0xAC) / 4);
    throw std::out_of_range("Grafikpuffer");
}

void Graphics::set16(std::size_t at, std::uint16_t value) {
    set8(at, static_cast<std::uint8_t>(value >> 8));
    set8(at + 1, static_cast<std::uint8_t>(value));
}

void Graphics::set32(std::size_t at, std::uint32_t value) {
    set16(at, static_cast<std::uint16_t>(value >> 16));
    set16(at + 2, static_cast<std::uint16_t>(value));
}

Graphics::Graphics(const GameProgram& program) : code_(program.code) {
    const auto sizes = [this](std::size_t table, int slot) {
        for (; u32(table) != 0; table += 4, slot += 4) {
            if (u32(table) > 0x20000) throw std::runtime_error("Puffergroesse ungueltig");
            buffers_.at(index(slot)).resize(u32(table));
        }
    };
    sizes(kChipSizes, 0);
    sizes(kFastSizes, 0xB0);
    buffers_[index(kScratch)].resize(0x5550);  // Rest des Bildspeichers hinter den zwei Bildern (+0x1D9E6)
}

std::size_t Graphics::load(std::span<const std::uint8_t> file, std::size_t directory) {
    std::size_t pos = 0;
    for (; u16(directory) != 0; directory += 6) {
        const auto raw = part(file, pos, u16(directory));
        const auto to = buffer(u16(directory + 4));
        std::size_t used = 0;
        if (u16(directory + 2) != 0) put(unpack_rle(raw, used), to);
        else put(raw, to);
    }
    return pos;
}

void Graphics::load_interface(std::span<const std::uint8_t> bcdfa) { load(bcdfa, kInterfaceDirectory); }

void Graphics::load_tiles(std::span<const std::uint8_t> file, int set) {
    if (set < 1 || set > 3) throw std::out_of_range("Kachelsatz");
    load(file, kTileDirectory[set - 1]);
    // Gespiegelte Tuerteile und Bodenplatten herstellen (+0x1DDA8)
    const struct { int slot; std::size_t from, to, width, rows; } mirrored[] = {
        {0xBC, 0x267C, 0x2D3C, 32, 0x36}, {0xBC, 0x2B8C, 0x324C, 16, 0x24},
        {0xC0, 0x25E0, 0x2D3C, 32, 0x3C}, {0xC0, 0x2B80, 0x32DC, 16, 0x25}};
    for (const auto& m : mirrored) {
        const auto b = buffer(m.slot);
        mirror_rows(b.subspan(m.from), b.subspan(m.to), m.width / 8, m.rows * 6);
    }
}

void Graphics::load_monsters(std::span<const std::uint8_t> file, int map) {
    if (map < 1 || map > 13) throw std::out_of_range("Kartennummer");
    const std::size_t entry = 2 * static_cast<std::size_t>(map - 1);
    std::size_t pos = 0, used = 0;
    put(part(file, pos, kMonsterTableSize), std::span(code_).subspan(kMonsterTable, kMonsterTableSize));
    put(unpack_rle(part(file, pos, u32(kMonsterTable)), used), buffer(kSprites));
    put(part(file, pos, 0x78C), buffer(0x18));
    if (u16(kFountainSizes + entry) != 0) {
        put(part(file, pos, 0x10E0), buffer(kFountain).subspan(0x17AC));
        put(part(file, pos, 0x70), std::span(code_).subspan(kFountainBlits, 0x70));
        put(part(file, pos, u16(kFountainSizes + entry)), buffer(0x24));
        for (std::size_t i = 0; i < 4; ++i) set16(kFountainBlits + 28 * i, 0x24);
    }
    put(part(file, pos, u16(kSoundSizes + entry)), buffer(0x28).subspan(0x70AE));
    for (std::size_t i = 0; i < 42; ++i) set16(kMonsterBlits + 28 * i, kSprites);
    map_ = map;
    tile_kind_ = u16(kTileKinds + entry);
}

void Graphics::set_portraits(std::span<const std::uint8_t> portraits) { put(portraits, buffer(0).subspan(0x1390)); }

DungeonColors load_dungeon_colors(std::span<const std::uint8_t> code, int ramp) {
    constexpr std::size_t kColors = 0x27AC0, kRamps = 0x27B00, kFixed = 26, kStones = 6;
    if (ramp < 0 || ramp >= kRampCount) throw std::out_of_range("Farbreihe");
    const BigEndianReader in(code);
    DungeonColors colors{};
    for (std::size_t i = 0; i < kFixed; ++i) colors[i] = in.u16(kColors + 2 * i);
    for (std::size_t i = 0; i < kStones; ++i) colors[kFixed + i] = in.u16(kRamps + 2 * (kStones * static_cast<std::size_t>(ramp) + i));
    return colors;
}

}  // namespace bc
