// The player's side of online play: finds its way into a server, a room and a match, keeps the match clock, and feeds the rollback session. No sockets here (see net_socket.hpp).
#pragma once
#include "net_proto.hpp"
#include "net_words.hpp"
#include <map>
namespace ccr { namespace net {

class Client {
public:
    enum Where { Idle, Connecting, Lobby, InRoom, InMatch, Failed };
    std::function<void(const Address&, const std::vector<uint8_t>&)> send;
    std::function<void(int, uint32_t)> onHash;          // tests
    std::string name; Content content; PlayerId id{}; Address lan;     // lan: this device's own address in its network, for a direct connection to a neighbour
    const MatchBoards *boards = nullptr, *gbaBoards = nullptr;
    bool direct = true;                                 // send inputs straight to the other players as well as through the server
    bool hide = false;                                  // the other players never get this device's address (the server always sees it): everything goes through the server
    bool takesReports = false, relayOnly = false;       // what the server said about itself
    int delay = 2;                                      // an own arrow takes effect this many ticks after the frame it was made in (it lands on the third tick)

    Where where = Idle; Code failure = Ok, answer = Ok, notice = Ok; bool answered = false, reconnecting = false;   // answer: the server's reply to the last command
    std::vector<RoomLine> rooms; int page = 0, pages = 1, roomLimit = 0; bool listed = false; RoomInfo room; RollbackSession session; bool matchOn = false, outOfStep = false, loaded = false;
    // roomLimit: 1 = a game somebody hosts at home; listed: the server's list has arrived
    int matchSerial = 0;                                // a new number for every match started or rejoined
    uint64_t token = 0; Address server;
    struct Stats { int stalls = 0, worstStall = 0, sent = 0, got = 0, directHits = 0, bad = 0; } stats;

    void connect(const Address& to, double now, uint64_t resume = 0) { reset(); server = to; token = 0; resume_ = resume; nonce_ = random64(); where = Connecting; began_ = now; sent_ = -1e9; lastHeard_ = now; }
    void disconnect(double now) { if (token) for (int i = 0; i < 3; ++i) { Writer w = head(Bye, now); out(server, w); } reset(); where = Idle; }
    double ping() const { return rtt_; }
    bool waiting() const { return stall_ > 6; }          // the others have not been heard for long: the match stands still
    double lastHeard(double now) const { return now - lastHeard_; }
    bool isLocal(int seat) const { return room.seats[seat].kind == SeatInfo::Person && room.seats[seat].member == room.me; }
    int localIndex(int seat) const { return isLocal(seat) ? room.seats[seat].local : -1; }

    // ---- commands; `answered` turns true when the server has replied with `answer`
    void create(const std::string& roomName, const std::string& password, const MatchRules& rules, int people) { Writer w; w.u8(CmdCreate).text(roomName).u8(!password.empty()); const Digest d = passwordHash(password); w.bytes(d.data(), 32); uint8_t b[MatchRules::kBytes]; rules.write(b); w.bytes(b, sizeof b).u8((uint32_t)people); push(w); }
    void join(uint16_t id, const std::string& password, int people) { Writer w; const Digest d = passwordProof(passwordHash(password), token); w.u8(CmdJoin).u16(id).bytes(d.data(), 32).u8((uint32_t)people); push(w); }
    void leave() { Writer w; push(w.u8(CmdLeave)); }
    void takeSeat(int local, int seat) { Writer w; push(w.u8(CmdSeat).u8((uint32_t)local).u8((uint32_t)seat)); }
    void setComputer(int seat, bool on, int level) { Writer w; push(w.u8(CmdComputer).u8((uint32_t)seat).u8(on).u8((uint32_t)level)); }
    void setRules(const MatchRules& r) { Writer w; w.u8(CmdRules); uint8_t b[MatchRules::kBytes]; r.write(b); push(w.bytes(b, sizeof b)); }
    void setReady(bool on) { Writer w; push(w.u8(CmdReady).u8(on)); }
    void start() { Writer w; push(w.u8(CmdStart)); }
    void kick(int member, bool keepOut = false) { Writer w; push(w.u8(CmdKick).u8((uint32_t)member).u8(keepOut)); }
    void letIn(Who who) { Writer w; push(w.u8(CmdLetIn).u64(who)); }
    void report(Who who, Reason why) { Writer w; push(w.u8(CmdReport).u64(who).u8(why)); }
    void intoMatch() { Writer w; push(w.u8(CmdBack).u8(0)); left_ = 0; }   // back into the running match one has left
    void backToRoom() { Writer w; push(w.u8(CmdBack).u8(session.confirmed.phase == BattleMatch::MatchOver ? 2 : 1)); left_ = room.match; matchOn = false; if (where == InMatch) where = InRoom; }
    void showPage(int p) { Writer w; push(w.u8(CmdPage).u16((uint32_t)p)); }
    bool busy() const { return !commands_.empty(); }

