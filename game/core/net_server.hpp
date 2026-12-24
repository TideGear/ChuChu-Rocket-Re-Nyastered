// The server: rooms, and the final word on every match's inputs. It never runs a battle and needs no game files. No sockets here: packets go in through receive() and out through `send`, so
// the tests drive it over a simulated network; net_socket.hpp runs it on a real one (inside the game when hosting, or as the separate ccr-server program).
//
// Strangers cost nothing: until an address has answered a challenge (a cookie computed from the address, kept nowhere) the server stores nothing for it and sends it nothing larger than it sent.
#pragma once
#include "net_proto.hpp"
#include <map>
#include <memory>
#include <unordered_map>
namespace ccr { namespace net {

struct ServerConfig { std::string name = "ChuChu Rocket!"; int maxRooms = 32, maxPlayers = 128, maxPerAddress = 8; bool closed = false; };   // players: connections (each may bring up to 3 people)

class Server {
public:
    ServerConfig config;
    std::function<void(const Address&, const std::vector<uint8_t>&)> send;
    std::function<void(const std::string&)> log;        // never an address or a name
    struct Counters { uint64_t packets = 0, dropped = 0, bad = 0, sent = 0; } counters;
    static constexpr double kTimeout = 5000, kKeepSeat = 180000, kTickMs = 1000.0 / 60;
    static constexpr int kFillBehind = 36, kMostAhead = 20;   // inputs later than this many ticks count as "nothing pressed"; nobody waits for a slow connection

    explicit Server(ServerConfig c = {}) : config(std::move(c)) { for (int i = 0; i < 4; ++i) { const uint64_t r = random64(); for (int k = 0; k < 8; ++k) secret_.push_back((uint8_t)(r >> (8 * k))); } }
    int players() const { int n = 0; for (auto& c : clients_) n += c.second->connected; return n; }
    int rooms() const { return (int)rooms_.size(); }
    size_t memoryOfStrangers() const { return hosts_.size(); }

    void receive(const Address& from, const uint8_t* d, size_t n, double now) {
        now_ = now; ++counters.packets; const int type = Reader::typeOf(d, n); if (!type || !from.valid()) { ++counters.bad; return; }
        if (type >= 0x100 || type == Info || type == Hello || type == Connect) { if (!strangerMay(from, now)) { ++counters.dropped; return; } }
        Reader r(d + 4, n - 4);
        if (type == 0x100 + Hello || type == 0x100 + Info) { if (n >= 24) reject(from, 0, BadVersion); return; }
        if (type == Info) { onInfo(from, r, n); return; }
        if (type == Hello) { onHello(from, r, n); return; }
        if (type == Connect) { onConnect(from, r); return; }
        if (type != Ping && type != Command && type != Input && type != Bye) { ++counters.bad; return; }
        auto it = clients_.find(r.u64()); if (it == clients_.end() || !r.ok) { ++counters.bad; return; }
        Client& c = *it->second; c.budget = std::min(600.0, c.budget + (now - c.budgetTime) * 0.4); c.budgetTime = now; if (c.budget < 1) { ++counters.dropped; return; } c.budget -= 1;
        if (!c.connected) return;                       // it must connect again first
        const uint32_t clock = r.u32(); const uint16_t ackRev = r.u16(), ping = r.u16(); if (!r.ok) { ++counters.bad; return; }
        if (!(c.address == from)) { c.address = from; touch(c); if (Room* m = roomOf(c)) touch(*m); }   // the same player behind a new address (Wi-Fi to mobile data)
        c.lastHeard = now; c.clock = clock; c.clockAt = now; c.ping = ping; if (ackRev == c.rev) c.ackRev = ackRev;
        if (type == Ping) { Writer w(Pong); w.u32(clock).u16(c.rev); out(c, w); }
        else if (type == Bye) { drop(c, true); }
        else if (type == Command) onCommand(c, r);
        else if (type == Input) onInput(c, r);
    }

