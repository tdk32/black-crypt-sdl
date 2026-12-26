#pragma once
// Tonausgabe ueber SDL. Der Mischer laeuft im Tonfaden im eigenen Takt weiter, auch wenn das Fenster haengt.
#include <array>
#include <SDL3/SDL.h>

#include <vector>

#include "core/mixer.h"
#include "core/music.h"

namespace bc::platform {

class Audio {
public:
    explicit Audio(bool on);  // ohne Tongeraet bleibt das Spiel stumm
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    // Zugriff auf den Mischer, solange der Tonfaden wartet
    template <typename F>
    void with(F&& change) {
        locked([&] { change(mixer_); });
    }
    // Ebenso der Musikspieler. Solange ein Stueck laeuft, schweigt der Mischer
    template <typename F>
    void music(F&& change) {
        locked([&] { change(jukebox_); });
    }

private:
    static constexpr int kRate = 48000, kFrame = kRate / 50;
    template <typename F>
    void locked(F&& f) {
        if (stream_) SDL_LockAudioStream(stream_);
        f();
        if (stream_) SDL_UnlockAudioStream(stream_);
    }
    static void SDLCALL fill(void* self, SDL_AudioStream* stream, int more, int total);

    SDL_AudioStream* stream_ = nullptr;
    Mixer mixer_;
    Jukebox jukebox_;
    std::array<float, 2> level_{};  // Gleichanteil links und rechts
    std::vector<float> samples_ = std::vector<float>(2 * kFrame);
};

}  // namespace bc::platform