    void receive(const Address& from, const uint8_t* d, size_t n, double now) {
        const int type = Reader::typeOf(d, n); Reader r(d + (n >= 4 ? 4 : 0), n >= 4 ? n - 4 : 0); if (type <= 0 || type >= 0x100) { if (n >= 4 && from == server && where == Connecting && d[0] == 'C' && d[1] == 'R' && d[2] != kProtocol) fail(BadVersion); return; }
        if (type == Direct) { onDirect(from, r); return; }
        if (!(from == server) || where == Idle || where == Failed) return;
        ++stats.got;
        if (type == Reject) { const uint64_t nonce = r.u64(); const Code c = (Code)r.u8(); if (r.ok && (nonce == nonce_ || c == ServerClosed || (nonce == 0 && token == 0))) fail(c); return; }
        if (type == Challenge) { if (r.u64() != nonce_ || !r.bytes(cookie_, 16) || token) return; haveCookie_ = true; sent_ = -1e9; lastHeard_ = now; return; }
        if (type == Accept) { const uint64_t nonce = r.u64(), t = r.u64(); r.addr(); const uint8_t about = r.u8(); if (!r.ok || nonce != nonce_ || token) return; const bool same = resume_ == t; token = t; takesReports = about & 1; relayOnly = about & 2; reconnecting = false; lastHeard_ = now; if (!same) { commands_.clear(); room = RoomInfo(); matchOn = false; } seq_ = 0; ackRev_ = 0; if (where == Connecting) where = Lobby; return; }
        if (!token) return;
        lastHeard_ = now;
        if (type == Pong) { echo(r.u32(), now); }
        else if (type == State) onState(r, now);
        else if (type == Game) onGame(r, now);
    }

    // One pass per 1/60 s. `pad(local, tick)` gives this device's players' input. Returns how many ticks the match moved.
    template<class Pad> int frame(double now, Pad pad) {
        if (where == Idle || where == Failed) return 0;
        if (token && now - lastHeard_ > 5000) { resume_ = token; token = 0; reconnecting = true; nonce_ = random64(); haveCookie_ = false; began_ = now; sent_ = -1e9; }   // the line broke: try to come back with the same seat
        if (!token) {
            if (now - began_ > (reconnecting ? 40000 : 8000)) { fail(reconnecting ? LostConnection : NoAnswer); return 0; }
            if (now - sent_ > 400) { sent_ = now; Writer w(haveCookie_ ? Connect : Hello); w.u64(nonce_); if (haveCookie_) { w.bytes(cookie_, 16).u64(resume_).u8((content.rom ? 1 : 0) | (hide ? 2 : 0)).u32(content.boards).u32(content.gbaBoards).text(name).addr(hide ? Address() : lan).bytes(id.data(), id.size()); } else w.u32(kSimId); w.pad(64); out(server, w); }
        } else {
            if (!commands_.empty() && now - commandSent_ > 200 + rtt_) { commandSent_ = now; Writer w = head(Command, now); w.u16(seq_ + 1u).bytes(commands_.front().data(), commands_.front().size()); out(server, w); }
            if (now - pinged_ > (matchOn ? 1000 : 250)) { pinged_ = now; Writer w = head(Ping, now); out(server, w); }
        }
        return matchOn ? play(now, pad) : 0;
    }

private:
    uint64_t resume_ = 0, nonce_ = 0; uint8_t cookie_[16] = {}; bool haveCookie_ = false; double began_ = 0, sent_ = 0, lastHeard_ = 0, pinged_ = 0, commandSent_ = -1e9, rtt_ = 0; uint16_t seq_ = 0, ackRev_ = 0; std::deque<std::vector<uint8_t>> commands_;
    uint32_t left_ = 0; std::vector<std::pair<uint32_t, uint32_t>> hashes_; int stall_ = 0; bool clockSet_ = false;
    struct Sample { double at, rtt, offset; }; std::deque<Sample> samples_; double offset_ = 0;   // server tick = now / tick + offset

