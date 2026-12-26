#include "platform/audio.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <numbers>

namespace bc::platform {

Audio::Audio(bool on) {
    if (!on) return;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, kRate};
        stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, fill, this);
    }
    if (stream_) SDL_ResumeAudioStreamDevice(stream_);
    else SDL_Log("Kein Ton: %s", SDL_GetError());
}

Audio::~Audio() { SDL_DestroyAudioStream(stream_); }

// Der Tonfaden haelt hier die Sperre des Stroms
void SDLCALL Audio::fill(void* self, SDL_AudioStream* stream, int more, int) {
    Audio& audio = *static_cast<Audio*>(self);
    const int block = static_cast<int>(audio.samples_.size() * sizeof(float));
    for (; more > 0; more -= block) {
        if (audio.jukebox_.active()) {
            try {
                audio.jukebox_.render(audio.samples_, kRate);
            } catch (const std::exception& e) {
                SDL_Log("Musik: %s", e.what());
                audio.jukebox_.stop();
            }
        } else {
            audio.mixer_.frame();
            audio.mixer_.paula.render(audio.samples_, kRate);
        }
        // Koppelkondensator am Ausgang des Amiga 500 (1390 Ohm, 22,33 uF, gerechnet): Manche Klaenge haben einen starken Gleichanteil
        constexpr double kLowest = 5.13;  // Hz
        const auto keep = static_cast<float>(1 - std::exp(-2 * std::numbers::pi * kLowest / kRate));
        for (std::size_t i = 0; i < audio.samples_.size(); ++i) {
            float& level = audio.level_[i % 2];
            level += (audio.samples_[i] - level) * keep;
            audio.samples_[i] = std::clamp(audio.samples_[i] - level, -1.0f, 1.0f);
        }
        SDL_PutAudioStreamData(stream, audio.samples_.data(), block);
    }
}

}  // namespace bc::platform
