// The port's side of the GBA whole-battle comparison (tools/oracle/gba_whole_battle.py runs the ROM): the GBA's "Start Immediately" battle,
// i.e. GBA board <stage>, player 1 human and idle, players 2-4 GBA CPUs of one type (default 1 = "Weak", 0x08005604), GBA roulette,
// GBA cats (growth and the cat-in-rocket loss), a 2-minute round. Prints one JSON line per seed (final scores, arrows placed per
// player) and the means, the same fields as the harness tool.
// usage: gba_whole_battle <assets> 4p|team <seeds> [board] [type] [field]   (field 1: the GBA field rules, BattleGame::gbaField)
#include "../core/battle.hpp"
#include <cstdio>
#include <cstring>
#include <string>
using namespace ccr;
static bool loadBoard(const std::string& path, int want, Stage& st) {   // gba/gba_battle.bin: source 6 records (tools/export_testdata.py)
    FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
    uint32_t n; if (fread(&n, 4, 1, f) != 1) { fclose(f); return false; }
    int k = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t h[4], w[237], title[32]; Stage s;
        if (fread(h, 1, 4, f) != 4 || fread(s.tiles, 1, 108, f) != 108 || fread(w, 1, 237, f) != 237) break;
        bool bad = false; for (int a = 0; a < h[1] && !bad; a++) { uint8_t arrow[3]; bad = fread(arrow, 1, 3, f) != 3; }
        if (bad || fread(title, 1, 32, f) != 32) break;
        for (int r = 0; r < 10; r++) for (int c = 0; c < 12; c++) s.hw[r * 12 + c] = w[25 * r + c];
        for (int r = 0; r < 9; r++) for (int c = 0; c < 13; c++) s.vw[r * 13 + c] = w[25 * r + 12 + c];
        if (h[0] == 6 && k++ == want) { st = s; fclose(f); return true; }
    }
    fclose(f); return false;
}
int main(int argc, char** argv) {
    if (argc < 4) { printf("usage: gba_whole_battle <assets> 4p|team <seeds> [board] [type] [field]\n"); return 2; }
    const bool team = std::string(argv[2]) == "team"; const int seeds = atoi(argv[3]);
    const int stage = argc > 4 ? atoi(argv[4]) : 0, type = argc > 5 ? atoi(argv[5]) : 1; const bool field = argc > 6 && atoi(argv[6]) != 0;
    Stage st; if (!loadBoard(std::string(argv[1]) + "/gba/gba_battle.bin", stage, st)) { printf("cannot load GBA board %d\n", stage); return 2; }
    double sumScore[4] = {}, sumPlaced[4] = {}, sumMice = 0, sumCats = 0; long samples = 0;
    for (int s = 0; s < seeds; s++) {
        BattleGame g; g.teamMode = team; g.rouletteManager = true; g.roundFrames = 2 * 60 * 60;
        g.gbaCpu = true; g.gbaRoulette = true; g.gbaCatGrowth = g.gbaCatHit = true; g.gbaField = field;
        g.setCpu(0, -1); for (int p = 1; p < 4; p++) { g.setCpu(p, 3); g.gbaType[p] = (uint8_t)type; }
        g.start(st, 1000 + s); int placed[4] = {}; size_t seen = 0;
        if (argc > 7 && std::string(argv[7]) == "field") { g.tick(); for (int i = 0; i < 567; i++) printf("%02x%s", g.gbaEnv.f(i), i % 27 == 26 ? "\n" : ""); return 0; }   // the lattice gbaSync built (Env::f(i) = ROM 0x030029A0 + i)
        for (int t = 0; t < g.roundFrames * 2 && !g.over; t++) {
            g.tick(); for (; seen < g.sim.arrows.size(); seen++) placed[g.sim.arrows[seen].owner & 3]++;
            if (t % 10 == 0) { samples++; for (const Entity& en : g.sim.ents) if (en.alive && !en.done && !en.rocketIn) (en.mouse ? sumMice : sumCats) += 1; }
        }
        int sc[4]; for (int p = 0; p < 4; p++) { sc[p] = team ? g.score.team[p & 1] : g.score.player[p]; sumScore[p] += sc[p]; sumPlaced[p] += placed[p]; }
        printf("{\"mode\": \"%s\", \"seed\": %d, \"stage\": %d, \"scores\": [%d, %d, %d, %d], \"placed\": [%d, %d, %d, %d]}\n", team ? "team" : "4p", 1000 + s, stage,
               sc[0], sc[1], sc[2], sc[3], placed[0], placed[1], placed[2], placed[3]);
    }
    printf("field: mean mice %.1f cats %.1f\n", sumMice / samples, sumCats / samples);
    printf("means over %d: scores %.1f %.1f %.1f %.1f placed %.1f %.1f %.1f %.1f\n", seeds, sumScore[0] / seeds, sumScore[1] / seeds, sumScore[2] / seeds, sumScore[3] / seeds,
           sumPlaced[0] / seeds, sumPlaced[1] / seeds, sumPlaced[2] / seeds, sumPlaced[3] / seeds);
    return 0;
}
