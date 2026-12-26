// ChuChu Rocket! Re-Nyastered - simulation core (puzzle rules).
// Rules reverse-engineered from the original mobile builds; see docs/rules_*.md.
// Units: world units (1 cell = 15.0), one tick = one original logic step (60 Hz). float32 like the original.
#pragma once
#include "angle.hpp"
#include "detmath.hpp"
#include "field_sign.hpp"
#include "mouse_ghost.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include <functional>
#include <cstdio>
#include <cstring>

namespace ccr {

constexpr int kCols = 12, kRows = 9;
constexpr float kCell = 15.0f;
constexpr uint32_t kRocketStepBits = 0xbd088889u;   // -1/30 as stored in the original (Android 0x293c0)
enum Dir : int { South = 0, West = 1, North = 2, East = 3 };   // heading+1 = turn right (clockwise)

// Collision word bits (original FI_GetFieldCollision layout).
constexpr uint32_t kWallS = 0x10000, kWallW = 0x20000, kWallN = 0x40000, kWallE = 0x80000, kWallAny = 0xf0000;
constexpr uint32_t kRocket = 0x100, kHole = 0x400, kArrow = 0x800, kGenerator = 0x200;   // generator cells carry 0x200 | heading (measured)
constexpr uint32_t kWallOfDir[4] = {kWallS, kWallW, kWallN, kWallE};

enum Tile : uint8_t { T_Floor = 0, T_Rocket = 1, T_MouseS = 9, T_CatS = 13, T_Hole = 17 };

struct Stage {
    uint8_t tiles[kCols * kRows];
    uint8_t hw[10 * kCols];     // horizontal wall edge above row r (r=0..9), column c
    uint8_t vw[kRows * 13];     // vertical wall edge left of column c (c=0..12), row r
};

struct Arrow { int x, y, dir, hits; bool live; int owner = 0, ttl = -1; };   // ttl: frames left (battle), -1 = no expiry

struct Entity {
    bool mouse = true, alive = true, done = false, hit = false;   // hit: contact flag set by the collision pass, consumed at the start of the next tick
    float x = 0, z = 0;
    float height = 0.0f, previousHeight = 0.0f, verticalVelocity = 0.0f; // Dreamcast Battle mouse task position +0x18 and velocity +0x30
    bool rocketIn = false; float rocketCounter = 1.0f;   // cat exit animation scale; Battle respawns when it reaches zero
    int catHoleFallTick = -1;
    uint8_t gbaAte = 0; int gbaEaten = 0;   // GBA cat record: byte +3 bits 0x80 (ate this frame) and 0x40 (one was golden: ROM type 2), count +0x19 (0x080031a0)
    bool puzzleRocketEntryPending = false;  // source update installs 0x8c0195d4, which deletes the mouse on the next task pass
    bool catRespawned = false;  // the generator snap happened on this tick
    float catWalkScale = -1.0f;  // negative until the original scaled walking task is selected
    bool fallingInHole() const { return catHoleFallTick >= 0 && (rocketIn || !alive); }
    bool drawsHoleFall() const { return fallingInHole() && rocketCounter > 0.0f; }
    bool drawsRocketEntry() const { return rocketIn && !fallingInHole() && rocketCounter > 0.0f; }
    bool reg = false;
    bool fresh = false;         // spawned before this tick's entity pass: first moves next tick, no contact this tick
    int slot = -1;              // task-pool slot (the collision entry stores the task pointer: a reused slot is read through the new occupant)
              // registered a collision entry this tick (SmpColColliEntry): only these feed the AI heat map
    int type = 0;               // battle mouse type: 0 normal, 1 golden (50 points), 2 roulette
    int heading = 0;            // Dir
    int gx = 0, gy = 0;         // clamped grid cell
    int walkFrame = 0; bool walkFrameHeld = false;   // Dreamcast mouse: dead-end, hole-fall and rocket-entry branches skip the +52 pose write (0x8c019a00/0x8c0199a8/0x8c019986 -> 0x8c019b0c)
    int execs = 0;   // executions of the mouse task so far (the first one is its initialisation and does not read the contact flag; verification switch Sim::firstExecSkipsHit)
    bool jime = false; int angle = 0;   // Mouse Monopoly (MO_MouseJimeExe): the mouse flies toward the roller's rocket; angle = the task's +0x24 heading angle (16-bit circle)
};

// Events produced by Sim (consumed by BattleGame or Puzzle audio routing).
struct Event { enum Kind { MouseRocket, PuzzleRocket, PuzzleRocketCue, CatRocket, MouseEaten, MouseHole, MouseGone } kind; int player; int type; int slot = -1; int eaten = 0; float x = 0, z = 0; };   // slot: pool slot of the task that raised it; x, z: where it happened

struct Result { int mice = 0, saved = 0, killed = 0, cats = 0; bool stuck = false; int ticks = 0; int byCat = 0, byHole = 0, catRocket = 0, broken = 0; };

struct PuzzleAudioRequests {
    int mouseArrivalsThisFrame = 0;
    void beginFrame() { mouseArrivalsThisFrame = 0; }   // FUN_8c018426 resets the 0x8c1af150 request counter once per outer game-loop pass.
    template<class Play> void afterSimulationPass(const std::vector<Event>& events, Play play) {
        for (const Event& event : events) {
            if (event.kind == Event::PuzzleRocketCue && mouseArrivalsThisFrame < 5) {
                ++mouseArrivalsThisFrame;
                play(6);   // mouse entry uses 0x8c0120d4(6) at 0x8c019678; that dispatcher accepts at most five requests per outer pass.
            }
            else if (event.kind == Event::CatRocket) play(7);   // cat entering a rocket: 0x8c01203a(7) at 0x8c011532, reached in every mode once the cat is on a rocket cell and [0x8c1ae8c0] == 1 (1 in Puzzle)
        }
    }
};

class Sim {
public:
    float mouseSpeed = 1.5f, catSpeed = 1.0f;
    std::vector<int> endTicks;                    // tick of every mouse removal (saved, eaten, fell): for comparisons with other versions
    std::vector<int> saveTicks;                   // tick of every save (for differential tests)
    int breakAt = 2;                              // experiment: strikes that destroy an arrow
    bool trace = false; int now = 0;
    int order = 0;                                // experiment: 0 spawn order, 1 cats first, 2 mice first
    int catRot = 0;                               // experiment: rotate cat start headings
    float eatRadius = 7.5f;                       // cat-mouse contact distance (original compares against 5.0 in SmpColAnalyze)     // GA_GetMouseSpeed / GA_GetCatSpeed defaults
    bool gbaCells = false;                        // GBA movement: progress counts 0..0x1000 per cell and is reset to 0 on arrival (the overshoot is dropped), so a cell takes ceil(0x1000 / speed) frames (cat task 0x080031e0, traced in gba_notes.md)
    bool battle = false;                          // battle stage coding: tiles 1..4 rockets (owner = code-1), 5..8 generators
    bool dreamcastMouseHop = false;                // mouse constructor initializes this in Battle/Team Battle mode (0/1)
    int lastKilledMouse = -1, lastCatInRocket = -1;
    struct Gen { int x, y, dir; };
    std::vector<Gen> gens;
    std::vector<Event> events;
    // Task pool model (SmpTsk, 1024 slots): content[s] = entity index, -2 = a non-entity task (zero fields), -1 = never used.
    int content[1024]; bool freeSlot_[1024];
    void resetPool() { for (int i = 0; i < 1024; i++) { content[i] = -1; freeSlot_[i] = true; } }
    int allocSlot(int code) {                              // SmpTskEntry: first free slot (dead entities' slots count as free)
        for (int i = 0; i < 1024; i++) {
            if (freeSlot_[i]) { freeSlot_[i] = false; content[i] = code; return i; }
        }
        return -1;
    }
    void releaseSlot(int s) { if (s >= 0) freeSlot_[s] = true; }
    // Deferred task deletion (original: eaten mouse -> state 0x354f8 runs next tick, creates a 48-tick effect task (if < 12 alive) then deletes the mouse;
    // mouse in rocket -> 0x35488 runs next tick and deletes). Slots matter because collision entries keep task pointers.
    struct PendingFree { int ent, when; bool effect; bool count = true; };   // count: the freed mouse task calls GE_MouseCountDown (not the 180-unit deletion, which counts down when it runs)
    bool retryFull = false, firstExecSkipsHit = false, catRespawnNoContact = true;
    std::vector<int> freedMice;   // types of the mouse tasks destroyed this tick (battle): the generator counters drop
    std::vector<PendingFree> pendingFree;
    std::vector<MouseGhost> effects;
    std::vector<FieldSign> signs;
    // The rockets on their way to their new cells (Everybody Move, Stealing Mania): 0x8c01c140, RO_RocketMoveExec (iPad 0x172d0). Only a picture: the rockets are at their new cells at once.
    struct RocketFlight {
        static constexpr int kTicks = 60;   // the angle grows by 546 a pass and ends the task at 0x8000
        int age = -1;
        float x[4]{}, z[4]{}, toX[4]{}, toZ[4]{};
        bool on() const { return age >= 0; }
        void tick() {
            if (age < 0) return;
            if (++age > kTicks) { age = -1; return; }
            for (int i = 0; i < 4; ++i) { x[i] += (toX[i] - x[i]) * 0.075f; z[i] += (toZ[i] - z[i]) * 0.075f; }
        }
        float height(int i) const { return (i + 1) * 20.0f * std::sin((age * 546) * (6.283185307f / 65536.0f)); }   // Dreamcast only: the mobile games draw it on the floor
    };
    RocketFlight flight;
    float flightFrom[4][2]{};   // the cells they left: the Dreamcast shows the launch base there
    void tickSigns() {
        flight.tick();
        for (size_t i = 0; i < signs.size();) {
            signs[i].tick();
            if (!signs[i].finished()) { ++i; continue; }
            if (signs[i].kind == FieldSign::Nice) { FieldSign f{FieldSign::Flower, signs[i].drawX(), signs[i].drawZ()}; signs[i] = f; ++i; }   // the fireworks start where the words ended
            else signs.erase(signs.begin() + (std::ptrdiff_t)i);
        }
    }
    bool poolModel = false;                                                              // battle mode only
    void scheduleFree(size_t ent, int when, bool effect) {
        if (poolModel || effect) pendingFree.push_back({static_cast<int>(ent), when, effect});
    }
    void tickEffects() {
        // Puzzle's normal mouse callback swaps to 0x8c0195d4 on rocket contact; that finalizer runs and deletes the task on the next pass.
        for (auto& e : ents) if (e.puzzleRocketEntryPending) {
            e.puzzleRocketEntryPending = false;
            e.rocketIn = false;
            e.done = true;
            events.push_back({Event::PuzzleRocketCue, 0, e.type});
        }
        if (!battle) {
            // Puzzle cat rocket/hole callbacks (0x8c011340, installed at 0x8c011552/0x8c0115c0)
            // and mouse hole callback (0x8c01952e) both use the mode's 0.2 factor times 1/30.
            const float fallStep = 0.2f * bitsToFloat(kRocketStepBits);
            for (auto& cat : ents) {
                if (!(cat.drawsHoleFall() || cat.drawsRocketEntry())) continue;
                cat.rocketCounter = std::max(0.0f, cat.rocketCounter + fallStep);
            }
        }
        if (!battle) tickSigns();   // BattleGame runs them itself: they go on while the roulette holds the other tasks
        for (auto& e : effects) e.tick();
        for (size_t i = 0; i < effects.size();) { if (effects[i].age >= 48) { releaseSlot(effects[i].slot); effects.erase(effects.begin() + i); } else i++; }
        for (size_t i = 0; i < pendingFree.size();) {
            PendingFree& p = pendingFree[i];
            if (p.when <= now) {
                if (retryFull && p.effect && effects.size() >= 12) { p.when = now + 1; i++; continue; }   // hypothesis (verification): the eaten mouse task waits while 12 effect tasks are alive
                if (p.effect && effects.size() < 12) {
                    const int slot = poolModel ? allocSlot(-2) : -1;
                    const auto& mouse = ents[p.ent];
                    if (!poolModel || slot >= 0)
                        effects.push_back({slot, ents.size(), mouse.x, mouse.z, mouse.heading << 14});
                }
                if (battle && p.count && ents[p.ent].mouse) freedMice.push_back(ents[p.ent].type);
                releaseSlot(ents[p.ent].slot); pendingFree.erase(pendingFree.begin() + i);
            } else i++;
        }
    }
    void occupyBase(int n) { for (int i = 0; i < n; i++) allocSlot(-2); }
    int16_t heat[kRows * kCols] = {};             // SmpColAnalyze danger/value map used by the CPU players (cat -100 spread, mouse value)
    std::function<float()> rnd;                   // njRandom (battle): cat respawn picks generator floor(n*0.99*r)
    uint8_t rocketOwner[kRows][kCols] = {};
    int rocketPos[4][2] = {};                     // battle: rocket cell of each player (RO_GetRocketFieldGrid)
    int monoEnd = -1;                  // the Mouse Monopoly task ends this frame: entities created at or after this index already read monopoly = -1 (the destructor runs at the task's place in the creation-ordered list)
    int spdSlot = -1; float spdMouse = 0, spdCat = 0;   // pending mid-frame speed change (see tick)
    int monopoly = -1;                 // MO_StartHitorijime(player) / -1: the global read by MO_MouseExe's tail and MO_MouseJimeExe
    std::vector<Entity> ents;
    std::vector<Arrow> arrows;
    uint32_t coll[kRows][kCols];
    int saved = 0, killed = 0, killedByCat = 0, killedByHole = 0, catsInRocket = 0, arrowsBroken = 0;
    bool catLostInHole() const {
        return std::any_of(ents.begin(), ents.end(), [](const Entity& e) { return !e.mouse && e.catHoleFallTick >= 0; });
    }

