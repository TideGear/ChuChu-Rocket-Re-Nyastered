#include "../core/puzzle_pause.hpp"
#include "../app/dc_rocket.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool passed, const char* name) {
    if (!passed) {
        std::fprintf(stderr, "FAILED: %s\n", name);
        std::exit(1);
    }
    std::printf("passed: %s\n", name);
}

int main() {
    check(DcRocketLid::visibleAtLaunchAge(-1), "launch age minus one keeps domes");
    check(!DcRocketLid::visibleAtLaunchAge(0), "launch age zero hides domes");
    check(DcRocketLid::visibleAtLaunchAge(1), "launch age one restores domes");
    check(DcRocketLid::launchScaleAtAge(-1) == 1.2f, "launch age minus one uses the observed Dreamcast dome scale");
    check(DcRocketLid::launchScaleAtAge(0) == 1.0f, "launch age zero has no dome scale");
    ccr::PuzzlePauseState pause;
    pause.pressNow();
    check(pause.freeze, "a pause press freezes the board at once");
    pause.resume();
    check(!pause.freeze, "resume releases the board");
    return 0;
}
