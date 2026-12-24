// Boards for the online tests: the battle stages from the game's files, or a few made-up ones where there are none (the online builds).
#pragma once
#include "../core/net_match.hpp"
#include <cstdio>
namespace ccr {
inline MatchBoards readBattleBoards(const char* path, int source = 2) {   // source 6: the GBA's, in gba/gba_battle.bin
    MatchBoards out; FILE* f = fopen(path, "rb"); if (!f) return out; uint32_t n = 0; if (fread(&n, 4, 1, f) != 1) n = 0;
    for (uint32_t i = 0; i < n; ++i) { uint8_t h[4], walls[237], title[32]; Stage st; if (fread(h, 1, 4, f) != 4 || fread(st.tiles, 1, 108, f) != 108 || fread(walls, 1, 237, f) != 237 || fread(title, 1, 32, f) != 32) break;
        for (int r = 0; r < 10; ++r) for (int c = 0; c < 12; ++c) st.hw[r * 12 + c] = walls[25 * r + c];
        for (int r = 0; r < 9; ++r) for (int c = 0; c < 13; ++c) st.vw[r * 13 + c] = walls[25 * r + 12 + c];
        if (h[0] == source) out.push_back(st); }
    fclose(f); return out;
}
inline MatchBoards madeUpBoards() {                     // 1-4 rockets, 5-8 generators (south, west, north, east), the outer walls and a few inside
    MatchBoards out;
    for (int k = 0; k < 4; ++k) {
        Stage s{}; auto tile = [&s](int x, int y, int t) { s.tiles[12 * y + x] = (uint8_t)t; };
        for (int c = 0; c < 12; ++c) s.hw[c] = s.hw[9 * 12 + c] = 1;
        for (int r = 0; r < 9; ++r) s.vw[13 * r] = s.vw[13 * r + 12] = 1;
        tile(2, 2 + (k & 1), 1); tile(9, 2, 2); tile(2, 6, 3); tile(9, 6 - (k >> 1), 4);
        tile(0, 0, 8); tile(11, 8, 6); if (k & 1) { tile(5, 4, 5); tile(6, 4, 7); } if (k & 2) { tile(0, 8, 7); tile(11, 0, 5); }
        for (int j = 0; j < 9; ++j) { const int x = (3 * j + 5 * k + 1) % 11, y = (2 * j + k) % 8; if (j & 1) s.hw[12 * (y + 1) + x] = 1; else s.vw[13 * y + x + 1] = 1; }
        out.push_back(s);
    }
    return out;
}
} // namespace ccr