    void update(double now) {                           // call every few milliseconds
        now_ = now; const double gap = updated_ < 0 ? 0 : now - updated_; updated_ = now;
        for (auto& e : rooms_) if (e.second->match) { Match& m = *e.second->match; if (gap > 250) m.start += gap; }   // the server itself stood still (a sleeping phone): the match did too
        std::vector<uint64_t> gone;
        for (auto& e : clients_) { Client& c = *e.second; if (gap > 250) c.lastHeard += gap;
            if (c.connected && now - c.lastHeard > kTimeout) { say("a player's connection was lost"); drop(c, false); }
            if (!c.connected && (now - c.lastHeard > kKeepSeat || c.left || !roomOf(c) || !roomOf(c)->match)) gone.push_back(e.first); }
        for (uint64_t t : gone) erase(t);
        for (auto it = rooms_.begin(); it != rooms_.end();) { Room& m = *it->second; if (m.match) runMatch(m); bool any = false; for (Client* c : m.members) any |= c && (c->connected || (m.match && now - c->lastHeard < 60000)); if (!any) { for (Client*& c : m.members) if (c) { c->room = 0; c = nullptr; } it = rooms_.erase(it); lobbyChanged(); } else ++it; }
        for (auto& e : clients_) { Client& c = *e.second; if (c.connected && (c.dirty || (c.ackRev != c.rev && now - c.stateSent > 120 + 0.5 * c.ping))) sendState(c); }
        if (now - swept_ > 10000) { swept_ = now; for (auto i = hosts_.begin(); i != hosts_.end();) i = now - i->second.at > 10000 ? hosts_.erase(i) : std::next(i); }
    }
    void close() { for (auto& e : clients_) if (e.second->connected) { Writer w(Reject); w.u64(0).u8(ServerClosed); for (int i = 0; i < 3; ++i) out(*e.second, w); } clients_.clear(); rooms_.clear(); }

private:
    struct Client { uint64_t token = 0; Address address, lan; std::string name; Content content; bool connected = true, ready = false, left = false, loaded = false, back = false, dirty = true; int locals = 1; uint16_t room = 0; int index = 0; uint32_t key = 0;
        double lastHeard = 0, stateSent = -1e9, budget = 600, budgetTime = 0, gameSent = -1e9, clockAt = 0; uint32_t clock = 0; uint16_t rev = 1, ackRev = 0, ping = 0, cmdSeq = 0, page = 0; uint8_t cmdResult = Ok, notice = Ok; uint32_t ack[4] = {}; uint8_t seatAck[4] = {}; uint64_t nonce = 0, newsSent = 0; };
    struct Match { uint32_t id = 0, seed = 0; double start = 0, made = 0; bool running = false, outOfStep = false, over = false; InputLog log[4]; std::vector<SeatChange> changes[4]; int8_t levels[4] = {}; int owner[4] = {-1, -1, -1, -1}; int horizon = 0; uint64_t news = 1; double firstBack = 0;
        std::map<uint32_t, uint32_t> hashes;
        bool person(int p) const { return changes[p].empty() ? levels[p] < 0 : changes[p].back().level < 0; } };
    struct Room { uint16_t id = 0; std::string name; bool locked = false; Digest password{}; Client* members[4] = {}; int host = 0; SeatInfo seats[4]; MatchRules rules; std::unique_ptr<Match> match; };
    struct Host { double tokens = 40, at = 0; };
    std::unordered_map<uint64_t, std::unique_ptr<Client>> clients_; std::map<uint16_t, std::unique_ptr<Room>> rooms_; std::map<std::array<uint8_t, 8>, Host> hosts_;
    std::vector<uint8_t> secret_; double now_ = 0, updated_ = -1, swept_ = 0, strangers_ = 2000, strangersAt_ = 0; uint16_t nextRoom_ = 1;

