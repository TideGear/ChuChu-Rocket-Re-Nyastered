// The online protocol: what is in the packets, shared by the server and the players. Everything read from the network goes through Reader, which never reads past the packet's end.
#pragma once
#include "net_match.hpp"
#include <cstdio>
#include <random>
#include <string>
namespace ccr { namespace net {

constexpr uint8_t kProtocol = 1;                        // changes with the packets
constexpr uint32_t kSimId = 0x730eeda6;                 // changes with the battle's rules: the golden test (net_golden_test) knows the right value
constexpr uint16_t kDefaultPort = 19784;
constexpr size_t kMaxPacket = 1200, kNameMax = 16;      // under every common MTU

enum Type : uint8_t { Info = 1, InfoReply, Hello, Challenge, Connect, Accept, Reject, Ping, Pong, Command, State, Input, Game, Direct, Bye };
enum Code : uint8_t { Ok = 0, BadVersion, ServerFull, TooManyHere, NoAnswer, LostConnection, RoomFull, WrongPassword, NoSuchRoom, Playing, NeedsRom, OtherBoards, Kicked, NotAllowed, SeatTaken, NotReady,
    TooManyRooms, OutOfStep, ServerClosed, BadAddress, NoNetwork, Banned, TooFast };
enum Cmd : uint8_t { CmdCreate = 1, CmdJoin, CmdLeave, CmdSeat, CmdComputer, CmdRules, CmdReady, CmdStart, CmdKick, CmdBack, CmdPage, CmdReport, CmdLetIn };
enum Reason : uint8_t { BadName = 0, Spoiling, SomethingElse, Reasons };   // of a report

// ---- SHA-256 (FIPS 180-4): address cookies and room passwords
inline std::array<uint8_t, 32> sha256(const std::vector<uint8_t>& in) {
    static const uint32_t K[64] = {0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
        0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::vector<uint8_t> m = in; const uint64_t bits = (uint64_t)in.size() * 8; m.push_back(0x80); while (m.size() % 64 != 56) m.push_back(0); for (int i = 7; i >= 0; --i) m.push_back((uint8_t)(bits >> (8 * i)));
    auto rr = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (size_t o = 0; o < m.size(); o += 64) {
        uint32_t w[64]; for (int i = 0; i < 16; ++i) w[i] = (uint32_t)m[o + 4 * i] << 24 | (uint32_t)m[o + 4 * i + 1] << 16 | (uint32_t)m[o + 4 * i + 2] << 8 | m[o + 4 * i + 3];
        for (int i = 16; i < 64; ++i) w[i] = w[i - 16] + (rr(w[i - 15], 7) ^ rr(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 7] + (rr(w[i - 2], 17) ^ rr(w[i - 2], 19) ^ (w[i - 2] >> 10));
        uint32_t a[8]; memcpy(a, h, sizeof a);
        for (int i = 0; i < 64; ++i) { const uint32_t t1 = a[7] + (rr(a[4], 6) ^ rr(a[4], 11) ^ rr(a[4], 25)) + ((a[4] & a[5]) ^ (~a[4] & a[6])) + K[i] + w[i], t2 = (rr(a[0], 2) ^ rr(a[0], 13) ^ rr(a[0], 22)) + ((a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]));
            for (int k = 7; k > 0; --k) a[k] = a[k - 1]; a[4] += t1; a[0] = t1 + t2; }
        for (int i = 0; i < 8; ++i) h[i] += a[i];
    }
    std::array<uint8_t, 32> r; for (int i = 0; i < 32; ++i) r[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4))); return r;
}
using Digest = std::array<uint8_t, 32>;
inline uint64_t random64() { static thread_local std::random_device rd; uint64_t v = 0; while (!v) v = (uint64_t)rd() << 32 ^ rd(); return v; }

struct Address {                                        // IPv6, with IPv4 as ::ffff:a.b.c.d
    uint8_t ip[16] = {}; uint16_t port = 0;
    bool operator==(const Address& o) const { return port == o.port && !memcmp(ip, o.ip, 16); }
    bool sameHost(const Address& o) const { return !memcmp(ip, o.ip, 16); }
    bool v4() const { static const uint8_t k[12] = {0,0,0,0,0,0,0,0,0,0,255,255}; return !memcmp(ip, k, 12); }
    bool loopback() const { static const uint8_t k[16] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1}; return v4() ? ip[12] == 127 : !memcmp(ip, k, 16); }
    bool valid() const { static const uint8_t z[16] = {}; return port && memcmp(ip, z, 16) && !(v4() && (ip[12] == 0 || ip[12] >= 224)) && ip[0] != 0xff; }
    static Address of4(uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint16_t port) { Address r; r.ip[10] = r.ip[11] = 255; r.ip[12] = a; r.ip[13] = b; r.ip[14] = c; r.ip[15] = d; r.port = port; return r; }
};

