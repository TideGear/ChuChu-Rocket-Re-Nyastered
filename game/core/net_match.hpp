// Online battles, the part without a network: the rules every player shares, the round flow of a match (intro, play, round end, results) stepped one tick at a time from the four
// players' inputs, and the rollback session. Everything here is deterministic; the screens only show it.
//
// Rollback as in fighting games (GGPO): the players' own inputs act at once, the others' are predicted ("no new arrow", which is nearly always right), and when a late input proves the
// prediction wrong the game goes back to the last confirmed tick and plays forward again within the same frame. Two copies are kept: `confirmed`, stepped only with inputs the server
// has committed, and `predicted`, the one on screen.
#pragma once
#include "battle.hpp"
#include <array>
#include <deque>
#include <functional>
namespace ccr {

struct PadInput {                                       // one player, one tick (4 bytes on the wire)
    enum : uint8_t { Arrow = 1, DirShift = 1, TriggerL = 8, TriggerR = 16, Ok = 32, Pointer = 64 };
    uint8_t flags = 0, cell = 0, px = 0, py = 0;        // cell: 12 * y + x of the arrow; px, py: pointer position over the field in 1/256 (shown to the others, not simulated)
    bool arrow() const { return flags & Arrow; }
    int dir() const { return (flags >> DirShift) & 3; }
    void setArrow(int x, int y, int d) { flags = (uint8_t)((flags & ~7) | Arrow | ((d & 3) << DirShift)); cell = (uint8_t)(12 * y + x); }
    bool sameAction(const PadInput& o) const { return ((flags ^ o.flags) & (Arrow | Ok)) == 0 && (!arrow() || (cell == o.cell && dir() == o.dir())); }   // the part the simulation reads
    bool operator==(const PadInput& o) const { return flags == o.flags && cell == o.cell && px == o.px && py == o.py; }
    PadInput sane() const { PadInput r = *this; r.flags &= 127; if (!r.arrow()) { r.flags &= ~6; r.cell = 0; } else if (r.cell >= 108) { r.flags &= ~7; r.cell = 0; } return r; }
    PadInput held() const { PadInput r = *this; r.flags &= ~(7 | Ok); r.cell = 0; return r; }   // prediction of the next tick: pointer and triggers stay, no new arrow
};

struct MatchRules {                                     // the host's rules: everything a battle's simulation depends on
    static constexpr int kBytes = 20;
    uint8_t dreamcast = 1;                              // spawn, cat and roulette draws and the wheel's freeze of the Dreamcast (1) or the mobile games (0)
    uint8_t team = 0, stage = 0, gbaBoards = 0;         // stage 24 = "?": drawn from the seed
    uint8_t minutes = 3, speed = 2, wins = 2, highMice = 0, rotateOwn = 0;   // speed 0..4; wins = GetWinPoint (points - 1)
    uint8_t gbaCpu = 0, gbaCats = 0, field = 0;         // field 0 Dreamcast, 1 mobile, 2 GBA
    uint8_t gbaRoulette = 0, randomNext = 0;
    uint8_t handicap[4] = {0, 0, 0, 0};
    uint8_t spare[2] = {0, 0};
    bool needsRom() const { return gbaBoards || gbaCpu || gbaCats || field == 2 || gbaRoulette || randomNext; }
    void clamp() {
        auto most = [](uint8_t& v, int m) { if (v > m) v = (uint8_t)m; };
        for (uint8_t* b : {&dreamcast, &team, &gbaBoards, &highMice, &rotateOwn, &gbaCpu, &gbaCats, &gbaRoulette, &randomNext}) most(*b, 1);
        most(stage, 24); most(speed, 4); most(wins, 4); most(field, 2); if (minutes < 1) minutes = 1; most(minutes, 3); for (uint8_t& h : handicap) most(h, 5); spare[0] = spare[1] = 0;
    }
    void write(uint8_t* b) const { const uint8_t v[kBytes] = {dreamcast, team, stage, gbaBoards, minutes, speed, wins, highMice, rotateOwn, gbaCpu, gbaCats, field, gbaRoulette, randomNext, handicap[0], handicap[1], handicap[2], handicap[3], 0, 0}; memcpy(b, v, kBytes); }
    void read(const uint8_t* b) { dreamcast = b[0]; team = b[1]; stage = b[2]; gbaBoards = b[3]; minutes = b[4]; speed = b[5]; wins = b[6]; highMice = b[7]; rotateOwn = b[8]; gbaCpu = b[9]; gbaCats = b[10]; field = b[11]; gbaRoulette = b[12]; randomNext = b[13]; memcpy(handicap, b + 14, 4); clamp(); }
    void apply(BattleGame& g) const {                   // the same settings as the battle screen's own set-up (BattleMode::load)
        g.teamMode = team; g.dreamcastRng = dreamcast; g.gbaCpu = gbaCpu; g.rouletteManager = true; g.gbaRoulette = gbaRoulette; g.gbaCatGrowth = g.gbaCatHit = gbaCats;
        g.gbaField = field == 2; g.sim.gbaCells = false; g.mouseFactor = 1.5f; g.gbaSpeed = speed;
        constexpr float speeds[] = {0.25f, 0.75f, 1.0f, 1.25f, 2.0f};   // SH-4 0x8c075d6c and HD 0x15a70 differ only at index 4
        g.baseScale = field == 0 && speed == 4 ? 4.0f : speeds[speed];
        for (int p = 0; p < 4; ++p) g.handicap[p] = handicap[p];
        g.rotateOwn = rotateOwn; g.generatorParams = GenParams{}; if (highMice) g.generatorParams.pSpecial2 *= 5.0f;
        g.roundFrames = minutes * 60 * 60; g.freezeOnRoll = g.cpuRunsOnFreeze = true;
    }
};

using MatchBoards = std::vector<Stage>;

class BattleMatch {                                     // one whole match; mirrors FourBattleLoop as the battle screen runs it (intro 120 ticks, round end 60, results at least 240)
public:
    enum Phase { Play = 2, RoundEnd = 3, Results = 4, MatchOver = 5 };
    static constexpr int kIntro = 120, kResultsMin = 0xf0, kResultsMax = 0xf0 + 900;   // online the results go on by themselves after 15 more seconds
    BattleGame game; MatchRules rules;
    int tick = 0, phase = Play, phaseTick = 0, intro = 0, roundNo = 1, board = 0, wins[4] = {0, 0, 0, 0}, rank[4] = {0, 0, 0, 0}, roundWinner = 0;
    bool draw = false, matchOver = false; uint8_t okMask = 0; int level[4] = {-1, -1, -1, -1};   // level: computer 0..4, -1 a person
    uint32_t boardLcg = 1;
    void start(const MatchBoards* boards, const MatchRules& r, const int lv[4], uint32_t seed) {
        game.clear();                                   // nothing of an earlier match may stay: the other players may have just started their games
        boards_ = boards; rules = r; rules.clamp(); boardLcg = seed | 1; for (int p = 0; p < 4; ++p) { level[p] = lv[p]; wins[p] = rank[p] = 0; }
        tick = 0; roundNo = 1; matchOver = draw = false; roundWinner = 0; const int n = (int)boards->size();
        board = rules.stage == 24 ? (int)(seed % (uint32_t)std::min(n, 24)) : rules.stage % n;
        rules.apply(game); for (int p = 0; p < 4; ++p) { game.setCpu(p, level[p]); game.gbaType[p] = (uint8_t)(std::max(0, std::min(level[p], 4)) + 1); }
        game.stream.reset(); game.cpuEnv.globalTime = (int)(seed & 0x7fff); begin(seed);   // the clock the computers read: any start will do, but the same on every device
    }
    void copyState(const BattleMatch& o) {
        game.copyState(o.game); rules = o.rules; tick = o.tick; phase = o.phase; phaseTick = o.phaseTick; intro = o.intro; roundNo = o.roundNo; board = o.board; roundWinner = o.roundWinner; draw = o.draw;
        matchOver = o.matchOver; okMask = o.okMask; boardLcg = o.boardLcg; boards_ = o.boards_;
        for (int p = 0; p < 4; ++p) { wins[p] = o.wins[p]; rank[p] = o.rank[p]; level[p] = o.level[p]; }
    }
    void setSeat(int p, int lv) { if (level[p] == lv) return; const bool was = level[p] >= 0; level[p] = lv; if (lv >= 0) game.takeOver(p, lv); else if (was) game.handBack(p); }
    bool takesArrows() const {                          // people's arrows are refused while the wheel spins (Core::isRouletteActive); on the Dreamcast also while the cursor task is masked
        return phase <= RoundEnd && intro >= kIntro && !game.rollPending() && (!rules.dreamcast || battleTaskClassRuns(4, game.activeTaskMask()));
    }
    void step(const PadInput in[4]) {
        ++tick;
        for (int p = 0; p < 4; ++p) if (phase == Results && (level[p] >= 0 || (in[p].flags & PadInput::Ok))) okMask |= (uint8_t)(1 << p);
        const bool open = takesArrows();
        if (intro < kIntro) { ++intro; return; }
        if (phase == Play && game.over) { phase = RoundEnd; phaseTick = 0; }
        if (phase >= Results) {
            ++phaseTick;
            if (phase == Results && phaseTick > kResultsMin && (okMask == 15 || phaseTick > kResultsMax)) nextRound();
            return;
        }
        if (phase == RoundEnd && ++phaseTick > 0x3b) endRound();
        if (open) for (int p = 0; p < 4; ++p) if (level[p] < 0 && in[p].arrow()) game.placeArrow(p, in[p].cell % 12, in[p].cell / 12, in[p].dir());
        game.tick();
    }
    uint32_t hash() const {                             // equal on every device after the same inputs
        uint32_t h = 2166136261u; auto mix = [&h](uint32_t v) { h = (h ^ v) * 16777619u; h ^= h >> 15; }; auto f = [&mix](float v) { uint32_t b; memcpy(&b, &v, 4); mix(b); };
        mix((uint32_t)tick); mix((uint32_t)(phase * 4096 + phaseTick)); mix((uint32_t)(intro * 256 + roundNo)); mix((uint32_t)board); mix(okMask);
        for (int p = 0; p < 4; ++p) { mix((uint32_t)game.score.player[p]); mix((uint32_t)wins[p]); mix((uint32_t)level[p]); }
        mix(game.gen->rng().probe()); mix((uint32_t)game.frame); mix((uint32_t)game.clock); mix((uint32_t)game.sim.ents.size());
        for (const Entity& e : game.sim.ents) if (e.alive && !e.done) { f(e.x); f(e.z); mix((uint32_t)(e.heading * 16 + e.type)); }
        for (const Arrow& a : game.sim.arrows) if (a.live) mix((uint32_t)(a.x + 12 * a.y + 128 * a.dir + 1024 * a.owner + 8192 * (a.ttl + 1)));
        return h;
    }
private:
    const MatchBoards* boards_ = nullptr;
    void begin(uint32_t seed) {
        phase = Play; phaseTick = 0; intro = 0; okMask = 0;
        game.start((*boards_)[board], seed);
    }
    void nextRound() {                                  // one random stream runs through the match, as in the originals
        ++roundNo; const int n = (int)boards_->size();
        if (!rules.randomNext || n < 2) board = (board + 1) % n;
        else { int b = board; for (int k = 0; k < 6 && b == board; ++k) { boardLcg = boardLcg * 1103515245u + 12345u; b = (int)((boardLcg >> 16) % (uint32_t)n); } board = b; }
        game.stream = game.gen->rng(); begin(1);
    }
    void endRound() {                                   // the only player (Team Battle: team) in first place wins the round
        int s[4]; for (int p = 0; p < 4; ++p) s[p] = rules.team ? game.score.team[p & 1] : game.score.player[p];
        int first = 0, w = 0; for (int p = 0; p < 4; ++p) { rank[p] = 0; for (int q = 0; q < 4; ++q) { bool seen = false; for (int k = 0; k < q; ++k) seen |= s[k] == s[q]; if (s[q] > s[p] && !seen) ++rank[p]; } if (!rank[p]) { ++first; w = p; } }
        phaseTick = 0; draw = rules.team ? rank[0] == rank[1] : first != 1;
        if (!draw) { if (rules.team) w = rank[0] == 0 ? 0 : 1; roundWinner = w; matchOver = wins[w]++ == rules.wins; }
        phase = matchOver ? MatchOver : Results;
    }
};

struct SeatChange { int tick; int8_t level; };          // from this tick a computer of this level plays the seat, or a person again (-1); decided by the server only

class RollbackSession {
public:
    static constexpr int kMaxAhead = 45;                // ticks the screen may run past the last confirmed one before it waits
    BattleMatch confirmed, predicted;
    bool local[4] = {false, false, false, false};
    int horizon = 0;                                    // every person's input before this tick is committed
    int rollbacks = 0, longest = 0;                     // for the tests and the log
    std::function<void(int tick, uint32_t hash)> onHash; // every kHashEvery confirmed ticks
    static constexpr int kHashEvery = 60;
    void start(const MatchBoards* boards, const MatchRules& r, const int lv[4], uint32_t seed, const bool mine[4]) {
        confirmed.start(boards, r, lv, seed); predicted.start(boards, r, lv, seed);
        for (int p = 0; p < 4; ++p) { local[p] = mine[p]; seat_[p] = Seat(); seat_[p].start = lv[p]; }
        horizon = 0; rollbacks = longest = 0; dirty_ = false; used_.clear();
    }
    bool person(int p, int tick) const { return levelAt(p, tick) < 0; }
    int levelAt(int p, int tick) const { int lv = seat_[p].start; for (const SeatChange& c : seat_[p].changes) if (c.tick <= tick) lv = c.level; return lv; }
    size_t seatChanges(int p) const { return seat_[p].changes.size(); }
    uint32_t committed(int p) const { return seat_[p].real.end(); }
    uint32_t ownEnd(int p) const { return std::max(seat_[p].own.end(), seat_[p].real.end()); }
    PadInput ownAt(int p, uint32_t t) const { return seat_[p].own.has(t) ? seat_[p].own.at(t) : seat_[p].real.has(t) ? seat_[p].real.at(t) : PadInput(); }
    void addOwn(int p, const PadInput& in) { Seat& s = seat_[p]; if (s.own.end() < s.real.end()) { s.own.v.clear(); s.own.base = s.real.end(); } note(p, s.own.end(), in); s.own.v.push_back(in); }
    void addCommitted(int p, uint32_t first, const PadInput* in, int n) {
        Stream& r = seat_[p].real; for (int k = 0; k < n; ++k) if (first + k == r.end()) { note(p, first + k, in[k]); r.v.push_back(in[k]); }
    }
    void addDirect(int p, uint32_t first, const PadInput* in, int n) {   // straight from another player: used at once, final only when the server says the same
        Stream& d = seat_[p].direct; if (first > d.end()) { d.v.clear(); d.base = first; }
        for (int k = 0; k < n; ++k) if (first + k == d.end()) { if (!seat_[p].real.has(first + k)) note(p, first + k, in[k]); d.v.push_back(in[k]); }
    }
    void addSeatChange(int p, size_t index, SeatChange c) { auto& l = seat_[p].changes; if (index != l.size() || (!l.empty() && c.tick < l.back().tick)) return; l.push_back(c); if (c.tick < predicted.tick) dirty_ = true; }   // the server's own record covers the ticks a computer played (as "nothing pressed")
    bool canAdvance() const { return predicted.tick < confirmed.tick + kMaxAhead; }
    int confirmableTick() const { return horizon; }
    void confirm(int budget = 1 << 30) {                // steps the confirmed game as far as the server's word goes, and replays the prediction if it was wrong
        while (confirmed.tick < horizon && budget-- > 0) {
            const int t = confirmed.tick; PadInput in[4]; bool all = true;
            for (int p = 0; p < 4; ++p) if (person(p, t)) { if (!seat_[p].real.has(t)) { all = false; break; } in[p] = seat_[p].real.at(t); }
            if (!all) break;
            seats(confirmed, t); confirmed.step(in);
            if (confirmed.tick % kHashEvery == 0 && onHash) onHash(confirmed.tick, confirmed.hash());
        }
        while (!used_.empty() && usedBase_ < confirmed.tick) { used_.pop_front(); ++usedBase_; }
        for (Seat& s : seat_) { s.own.trim(confirmed.tick); s.real.trim(confirmed.tick); s.direct.trim(confirmed.tick); }
        if (predicted.tick < confirmed.tick) { predicted.copyState(confirmed); used_.clear(); usedBase_ = confirmed.tick; dirty_ = false; }
        if (!dirty_) return;
        dirty_ = false; const int target = predicted.tick; ++rollbacks; longest = std::max(longest, target - confirmed.tick);
        if (onRewind) onRewind(confirmed.tick);
        predicted.copyState(confirmed); used_.clear(); usedBase_ = confirmed.tick;
        while (predicted.tick < target) advance();
    }
    std::function<void(int)> onRewind;                  // the prediction starts again from this tick
    std::function<void(int)> onStep;                    // before each predicted tick (the screens note what it plays)
    void advance() {
        const int t = predicted.tick; std::array<PadInput, 4> in; for (int p = 0; p < 4; ++p) if (person(p, t)) in[p] = best(p, t);
        if (used_.empty()) usedBase_ = t;
        used_.push_back(in); if (onStep) onStep(t); seats(predicted, t); predicted.step(in.data());
    }
    PadInput shown(int p) const { return person(p, predicted.tick) ? best(p, (uint32_t)std::max(0, predicted.tick - 1)) : PadInput(); }   // for the pointers of the others
private:
    struct Stream { uint32_t base = 0; std::vector<PadInput> v; uint32_t end() const { return base + (uint32_t)v.size(); } bool has(uint32_t t) const { return t >= base && t < end(); } const PadInput& at(uint32_t t) const { return v[t - base]; }
        void trim(int t) { if (t > (int)base + 1024) { const size_t n = std::min(v.size(), (size_t)(t - 256 - (int)base)); v.erase(v.begin(), v.begin() + (std::ptrdiff_t)n); base += (uint32_t)n; } } };
    struct Seat { Stream real, own, direct; int start = -1; std::vector<SeatChange> changes; } seat_[4];
    std::deque<std::array<PadInput, 4>> used_; int usedBase_ = 0; bool dirty_ = false;   // what the predicted game was fed, from tick usedBase_ on
    PadInput best(int p, uint32_t t) const {
        const Seat& s = seat_[p]; if (s.real.has(t)) return s.real.at(t); if (s.own.has(t)) return s.own.at(t); if (s.direct.has(t)) return s.direct.at(t);
        const Stream& last = s.direct.end() > s.real.end() ? s.direct : s.real; return last.v.empty() ? PadInput() : last.v.back().held();
    }
    void note(int p, uint32_t t, const PadInput& in) { if (used_.empty() || (int)t < usedBase_ || (int)t >= usedBase_ + (int)used_.size()) return; if (!used_[t - usedBase_][p].sameAction(in)) dirty_ = true; }
    void seats(BattleMatch& m, int t) const { for (int p = 0; p < 4; ++p) { const int lv = levelAt(p, t); if (m.level[p] != lv) m.setSeat(p, lv); } }
};
} // namespace ccr
