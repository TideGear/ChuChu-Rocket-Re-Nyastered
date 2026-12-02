// Dev tool (not a test): finds arrow sets that clear a solo Challenge stage, so a Flycast capture can replay a real clear.
// usage: challenge_search <assets> <stage index 0..24> [max arrows 1..3] [placement tick spread]
//        challenge_search <assets> <stage> plan <play tick at frame 0> x,y,dir [x,y,dir ...]   (dir 0 down 1 left 2 up 3 right) prints a flyhost key script that walks the pad cursor with the original's D-pad stepping and presses the arrow buttons
#define main ccrApplicationMain
#include "../app/main.cpp"
#undef main
static int runClear(const Stage& st, int idx, const std::vector<std::array<int, 3>>& arrows, int placeTick, int* clearTick) {
    ChallengeGame g; g.start(st, idx); g.phase = ChallengeGame::Play; g.phaseFrame = 0;
    size_t next = 0;
    for (int t = 0; t < 2400 && g.phase == ChallengeGame::Play; ++t) {
        if (t == placeTick) for (auto& a : arrows) g.placeArrow(a[0], a[1], a[2]);
        (void)next; g.tick();
    }
    if (clearTick) *clearTick = g.playTick;
    return g.phase == ChallengeGame::Success || g.phase == ChallengeGame::Result;
}
int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: challenge_search <assets> <stage> [max arrows] [spread]\n"); return 2; }
    Stages stages; if (!loadStages((std::string(argv[1]) + "/battle_stages.bin").c_str(), stages, 3)) return 3;
    if (argc > 4 && std::string(argv[3]) == "plan") {
        const int idx = atoi(argv[2]), p0 = atoi(argv[4]); const Stage& st = stages.list[idx].st;
        std::vector<std::array<int, 3>> targets; for (int i = 5; i < argc; ++i) { int x, y, d; if (sscanf(argv[i], "%d,%d,%d", &x, &y, &d) == 3) targets.push_back({x, y, d}); }
        ChallengeGame g; g.start(st, idx); g.phase = ChallengeGame::Play; g.phaseFrame = 0;
        DcCursor c; c.x = 5.5f * 15.0f; c.y = 3.5f * 15.0f;
        for (int t = 0; t < p0; ++t) g.tick();
        static const char* button[4] = {"B", "Y", "X", "A"};   // RetroPad names for dir 0 down (south), 1 left (west), 2 up (north), 3 right (east)
        std::string script; int frame = 0;
        for (auto& tg : targets) {
            int guard = 0;
            while (!(c.cellX() == tg[0] && c.cellY() == tg[1] && c.targetX == -1 && c.targetY == -1) && guard++ < 600) {
                uint32_t held = 0; int dx = tg[0] - c.cellX(), dy = tg[1] - c.cellY();
                // the original latches the next cell on the first held frame and finishes it even after release, so stop pressing once the final cell is latched (a further held frame would latch one cell too many)
                if (dx > 0 && c.targetX != tg[0]) held |= 0x80; else if (dx < 0 && c.targetX != tg[0]) held |= 0x40;
                if (dy > 0 && c.targetY != tg[1]) held |= 0x20; else if (dy < 0 && c.targetY != tg[1]) held |= 0x10;
                if ((held & 0x30) && (held & 0xc0) && c.targetY == -1) held &= ~0xc0u;   // Flycast: a diagonal press on the first frame lost its vertical move, so latch the vertical cell first
                int f0 = frame;
                c.tick(held, 0, 0); g.tick(); ++frame;
                const char* names[4] = {"RIGHT", "LEFT", "DOWN", "UP"}; uint32_t bits[4] = {0x80, 0x40, 0x20, 0x10};
                for (int b = 0; b < 4; ++b) if (held & bits[b]) { script += std::string(script.empty() ? "" : ";") + names[b] + "@" + std::to_string(f0); }
            }
            g.placeArrow(tg[0], tg[1], tg[2]);
            script += std::string(script.empty() ? "" : ";") + button[tg[2]] + "@" + std::to_string(frame) + "-" + std::to_string(frame + 1);
            for (int k = 0; k < 3; ++k) { g.tick(); ++frame; c.tick(0, 0, 0); }
            printf("arrow (%d,%d,%d) pressed at frame %d (play tick %d)\n", tg[0], tg[1], tg[2], frame - 3, p0 + frame - 3);
        }
        while (g.phase == ChallengeGame::Play && frame < 2400) { g.tick(); ++frame; }
        printf("result phase %d at frame %d (play tick %d)\n", g.phase, frame, g.playTick);
        printf("%s\n", script.c_str());
        return 0;
    }
    const int idx = atoi(argv[2]), maxArrows = argc > 3 ? atoi(argv[3]) : 2, spread = argc > 4 ? atoi(argv[4]) : 12;
    const Stage& st = stages.list[idx].st;
    std::vector<std::array<int, 3>> cand;
    for (int y = 0; y < 9; ++y) for (int x = 0; x < 12; ++x) for (int d = 0; d < 4; ++d) cand.push_back({x, y, d});
    int found = 0;
    auto robust = [&](const std::vector<std::array<int, 3>>& a, int* ct) {
        for (int p = 1; p <= spread; p += 3) if (!runClear(st, idx, a, p, ct)) return false;
        return true;
    };
    for (size_t i = 0; i < cand.size() && found < 6; ++i) { int ct; if (robust({cand[i]}, &ct)) { printf("1 arrow: (%d,%d,%d) clear tick %d\n", cand[i][0], cand[i][1], cand[i][2], ct); ++found; } }
    if (!found && maxArrows >= 2) for (size_t i = 0; i < cand.size() && found < 6; ++i) for (size_t j = i + 1; j < cand.size() && found < 6; ++j) {
        if (cand[i][0] == cand[j][0] && cand[i][1] == cand[j][1]) continue;
        int ct; if (robust({cand[i], cand[j]}, &ct)) { printf("2 arrows: (%d,%d,%d) (%d,%d,%d) clear tick %d\n", cand[i][0], cand[i][1], cand[i][2], cand[j][0], cand[j][1], cand[j][2], ct); ++found; }
    }
    if (!found) puts("none found");
    return 0;
}
