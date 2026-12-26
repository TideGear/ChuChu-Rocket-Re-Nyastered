// Mobile vibration requests per event (Android Core::vibrate, FUN_00035488): a 50 or ? mouse (type 1 or 2) entering a rocket requests one rumble; a normal mouse (type 0) requests none. Checks every tick of whole CPU battles on the battle boards.
#include "../core/battle.hpp"
#include <cstdio>
using namespace ccr;
int main(int argc, char** argv) {
    FILE* f = fopen(argc > 1 ? argv[1] : "../local/cache/assets/battle_stages.bin", "rb"); if (!f) { printf("cannot open stages\n"); return 2; }
    uint32_t n; if (fread(&n, 4, 1, f) != 1) return 2;
    int requests = 0, arrivals[3] = {0, 0, 0}, requestsFor[3] = {0, 0, 0}, bad = 0, boards = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t h[4]; Stage st; uint8_t walls[237], title[32];
        if (fread(h, 1, 4, f) != 4 || fread(st.tiles, 1, 108, f) != 108 || fread(walls, 1, 237, f) != 237 || fread(title, 1, 32, f) != 32) break;
        for (int r = 0; r < 10; r++) for (int c = 0; c < 12; c++) st.hw[r * 12 + c] = walls[25 * r + c];
        for (int r = 0; r < 9; r++) for (int c = 0; c < 13; c++) st.vw[r * 13 + c] = walls[25 * r + 12 + c];
        if (h[0] != 2) continue;
        boards++;
        for (int seed = 0; seed < 2; seed++) {
            BattleGame g; g.roundFrames = 60 * 60; for (int p = 0; p < 4; p++) g.setCpu(p, 3);
            int hook = 0; g.vibrate = [&](int, int level) { if (level == 2) hook++; };
            g.start(st, 2000 + seed * 17 + i);
            for (int t = 0; t < g.roundFrames && !g.over; t++) {
                const int before = hook;
                g.tick();
                int expect = 0;   // one request per arrival of a 50 or ? mouse this tick, none for a normal mouse
                for (const Event& e : g.sim.events) if (e.kind == Event::MouseRocket) { arrivals[e.type]++; if (e.type != 0) { expect++; requestsFor[e.type]++; } }
                if (hook - before != expect) bad++;
                requests += hook - before;
            }
        }
    }
    printf("boards %d, arrivals normal %d 50-point %d roulette %d, requests %d (50-point %d, roulette %d), failures %d\n",
           boards, arrivals[0], arrivals[1], arrivals[2], requests, requestsFor[1], requestsFor[2], bad);
    if (!bad && requests == 0) bad++;   // guard against a vacuous pass
    if (requests != requestsFor[1] + requestsFor[2]) bad++;
    if (arrivals[1] + arrivals[2] == 0) bad++;
    return bad ? 1 : 0;
}
