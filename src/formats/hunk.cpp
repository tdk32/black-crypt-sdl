#include "formats/hunk.h"

#include <array>
#include <cstddef>
#include <stdexcept>

#include "formats/big_endian.h"

namespace bc {
namespace {

struct Hunk {
    std::size_t size = 0;
    std::span<const std::uint8_t> data;
};

std::vector<Hunk> read_hunks(std::span<const std::uint8_t> file) {
    const BigEndianReader in(file);
    if (in.u32(0) != 0x3F3 || in.u32(4) != 0) throw std::runtime_error("bcdft: kein Amiga-Programm");
    const std::size_t count = in.u32(8);
    if (count != 7) throw std::runtime_error("bcdft: unerwartete Hunk-Anzahl");
    std::vector<Hunk> hunks(count);
    std::size_t at = 20 + 4 * count;
    for (std::size_t i = 0; i < count; ++i) {
        hunks[i].size = std::size_t{in.u32(20 + 4 * i) & 0x3FFFFFFF} * 4;
        for (;;) {
            const std::uint32_t kind = in.u32(at) & 0x3FFFFFFF;
            at += 4;
            if (kind == 0x3F2) break;  // Ende des Hunks
            const std::size_t length = std::size_t{in.u32(at) & 0x3FFFFFFF} * 4;
            at += 4;
            if (kind == 0x3EB) continue;  // BSS: nur Groesse
            if (kind != 0x3E9 && kind != 0x3EA) throw std::runtime_error("bcdft: unerwarteter Hunk");
            if (at > file.size() || length > file.size() - at) throw std::out_of_range("bcdft: Hunk zu lang");
            hunks[i].data = file.subspan(at, length);
            at += length;
        }
    }
    return hunks;
}

// LZ77 aus Hunk 4 (+0x74). Gelesen wird rueckwaerts; die Code-Tabellen stehen im Programm selbst.
class Unpacker {
public:
    Unpacker(std::span<const std::uint8_t> engine, std::span<const std::uint8_t> packed)
        : tables_(engine), packed_(packed), pos_(0x14BED) {
        if (engine.size() != 496) throw std::runtime_error("bcdft: unbekannte Entpackroutine");
        literals_ = tables_.u16(0x1D6);
        bits_ = tables_.u8(0x1D8);
        runs_ = tables_.u32(0x1DA);
    }

    std::vector<std::uint8_t> run() {
        std::vector<std::uint8_t> out;
        for (;;) {
            for (; literals_ != 0; --literals_) out.push_back(byte());
            if (--runs_ == 0) return out;
            unsigned group = 0;
            const std::size_t length = read_length(group);
            read_literals(group);
            const std::size_t distance = read_distance(group);
            if (distance > out.size()) throw std::runtime_error("bcdft: Verweis vor den Anfang");
            for (std::size_t i = 0; i < length; ++i) out.push_back(out[out.size() - distance]);
            if (out.size() > 0x100000) throw std::runtime_error("bcdft: entpackte Daten zu gross");
        }
    }

private:
    std::uint8_t byte() {
        if (pos_ == 0) throw std::out_of_range("bcdft: gepackte Daten zu kurz");
        return packed_.u8(--pos_);
    }

    unsigned bit() {
        unsigned out = bits_ >> 7;
        bits_ = static_cast<std::uint8_t>(bits_ << 1);
        if (bits_ == 0) {  // das letzte Bit war nur die Endemarke und wird wieder zur Marke
            const unsigned marker = out;
            bits_ = byte();
            out = bits_ >> 7;
            bits_ = static_cast<std::uint8_t>((unsigned{bits_} << 1) | marker);
        }
        return out;
    }

    unsigned bits(unsigned count, unsigned value = 0) {
        for (; count != 0; --count) value = value << 1 | bit();
        return value;
    }

    std::size_t read_length(unsigned& group) {
        for (group = 0; group < 4; ++group)
            if (bit() == 0) {
                if (group < 3) return group + 2;
                return 5;
            }
        group = 3;
        if (bit() == 0) return bits(3) + 6;
        const std::uint8_t length = byte();
        return length != 0 ? length : 256;
    }

    void read_literals(unsigned group) {
        if (bit() == 0) {
            literals_ = bit();
            return;
        }
        const bool large = bit() != 0;
        const unsigned base = large ? tables_.u8(0x126 + group) : 2;
        literals_ = bits(tables_.u8(0x12A + group + (large ? 4 : 0))) + base;
    }

    std::size_t read_distance(unsigned group) {
        std::size_t base = 0;
        unsigned row = group;
        if (bit() != 0) {
            const bool far = bit() != 0;
            base = tables_.u16((far ? 0x180 : 0x178) + 2 * group);
            row += far ? 8 : 4;
        }
        const std::uint8_t width = tables_.u8(0x188 + row);
        const unsigned high = width & 0x80 ? byte() : 0;
        return base + bits(width & 0x0F, high) + 1;
    }

