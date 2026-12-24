// Real sockets for the online code: UDP over IPv6 and IPv4 at once, looking up names without blocking, finding games in the same network, and a server running in its own thread.
#pragma once
#include "net_client.hpp"
#include "net_server.hpp"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <map>
#include <mutex>
#include <thread>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
namespace ccr { namespace net {
#ifdef _WIN32
using Sock = SOCKET; constexpr Sock kNoSock = INVALID_SOCKET; using SockLen = int;
inline void closeSock(Sock s) { closesocket(s); }
inline void nonBlocking(Sock s) { u_long on = 1; ioctlsocket(s, FIONBIO, &on); }
inline bool netStart() { static const bool ok = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }(); return ok; }
#else
using Sock = int; constexpr Sock kNoSock = -1; using SockLen = socklen_t;
inline void closeSock(Sock s) { ::close(s); }
inline void nonBlocking(Sock s) { fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK); }
inline bool netStart() { return true; }
#endif
inline double clockMs() { static const auto t0 = std::chrono::steady_clock::now(); return 1000.0 + std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }

inline Address fromSock(const sockaddr_storage& s) {
    Address a; if (s.ss_family == AF_INET) { const auto& v = (const sockaddr_in&)s; const uint8_t* b = (const uint8_t*)&v.sin_addr; return Address::of4(b[0], b[1], b[2], b[3], ntohs(v.sin_port)); }
    if (s.ss_family == AF_INET6) { const auto& v = (const sockaddr_in6&)s; memcpy(a.ip, &v.sin6_addr, 16); a.port = ntohs(v.sin6_port); } return a;
}
inline SockLen toSock(const Address& a, bool v6, sockaddr_storage& s) {
    memset(&s, 0, sizeof s); if (v6) { auto& v = (sockaddr_in6&)s; v.sin6_family = AF_INET6; memcpy(&v.sin6_addr, a.ip, 16); v.sin6_port = htons(a.port); return sizeof v; }
    auto& v = (sockaddr_in&)s; v.sin_family = AF_INET; memcpy(&v.sin_addr, a.ip + 12, 4); v.sin_port = htons(a.port); return sizeof v;
}
inline std::string addressText(const Address& a, bool port = true) {   // for the screens only, never the log
    char b[64] = ""; if (a.v4()) snprintf(b, sizeof b, "%d.%d.%d.%d", a.ip[12], a.ip[13], a.ip[14], a.ip[15]); else { in6_addr v; memcpy(&v, a.ip, 16); char t[48] = ""; inet_ntop(AF_INET6, &v, t, sizeof t); snprintf(b, sizeof b, port ? "[%s]" : "%s", t); }
    return port ? std::string(b) + ":" + std::to_string(a.port) : std::string(b);
}

// This device's connections that reach a network of their own (Wi-Fi, cable; not a VPN). Only Linux and Android need them: elsewhere the list is empty.
struct NetCard { unsigned index = 0; uint8_t ip[4] = {}, mask[4] = {}; bool holds(const Address& a) const { for (int i = 0; i < 4; ++i) if ((a.ip[12 + i] ^ ip[i]) & mask[i]) return false; return a.v4(); } };
inline std::vector<NetCard> netCards() {
    std::vector<NetCard> r;
#ifdef __linux__
    ifaddrs* list = nullptr; if (getifaddrs(&list) != 0) return r;
    for (ifaddrs* a = list; a; a = a->ifa_next) if (a->ifa_addr && a->ifa_netmask && a->ifa_addr->sa_family == AF_INET && (a->ifa_flags & IFF_UP) && (a->ifa_flags & IFF_BROADCAST) && !(a->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT))) {
        NetCard c; c.index = if_nametoindex(a->ifa_name); memcpy(c.ip, &((const sockaddr_in*)a->ifa_addr)->sin_addr, 4); memcpy(c.mask, &((const sockaddr_in*)a->ifa_netmask)->sin_addr, 4); if (c.index) r.push_back(c); }
    freeifaddrs(list);
