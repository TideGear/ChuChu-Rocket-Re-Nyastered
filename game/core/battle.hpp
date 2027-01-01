// Battle game: ties the verified components (Sim movement, Generator, Scoreboard, Roulette) into one fixed-tick battle.
// Verified parts: movement, generator spawn log, scoring, roulette selector. NOT yet verified against the original: frame order
// inside a tick, roulette event handler effects beyond the constants in docs/rules_events.md, round length, fever spawn changes.
#pragma once
#include "sim.hpp"
#include "generator.hpp"
#include "score.hpp"
#include "cpu_gba.hpp"
#include "roulette.hpp"
#include "roulette_gba.hpp"
#include "cpu.hpp"
#include <algorithm>
#include <memory>
#include <optional>
#include <cstdlib>
#include <cstdio>
#include <functional>
#include <cstdio>
namespace ccr {

inline bool battleArrowVisible(int ttl) {
    return ttl < 0 || ttl > 60 || (ttl > 0 && (ttl & 1));
}

inline bool battleTaskClassRuns(uint32_t taskClass, uint32_t taskMask) {
    return (taskClass & taskMask) == 0;
}

inline uint32_t battleTaskMaskForRouletteStatus(int status) {
    return status == 1 ? 0x1fu : status == 2 ? 0x13u : 0u;
}

inline uint32_t battleTaskMaskForRoulette(bool rolling, bool thawing,
                                          bool freezeEvent, bool placeArrowsAgain) {
    if (rolling || thawing || freezeEvent) return battleTaskMaskForRouletteStatus(1);
    return battleTaskMaskForRouletteStatus(placeArrowsAgain ? 2 : 0);
}

inline int battleMusicEventKind(int visibleRollOutcome, int activeEvent) {
    return visibleRollOutcome >= 0 ? visibleRollOutcome : activeEvent;
}

// The ROM's tune (its own numbers) for each outcome of this port, 0 = the battle tune goes on: the dispatcher at 0x0800796c-0x08007b96.
inline int gbaEventTune(int event) {
    static constexpr int tune[GbaOutcomeCount] = {17, 16, 14, 15, 0, 0, 0, 0, 20, 22, 21, 19, 23};
    return event >= 0 && event < GbaOutcomeCount ? tune[event] : 0;
}

inline int battleMusicSong(int event, int normalSong, bool useEventMusic = true) {
    static constexpr int eventSongs[4] = {6, 5, 3, 4};
    if (event == GbaGoldenMice) event = 1;   // only without the ROM's sound data: its own tune is gbaEventTune's
    return useEventMusic && event >= 0 && event < 4 ? eventSongs[event] : normalSong;
}

// An owned object that is copied with its owner (std::unique_ptr would forbid copying the battle).
template<class T> class Boxed {
    std::unique_ptr<T> p_;
public:
    Boxed() = default;
    Boxed(const Boxed& o) : p_(o.p_ ? std::make_unique<T>(*o.p_) : nullptr) {}
    Boxed& operator=(const Boxed& o) { if (this != &o) { if (p_ && o.p_) *p_ = *o.p_; else p_ = o.p_ ? std::make_unique<T>(*o.p_) : nullptr; } return *this; }
    Boxed& operator=(std::unique_ptr<T> p) { p_ = std::move(p); return *this; }
    void reset(T* p = nullptr) { p_.reset(p); }
    T* operator->() const { return p_.get(); }
    T& operator*() const { return *p_; }
    explicit operator bool() const { return (bool)p_; }
};

class BattleGame {
public:
    BattleGame() = default;
    BattleGame(const BattleGame&) = delete;            // the hooks point into their own game: use copyState
    // Takes over another battle's whole state (online play rewinds with it). The sound, vibration and trace hooks stay this game's own.
    void copyState(const BattleGame& o) {
        if (this == &o) return;
        auto keepVibrate = std::move(vibrate); auto keepSfx = std::move(sfx); auto keepGba = std::move(gbaSfx); auto keepTrace = std::move(traceSelector);
        *this = o;
        vibrate = std::move(keepVibrate); sfx = std::move(keepSfx); gbaSfx = std::move(keepGba); traceSelector = std::move(keepTrace);
        bindHooks();
    }
    void clear() { *this = BattleGame(); }             // a new game: every setting and hook at its default
    // Online play: a computer player takes a seat during a battle, and gives it back.
    void takeOver(int p, int level) {
        cpuLevel[p] = level; gbaType[p] = (uint8_t)(std::min(level, 4) + 1); sim.allocSlot(-2);
        cpu[p].start(cpuEnv, p, level);
        if (gbaCpu) { gbaSeat(p); gba::initCpu(gbaEnv, p); }
    }
    void handBack(int p) { cpuLevel[p] = -1; if (gbaCpu) gbaEnv.ptype[3 * p] = 0; }
private:
    BattleGame& operator=(const BattleGame&) = default;   // only through copyState
public:
    void setCharaSpeed(float v);   // test harness (defined below)
    bool teamMode = false;                          // Team Battle (GA game type 1): teams are the player parity (0 and 2 against 1 and 3); changes the roulette events' opponents and the rocket shuffle table
    // RO_RocketSetPukuPuku adds 0.2 per mouse entering, capped at 1.5.
    float puku[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float rocketPulseDecay = 0.05f; // every pass, down to 1: Dreamcast task 0x8c01c380, RO_RocketPukuPukuExec (iPad 0x16bbc), which both rocket managers start.
    static constexpr int kArrowTtl = 600, kArrowSlots = 3;
    Sim sim; Boxed<Generator> gen; Scoreboard score; Boxed<Roulette> roulette;   // table = first 128 draws of a fresh RNG with the battle seed (as verified in roulette_test)
    int frame = 0, clock = 0, roundFrames = 60 * 180;   // clock = frames the round countdown has run: it stops while the roulette wheel task is alive (FourBattleLoop phase 2 counts the timers only when RL_GetRoulette4Status() == 0)
          // round length: setting-dependent in the original (not extracted yet)
    float baseScale = 1.0f;                      // GA_OnGameFlag speed-option multiplier (0.25 with the option unset)
    bool gbaField = false; int gbaSpeed = 2;     // GBA battle field (settings battle_field): speeds from the table 0x08087BFE by the speed option (0x030042A0, default 2), cell-by-cell movement (Sim::gbaCells) and at most 64 normal mice (0x080026FC)
    float mouseFactor = 1.5f;                    // mouse speed over cat speed (GA_GetMouseSpeed: 1.5; GBA: the table's own pair)
    GenParams generatorParams;
    bool dreamcastRng = false;   // Dreamcast Battle: spawn, cat and roulette draws come from the executable's rand() LCG (rng.hpp), not the mobile Mersenne Twister
    float charaSpeed = 1.0f;                     // GA_SetCharaSpeed (events scale cat and mouse together); base speeds 1.0 / 1.5
    int event = -1, eventLeft = 0; bool over = false;
    int rankOf(int p) const { return rank_[p]; }
    uint32_t activeTaskMask() const { return freezeOnRoll ? taskMask() : 0; }
    bool rotateOwn = false;                      // true: re-placing on your own arrow rotates it (the flagged branch of FUN_0002859c)
    int catManiaLimit = 1200;                     // Cat Mania length in frames: 1200 in the verification harness (task server run twice per frame), 601 measured in ChallengeLoop
    bool thaw_ = false; float earlyChance_ = -1.0f;
    bool cpuRunsOnFreeze = false;                 // the computer players' think tasks carry char ID 0, so they keep running while the wheel spins
    bool ffaShuffle = false;                      // RO_ShuffleRockets picks its table from the game type: Challenge (type 2) uses the free-for-all one
    std::vector<std::pair<int,int>> pendRefresh2_;
    std::vector<std::pair<int,int>> lateNow_, lateNext_;   // cells of arrows a player's placement replaced: their collision word clears two ticks after the placement (measured, Challenge stage 24)
    bool heatArrowLag = false;                    // player arrows enter the CPU heat spread one tick after the collision words (measured in ChallengeLoop; off in the whole-battle harness runs)
    bool freezeOnRoll = false;                    // the original's task mask while the wheel spins (measured in ChallengeLoop, stage 24); the whole-battle verification harness never applied it
    bool rouletteEnabled = true;                 // test harness: the emulated original rolls only under conditions not yet understood (see docs)
    bool genFirst = true;                        // generator task runs before the entity tasks (measured: 26/26 battles identical)
    // CPU players (Android CT_*): level 0..3 or 4 = chosen from time and player; -1 = human
    bool gbaCpu = false; gba::Env gbaEnv; uint8_t gbaType[4] = {1, 1, 1, 1}; int humanCell[4][2] = {{2, 2}, {9, 2}, {2, 6}, {9, 6}};   // GBA CPU players (transcribed ROM routines, game/core/cpu_gba.hpp): personality type per player (1 "Weak", the ROM's default in both start methods, 0x08005604; 2 HatesCats, 3 LovesMice, 4 Tough, 5 Random), human cursor cells
    CpuEnv cpuEnv; CpuLcg cpuLcg; CpuPlayer cpu[4]; int cpuLevel[4] = {-1, -1, -1, -1}; bool cpuFirst = true, cpuReverse = false;
    struct Put { int frame, player, x, y, dir; }; std::vector<Put> cpuPuts;
    void setCpu(int p, int level) { cpuLevel[p] = level; }
    bool rouletteManager = true;                 // false: emulated-original harness never starts the roulette manager (table of zeros)
    int gtOff = 0; int fixedGameTime = -1, fixedBcd = -1;   // test harness: the emulated original never advances TI_GetGameTime / the BCD timer (both 0)
    std::function<void(int, int)> vibrate;       // vibration hook, the rocket's player and the level: 2 for a 50 or ? mouse (Android FUN_00035488, Dreamcast 0x8c019646), 4 for a cat (Dreamcast only, 0x8c01153c and 0x8c01d448)
    std::function<bool(int)> gbaSfx;             // GBA sound hook: a sound of the ROM's own list at a moment where it differs from the shared cues; false = another sound source is on, use the shared cue
    std::function<void(int)> sfx;                // sound hook: ChuSECall ids (0x13 refused, 1 arrow placed, 6 mouse home, 7 cat in rocket, 10 roulette)
    int localPlayer = 0;
    int activeEventKind() const { return evs_.empty() ? -1 : evs_.back().kind; }   // roulette outcome (0..7) of the running event, or -1 (Android/HD music selection)
    int musicEventKind() const { return battleMusicEventKind(roll_.active && roll_.elapsed >= 1 ? roll_.outcome : -1, activeEventKind()); }   // Android/HD request event music when the wheel first becomes visible.
    bool rollPending() const { return roll_.active; }
    bool rouletteDrawState(int& tick, int& player, int& outcome) const {
        if (!roll_.active || roll_.elapsed <= 0) return false;
        tick = roll_.elapsed - 1;
        player = lastRoller_;
        outcome = roll_.outcome;
        return true;
    }
    // GBA roulette (option): 13 outcomes, the ROM's weights and its five extra events (roulette_gba.hpp).
    bool gbaRoulette = false;
    bool gbaCatHit = false;                      // GBA cat-in-rocket loss (Scoreboard::gbaCatHit) instead of the Dreamcast third
    int handicap[4] = {0, 0, 0, 0};              // per player 0-5, humans only (setCpu players ignore it); GBA 0x08003466
    bool gbaCatGrowth = false;                   // GBA 4P/Team Battle: cats count the mice they eat (0x08003190); 50 makes a big cat, over 99 it leaves the field
    uint8_t gbaMode = 0;                         // 0x03002990 for the GBA CPU: 0 battle and the GBA Challenge final, 6 GBA Challenge "Cat soccer" (the personality step clears flag bit 6 in mode 6)
    int gbaRank(int p) const {                   // 0x03002c12: -1 while every score is 0; Team Battle ranks the two teams
        if (teamMode) return score.team[0] + score.team[1] == 0 ? -1 : score.team[p & 1] < score.team[(p & 1) ^ 1] ? 1 : 0;
        for (int s : score.player) if (s > 0) return rank_[p];
        return -1;
    }
    int gbaScore(int p) const { return teamMode ? score.team[p & 1] : score.player[p]; }
    bool blindfolded(int p) const { return activeEventKind() == GbaBlindfold && gbaRank(p) == 0; }   // 0x08007718: this player's view loses its mice and cats
    bool nightTime() const { return activeEventKind() == GbaNight; }
    bool debug = false;
    int cursorLock = 0;                          // frames cursors stay locked (Cat Attack)
    std::vector<int> lastRoll;
    // Optional observer for whole-battle differential replays, before any forced outcome.
    std::function<void(int, int, int, unsigned, int, float, int)> traceSelector;
    int holeLag = 31;   // a mouse that falls into a hole leaves the generator counter about 30 ticks after the event (measured: Mouse Mania stage 5, f1738 -> f1768)
    bool cpuClock = true;   // the original's shared clock goes up once per pass, after the tasks (Dreamcast main loop 0x8c018460, TI_AdvanceGlobalTimer in every HD game screen); false: the emulated recordings, where it stands still
    void passClock() { if (cpuClock) ++cpuEnv.globalTime; }
    void preRollCpu(int n) {   // Challenge: the computer-think tasks exist from the first frame of the stage and run through the intro (arrows are refused while the cursors are locked)
        const int lock = cursorLock; cursorLock = 1 << 30;
        for (int i = 0; i < n; i++) { runCpu(); passClock(); }
        cursorLock = lock; cpuPuts.clear();
    }
    void startCatFever() { spawnCatFever(); }   // Challenge type 4 set-up: GE_SetCatFever at the start (four cats at the generator cells)
    bool pairLag = false; bool inCpu_ = false; bool arrowLatency = true; std::vector<std::pair<int,int>> pendRefresh_;   // verification: the arrow task registers its collision flag one tick after the placement call (Challenge)
    bool decFromFree = false;   // the generator counters drop when the mouse task is destroyed (one tick after the collision event), not at the event
    bool decDump = false; int forceOutcome = -1; int decLag = 2;   // verification: ticks between a mouse's collision event and the generator counter change
    // The generator to go on with instead of a fresh one from the seed: the originals seed once (Dreamcast on the Title, mobile at launch) and run one stream through every match and round.
    std::optional<Rng> stream;
    void start(const Stage& st, uint32_t seed) {
        for (float& q : puku) q = 1.0f;
        sim.battle = true; sim.dreamcastMouseHop = dreamcastRng; sim.trace = debug; sim.load(st);
        std::vector<GenCell> cells; for (auto& g : sim.gens) cells.push_back({g.x, g.y, g.dir});
        for (auto& r : slot_) for (int& v : r) v = -1; for (int& v : ring_) v = 0;
        if (gbaField) {   // 0x08001E2C: mouse 0x03000134 / cat 0x03000136 in 1/256 px a frame, 16 px a cell; type 3 mice take the cat speed (0x08002CA8)
            static const int kSpeed[5][2] = {{205, 137}, {250, 167}, {303, 202}, {434, 290}, {1025, 685}};
            const int* sp = kSpeed[gbaSpeed < 0 ? 0 : gbaSpeed > 4 ? 4 : gbaSpeed];
            baseScale = sp[1] * 15.0f / 4096.0f; mouseFactor = (float)sp[0] / (float)sp[1]; sim.gbaCells = true; generatorParams.capMice = 64;
        }
        gen = std::make_unique<Generator>(cells, seed, generatorParams);
        if (gbaField) gen->spawnLag = 0;   // the GBA counts a mouse at its spawn (0x08002878), not a frame later
        if (dreamcastRng) gen->rng().seedDreamcast(seed);
        if (stream) gen->rng() = *stream;
        bindHooks();
        // RL_StartRoulette4Manager consumes the first 128 draws, before gameplay.
        if (rouletteManager) roulette.reset(new Roulette(gen->rng()));
        else roulette.reset(new Roulette());
        spawned_ = 0; lastRoll.clear();
        frame = 0; over = false; event = -1; eventLeft = 0; charaSpeed = 1.0f; applySpeed();
        clock = 0; score = Scoreboard(); for (int& r : rank_) r = 0; roll_ = Roll(); evs_.clear(); lastRoller_ = 0; pendingRoll_ = -1; gbaLast_ = -1; gbaMouse_ = gbaCat_ = 1.0f; cpuPuts.clear(); cpuLcg.state = (uint32_t)cpuEnv.globalTime;
        cpuEnv.gameType = teamMode ? 1 : 0;   // Team Battle's computers turn between the two rockets of the other side
        for (int p = 0; p < 4; p++) { cpuEnv.rocketX[p] = sim.rocketPos[p][0]; cpuEnv.rocketY[p] = sim.rocketPos[p][1]; }
        { int nb = 4; for (int p = 0; p < 4; p++) if (cpuLevel[p] >= 0) nb++; sim.occupyBase(nb); }   // manager tasks (arrows, roulette monitor, rockets, generator) + one task per CPU
        for (int p = 0; p < 4; p++) if (cpuLevel[p] >= 0) cpu[p].start(cpuEnv, p, cpuLevel[p]);
        if (gbaCpu) gbaStart(seed);
    }
    // Player arrow placement (Android FUN_0002859c, local path): own arrow on the cell -> only the direction changes; any other object bit
    // (0xF00: rocket, hole, arrow of another player) refuses; otherwise the slot at the player's ring index is freed and reused (3 slots, TTL 600).
    bool placeArrow(int player, int x, int y, int dir) {
        if (cursorLock > 0 || over) { if (sfx && player == localPlayer) sfx(0x13); return false; }
        uint32_t f = sim.coll[y][x];
        if ((f & kArrow) && !rotateOwn) { if (sfx && player == localPlayer) sfx(0x13); return false; }   // flag byte at Android 0x285db is 0 in the emulated battle setup: any arrow cell is refused (unverified for real play)
        if (f & kArrow) {
            for (int k = 0; k < kArrowSlots; k++) { int i = slot_[player][k]; if (i >= 0 && sim.arrows[i].live && sim.arrows[i].x == x && sim.arrows[i].y == y) { sim.arrows[i].dir = dir; sim.refreshCell(x, y); if (sfx && player == localPlayer) sfx(1); return true; } }
            if (sfx && player == localPlayer) sfx(0x13);
            return false;
        }
        if (f & (kRocket | kHole | kGenerator)) { if (sfx && player == localPlayer) sfx(0x13); return false; }
        int k = ring_[player]; int old = slot_[player][k];
        bool replaced = false;
        if (old >= 0 && sim.arrows[old].live) { replaced = true; sim.arrows[old].live = false; if (heatArrowLag && !inCpu_) lateNext_.push_back({sim.arrows[old].x, sim.arrows[old].y}); else sim.refreshCell(sim.arrows[old].x, sim.arrows[old].y); }
        sim.arrows.push_back({x, y, dir, 0, true, player, kArrowTtl}); if (arrowLatency && !inCpu_) { if (replaced && heatArrowLag) pendRefresh2_.push_back({x, y}); else pendRefresh_.push_back({x, y}); } else sim.refreshCell(x, y);   // placements by the player (before the frame) register a tick later; the CPU task places inside the task pass and registers at once (cpu_test 10/10)
        if (debug) printf("PUT f%d p%d cell %d,%d ring %d replaced %s %d,%d\n", frame, player, x, y, k, replaced ? "yes" : "no", replaced ? sim.arrows[old].x : -1, replaced ? sim.arrows[old].y : -1);
        slot_[player][k] = (int)sim.arrows.size() - 1; ring_[player] = (k + 1) % kArrowSlots;
        if (sfx && player == localPlayer && !(gbaSfx && gbaSfx(0))) sfx(1);   // the ROM places arrows without a sound
        return true;
    }
    bool lossSigns = true;   // "Ouch!!" and the mice lost: 4P, Team Battle, Challenge types 3 and 5 (0x8c011494), not Challenge's cat soccer
    void catLoss(int p, float x, float z, int before) {
        if (lossSigns) sim.signs.push_back(FieldSign::words(FieldSign::Crush, x, z, before - shownScore(p)));
    }
    int shownScore(int p) const { return teamMode ? score.team[p & 1] : score.player[p & 3]; }
    void tick() {
        sim.tickSigns();
        if (over) return;
        struct Pass { BattleGame& g; ~Pass() { g.passClock(); } } pass{*this};   // also on a pass the roulette holds
        frame++;
        for (float& pulse : puku) pulse = std::max(1.0f, pulse - rocketPulseDecay);
        const uint32_t mask = freezeOnRoll ? taskMask() : 0;
        const bool m1 = mask == 0x1f, m2 = mask == 0x13;   // RL status 1 mask 0x1f; status 2 mask 0x13
        if (!(freezeOnRoll && (m1 || m2)) && !roll_.active) { clock++; int left = roundFrames - clock;
            const int said = left == 7200 ? 0x4c : left == 3600 ? 0x4d : left == 1800 ? 0x4e : left == 0 ? 0x38 : 0;   // the ROM's announcer (0x08094598): 2 minutes, 1 minute and 30 seconds left, then 5..0
            if (!(said && gbaSfx && gbaSfx(said)) && sfx && left >= 0 && left % 60 == 0 && left / 60 <= 5) sfx(0x13 - left / 60); }   // FourBattleLoop / ChallengeLoop: ChuSECall(0x13 - seconds) as the BCD countdown reaches 5..0 s; frozen while RL status is 1 or 2
        if (freezeOnRoll && m1) { for (auto& h : sim.heat) h = 0; const bool was = roll_.active; thaw_ = false; if (cpuRunsOnFreeze) runCpu(); updateEvent(); if (was && !roll_.active) thaw_ = true; return; }   // while RL_GetRoulette4Status is 1 the task server skips every task whose char ID is in mask 0x1f (mice 1, arrow tasks 4, 8, generator 0x10); the roulette task (ID 0) keeps running; the mask follows the status one frame late
        for (auto& a : sim.arrows) if (a.live && a.ttl > 0 && --a.ttl == 0) { a.live = false; sim.refreshCell(a.x, a.y); }
        if (cursorLock > 0) cursorLock--;
        sim.heatMask.clear(); for (auto& c : lateNow_) sim.refreshCell(c.first, c.second); lateNow_ = lateNext_; lateNext_.clear(); for (auto& c : pendRefresh_) { sim.refreshCell(c.first, c.second); if (heatArrowLag) sim.heatMask.push_back(c.second * kCols + c.first); }
        pendRefresh_ = pendRefresh2_; pendRefresh2_.clear();   // an arrow that replaces one of the player's ring registers a tick later still (Challenge stage 24)
        applyMiceDec();
        countGba();
        if (genFirst && !m2) { gen->frame(frame); spawnPending(true); }
        if (pendingRoll_ >= 0) { int pr = pendingRoll_; pendingRoll_ = -1; startRoulette(pr, pendingRollSlot_); }   // the roll runs in the rolling mouse's destroy step, after the generator task (created first) of the same frame

        earlyChance_ = -1.0f;
        if (freezeOnRoll) for (const Ev& e : evs_) if (e.kind == 0 && e.state == 1 && e.count + 1 < e.limit && (e.count + 1) % 16 == 0) earlyChance_ = gen->rng().next();   // ChallengeLoop: the Cat Mania task (created before its four cats) draws before the cat tasks' respawn draws
        if (cpuFirst) runCpu();
        prepareSpeedChange();
        sim.events.clear(); if (!m2) sim.tick(); else for (auto& e : sim.ents) e.reg = false;
        for (const Event& e : sim.events) handle(e);
        gbaCatsEat();
        if (pairLag && eatenTick_ >= 2) { pendMice_ -= eatenNormal_; extraMice_ += eatenNormal_; }   // hypothesis: a same-frame pair of eaten mice leaves the counter one tick later
        eatenTick_ = eatenNormal_ = 0;
        if (decFromFree) for (int t : sim.freedMice) decMice(t, 4);
        sim.freedMice.clear();
        if (!cpuFirst) runCpu();
        updateEvent();                                                     // roulette/event tasks run after the mouse and cat tasks
        sim.buildHeat();                                                   // SmpColAnalyze: heat map seen by the CPU players next frame
        stealMice();
        if (!genFirst && !m2) { gen->frame(frame); spawnPending(false); }                                                 // entities spawned this frame first move next frame (measured against the original)
        if (clock >= roundFrames) { over = true; gen->flags = 0xF; }
    }
    void startEventForTest(int kind, int player) { lastRoller_ = player; startEvent(kind); }
    void gbaSyncForTest() { gbaSync(); }   // tests: fill gbaEnv from the simulation without stepping
private:
    size_t spawned_ = 0; int slot_[4][3] = {{-1,-1,-1},{-1,-1,-1},{-1,-1,-1},{-1,-1,-1}}; int ring_[4] = {0,0,0,0};
    
    float mouseSpeed(float scale) const { return (mouseFactor * scale) * baseScale; }  // GA_GetMouseSpeed
    float gbaMouse_ = 1.0f, gbaCat_ = 1.0f;      // speed factors of the golden Mouse Mania
    void applySpeed() { sim.catSpeed = baseScale * charaSpeed * gbaCat_; sim.mouseSpeed = mouseSpeed(charaSpeed) * gbaMouse_; }
    void countGba() {
        if (gen->gbaMode == Generator::GbaOff) return;
        gen->gbaGolden = gen->gbaGolden3 = gen->gbaKittens = 0;
        for (const Entity& e : sim.ents) if (e.mouse && e.alive && !e.done) {
            if (e.type == 1) gen->gbaGolden++; else if (e.type == MouseGolden3) gen->gbaGolden3++; else if (e.type == MouseKitten) gen->gbaKittens++;
        }
    }
    void stealMice() {                           // 0x08002474, once per rocket and frame during Stealing Mania
        if (activeEventKind() != GbaStealing || evs_.back().state != 1) return;
        for (int p = 0; p < 4; p++) {
            const int rank = gbaRank(p);
            if (gbaScore(p) <= 0 || gen->mice >= gbaroulette::kCap || rank < 0) continue;
            if (gen->draw15() > gbaroulette::kSteal[rank & 3]) continue;
            const int x = sim.rocketPos[p][0], y = sim.rocketPos[p][1]; const uint32_t walls = sim.fieldCollision(x, y);
            int d = gen->draw15() & 3, tries = 0;
            while (tries < 4 && (walls & kWallOfDir[d])) { d = (d + 1) & 3; tries++; }
            if (tries == 4) continue;
            sim.spawn(true, 0, x, y, d, true); Entity& m = sim.ents.back(); m.height = m.previousHeight = m.verticalVelocity = 0.0f;
            if (d == East || d == West) m.x += d == East ? 2.0f : -2.0f; else m.z += d == South ? 2.0f : -2.0f;   // past the arrival distance, so that it does not enter the rocket it leaves
            gen->mice++; score.add(p, -1); updateRanks();
        }
    }
    void spawnPending(bool fresh) { for (size_t i = spawned_; i < gen->spawns.size(); i++) { const Spawn& s = gen->spawns[i]; sim.spawn(!s.cat, s.mouseType, s.x, s.y, s.dir, fresh); } spawned_ = gen->spawns.size(); }
    void bindHooks() {
        sim.rnd = [this]() { return gen->rng().next(); };
        cpuEnv.sim = &sim;
        cpuEnv.rank = [this](int p) { return rankOf(p); };
        cpuEnv.cursorFree = [this](int) { return cursorLock <= 0; };
        cpuEnv.putArrow = [this](int pl, int x, int y, int d) { cpuPuts.push_back({frame, pl, x, y, d}); placeArrow(pl, x, y, d); };
    }
    void gbaStart(uint32_t seed) {
        gba::Env& e = gbaEnv; e = gba::Env(); e.lcg = seed * 2654435761u + 1u; e.mode = gbaMode;
        for (int p = 0; p < 4; p++) gbaSeat(p);
        for (int p = 0; p < 4; p++) if (cpuLevel[p] >= 0) gba::initCpu(e, p);
    }
    void gbaSeat(int p) {
        gba::Env& e = gbaEnv; { e.ptype[3 * p] = cpuLevel[p] >= 0 ? gbaType[p] : 0; int cx = cpuLevel[p] >= 0 ? sim.rocketPos[p][0] : humanCell[p][0], cy = cpuLevel[p] >= 0 ? sim.rocketPos[p][1] : humanCell[p][1];
            e.spx[p] = (uint8_t)(cx * 16 + 8); e.spy[p] = (uint8_t)(cy * 16 + 8); e.h8[p] = (uint16_t)(2 * cx + 2); e.hc[p] = (uint16_t)(2 * cy + 2); e.curx[p] = (uint8_t)e.h8[p]; e.cury[p] = (uint8_t)e.hc[p]; }
    }
    void gbaSync() {   // fill the ROM's lattice, score/arrow tables and object lists from the simulation
        // the lattice as the ROM builds it at the battle start (0x08000EC0-0x080012A0; diffed against the harness, board 11): walls N/S 0x10 and W/E 0x11,
        // cells = the board's low byte (rocket 0x20 | owner, generator 0x10 | ROM direction, hole 0x80), posts = which of the four wall slots around them
        // are set (1 east, 2 south, 4 west, 8 north), border column 0 = 0xFD, column 26 = 0xFF, row 0 = 0xFC, row 20 = 0xFE; arrows are 0x60 | direction | player (0x08004FE4)
        gba::Env& e = gbaEnv; memset(e.field, 0, sizeof e.field); static const int dirCode[4] = {4, 8, 12, 0};
        auto put = [&](int xp, int yp, int v) { e.field[xp + 27 * yp + 1] = (uint8_t)v; };
        auto at = [&](int xp, int yp) { return e.field[xp + 27 * yp + 1]; };
        for (int y = 0; y < kRows; y++) for (int x = 0; x < kCols; x++) { uint32_t f = sim.coll[y][x];
            if (f & kWallN) put(2 * x + 2, 2 * y + 1, 0x10); if (f & kWallS) put(2 * x + 2, 2 * y + 3, 0x10); if (f & kWallW) put(2 * x + 1, 2 * y + 2, 0x11); if (f & kWallE) put(2 * x + 3, 2 * y + 2, 0x11);
            if (f & kRocket) put(2 * x + 2, 2 * y + 2, 0x20 | sim.rocketOwner[y][x]); else if (f & kHole) put(2 * x + 2, 2 * y + 2, 0x80); }
        for (const auto& gc : sim.gens) put(2 * gc.x + 2, 2 * gc.y + 2, 0x10 | ((gc.dir + 1) & 3));   // board tiles 5-8 = ROM 0x11, 0x12, 0x13, 0x10 (tools/gba_stages.py GBA_TILE)
        for (int yp = 1; yp <= 19; yp += 2) for (int xp = 1; xp <= 25; xp += 2)
            put(xp, yp, (at(xp + 1, yp) ? 1 : 0) | (at(xp, yp + 1) ? 2 : 0) | (at(xp - 1, yp) ? 4 : 0) | (at(xp, yp - 1) ? 8 : 0));
        for (int yp = 0; yp <= 20; yp++) { put(0, yp, 0xfd); put(26, yp, 0xff); }
        for (int xp = 1; xp <= 25; xp++) { put(xp, 0, 0xfc); put(xp, 20, 0xfe); }
        memset(e.arr, 0, sizeof e.arr);
        for (int p = 0; p < 4; p++) { int sc = gbaScore(p); e.arr[20 * p] = (uint8_t)(sc & 0xff); e.arr[20 * p + 1] = (uint8_t)(sc >> 8); }   // Team Battle: each player's halfword holds the team score (harness)
        int cnt[4] = {0, 0, 0, 0};
        for (const Arrow& a : sim.arrows) if (a.live && a.owner >= 0 && a.owner < 4) { int p = a.owner, k = cnt[p]++; if (k < 3) { e.arr[20 * p + 7 + 4 * k] = (uint8_t)dirCode[a.dir & 3]; e.arr[20 * p + 8 + 4 * k] = (uint8_t)(2 * a.x + 2); e.arr[20 * p + 9 + 4 * k] = (uint8_t)(2 * a.y + 2); } put(2 * a.x + 2, 2 * a.y + 2, 0x60 | dirCode[a.dir & 3] | p); }
        for (int p = 0; p < 4; p++) e.arr[20 * p + 6] = (uint8_t)std::min(cnt[p], 3);
        e.nCats = e.nMice = 0;
        for (const Entity& en : sim.ents) { if (!en.alive || en.done || en.rocketIn) continue; uint16_t px = (uint16_t)(0x28 + (int)(en.x * 16.0f / 15.0f)), py = (uint16_t)(8 + (int)(en.z * 16.0f / 15.0f));   // +0xA = lattice x * 8 + 0x20, +0xE = lattice y * 8 (0x08004130): 16c + 48, 16r + 16 at the cell centre
            if (en.mouse && en.type == MouseKitten) continue;
            if (en.mouse) { if (e.nMice < 128) e.mice[e.nMice++] = {px, py, (uint8_t)(en.type == 1 ? 2 : en.type == 2 ? 1 : en.type)}; } else if (e.nCats < 128) e.cats[e.nCats++] = {px, py, 0}; }   // ROM types: 1 "?" mouse (generator band 3603 / 0x4147, Options "% of ? mice"), 2 golden (golden event 0x08002354), 3 the event's fourth golden mouse
        for (int p = 0; p < 4; p++) { e.curx[p] = (uint8_t)(2 * sim.rocketPos[p][0] + 2); e.cury[p] = (uint8_t)(2 * sim.rocketPos[p][1] + 2); }   // 0x03002C68 holds each player's rocket cell (the lattice builder 0x0800110C; constant over a whole harness battle), not a cursor
    }
    void gbaRun() {
        gba::Env& e = gbaEnv; gbaSync(); gba::frameStep(e); e.nPlaced = 0;
        for (int p = 0; p < 4; p++) if (cpuLevel[p] >= 0) gba::cpuTask(e, p);
        static const int toDir[16] = {3, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0};   // ROM arrow direction code (0 east, 4 south, 8 west, 12 north: the wall classifier returns the direction away from the wall) -> port direction (0 south, 1 west, 2 north, 3 east)
        for (int i = 0; i < e.nPlaced; i++) { const auto& pl = e.placed[i]; int d = toDir[pl.dir & 15]; placeArrow(pl.p, pl.x, pl.y, d); }
    }
    void runCpu() { inCpu_ = true; runCpuBody(); inCpu_ = false; }
    void runCpuBody() { if (gbaCpu) { gbaRun(); return; } if (cpuReverse) { for (int p = 3; p >= 0; p--) if (cpuLevel[p] >= 0) cpu[p].step(cpuEnv, cpuLcg); } else for (int p = 0; p < 4; p++) if (cpuLevel[p] >= 0) cpu[p].step(cpuEnv, cpuLcg); }
    int pendMice_ = 0, pendCnt1_ = 0, pendCnt2_ = 0;   // GE_MouseCountDown runs when the mouse task is destroyed, one tick after the collision event
    void decMice(int type, int kind = 0) { if (decDump && type == 0) { printf("DEC f%d k%d", frame, kind); putchar(10); } if (decLag == 0) { if (type == 0) gen->mice--; if (type == 1) gen->cnt1--; if (type == 2) gen->cnt2--; return; } if (type == 0) pendMice_++; if (type == 1) pendCnt1_++; if (type == 2) pendCnt2_++; }
    int pend3Mice_ = 0, pend3Cnt1_ = 0, pend3Cnt2_ = 0;
    int pend2Mice_ = 0, pend2Cnt1_ = 0, pend2Cnt2_ = 0;
    int eatenTick_ = 0, eatenNormal_ = 0, extraMice_ = 0; std::vector<std::pair<int,int>> holeQueue_;   // (frame the counter drops, mouse type)
    void applyMiceDec() {
        pendMice_ += extraMice_; extraMice_ = 0;
        for (size_t i = 0; i < holeQueue_.size();) { if (holeQueue_[i].first <= frame) { const int t = holeQueue_[i].second; if (t == 0) gen->mice--; if (t == 1) gen->cnt1--; if (t == 2) gen->cnt2--; holeQueue_.erase(holeQueue_.begin() + i); } else i++; }
        if (decLag == 3) { gen->mice -= pend3Mice_; gen->cnt1 -= pend3Cnt1_; gen->cnt2 -= pend3Cnt2_; pend3Mice_ = pend2Mice_; pend3Cnt1_ = pend2Cnt1_; pend3Cnt2_ = pend2Cnt2_; pend2Mice_ = pendMice_; pend2Cnt1_ = pendCnt1_; pend2Cnt2_ = pendCnt2_; pendMice_ = pendCnt1_ = pendCnt2_ = 0; return; }
        if (decLag == 1) { gen->mice -= pendMice_; gen->cnt1 -= pendCnt1_; gen->cnt2 -= pendCnt2_; pendMice_ = pendCnt1_ = pendCnt2_ = 0; return; } gen->mice -= pend2Mice_; gen->cnt1 -= pend2Cnt1_; gen->cnt2 -= pend2Cnt2_; pend2Mice_ = pendMice_; pend2Cnt1_ = pendCnt1_; pend2Cnt2_ = pendCnt2_; pendMice_ = pendCnt1_ = pendCnt2_ = 0; }
    void gbaCatsEat() {                          // 0x0800317e: once per frame per cat that ate; +1, or +50 for a roulette mouse
        for (Entity& c : sim.ents) { if (c.mouse) continue; const uint8_t ate = c.gbaAte; c.gbaAte = 0;
            if (!(ate & 0x80) || !gbaCatGrowth || c.rocketIn || c.done) continue;
            const int before = c.gbaEaten; c.gbaEaten = (ate & 0x40) ? before + 50 : before + 1;
            if (c.gbaEaten >= 50 && before < 50) { if (gbaSfx) gbaSfx(0x2a); continue; }                   // grows (SE 0x2a; the GBA draws it from the big-cat tables)
            if (c.gbaEaten > 99) { c.rocketIn = true; c.rocketCounter = c.catWalkScale < 0.0f ? 1.0f : c.catWalkScale; if (gbaSfx) gbaSfx(0x2b); }   // 0x08004698: leaves like a cat entering a rocket, no score change, and respawns
        }
    }
    void handle(const Event& e) {
        if (debug) printf("f%d event kind %d player %d type %d\n", frame, (int)e.kind, e.player, e.type);
        switch (e.kind) {
        case Event::MouseRocket: {
            if (e.type == MouseKitten) { score.add(e.player, -1); updateRanks(); if (!(gbaSfx && gbaSfx(0x26)) && sfx) sfx(7); break; }   // 0x080036ba: one point, never below 0
            if (vibrate && e.type != 0) vibrate(e.player, 2);   // a normal mouse (type 0) does not buzz
            { float& q = puku[e.player & 3]; q += 0.2f; if (q > 1.5f) q = 1.5f; }
            static const int value[4] = {1, 50, 1, 50};
            score.add(e.player, value[e.type]); updateRanks(); static const int gbaSaved[4] = {0x25, 0x28, 0x29, 0x28}; if (!(gbaSfx && gbaSfx(gbaSaved[e.type])) && sfx) sfx(6);   // the ROM's list by mouse type: 0x08087bf8
            if (value[e.type] == 50) sim.signs.push_back(FieldSign::words(FieldSign::Nice, e.x, e.z, 0, -1));   // the finalizer makes it on the next pass
            if (!decFromFree) decMice(e.type, 1);
            if (e.type == 2) { if (rouletteEnabled) { pendingRoll_ = e.player; pendingRollSlot_ = e.slot; } }     // RL_RollRoulette4 runs when the mouse task is destroyed: one frame later
            break; }
        case Event::PuzzleRocket: case Event::PuzzleRocketCue: break;   // puzzle-only arrival; PuzzleAudioRequests owns cue 6 on the next-pass finalizer
        case Event::MouseGone:   // MO_MouseJimeExe deletes the task directly (0x3db0c) when it is more than 180 from the field centre: the counter drops in the same frame
            if (e.type == 0) gen->mice--; if (e.type == 1) gen->cnt1--; if (e.type == 2) gen->cnt2--; break;
        case Event::MouseEaten: case Event::MouseHole:
            if (e.kind == Event::MouseHole && holeLag > 0) holeQueue_.push_back({frame + holeLag, e.type}); else if (!decFromFree) decMice(e.type, e.kind == Event::MouseEaten ? 2 : 3); if (e.kind == Event::MouseEaten) { eatenTick_++; if (e.type == 0) eatenNormal_++; } break;
        case Event::CatRocket:
            if (e.player >= 0) { const int h = cpuLevel[e.player & 3] < 0 ? handicap[e.player & 3] : 0, before = shownScore(e.player); if (gbaCatHit) score.gbaCatHit(e.player, e.eaten >= 50, h); else score.catHasCome(e.player, h); catLoss(e.player, e.x, e.z, before); updateRanks(); if (!(gbaSfx && gbaSfx(e.eaten >= 50 ? 0x2b : 0x24)) && sfx) sfx(7); if (vibrate) vibrate(e.player, 4); }            // a cat in a rocket respawns at a generator: it stays 'out'
            // (hole: no score change; the cat respawns at a generator too, so it stays 'out')
            break;                                   // GE_CatIsLost
        }
    }
    int rank_[4] = {0, 0, 0, 0};                 // score array [4..7]: written only when a score changes (FUN_0003d168): dense ranking, ties share a rank
    void updateRanks() { for (int p = 0; p < 4; p++) { int r = 0; for (int q = 0; q < 4; q++) if (score.player[q] > score.player[p]) { bool counted = false; for (int k = 0; k < q; k++) if (score.player[k] == score.player[q]) counted = true; if (!counted) r++; } rank_[p] = r; } }

    // --- Roulette (Android FUN_0003c3b8 RL_RollRoulette4 / FUN_0003c56c / event tasks), measured with tools/oracle/rl_probe.py ---
    // A type-2 mouse entering a rocket rolls only if no roulette task is running; the outcome is selected with the rank of the player who rolled LAST time
    // (initially player 0; the original stores the new player after selecting). The event starts 121 frames after the roll (1 + 30 fly-in + 90).
    struct Roll { bool active = false; int elapsed = 0, outcome = 0, slot = -1; } roll_;
    struct PCat { int x, y, dir; }; std::vector<PCat> pendingCats_;
    int lastRoller_ = 0, pendingRoll_ = -1;
    struct Ev { int kind, state, count, limit; int rollerPlayer; int slot; int ord = 0; };   // ord: number of entities created before the event task (its place in the task list)
    std::vector<Ev> evs_;
    static bool stealFreeze(const Ev& e) { return e.kind == GbaStealing && e.count >= 300 && e.count < 360; }   // halfway through, Stealing Mania moves the rockets like Everybody Move (0x080077b2)
    int gbaLast_ = -1;
    uint32_t taskMask() const {
        bool freezeEvent = false, placeArrowsAgain = false;
        for (const Ev& e : evs_) {
            if (e.kind == 5 || e.kind == 6 || stealFreeze(e)) freezeEvent = true;
            if (e.kind == 4) placeArrowsAgain = true;
        }
        return battleTaskMaskForRoulette(roll_.active, thaw_, freezeEvent,
                                         placeArrowsAgain);
    }
    void startRoulette(int p, int rollSlot = -1) {
        if (roll_.active) return;
        cancelEvents(rollSlot);   // a new roll deletes the running event task (measured: GA_SetCharaSpeed(1.0) at the roll frame in the original)
        int rem = std::max(0, (roundFrames - clock) / 60);
        unsigned bcd = (unsigned)(((rem / 60) << 8) | (((rem % 60) / 10) << 4) | (rem % 10));   // minutes:seconds in BCD (TI_GetBCDTime layout still to be confirmed)
        const int rank = rankOf(lastRoller_);
        const unsigned time = fixedBcd >= 0 ? (unsigned)fixedBcd : (bcd << 8);
        const int gt = fixedGameTime >= 0 ? fixedGameTime : frame + gtOff;
        int out = roulette->roll(rank, time, gt, -1);
        if (traceSelector) traceSelector(frame, lastRoller_, rank, time, gt, roulette->threshold(gt), out);
        if (gbaRoulette) {                        // 0x08007c0c: the rank is the rolling player's own; the same position never comes twice in a row
            int k; do k = gbaroulette::position(rem, gbaRank(p), gen->draw15()); while (k == gbaLast_);
            gbaLast_ = k; out = gbaroulette::kOutcome[k];
        }
        if (forceOutcome >= 0) out = forceOutcome; if (out < 8) roulette->record(out);   // forceOutcome: verification only (the original's selector replaced by a constant)
        if (debug) printf("ROLL f%d player %d outcome %d\n", frame, p, out);
        lastRoller_ = p; sim.releaseSlot(roll_.slot); roll_.slot = sim.allocSlot(-2); roll_.active = true; roll_.elapsed = -1; roll_.outcome = out; lastRoll.push_back(out);
    }
    float feverDuration() const { return 600.0f; }
    void startEvent(int out) {                                            // dispatch: the event task is created; its first exec (state 0) is next frame
        int lim = 0;
        switch (out) { case 0: lim = catManiaLimit; break;   /* Cat Mania: 600 frames in ChallengeLoop (measured: first mouse spawn 604 frames after the wheel); the whole-battle harness showed 1200 */ case 1: lim = 599; break; case 2: case 3: lim = 479; break; case 4: lim = 179; break;
                       case 5: case 6: lim = 59; break;
                       case GbaGoldenMice: case GbaStealing: case GbaBlindfold: case GbaKittens: case GbaNight: lim = gbaroulette::kEventFrames - 1; break; default: lim = 239; }   // RL_Eve_Hikkoshi and RL_Eve_NekoPresent end when their counter exceeds 0x3b; RL_Eve_Hitorijime when it exceeds 0xef
        int es = sim.allocSlot(-2);                                       // the event task is created first, then the roulette task deletes itself (0x3c6e0..0x3c6f2)
        sim.releaseSlot(roll_.slot); roll_.slot = -1;
        evs_.push_back({out, 0, 0, lim, lastRoller_, es, (int)sim.ents.size()}); event = out;
    }
    bool nekoCheck(int roller, int p) const { return roller != p && (!teamMode || ((roller ^ p) & 1)); }   // RL_ENP_CheckNekoire (iOS 0x1d02c) = FUN_0003c9cc (Android)
    // RO_ShuffleRockets (iOS 0x158a0, Android 0x3b490), local battle path: a permutation chosen by the game time (TI_GetGameTime = frame count): free-for-all table[(t & 0x3f) mod 9], team table[(t & 0xf) mod 5];
    // rocket i moves to the cell of old rocket perm[i] (FI_ChangeFieldCollisionID(cell, i)) and the position table is permuted the same way. The net-battle path (global mode 0x10, owner list ranking) is not ported.
    void shuffleRockets() {
        static const uint8_t ffa[9][4] = {{1,0,3,2},{3,0,1,2},{2,0,3,1},{1,3,0,2},{2,3,0,1},{3,2,0,1},{1,2,3,0},{2,3,1,0},{3,2,1,0}};
        static const uint8_t team[5][4] = {{1,0,3,2},{2,0,3,1},{1,3,0,2},{3,2,0,1},{2,3,1,0}};
        int gt = fixedGameTime >= 0 ? fixedGameTime : frame + gtOff;
        const uint8_t* perm = teamMode && !ffaShuffle ? team[(gt & 0xf) % 5] : ffa[(gt & 0x3f) % 9];
        int old[4][2]; for (int i = 0; i < 4; i++) { old[i][0] = sim.rocketPos[i][0]; old[i][1] = sim.rocketPos[i][1]; }
        sim.flight.age = 0;
        for (int i = 0; i < 4; i++) {
            sim.flight.x[i] = sim.flightFrom[i][0] = (old[i][0] + 0.5f) * kCell; sim.flight.z[i] = sim.flightFrom[i][1] = (old[i][1] + 0.5f) * kCell;
            sim.flight.toX[i] = (old[perm[i]][0] + 0.5f) * kCell; sim.flight.toZ[i] = (old[perm[i]][1] + 0.5f) * kCell;
        }
        for (int i = 0; i < 4; i++) { int x = old[perm[i]][0], y = old[perm[i]][1]; sim.rocketOwner[y][x] = (uint8_t)i; sim.rocketPos[i][0] = x; sim.rocketPos[i][1] = y; cpuEnv.rocketX[i] = x; cpuEnv.rocketY[i] = y; }
    }
    // Event tasks that call GA_SetCharaSpeed run inside the task pass at their pool slot: announce this frame's change to the simulation so entities with a later slot already use the new speed.
    void prepareSpeedChange() {
        for (const Ev& e : evs_) {
            float v = -1.0f;
            if (e.state == 0) v = -1.0f;   // the start (state 0) takes effect from the next frame (measured)
            else if (e.count + 1 > e.limit && e.kind != 0 && e.kind != 1 && e.kind != 4 && e.kind != 7) v = 1.0f;
            if (e.kind == 7 && e.state == 1 && e.count + 1 > e.limit) sim.monoEnd = e.ord;
            if (v >= 0.0f && e.slot >= 0) { sim.spdSlot = e.ord; sim.spdMouse = mouseSpeed(v); sim.spdCat = baseScale * v; }
        }
    }
    // The destructors of the event tasks (RL_Eve_*Dest): run when the task ends and also when a new roll deletes the running event (RL_RollRoulette4 deletes the task stored in its global).
    void eventDest(int kind) {
        switch (kind) {
        case 0: removeGroup(2, true); gen->flags = 0; gen->catOut = false; break;
        case 1: gen->flags = 0; gen->params().pSpawn = 0.0125f; gen->catOut = false; break;
        case 2: charaSpeed = 1.0f; gen->flags = 0; break;
        case 3: charaSpeed = 1.0f; break;
        case 4: gen->flags = 0; break;
        case 5: case 6: gen->flags = 0; cursorLock = 0; charaSpeed = 1.0f; break;
        case GbaGoldenMice: removeGroup(1); gen->gbaMode = Generator::GbaOff; gbaMouse_ = gbaCat_ = 1.0f; break;
        case GbaStealing: gen->gbaMode = Generator::GbaOff; cursorLock = 0; charaSpeed = 1.0f; break;
        case GbaBlindfold: case GbaNight: break;
        case GbaKittens: removeGroup(3); gen->gbaMode = Generator::GbaOff; gen->catOut = false; break;
        default: gen->flags = 0; gen->params().pSpawn = 0.0125f; sim.monopoly = -1; break;   // RL_Eve_HitorijimeDest: prohibit 0, GE_CancelChu2Fever, MO_StopHitorijime
        }
    }
    int pendingRollSlot_ = -1;
    void cancelEvents(int atSlot) {   // the roll runs in the RideOn task of the mouse that entered the rocket: the speed restore applies from that task's pool slot on
        if (evs_.empty()) return;
        float before = charaSpeed;
        int atOrd = -1; if (atSlot >= 0) for (int k = (int)sim.ents.size() - 1; k >= 0; k--) if (sim.ents[k].slot == atSlot) { atOrd = k + 1; break; }   // the rolling mouse's place in the task list
        for (const Ev& e : evs_) { const int keep = sim.monopoly; eventDest(e.kind); sim.releaseSlot(e.slot); if (e.kind == 7 && atOrd >= 0 && keep >= 0) { sim.monopoly = keep; sim.monoEnd = atOrd; } }   // the Monopoly global is cleared from the rolling mouse's task on
        evs_.clear(); event = -1;
        if (charaSpeed != before) { sim.spdSlot = atOrd; sim.spdMouse = mouseSpeed(charaSpeed); sim.spdCat = baseScale * charaSpeed; if (atOrd < 0) applySpeed(); }
        else applySpeed();
    }
    void stepRoulette() {
        for (size_t i = 0; i < evs_.size();) {
            Ev& e = evs_[i]; bool done = false;
            if (e.state == 0) {
                e.state = 1;
                switch (e.kind) {
                case 0: removeGroup(3); gen->flags = 0xF; spawnCatFever(); break;                                   // Cat Mania: prohibit all, one cat per generator slot x4
                case 1: removeGroup(2); gen->flags = 0xC; gen->params().pSpawn = 0.125f; break;                    // Mouse Mania (GE_SetChu2Fever)
                case 2: charaSpeed = 2.0f; gen->flags = 4; break;                                   // Speed Up
                case 3: charaSpeed = 0.3f; break;                                                   // Speed Down
                case 4: if (sfx) sfx(0xd); for (auto& a : sim.arrows) if (a.live) { a.live = false; sim.refreshCell(a.x, a.y); } gen->flags = 0xF; break;   // Place Arrows Again
                case 5: gen->flags = 0xF; cursorLock = 1 << 30; charaSpeed = 0.0f; shuffleRockets(); if (sfx) sfx(0xc); break;   // Everybody Move: RL_Eve_Hikkoshi: ChuSECall(0xc), prohibit 0xF, RO_ShuffleRockets, cursor lock, speed 0
                case 6: gen->flags = 0xF; cursorLock = 1 << 30; charaSpeed = 0.0f; if (gbaSfx) gbaSfx(0x32);            // Cat Attack: a cat flies from the middle of the board to every opponent's rocket
                    for (int p = 0; p < 4; p++) if (nekoCheck(e.rollerPlayer, p)) sim.signs.push_back(FieldSign::flyingCat((sim.rocketPos[p][0] + 0.5f) * kCell, (sim.rocketPos[p][1] + 0.5f) * kCell));
                    break;
                case GbaGoldenMice: removeGroup(3); gen->startGba(Generator::GbaGolden);
                    gbaMouse_ = gbaroulette::kGoldenMouse / gbaroulette::kMouseSpeed; gbaCat_ = gbaroulette::kGoldenCat / gbaroulette::kCatSpeed; break;
                case GbaStealing: removeGroup(3); gen->startGba(Generator::GbaNone); break;
                case GbaBlindfold: case GbaNight: break;                                            // only the picture changes
                case GbaKittens: removeGroup(3); gen->startGba(Generator::GbaKitten); break;
                default: gen->flags = 4; gen->params().pSpawn = 0.125f; sim.monopoly = e.rollerPlayer; break;   // Mouse Monopoly (RL_Eve_Hitorijime): MO_StartHitorijime(roller), prohibit 4, Chu2 fever; mice convert to MO_MouseJimeExe at the end of their next normal step
                }
                applySpeed(); i++; continue;
            }
            e.count++;
            // HD 1.0 RL_Eve_NekoFever rolls once every 16 ticks before expiry.
            if (e.kind == 0 && e.count < e.limit && e.count % 16 == 0) {
                const float chance = earlyChance_ >= 0 ? earlyChance_ : gen->rng().next(); earlyChance_ = -1.0f;
                if (chance < 0.3f && !(gbaSfx && gbaSfx(0)) && sfx) sfx(0x1b);
            }
            if (e.kind == 2 && e.count == 300) gen->flags = 0;
            if (e.kind == GbaStealing && e.count == 300) { cursorLock = 1 << 30; charaSpeed = 0.0f; shuffleRockets(); if (sfx) sfx(0xc); applySpeed(); }
            if (e.kind == GbaStealing && e.count == 360) { cursorLock = 0; charaSpeed = 1.0f; applySpeed(); }
            if (e.kind == 0) done = e.count >= e.limit; else done = e.count > e.limit;
            if (done) {
                if (e.kind == 6) { if (!(gbaSfx && gbaSfx(0)) && sfx) sfx(7); for (int p = 0; p < 4; p++) if (nekoCheck(e.rollerPlayer, p)) {   // the number is read before that rocket's loss
                        const float x = (sim.rocketPos[p][0] + 0.5f) * kCell, z = (sim.rocketPos[p][1] + 0.5f) * kCell;
                        if (lossSigns) sim.signs.push_back(FieldSign::words(FieldSign::Crush, x, z, score.catDemerit(p, teamMode)));
                        sim.signs.push_back({FieldSign::Bomb, x, z});
                        if (!teamMode || p < 2) score.catHasCome(p);
                        if (vibrate) vibrate(p, 4);
                    } updateRanks(); }   // RL_Eve_NekoPresent at counter 0x3c: sound 7, SC_CatHasCome for every opponent's rocket (one per team in Team Battle), then its Dest
                eventDest(e.kind);
                applySpeed(); sim.releaseSlot(e.slot); evs_.erase(evs_.begin() + i); if (evs_.empty()) event = -1; continue;
            }
            i++;
        }
    }
    void removeGroup(int mask, bool unregister = false) {                                          // 0x3db58: delete tasks by group (1 = mice, 2 = cats); mice decrement the generator counters
        for (auto& e : sim.ents) {
            if (!e.alive || e.done) continue;
            if (e.mouse && (mask & 1)) { e.alive = false; sim.releaseSlot(e.slot); if (e.type == 0) gen->mice--; if (e.type == 1) gen->cnt1--; if (e.type == 2) gen->cnt2--; }
            else if (!e.mouse && (mask & 2)) { e.alive = false; sim.releaseSlot(e.slot); }
            if (unregister && !e.alive) e.reg = false;       // measured: tasks deleted by an event's destructor no longer feed the heat map that frame
        }
    }
    void spawnCatFever() {                                                // GE_SetCatFever: four cats, generator slots in rotation
        size_t n = sim.gens.size(); if (n == 0) return;
        size_t idx = 0; for (int k = 0; k < 4; k++) { const auto& g = sim.gens[idx % n]; sim.spawn(false, 0, g.x, g.y, g.dir); gen->spawns.push_back({frame, true, g.x, g.y, g.dir, 0}); spawned_ = gen->spawns.size(); idx++; }   // recorded like the original's spawn log; already spawned here
    }
    void updateEvent() {
        stepRoulette();
        if (!roll_.active) return;
        ++roll_.elapsed;
        // HD 1.0 RL_RouletteExec. The task is registered on elapsed 0 and first executes on 1.
        if (sfx) {
            constexpr int voice[GbaOutcomeCount] = {119, 120, 117, 118, 122, 121, 123, 124, 6, -1, -1, -1, -1};   // special Mouse Mania: no voice in the ROM but its "Special!" bubble (0x08006F45), 30 ticks after the drum stops, with the sound of a 50-point mouse arriving. The last four have no voice clip; the ROM has none either
            if (roll_.elapsed == 1) sfx(10);
            if (roll_.elapsed == 31) sfx(11);
            if (roll_.elapsed == 61 && voice[roll_.outcome] >= 0 && !(roll_.outcome == GbaGoldenMice && gbaSfx && gbaSfx(0x28))) sfx(voice[roll_.outcome]);
        }
        if (roll_.elapsed == 121) {
            roll_.active = false;
            startEvent(roll_.outcome);
        }
    }
};
inline void BattleGame::setCharaSpeed(float v) { charaSpeed = v; applySpeed(); }
} // namespace ccr
