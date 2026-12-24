// The same battle on every system: whole matches on made-up boards with scripted players must end every second with the hashes recorded here. Windows, Linux, macOS (Intel and Apple
// Silicon) and Android builds all run this; online play depends on it. No game files are needed. usage: net_golden_test [--print]
#include "../core/net_proto.hpp"
#include "net_boards.hpp"
#include <cstring>
using namespace ccr;
struct Golden { const char* name; uint8_t dreamcast, team, gba, speed, highMice; int lv[4]; uint32_t seed, hash; int roll = -1; };   // roll: the one event every roulette gives, so that each of the 13 is played on every system
static const Golden kGolden[] = {
    {"Dreamcast, four people", 1, 0, 0, 2, 0, {-1, -1, -1, -1}, 1, 0x1ccd4849},
    {"Dreamcast, computers of every level", 1, 0, 0, 3, 1, {0, 1, 2, 3}, 2, 0x65188023},
    {"Dreamcast team battle", 1, 1, 0, 1, 1, {-1, 4, 3, -1}, 3, 0x019ac355},
    {"Mobile, people and computers", 0, 0, 0, 2, 1, {-1, 3, -1, 2}, 4, 0x2f74f3d0},
    {"Mobile team battle, fastest", 0, 1, 0, 4, 1, {-1, -1, 3, 3}, 5, 0x6232fed9},
    {"GBA rules, four people", 1, 0, 1, 2, 1, {-1, -1, -1, -1}, 6, 0x3aeaee24},
    {"GBA rules, computers", 0, 0, 1, 3, 1, {0, 1, 2, 4}, 7, 0x83eef982},
    {"GBA rules, team battle", 1, 1, 1, 4, 1, {-1, 2, -1, 3}, 8, 0x5807b927},
    {"every roll: Cat Mania", 0, 1, 1, 2, 1, {-1, 0, -1, 2}, 20, 0x88f81fe9, 0},
    {"every roll: Mouse Mania", 1, 0, 1, 2, 1, {-1, 1, -1, 3}, 21, 0x1ab55275, 1},
    {"every roll: Speed Up", 0, 0, 1, 2, 1, {-1, 2, -1, 4}, 22, 0xaa7d2f2b, 2},
    {"every roll: Slow Down", 1, 1, 1, 2, 1, {-1, 3, -1, 0}, 23, 0x7030c2b9, 3},
    {"every roll: Place Arrows Again", 0, 0, 1, 2, 1, {-1, 4, -1, 1}, 24, 0xcddfb789, 4},
    {"every roll: Everybody Move", 1, 0, 1, 2, 1, {-1, 0, -1, 2}, 25, 0x6ba708cd, 5},
    {"every roll: Cat Attack", 0, 1, 1, 2, 1, {-1, 1, -1, 3}, 26, 0x33c9c756, 6},
    {"every roll: Mouse Monopoly", 1, 0, 1, 2, 1, {-1, 2, -1, 4}, 27, 0x9fcc37bf, 7},
    {"every roll: special Mouse Mania", 0, 0, 1, 2, 1, {-1, 3, -1, 0}, 28, 0x041d4d15, 8},
    {"every roll: Stealing Mania", 1, 1, 1, 2, 1, {-1, 4, -1, 1}, 29, 0x053ba48a, 9},
    {"every roll: Blindfold the Winner", 0, 0, 1, 2, 1, {-1, 0, -1, 2}, 30, 0x4f745c83, 10},
    {"every roll: Kitten Mania", 1, 0, 1, 2, 1, {-1, 1, -1, 3}, 31, 0x65095142, 11},
    {"every roll: Night Time", 0, 1, 1, 2, 1, {-1, 2, -1, 4}, 32, 0x553ed955, 12},
};
#ifdef __ANDROID__
alignas(64) thread_local volatile char tlsRoom[64];   // Android refuses a stand-alone program whose thread storage is not aligned to 64
#endif
int main(int argc, char** argv) {
    const bool print = argc > 1 && !strcmp(argv[1], "--print");
#ifdef __ANDROID__
    tlsRoom[0] = 1;
#endif
    const MatchBoards boards = madeUpBoards(); int bad = 0; long ticks = 0; uint32_t id = 1; int events = 0, rounds = 0; BattleMatch m;   // one match after another in the same object, as in a game that stays open: nothing of the last one may stay
    for (int turn = 0; turn < 2; ++turn) for (const Golden& c : kGolden) {
        MatchRules r; r.dreamcast = c.dreamcast; r.team = c.team; r.speed = c.speed; r.highMice = c.highMice; r.rotateOwn = !c.dreamcast; r.minutes = 1; r.wins = 4; r.stage = (uint8_t)(c.seed & 3);
        if (c.gba) { r.gbaCpu = r.gbaCats = r.gbaRoulette = r.randomNext = 1; r.field = 2; r.handicap[0] = 3; } else r.field = c.dreamcast ? 0 : 1;
        m.start(&boards, r, c.lv, c.seed); m.game.forceOutcome = c.roll; bool rolled = c.roll < 0; uint32_t lcg = c.seed, h = 2166136261u; auto draw = [&lcg](uint32_t n) { lcg = lcg * 1103515245u + 12345u; return (lcg >> 16) % n; }; int kind = -1;
        for (int t = 0; t < (c.roll < 0 ? 60 * 200 : 60 * 60); ++t, ++ticks) {
            PadInput in[4]; for (PadInput& i : in) { if (draw(35) == 0) { const int x = (int)draw(12), y = (int)draw(9), d = (int)draw(4); i.setArrow(x, y, d); } if (draw(200) == 0) i.flags |= PadInput::Ok; }
            if (t == 3000) m.setSeat(1, m.level[1] < 0 ? 3 : -1);                    // a computer takes over, or a person comes back
            m.step(in); if (m.game.activeEventKind() != kind) { kind = m.game.activeEventKind(); events += kind >= 0; rolled |= kind == c.roll; }
            if (t % 60 == 59) h = (h ^ m.hash()) * 16777619u;
        }
        rounds += m.roundNo; if (!rolled) { ++bad; printf("FAIL %s: never came\n", c.name); } const bool ok = h == c.hash; bad += !ok; if (turn) { if (!ok) printf("FAIL %s: another result when it is not the first match\n", c.name); continue; } id = id * 31 + h;
        if (print) printf("%s: 0x%08x\n", c.name, h); else if (!ok) printf("FAIL %s: 0x%08x, expected 0x%08x\n", c.name, h, c.hash);
    }
    if (print) printf("kSimId 0x%08x\n", id); else if (id != net::kSimId) { ++bad; printf("FAIL net_proto.hpp: kSimId should be 0x%08x, so that older games are told they differ\n", id); }
    printf("same battle everywhere: %ld ticks, %d rounds, %d roulette events, %d of %d matches differ\n", ticks, rounds, events, print ? 0 : bad, (int)(sizeof kGolden / sizeof *kGolden)); return bad && !print ? 1 : 0;
}