#endif
    return r;
}

class Udp {
public:
    Udp() = default; Udp(const Udp&) = delete; Udp& operator=(const Udp&) = delete; ~Udp() { close(); }
    uint16_t open(uint16_t port, bool loopbackOnly = false, bool wantV6 = true) {   // the port in use, 0 = failed
        close(); if (!netStart()) return 0;
        for (int v6 = wantV6 && !loopbackOnly ? 1 : 0; v6 >= 0; --v6) {
            s_ = socket(v6 ? AF_INET6 : AF_INET, SOCK_DGRAM, IPPROTO_UDP); if (s_ == kNoSock) continue; v6_ = v6 != 0; nonBlocking(s_);
            if (v6) { int off = 0; if (setsockopt(s_, IPPROTO_IPV6, IPV6_V6ONLY, (const char*)&off, sizeof off) != 0) { close(); continue; } }
            int size = 1 << 20; setsockopt(s_, SOL_SOCKET, SO_RCVBUF, (const char*)&size, sizeof size); setsockopt(s_, SOL_SOCKET, SO_SNDBUF, (const char*)&size, sizeof size);
#ifdef _WIN32
            BOOL no = FALSE; DWORD got = 0; WSAIoctl(s_, _WSAIOW(IOC_VENDOR, 12), &no, sizeof no, nullptr, 0, &got, nullptr, nullptr);   // SIO_UDP_CONNRESET: a closed port elsewhere must not make our reads fail
#endif
#ifdef __linux__
            int on = 1; if (v6) setsockopt(s_, IPPROTO_IPV6, IPV6_RECVPKTINFO, &on, sizeof on); else setsockopt(s_, IPPROTO_IP, IP_PKTINFO, &on, sizeof on);
#endif
            sockaddr_storage a; Address any; if (loopbackOnly) any = Address::of4(127, 0, 0, 1, port); else if (!v6) any = Address::of4(0, 0, 0, 0, port); any.port = port; const SockLen n = toSock(any, v6_, a);
            if (bind(s_, (sockaddr*)&a, n) == 0) { sockaddr_storage b; SockLen k = sizeof b; if (getsockname(s_, (sockaddr*)&b, &k) == 0) return port_ = fromSock(b).port; } close();
        }
        return 0;
    }
    void close() {
        if (s_ != kNoSock) closeSock(s_); s_ = kNoSock; port_ = 0;
#ifdef __linux__
        ways_.clear();
#endif
    }
    bool good() const { return s_ != kNoSock; }
    uint16_t port() const { return port_; }
    void send(const Address& to, const std::vector<uint8_t>& d) { if (s_ == kNoSock || (!v6_ && !to.v4())) return;
#ifdef __linux__
        if (sendAlong(to, d)) return;
#endif
        sockaddr_storage a; const SockLen n = toSock(to, v6_, a); sendto(s_, (const char*)d.data(), (int)d.size(), 0, (sockaddr*)&a, n); }
#ifdef __linux__
    int receive(uint8_t* buffer, int size, Address& from) {
        if (s_ == kNoSock) return -1; sockaddr_storage a; iovec v{buffer, (size_t)size}; alignas(cmsghdr) char c[256]; msghdr m{}; m.msg_name = &a; m.msg_namelen = sizeof a; m.msg_iov = &v; m.msg_iovlen = 1; m.msg_control = c; m.msg_controllen = sizeof c;
        const int k = (int)recvmsg(s_, &m, 0); if (k < 0) return k; from = fromSock(a);
        for (cmsghdr* h = CMSG_FIRSTHDR(&m); h; h = CMSG_NXTHDR(&m, h)) {
            Way w; if (h->cmsg_level == IPPROTO_IPV6 && h->cmsg_type == IPV6_PKTINFO) { in6_pktinfo p; memcpy(&p, CMSG_DATA(h), sizeof p); w.index = p.ipi6_ifindex; memcpy(w.source.ip, &p.ipi6_addr, 16); }
            else if (h->cmsg_level == IPPROTO_IP && h->cmsg_type == IP_PKTINFO) { in_pktinfo p; memcpy(&p, CMSG_DATA(h), sizeof p); w.index = (unsigned)p.ipi_ifindex; w.source = Address::of4(0, 0, 0, 0, 0); memcpy(w.source.ip + 12, &p.ipi_spec_dst, 4); }
            else continue;
            if (w.source.v4() && w.source.ip[15] == 255) memset(w.source.ip + 12, 0, 4);   // asked by a broadcast: the system picks our address on that connection
            if (ways_.size() >= 1024 && !ways_.count(key(from))) ways_.clear(); ways_[key(from)] = w;
        }
        return k;
    }
#else
    int receive(uint8_t* buffer, int size, Address& from) { sockaddr_storage a; SockLen n = sizeof a; const int k = s_ == kNoSock ? -1 : (int)recvfrom(s_, (char*)buffer, size, 0, (sockaddr*)&a, &n); if (k >= 0) from = fromSock(a); return k; }
#endif
    void broadcast(bool on) { int v = on; setsockopt(s_, SOL_SOCKET, SO_BROADCAST, (const char*)&v, sizeof v); }
    void wait(int ms) { if (s_ == kNoSock) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); return; } fd_set r; FD_ZERO(&r); FD_SET(s_, &r); timeval t{ms / 1000, (ms % 1000) * 1000}; select((int)s_ + 1, &r, nullptr, nullptr, &t); }
    Sock handle() const { return s_; }