    void load(const Stage& s) {
        ents.clear(); endTicks.clear(); resetPool(); pendingFree.clear(); effects.clear(); signs.clear(); poolModel = battle; arrows.clear(); gens.clear(); events.clear(); saveTicks.clear(); now = 0; saved = killed = killedByCat = killedByHole = catsInRocket = arrowsBroken = 0;
        lastKilledMouse = lastCatInRocket = -1;
        for (int r = 0; r < kRows; r++)
            for (int c = 0; c < kCols; c++) {
                uint32_t f = 0;
                if (s.hw[r * kCols + c]) f |= kWallN;
                if (s.hw[(r + 1) * kCols + c]) f |= kWallS;
                if (s.vw[r * 13 + c]) f |= kWallW;
                if (s.vw[r * 13 + c + 1]) f |= kWallE;
                uint8_t t = s.tiles[r * kCols + c];
                if (battle) {
                    rocketOwner[r][c] = 0;
                    if (t >= 1 && t <= 4) { f |= kRocket; rocketOwner[r][c] = (uint8_t)(t - 1); rocketPos[t - 1][0] = c; rocketPos[t - 1][1] = r; t = 0; }
                    else if (t >= 5 && t <= 8) { gens.push_back({c, r, t - 5}); t = 0; f |= kGenerator | (uint32_t)(gens.back().dir & 3); }
                }
                if (t == T_Rocket) f |= kRocket;
                if (t == T_Hole) f |= kHole;
                coll[r][c] = f;
                if ((t >= T_MouseS && t < T_MouseS + 4) || (t >= T_CatS && t < T_CatS + 4)) {
                    Entity e; e.mouse = t < T_CatS; e.heading = (t - (e.mouse ? T_MouseS : T_CatS)); if (!e.mouse) e.heading = (e.heading + catRot) & 3;
                    e.gx = c; e.gy = r; e.x = (c + 0.5f) * kCell; e.z = (r + 0.5f) * kCell;
                    if (dreamcastMouseHop && e.mouse) {
                        e.height = e.previousHeight = -10.0f;
                        e.verticalVelocity = 6.0f;
                    }
                    ents.push_back(e);
                }
            }
    }
    void spawn(bool mouse, int type, int gx, int gy, int heading, bool fresh = false) {      // MO_PutMouse / CA_PutCat in battle mode
        Entity e; e.mouse = mouse; e.type = type; e.heading = heading & 3; e.gx = gx; e.gy = gy; e.fresh = fresh;
        e.slot = allocSlot((int)ents.size());
        e.x = (gx + 0.5f) * kCell; e.z = (gy + 0.5f) * kCell;
        if (dreamcastMouseHop && e.mouse && type != 4) {
            e.height = e.previousHeight = -10.0f;
            e.verticalVelocity = 6.0f;
        }
        ents.push_back(e);
    }
    void refreshCell(int x, int y) { refresh(x, y); }
    bool placeArrow(int x, int y, int dir) {
        if (coll[y][x] & (kRocket | kHole)) return false;
        for (auto& a : arrows) if (a.live && a.x == x && a.y == y) { a.dir = dir; refresh(x, y); return true; }
        arrows.push_back({x, y, dir, 0, true}); refresh(x, y); return true;
    }
    void removeArrow(int x, int y) {                  // puzzle "tap the same arrow again" removal
        for (auto& a : arrows) if (a.live && a.x == x && a.y == y) a.live = false;
        refresh(x, y);
    }
    void tick() {
        now++;
        for (auto& e : ents) e.reg = false;
        tickEffects();
        if (firstExecSkipsHit) for (auto& m : ents) if (m.mouse && m.alive && !m.done && !m.fresh) m.execs++;
        for (auto& m : ents) if (m.mouse && m.alive && !m.done && m.hit && (!firstExecSkipsHit || m.execs >= 2)) {      // mouse tick: if (flags & 1) -> eaten state, no movement
            m.alive = false; m.hit = false; killed++; killedByCat++; endTicks.push_back(now); scheduleFree(&m - ents.data(), now + 1, true);
            if (!battle) lastKilledMouse = static_cast<int>(&m - ents.data());
            if (battle) events.push_back({Event::MouseEaten, 0, m.type});
            if (trace) printf("t=%d mouse eaten at (%.1f,%.1f) cell (%d,%d)\n", now, m.x, m.z, m.gx, m.gy);
        }
        if (order == 0 && (spdSlot >= 0 || monoEnd >= 0)) {   // a roulette event task changes the character speed this frame. SmpTskEntry appends every new task to a linked list and SmpTskExeServer walks it, so tasks run in creation order (not pool-slot order): entities created at or after index spdSlot (the event task's creation point) already see the new speed
            bool applied = false;
            for (size_t i = 0; i < ents.size(); i++) { Entity& e = ents[i]; if (monoEnd >= 0 && (int)i >= monoEnd) { monopoly = -1; monoEnd = -1; }
                if (spdSlot >= 0 && !applied && (int)i >= spdSlot) { mouseSpeed = spdMouse; catSpeed = spdCat; applied = true; }
                if (e.alive && !e.done && !e.fresh) tickEntity(e); }
            if (spdSlot >= 0 && !applied) { mouseSpeed = spdMouse; catSpeed = spdCat; }
            if (monoEnd >= 0) { monopoly = -1; monoEnd = -1; }
            spdSlot = -1;
        }
        else if (order == 0) { for (auto& e : ents) if (e.alive && !e.done && !e.fresh) tickEntity(e); }
        else { for (int pass = 0; pass < 2; pass++) for (auto& e : ents) if (e.alive && !e.done && (e.mouse == ((pass == 0) == (order == 2)))) tickEntity(e); }
        resolveCats();
        for (auto& e : ents) e.fresh = false;
    }
    Result run(int maxTicks) {
        int t = 0;
        for (; t < maxTicks; t++) {
            tick();
            bool any = false; for (auto& e : ents) if (e.mouse && e.alive && !e.done) any = true;
            if (!any) break;
        }
        Result r; r.ticks = t; r.saved = saved; r.killed = killed; r.byCat = killedByCat; r.byHole = killedByHole; r.catRocket = catsInRocket; r.broken = arrowsBroken;
        for (auto& e : ents) { if (e.mouse) r.mice++; else r.cats++; }
        r.stuck = (saved + killed) < r.mice;
        return r;
    }
    static bool unchangedByCorrect(uint32_t f, int d) { int h = d; correct(f, h); return h == d; }
    std::vector<std::pair<int, uint32_t>> heatKeep;   // arrows removed by a replacement this tick still count in the heat spread (cell index, their collision bits)
    std::vector<int> heatMask;   // cells whose arrow is hidden from the heat spread this tick
    void buildHeat() {                                    // second half of SmpColAnalyze (run after all tasks each frame)
        for (auto& h : heat) h = 0;
        static const int mouseValue[4] = {1, 50, 25, 85};
        for (auto& e : ents) {
            if (!e.reg) continue;                    // entries registered this frame count even if the task is deleted later in the frame
            int gx = e.gx, gy = e.gy, ty = e.type;                       // fields are read from whatever task occupies the slot now
            if (e.slot >= 0) { int c = content[e.slot]; if (c >= 0) { gx = ents[c].gx; gy = ents[c].gy; ty = ents[c].type; } else { gx = 0; gy = 0; ty = 0; } }
            // GBA-only objects are valued as the GBA CPU sees them (seeding 0x08008FDC, weights 0x080A949C = 1, 50, 25, 25): kittens (type 4 here) run their own
            // task 0x080037A1, which never joins the CPU's cat or mouse list, so they are not on the map at all; the GBA golden mouse of special Mouse Mania (type 3
            // here, the only type-3 mouse in the port) is worth 25.
            if (e.mouse && ty == 4) continue;
            int v = !e.mouse ? -100 : ty == 3 ? 25 : mouseValue[ty & 3];
            if (gx < 0 || gx >= kCols || gy < 0 || gy >= kRows) continue;
            if (e.mouse && v == 1) { heat[gy * kCols + gx] += 1; continue; }
            uint8_t visited[kRows * kCols] = {};
            spread(gx, gy, v, 8, visited);
        }
    }
private:
    void tickEntity(Entity& e) {
        e.previousHeight = e.height;
        if (e.rocketIn) { e.walkFrameHeld = e.mouse; rocketInTick(e); return; }
        if (dreamcastMouseHop && e.mouse && !e.jime && !e.fallingInHole()) {
            e.height += e.verticalVelocity;
            e.verticalVelocity -= 0.8f;
            if (e.verticalVelocity <= 0.0f && e.height <= 0.0f) {
                e.height = 0.0f;
                e.verticalVelocity = 0.0f;
            }
        }
        step(e);
    }
    void spread(int x, int y, int v, int depth, uint8_t* visited) {     // FUN_000299ac
        heat[y * kCols + x] += (int16_t)v; visited[y * kCols + x] = 1;
        if (depth != 1 && (unsigned)(v + 1) > 2u) {
            static const int dx[4] = {0, -1, 0, 1}, dy[4] = {1, 0, -1, 0};
            for (int d = 0; d < 4; d++) {
                uint32_t f = fieldCollision(x, y); for (int c : heatMask) if (c == y * kCols + x) f &= ~(kArrow | 3u); for (const auto& kp : heatKeep) if (kp.first == y * kCols + x) f |= kp.second;   // an arrow the player placed this tick is not in the heat spread yet (measured, Challenge stage 24)
                if (!unchangedByCorrect(f, d)) continue;
                int nx = x + dx[d], ny = y + dy[d];
                if (nx < 0) nx += kCols; else if (nx >= kCols) nx -= kCols;
                if (ny < 0) ny += kRows; else if (ny >= kRows) ny -= kRows;
                if (!visited[ny * kCols + nx]) spread(nx, ny, v / 2, depth - 1, visited);
            }
        }
    }
public:
    uint32_t fieldCollision(int x, int y) const { return (x < 0 || x >= kCols || y < 0 || y >= kRows) ? 0u : coll[y][x]; }   // FI_GetFieldCollision
private:
    void refresh(int x, int y) {
        uint32_t& f = coll[y][x]; f &= ~(kArrow | 3u);
        for (auto& a : arrows) if (a.live && a.x == x && a.y == y) f |= kArrow | (uint32_t)a.dir;
    }
    static void gridOf(float x, float z, int& gx, int& gy) {
        gx = (int)(x * 0.06666667f); gy = (int)(z * 0.06666667f);
        if (x < 0) gx = 0; if (gx < 0) gx = 0; if (gx > kCols - 1) gx = kCols - 1;
        if (z < 0) gy = 0; if (gy < 0) gy = 0; if (gy > kRows - 1) gy = kRows - 1;
    }
    static void warp(Entity& e) {                     // FI_CheckWarp
        if (e.x < -7.5f) e.x += 195.0f; else if (e.x > 187.5f) e.x -= 195.0f;
        if (e.z < -7.5f) e.z += 150.0f; else if (e.z > 142.5f) e.z -= 150.0f;
    }
    // FI_CheckAndCorrectAngle: arrow sets heading; then first free of d, d+1 (right), d+3 (left), d+2 (back). Returns true on dead end.
    static bool correct(uint32_t f, int& h) {
        if (f & kArrow) h = (int)(f & 3);
        if (!(f & kWallAny)) return false;
        const int order[4] = {0, 1, 3, 2};
        for (int k = 0; k < 4; k++) { int d = (h + order[k]) & 3; if (!(f & kWallOfDir[d])) { h = d; return false; } }
        return true;
    }
    void strikeArrow(int x, int y) {                   // AR_CatHitArrow -> AR_StrikeArrow
        for (auto& a : arrows) if (a.live && a.x == x && a.y == y) { if (trace) printf("t=%d cat strikes arrow (%d,%d) hit #%d\n", now, x, y, a.hits + 1); if (++a.hits >= breakAt) { a.live = false; arrowsBroken++; if (trace) printf("t=%d cat breaks arrow at (%d,%d)\n", now, x, y); refresh(x, y); } return; }
    }
    static float njSin(int a) { static float tab[65536]; static bool built = false; if (!built) { for (int i = 0; i < 65536; i++) tab[i] = (float)det::sin((double)(float)((double)i * 6.283184 * 1.52587890625e-05)); built = true; } return tab[a & 0xffff]; }   // njSin table = njSinOrg (sinf of i * 6.283184 / 65536); libm rounding on the original device not verified
    static float njCos(int a) { return njSin(a + 0x4000); }   // cos table from njCosOrg: cosf of the same argument; cos(x) = sin(x + pi/2) to within the table's rounding (not verified bit for bit)
    void jimeStep(Entity& e) {   // MO_MouseJimeExe (Dreamcast 0x8c019688; iOS 0x1497c)
        if (dreamcastMouseHop) e.height = e.previousHeight = 0.0f;   // the Dreamcast task writes zero to its Y position at 0x8c019816 instead of running the normal hop callback
        float tx = 90.0f, tz = 67.5f;
        if (monopoly < 0) { float dx = e.x - tx, dz = e.z - tz; if (180.0f < std::sqrt(dx * dx + dz * dz)) { e.alive = false; e.reg = false; events.push_back({Event::MouseGone, 0, e.type}); scheduleFree(&e - ents.data(), now + 1, false); pendingFree.back().count = false; return; } }
        else {
            tx = (rocketPos[monopoly][0] + 0.5f) * kCell; tz = (rocketPos[monopoly][1] + 0.5f) * kCell;
            float dx = e.x - tx, dz = e.z - tz; float d = std::sqrt(dx * dx + dz * dz);
            if (d < 2.5f) { events.push_back({Event::MouseRocket, monopoly, e.type, e.slot, 0, e.x, e.z}); e.done = true; e.reg = false; scheduleFree(&e - ents.data(), now + 1, false); return; }   // arrives: score and puku; original sound trigger is unverified
            float f = det::atan2(e.x - tx, tz - e.z); int tgt = (int)(long long)(((double)f * 65536.0) / 6.283184);
            e.angle = (int)adjustAngle(e.angle, tgt, 0x400);
        }
        e.x += njSin(e.angle) * -2.5f; e.z += njCos(e.angle) * 2.5f; gridOf(e.x, e.z, e.gx, e.gy); e.reg = false;
    }
    void step(Entity& e) {
        e.walkFrameHeld = false;
        e.catHoleFallTick = -1;
        e.catRespawned = false;
        if (e.mouse && e.jime) { jimeStep(e); return; }
        const float speed = e.mouse && e.type != 3 ? mouseSpeed : catSpeed;   // type 3 (GBA roulette only) walks at cat speed (0x08002ca8)
        float thr = speed * (e.mouse ? 0.52f : 0.51f);
        if (thr < 0.01f) thr = 0.01f;
        if (gbaCells) thr = 0.001f;                               // GBA: decisions only on the cell itself (arrival puts the entity exactly there)
        static const float sinv[4] = {0, 1, 0, -1}, cosv[4] = {1, 0, -1, 0};   // sin/cos of heading*90 degrees
        const float cx = (e.gx + 0.5f) * kCell, cz = (e.gy + 0.5f) * kCell;
        const float ddx = e.x - cx, ddz = e.z - cz;
        if (std::sqrt(ddx * ddx + ddz * ddz) < thr) {            // at a cell centre
            uint32_t f = coll[e.gy][e.gx];
            if (battle && (f & kRocket)) {
                events.push_back({e.mouse ? Event::MouseRocket : Event::CatRocket, rocketOwner[e.gy][e.gx], e.type, e.slot, e.mouse ? 0 : e.gbaEaten, e.x, e.z});
                if (!e.mouse) signs.push_back({FieldSign::Bomb, e.x, e.z});
                if (e.mouse || !rnd) e.done = true;
                else {
                    e.rocketIn = true;
                    e.rocketCounter = e.catWalkScale < 0.0f ? 1.0f : e.catWalkScale;
                }
                if (e.mouse) scheduleFree(&e - ents.data(), now + 1, false);       // mouse: removed; cat: rocket-in animation then respawn (FUN_000292c0)
                return;
            }
            if (f & kRocket) { if (e.mouse) { saved++; saveTicks.push_back(now); endTicks.push_back(now); events.push_back({Event::PuzzleRocket, 0, e.type}); e.rocketIn = true; e.puzzleRocketEntryPending = true; e.walkFrameHeld = true; if (trace) printf("SAVED t=%d n=%d" "\n", now, saved); } else { catsInRocket++; events.push_back({Event::CatRocket, 0, 0}); signs.push_back({FieldSign::Bomb, e.x, e.z}); lastCatInRocket = static_cast<int>(&e - ents.data()); e.rocketIn = true; if (trace) printf("t=%d cat enters rocket at (%d,%d)\n", now, e.gx, e.gy); e.done = true; } return; }
            if (battle && (f & kHole)) { events.push_back(e.mouse ? Event{Event::MouseHole, 0, e.type} : Event{Event::CatRocket, -1, 0});
                if (e.mouse || !rnd) e.alive = false;
                else {
                    e.rocketIn = true;
                    e.catHoleFallTick = now;
                    e.rocketCounter = e.catWalkScale < 0.0f ? 1.0f : e.catWalkScale;
                }
                return; }   // cat lost in a hole: player -1, no score
            if (f & kHole)   { if (e.mouse) { killed++; killedByHole++; lastKilledMouse = static_cast<int>(&e - ents.data()); endTicks.push_back(now); e.catHoleFallTick = now; e.rocketCounter = 1.0f; e.walkFrameHeld = true; if (trace) printf("t=%d mouse falls in hole at (%d,%d)\n", now, e.gx, e.gy); }   /* mouse task swaps to update 0x8c01952e / draw 0x8c01946c (0x8c0199a8): it spins 0x1000 and shrinks by 0.2 * 1/30 per Puzzle pass; the replacement callback skips the normal 0x8c019b0c pose write. Cat hole uses the cat callback 0x8c011340 too. */ else e.catHoleFallTick = now; e.alive = false; return; }
            if (!e.mouse && (f & kArrow)) {                      // cat arriving head-on to an arrow strikes it
                if (((e.heading + 2) & 3) == (int)(f & 3)) strikeArrow(e.gx, e.gy);   // note: the turn below still uses the flags read before the strike (as the original does)
            }
            const int before = e.heading;
            if (correct(f, e.heading)) { e.walkFrameHeld = e.mouse; return; }   // dead-end branch bypasses the mouse pose write at 0x8c019b0c
            if (e.heading != before) { e.x = cx; e.z = cz; }     // turning snaps to the cell centre
        }
        if (gbaCells) {                                          // stop exactly on the next cell centre when it is within this step
            const float along = (e.x - cx) * -sinv[e.heading] + (e.z - cz) * cosv[e.heading];
            const float toNext = along < 0.0f ? -along : kCell - along;
            if (toNext <= speed) {
                e.x += -toNext * sinv[e.heading]; e.z += toNext * cosv[e.heading];
                warp(e); gridOf(e.x, e.z, e.gx, e.gy); e.x = (e.gx + 0.5f) * kCell; e.z = (e.gy + 0.5f) * kCell;
                if (e.catWalkScale >= 0.0f) e.catWalkScale = std::min(1.0f, e.catWalkScale + 0.1f);
                e.reg = true;
                if (e.mouse && battle && monopoly >= 0) { e.jime = true; e.angle = e.heading << 14; }
                return;
            }
        }
        e.x += -speed * sinv[e.heading];                         // original: x += -speed*sin(h), z += speed*cos(h)
        e.z +=  speed * cosv[e.heading];
        warp(e);
        gridOf(e.x, e.z, e.gx, e.gy);
        if (e.catWalkScale >= 0.0f) e.catWalkScale = std::min(1.0f, e.catWalkScale + 0.1f);
        e.reg = true;
        if (e.mouse && battle && monopoly >= 0) { e.jime = true; e.angle = e.heading << 14; }   // MO_MouseExe tail: ChangeExeFunction(MO_MouseJimeExe) while Mouse Monopoly runs (the collision entry of this tick is still made)
    }
    static float bitsToFloat(uint32_t b) { float f; static_assert(sizeof f == 4, ""); std::memcpy(&f, &b, 4); return f; }
    void rocketInTick(Entity& e) {
        const float kRocketStep = bitsToFloat(kRocketStepBits);                      // Android FUN_000292c0 (game types 0/1): counter -= 1/30 each tick, finished when <= 0
        e.rocketCounter = e.rocketCounter + 1.0f * kRocketStep;
        if (!(e.rocketCounter <= 0.0f)) return;
        e.rocketCounter = 1.0f;
        if (!gens.empty()) {
            float r = rnd();
            int i = (int)((float)gens.size() * 0.99f * r);
            if (trace) printf("t=%d cat respawn draw r=%.6f gen %d\n", now, r, i);
            e.gx = gens[i].x; e.gy = gens[i].y; e.heading = gens[i].dir & 3;
            e.x = (e.gx + 0.5f) * kCell; e.z = (e.gy + 0.5f) * kCell;
            e.catHoleFallTick = -1;
            e.catRespawned = true;
            e.catWalkScale = 0.0f;
        }
        e.rocketIn = false; e.gbaEaten = 0;   // 0x080046b6: a cat leaving the field forgets what it ate
    }
public:
    void resolveNewMice(size_t firstNew) {              // a mouse registers for collision when it is put; a cat only on its first tick (measured)
        for (size_t i = firstNew; i < ents.size(); i++) { Entity& m = ents[i]; if (!m.mouse) continue;
            for (size_t j = 0; j < firstNew; j++) { Entity& c = ents[j]; if (c.mouse || !c.alive || c.done || c.rocketIn) continue;
                if (m.jime || m.type == 4) continue;
                float ax = c.x - m.x, az = c.z - m.z; if (std::sqrt(ax * ax + az * az) < 5.0f) { m.hit = true; c.gbaAte |= m.type == 2 ? 0xC0 : 0x80; } } }
    }
    void resolveCats() {                               // SmpColAnalyze: cat and mouse closer than 5.0 (registered end-of-tick positions)
        for (auto& c : ents) if (!c.mouse && c.alive && !c.done && !c.rocketIn && !c.fresh && !(catRespawnNoContact && c.catRespawned))   // a cat respawned this tick runs the rocket-in state function, which does not register contact
            for (auto& m : ents) if (m.mouse && m.alive && !m.done && !m.fresh && !m.jime && m.type != 4) {
                float ax = c.x - m.x, az = c.z - m.z;
                if (std::sqrt(ax * ax + az * az) < 5.0f) { m.hit = true; c.gbaAte |= m.type == 1 ? 0xC0 : 0x80; }   // GBA collision (IWRAM 0x03003868): every cat in range is flagged, 0x40 for the ROM's type 2 = golden (the port's type 1; ROM type 1 is the "?" mouse)
            }
    }
};

} // namespace ccr
