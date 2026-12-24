// Online play over real sockets, on this computer only (127.0.0.1): a server thread, four players in one match, finding the server, address parsing, and the router code against a pretend
// router (UPnP and NAT-PMP). Nothing leaves the machine. usage: net_socket_test <battle_stages.bin or ""> [seconds]
#include "../core/net_portmap.hpp"
#include "net_boards.hpp"
#include <map>
using namespace ccr; using namespace ccr::net;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

struct PretendRouter {                                  // answers like a home router: discovery, description, SOAP; or NAT-PMP only
    Udp ssdp, pmp; Sock web = kNoSock; uint16_t webPort = 0; std::thread t; std::atomic<bool> stop{false}; bool upnp, onlyPermanent; std::string outside; std::mutex m; std::vector<std::string> calls; std::map<int, int> mapped;
    PretendRouter(bool u, bool permanent, std::string ip) : upnp(u), onlyPermanent(permanent), outside(std::move(ip)) {
        ssdp.open(0, true); pmp.open(0, true); web = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); sockaddr_storage a; const SockLen n = toSock(Address::of4(127, 0, 0, 1, 0), false, a); bind(web, (sockaddr*)&a, n); listen(web, 8); sockaddr_storage b; SockLen k = sizeof b; getsockname(web, (sockaddr*)&b, &k); webPort = fromSock(b).port; nonBlocking(web); t = std::thread([this] { run(); });
    }
    ~PretendRouter() { stop = true; t.join(); closeSock(web); }
    void run() { while (!stop) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); uint8_t b[2048]; Address f; int n;
        while ((n = ssdp.receive(b, sizeof b, f)) >= 0) if (upnp && std::string((char*)b, (size_t)n).find("M-SEARCH") == 0) { const std::string r = "HTTP/1.1 200 OK\r\nST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\nLocation: http://127.0.0.1:" + std::to_string(webPort) + "/desc.xml\r\n\r\n"; ssdp.send(f, {r.begin(), r.end()}); }
        while ((n = pmp.receive(b, sizeof b, f)) >= 0) if (!upnp) { if (n == 2) { int i[4]; sscanf(outside.c_str(), "%d.%d.%d.%d", i, i + 1, i + 2, i + 3); pmp.send(f, {0, 128, 0, 0, 0, 0, 0, 1, (uint8_t)i[0], (uint8_t)i[1], (uint8_t)i[2], (uint8_t)i[3]}); } else if (n == 12) { std::lock_guard<std::mutex> l(m); const int port = b[4] << 8 | b[5]; if (b[8] | b[9] | b[10] | b[11]) mapped[port] = 1; else mapped.erase(port); pmp.send(f, {0, 129, 0, 0, 0, 0, 0, 1, b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11]}); } }
        const Sock c = accept(web, nullptr, nullptr); if (c != kNoSock) { nonBlocking(c); std::string q; const double until = clockMs() + 500; while (clockMs() < until) { char x[2048]; const int k = (int)recv(c, x, sizeof x, 0); if (k > 0) q.append(x, (size_t)k); else std::this_thread::sleep_for(std::chrono::milliseconds(2)); if (q.find("\r\n\r\n") != std::string::npos && (q[0] == 'G' || q.find("</s:Envelope>") != std::string::npos)) break; }
            std::string body, code = "200 OK"; { std::lock_guard<std::mutex> l(m); calls.push_back(q); if (q[0] == 'G') body = "<root><service><serviceType>urn:schemas-upnp-org:service:Layer3Forwarding:1</serviceType><controlURL>/no</controlURL></service><service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType><controlURL>/ctl/ip</controlURL></service></root>";
                else if (q.find("POST /ctl/ip") != 0) code = "404 Not Found"; else if (q.find("#AddPortMapping\"") != std::string::npos) { if (onlyPermanent && q.find("<NewLeaseDuration>0<") == std::string::npos) { code = "500 Error"; body = "<errorCode>725</errorCode>"; } else { const size_t i = q.find("<NewExternalPort>"); mapped[atoi(q.c_str() + i + 17)] = 1; body = "<u:AddPortMappingResponse/>"; } }
                else if (q.find("#GetExternalIPAddress\"") != std::string::npos) body = "<NewExternalIPAddress>" + outside + "</NewExternalIPAddress>"; else if (q.find("#DeletePortMapping\"") != std::string::npos) mapped.clear(); }
            const std::string r = "HTTP/1.0 " + code + "\r\n\r\n" + body; send(c, r.data(), (int)r.size(), 0); std::this_thread::sleep_for(std::chrono::milliseconds(5)); closeSock(c); } } }
    size_t count() { std::lock_guard<std::mutex> l(m); return mapped.size(); }
};
static void router(bool upnp, bool permanent, const char* ip, int expect) {
    PretendRouter r(upnp, permanent, ip); PortMapper::Setup s; s.loopback = true; s.ssdp = Address::of4(127, 0, 0, 1, r.ssdp.port()); s.gateways = {Address::of4(127, 0, 0, 1, r.pmp.port())}; PortMapper p; p.start(23456, s); const double until = clockMs() + 6000; while (p.state() == PortMapper::Trying && clockMs() < until) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(p.state() == expect && r.count() == 1 && addressText(p.outside()) == std::string(ip) + ":23456", "%s router: state %d, %d mappings, %s", upnp ? "UPnP" : "NAT-PMP", p.state(), (int)r.count(), addressText(p.outside()).c_str()); p.stop(); CHECK(r.count() == 0, "the port stayed open");
}
int main(int argc, char** argv) {
    MatchBoards boards; if (argc > 1 && *argv[1]) boards = readBattleBoards(argv[1]); if (boards.empty()) boards = madeUpBoards(); const int secs = argc > 2 ? atoi(argv[2]) : 8;
    { std::string h; uint16_t p; CHECK(Lookup::split(" play.example.org ", h, p) && h == "play.example.org" && p == kDefaultPort, "name"); CHECK(Lookup::split("10.0.0.2:5000", h, p) && h == "10.0.0.2" && p == 5000, "port"); CHECK(Lookup::split("[fe80::1]:77", h, p) && h == "fe80::1" && p == 77, "IPv6"); CHECK(Lookup::split("2001:db8::5", h, p) && h == "2001:db8::5" && p == kDefaultPort, "bare IPv6");
      for (const char* bad : {"", "a:", "a:0", "a:70000", "a:12x", "[::1", "a b", "x;y", "[::1]5"}) CHECK(!Lookup::split(bad, h, p), "accepted \"%s\"", bad);
      Lookup l; CHECK(l.start("127.0.0.1:1234"), "lookup"); for (int i = 0; i < 200 && !l.done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10)); const Address a = l.take(); CHECK(addressText(a) == "127.0.0.1:1234", "looked up %s", addressText(a).c_str()); }
    ServerThread server; ServerConfig cfg; cfg.name = "Test"; const uint16_t port = server.start(cfg, 0, true); CHECK(port, "no server"); const Address at = Address::of4(127, 0, 0, 1, port);
    Finder finder; CHECK(finder.start(true, {port}), "finder"); std::vector<std::unique_ptr<Line>> p; std::map<uint32_t, uint32_t> hashes[4];
    for (int i = 0; i < 4; ++i) { p.push_back(std::make_unique<Line>()); CHECK(p[i]->open(true), "socket"); Client& c = p[i]->client; c.boards = c.gbaBoards = &boards; c.content.boards = c.content.gbaBoards = boardsHash(boards); c.content.rom = true; c.onHash = [&hashes, i](int t, uint32_t h) { hashes[i][(uint32_t)t] = h; }; c.connect(at, clockMs()); }
    std::mt19937 r(9); double next = clockMs(); int joined = 0; bool started = false; std::string found; uint16_t room = 0; double worst = 0;
    const double t0 = clockMs(); while (clockMs() - t0 < secs * 1000.0) {
        next += 1000.0 / 60; while (clockMs() < next) std::this_thread::sleep_for(std::chrono::milliseconds(1)); finder.update(clockMs()); if (!finder.found.empty()) found = finder.found[0].name;
        for (int i = 0; i < 4; ++i) { const double a = clockMs(); p[i]->frame([&](int, int) { PadInput in; if (r() % 30 == 0) in.setArrow(r() % 12, r() % 9, r() & 3); return in; }); worst = std::max(worst, clockMs() - a); }
        Client& h = p[0]->client; if (joined == 0 && h.where == Client::Lobby) { h.create("Loop", "", MatchRules(), 1); joined = 1; } if (h.where == Client::InRoom) room = h.room.id;
        for (int i = 1; i < 4; ++i) { Client& c = p[i]->client; if (joined == i && room && c.where == Client::Lobby && !c.busy()) { c.join(room, "", 1); c.setReady(true); ++joined; } }
        int ready = 0; for (auto& m : h.room.members) ready += m.here && m.ready; if (ready == 3 && !started) { h.start(); started = true; }
    }
    CHECK(found == "Test", "the server was not found"); size_t shared = 0; for (int i = 1; i < 4; ++i) for (auto& e : hashes[0]) { auto o = hashes[i].find(e.first); if (o == hashes[i].end()) continue; ++shared; CHECK(o->second == e.second, "player %d parted at tick %d", i + 1, (int)e.first); } CHECK(shared > (size_t)(secs - 4) * 3, "only %d hashes in common", (int)shared); for (auto& e : p) CHECK(!e->client.outOfStep && e->client.matchOn, "a player is not in the match");
    const double ping = p[1]->client.ping(); server.stop(); bool told = false; for (int i = 0; i < 60 && !told; ++i) { p[1]->frame([](int, int) { return PadInput(); }); told = p[1]->client.where == Client::Failed && p[1]->client.failure == ServerClosed; std::this_thread::sleep_for(std::chrono::milliseconds(5)); } CHECK(told, "the players were not told that the server closed");
    printf("a match over 127.0.0.1: %d hashes in common, ping %.1f ms, slowest network frame %.2f ms\n", (int)shared, ping, worst);
    std::thread a([] { router(true, false, "203.0.113.9", PortMapper::Open); }), b([] { router(true, true, "100.70.1.2", PortMapper::DoubleNat); }), c([] { router(false, false, "198.51.100.7", PortMapper::Open); }); a.join(); b.join(); c.join();
    printf("online sockets: %s\n", fails ? "FAILED" : "all passed"); return fails ? 1 : 0;
}