private:
    Sock s_ = kNoSock; bool v6_ = false; uint16_t port_ = 0;
#ifdef __linux__
    // Answers leave by the connection their question came in on, and from the address it was sent to. Without this, a phone with a VPN answers players in its own network through the VPN, from an address they
    // never asked, and a server with several addresses may answer from the wrong one.
    struct Way { unsigned index = 0; Address source; int tries = 0; }; using Key = std::array<uint8_t, 18>; std::map<Key, Way> ways_;
    static Key key(const Address& a) { Key k; memcpy(k.data(), a.ip, 16); k[16] = (uint8_t)(a.port >> 8); k[17] = (uint8_t)a.port; return k; }
    bool sendBy(const Way& w, const Address& to, const std::vector<uint8_t>& d) {
        sockaddr_storage a; const SockLen n = toSock(to, v6_, a); iovec v{(void*)d.data(), d.size()}; alignas(cmsghdr) char c[64] = {}; msghdr m{}; m.msg_name = &a; m.msg_namelen = n; m.msg_iov = &v; m.msg_iovlen = 1; m.msg_control = c;
        if (v6_) { in6_pktinfo p{}; p.ipi6_ifindex = w.index; memcpy(&p.ipi6_addr, w.source.ip, 16); m.msg_controllen = CMSG_SPACE(sizeof p); cmsghdr* h = CMSG_FIRSTHDR(&m); h->cmsg_level = IPPROTO_IPV6; h->cmsg_type = IPV6_PKTINFO; h->cmsg_len = CMSG_LEN(sizeof p); memcpy(CMSG_DATA(h), &p, sizeof p); }
        else { in_pktinfo p{}; p.ipi_ifindex = (int)w.index; memcpy(&p.ipi_spec_dst, w.source.ip + 12, 4); m.msg_controllen = CMSG_SPACE(sizeof p); cmsghdr* h = CMSG_FIRSTHDR(&m); h->cmsg_level = IPPROTO_IP; h->cmsg_type = IP_PKTINFO; h->cmsg_len = CMSG_LEN(sizeof p); memcpy(CMSG_DATA(h), &p, sizeof p); }
        return sendmsg(s_, &m, 0) >= 0 || errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS;
    }
    bool sendAlong(const Address& to, const std::vector<uint8_t>& d) {   // false: nothing known, send it the usual way
        Way by; by.source = Address::of4(0, 0, 0, 0, 0);
        if (to.v4() && to.ip[12] == 255) { bool any = false; for (const NetCard& c : netCards()) { by.index = c.index; any |= sendBy(by, to, d); } return any; }   // a broadcast goes to every network here
        auto it = ways_.find(key(to)); if (it != ways_.end() && it->second.index) { if (sendBy(it->second, to, d)) return true; ways_.erase(it); return false; }   // that connection is gone
#ifdef __ANDROID__
        if (to.v4() && (it == ways_.end() || it->second.tries < 6)) {   // the first packets to a device in one of our own networks go there directly; without an answer the rest follow the VPN
            if (it == ways_.end()) { if (ways_.size() >= 1024) ways_.clear(); it = ways_.emplace(key(to), Way()).first; } ++it->second.tries;
            for (const NetCard& c : netCards()) if (c.holds(to)) { by.index = c.index; return sendBy(by, to, d); }
        }
#endif
        return false;
    }
