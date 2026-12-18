// Battle scoreboard (original SC_AddScore / SC_CatHasCome); verified against the original (tests/score_test.cpp).
#pragma once
namespace ccr {
class Scoreboard {
public:
    static constexpr int kMax = 999;
    int player[4] = {0, 0, 0, 0};
    int team[2] = {0, 0};
    int catCounter[2] = {20, 20};            // per team parity; decremented (min 0) whenever a cat enters a rocket
    void add(int p, int delta) {             // SC_AddScore
        player[p] += delta; if (player[p] < 0) player[p] = 0;
        team[p & 1] += delta; if (team[p & 1] < 0) team[p & 1] = 0;
        if (player[p] > kMax) player[p] = kMax;
        if (team[p & 1] > kMax) team[p & 1] = kMax;
    }
    static int handicapped(int loss, int h) {   // GBA 0x08003466: levels 1-4 take level x (loss/5) off, at least 1; level 5 takes nothing
        if (h >= 5) return 0; if (h <= 0 || loss <= 0) return loss; loss -= (loss / 5) * h; return loss ? loss : 1;
    }
    void catHasCome(int p, int h = 0) {      // SC_CatHasCome: the cat takes a third (rounded up) of the player's and the team's score (h: the port's handicap, GBA rule)
        player[p] -= handicapped((player[p] + 2) / 3, h); if (player[p] < 0) player[p] = 0;
        team[p & 1] -= handicapped((team[p & 1] + 2) / 3, h); if (team[p & 1] < 0) team[p & 1] = 0;
        if (--catCounter[p & 1] < 0) catCounter[p & 1] = 0;
    }
    void gbaCatHit(int p, bool big, int h = 0) {        // GBA 0x08003408: a third (a half from a cat that ate 50 mice), rounded down but at least 1; nothing from 0. Team Battle uses the team's slot (owner & 1, 0x08003570)
        auto take = [big, h](int& s) { if (s <= 0) return; const int loss = big ? s / 2 : s / 3; s -= handicapped(loss ? loss : 1, h); };
        take(player[p]); take(team[p & 1]);
        if (--catCounter[p & 1] < 0) catCounter[p & 1] = 0;
    }
    int catDemerit(int p, bool teamMode) const { return ((teamMode ? team[p & 1] : player[p]) + 2) / 3; }   // SC_GetCatDemerit
};
} // namespace ccr
