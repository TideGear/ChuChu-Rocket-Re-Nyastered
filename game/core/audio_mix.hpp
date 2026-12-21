// Small output-stage helpers for the shared stereo PCM mixer.
#pragma once
#include <cstddef>
#include <cstdint>

namespace ccr {
inline int16_t clampSoundSample(int32_t sample) {
    return static_cast<int16_t>(sample < -32768 ? -32768 : sample > 32767 ? 32767 : sample);
}

// The Dreamcast mono option configures the AICA voice mixer (command 0x8a);
// CDDA music remains a separate stereo return. Fold each effect voice before
// adding it to the output instead of collapsing the already-mixed stream.
inline void mixSoundVoice(int16_t* destination, const int16_t* source, size_t frames,
                          int volume, bool monaural) {
    const float gain = static_cast<float>(volume) / 255.0f;
    for (size_t i = 0; i < frames; ++i) {
        const int32_t left = static_cast<int32_t>(source[2 * i] * gain);
        const int32_t right = static_cast<int32_t>(source[2 * i + 1] * gain);
        if (monaural) {
            const int32_t mono = (left + right) / 2;
            destination[2 * i] = clampSoundSample(static_cast<int32_t>(destination[2 * i]) + mono);
            destination[2 * i + 1] = clampSoundSample(static_cast<int32_t>(destination[2 * i + 1]) + mono);
        } else {
            destination[2 * i] = clampSoundSample(static_cast<int32_t>(destination[2 * i]) + left);
            destination[2 * i + 1] = clampSoundSample(static_cast<int32_t>(destination[2 * i + 1]) + right);
        }
    }
}

// Dreamcast CDDA music playback state: start, repeat/one-shot end, linear fade-out, and stop.
struct MusicPlayback {
    bool active = false;
    bool loop = false;
    size_t pos = 0, loopStart = 0, loopEnd = 0;
    int fadeLeft = 0, fadeTotal = 0;

    void start(size_t startPos, size_t endPos, bool doLoop) {
        loopStart = startPos;
        loopEnd = endPos;
        loop = doLoop;
        pos = startPos;
        fadeLeft = 0;
        fadeTotal = 0;
        active = endPos > startPos;
    }

    void stop() {
        active = false;
        pos = 0;
        fadeLeft = 0;
        fadeTotal = 0;
    }

    void startFade(int frames) {
        if (!active) return;
        if (frames <= 0) { stop(); return; }
        fadeLeft = fadeTotal = frames;
    }

    void render(const int16_t* pcm, int16_t* out, size_t frames, int volume) {
        if (!active || !pcm || !out) return;
        const float baseGain = static_cast<float>(volume) / 255.0f;
        for (size_t i = 0; i < frames; ++i) {
            if (pos + 1 >= loopEnd) {
                if (loop && loopEnd > loopStart + 1) pos = loopStart;
                else { stop(); break; }
            }
            const float gain = fadeTotal > 0 ? baseGain * (static_cast<float>(fadeLeft) / static_cast<float>(fadeTotal)) : baseGain;
            out[2 * i] = static_cast<int16_t>(pcm[pos] * gain);
            out[2 * i + 1] = static_cast<int16_t>(pcm[pos + 1] * gain);
            pos += 2;
            if (fadeTotal > 0 && --fadeLeft <= 0) { stop(); break; }
        }
    }
};
} // namespace ccr