#endif
};

inline Address lanAddress(uint16_t port) {              // this device's address in its own network: the route's source address (connect on UDP sends nothing)
    Address r; if (!netStart()) return r; const Sock s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); if (s == kNoSock) return r; sockaddr_storage a; const SockLen n = toSock(Address::of4(192, 0, 2, 1, 9), false, a);
    if (connect(s, (sockaddr*)&a, n) == 0) { sockaddr_storage b; SockLen k = sizeof b; if (getsockname(s, (sockaddr*)&b, &k) == 0) { r = fromSock(b); r.port = port; } } closeSock(s);
    const std::vector<NetCard> cards = netCards(); bool own = cards.empty(); for (const NetCard& c : cards) own |= !memcmp(c.ip, r.ip + 12, 4);   // with a VPN the route starts at the VPN's address, which others here cannot reach
    if (!own) { const auto* i = cards[0].ip; r = Address::of4(i[0], i[1], i[2], i[3], port); }
    return r.ip[12] ? r : Address();
}

class Lookup {                                          // "name", "name:port", "1.2.3.4", "[v6]:port"; the name server is asked in the background
public:
    static bool split(std::string text, std::string& host, uint16_t& port) {
        while (!text.empty() && text.front() == ' ') text.erase(0, 1); while (!text.empty() && text.back() == ' ') text.pop_back(); port = kDefaultPort; std::string p;
        if (!text.empty() && text[0] == '[') { const size_t e = text.find(']'); if (e == std::string::npos) return false; host = text.substr(1, e - 1); if (e + 1 < text.size()) { if (text[e + 1] != ':') return false; p = text.substr(e + 2); if (p.empty()) return false; } }
        else { const size_t c = text.find(':'); if (c != std::string::npos && text.find(':', c + 1) == std::string::npos) { host = text.substr(0, c); p = text.substr(c + 1); if (p.empty()) return false; } else host = text; }
        if (!p.empty()) { int v = 0; for (char ch : p) { if (ch < '0' || ch > '9' || v > 65535) return false; v = v * 10 + ch - '0'; } if (v < 1 || v > 65535) return false; port = (uint16_t)v; }
        if (host.empty() || host.size() > 253) return false; for (char ch : host) if (!isalnum((unsigned char)ch) && ch != '.' && ch != '-' && ch != ':' && ch != '_' && ch != '%') return false; return true;
    }
    bool start(const std::string& text) { std::string host; uint16_t port; if (!split(text, host, port) || !netStart()) return false; auto j = job_ = std::make_shared<Job>();
        std::thread([j, host, port] { addrinfo hint{}, *list = nullptr; hint.ai_socktype = SOCK_DGRAM; if (getaddrinfo(host.c_str(), nullptr, &hint, &list) == 0) for (int pass = 0; pass < 2 && !j->address.valid(); ++pass) for (addrinfo* a = list; a; a = a->ai_next) if (a->ai_family == (pass ? AF_INET6 : AF_INET) && a->ai_addrlen <= sizeof(sockaddr_storage)) { sockaddr_storage s{}; memcpy(&s, a->ai_addr, a->ai_addrlen); j->address = fromSock(s); j->address.port = port; break; } if (list) freeaddrinfo(list); j->done = true; }).detach(); return true; }
    bool active() const { return (bool)job_; }
    bool done() const { return job_ && job_->done; }
    Address take() { const Address a = job_ && job_->done ? job_->address : Address(); job_.reset(); return a; }
private:
    struct Job { std::atomic<bool> done{false}; Address address; }; std::shared_ptr<Job> job_;
};

