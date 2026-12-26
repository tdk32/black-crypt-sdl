#include "formats/adf.h"

#include <cstddef>
#include <set>
#include <stdexcept>

#include "formats/big_endian.h"

namespace bc {
namespace {

constexpr std::size_t kBlock = 512, kSize = 901120, kTable = 72, kOldData = 488;  // OFS: 24 Bytes Kopf je Datenblock
constexpr std::uint32_t kFile = 0xFFFFFFFD;  // -3

class Disk {
public:
    explicit Disk(std::span<const std::uint8_t> data) : data_(data) {
        if (data.size() != kSize && data.size() != 2 * kSize) throw std::runtime_error("ADF: falsche Groesse");
        if (data[0] != 'D' || data[1] != 'O' || data[2] != 'S' || data[3] > 5) throw std::runtime_error("ADF: keine AmigaDOS-Diskette");
        fast_ = (data[3] & 1) != 0;
    }

    std::span<const std::uint8_t> block(std::size_t n) const {
        if (n == 0 || n >= data_.size() / kBlock) throw std::runtime_error("ADF: Block ausserhalb der Diskette");
        return data_.subspan(n * kBlock, kBlock);
    }

    // Verwaltungsblock: Die Summe aller Langworte ist 0
    BigEndianReader header(std::size_t n) const {
        const BigEndianReader in(block(n));
        std::uint32_t sum = 0;
        for (std::size_t i = 0; i < kBlock; i += 4) sum += in.u32(i);
        if (sum != 0) throw std::runtime_error("ADF: Pruefsumme von Block " + std::to_string(n) + " ist falsch");
        return in;
    }

    std::size_t root() const { return data_.size() / kBlock / 2; }

    std::vector<std::uint8_t> file(std::size_t n) const {
        BigEndianReader in = header(n);
        const std::size_t size = in.u32(324);
        std::vector<std::uint8_t> out;
        std::set<std::size_t> seen;
        for (std::uint32_t number = 0;;) {
            if (!seen.insert(n).second) throw std::runtime_error("ADF: Schleife in der Blockliste");
            const std::size_t count = in.u32(8);
            if (count > kTable) throw std::runtime_error("ADF: Blockliste zu lang");
            for (std::size_t i = 0; i < count; ++i) {
                const std::size_t at = in.u32(24 + 4 * (kTable - 1 - i));
                if (fast_) {
                    const auto all = block(at);
                    out.insert(out.end(), all.begin(), all.end());
                    continue;
                }
                const BigEndianReader head = header(at);
                const std::size_t length = head.u32(12);
                if (head.u32(0) != 8 || head.u32(8) != ++number || length > kOldData) throw std::runtime_error("ADF: Datenblock ist beschaedigt");
                const auto part = block(at).subspan(24, length);
                out.insert(out.end(), part.begin(), part.end());
            }
            n = in.u32(504);  // Fortsetzung der Blockliste
            if (n == 0) break;
            in = header(n);
        }
        if (out.size() < size) throw std::runtime_error("ADF: Datei ist unvollstaendig");
        out.resize(size);
        return out;
    }

private:
    std::span<const std::uint8_t> data_;
    bool fast_ = false;
};

}  // namespace

std::map<std::string, std::vector<std::uint8_t>> read_adf(std::span<const std::uint8_t> data) {
    const Disk disk(data);
    const BigEndianReader root = disk.header(disk.root());
    if (root.u32(0) != 2 || root.u32(508) != 1) throw std::runtime_error("ADF: kein Hauptverzeichnis");
    std::map<std::string, std::vector<std::uint8_t>> out;
    std::set<std::size_t> seen;
    for (std::size_t i = 0; i < kTable; ++i)
        for (std::size_t at = root.u32(24 + 4 * i); at != 0;) {
            if (!seen.insert(at).second) throw std::runtime_error("ADF: Schleife im Verzeichnis");
            const BigEndianReader in = disk.header(at);
            if (in.u32(508) == kFile) {
                std::string name;
                for (std::size_t k = 0; k < in.u8(432) && k < 30; ++k) name += static_cast<char>(in.u8(433 + k));
                out[name] = disk.file(at);
            }
            at = in.u32(496);  // naechster Eintrag mit demselben Hashwert
        }
    return out;
}

}  // namespace bc
