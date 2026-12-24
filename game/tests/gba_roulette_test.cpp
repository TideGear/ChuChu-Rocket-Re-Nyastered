// GBA roulette (option): the five GBA-only events against the rules read from the ROM (docs/rules_events.md), the selector against cases made by
// running the ROM (tools/oracle/gba_roulette_cases.py), and the option's difference test. usage: gba_roulette_test [battle_stages.bin] [cases.txt]
#include "../core/battle.hpp"
#include <cstdio>
#include <cstring>
#include <vector>
using namespace ccr;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); bad++; } } while (0)
static int count(const BattleGame& g, bool mouse, int type) { int n = 0; for (auto& e : g.sim.ents) if (e.alive && !e.done && e.mouse == mouse && (!mouse || e.type == type)) n++; return n; }
static void runTo(BattleGame& g, int outcome) {              // let a roll of this outcome start its event
    g.forceOutcome = outcome;
    for (int t = 0; t < 120; t++) g.tick();
    g.sim.spawn(true, 2, g.sim.rocketPos[0][0], g.sim.rocketPos[0][1], 0); g.gen->cnt2++;   // a '?' mouse already at player 1's rocket
    for (int t = 0; t < 400 && g.activeEventKind() != outcome; t++) g.tick();
    CHECK(g.activeEventKind() == outcome);
    g.forceOutcome = 4;                                       // a later roll would cut the event short with this
}
static void setup(BattleGame& g, const Stage& st, uint32_t seed, bool gba) {
    g.gbaRoulette = gba; g.freezeOnRoll = g.cpuRunsOnFreeze = true; g.generatorParams.pSpecial2 = 0.5f; for (int p = 0; p < 4; p++) g.setCpu(p, 3);
    g.start(st, seed);
}
int main(int argc, char** argv) {
    FILE* f = fopen(argc > 1 ? argv[1] : "../local/cache/assets/battle_stages.bin", "rb"); if (!f) { printf("cannot open stages\n"); return 2; }
    uint32_t n; if (fread(&n, 4, 1, f) != 1) return 2;
    std::vector<Stage> stages;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t h[4]; Stage st; uint8_t walls[237], title[32];
        if (fread(h, 1, 4, f) != 4 || fread(st.tiles, 1, 108, f) != 108 || fread(walls, 1, 237, f) != 237 || fread(title, 1, 32, f) != 32) break;
        for (int r = 0; r < 10; r++) for (int c = 0; c < 12; c++) st.hw[r * 12 + c] = walls[25 * r + c];
        for (int r = 0; r < 9; r++) for (int c = 0; c < 13; c++) st.vw[r * 13 + c] = walls[25 * r + 12 + c];
        if (h[0] == 2) stages.push_back(st);
    }
    fclose(f); CHECK(!stages.empty());
    int maxKittens = 0, maxGolden = 0, stolen = 0, outcomes[13] = {}; bool differs = false;
    for (size_t s = 0; s < stages.size(); s += 3) {
        const Stage& st = stages[s]; const uint32_t seed = 4000 + (uint32_t)s;
        {   // golden Mouse Mania: only golden mice, generators - 1 of type 1 and one of type 3
            BattleGame g; setup(g, st, seed, true); runTo(g, GbaGoldenMice); g.tick();
            const int gens = (int)g.sim.gens.size(); int len = 1;
            {   // the ROM in its demo (tools/oracle/gba_event_probe.py's battle, four holes): the faster mouse from hole 3, golden ones from 2, 1 and 0, all in one frame; later the turn goes on from where it stopped
                std::vector<GenCell> cells; for (const auto& c : g.sim.gens) cells.push_back({c.x, c.y, c.dir});
                Generator turn(cells, 1); turn.startGba(Generator::GbaGolden); turn.frame(1);
                CHECK((int)turn.spawns.size() == gens); for (int i = 0; i < (int)turn.spawns.size(); ++i) { const auto& s = turn.spawns[i]; const auto& c = cells[gens - 1 - i]; CHECK(s.mouseType == (i ? 1 : MouseGolden3) && s.x == c.x && s.y == c.y && s.dir == c.dir); }
                turn.frame(2); CHECK((int)turn.spawns.size() == gens);
                if (gens == 4) { const int hole[4] = {3, 2, 1, 0}; turn.gbaGolden3 = 0; turn.frame(3); turn.gbaGolden = 1; turn.frame(4); turn.gbaGolden3 = 0; turn.frame(5); CHECK(turn.spawns.size() == 8); for (int i = 0; i < 4; ++i) CHECK(turn.spawns[4 + i].x == cells[hole[i]].x && turn.spawns[4 + i].y == cells[hole[i]].y && turn.spawns[4 + i].mouseType == (i == 0 || i == 3 ? MouseGolden3 : 1)); }
            }
            CHECK(g.sim.mouseSpeed == 1.5f * (137.0f / 303.0f) && g.sim.catSpeed == 186.0f / 202.0f);
            while (g.activeEventKind() == GbaGoldenMice) {
                CHECK(count(g, false, 0) == 0 && count(g, true, 0) == 0 && count(g, true, 2) == 0);
                CHECK(count(g, true, 1) <= std::max(0, gens - 1) && count(g, true, 3) <= 1); maxGolden = std::max(maxGolden, count(g, true, 1) + count(g, true, 3));
                g.tick(); len++;
            }
            CHECK(len == 601); CHECK(count(g, true, 1) == 0 && count(g, true, 3) == 0 && g.sim.mouseSpeed == 1.5f && g.sim.catSpeed == 1.0f);
        }
        {   // Kitten Mania: kittens and at most one cat; a kitten costs one point, not below zero
            BattleGame g; setup(g, st, seed, true); runTo(g, GbaKittens); for (int p = 0; p < 4; p++) g.score.player[p] = 40; g.tick();
            while (g.activeEventKind() == GbaKittens) {
                int before[4], after[4]; memcpy(before, g.score.player, sizeof before); g.tick(); memcpy(after, g.score.player, sizeof after);
                if (g.activeEventKind() != GbaKittens) break;
                int lost[4] = {0, 0, 0, 0}; bool cat = false;
                for (auto& e : g.sim.events) { if (e.kind == Event::MouseRocket) { CHECK(e.type == MouseKitten); lost[e.player]++; } if (e.kind == Event::CatRocket) cat = true; CHECK(e.kind != Event::MouseEaten); }
                if (!cat) for (int p = 0; p < 4; p++) CHECK(after[p] == std::max(0, before[p] - lost[p]));
                CHECK(count(g, true, 0) == 0 && count(g, false, 0) <= 1 && count(g, true, MouseKitten) <= 64);
                maxKittens = std::max(maxKittens, count(g, true, MouseKitten));
                if (count(g, false, 0) == 0) for (int16_t h : g.sim.heat) CHECK(h == 0);   // with no cat the map is empty: kittens are not on the CPU map (GBA task 0x080037A1 joins neither CPU list)
            }
            CHECK(count(g, true, MouseKitten) == 0);
        }
        {   // Stealing Mania: every point lost is a mouse on the board; the rockets move once, 300 frames in
            BattleGame g; setup(g, st, seed, true); runTo(g, GbaStealing); for (int p = 0; p < 4; p++) g.score.player[p] = p < 3 ? 100 : 0; g.score.add(3, 1); g.tick(); CHECK(count(g, true, 0) + count(g, true, 2) == 0);
            int moved = 0, at = 0, t = 1, old[4][2]; memcpy(old, g.sim.rocketPos, sizeof old);
            while (g.activeEventKind() == GbaStealing) {
                size_t ents = g.sim.ents.size(); int sum = 0, after = 0, in = 0; for (int p : g.score.player) sum += p; g.tick(); t++; for (int p : g.score.player) after += p;
                if (g.activeEventKind() != GbaStealing) break;
                if (t < 300 || t > 362) for (auto& e : g.sim.events) if (e.kind == Event::MouseRocket) in++;
                if (t < 300 || t > 362) { CHECK(after == sum + in - (int)(g.sim.ents.size() - ents)); stolen += (int)(g.sim.ents.size() - ents); }
                if (memcmp(old, g.sim.rocketPos, sizeof old)) { moved++; at = t; memcpy(old, g.sim.rocketPos, sizeof old); }
                CHECK(count(g, false, 0) == 0);
            }
            CHECK(moved == 1 && at == 301);
        }
        {   // the special Mouse Mania has the sound of its "Special!" bubble 30 ticks after the drum stops and no voice; the ordinary one keeps its voice
            for (int kind : {1, (int)GbaGoldenMice}) {
                BattleGame g; setup(g, st, seed, true); std::vector<std::pair<int, int>> cues; int tick, who, what;
                g.sfx = [&](int id) { if (g.rouletteDrawState(tick, who, what)) cues.push_back({tick, id}); };
                runTo(g, kind); int stop = 0, bubble = 0, voice = 0;
                for (auto [t, id] : cues) { stop += t == 30 && id == 11; bubble += t == 60 && id == 6; voice += id >= 117 && id <= 124; }
                CHECK(stop == 1 && voice == (kind == 1) && (kind == 1 || bubble >= 1));
            }
        }
        {   // Blindfold and Night Time change only the picture
            for (int kind : {(int)GbaBlindfold, (int)GbaNight}) {
                BattleGame g; setup(g, st, seed, true); runTo(g, kind);
                for (int p = 0; p < 4; p++) g.score.player[p] = 0; for (int p = 0; p < 4; p++) CHECK(!g.blindfolded(p));
                g.score.add(1, 5); g.score.add(2, 5); BattleGame* q = &g; (void)q;
                CHECK(g.nightTime() == (kind == GbaNight));
            }
        }
        {   // difference test of the option: the same seed and players, other outcomes and another game
            BattleGame a, b; setup(a, st, seed, false); setup(b, st, seed, true);
            for (int t = 0; t < a.roundFrames * 2 && !(a.over && b.over); t++) { a.tick(); b.tick(); }
            for (int o : a.lastRoll) CHECK(o < 8); for (int o : b.lastRoll) { CHECK(o < 13); outcomes[o]++; }
            if (a.lastRoll != b.lastRoll && memcmp(a.score.player, b.score.player, sizeof a.score.player)) differs = true;
        }
    }
    CHECK(differs); CHECK(maxKittens > 20 && maxGolden >= 3 && stolen > 100);
    int cases = 0;
    if (FILE* c = fopen(argc > 2 ? argv[2] : "../local/oracle/gba_roulette_cases.txt", "r")) {
        int m, sec, p, rank, last, d1, d2, pos, ev, special;
        while (fscanf(c, "%d %d %d %d %d %d %d %d %d %d", &m, &sec, &p, &rank, &last, &d1, &d2, &pos, &ev, &special) == 10) {
            int k = gbaroulette::position(m * 60 + sec, rank, d1); if (k == last) k = gbaroulette::position(m * 60 + sec, rank, d2);
            static const int event[13] = {1, 0, 2, 3, 5, 4, 9, 7, 0, 10, 6, 8, 11};
            CHECK(k == pos && event[k] == ev && (k == 8) == (special != 0)); cases++;
        }
        fclose(c); CHECK(cases > 1000);
    }
    printf("gba roulette: up to %d kittens, %d golden mice, %d mice stolen; outcomes", maxKittens, maxGolden, stolen); for (int o : outcomes) printf(" %d", o);
    printf("; %d ROM selector cases; %d failures\n", cases, bad);
    return bad ? 1 : 0;
}