    void say(const std::string& s) { if (log) log(s); }
    void out(const Address& a, const Writer& w) { ++counters.sent; if (send && w.b.size() <= kMaxPacket) send(a, w.b); }
    void out(const Client& c, const Writer& w) { out(c.address, w); }
    void reject(const Address& a, uint64_t nonce, Code code) { Writer w(Reject); w.u64(nonce).u8(code); out(a, w); }
    static std::array<uint8_t, 8> hostKey(const Address& a) { std::array<uint8_t, 8> k; memcpy(k.data(), a.v4() ? a.ip + 8 : a.ip, 8); return k; }   // an IPv6 user owns a whole /64
    bool strangerMay(const Address& a, double now) {    // floods: a limit for each address and one for everybody together
        strangers_ = std::min(2000.0, strangers_ + (now - strangersAt_) * 2.0); strangersAt_ = now; if (strangers_ < 1) return false; strangers_ -= 1;
        auto it = hosts_.find(hostKey(a)); if (it == hosts_.end()) { if (hosts_.size() >= 4096) return true; it = hosts_.emplace(hostKey(a), Host{40, now}).first; }
        Host& h = it->second; h.tokens = std::min(40.0, h.tokens + (now - h.at) * 0.02); h.at = now; if (h.tokens < 1) return false; h.tokens -= 1; return true;
    }
    Digest cookie(const Address& a, uint64_t nonce, uint32_t slot) const { Writer w; w.bytes(secret_.data(), secret_.size()).addr(a).u64(nonce).u32(slot).bytes(secret_.data(), secret_.size()); return sha256(w.b); }

    void onInfo(const Address& from, Reader& r, size_t n) { if (n < 64) return; const uint32_t echo = r.u32(); if (!r.ok) return; Writer w(InfoReply); w.u32(echo).u32(kSimId).text(config.name).u16((uint32_t)rooms_.size()).u16((uint32_t)config.maxRooms).u16((uint32_t)players()).u16((uint32_t)config.maxPlayers); out(from, w); }
    void onHello(const Address& from, Reader& r, size_t n) {
        const uint64_t nonce = r.u64(); const uint32_t sim = r.u32(); if (!r.ok || n < 64) { ++counters.bad; return; }
        if (sim != kSimId) { reject(from, nonce, BadVersion); return; }
        const Digest c = cookie(from, nonce, (uint32_t)(now_ / 8000)); Writer w(Challenge); w.u64(nonce).bytes(c.data(), 16); out(from, w);
    }
    void onConnect(const Address& from, Reader& r) {
        const uint64_t nonce = r.u64(); uint8_t got[16]; r.bytes(got, 16); const uint64_t resume = r.u64(); const uint8_t flags = r.u8(); Content content; content.rom = flags & 1; content.boards = r.u32(); content.gbaBoards = r.u32();
        const std::string name = r.text(); const Address lan = r.addr(); if (!r.ok) { ++counters.bad; return; }
        const uint32_t slot = (uint32_t)(now_ / 8000); const Digest a = cookie(from, nonce, slot), b = cookie(from, nonce, slot - 1); int da = 0, db = 0; for (int i = 0; i < 16; ++i) { da |= a[i] ^ got[i]; db |= b[i] ^ got[i]; }
        if (da && db) { ++counters.bad; return; }
        Client* c = nullptr; for (auto& e : clients_) if (e.second->nonce == nonce && e.second->address == from) c = e.second.get();   // our Accept was lost
        if (!c && resume) { auto it = clients_.find(resume); if (it != clients_.end() && !it->second->left) { c = it->second.get(); comeBack(*c); } }
        if (!c) {
            int here = 0; for (auto& e : clients_) here += e.second->connected && e.second->address.sameHost(from);
            if (config.closed || (int)clients_.size() >= config.maxPlayers) { reject(from, nonce, ServerFull); return; }
            if (here >= config.maxPerAddress && !from.loopback()) { reject(from, nonce, TooManyHere); return; }
            auto fresh = std::make_unique<Client>(); do fresh->token = random64(); while (clients_.count(fresh->token)); c = fresh.get(); clients_[c->token] = std::move(fresh); c->key = (uint32_t)random64(); say("a player connected");
        }
        c->address = from; c->lan = lan; c->name = name; c->content = content; c->lastHeard = now_; c->connected = true; c->nonce = nonce; touch(*c);
        Writer w(Accept); w.u64(nonce).u64(c->token).addr(from); out(*c, w);
    }
    void comeBack(Client& c) { c.connected = true; for (int p = 0; p < 4; ++p) { c.ack[p] = 0; c.seatAck[p] = 0; } c.loaded = false; c.cmdSeq = 0; ++c.rev; if (Room* m = roomOf(c)) { touch(*m); if (m->match) ++m->match->news; } say("a player came back"); }

