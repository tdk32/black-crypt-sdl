#include "core/music.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace bc {
namespace {
// MMD0: Zeiger im Kopf
constexpr std::size_t kSong = 8, kBlocks = 16, kSamples = 24;
// MMD0song
constexpr std::size_t kInstrumentSize = 8, kInstrumentVolume = 6, kInstrumentPitch = 7, kBlockCount = 0x1F8, kLength = 0x1FA, kSequence = 0x1FC,
    kTempoAt = 0x2FC, kPitch = 0x2FE, kFlags = 0x2FF, kSpeed = 0x301, kTrackVolume = 0x302, kMasterVolume = 0x312;
constexpr int kHexVolume = 1 << 4;
constexpr int kSetVolume = 0xC;                // der einzige Befehl mit Wirkung; F im Schlussstueck ist nur ein Zeichen fuer die Blitze

constexpr std::array<std::uint16_t, 72> kPeriods{  // +0x1396
    856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453, 428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
    214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113, 214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113,
    214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113, 214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113};
constexpr int kHighest = 0x3E;
}  // namespace

Music::Music(std::span<const std::uint8_t> module) : data_(module.begin(), module.end()) {
    if (data_.size() < 0x34 || u32(0) != 0x4D4D4430) throw std::runtime_error("Musik ist kein MMD0");
    data_.resize(std::min<std::size_t>(data_.size(), u32(4)));
    song_ = u32(kSong), blocks_ = u32(kBlocks), samples_ = u32(kSamples);
    tempo_ = std::max<int>(u16(song_ + kTempoAt), 11);  // bis 10 gilt eine Tabelle, die keines der Stuecke braucht
    speed_ = std::max<int>(u8(song_ + kSpeed), 1);
}

std::uint8_t Music::u8(std::size_t at) const {
    if (at >= data_.size()) throw std::out_of_range("Musik ist abgeschnitten");
    return data_[at];
}

void Music::begin(Paula& paula) {
    paula.memory.assign(kSilence, 0);
    paula.memory.insert(paula.memory.end(), data_.begin(), data_.end());
    const int master = u8(song_ + kMasterVolume);
    for (std::size_t t = 0; t < kTracks; ++t) tracks_[t].loudness = u8(song_ + kTrackVolume + t) * master >> 4;
    counter_ = speed_;
    row_ = position_ = 0;
}

void Music::note(Paula& paula, std::size_t channel, int pitch) {
    Track& t = tracks_[channel];
    const std::uint32_t sample = u32(samples_ + 4u * t.instrument);
    if (sample == 0) return;
    const std::size_t instrument = song_ + kInstrumentSize * t.instrument;
    paula.stop(channel);
    pitch += static_cast<std::int8_t>(u8(song_ + kPitch)) + static_cast<std::int8_t>(u8(instrument + kInstrumentPitch)) - 1;
    while (pitch < 0) pitch += 12;
    if (pitch > kHighest) pitch -= 12;
    const std::uint32_t at = kSilence + sample + 6;
    const std::uint16_t repeat = u16(instrument), repeated = u16(instrument + 2);  // in Worten
    Paula::Registers& r = paula[channel];
    r.volume = t.volume;
    r.at = at;
    if (repeated <= 1) {
        r.words = static_cast<std::uint16_t>(u32(sample) >> 1);
        t.loop = 0, t.loop_words = 1;  // Stille
    } else {
        r.words = repeat != 0 ? repeat : repeated;
        t.loop = at + 2u * repeat, t.loop_words = repeated;
    }
    r.period = kPeriods.at(static_cast<std::size_t>(pitch));
    t.started = true;
}