    void reset() { rooms.clear(); room = RoomInfo(); matchOn = false; outOfStep = false; reconnecting = false; answered = false; failure = answer = notice = Ok; token = 0; resume_ = 0; haveCookie_ = false; commands_.clear(); seq_ = ackRev_ = 0; left_ = 0; samples_.clear(); rtt_ = 0; page = 0; pages = 1; roomLimit = 0; listed = false; }
    NameFilter words_; std::map<std::string, bool> known_;
    std::string shown(const std::string& s, const char* instead) { auto i = known_.find(s); if (i == known_.end()) { if (known_.size() > 200) known_.clear(); i = known_.emplace(s, words_.bad(s)).first; } return i->second ? instead : s; }   // a server that lets bad names through changes nothing here
    void fail(Code c) { failure = c; where = Failed; matchOn = false; token = 0; }
    void out(const Address& a, const Writer& w) { ++stats.sent; if (send) send(a, w.b); }
    static uint32_t ms(double now) { return (uint32_t)(int64_t)now; }
    Writer head(Type t, double now) const { Writer w(t); w.u64(token).u32(ms(now)).u16(ackRev_).u16((uint32_t)std::min(9999.0, rtt_)); return w; }
    void push(const Writer& w) { answered = false; commands_.push_back(w.b); commandSent_ = -1e9; }
    void echo(uint32_t sent, double now) { const double t = (double)(int32_t)(ms(now) - sent); if (t < 0 || t > 5000) return; rtt_ = rtt_ == 0 ? t : rtt_ + (t - rtt_) * 0.1; }