    Room* roomOf(const Client& c) { auto it = rooms_.find(c.room); return c.room && it != rooms_.end() ? it->second.get() : nullptr; }
    void touch(Client& c) { if (!c.dirty) { c.dirty = true; if (++c.rev == 0) c.rev = 1; } }
    void touch(Room& m) { for (Client* c : m.members) if (c) touch(*c); }
    void lobbyChanged() { for (auto& e : clients_) if (!e.second->room) touch(*e.second); }

    void leaveSeats(Room& m, const Client& c) { Match& g = *m.match; for (int p = 0; p < 4; ++p) if (g.owner[p] == c.index && g.person(p)) { const int lv = m.seats[p].level > 4 ? 3 : m.seats[p].level; g.changes[p].push_back({(int)g.log[p].end(), (int8_t)lv}); ++g.news; } }
    void leaveRoom(Client& c, bool onPurpose) {         // its seats: a computer plays on, and the seat stays reserved for a player whose connection broke
        Room* m = roomOf(c); if (!m) return;
        if (m->match) leaveSeats(*m, c);
        if (m->match && !onPurpose) { touch(*m); if (m->host == c.index) newHost(*m); return; }
        for (int p = 0; p < 4; ++p) { if (m->seats[p].kind == SeatInfo::Person && m->seats[p].member == c.index) m->seats[p].kind = SeatInfo::Open; if (m->match && m->match->owner[p] == c.index) m->match->owner[p] = -1; }
        m->members[c.index] = nullptr; c.room = 0; c.ready = false; if (m->host == c.index) newHost(*m); touch(*m); touch(c); lobbyChanged();
    }
    void newHost(Room& m) { for (int i = 0; i < 4; ++i) if (m.members[i] && m.members[i]->connected) { m.host = i; m.members[i]->ready = false; return; } }
    void drop(Client& c, bool onPurpose) { c.connected = false; c.left = onPurpose; leaveRoom(c, onPurpose); }
    void erase(uint64_t token) { auto it = clients_.find(token); if (it == clients_.end()) return; leaveRoom(*it->second, true); clients_.erase(it); }

