// The online match without a network: (1) a match stepped by BattleMatch equals the same match driven the way the battle screen drives an offline one; (2) four rollback sessions over
// a simulated network (delay, jitter, loss, reordering) with a trivial committing server end every confirmed tick with the same hash and never wait long; (3) a computer takes a seat
// over and gives it back at a tick the server chose. usage: rollback_test <battle_stages.bin> [seconds]   (without the file: a made-up board, for the online builds)
#include "../core/net_match.hpp"
#include "net_boards.hpp"
#include <chrono>
#include <cstdio>
#include <map>
#include <random>
using namespace ccr;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL " __VA_ARGS__); printf("\n"); } } while (0)

static PadInput act(std::mt19937& r, int every) { PadInput in; if (r() % every == 0) in.setArrow(r() % 12, r() % 9, r() & 3); if (r() % 50 == 0) in.flags |= PadInput::Ok; in.px = (uint8_t)r(); in.flags |= PadInput::Pointer; return in; }

static void sameAsOffline(const MatchBoards& boards, MatchRules rules, uint32_t seed) {
    const int lv[4] = {-1, 3, -1, 1}; BattleMatch m; m.start(&boards, rules, lv, seed); rules = m.rules;
    BattleGame g; rules.apply(g); for (int p = 0; p < 4; ++p) { g.setCpu(p, lv[p]); g.gbaType[p] = (uint8_t)(std::max(0, lv[p]) + 1); }
    int cur = m.board, mode = 2, modeTick = 0, intro = 0; bool tapped = false; g.cpuEnv.globalTime = m.game.cpuEnv.globalTime; g.start(boards[cur], seed); std::mt19937 r(seed); int rounds = 1;
    for (int t = 0; t < 60 * 60 * 4 && rounds < 3; ++t) {
        PadInput in[4]; in[0] = act(r, 40); in[2] = act(r, 55); if (mode == 4 && modeTick == 300) in[0].flags |= PadInput::Ok, in[2].flags |= PadInput::Ok; else for (auto& i : in) i.flags &= ~PadInput::Ok;
        if (mode == 4 && modeTick == 300) tapped = true;
        const bool cursorTask = !rules.dreamcast || battleTaskClassRuns(4, g.activeTaskMask());                       // BattleMode::place
        for (int p : {0, 2}) if (in[p].arrow() && intro >= 120 && cursorTask && !g.rollPending()) g.placeArrow(p, in[p].cell % 12, in[p].cell / 12, in[p].dir());
        m.step(in);
        if (intro < 120) ++intro;                                                                                      // BattleMode::tickBattle
        else {
            if (mode == 2 && g.over) { mode = 3; modeTick = 0; }
            if (mode >= 4) { ++modeTick; if (mode == 5) break; if (modeTick > 0xf0 && tapped) { tapped = false; cur = (cur + 1) % (int)boards.size(); g.stream = g.gen->rng(); g.start(boards[cur], 1); mode = 2; modeTick = 0; intro = 0; ++rounds; } }
            else { if (mode == 3) { if (++modeTick > 0x3b) { mode = m.matchOver ? 5 : 4; modeTick = 0; } } g.tick(); }
        }
        bool same = g.frame == m.game.frame && g.clock == m.game.clock && g.sim.ents.size() == m.game.sim.ents.size() && g.gen->rng().probe() == m.game.gen->rng().probe();
        for (int p = 0; p < 4; ++p) same = same && g.score.player[p] == m.game.score.player[p];
        for (size_t i = 0; same && i < g.sim.ents.size(); ++i) same = g.sim.ents[i].x == m.game.sim.ents[i].x && g.sim.ents[i].z == m.game.sim.ents[i].z;
        if (!same) { CHECK(false, "offline and online matches part at tick %d (round %d, dreamcast %d)", t, rounds, rules.dreamcast); return; }
    }
    CHECK(rounds >= 2, "the match never reached its second round");
}

