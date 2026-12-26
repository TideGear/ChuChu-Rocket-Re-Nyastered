// The words, bursts and flying cats over the rockets (core/field_sign.hpp): when they start, how they move, what number they show.
#include "../core/challenge_battle.hpp"
#include "../core/challenge.hpp"
#include <cstdio>
using namespace ccr;
static int failed = 0;
static void check(bool ok, const char* what) { if (!ok) { printf("FAIL %s\n", what); failed++; } }
static int count(const Sim& s, FieldSign::Kind k) { int n = 0; for (const auto& f : s.signs) n += f.kind == k; return n; }
static Stage board() {   // rockets in the corners, no generators
    Stage st{}; return st;
}
int main() {
    {   // the words drift away from the nearer edge for 30 ticks
        FieldSign a = FieldSign::words(FieldSign::Crush, 22.5f, 112.5f, 7);
        check(a.drawX() == 22.5f + 6 + 12 && a.drawZ() == 112.5f + 4 - 8, "start of Ouch, left bottom");
        for (int i = 0; i < 29; i++) a.tick();
        check(!a.finished() && std::fabs(a.drawX() - (40.5f + 0.4f * 29)) < 1e-3f && std::fabs(a.drawZ() - (108.5f - 0.3f * 29)) < 1e-3f, "Ouch drifts right and up");
        a.tick(); check(a.finished(), "Ouch lasts 30 ticks");
        FieldSign b = FieldSign::words(FieldSign::Nice, 157.5f, 22.5f); check(b.drawX() == 145.5f && b.drawZ() == 30.5f, "All right starts left and down of a right top rocket");
    }
    {   // the bursts' pictures
        FieldSign f{FieldSign::Flower, 90, 60}; bool ok = true; for (int i = 0; i < 47; i++, f.tick()) ok = ok && !f.finished() && f.frame() >= 0 && f.frame() < 8 && f.burst() == i / 16;
        check(ok && f.finished(), "fireworks: three colours of eight pictures in 47 ticks");
        FieldSign b{FieldSign::Bomb, 90, 60}; ok = true; for (int i = 0; i < 31; i++, b.tick()) ok = ok && !b.finished() && b.frame() == i / 2;
        check(ok && b.finished() && b.frame() == 15, "explosion: sixteen pictures in 31 ticks");
    }
    {   // the Cat Attack cat reaches the rocket, then sinks
        FieldSign c = FieldSign::flyingCat(22.5f, 112.5f); int arrived = -1; for (int i = 0; i < 60; i++) { c.tick(); if (c.arrived && arrived < 0) arrived = i; }
        check(c.finished() && arrived > 20 && arrived < 55 && std::fabs(c.x - 22.5f) < 0.1f && std::fabs(c.z - 112.5f) < 0.1f && c.height < 20.0f, "the cat flies to the rocket within a second");
    }
    {   // All right, then fireworks where the words ended
        Sim s; s.signs.push_back(FieldSign::words(FieldSign::Nice, 22.5f, 22.5f, 0, -1)); s.tickSigns(); const FieldSign start = s.signs[0]; check(start.age == 0, "All right starts one pass after the mouse");
        for (int i = 0; i < 30; i++) s.tickSigns();
        check(s.signs.size() == 1 && s.signs[0].kind == FieldSign::Flower && std::fabs(s.signs[0].x - (22.5f + 12 + 12)) < 1e-3f, "fireworks follow");
        for (int i = 0; i < 47; i++) s.tickSigns(); check(s.signs.empty(), "nothing is left");
    }
    {   // Cat Attack in Team Battle and 4P: every opponent's rocket, the number read before that rocket's loss
        for (int team = 0; team < 2; team++) {
            BattleGame g; g.start(board(), 1); g.teamMode = team != 0; for (int p = 0; p < 4; p++) { g.score.player[p] = 30; } g.score.team[0] = g.score.team[1] = 60;
            for (int p = 0; p < 4; p++) { g.sim.rocketPos[p][0] = p * 3; g.sim.rocketPos[p][1] = 4; }
            g.startEventForTest(6, 0); for (int i = 0; i < 62; i++) g.tick();
            check(count(g.sim, FieldSign::Bomb) == (team ? 2 : 3) && count(g.sim, FieldSign::Crush) == (team ? 2 : 3), team ? "team: the two rockets of the other team" : "4P: three rockets");
            for (const auto& s : g.sim.signs) if (s.kind == FieldSign::Crush) { check(s.value == (team ? (s.x < 60 ? 20 : 14) : 10), "the loss shown"); }
            check(team ? g.score.team[1] == 40 && g.score.team[0] == 60 : g.score.player[1] == 20 && g.score.player[0] == 30, "the loss itself is unchanged");
        }
    }
    {   // Everybody Move: the rockets are at their new cells at once, the picture flies there in 60 passes
        BattleGame g; g.start(board(), 1); int old[4][2]; for (int p = 0; p < 4; p++) { old[p][0] = g.sim.rocketPos[p][0] = p * 3; old[p][1] = g.sim.rocketPos[p][1] = 4; }
        g.startEventForTest(5, 0); int seen = 0; bool from = false, near = false, left = false;
        for (int i = 0; i < 70; i++) {
            g.tick(); if (!g.sim.flight.on()) continue;
            if (!seen++) { from = true; for (int p = 0; p < 4; p++) { from = from && std::fabs(g.sim.flight.x[p] - (old[p][0] + 0.5f) * 15.0f) < 0.01f; left = left || g.sim.rocketPos[p][0] != old[p][0]; } }
            if (g.sim.flight.age == 60) { near = true; for (int p = 0; p < 4; p++) near = near && std::fabs(g.sim.flight.x[p] - (g.sim.rocketPos[p][0] + 0.5f) * 15.0f) < 1.5f && g.sim.flight.height(p) < 1.0f; }
        }
        check(from && left && near && seen == 61 && !g.sim.flight.on(), "Everybody Move: the rockets fly from their old cells to the new ones");
    }
    printf(failed ? "field_sign_test: %d failed\n" : "field_sign_test OK\n", failed); return failed ? 1 : 0;
}