    static bool fits(const MatchRules& r, const Content& c) { return !r.needsRom() || c.rom; }
    Code sameContent(const Room& m, const Client& c) const { const Client* h = m.members[m.host]; if (!fits(m.rules, c.content)) return NeedsRom; if (h && (h->content.boards != c.content.boards || (m.rules.gbaBoards && h->content.gbaBoards != c.content.gbaBoards))) return OtherBoards; return Ok; }
    bool sit(Room& m, Client& c, int people) {
        std::vector<int> free; for (int p = 0; p < 4; ++p) if (m.seats[p].kind != SeatInfo::Person) free.push_back(p);
        std::stable_sort(free.begin(), free.end(), [&](int a, int b) { return m.seats[a].kind < m.seats[b].kind; });   // empty seats before the host's computers
        if ((int)free.size() < people) return false;
        for (int i = 0; i < people; ++i) { SeatInfo& s = m.seats[free[i]]; s.kind = SeatInfo::Person; s.member = (uint8_t)c.index; s.local = (uint8_t)i; }
        c.locals = people; return true;
    }
    void onCommand(Client& c, Reader& r) {
        const uint16_t seq = r.u16(); const uint8_t cmd = r.u8(); if (!r.ok || !seq) { ++counters.bad; return; }
        if (seq == c.cmdSeq) { c.dirty = true; return; }   // our answer was lost
        const Code result = run(c, cmd, r); if (!r.ok) { ++counters.bad; return; }
        c.cmdSeq = seq; c.cmdResult = result; c.dirty = false; touch(c);
    }
    Code run(Client& c, uint8_t cmd, Reader& r) {
        Room* m = roomOf(c); const bool host = m && m->host == c.index;
        switch (cmd) {
        case CmdCreate: {
            const std::string name = r.text(); const bool locked = r.u8() != 0; Digest pw; r.bytes(pw.data(), 32); uint8_t b[MatchRules::kBytes]; r.bytes(b, sizeof b); const int people = r.u8(); if (!r.ok) return NotAllowed;
            if (m || people < 1 || people > 3) return NotAllowed; MatchRules rules; rules.read(b); if (!fits(rules, c.content)) return NeedsRom; if ((int)rooms_.size() >= config.maxRooms) return TooManyRooms;
            while (!nextRoom_ || rooms_.count(nextRoom_)) ++nextRoom_; auto room = std::make_unique<Room>(); room->id = nextRoom_++; room->name = name; room->locked = locked; room->password = pw; room->rules = rules; room->members[0] = &c; c.index = 0; c.room = room->id; c.ready = c.back = false; c.notice = Ok;
            sit(*room, c, people); rooms_[c.room] = std::move(room); lobbyChanged(); say("a room was opened"); return Ok; }
        case CmdJoin: {
            const uint16_t id = r.u16(); Digest proof; r.bytes(proof.data(), 32); const int people = r.u8(); if (!r.ok) return NotAllowed; if (m || people < 1 || people > 3) return NotAllowed;
            auto it = rooms_.find(id); if (it == rooms_.end()) return NoSuchRoom; Room& t = *it->second;
            if (t.locked) { const Digest want = passwordProof(t.password, c.token); int d = 0; for (int i = 0; i < 32; ++i) d |= want[i] ^ proof[i]; if (d) return WrongPassword; }
            const Code same = sameContent(t, c); if (same) return same; int index = -1; for (int i = 0; i < 4 && index < 0; ++i) if (!t.members[i]) index = i; if (index < 0) return RoomFull;
            if (t.match) {                              // a match is running: seats of people who left can be taken over
                std::vector<int> left; for (int p = 0; p < 4; ++p) if (t.match->owner[p] < 0 && t.match->levels[p] < 0) left.push_back(p); if ((int)left.size() < people) return Playing;
                c.index = index; for (int i = 0; i < people; ++i) { SeatInfo& s = t.seats[left[i]]; s.kind = SeatInfo::Person; s.member = (uint8_t)index; s.local = (uint8_t)i; t.match->owner[left[i]] = index; } c.locals = people; ++t.match->news;
            } else { c.index = index; if (!sit(t, c, people)) return RoomFull; }
            t.members[index] = &c; c.room = id; c.ready = c.loaded = c.back = false; c.notice = Ok; for (int p = 0; p < 4; ++p) { c.ack[p] = 0; c.seatAck[p] = 0; } touch(t); lobbyChanged(); return Ok; }
        case CmdLeave: if (!m) return Ok; leaveRoom(c, true); return Ok;
        case CmdSeat: { const int local = r.u8(), seat = r.u8(); if (!r.ok || !m || m->match || seat > 3 || local >= c.locals) return NotAllowed; if (m->seats[seat].kind == SeatInfo::Person) return m->seats[seat].member == c.index && m->seats[seat].local == local ? Ok : SeatTaken;
            for (SeatInfo& s : m->seats) if (s.kind == SeatInfo::Person && s.member == c.index && s.local == local) s.kind = SeatInfo::Open; SeatInfo& s = m->seats[seat]; s.kind = SeatInfo::Person; s.member = (uint8_t)c.index; s.local = (uint8_t)local; touch(*m); return Ok; }
        case CmdComputer: { const int seat = r.u8(), kind = r.u8(), level = r.u8(); if (!r.ok || !host || m->match || seat > 3 || kind > 1 || level > 4 || m->seats[seat].kind == SeatInfo::Person) return NotAllowed; m->seats[seat].kind = kind ? SeatInfo::Computer : SeatInfo::Open; m->seats[seat].level = (uint8_t)level; touch(*m); return Ok; }
        case CmdRules: { uint8_t b[MatchRules::kBytes]; r.bytes(b, sizeof b); if (!r.ok || !host || m->match) return NotAllowed; MatchRules n; n.read(b); for (Client* o : m->members) if (o && !fits(n, o->content)) return NeedsRom;
            for (Client* o : m->members) if (o && n.gbaBoards && o->content.gbaBoards != c.content.gbaBoards) return OtherBoards; m->rules = n; for (Client* o : m->members) if (o) o->ready = false; touch(*m); lobbyChanged(); return Ok; }
        case CmdReady: { const bool on = r.u8() != 0; if (!r.ok || !m || m->match) return NotAllowed; c.ready = on; touch(*m); return Ok; }
        case CmdStart: { if (!host || m->match) return NotAllowed; for (int i = 0; i < 4; ++i) if (m->members[i] && i != m->host && !m->members[i]->ready) return NotReady; startMatch(*m); return Ok; }
        case CmdKick: { const int member = r.u8(); if (!r.ok || !host || member > 3 || member == c.index || !m->members[member]) return NotAllowed; Client& o = *m->members[member]; leaveRoom(o, true); o.notice = Kicked; return Ok; }
        case CmdBack: { const int how = r.u8(); if (!r.ok || how > 2) return NotAllowed; if (!m) return NotAllowed; if (!m->match) return Ok;   // 0: into the running match again, 1: out of it (computers play on), 2: it is over
            if (how) { if (!c.back) leaveSeats(*m, c); c.back = true; m->match->over |= how == 2; } else { c.back = c.loaded = false; for (int p = 0; p < 4; ++p) { c.ack[p] = 0; c.seatAck[p] = 0; } ++m->match->news; } touch(*m); return Ok; }
        case CmdPage: { const int page = r.u16(); c.page = (uint16_t)page; return Ok; }
        }
        ++counters.bad; return NotAllowed;
    }

