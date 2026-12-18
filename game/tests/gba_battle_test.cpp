// Whole-battle smoke test of the GBA CPU players on every Dreamcast battle stage: four GBA CPUs play a 3-minute round; counts the arrows each placed, the scores, and checks invariants.
// (The routines themselves are diff-tested against the ROM in cpu_gba_test; this checks that they drive the simulation sensibly.)
#include "../core/battle.hpp"
#include <cstdio>
using namespace ccr;
int main(int argc, char** argv) {
    FILE* f = fopen(argc > 1 ? argv[1] : "../local/cache/assets/battle_stages.bin", "rb"); if (!f) { printf("cannot open stages\n"); return 2; }
    uint32_t n; if (fread(&n, 4, 1, f) != 1) return 2; int bad = 0, total = 0; long placed = 0, scoreSum = 0, scoreSumOld = 0;
    {   // GBA cat-in-rocket loss (0x08003408): a third rounded down, a half from a big cat, at least 1, nothing from 0; the Dreamcast rounds the third up
        struct Case { int score; bool big; int after; } cases[] = {{4, false, 3}, {4, true, 2}, {1, false, 0}, {0, false, 0}, {2, false, 1}, {9, false, 6}, {9, true, 5}, {100, true, 50}};
        for (const Case& c : cases) { Scoreboard s; s.add(0, c.score); s.gbaCatHit(0, c.big); if (s.player[0] != c.after || s.team[0] != c.after) { printf("FAIL gbaCatHit %d big %d -> %d (want %d)\n", c.score, (int)c.big, s.player[0], c.after); bad++; } }
        Scoreboard d; d.add(0, 4); d.catHasCome(0); if (d.player[0] != 2) { printf("FAIL Dreamcast third of 4 -> %d\n", d.player[0]); bad++; }
        struct Hc { int loss, h, want; } hc[] = {{30, 0, 30}, {30, 1, 24}, {30, 4, 6}, {30, 5, 0}, {4, 3, 4}, {5, 4, 1}, {1, 2, 1}, {0, 1, 0}};   // 0x08003466: loss - level x (loss/5), at least 1; level 5 = 0
        for (const Hc& c : hc) if (Scoreboard::handicapped(c.loss, c.h) != c.want) { printf("FAIL handicap loss %d level %d -> %d (want %d)\n", c.loss, c.h, Scoreboard::handicapped(c.loss, c.h), c.want); bad++; }
        { Scoreboard s; s.add(0, 90); s.gbaCatHit(0, false, 1); if (s.player[0] != 66) { printf("FAIL gbaCatHit 90 handicap 1 -> %d (want 66)\n", s.player[0]); bad++; } }
    }
    long grown = 0, left = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t h[4]; Stage st; uint8_t walls[237], title[32];
        if (fread(h, 1, 4, f) != 4 || fread(st.tiles, 1, 108, f) != 108 || fread(walls, 1, 237, f) != 237 || fread(title, 1, 32, f) != 32) break;
        for (int r = 0; r < 10; r++) for (int c = 0; c < 12; c++) st.hw[r * 12 + c] = walls[25 * r + c];
        for (int r = 0; r < 9; r++) for (int c = 0; c < 13; c++) st.vw[r * 13 + c] = walls[25 * r + 12 + c];
        if (h[0] != 2) continue; total++;
        if (total == 1) {   // gbaSync hands the ROM CPU its own mouse types: port 1 golden -> ROM 2, port 2 "?" -> ROM 1 (heat weights 25 / 50, 0x08008FDC)
            BattleGame g; g.roundFrames = 600; g.gbaCpu = true; g.start(st, 5);
            for (int t = 0; t < 600; t++) { int alive = 0; for (auto& e : g.sim.ents) if (e.mouse && e.alive && !e.done && !e.rocketIn) alive++; if (alive >= 3) break; g.tick(); }
            int k = 0; for (auto& e : g.sim.ents) if (e.mouse && e.alive && !e.done && !e.rocketIn && k < 3) e.type = (uint8_t)(k++);
            g.gbaSyncForTest();
            if (k < 3 || g.gbaEnv.nMice < 3 || g.gbaEnv.mice[0].type != 0 || g.gbaEnv.mice[1].type != 2 || g.gbaEnv.mice[2].type != 1) { printf("FAIL gbaSync mouse types (k %d, n %d)\n", k, g.gbaEnv.nMice); bad++; }
        }
        if (total == 1) {   // the eat counter (0x0800317e): +1 a frame, +50 with a golden mouse (ROM type 2 = the port's type 1); crossing 50 grows, over 99 the cat leaves; off without the rule
            struct Step { bool rule; int before; uint8_t ate; int after; bool leaves; } steps[] = {{true, 49, 0x80, 50, false}, {true, 60, 0xC0, 110, true}, {true, 99, 0x80, 100, true}, {true, 10, 0xC0, 60, false}, {false, 49, 0xC0, 49, false}};
            for (const Step& s : steps) {
                BattleGame g; g.roundFrames = 600; g.gbaCatGrowth = s.rule; g.start(st, 5); Entity* cat = nullptr;
                for (int t = 0; t < 400 && !cat; t++) { g.tick(); for (auto& e : g.sim.ents) if (!e.mouse && e.alive && !e.done && !e.rocketIn && !e.gbaAte) { cat = &e; break; } }
                if (!cat) { printf("FAIL no cat on stage %u\n", i); bad++; break; }
                const size_t idx = cat - g.sim.ents.data(); g.sim.ents[idx].gbaEaten = s.before; g.sim.ents[idx].gbaAte = s.ate; g.tick();
                const Entity& c = g.sim.ents[idx]; const int got = c.rocketIn && c.gbaEaten == 0 ? -1 : c.gbaEaten;
                if ((got != s.after && !(s.leaves && got >= 100)) || c.rocketIn != s.leaves) { printf("FAIL eat step rule %d %d + 0x%x -> %d rocketIn %d\n", (int)s.rule, s.before, s.ate, c.gbaEaten, (int)c.rocketIn); bad++; }
            }
        }
        {   // a whole battle with the rule: no cat stays on the field past 99
            BattleGame g; g.rouletteManager = true; g.roundFrames = 60 * 180; g.gbaCpu = true; g.gbaCatGrowth = true; g.gbaCatHit = true; for (int p = 0; p < 4; p++) g.setCpu(p, 3);
            g.start(st, 91 + i); std::vector<int> prev;
            for (int t = 0; t < g.roundFrames * 2 && !g.over; t++) { g.tick(); prev.resize(g.sim.ents.size(), 0);
                for (size_t k = 0; k < g.sim.ents.size(); k++) { const Entity& e = g.sim.ents[k]; if (e.mouse) continue;
                    if (e.gbaEaten > 99 && !e.rocketIn) bad++; if (e.gbaEaten >= 50 && prev[k] < 50) grown++; if (e.gbaEaten > 99 && prev[k] <= 99) left++; prev[k] = e.gbaEaten; } }
        }
        for (int variant = 0; variant < 2; variant++) {
            BattleGame g; g.rouletteManager = true; g.roundFrames = 60 * 180; g.gbaCpu = variant == 0; for (int p = 0; p < 4; p++) g.setCpu(p, 3);
            g.start(st, 77 + i); int live = 0;
            for (int t = 0; t < g.roundFrames * 2 && !g.over; t++) { g.tick(); if (t % 600 == 0) { live = 0; for (auto& a : g.sim.arrows) if (a.live) live++; if (live > 12) bad++; } }
            int sum = 0; for (int p = 0; p < 4; p++) { if (g.score.player[p] < 0 || g.score.player[p] > 999) bad++; sum += g.score.player[p]; }
            if (variant == 0) { scoreSum += sum; placed += (long)g.sim.arrows.size(); if (i < 3) printf("stage %u: GBA CPUs placed %zu arrows, scores %d %d %d %d\n", i, g.sim.arrows.size(), g.score.player[0], g.score.player[1], g.score.player[2], g.score.player[3]); }
            else scoreSumOld += sum;
        }
    }
    printf("gba cat growth: %ld cats grew, %ld left the field\n", grown, left);
    printf("gba cpu battles: %d stages, arrows placed %ld, mean total score %.1f (the port's earlier CPU: %.1f), invariant failures %d\n", total, placed, (double)scoreSum / total, (double)scoreSumOld / total, bad);
    return bad ? 1 : 0;
}
