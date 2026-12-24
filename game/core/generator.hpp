// Battle-mode mouse/cat generators (original GE_Generator4Exe). Verified against the original's spawn logs (tests/gen_test.cpp).
#pragma once
#include "rng.hpp"
#include "roulette_gba.hpp"
#include <vector>
namespace ccr {
struct GenCell { int x, y, dir; };
struct Spawn { int frame; bool cat; int x, y, dir, mouseType; };
struct GenParams {                       // 7-word block filled by GE_StartGenerator4Manager (values seen in free-for-all battle)
    int capMice = 100, capSpecial1 = 2, capSpecial2 = 1;
    float pSpawn = 0.0125f, pSpecial1 = 0.01f, pSpecial2 = 0.1f, pCat = 0.05f;
};
class Generator {
public:
    Generator(std::vector<GenCell> cells, uint32_t seed, GenParams p = {}) : cells_(std::move(cells)), rng_(seed), p_(p) {}
    uint32_t flags = 0;                  // GE_SetProhibitGenerator mask: 1 no normal mice, 2 no special 1, 4 no special 2, 8 no cats
    int mice = 0, cnt1 = 0, cnt2 = 0;    // alive counts per mouse type (GE_MouseCountUp/Down index word type + 6 of the manager block): mice = normal mice only, the one the cap check reads
    bool catOut = false;                 // cleared by GE_CatIsLost
    int spawnLag = 2;   // frames of spawns the cap check does not see (this frame included)
    int lagA_ = 0, lagB_ = 0, lagC_ = 0;            // mice spawned this frame / last frame: GE_MouseCountUp runs when the new mouse task first executes, after the generator task of the frame that created it, so the cap check does not see them yet (measured: the count block lags the spawns by one frame)
    int timer = 0;                       // frames since the last cat was lost
    std::vector<Spawn> spawns;
    GenParams& params() { return p_; }
    Rng& rng() { return rng_; }          // shared with the cat respawn (FUN_000292c0 draws from the same stream)
    // GBA roulette events replace the generator routine (0x080022a4, 0x08002474, 0x08002384).
    enum GbaMode { GbaOff, GbaGolden, GbaNone, GbaKitten } gbaMode = GbaOff;
    int gbaGolden = 0, gbaGolden3 = 0, gbaKittens = 0;                 // alive now, counted by the battle before every frame
    int gbaRotation = 0;                                               // 0x03002c01: the generator whose turn it is
    int draw15() { return (int)(rng_.next() * 32768.0f) & 0x7fff; }
    void startGba(GbaMode mode) { gbaMode = mode; gbaRotation = (int)cells_.size() - 1; catOut = false; timer = 0; }
    void frame(int f) {
        if (gbaMode != GbaOff) { gbaFrame(f); return; }
        if (lock2_ > 0) lock2_--;
        if (lock1_ > 0) lock1_--;
        lagC_ = lagB_; lagB_ = lagA_; lagA_ = 0;
        for (const GenCell& g : cells_) {
            if (!(flags & 8) && !catOut && timer > 299) { put(f, true, g, 0); catOut = true; continue; }
            if (mice - (spawnLag >= 1 ? lagA_ : 0) - (spawnLag >= 2 ? lagB_ : 0) - (spawnLag >= 3 ? lagC_ : 0) >= p_.capMice) break;
            float r = rng_.next();
            if (!(r < p_.pSpawn)) continue;
            float r2 = rng_.next(); float thr = p_.pSpecial1;
            if (!(flags & 2) && lock1_ == 0 && cnt1 < p_.capSpecial1 && r2 < thr) { lock1_ = 15; put(f, false, g, 1); cnt1++; continue; }
            thr = thr + p_.pSpecial2;
            if (!(flags & 4) && lock2_ == 0 && cnt2 < p_.capSpecial2 && r2 < thr) { lock2_ = 15; put(f, false, g, 2); cnt2++; continue; }
            if (!(flags & 8) && !catOut && r2 < thr + p_.pCat) { put(f, true, g, 0); catOut = true; continue; }
            if (flags & 1) continue;
            put(f, false, g, 0); mice++; lagA_++;
        }
        timer = catOut ? 0 : timer + 1;
    }
private:
    void gbaFrame(int f) {
        const int n = (int)cells_.size();
        if (gbaMode == GbaGolden) for (int i = n - 1; i >= 0; i--) {   // 0x080022a4: one type 3 and n - 1 golden mice alive. The ROM runs the last hole's task first, and either mouse passes the turn on, so all of them come out in one frame
            if (i != gbaRotation) continue;
            if (gbaGolden3 == 0) { put(f, false, cells_[i], MouseGolden3); gbaGolden3++; }
            else if (gbaGolden < n - 1) { put(f, false, cells_[i], 1); gbaGolden++; cnt1++; }
            else continue;
            if (--gbaRotation < 0) gbaRotation = n - 1;
        }
        else for (int i = 0; i < n; i++) {
            const GenCell& g = cells_[i];
            if (gbaMode == GbaKitten) {
                bool cat = !catOut && timer > 299;
                if (!cat) {
                    if (gbaKittens >= gbaroulette::kCap || draw15() > gbaroulette::kKitten) continue;
                    const int second = draw15();
                    cat = !catOut && second <= gbaroulette::kKittenCat;
                }
                if (cat) { put(f, true, g, 0); catOut = true; } else { put(f, false, g, MouseKitten); gbaKittens++; }
            }
        }
        timer = catOut ? 0 : timer + 1;
    }
    void put(int f, bool cat, const GenCell& g, int type) { spawns.push_back({f, cat, g.x, g.y, g.dir, type}); }
    std::vector<GenCell> cells_; Rng rng_; GenParams p_; int lock1_ = 0, lock2_ = 0;
};
} // namespace ccr