    BigEndianReader tables_, packed_;
    std::size_t pos_;
    unsigned literals_ = 0;
    std::uint8_t bits_ = 0;
    std::uint32_t runs_ = 0;
};

}  // namespace

GameProgram load_program(std::span<const std::uint8_t> file) {
    const BigEndianReader in(file);
    std::size_t at = 0;
    const auto next = [&] { at += 4; return in.u32(at - 4); };
    if (next() != 0x3F3 || next() != 0) throw std::runtime_error("kein Amiga-Programm");
    const std::size_t count = next();
    if (count == 0 || count > 64) throw std::runtime_error("unerwartete Hunk-Anzahl");
    at += 8;
    std::vector<std::vector<std::uint8_t>> hunks(count);
    std::vector<std::uint32_t> bases{kCodeBase};
    std::size_t total = 0;
    for (auto& hunk : hunks) {
        const std::size_t size = std::size_t{next() & 0x3FFFFFFF} * 4;
        if ((total += size) > 0x100000) throw std::runtime_error("Programm zu gross");
        hunk.resize(size);
        bases.push_back(bases.back() + static_cast<std::uint32_t>(size) + (bases.size() == 1 ? 4 : 0));
    }
    for (std::size_t i = 0; i < count;) {
        const std::uint32_t kind = next() & 0x3FFFFFFF;
        if (kind == 0x3F2) {
            ++i;
        } else if (kind == 0x3E9 || kind == 0x3EA) {
            const std::size_t length = std::size_t{next() & 0x3FFFFFFF} * 4;
            if (length > hunks[i].size()) throw std::out_of_range("Hunk zu lang");
            for (std::size_t k = 0; k < length; ++k) hunks[i][k] = in.u8(at++);
        } else if (kind == 0x3EB) {
            next();
        } else if (kind == 0x3EC) {
            while (std::uint32_t number = next()) {
                const std::uint32_t target = next();
                if (target >= count) throw std::out_of_range("Verweis auf unbekannten Hunk");
                for (; number != 0; --number) {
                    const std::size_t to = next();
                    const std::uint32_t value = BigEndianReader(hunks[i]).u32(to) + bases[target];
                    for (std::size_t k = 0; k < 4; ++k) hunks[i][to + k] = static_cast<std::uint8_t>(value >> (24 - 8 * k));
                }
            }
        } else {
            throw std::runtime_error("unerwarteter Hunk");
        }
    }
    GameProgram out{std::move(hunks[0]), {}};
    for (std::size_t i = 1; i < count; ++i) out.variables.insert(out.variables.end(), hunks[i].begin(), hunks[i].end());
    return out;
}

GameProgram load_game_program(std::span<const std::uint8_t> bcdft) {
    const auto hunks = read_hunks(bcdft);
    const auto unpacked = Unpacker(hunks[4].data, hunks[5].data).run();
    const BigEndianReader in(unpacked);
    std::size_t at = 0;
    const auto next = [&] { at += 4; return in.u32(at - 4); };

    // Drei Abschnitte (S1, S2, S3) aus Datenbloecken und Adressen, die der Lader anpasst (Hunk 4 +0x1C)
    std::array<std::vector<std::uint8_t>, 3> sections;
    std::array<std::uint32_t, 3> bases{};
    std::uint32_t base = 0x80004 + static_cast<std::uint32_t>(hunks[0].size);
    for (std::size_t i = 0; i < 3; ++i) {
        if (hunks[i + 1].size > 0x100000) throw std::runtime_error("bcdft: Abschnitt zu gross");
        base += 4;
        bases[i] = base;
        sections[i].resize(hunks[i + 1].size);
        base += static_cast<std::uint32_t>(hunks[i + 1].size);
    }
    if (bases[0] != kCodeBase || bases[1] != kVariablesBase) throw std::runtime_error("bcdft: andere Fassung");
    for (auto& section : sections)
        for (std::uint32_t head = next(); (head & 0x80000000u) == 0; head = next()) {
            if ((head & 0x40000000u) == 0) {
                const std::size_t length = std::size_t{head} * 4;
                if (length > section.size()) throw std::out_of_range("bcdft: Datenblock zu lang");
                for (std::size_t i = 0; i < length; ++i) section[i] = in.u8(at++);
                continue;
            }
            for (std::uint32_t count = next(); count != 0; count = next()) {
                const std::uint32_t target = bases.at(next());
                for (std::size_t to = 0; count != 0; --count) {
                    to += next();
                    const std::uint32_t value = BigEndianReader(section).u32(to) + target;
                    for (std::size_t i = 0; i < 4; ++i) section[to + i] = static_cast<std::uint8_t>(value >> (24 - 8 * i));
                }
            }
        }
    return {std::move(sections[0]), std::move(sections[1])};
}

std::string code_text(std::span<const std::uint8_t> code, std::size_t offset) {
    std::string text;
    for (; offset != 0 && offset < code.size() && code[offset] != 0; ++offset) text += static_cast<char>(code[offset]);
    return text;
}

}  // namespace bc
