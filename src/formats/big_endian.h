#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace bc {

// Der Amiga speichert Big-Endian. Jeder Zugriff wird auf Grenzen geprueft.
class BigEndianReader {
public:
    explicit BigEndianReader(std::span<const std::uint8_t> data) : data_(data) {}

    std::uint8_t u8(std::size_t off) const {
        if (off >= data_.size()) throw std::out_of_range("Lesen hinter Dateiende");
        return data_[off];
    }
    std::uint16_t u16(std::size_t off) const {
        return static_cast<std::uint16_t>((u8(off) << 8) | u8(off + 1));
    }
    std::uint32_t u32(std::size_t off) const {
        return (static_cast<std::uint32_t>(u16(off)) << 16) | u16(off + 2);
    }

private:
    std::span<const std::uint8_t> data_;
};

}  // namespace bc