    void onState(Reader& r, double now) {
        const uint16_t rev = r.u16(), cmd = r.u16(); const Code result = (Code)r.u8(), note = (Code)r.u8(); const int place = r.u8(); if (!r.ok) { ++stats.bad; return; }
        if (rev == ackRev_ || (int16_t)(rev - ackRev_) < 0) { if (ackRev_) return; }
        RoomInfo n; std::vector<RoomLine> list; int pg = 0, pgs = 1, most = 0;
        if (!place) { most = r.u16(); pg = r.u16(); pgs = r.u16(); const int k = r.u8(); for (int i = 0; i < k && r.ok; ++i) { RoomLine l; l.id = r.u16(); const int f = r.u8(); l.locked = f & 1; l.playing = f & 2; l.rom = f & 4; l.team = f & 8; l.people = r.u8(); const int who = f >> 4 & 7; if (who > 4) r.ok = false; for (int j = 0; j < who && r.ok; ++j) l.who.push_back(r.u32()); l.name = shown(r.text(), "ChuChu Rocket!"); list.push_back(l); } }
        else {
            n.id = r.u16(); n.me = r.u8(); n.host = r.u8(); n.locked = r.u8() != 0; n.name = shown(r.text(), "ChuChu Rocket!"); uint8_t b[MatchRules::kBytes]; r.bytes(b, sizeof b); n.rules.read(b);
            for (SeatInfo& s : n.seats) { s.kind = r.u8(); s.member = r.u8(); s.local = r.u8(); s.level = r.u8(); if (s.kind > 2 || s.member > 3 || s.local > 2 || s.level > 4) r.ok = false; }
            for (MemberInfo& m : n.members) { const int f = r.u8(); m.here = f & 1; m.ready = f & 2; m.connected = f & 4; m.rom = f & 8; if (!m.here) continue; m.ping = r.u16(); m.name = shown(r.text(), "Player"); m.address = r.addr(); m.key = r.u32(); m.who = r.u64(); }
            n.match = r.u32(); n.seed = r.u32(); for (int8_t& l : n.levels) { l = (int8_t)r.u8(); if (l < -1 || l > 4) r.ok = false; } if (n.me > 3 || n.host > 3) r.ok = false;
        }
        if (!r.ok) { ++stats.bad; return; }
        ackRev_ = rev; notice = note; if (!commands_.empty() && cmd == (uint16_t)(seq_ + 1u)) { ++seq_; commands_.pop_front(); commandSent_ = -1e9; answer = result; answered = true; }
        if (!place) { rooms = list; page = pg; pages = pgs; roomLimit = most; listed = true; room = RoomInfo(); matchOn = false; where = Lobby; return; }
        const bool fresh = n.match && n.match != room.match; room = n; if (!n.match) { left_ = 0; if (matchOn) matchOn = false; }
        if (n.match && place == 2 && n.match != left_ && (fresh || !matchOn)) beginMatch(now);
        where = matchOn ? InMatch : InRoom;
    }
    void beginMatch(double) {
        const MatchBoards* b = room.rules.gbaBoards ? gbaBoards : boards; if (!b || b->empty()) { fail(OtherBoards); return; }
        bool mine[4]; int lv[4]; for (int p = 0; p < 4; ++p) { mine[p] = isLocal(p); lv[p] = room.levels[p]; }
        session.start(b, room.rules, lv, room.seed, mine); session.onHash = [this](int t, uint32_t h) { if (onHash) onHash(t, h); hashes_.push_back({(uint32_t)t, h}); if (hashes_.size() > 4) hashes_.erase(hashes_.begin()); };
        hashes_.clear(); samples_.clear(); clockSet_ = false; matchOn = true; outOfStep = false; loaded = true; stall_ = 0; ++matchSerial;
    }
    void onGame(Reader& r, double now) {
        const uint32_t id = r.u32(), clock = r.u32(); const int tick = (int)r.u32(); const double part = r.u16() / 1000.0; const int horizon = (int)r.u32(); const bool bad = r.u8() != 0; if (!r.ok) { ++stats.bad; return; }
        if (!matchOn || id != room.match) return; echo(clock, now);
        for (int p = 0; p < 4; ++p) { const int first = r.u8(), n = r.u8(); if (n > 12) { r.ok = false; } for (int i = 0; i < n && r.ok; ++i) { SeatChange c; c.tick = (int)r.u32(); c.level = (int8_t)r.u8(); if (r.ok && c.level >= -1 && c.level <= 4 && c.tick >= 0) session.addSeatChange(p, (size_t)(first + i), c); } }
        std::vector<PadInput> in; for (int p = 0; p < 4 && r.ok; ++p) { const uint32_t first = r.u32(); const size_t n = r.u16(); if (decodeInputs(r, n, in, 1u << 16)) session.addCommitted(p, first, in.data(), (int)in.size()); }
        if (!r.ok) { ++stats.bad; return; }
        if (tick > -1000) {                             // the match clock: the packet that travelled fastest in the last seconds is the most exact
            const double t = (double)(int32_t)(ms(now) - clock); samples_.push_back({now, std::max(0.0, t), tick + (part + t / 2 - now) * 60 / 1000}); while (samples_.size() > 1 && now - samples_.front().at > 2000) samples_.pop_front();
            const Sample* best = &samples_.back(); for (const Sample& s : samples_) if (s.rtt < best->rtt) best = &s; offset_ = clockSet_ ? offset_ + std::max(-0.1, std::min(0.1, best->offset - offset_)) : best->offset; if (std::fabs(best->offset - offset_) > 30) offset_ = best->offset; clockSet_ = true;
        }
        session.horizon = std::max(session.horizon, horizon); outOfStep |= bad;
    }
    void onDirect(const Address&, Reader& r) {
        const uint32_t id = r.u32(), key = r.u32(); if (!r.ok || !matchOn || id != room.match) return; int member = -1; for (int i = 0; i < 4; ++i) if (room.members[i].here && i != room.me && room.members[i].key == key) member = i; if (member < 0) { ++stats.bad; return; }
        const int n = r.u8(); std::vector<PadInput> in; for (int i = 0; i < n && i < 3; ++i) { const int p = r.u8(); const uint32_t first = r.u32(); const size_t bytes = r.u16(); if (!decodeInputs(r, bytes, in, 600)) { ++stats.bad; return; }
            if (p < 4 && room.seats[p].kind == SeatInfo::Person && room.seats[p].member == member && first < (uint32_t)session.predicted.tick + 200u) { session.addDirect(p, first, in.data(), (int)in.size()); ++stats.directHits; } }
    }
    template<class Pad> int play(double now, Pad pad) {
        session.confirm(); int moved = 0;
        if (clockSet_ && !(session.confirmed.phase == BattleMatch::MatchOver)) {
            const double target = now * 60 / 1000 + offset_, behind = target - session.predicted.tick; int steps = behind < -1.5 || target < 0 ? 0 : behind > 40 ? 40 : behind > 12 ? 4 : behind > 1.5 ? 2 : 1;
            for (; steps > 0; --steps) {
                if (!session.canAdvance()) break; const uint32_t t = (uint32_t)session.predicted.tick;
                for (int p = 0; p < 4; ++p) if (session.local[p]) while (session.ownEnd(p) <= t + (uint32_t)delay) { if (!session.person(p, (int)session.ownEnd(p))) { if (session.ownEnd(p) >= session.committed(p)) session.addOwn(p, PadInput()); continue; } session.addOwn(p, behind > 12 ? PadInput() : pad(localIndex(p), (int)session.ownEnd(p)));   // nothing is read while a returning game replays the past
                    }
                session.advance(); ++moved;
            }
            if (!moved && behind > 1.5) { ++stall_; if (stall_ == 1) ++stats.stalls; stats.worstStall = std::max(stats.worstStall, stall_); } else if (moved) stall_ = 0;
        }
        if (token) {
            Writer w = head(Input, now); w.u32(room.match).u8(loaded); for (int p = 0; p < 4; ++p) w.u32(session.committed(p)); for (int p = 0; p < 4; ++p) w.u8((uint32_t)session.seatChanges(p)); w.u8((uint32_t)hashes_.size()); for (auto& h : hashes_) w.u32(h.first).u32(h.second);
            Writer own; int n = 0; for (int p = 0; p < 4; ++p) if (session.local[p]) { const uint32_t first = session.committed(p), end = std::max(first, session.ownEnd(p)); ++n; own.u8((uint32_t)p).u32(first); const size_t at = own.b.size(); own.u16(0); encodeInputs(own, first, end, 300, [&](uint32_t t) { return session.ownAt(p, t); }); const size_t k = own.b.size() - at - 2; own.b[at] = (uint8_t)k; own.b[at + 1] = (uint8_t)(k >> 8); }
            w.u8((uint32_t)n).bytes(own.b.data(), own.b.size()); out(server, w);
            if (direct && !hide && n) for (int i = 0; i < 4; ++i) { const MemberInfo& m = room.members[i]; if (i == room.me || !m.here || !m.connected || !m.address.valid()) continue; Writer d(Direct); d.u32(room.match).u32(room.members[room.me].key).u8((uint32_t)n).bytes(own.b.data(), own.b.size()); out(m.address, d); }
        }
        return moved;
    }
};

} } // namespace ccr::net
