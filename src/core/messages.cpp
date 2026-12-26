#include "core/messages.h"

#include <algorithm>
#include <span>

#include "formats/ehb.h"

namespace bc {

void MessageLine::show(const std::string& text, int color, int tenths) {
    text_ = text.substr(0, 39);
    color_ = color;
    left_ = tenths * 5;
}

void MessageLine::announce(const std::string& text) {
    // Der Ringpuffer des Originals fasst 126 Zeichen; ist er voll, laeuft die Schrift dort schneller weiter
    for (const char c : text + ' ') queue_.push_back(c);
}

void MessageLine::next_frame() {
    if (left_ > 0 && --left_ == 0) text_.clear();
    odd_ = !odd_;
    if (queue_.size() > 126) shift_ -= 4;
    else if (odd_) --shift_;
    if (shift_ < 0) {
        shift_ = 15;
        std::ranges::rotate(shown_, shown_.begin() + 2);
        for (std::size_t i = kColumns - 2; i < kColumns; ++i) {
            shown_[i] = queue_.empty() ? ' ' : queue_.front();
            if (!queue_.empty()) queue_.pop_front();
        }
    }
    if (odd_) dimmed_ = std::clamp(dimmed_ + (left_ > 0 ? 1 : -1), 0, 8);
}

std::vector<std::uint32_t> MessageLine::to_argb(const Graphics& g) const {
    std::vector<std::uint32_t> out(kWidth * kHeight, 0xFF000000u);
    const std::span<const std::uint8_t> font = g.buffer(0xE0);
    const auto draw = [&](char c, int x, std::size_t gradient) {
        const std::size_t glyph = 8u * static_cast<std::uint8_t>(c - 0x20);
        if (glyph + 8 > font.size()) return;
        for (std::size_t row = 0; row < kHeight; ++row) {
            std::array<std::uint16_t, 32> one{};
            one[0] = g.u16(gradient + 2 * row);
            const std::uint32_t color = make_ehb_palette(one)[0];
            for (int bit = 0; bit < 8; ++bit)
                if (font[glyph + row] >> (7 - bit) & 1 && x + bit >= 0 && x + bit < kWidth)
                    out[row * kWidth + static_cast<std::size_t>(x + bit)] = color;
        }
    };
    // Die ersten zwei Spalten liegen links vom Bild
    for (std::size_t i = 0; i < kColumns; ++i)
        draw(shown_[i], 8 * (static_cast<int>(i) - 2) + shift_, 0x1E6A8 + 16 * static_cast<std::size_t>(dimmed_));
    int x = 8 * ((39 - static_cast<int>(text_.size())) / 2 + 1);
    for (const char c : text_) draw(c, x, 0x1E738 + 16 * static_cast<std::size_t>(color_)), x += 8;
    return out;
}

}  // namespace bc
