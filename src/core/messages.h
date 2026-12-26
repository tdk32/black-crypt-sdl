#pragma once
// Textzeile unter dem Spielbildschirm: feste Meldung in der Mitte, dahinter eine Laufschrift.
// Belege: re/notes/paneele.md
#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "formats/graphics.h"

namespace bc {

class MessageLine {
public:
    static constexpr int kRow = 202, kHeight = 8, kWidth = 320;  // Lage unter dem Bild zu 320x200

    // +0x1F3A8: color 0 bis 4, Dauer in Zehntelsekunden
    void show(const std::string& text, int color, int tenths);
    void announce(const std::string& text);  // +0x1F354: an die Laufschrift anhaengen
    void next_frame();                       // +0x1F1D4, +0x1F43C: jedes Bild (1/50 s)
    std::vector<std::uint32_t> to_argb(const Graphics& graphics) const;

private:
    static constexpr int kColumns = 42;
    std::string text_;
    int color_ = 0, left_ = 0;
    std::deque<char> queue_;
    std::array<char, kColumns> shown_ = [] { std::array<char, kColumns> a; a.fill(' '); return a; }();
    int shift_ = 15;    // Punkte bis zum naechsten Zeichenpaar
    int dimmed_ = 0;    // 0 bis 8: Laufschrift tritt hinter die Meldung zurueck
    bool odd_ = false;
};

}  // namespace bc
