#include "../core/audio_mix.hpp"
#include <cstdint>
#include <cstdio>

int main() {
    const int16_t music[] = {1200, -400, -32768, 32767};
    int16_t output[4] = {music[0], music[1], music[2], music[3]};
    const int16_t centeredSfx[] = {800, 800, 2000, 2000};
    ccr::mixSoundVoice(output, centeredSfx, 2, 255, true);
    const int16_t expectedMono[] = {2000, 400, -30768, 32767};
    for (int i = 0; i < 4; ++i) {
        if (output[i] != expectedMono[i]) {
            std::printf("mono voice sample %d: expected %d, got %d\n", i, expectedMono[i], output[i]);
            return 1;
        }
    }

    int16_t stereoOutput[] = {music[0], music[1], 0, 0};
    const int16_t pannedSfx[] = {1000, -1000};
    ccr::mixSoundVoice(stereoOutput, pannedSfx, 1, 255, false);
    if (stereoOutput[0] != 2200 || stereoOutput[1] != -1400) {
        std::puts("stereo voice pan was not preserved");
        return 1;
    }

    // MusicPlayback: loop, one-shot stop, and linear fade-out.
    const int16_t track[] = {100, -100, 200, -200, 300, -300, 400, -400}; // 4 stereo frames, loopStart at sample 2 (frame 1)
    int16_t buf[12] = {};
    ccr::MusicPlayback mp;
    mp.start(2, 8, true);
    mp.render(track, buf, 5, 255); // frames 1,2,3 then wrap to 1,2
    if (!mp.active || buf[0] != 200 || buf[4] != 400 || buf[6] != 200 || buf[8] != 300) {
        std::puts("looping music did not wrap cleanly");
        return 1;
    }
    int16_t oneShot[10] = {9, 9, 9, 9, 9, 9, 9, 9, 9, 9};
    mp.start(4, 8, false);
    mp.render(track, oneShot, 4, 255); // only 2 frames available before end
    if (mp.active || oneShot[0] != 300 || oneShot[2] != 400 || oneShot[4] != 9) {
        std::puts("one-shot music did not stop at loopEnd");
        return 1;
    }
    int16_t fadeBuf[12] = {};
    const int16_t flat[] = {1000, -1000, 1000, -1000, 1000, -1000, 1000, -1000, 1000, -1000};
    mp.start(0, 10, true);
    mp.startFade(4);
    mp.render(flat, fadeBuf, 6, 255);
    if (mp.active || mp.fadeTotal != 0 || fadeBuf[0] != 1000 || fadeBuf[2] != 750 || fadeBuf[4] != 500 || fadeBuf[6] != 250 || fadeBuf[8] != 0) {
        std::puts("music fade-out did not ramp to 0 and stop");
        return 1;
    }

    std::puts("Dreamcast mono effect fold preserves stereo CDDA and mono voice output");
    return 0;
}