struct Writer {
    std::vector<uint8_t> b;
    Writer() = default;
    explicit Writer(Type t) { b = {'C', 'R', kProtocol, (uint8_t)t}; }
    Writer& u8(uint32_t v) { b.push_back((uint8_t)v); return *this; }
    Writer& u16(uint32_t v) { return u8(v).u8(v >> 8); }
    Writer& u32(uint32_t v) { return u16(v).u16(v >> 16); }
    Writer& u64(uint64_t v) { return u32((uint32_t)v).u32((uint32_t)(v >> 32)); }
    Writer& bytes(const void* p, size_t n) { const uint8_t* q = (const uint8_t*)p; b.insert(b.end(), q, q + n); return *this; }
    Writer& text(const std::string& s) { const size_t n = std::min(s.size(), kNameMax); u8((uint32_t)n); return bytes(s.data(), n); }
    Writer& addr(const Address& a) { bytes(a.ip, 16); return u16(a.port); }
    void pad(size_t n) { while (b.size() < n) b.push_back(0); }
};
struct Reader {
    const uint8_t* p; size_t n, at = 0; bool ok = true;
    Reader(const uint8_t* d, size_t size) : p(d), n(size) {}
    bool need(size_t k) { if (!ok || n - at < k) ok = false; return ok; }
    size_t left() const { return ok ? n - at : 0; }
    uint8_t u8() { return need(1) ? p[at++] : (uint8_t)0; }
    uint16_t u16() { const uint16_t a = u8(); return (uint16_t)(a | u8() << 8); }
    uint32_t u32() { const uint32_t a = u16(); return a | (uint32_t)u16() << 16; }
    uint64_t u64() { const uint64_t a = u32(); return a | (uint64_t)u32() << 32; }
    bool bytes(void* d, size_t k) { if (!need(k)) { memset(d, 0, k); return false; } memcpy(d, p + at, k); at += k; return true; }
    std::string text() { const size_t k = u8(); if (k > kNameMax) ok = false; std::string s; for (size_t i = 0; i < k; ++i) { const char c = (char)u8(); if (ok && c >= 32 && c < 127) s += c; } return s; }   // printable ASCII, which the games' fonts have
    Address addr() { Address a; bytes(a.ip, 16); a.port = u16(); return a; }
    static int typeOf(const uint8_t* d, size_t n) { return n >= 4 && n <= 1500 && d[0] == 'C' && d[1] == 'R' ? (d[2] == kProtocol ? d[3] : d[3] == Hello || d[3] == Info ? 0x100 + d[3] : 0) : 0; }   // 0x100: another version says hello
};

// Inputs in a packet, ticks in a row: 0x80 | n = the tick before held for n + 1 more ticks; otherwise the 4 bytes of a PadInput (its flags never use bit 7).
template<class At> uint32_t encodeInputs(Writer& w, uint32_t first, uint32_t end, size_t room, At at) {   // returns the tick after the last one that fitted
    PadInput prev; uint32_t t = first; const size_t start = w.b.size();
    while (t < end) {
        uint32_t run = 0; const PadInput h = prev.held(); while (run < 128 && t + run < end && at(t + run) == h) ++run;
        if (w.b.size() - start + 4 > room) break;
        if (run) { w.u8(0x80 | (run - 1)); t += run; prev = h; } else { prev = at(t++).sane(); w.u8(prev.flags).u8(prev.cell).u8(prev.px).u8(prev.py); }
    }
    return t;
}
inline bool decodeInputs(Reader& r, size_t bytes, std::vector<PadInput>& out, size_t most = 1u << 17) {
    out.clear(); if (!r.need(bytes)) return false; const size_t end = r.at + bytes; PadInput prev;
    while (r.at < end) {
        const uint8_t f = r.u8();
        if (f & 0x80) { prev = prev.held(); const size_t n = (f & 127) + 1u; if (out.size() + n > most) return r.ok = false; out.insert(out.end(), n, prev); }
        else { if (end - r.at < 3 || out.size() >= most) return r.ok = false; prev.flags = f; prev.cell = r.u8(); prev.px = r.u8(); prev.py = r.u8(); prev = prev.sane(); out.push_back(prev); }
    }
    return r.ok;
}

