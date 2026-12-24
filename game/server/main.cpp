// ccr-server: hosts online games of ChuChu Rocket! Re-Nyastered. It needs no game files and shows no window. See docs/hosting.md.
#include "../core/net_portmap.hpp"
#include <csignal>
#include <cstdlib>
#include <ctime>
using namespace ccr::net;
static volatile std::sig_atomic_t quit = 0;
static void onSignal(int) { quit = 1; }
static void line(const std::string& s) { const time_t t = time(nullptr); char b[32] = ""; strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", localtime(&t)); printf("%s  %s\n", b, s.c_str()); fflush(stdout); }
static int usage(int code) {
    printf("ccr-server: hosts online games of ChuChu Rocket! Re-Nyastered\n\n  --port N           UDP port (default %d)\n  --name TEXT        name shown to players, up to %d letters\n  --max-rooms N      rooms at the same time (default 32)\n  --max-players N    connected devices (default 128)\n  --per-address N    devices from one internet address (default 8)\n"
           "  --open-port        ask the router to open the port (UPnP / NAT-PMP)\n  --local-only       only this computer can connect (for trying it out)\n  --quiet            no log lines\n  --run-seconds N    stop by itself after this time\n  --version, --help\n\nPlayers type this computer's address in the game. Stop the server with Ctrl+C.\n", kDefaultPort, (int)kNameMax); return code; }
int main(int argc, char** argv) {
    ServerConfig c; int port = kDefaultPort, seconds = 0; bool open = false, local = false, quiet = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i]; auto number = [&](int low, int high, int& out) { if (i + 1 >= argc) return false; char* e = nullptr; const long v = strtol(argv[++i], &e, 10); if (!e || *e || v < low || v > high) { printf("%s needs a number from %d to %d\n", a.c_str(), low, high); return false; } out = (int)v; return true; };
        if (a == "--help" || a == "-h") return usage(0);
        else if (a == "--version") { printf("protocol %d, rules %08x\n", kProtocol, kSimId); return 0; }
        else if (a == "--open-port") open = true; else if (a == "--local-only") local = true; else if (a == "--quiet") quiet = true;
        else if (a == "--name" && i + 1 < argc) { c.name.clear(); for (char ch : std::string(argv[++i])) if (ch >= 32 && ch < 127 && c.name.size() < kNameMax) c.name += ch; }
        else if (a == "--port") { if (!number(1, 65535, port)) return 2; } else if (a == "--max-rooms") { if (!number(1, 1000, c.maxRooms)) return 2; } else if (a == "--max-players") { if (!number(1, 4000, c.maxPlayers)) return 2; }
        else if (a == "--per-address") { if (!number(1, 4000, c.maxPerAddress)) return 2; } else if (a == "--run-seconds") { if (!number(1, 1 << 30, seconds)) return 2; }
        else { printf("unknown option: %s\n\n", a.c_str()); return usage(2); }
    }
    std::signal(SIGINT, onSignal); std::signal(SIGTERM, onSignal);
    ServerThread s; if (!quiet) s.log = line; if (!s.start(c, (uint16_t)port, local)) { printf("UDP port %d is in use or not allowed; try another with --port\n", port); return 1; }
    line("\"" + c.name + "\" is open on UDP port " + std::to_string(port) + (local ? " for this computer only" : "") + ": " + std::to_string(c.maxRooms) + " rooms, " + std::to_string(c.maxPlayers) + " devices");
    PortMapper map; if (open && !local) map.start((uint16_t)port); int shown = PortMapper::Trying; const double t0 = clockMs(); double report = t0;
    while (!quit && (!seconds || clockMs() - t0 < seconds * 1000.0)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (open && map.state() != shown) { shown = map.state(); line(shown == PortMapper::Open ? "the router opened the port" : shown == PortMapper::DoubleNat ? "the router opened the port, but it has no public address of its own: players from outside cannot reach it" : "the router did not open the port; open it by hand (docs/hosting.md)"); }
        if (!quiet && clockMs() - report > 3600000) { report = clockMs(); line(std::to_string(s.players) + " devices in " + std::to_string(s.rooms) + " rooms; refused packets: " + std::to_string(s.bad + s.dropped)); }
    }
    line("closing"); s.stop(); map.stop(); return 0;
}
