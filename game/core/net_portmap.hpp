// Asks the home router to let other players in: UPnP (the "Internet Gateway Device" most routers have) and NAT-PMP (Apple's and many others'). Everything is undone when hosting ends, and
// the router forgets it by itself after an hour if the game cannot. Runs in its own thread. Nothing here is used unless a player hosts a game (or ccr-server gets --open-port).
#pragma once
#include "net_socket.hpp"
namespace ccr { namespace net {
class PortMapper {
public:
    enum State { Off, Trying, Open, NotPossible, DoubleNat };   // DoubleNat: the router opened the port, but it has no public address itself
    struct Setup { Address ssdp = Address::of4(239, 255, 255, 250, 1900); std::vector<Address> gateways; bool loopback = false; };   // the tests put a pretend router here
    ~PortMapper() { stop(); }
    void start(uint16_t port, Setup setup) { stop(); quit_ = false; state_ = Trying; thread_ = std::thread([this, port, setup] { run(port, setup); }); }
    void start(uint16_t port) { start(port, Setup()); }
    void stop() { quit_ = true; if (thread_.joinable()) thread_.join(); state_ = Off; }
    State state() const { return (State)state_.load(); }
    Address outside() const { std::lock_guard<std::mutex> l(m_); return outside_; }
    static bool isPrivate(const Address& a) { const uint8_t* i = a.ip + 12; return i[0] == 10 || i[0] == 127 || i[0] == 0 || (i[0] == 172 && (i[1] & 0xf0) == 16) || (i[0] == 192 && i[1] == 168) || (i[0] == 169 && i[1] == 254) || (i[0] == 100 && (i[1] & 0xc0) == 64); }
private:
    std::thread thread_; std::atomic<bool> quit_{false}; std::atomic<int> state_{Off}; mutable std::mutex m_; Address outside_;
    struct Igd { Address at; std::string path, type; };
    bool nap(int ms) { for (int i = 0; i < ms / 50 && !quit_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50)); return !quit_; }
    void opened(const Address& a) { { std::lock_guard<std::mutex> l(m_); outside_ = a; } state_ = isPrivate(a) ? DoubleNat : Open; }

