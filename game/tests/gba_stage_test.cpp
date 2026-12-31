// Stage creation (core/gba_stage.hpp): the tools against the ROM's own (local/testdata/gba_stage_golden.bin, tools/oracle/make_gba_stage_golden.py), then what the ROM's code says about saving, and files.
#include "../core/gba_stage.hpp"
#include "../core/challenge_battle.hpp"
#include "../core/challenge.hpp"
#include <cstdio>
#include <iterator>
using namespace ccr;
static int bad = 0;
static void check(bool ok, const char* what) { if (!ok) { printf("FAIL %s\n", what); ++bad; } }
using G = GbaStage;

static void golden(const char* path) {
    FILE* f = fopen(path, "rb"); if (!f) { printf("%s is not there: the comparison with the ROM is skipped\n", path); return; }
    uint16_t cases = 0; if (fread(&cases, 2, 1, f) != 1) cases = 0; int presses = 0, wrong = 0;
    for (int n = 0; n < cases; ++n) {
        uint8_t head[3]; if (fread(head, 1, 3, f) != 3) { check(false, "short recording"); break; } G g;
        for (int i = head[1] | head[2] << 8; i > 0; --i) {
            uint8_t p[6 + 216]; if (fread(p, 1, sizeof p, f) != sizeof p) { check(false, "short recording"); break; } ++presses;
            G::Result r;
            if (p[0] == G::Walls) { r.changed = true; r.set = !g.wall(p[2], p[3], p[1]); g.setWall(p[2], p[3], p[1], r.set); } else r = g.use(head[0], p[0], p[1], p[2], p[3]);
            const int message = r.message < 0 ? 255 : r.message, sound = r.message >= 0 || !r.changed ? 255 : r.set ? 5 : 6;
            bool same = message == p[4] && sound == p[5]; for (int c = 0; c < G::kCells; ++c) same &= g.cells[(size_t)c] == (p[6 + 2 * c] | p[7 + 2 * c] << 8);
            if (!same && ++wrong <= 5) printf("kind %d tool %d button %d at %d,%d: message %d/%d sound %d/%d\n", head[0], p[0], p[1], p[2], p[3], message, p[4], sound, p[5]);
        }
    }
    fclose(f); check(wrong == 0, "a press differs from the ROM"); printf("%d presses in %d boards compared with the ROM\n", presses, cases);
}