struct Msg { int player; uint32_t first; std::vector<PadInput> in; bool direct; int horizon; uint32_t ack; };
struct Net {                                            // one direction of one link
    std::multimap<double, Msg> q; std::mt19937* r; double delay, jitter, loss;
    void send(double now, Msg m) { std::uniform_real_distribution<double> u(0, 1); if (u(*r) < loss) return; q.emplace(now + delay + (2 * u(*r) - 1) * jitter, std::move(m)); }
    template<class F> void drain(double now, F f) { while (!q.empty() && q.begin()->first <= now) { f(q.begin()->second); q.erase(q.begin()); } }
};
struct SimResult { int rollbacks = 0, longest = 0, worstWait = 0; double busiest = 0; long replayed = 0, entities = 0, arrows = 0; int points = 0, rounds = 0, screenChecks = 0, screenBad = 0, desyncs = 0; };
static int forced = -1; static std::map<int, int> rolls;   // forced: every roulette stops there; rolls: how often each outcome came
static bool sabotage = false;                            // a control: one player's simulation gets a fault, which the hashes must show
static SimResult simulate(const MatchBoards& boards, MatchRules rules, uint32_t seed, int seconds, double ping, double jitter, double loss, int leaveAt) {
    std::mt19937 r(seed); SimResult out; const int lv[4] = {-1, -1, -1, -1}; constexpr int kDelay = 2;
    RollbackSession s[4]; Net up[4], down[4], direct[4][4]; std::vector<uint32_t> hashes[4]; std::vector<PadInput> store[4]; uint32_t acked[4][4] = {}, serverHas[4] = {};
    for (int p = 0; p < 4; ++p) {
        bool mine[4] = {p == 0, p == 1, p == 2, p == 3}; s[p].start(&boards, rules, lv, seed, mine); s[p].confirmed.game.forceOutcome = s[p].predicted.game.forceOutcome = forced; s[p].onHash = [&hashes, &out, &s, p](int, uint32_t h) { hashes[p].push_back(h); out.entities += (long)s[p].confirmed.game.sim.ents.size(); for (const Arrow& a : s[p].confirmed.game.sim.arrows) out.arrows += a.live; int sum = 0; for (int v : s[p].confirmed.game.score.player) sum += v; out.points = std::max(out.points, sum); };
        s[p].onStep = [&out](int) { ++out.replayed; };
        up[p] = down[p] = Net{{}, &r, ping / 2, jitter / 2, loss}; for (auto& d : direct[p]) d = Net{{}, &r, ping / 2, jitter / 2, loss};
        for (int k = 0; k < kDelay; ++k) s[p].addOwn(p, PadInput());
    }
    int waits[4] = {0, 0, 0, 0}; const int kTicks = seconds * 60, away = leaveAt > 0 ? 3 : -1; bool gone = false, back = false; int seatTick = 0, returnTick = 0; std::vector<SeatChange> log;
    for (int step = 0; step < kTicks * 2; ++step) {
        const double now = step * 1000.0 / 60; bool done = true;
        for (int p = 0; p < 4; ++p) {                   // the server: commits what it has in order, tells everyone at once
            up[p].drain(now, [&](Msg& m) { for (size_t k = 0; k < m.in.size(); ++k) if (m.first + k == store[p].size() && !(p == away && gone && !back)) store[p].push_back(m.in[k]); acked[p][m.player == p ? p : m.player] = std::max(acked[p][m.player], m.ack); });
            serverHas[p] = (uint32_t)store[p].size();
        }
        int h = 1 << 30; for (int p = 0; p < 4; ++p) if (!(p == away && gone && !back)) h = std::min(h, (int)serverHas[p]);
        if (away >= 0 && !gone && step == leaveAt * 60) { gone = true; seatTick = (int)serverHas[away]; log.push_back({seatTick, 3}); }
        if (gone && !back && step == (leaveAt + 8) * 60) { back = true; returnTick = h + 60; log.push_back({returnTick, -1}); store[away].resize(returnTick); }
        if (gone && !back) h = h; else if (gone && back) h = std::min(h, std::max((int)store[away].size(), returnTick));
        for (int p = 0; p < 4; ++p) {
            for (size_t k = 0; k < log.size(); ++k) if (step >= (leaveAt + (k ? 8 : 0)) * 60 + 6) s[p].addSeatChange(away, k, log[k]);
            if (p == away && gone && !back) continue;   // unplugged
            if (step % 1 == 0) for (int q = 0; q < 4; ++q) { const uint32_t f = acked[p][q]; if (f <= store[q].size()) down[p].send(now, {q, f, std::vector<PadInput>(store[q].begin() + f, store[q].end()), false, h, 0}); }
            down[p].drain(now, [&](Msg& m) { s[p].addCommitted(m.player, m.first, m.in.data(), (int)m.in.size()); s[p].horizon = std::max(s[p].horizon, m.horizon); });
            for (int q = 0; q < 4; ++q) direct[q][p].drain(now, [&](Msg& m) { s[p].addDirect(m.player, m.first, m.in.data(), (int)m.in.size()); });
            const auto t0 = std::chrono::steady_clock::now(); s[p].confirm(); if (sabotage && p == 2 && step == 1500) s[p].confirmed.game.sim.ents.back().x += 0.001f;
            if (s[p].predicted.tick < kTicks) {
                done = false;
                if (s[p].canAdvance() && (p != away || !back || s[p].predicted.tick < returnTick || true)) {
                    waits[p] = 0; if (s[p].person(p, s[p].ownEnd(p)) || s[p].ownEnd(p) >= (uint32_t)returnTick) while ((int)s[p].ownEnd(p) <= s[p].predicted.tick + kDelay) s[p].addOwn(p, act(r, 40));
                    s[p].advance();
                    if (p == away && back) for (int c = 0; c < 4 && s[p].predicted.tick < s[(p + 1) & 3].predicted.tick && s[p].canAdvance(); ++c) { while ((int)s[p].ownEnd(p) <= s[p].predicted.tick + kDelay) s[p].addOwn(p, act(r, 40)); s[p].advance(); }
                }
                else if (p != away) { out.worstWait = std::max(out.worstWait, ++waits[p]); }
            }
            out.busiest = std::max(out.busiest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            Msg m{p, std::max((uint32_t)s[p].committed(p), 0u), {}, true, 0, 0}; for (uint32_t t = m.first; t < s[p].ownEnd(p); ++t) m.in.push_back(s[p].ownAt(p, t));
            for (int q = 0; q < 4; ++q) { Msg u = m; if (q == p) { for (int o = 0; o < 4; ++o) { Msg a{o, 0, {}, false, 0, s[p].committed(o)}; if (o == p) { a.first = m.first; a.in = m.in; } up[p].send(now, a); } } else direct[p][q].send(now, u); }
        }
        if (done) break;
    }
    for (int q = 0; q < 4; ++q) while (store[q].size() < s[q].ownEnd(q)) store[q].push_back(s[q].ownAt(q, (uint32_t)store[q].size()));   // what was still on its way arrives
    for (int p = 0; p < 4; ++p) if (p != away) {        // the game on the screen: once every input is known it must equal a clean replay of the same inputs
        for (int q = 0; q < 4; ++q) { const uint32_t f = s[p].committed(q); if (f < store[q].size()) s[p].addCommitted(q, f, store[q].data() + f, (int)(store[q].size() - f)); }
        s[p].confirm(0); const int t = s[p].predicted.tick; int have = 1 << 30; for (auto& v : store) have = std::min(have, (int)v.size()); if (have < t) continue;
        const uint32_t screen = s[p].predicted.hash(); s[p].horizon = t; s[p].confirm(); ++out.screenChecks; if (s[p].confirmed.tick != t || s[p].confirmed.hash() != screen) ++out.screenBad;
    }
    out.rounds = s[0].confirmed.roundNo; for (int o : s[0].confirmed.game.lastRoll) ++rolls[o];
    size_t shortest = SIZE_MAX; for (int p = 0; p < 4; ++p) if (p != away) shortest = std::min(shortest, hashes[p].size());
    CHECK(shortest >= (size_t)(kTicks / 60 - 2), "only %d of %d hashes were confirmed", (int)shortest, kTicks / 60);
    for (int p = 0; p < 4; ++p) { for (size_t k = 0; k < std::min(shortest, hashes[p].size()); ++k) if (hashes[p][k] != hashes[0][k]) { ++out.desyncs; if (!sabotage) CHECK(false, "player %d parts from player 1 at tick %d", p + 1, (int)(k + 1) * 60); break; } out.rollbacks += s[p].rollbacks; out.longest = std::max(out.longest, s[p].longest); }
    if (away >= 0) CHECK(hashes[away].size() + 3 >= shortest, "the returned player confirmed %d of %d", (int)hashes[away].size(), (int)shortest);
    if (!sabotage) CHECK(!out.screenBad && out.screenChecks == (away >= 0 ? 3 : 4), "the game on the screen differs from the confirmed one in %d of %d", out.screenBad, out.screenChecks);
    CHECK(out.worstWait <= 30, "a player waited %d ticks", out.worstWait);
    return out;
}

int main(int argc, char** argv) {
    MatchBoards boards; if (argc > 1) boards = readBattleBoards(argv[1]); if (boards.empty()) boards = madeUpBoards(); const int seconds = argc > 2 ? atoi(argv[2]) : 100;
    MatchRules r; r.minutes = 1; r.wins = 1; sameAsOffline(boards, r, 7); r.dreamcast = 0; r.rotateOwn = 1; r.team = 1; r.highMice = 1; sameAsOffline(boards, r, 9);
    MatchRules g = r; g.dreamcast = 1; g.gbaRoulette = g.gbaCpu = g.gbaCats = 1; g.field = 2; g.speed = 3; sameAsOffline(boards, g, 11);
    struct Case { const char* name; double ping, jitter, loss; int leave; } cases[] = {{"Wi-Fi 10 ms", 10, 4, 0.01, 0}, {"80 ms", 80, 15, 0.03, 0}, {"200 ms, 40 ms jitter, 10% loss", 200, 40, 0.10, 0}, {"200 ms with a player leaving and coming back", 200, 40, 0.10, 20}};
    int k = 0; for (const Case& c : cases) { MatchRules m = k & 1 ? g : r; const SimResult o = simulate(boards, m, 100 + k++, seconds, c.ping, c.jitter, c.loss, c.leave);
        printf("%-46s %5d rollbacks, longest %2d ticks, longest wait %d ticks, busiest frame %.2f ms\n", c.name, o.rollbacks, o.longest, o.worstWait, o.busiest); printf("    %ld ticks played on screens, %ld entities and %ld arrows seen in the hashes, %d points, round %d, %d of %d screens equal\n", o.replayed, o.entities, o.arrows, o.points, o.rounds, o.screenChecks - o.screenBad, o.screenChecks);
        CHECK(o.entities > 1000 && o.arrows > 50 && o.points > 10, "hardly anything happened in this battle"); }
    // each of the 13 events in turn, with both draws of the cats and in both games; then every value of every rule, one at a time and in random mixes. All at 200 ms with 10% loss.
    const MatchBoards gba = argc > 1 ? readBattleBoards((std::string(argv[1]).substr(0, std::string(argv[1]).find_last_of("/\\") + 1) + "gba/gba_battle.bin").c_str(), 6) : MatchBoards(); int battles = 0;
    auto play = [&](MatchRules m, uint32_t seed, int secs) { ++battles; const int before = fails; const SimResult o = simulate(m.gbaBoards && !gba.empty() ? gba : boards, m, seed, secs, 200, 40, 0.10, 0); if (fails != before) { uint8_t b[MatchRules::kBytes]; m.write(b); printf("   ... with the rules"); for (uint8_t v : b) printf(" %d", v); printf(", outcome %d, seed %u\n", forced, seed); } return o; };
    for (int event = 0; event < 13; ++event) { rolls.clear(); for (int way = 0; way < 4; ++way) { MatchRules m; m.minutes = 1; m.wins = 4; m.highMice = 1; m.gbaRoulette = 1; m.team = way & 1; m.gbaCats = m.gbaCpu = way >> 1; m.field = way & 2; m.gbaBoards = way == 3; forced = event; play(m, 500 + 4 * event + way, 45); } CHECK(rolls[event] > 0 && rolls.size() == 1, "event %d never came", event); } forced = -1;
    printf("each of the 13 roulette events in 4 battles: no player parted\n"); rolls.clear();
    auto turn = [](MatchRules& m, int rule, int v) { uint8_t* const f[] = {&m.team, &m.stage, &m.gbaBoards, &m.minutes, &m.speed, &m.wins, &m.highMice, &m.rotateOwn, &m.gbaRoulette, &m.gbaCats, &m.field, &m.gbaCpu, &m.randomNext, &m.handicap[0], &m.handicap[1], &m.handicap[2], &m.handicap[3], &m.dreamcast}; *f[rule] = (uint8_t)v; };
    static constexpr int lo[18] = {0, 0, 0, 1}, hi[18] = {1, 24, 1, 3, 4, 4, 1, 1, 1, 1, 2, 1, 1, 5, 5, 5, 5, 1}; std::mt19937 any(2026);
    for (int rule = 0; rule < 18; ++rule) for (int v = lo[rule]; v <= hi[rule]; ++v) { MatchRules m; m.minutes = 1; m.highMice = 1; turn(m, rule, v); play(m, 900 + 30 * rule + v, rule == 3 ? 60 * v + 15 : 30); }
    for (int i = 0; i < 40; ++i) { MatchRules m; for (int rule = 0; rule < 18; ++rule) turn(m, rule, lo[rule] + (int)(any() % (hi[rule] - lo[rule] + 1))); m.minutes = 1; play(m, 2000 + i, 80); }
    printf("every value of every rule, and 40 random mixes: %d battles in all, %s GBA boards, %d different events\n", battles, gba.empty() ? "no" : "with", (int)rolls.size());
    sabotage = true; CHECK(simulate(boards, r, 5, seconds, 80, 15, 0.03, 0).desyncs == 1, "a fault in one player's game was not noticed"); sabotage = false;
    printf("rollback: %d boards, %s\n", (int)boards.size(), fails ? "FAILED" : "all passed"); return fails ? 1 : 0;
}
