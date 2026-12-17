// Cases for the Dreamcast heat-map differential test (tools/oracle/dc_heat.py): real battle states and the port's heat map (Sim::buildHeat, as the Android/iOS
// SmpColAnalyze builds it). Each line: 108 collision words (rocket owner in the low 2 bits, as the original keeps it), object count, objects (kind 1 cat / 2 mouse,
// cell x, cell y, mouse type), then | 108 heat values. Arrow-latency masks are cleared so the map is built from the final collision words only.
// usage: heat_dc_gen <battle_stages.bin> <cases> <out.txt>
#include "../core/battle.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace ccr;
int main(int argc, char** argv) {
    FILE* f = fopen(argc > 1 ? argv[1] : "../local/cache/assets/battle_stages.bin", "rb"); if (!f) { printf("cannot open stages\n"); return 2; }
    int cases = argc > 2 ? atoi(argv[2]) : 500; FILE* out = fopen(argc > 3 ? argv[3] : "heat_dc_cases.txt", "w"); if (!out) return 2;
    uint32_t n; if (fread(&n, 4, 1, f) != 1) return 2; std::vector<Stage> stages;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t h[4]; Stage st; uint8_t walls[237], title[32];
        if (fread(h, 1, 4, f) != 4 || fread(st.tiles, 1, 108, f) != 108 || fread(walls, 1, 237, f) != 237 || fread(title, 1, 32, f) != 32) break;
        for (int r = 0; r < 10; r++) for (int c = 0; c < 12; c++) st.hw[r * 12 + c] = walls[25 * r + c];
        for (int r = 0; r < 9; r++) for (int c = 0; c < 13; c++) st.vw[r * 13 + c] = walls[25 * r + 12 + c];
        if (h[0] == 2) stages.push_back(st);
    }
    std::mt19937 rng(77); int done = 0, objs = 0, cats = 0, golden = 0;
    while (done < cases) {
        BattleGame g; g.baseScale = 0.25f; g.roundFrames = 1 << 30; for (int p = 0; p < 4; p++) g.setCpu(p, rng() % 4);
        g.start(stages[rng() % stages.size()], rng()); int frames = 60 + rng() % 2400; for (int t = 0; t < frames; t++) g.tick();
        Sim& s = g.sim; s.heatMask.clear(); s.heatKeep.clear(); s.buildHeat();
        for (int y = 0; y < 9; y++) for (int x = 0; x < 12; x++) { uint32_t w = s.fieldCollision(x, y); if (w & kRocket) w |= (uint32_t)(s.rocketOwner[y][x] & 3); fprintf(out, "%u ", w); }
        std::vector<std::array<int, 4>> list;
        for (auto& e : s.ents) {   // the same fields buildHeat reads
            if (!e.reg) continue;
            int gx = e.gx, gy = e.gy, ty = e.type;
            if (e.slot >= 0) { int c = s.content[e.slot]; if (c >= 0) { gx = s.ents[c].gx; gy = s.ents[c].gy; ty = s.ents[c].type; } else { gx = 0; gy = 0; ty = 0; } }
            if (e.mouse && ty >= 3) continue;   // GBA-only types: not in the Dreamcast game
            list.push_back({e.mouse ? 2 : 1, gx, gy, ty}); if (!e.mouse) cats++; else if (ty == 1) golden++;
        }
        fprintf(out, "%d", (int)list.size()); for (auto& o : list) fprintf(out, " %d %d %d %d", o[0], o[1], o[2], o[3]); objs += (int)list.size();
        fprintf(out, " |"); for (int i = 0; i < 108; i++) fprintf(out, " %d", (int)s.heat[i]); fprintf(out, "\n"); done++;
    }
    printf("wrote %d cases, %d objects (%d cats, %d golden mice)\n", done, objs, cats, golden); fclose(out); return 0;
}