    void startMatch(Room& m) {
        m.match = std::make_unique<Match>(); Match& g = *m.match; do g.id = (uint32_t)random64(); while (!g.id); g.seed = (uint32_t)random64(); g.made = now_;
        for (int p = 0; p < 4; ++p) { const bool person = m.seats[p].kind == SeatInfo::Person; g.levels[p] = person ? (int8_t)-1 : (int8_t)m.seats[p].level; g.owner[p] = person ? m.seats[p].member : -1; }
        for (Client* c : m.members) if (c) { c->ready = c->loaded = c->back = false; c->notice = Ok; for (int p = 0; p < 4; ++p) { c->ack[p] = 0; c->seatAck[p] = 0; } }
        touch(m); lobbyChanged(); say("a match started");
    }
    int tickOf(const Match& g) const { return g.running ? (int)std::floor((now_ - g.start) / kTickMs) : -1000; }
    void onInput(Client& c, Reader& r) {
        const uint32_t id = r.u32(); const bool loaded = r.u8() != 0; uint32_t ack[4]; for (uint32_t& a : ack) a = r.u32(); uint8_t seats[4]; for (uint8_t& s : seats) s = r.u8(); if (!r.ok) { ++counters.bad; return; }
        Room* m = roomOf(c); if (!m || !m->match || m->match->id != id) return; Match& g = *m->match;
        if (loaded) c.loaded = true; for (int p = 0; p < 4; ++p) { if (ack[p] <= g.log[p].end()) c.ack[p] = std::max(c.ack[p], ack[p]); if (seats[p] <= g.changes[p].size()) c.seatAck[p] = std::max(c.seatAck[p], seats[p]); }
        const int hashes = r.u8(); if (hashes > 8) { ++counters.bad; return; }
        for (int i = 0; i < hashes; ++i) { const uint32_t t = r.u32(), h = r.u32(); if (!r.ok) return; if ((int)t > g.horizon || t % RollbackSession::kHashEvery) continue;
            auto it = g.hashes.find(t); if (it == g.hashes.end()) { if (g.hashes.empty() || t + 1800 > g.hashes.rbegin()->first) g.hashes[t] = h; if (g.hashes.size() > 64) g.hashes.erase(g.hashes.begin()); } else if (it->second != h && !g.outOfStep) { g.outOfStep = true; ++g.news; say("a match fell out of step at tick " + std::to_string(t)); } }
        const int now = tickOf(g), n = r.u8(); if (n > 3) { ++counters.bad; return; }
        for (int i = 0; i < n; ++i) {
            const int p = r.u8(); const uint32_t first = r.u32(); const size_t bytes = r.u16(); std::vector<PadInput> in; if (!decodeInputs(r, bytes, in, 600)) { ++counters.bad; return; }
            if (p > 3 || g.owner[p] != c.index || !g.person(p) || !g.running) continue; InputLog& log = g.log[p];
            for (size_t k = 0; k < in.size(); ++k) if (first + k == log.end() && (int)(first + k) <= now + kMostAhead) { log.push(in[k]); ++g.news; }
        }
    }
    void runMatch(Room& m) {
        Match& g = *m.match; bool all = true, any = false, allBack = true; int back = 0; for (Client* c : m.members) if (c && c->connected) { any = true; back += c->back; all &= c->loaded; allBack &= c->back; }
        if (any && (allBack || (g.over && g.firstBack && now_ - g.firstBack > 25000) || (g.outOfStep && now_ - g.made > 1000 && back > 0 && now_ - g.firstBack > 5000))) { endMatch(m); return; }
        if (back && !g.firstBack) g.firstBack = now_; if (!back) g.firstBack = 0;
        if (!g.running) { if (any && (all || now_ - g.made > 10000)) { g.running = true; g.start = now_ + 500; ++g.news; } }
        const int now = tickOf(g);
        for (int p = 0; p < 4; ++p) {
            if (g.owner[p] >= 0 && !g.person(p)) {      // a player who came back, once they have caught up
                Client* c = m.members[g.owner[p]]; if (c && c->connected && c->loaded && !c->back && now > 0) { bool caughtUp = true; for (int q = 0; q < 4; ++q) if (g.person(q)) caughtUp &= (int)c->ack[q] >= std::min(g.horizon, now - 90); if (caughtUp && g.changes[p].size() < 200) { const int t = std::max(now + 30, (int)g.log[p].end()); g.log[p].fillTo((uint32_t)t); g.changes[p].push_back({t, -1}); ++g.news; } }
            }
            if (g.person(p) && now - kFillBehind > (int)g.log[p].end()) { g.log[p].fillTo((uint32_t)(now - kFillBehind)); ++g.news; }   // nobody waits longer than this for a slow connection
        }
        int h = 1 << 30; for (int p = 0; p < 4; ++p) if (g.person(p)) h = std::min(h, (int)g.log[p].end()); if (h == 1 << 30) h = std::max(g.horizon, now); g.horizon = std::max(g.horizon, h);
        for (Client* c : m.members) if (c && c->connected && !c->back) sendGame(*c, g, now);
    }
    void endMatch(Room& m) { m.match.reset(); for (int i = 0; i < 4; ++i) if (Client* c = m.members[i]) { c->ready = c->back = false; if (!c->connected) { c->left = true; leaveRoom(*c, true); } } touch(m); lobbyChanged(); say("a match ended"); }