int main(int argc, char** argv) {
    golden(argc > 1 ? argv[1] : "../local/testdata/gba_stage_golden.bin");
    {   // 4P: a hatch and the four rockets
        G g; check(!g.ready(G::FourPlayer) && g.whyNot(G::FourPlayer) == G::NeedHatch, "4P without anything");
        g.use(G::FourPlayer, G::Hatch, G::BtnR, 5, 4); check(g.whyNot(G::FourPlayer) == G::NeedFour, "4P without rockets");
        for (int b = 0; b < 4; ++b) g.use(G::FourPlayer, G::Rockets, b, b * 3, 0);
        check(g.ready(G::FourPlayer), "4P complete"); check(g.use(G::FourPlayer, G::Rockets, G::BtnA, 1, 1).message == G::BlueFull, "a second blue rocket");
        g.setWall(0, 0, G::BtnA, true); g.setWall(11, 3, G::BtnR, true);
        const Stage s = g.stage(G::FourPlayer); check(s.tiles[0] == 1 && s.tiles[3] == 3 && s.tiles[6] == 2 && s.tiles[9] == 4 && s.tiles[4 * 12 + 5] == 8, "4P tiles: blue, red, yellow, green, a hatch to the right");
        check(s.hw[0] && s.hw[9 * 12] && s.vw[3 * 13] && s.vw[3 * 13 + 12], "walls at the rim are on both sides");
        G back; check(G::deserialize(g.serialize(G::FourPlayer), G::FourPlayer, back) && back == g, "a file comes back"); check(!G::deserialize(g.serialize(G::FourPlayer), G::Team, back), "a file of another kind is refused");
        auto damaged = g.serialize(G::FourPlayer); damaged[8] = 0xff; damaged[9] = 3; check(!G::deserialize(damaged, G::FourPlayer, back), "a damaged file is refused");
        BattleGame game; game.start(s, 1); for (int i = 0; i < 1200; ++i) game.tick(); check(!game.sim.ents.empty(), "mice come out of the hatch");
    }
    {   // Same four hatches as gba_stage_gallery.py, including a saved-board round trip.
        G g, loaded;
        constexpr int heading[] = {North, South, West, East};
        for (int b = 0; b < 4; ++b) {
            g.use(G::FourPlayer, G::Rockets, b, b, 0);
            g.use(G::FourPlayer, G::Hatch, b, 4+b, 4);
        }
        check(G::deserialize(g.serialize(G::FourPlayer), G::FourPlayer, loaded), "load four hatches");
        BattleGame game; game.gbaField = true; game.start(loaded.stage(G::FourPlayer), 1);
        for (int i = 0; i < 1200; ++i) game.tick();
        unsigned seen = 0;
        for (const auto& spawn : game.gen->spawns) {
            const int b = spawn.x - 4;
            if (spawn.y == 4 && b >= 0 && b < 4 && spawn.dir == heading[b]) seen |= 1u << b;
            else check(false, "unexpected hatch or spawn heading");
        }
        check(seen == 15, "spawns follow all four saved editor headings");
    }
    {   // Team: the two rockets of a team belong to its two players; Cat soccer keeps the codes of the game's own boards
        G g; g.use(G::Team, G::Hatch, G::BtnB, 6, 4); for (int k = 0; k < 2; ++k) for (int b = 0; b < 2; ++b) g.use(G::Team, G::Rockets, b, b * 11, k * 8);
        check(g.ready(G::Team) && g.ready(G::CatSoccer), "Team complete"); const Stage s = g.stage(G::Team), c = g.stage(G::CatSoccer);
        check(s.tiles[0] == 1 && s.tiles[11] == 2 && s.tiles[96] == 3 && s.tiles[107] == 4, "Team tiles"); check(c.tiles[0] == 1 && c.tiles[11] == 2 && c.tiles[96] == 1 && c.tiles[107] == 2, "Cat soccer tiles");
        ChallengeBattleGame game; game.start(c, 4, 1); for (int i = 0; i < 900; ++i) game.tick(); check(game.phase == ChallengeBattleGame::Play && game.ownTeam() <= 20 && !game.game.sim.ents.empty(), "Cat soccer runs on a made board");
    }
    {   // a puzzle and its solution, there and back
        G g; g.use(G::Puzzle, G::Mice, G::BtnR, 0, 4); g.use(G::Puzzle, G::Solution, G::BtnA, 5, 4); g.use(G::Puzzle, G::Rockets, G::BtnA, 5, 1); check(!g.ready(G::Puzzle) && g.ready(G::Puzzle, true) && g.whyNot(G::Puzzle) == G::NotSolved, "a puzzle waits for its solution");
        const auto arrows = g.solution(); check(arrows.size() == 1 && arrows[0].x == 5 && arrows[0].y == 4 && arrows[0].dir == North, "the solution's arrow"); check(G::fromPuzzle(g.stage(G::Puzzle), arrows) == g, "a puzzle comes back");
        Sim sim; sim.load(g.stage(G::Puzzle)); for (const auto& a : arrows) sim.placeArrow(a.x, a.y, a.dir); for (int i = 0; i < 400 && !sim.saved; ++i) sim.tick(); check(sim.saved == 1, "the solution works");
    }
    {   // Get mice
        G g; check(g.ready(G::GetMice) && g.playRefusal(G::GetMice) == G::NoMouse, "Get mice may be saved empty but not played"); g.use(G::GetMice, G::Mice, G::BtnL, 6, 2); g.use(G::GetMice, G::Rockets, G::BtnA, 0, 2); check(g.playRefusal(G::GetMice) == G::None, "Get mice with a mouse");
        ChallengeGame game; game.start(g.stage(G::GetMice), 0); game.skipIntro(); for (int i = 0; i < 1200 && game.phase != ChallengeGame::Result; ++i) game.tick(); check(game.phase == ChallengeGame::Result, "Get mice can be won");
    }
    printf(bad ? "%d failed\n" : "gba_stage_test: pass\n", bad); return bad != 0;
}