    void run(uint16_t port, const Setup& setup) {
        const Address me = setup.loopback ? Address::of4(127, 0, 0, 1, port) : lanAddress(port); std::vector<Address> gates = setup.gateways;
        if (!me.valid()) { state_ = NotPossible; return; } if (gates.empty()) for (int last : {1, 254}) { Address g = me; g.ip[15] = (uint8_t)last; g.port = 5351; gates.push_back(g); }
        if (!isPrivate(me)) { opened(me); return; }     // no router in between
        bool permanent = false; Igd igd; Address out;
        while (!quit_) {
            if (igd.path.empty()) find(setup, me, igd);
            bool ok = !igd.path.empty() && addMapping(igd, me, port, permanent, out); if (!ok) { igd.path.clear(); }
            Address by; if (!ok) for (const Address& g : gates) if (!quit_ && natPmp(g, port, 3600, setup.loopback, out)) { ok = true; by = g; break; }
            if (!ok) { state_ = NotPossible; if (!nap(60000)) return; continue; }
            opened(out); for (int i = 0; i < 30 && nap(60000); ++i) {}   // renewed every half hour
            if (quit_) { if (!igd.path.empty()) soap(igd, "DeletePortMapping", "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + std::to_string(port) + "</NewExternalPort><NewProtocol>UDP</NewProtocol>", 1500); else { Address x; natPmp(by, port, 0, setup.loopback, x); } }
        }
    }
    bool natPmp(const Address& gate, uint16_t port, uint32_t seconds, bool loopback, Address& out) {
        Udp u; if (!u.open(0, loopback, false)) return false; const std::vector<uint8_t> ask = {0, 0}, map = {0, 1, 0, 0, (uint8_t)(port >> 8), (uint8_t)port, (uint8_t)(port >> 8), (uint8_t)port, (uint8_t)(seconds >> 24), (uint8_t)(seconds >> 16), (uint8_t)(seconds >> 8), (uint8_t)seconds};
        bool address = false, mapped = false; for (int i = 0; i < 3 && !(address && mapped) && (seconds == 0 || !quit_); ++i) { if (!address) u.send(gate, ask); if (!mapped) u.send(gate, map); const double until = clockMs() + 250 * (1 << i);
            while (clockMs() < until && !(address && mapped)) { u.wait(20); uint8_t b[64]; Address from; int n; while ((n = u.receive(b, sizeof b, from)) >= 0) { if (!from.sameHost(gate) || n < 4 || b[0] != 0 || b[2] || b[3]) continue; if (b[1] == 128 && n >= 12) { out = Address::of4(b[8], b[9], b[10], b[11], port); address = true; } if (b[1] == 129 && n >= 16 && ((b[8] << 8) | b[9]) == port) { out.port = (uint16_t)((b[10] << 8) | b[11]); mapped = out.port == port; } } } }
        return address && mapped;
    }
    static std::string between(const std::string& s, const std::string& a, const std::string& b, size_t from = 0) { const size_t i = s.find(a, from); if (i == std::string::npos) return ""; const size_t j = s.find(b, i + a.size()); return j == std::string::npos ? "" : s.substr(i + a.size(), j - i - a.size()); }
    static bool url(const std::string& u, Address& at, std::string& path) { if (u.compare(0, 7, "http://")) return false; const size_t s = u.find('/', 7); const std::string host = u.substr(7, s == std::string::npos ? s : s - 7); path = s == std::string::npos ? "/" : u.substr(s); int a, b, c, d, p = 80; const int n = sscanf(host.c_str(), "%d.%d.%d.%d:%d", &a, &b, &c, &d, &p); if (n < 4 || (a | b | c | d) & ~255 || p < 1 || p > 65535) return false; at = Address::of4((uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d, (uint16_t)p); return true; }
    bool find(const Setup& setup, const Address& me, Igd& igd) {
        Udp u; if (!u.open(0, setup.loopback, false)) return false;
#ifdef _WIN32
        { in_addr i; memcpy(&i, me.ip + 12, 4); setsockopt(u.handle(), IPPROTO_IP, IP_MULTICAST_IF, (const char*)&i, sizeof i); }
#else
        (void)me;
#endif
        std::vector<std::string> tried; const double until = clockMs() + 2600; double asked = -1e9;
        while (clockMs() < until && !quit_) {
            if (clockMs() - asked > 1000) { asked = clockMs(); for (const char* what : {"urn:schemas-upnp-org:device:InternetGatewayDevice:1", "urn:schemas-upnp-org:device:InternetGatewayDevice:2"}) { const std::string q = std::string("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 1\r\nST: ") + what + "\r\n\r\n"; u.send(setup.ssdp, std::vector<uint8_t>(q.begin(), q.end())); } }
            u.wait(50); uint8_t b[2048]; Address from; int n;
            while ((n = u.receive(b, sizeof b, from)) >= 0) {
                std::string t((char*)b, (size_t)n), low = t; for (char& c : low) c = (char)tolower((unsigned char)c); const size_t i = low.find("\r\nlocation:"); if (i == std::string::npos) continue; std::string loc = t.substr(i + 11, t.find("\r\n", i + 2) - i - 11); while (!loc.empty() && loc[0] == ' ') loc.erase(0, 1);
                Address at; std::string path; if (tried.size() > 8 || std::find(tried.begin(), tried.end(), loc) != tried.end() || !url(loc, at, path) || !at.sameHost(from) || !isPrivate(at)) continue; tried.push_back(loc);   // only the device that answered, only inside the network
                const std::string doc = http(at, "GET " + path + " HTTP/1.0\r\nHost: " + addressText(at) + "\r\nConnection: close\r\n\r\n", 2000);
                for (const char* type : {"urn:schemas-upnp-org:service:WANIPConnection:2", "urn:schemas-upnp-org:service:WANIPConnection:1", "urn:schemas-upnp-org:service:WANPPPConnection:1"}) { const size_t k = doc.find(type); if (k == std::string::npos) continue; const size_t e = doc.find("</service>", k); std::string c = between(doc.substr(0, e), "<controlURL>", "</controlURL>", k); if (c.empty()) continue;
                    Address base = at; std::string full; if (!c.compare(0, 7, "http://")) { if (!url(c, base, full) || !base.sameHost(from)) continue; } else full = c[0] == '/' ? c : "/" + c; if (full.find_first_of("\r\n ") != std::string::npos) continue; igd = {base, full, type}; return true; }
            }
        }
        return false;
    }
    bool addMapping(const Igd& d, const Address& me, uint16_t port, bool& permanent, Address& out) {
        for (int i = 0; i < 2 && !quit_; ++i) { const std::string p = std::to_string(port), r = soap(d, "AddPortMapping", "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + p + "</NewExternalPort><NewProtocol>UDP</NewProtocol><NewInternalPort>" + p + "</NewInternalPort><NewInternalClient>" + addressText(me, false) + "</NewInternalClient><NewEnabled>1</NewEnabled><NewPortMappingDescription>ChuChu Rocket</NewPortMappingDescription><NewLeaseDuration>" + (permanent ? "0" : "3600") + "</NewLeaseDuration>", 3000);
            if (r.find(" 200 ") != std::string::npos && r.find("AddPortMappingResponse") != std::string::npos) { const std::string ip = between(soap(d, "GetExternalIPAddress", "", 3000), "<NewExternalIPAddress>", "</NewExternalIPAddress>"); int a, b, c, e; if (sscanf(ip.c_str(), "%d.%d.%d.%d", &a, &b, &c, &e) != 4) return false; out = Address::of4((uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)e, port); return true; }
            if (r.find("<errorCode>725<") == std::string::npos || permanent) return false; permanent = true; }   // 725: this router only knows mappings without an end
        return false;
    }
    std::string soap(const Igd& d, const std::string& action, const std::string& args, int ms) {
        const std::string body = "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:" + action + " xmlns:u=\"" + d.type + "\">" + args + "</u:" + action + "></s:Body></s:Envelope>\r\n";
        return http(d.at, "POST " + d.path + " HTTP/1.0\r\nHost: " + addressText(d.at) + "\r\nContent-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"" + d.type + "#" + action + "\"\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body, ms);
    }
    static std::string http(const Address& at, const std::string& ask, int ms) {
        std::string got; const Sock s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (s == kNoSock) return got; nonBlocking(s); sockaddr_storage a; const SockLen n = toSock(at, false, a); connect(s, (sockaddr*)&a, n); const double until = clockMs() + ms; size_t sent = 0;
#ifdef MSG_NOSIGNAL
        const int flags = MSG_NOSIGNAL;
#else
        const int flags = 0;
#endif
        while (clockMs() < until && got.size() < 262144) { fd_set r, w; FD_ZERO(&r); FD_ZERO(&w); FD_SET(s, &r); if (sent < ask.size()) FD_SET(s, &w); timeval t{0, 50000}; if (select((int)s + 1, &r, &w, nullptr, &t) < 0) break;
            if (sent < ask.size() && FD_ISSET(s, &w)) { const int k = (int)::send(s, ask.data() + sent, (int)(ask.size() - sent), flags); if (k <= 0) break; sent += (size_t)k; }
            if (FD_ISSET(s, &r)) { char b[4096]; const int k = (int)recv(s, b, sizeof b, 0); if (k <= 0) break; got.append(b, (size_t)k); } }
        closeSock(s); return got;
    }
};
} } // namespace ccr::net