    void sendGame(Client& c, Match& g, int now) {
        const double since = now_ - c.gameSent; if (since < 7 || (since < 50 && c.newsSent == g.news && settled(c, g))) return;
        c.gameSent = now_; c.newsSent = g.news; int horizon = g.horizon; for (int p = 0; p < 4; ++p) if (g.changes[p].size() > c.seatAck[p] + 12u) horizon = std::min(horizon, g.changes[p][c.seatAck[p] + 12u].tick);   // never beyond a change this packet has no room for
        Writer w(Game); w.u32(g.id).u32(c.clock + (uint32_t)(now_ - c.clockAt)).u32((uint32_t)now).u16((uint32_t)(g.running ? std::fmod(std::max(0.0, now_ - g.start), kTickMs) * 1000 : 0)).u32((uint32_t)horizon).u8(g.outOfStep ? 1 : 0);
        for (int p = 0; p < 4; ++p) { const size_t n = std::min<size_t>(g.changes[p].size() - c.seatAck[p], 12); w.u8(c.seatAck[p]).u8((uint32_t)n); for (size_t i = 0; i < n; ++i) { const SeatChange& s = g.changes[p][c.seatAck[p] + i]; w.u32((uint32_t)s.tick).u8((uint8_t)s.level); } }
        for (int p = 0; p < 4; ++p) { const uint32_t end = g.log[p].end(); w.u32(c.ack[p]); const size_t at = w.b.size(); w.u16(0); encodeInputs(w, c.ack[p], end, 200, [&](uint32_t t) { return g.log[p].at(t); }); const size_t n = w.b.size() - at - 2; w.b[at] = (uint8_t)n; w.b[at + 1] = (uint8_t)(n >> 8); }
        out(c, w);
    }
    static bool settled(const Client& c, const Match& g) { for (int p = 0; p < 4; ++p) if (c.ack[p] < g.log[p].end()) return false; return true; }
    void sendState(Client& c) {
        c.dirty = false; c.stateSent = now_; Room* m = roomOf(c); Writer w(State); w.u16(c.rev).u16(c.cmdSeq).u8(c.cmdResult).u8(c.notice).u8(m ? m->match && !c.back ? 2 : 1 : 0);
        if (!m) {
            const int per = 30, pages = std::max(1, ((int)rooms_.size() + per - 1) / per), page = std::min<int>(c.page, pages - 1); int i = 0, n = std::min(per, (int)rooms_.size() - page * per); w.u16((uint32_t)config.maxRooms).u16((uint32_t)page).u16((uint32_t)pages).u8((uint32_t)std::max(0, n));
            for (auto& e : rooms_) { if (i >= page * per && i < page * per + per) { const Room& o = *e.second; int people = 0; for (auto& s : o.seats) people += s.kind == SeatInfo::Person; w.u16(o.id).u8((o.locked ? 1 : 0) | (o.match ? 2 : 0) | (o.rules.needsRom() ? 4 : 0) | (o.rules.team ? 8 : 0)).u8((uint32_t)people).text(o.name); } ++i; }
        } else {
            w.u16(m->id).u8((uint32_t)c.index).u8((uint32_t)m->host).u8(m->locked ? 1 : 0).text(m->name); uint8_t b[MatchRules::kBytes]; m->rules.write(b); w.bytes(b, sizeof b);
            for (const SeatInfo& s : m->seats) w.u8(s.kind).u8(s.member).u8(s.local).u8(s.level);
            for (int i = 0; i < 4; ++i) { const Client* o = m->members[i]; w.u8(o ? 1 | (o->ready ? 2 : 0) | (o->connected ? 4 : 0) | (o->content.rom ? 8 : 0) : 0); if (!o) continue; w.u16(o->ping).text(o->name);
                Address a = o->address; if (a.sameHost(c.address) && o->lan.valid()) a = o->lan; if (o->address.loopback() || c.address.loopback()) a = Address(); w.addr(a).u32(o->key); }   // direct connections; with the host's own game the server is already the shortest way
            w.u32(m->match ? m->match->id : 0).u32(m->match ? m->match->seed : 0); for (int p = 0; p < 4; ++p) w.u8(m->match ? (uint8_t)m->match->levels[p] : 0);
        }
        out(c, w);
    }
};

} } // namespace ccr::net