void Music::row(Paula& paula) {
    const std::size_t block = u32(blocks_ + 4u * u8(song_ + kSequence + static_cast<std::size_t>(position_)));
    const std::size_t width = u8(block);
    const int last = u8(block + 1);
    for (std::size_t c = 0; c < std::min(kTracks, width); ++c) {
        Track& t = tracks_[c];
        const std::size_t at = block + 2 + 3 * (static_cast<std::size_t>(row_) * width + c);
        const int first = u8(at), second = u8(at + 1);
        t.value = u8(at + 2);
        t.command = static_cast<std::uint8_t>(second & 0xF);
        const int number = second >> 4 | (first >> 7 & 1) << 4 | (first >> 6 & 1) << 5;
        if (number != 0) {
            t.instrument = static_cast<std::uint8_t>(number - 1);
            t.volume = static_cast<std::uint8_t>(u8(song_ + kInstrumentSize * t.instrument + kInstrumentVolume) * t.loudness >> 8);
        }
        if (t.command == kSetVolume) {
            const int value = (u8(song_ + kFlags) & kHexVolume) != 0 ? t.value : (t.value >> 4) * 10 + (t.value & 0xF);
            t.volume = static_cast<std::uint8_t>(std::min(value, 64) * t.loudness >> 8);
        }
        if (const int pitch = first & 0x3F; pitch != 0) note(paula, c, pitch);
    }
    if (++row_ > last) {
        row_ = 0;
        if (++position_ >= u16(song_ + kLength)) position_ = 0;
        if (u8(song_ + kSequence + static_cast<std::size_t>(position_)) >= u16(song_ + kBlockCount)) throw std::runtime_error("Musik: Block fehlt");
    }
}

void Music::tick(Paula& paula) {
    if (++counter_ >= speed_) {
        counter_ = 0;
        row(paula);
    }
    for (std::size_t c = 0; c < kTracks; ++c) {
        const Track& t = tracks_[c];
        if (t.command == kSetVolume) paula[c].volume = t.volume;
    }
}

void Music::start(Paula& paula) {
    for (std::size_t c = 0; c < kTracks; ++c) {
        Track& t = tracks_[c];
        if (!std::exchange(t.started, false)) continue;
        paula.start(c);
        paula[c].at = t.loop;
        paula[c].words = t.loop_words;
    }
}

void Music::fade(Paula& paula) {
    for (std::size_t c = 0; c < kTracks; ++c) {
        Track& t = tracks_[c];
        t.loudness = std::max(t.loudness - 2, 0);
        paula[c].volume = static_cast<std::uint16_t>(t.volume * t.loudness >> 8);
    }
}

// ---- Wiedergabe ----

void Jukebox::play(const Music& music) {
    music_.assign(1, music);
    paula_ = {};
    music_[0].begin(paula_);
    until_tick_ = until_start_ = until_frame_ = 0;
    waiting_ = false;
    fading_ = 0;
}

void Jukebox::stop() {
    music_.clear();
    paula_ = {};
}

void Jukebox::render(std::span<float> out, int rate) {
    if (!active()) {
        std::ranges::fill(out, 0.0f);
        return;
    }
    Music& music = music_[0];
    while (!out.empty()) {
        if (until_tick_ <= 0) {
            until_tick_ += static_cast<double>(music.timer()) / Music::kTimerClock;
            music.tick(paula_);
            until_start_ = Music::kDelay;
            waiting_ = true;
        }
        if (waiting_ && until_start_ <= 0) {
            music.start(paula_);
            waiting_ = false;
        }
        if (until_frame_ <= 0) {
            until_frame_ += 1.0 / 50;
            if (fading_ > 0) music.fade(paula_), --fading_;
        }
        const double seconds = std::min({until_tick_, until_frame_, waiting_ ? until_start_ : until_tick_});
        const std::size_t frames = std::min(out.size() / 2, static_cast<std::size_t>(seconds * rate) + 1);
        if (frames == 0) return;
        paula_.render(out.first(2 * frames), rate);
        out = out.subspan(2 * frames);
        until_tick_ -= static_cast<double>(frames) / rate;
        until_start_ -= static_cast<double>(frames) / rate;
        until_frame_ -= static_cast<double>(frames) / rate;
    }
}

}  // namespace bc