class InputLog {                                        // one seat's committed inputs since the match began; old ones keep only their actions, so a whole match stays small
public:
    uint32_t end() const { return base_ + (uint32_t)recent_.size(); }
    void push(const PadInput& in) { recent_.push_back(in); if (recent_.size() > 1200) { for (int i = 0; i < 600; ++i) { const PadInput& r = recent_[i]; if (r.flags & (PadInput::Arrow | PadInput::Ok)) { PadInput k = r; k.flags &= 7 | PadInput::Ok; k.px = k.py = 0; old_.push_back({base_ + (uint32_t)i, k}); } } recent_.erase(recent_.begin(), recent_.begin() + 600); base_ += 600; } }
    void fillTo(uint32_t t) { while (end() < t) push(recent_.empty() ? PadInput() : recent_.back().held()); }
    PadInput at(uint32_t t) const { if (t >= base_) return t < end() ? recent_[t - base_] : PadInput(); auto i = std::lower_bound(old_.begin(), old_.end(), t, [](const Old& o, uint32_t v) { return o.tick < v; }); return i != old_.end() && i->tick == t ? i->in : PadInput(); }
    size_t actions() const { return old_.size(); }
private:
    struct Old { uint32_t tick; PadInput in; }; uint32_t base_ = 0; std::deque<PadInput> recent_; std::vector<Old> old_;
};

struct Content { bool rom = false; uint32_t boards = 0, gbaBoards = 0; };   // what this player's game files allow; hashes of the board sets, which must be the same for everyone
inline uint32_t boardsHash(const MatchBoards& b) { uint32_t h = 2166136261u; auto mix = [&h](const uint8_t* p, size_t n) { for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 16777619u; }; for (const Stage& s : b) { mix(s.tiles, sizeof s.tiles); mix(s.hw, sizeof s.hw); mix(s.vw, sizeof s.vw); } return b.empty() ? 0 : h; }
inline Digest passwordHash(const std::string& password) { std::vector<uint8_t> v; const std::string s = "ChuChu Rocket! room:" + password; v.assign(s.begin(), s.end()); return sha256(v); }
inline Digest passwordProof(const Digest& hash, uint64_t token) { std::vector<uint8_t> v(hash.begin(), hash.end()); for (int i = 0; i < 8; ++i) v.push_back((uint8_t)(token >> (8 * i))); return sha256(v); }

// Who a player is, without accounts: each device makes up a secret once and shows servers a hash of it (PlayerId), and servers show other players a hash of that (Who). Blocks, bans and reports go
// by it. Nobody can pass for somebody else with what other players see, but a new secret makes a new player: a server's bans therefore cover the address for a time as well.
using PlayerId = std::array<uint8_t, 16>; using Who = uint64_t;
inline PlayerId playerId(const std::string& secret) { const std::string s = "ccr player:" + secret; const Digest d = sha256(std::vector<uint8_t>(s.begin(), s.end())); PlayerId r; memcpy(r.data(), d.data(), 16); return r; }
inline Who whoIs(const PlayerId& id) { const Digest d = sha256(std::vector<uint8_t>(id.begin(), id.end())); Who w = 0; for (int i = 0; i < 8; ++i) w |= (Who)d[i] << (8 * i); return w ? w : 1; }

struct RoomLine { std::vector<uint32_t> who;   // the low halves of the people's Who, to warn of blocked ones
     uint16_t id = 0; uint8_t people = 0, seats = 4; bool locked = false, playing = false, rom = false, team = false; std::string name; };
struct SeatInfo { enum Kind : uint8_t { Open = 0, Person = 1, Computer = 2 }; uint8_t kind = Open, member = 0, local = 0, level = 3; };   // an open seat is played by a computer of `level` when the match starts
struct MemberInfo { bool here = false, ready = false, connected = false, rom = false; uint16_t ping = 0; std::string name; Address address; uint32_t key = 0; Who who = 0; };
struct RoomInfo { uint16_t id = 0; uint8_t me = 0, host = 0; bool locked = false; std::string name; MatchRules rules; SeatInfo seats[4]; MemberInfo members[4]; uint32_t match = 0, seed = 0; int8_t levels[4] = {-1, -1, -1, -1}; };

} } // namespace ccr::net
