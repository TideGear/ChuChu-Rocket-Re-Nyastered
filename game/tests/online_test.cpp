// The game's own online controller on this computer only (127.0.0.1): hosting, finding, joining with a password, starting, dropping out and coming back with the saved seat, being sent away,
// and the host closing. usage: online_test <battle_stages.bin or "">
#include "../app/online.hpp"
#include "net_boards.hpp"
#include <map>
using namespace ccr; using namespace ccr::net;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static std::vector<Online*> all;
static void one() { static double next = clockMs(); next += 1000.0 / 60; while (clockMs() < next) std::this_thread::sleep_for(std::chrono::milliseconds(1)); if (clockMs() > next + 200) next = clockMs(); for (Online* o : all) o->tick(); }
template<class F> static bool until(double seconds, F f) { const double end = clockMs() + seconds * 1000; while (clockMs() < end) { if (f()) return true; one(); } return f(); }
int main(int argc, char** argv) {
    MatchBoards boards; if (argc > 1 && *argv[1]) boards = readBattleBoards(argv[1]); if (boards.empty()) boards = madeUpBoards();
    uint16_t port = 0; { Udp u; port = u.open(0, true); }   // a free port of this run's own
    const std::string file = "online_test_seat.txt"; remove(file.c_str());
    auto make = [&](const char* name, const std::string& save) { auto o = std::make_unique<Online>(); Online::Setup s; s.loopback = true; s.ports = {port}; s.saveFile = save; o->setup(s); o->saved.name = name; o->boards = boards; return o; };
    auto a = make("Host", ""), b = make("Guest", file), c = make("Third", ""); all = {a.get(), b.get(), c.get()};
    CHECK(!b->connect("no good:name:"), "accepted a bad address"); CHECK(b->stage() == Online::Failed && b->failure() == BadAddress, "a bad address gave %d", b->failure()); b->dismiss(); CHECK(b->stage() == Online::Closed, "dismiss");
    MatchRules rules; rules.minutes = 3; a->saved.people = 2; CHECK(a->host("Loop", "secret", rules), "host"); CHECK(until(5, [&] { return a->stage() == Online::Room; }), "the host is not in its room: %d", a->stage()); CHECK(a->isHost(), "not the host");
    CHECK(a->client()->isLocal(0) && a->client()->isLocal(1) && a->client()->localIndex(1) == 1, "two people here have two seats");
    b->look(true); CHECK(until(4, [&] { return !b->finder.found.empty(); }), "nothing found"); if (b->finder.found.empty()) return 1; CHECK(b->finder.found[0].name == "Loop", "found %s", b->finder.found[0].name.c_str());
    b->connect(b->finder.found[0].address); CHECK(until(5, [&] { return b->lockedRoom != 0; }), "not asked for the password"); const uint16_t id = b->lockedRoom;
    b->joinRoom(id, "wrong"); CHECK(until(5, [&] { return b->wrongPassword; }), "a wrong password was not noticed"); b->joinRoom(b->lockedRoom, "secret"); CHECK(until(5, [&] { return b->stage() == Online::Room; }), "not in the room: %d %d", b->stage(), b->failure());
    c->saved.people = 2; c->connect("127.0.0.1:" + std::to_string(port)); CHECK(until(5, [&] { return c->lockedRoom != 0; }), "third: not asked"); c->joinRoom(c->lockedRoom, "secret"); CHECK(until(5, [&] { return c->stage() == Online::Failed; }) && c->failure() == RoomFull, "two more people do not fit: %d %d", c->stage(), c->failure());
    c->dismiss(); c->saved.people = 1; c->connect("127.0.0.1:" + std::to_string(port)); until(5, [&] { return c->lockedRoom != 0; }); c->joinRoom(c->lockedRoom, "secret"); CHECK(until(5, [&] { return c->stage() == Online::Room; }), "third not in");
    int him = -1; for (int i = 0; i < 4; ++i) if (a->client()->room.members[i].here && a->client()->room.members[i].name == "Third") him = i; CHECK(him >= 0, "no third"); a->client()->kick(him); CHECK(until(5, [&] { return c->stage() == Online::Failed; }) && c->failure() == Kicked, "sent away: %d %d", c->stage(), c->failure());
    CHECK(until(5, [&] { auto& r = a->client()->room; return r.members[1].here ? r.members[1].ready : r.members[2].ready; }), "the guest is not ready"); a->client()->start(); CHECK(until(5, [&] { return a->newMatch() && b->newMatch(); }), "no match"); a->matchSeen = a->client()->matchSerial;
    std::map<uint32_t, uint32_t> h[2]; auto watch = [&](Online& o, int k) { o.client()->onHash = [&h, k](int t, uint32_t v) { h[k][(uint32_t)t] = v; }; }; watch(*a, 0); watch(*b, 1); std::mt19937 r(5); auto pad = [&](int, int) { PadInput in; if (r() % 30 == 0) in.setArrow(r() % 12, r() % 9, r() & 3); return in; }; a->pad = b->pad = pad;
    CHECK(until(10, [&] { return b->saved.token && b->client()->session.confirmed.tick > 200; }), "the match does not run"); int seat = -1; for (int p = 0; p < 4; ++p) if (b->client()->isLocal(p)) seat = p;
    b.reset(); all = {a.get()}; CHECK(until(8, [&] { return a->client()->session.confirmed.level[seat] >= 0; }), "no computer took the seat over");   // the program ended
    b = make("Guest", file); all.push_back(b.get()); CHECK(b->canReturn(), "the seat was not saved"); b->comeBack(); CHECK(until(6, [&] { return b->newMatch(); }), "not back: %d %d", b->stage(), b->failure()); if (b->client()) { h[1].clear(); watch(*b, 1); b->pad = pad; }
    CHECK(until(6, [&] { return a->client()->session.confirmed.level[seat] < 0; }), "the seat was not given back"); until(4, [&] { return h[1].size() > 4; });
    int shared = 0; for (auto& e : h[0]) { auto o = h[1].find(e.first); if (o != h[1].end()) { ++shared; CHECK(o->second == e.second, "parted at tick %d", (int)e.first); } } CHECK(shared > 3, "only %d hashes in common", shared); CHECK(!a->client()->outOfStep && b->client() && !b->client()->outOfStep, "out of step");
    // blocking, and the identity that outlasts a restart
    const Who guest = whoIs(playerId(b->saved.key)); CHECK(b->saved.key.size() == 32 && a->met.size() == 2 && a->knownName(guest) == "Guest", "people met: %d", (int)a->met.size()); a->block(guest, true); CHECK(until(6, [&] { return b->stage() == Online::Failed; }) && b->failure() == Banned, "blocked, but still in the host's room: %d %d", b->stage(), b->failure());
    b->dismiss(); b->connect("127.0.0.1:" + std::to_string(port)); CHECK(until(5, [&] { return b->lockedRoom != 0; }), "blocked: not asked for the password"); b->joinRoom(b->lockedRoom, "secret"); CHECK(until(5, [&] { return b->stage() == Online::Failed; }) && b->failure() == Banned, "blocked, but let in: %d %d", b->stage(), b->failure()); b->dismiss();
    a->block(guest, false); const Who hostWho = whoIs(playerId(a->saved.key)); b->block(hostWho, true); b->saved.hide = true; b->save(); const std::string key = b->saved.key; b.reset(); all = {a.get()}; b = make("Guest", file); all.push_back(b.get()); CHECK(b->saved.key == key && b->saved.hide && b->blocked(hostWho) && b->knownName(hostWho) == "Host" && !b->met.empty(), "blocks and the key were not saved");
    b->connect("127.0.0.1:" + std::to_string(port)); CHECK(until(5, [&] { return b->warnRoom != 0; }) && b->stage() != Online::Room, "no warning of a blocked player: %d %d", b->stage(), b->failure()); b->joinAnyway(); CHECK(until(5, [&] { return b->lockedRoom != 0; }), "after the warning"); b->joinRoom(b->lockedRoom, "secret"); CHECK(until(5, [&] { return b->stage() == Online::Room || b->stage() == Online::Match; }), "unblocked, but not in: %d %d", b->stage(), b->failure());
    if (b->client()) CHECK(b->client()->room.members[b->client()->room.host].name.empty() && b->client()->room.members[b->client()->room.host].who == hostWho, "the blocked host's name is shown");
    a->leave(); CHECK(until(6, [&] { return b->stage() == Online::Failed; }) && b->failure() == ServerClosed, "the host closed: %d %d", b->stage(), b->failure());
    b.reset(); all.clear(); remove(file.c_str());
    printf("online controller: %d hashes in common; %s\n", shared, fails ? "FAILED" : "all passed"); return fails ? 1 : 0;
}
