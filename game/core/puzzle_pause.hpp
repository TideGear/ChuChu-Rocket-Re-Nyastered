#pragma once

namespace ccr {

struct PuzzlePauseState {
    bool freeze = false;
    // The press itself freezes the board: both originals skip the game loop from that frame (Dreamcast 0x8c018546 / 0x8c01909c, mobile PA_PauseController).
    void pressNow() { freeze = true; }
    void resume() { freeze = false; }
};

} // namespace ccr
