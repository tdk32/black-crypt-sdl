#include "core/mixer.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

#include "core/sound.h"

namespace bc {
namespace {
constexpr std::size_t kSounds = 0x26C9A, kMonsters = 0x26D44, kSteps = 0x26DAE, kCries = 0x26E56, kEntry = 6;
constexpr std::uint16_t kSilentWords = 0x10;
// Tiefpaesse des Amiga 500, gerechnet aus den Bauteilen, nicht nachgemessen: fest am Ausgang 360 Ohm und 0,1 uF, dahinter der
// zuschaltbare (Power-LED) mit 10 kOhm, 6,8 nF und 3,9 nF. Intro und Abspann schalten ihn ein, kein Programm schaltet ihn aus.
constexpr double kFilter = 4421, kLedFilter = 3091, kLedQuality = 0.66;  // Hz, Hz, Guete
}  // namespace

// ---- Kanaele ----

void Paula::start(std::size_t channel) {
    Registers& r = registers_.at(channel);
    r.on = true;
    voices_[channel] = {r.at, 2u * r.words, 0, voices_[channel].value};
}

void Paula::stop(std::size_t channel) {
    registers_.at(channel).on = false;  // der letzte Wert bleibt am Ausgang stehen, bis der Kanal wieder startet
}

// Mittelwert des Kanals ueber so viele Takte
float Paula::next(std::size_t channel, double ticks) {
    const Registers& r = registers_[channel];
    Voice& v = voices_[channel];
    const float volume = static_cast<float>(std::min<int>(r.volume & 0x7F, 64)) / 64.0f;
    if (!r.on || r.period == 0) return v.value * volume;
    const double step = std::max<double>(r.period, 124);  // schneller holt Paula keine Werte
    double sum = 0;
    for (double left = ticks; left > 0;) {
        if (v.wait <= 0) {
            if (v.left == 0) {
                v.at = r.at;
                v.left = r.words != 0 ? 2u * r.words : 0x20000u;
            }
            v.value = v.at < memory.size() ? static_cast<float>(static_cast<std::int8_t>(memory[v.at])) / 128.0f : 0.0f;
            ++v.at, --v.left;
            v.wait += step;
        }
        const double part = std::min(left, v.wait);
        sum += part * static_cast<double>(v.value);
        v.wait -= part;
        left -= part;
    }
    return static_cast<float>(sum / ticks) * volume;
}

void Paula::render(std::span<float> out, int rate) {
    const double ticks = kClock / rate;
    const double keep = 1 - std::exp(-2 * std::numbers::pi * kFilter / rate);
    // Zweistufig als ueblicher biquadratischer Tiefpass
    const double turn = 2 * std::numbers::pi * kLedFilter / rate, alpha = std::sin(turn) / (2 * kLedQuality), a0 = 1 + alpha;
    const double b = (1 - std::cos(turn)) / 2 / a0, a1 = -2 * std::cos(turn) / a0, a2 = (1 - alpha) / a0;
    for (std::size_t i = 0; i + 1 < out.size(); i += 2) {
        const float zero = next(0, ticks), one = next(1, ticks), two = next(2, ticks), three = next(3, ticks);
        const std::array<float, 2> side{(zero + three) / 2, (one + two) / 2};
        for (std::size_t k = 0; k < 2; ++k) {
            Side& s = sides_[k];
            const double x = s.smooth += (static_cast<double>(side[k]) - s.smooth) * keep;
            const double y = b * (x + 2 * s.x1 + s.x2) - a1 * s.y1 - a2 * s.y2;
            s.x2 = std::exchange(s.x1, x), s.y2 = std::exchange(s.y1, y);
            out[i + k] = static_cast<float>(y);
        }
    }
}

// ---- Geraeusche ----

std::uint16_t Mixer::word(std::size_t at) const { return static_cast<std::uint16_t>(code_.at(at) << 8 | code_.at(at + 1)); }

void Mixer::load(std::span<const std::uint8_t> code, std::span<const std::uint8_t> samples) {
    code_.assign(code.begin(), code.end());
    paula.memory.assign(kSamples, 0);
    paula.memory.insert(paula.memory.end(), samples.begin(), samples.end());
}

void Mixer::set(std::size_t entry, int volume, int channel) {
    orders_.at(static_cast<std::size_t>(channel)) = {2, entry, static_cast<std::uint16_t>(volume)};
}

void Mixer::play(int number, int volume, int channel) { set(kSounds + kEntry * static_cast<std::size_t>(number), volume, channel); }

void Mixer::monster(std::size_t table, int gfx, int volume, int channel) {
    for (std::size_t at = kMonsters; word(at) != 0; at += 4) {
        if (word(at) != gfx) continue;
        const std::size_t entry = table + kEntry * word(at + 2);
        if (word(entry) != 0) set(entry, volume, channel);
        return;
    }
}

void Mixer::step(int gfx, int volume, int channel) { monster(kSteps, gfx, volume, channel); }
void Mixer::cry(int gfx, int volume, int channel) { monster(kCries, gfx, volume, channel); }

void Mixer::play(const GameState& state, int number, bool at_place, int x, int y) {
    if (state.u16(var::Resting) == 2) return;
    const Loudness l = at_place ? loudness_at(state, x, y) : Loudness{64, 64};
    if (l.right != 0) play(number, l.right, 1);
    if (l.left != 0) play(number, l.left, 0);
}

void Mixer::frame() {
    for (std::size_t c = 4; c-- > 0;) {
        Order& order = orders_[c];
        if (order.state < 0) continue;
        if (order.state == 2) {
            paula.stop(c);
        } else if (order.state == 1) {
            paula[c].at = kSamples + word(order.entry);
            paula[c].words = word(order.entry + 2);
            paula[c].volume = order.volume;
            paula[c].period = word(order.entry + 4);
            paula.start(c);
        } else {
            paula[c].words = kSilentWords;
            paula[c].at = kSilence;
        }
        --order.state;
    }
}

void Mixer::silence() {
    orders_ = {};
    for (std::size_t c = 0; c < 4; ++c) paula.stop(c);
}

}  // namespace bc