struct ServerLine { Address address; std::string name; int rooms = 0, players = 0, most = 0; double ping = 0, seen = 0; bool sameVersion = true; };
class Finder {                                          // asks the whole local network for games every second; servers answer the question any player may ask
public:
    std::vector<ServerLine> found;
    bool start(bool loopback = false, std::vector<uint16_t> ports = {}) { found.clear(); loopback_ = loopback; ports_ = ports.empty() ? std::vector<uint16_t>{kDefaultPort, kDefaultPort + 1, kDefaultPort + 2} : ports; asked_ = -1e9; if (!udp_.open(0, loopback, false)) return false; udp_.broadcast(true); return true; }
    void stop() { udp_.close(); found.clear(); }
    bool active() const { return udp_.good(); }
    void update(double now) {
        if (!udp_.good()) return;
        if (now - asked_ > 1000) { asked_ = now; Writer w(Info); w.u32((uint32_t)(int64_t)now); w.pad(64); for (uint16_t p : ports_) { udp_.send(loopback_ ? Address::of4(127, 0, 0, 1, p) : Address::of4(255, 255, 255, 255, p), w.b); if (!loopback_) { Address l = lanAddress(p); if (l.valid()) { l.ip[15] = 255; udp_.send(l, w.b); } } } }   // the usual home network's own broadcast too: some routers and phones drop the general one
        uint8_t b[1500]; Address from; for (int k = 0, n; k < 200 && (n = udp_.receive(b, sizeof b, from)) >= 0; ++k) { if (Reader::typeOf(b, (size_t)n) != InfoReply) continue; Reader r(b + 4, (size_t)n - 4); ServerLine l; const uint32_t sent = r.u32(); l.sameVersion = r.u32() == kSimId; l.name = r.text(); l.rooms = r.u16(); r.u16(); l.players = r.u16(); l.most = r.u16(); if (!r.ok) continue;
            l.address = from; l.seen = now; l.ping = std::max(0.0, (double)(int32_t)((uint32_t)(int64_t)now - sent)); bool known = false; for (auto& f : found) if (f.address == from) { f = l; known = true; } if (!known && found.size() < 32) found.push_back(l); }
        found.erase(std::remove_if(found.begin(), found.end(), [now](const ServerLine& l) { return now - l.seen > 3500; }), found.end());
    }
private:
    Udp udp_; bool loopback_ = false; std::vector<uint16_t> ports_; double asked_ = 0;
};

class ServerThread {                                    // a server with its own socket and thread, so that a slow frame of the game never holds the others up
public:
    std::function<void(const std::string&)> log; std::atomic<int> players{0}, rooms{0}; std::atomic<uint64_t> bad{0}, dropped{0}, packets{0};
    std::function<void(Server&)> prepare;               // on the server's thread, before the first packet
    void ask(const std::string& line, std::function<void(const std::string&)> answer) { std::lock_guard<std::mutex> hold(askLock_); asked_.push_back({line, std::move(answer)}); }   // Server::admin; the answer comes on the server's thread
    ~ServerThread() { stop(); }
    uint16_t start(const ServerConfig& c, uint16_t port, bool loopbackOnly = false, int tries = 1) {
        stop(); uint16_t got = 0; for (int i = 0; i < tries && !got; ++i) got = udp_.open(port ? (uint16_t)(port + i) : (uint16_t)0, loopbackOnly); if (!got) return 0;
        running_ = true; thread_ = std::thread([this, c] { Server s(c); s.log = log; if (prepare) prepare(s); s.send = [this](const Address& to, const std::vector<uint8_t>& d) { udp_.send(to, d); }; uint8_t b[2048]; Address from;
            while (running_) { udp_.wait(3); double now = clockMs(); for (int k = 0, n; k < 4000 && (n = udp_.receive(b, sizeof b, from)) >= 0; ++k) s.receive(from, b, (size_t)n, now); s.update(clockMs()); std::vector<Asked> asked; { std::lock_guard<std::mutex> hold(askLock_); asked.swap(asked_); } for (Asked& q : asked) q.answer(s.admin(q.line)); players = s.players(); rooms = s.rooms(); bad = s.counters.bad; dropped = s.counters.dropped; packets = s.counters.packets; } s.close(); });
        return got;
    }
    void stop() { running_ = false; if (thread_.joinable()) thread_.join(); udp_.close(); players = rooms = 0; }
    bool active() const { return running_; }
    uint16_t port() const { return udp_.port(); }
private:
    Udp udp_; std::thread thread_; std::atomic<bool> running_{false}; struct Asked { std::string line; std::function<void(const std::string&)> answer; }; std::vector<Asked> asked_; std::mutex askLock_;
};

class Line {                                            // a player's connection: the client and its socket
public:
    Client client; Lookup lookup;
    struct Trouble { int delay = 0, jitter = 0, loss = 0; } trouble;   // for tests over a real network: every packet, sent or received, waits this many ms (one way) or is lost (percent)
    Line() { client.send = [this](const Address& to, const std::vector<uint8_t>& d) { if (!held(true, to, d.data(), d.size())) udp_.send(to, d); }; }
    bool open(bool loopbackOnly = false) { if (udp_.good()) return true; if (!udp_.open(0, loopbackOnly)) return false; client.lan = loopbackOnly ? Address() : lanAddress(udp_.port()); return true; }
    void close() { client.disconnect(clockMs()); udp_.close(); }
    template<class Pad> int frame(Pad pad) { const double now = clockMs(); uint8_t b[2048]; Address from; for (int k = 0, n; k < 2000 && (n = udp_.receive(b, sizeof b, from)) >= 0; ++k) if (!held(false, from, b, (size_t)n)) client.receive(from, b, (size_t)n, now); release(now); return client.frame(clockMs(), pad); }
    uint16_t port() const { return udp_.port(); }
    void wait(int ms) { udp_.wait(ms); }
private:
    struct Held { double at; bool out; Address who; std::vector<uint8_t> data; }; std::vector<Held> held_;
    bool held(bool out, const Address& who, const uint8_t* d, size_t n) {
        if (!trouble.delay && !trouble.jitter && !trouble.loss) return false;
        if (std::rand() % 100 >= trouble.loss) held_.push_back({clockMs() + trouble.delay + (trouble.jitter ? std::rand() % (trouble.jitter + 1) : 0), out, who, std::vector<uint8_t>(d, d + n)});
        return true;
    }
    void release(double now) {
        std::vector<Held> due; for (size_t i = 0; i < held_.size();) if (held_[i].at <= now) { due.push_back(std::move(held_[i])); held_.erase(held_.begin() + (std::ptrdiff_t)i); } else ++i;
        for (Held& h : due) if (h.out) udp_.send(h.who, h.data); else client.receive(h.who, h.data.data(), h.data.size(), now);
    }
    Udp udp_;
};
} } // namespace ccr::net
