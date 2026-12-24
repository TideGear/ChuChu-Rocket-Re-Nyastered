// ccr-server: hosts online games of ChuChu Rocket! Re-Nyastered. It needs no game files and shows no window. See docs/hosting.md.
#include "../core/net_portmap.hpp"
#include <csignal>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
using namespace ccr::net;
static volatile std::sig_atomic_t quit = 0;
static void onSignal(int) { quit = 1; }
static void line(const std::string& s) { const time_t t = time(nullptr); char b[32] = ""; strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", localtime(&t)); printf("%s  %s\n", b, s.c_str()); fflush(stdout); }
namespace fs = std::filesystem;
static bool readFile(const fs::path& p, std::string& out) { std::ifstream f(p, std::ios::binary); if (!f) return false; std::ostringstream s; s << f.rdbuf(); out = s.str(); return true; }
static bool writeFile(const fs::path& p, const std::string& text) {   // whole or not at all
    fs::path t = p; t += ".new"; { std::ofstream f(t, std::ios::binary | std::ios::trunc); f << text; f.flush(); if (!f) return false; } std::error_code e; fs::rename(t, p, e); return !e;
}
static void writeReport(const fs::path& dir, const Report& r) {   // one line each; at a megabyte the file starts afresh and the one before it is kept
    static const char* const why[] = {"bad name", "spoiling the game", "something else"}; const fs::path p = dir / "reports.txt"; std::error_code e; if (fs::file_size(p, e) > 1000000 && !e) fs::rename(p, dir / "reports-old.txt", e);
    const time_t t = (time_t)r.at; char b[32] = ""; strftime(b, sizeof b, "%Y-%m-%d %H:%M", localtime(&t)); std::ofstream f(p, std::ios::app); f << b << "  player " << r.number << " " << r.name << ": " << why[r.reason < 3 ? r.reason : 2] << " (reported by " << r.by << " " << r.byName << ")\n";
}
static int tell(const fs::path& dir, const std::string& what) {   // --tell: hands a command to the server that uses this folder, and prints its answer
    std::error_code e; const std::string id = std::to_string(random64()); fs::remove(dir / "answer.txt", e); if (!writeFile(dir / "command.txt", id + "\n" + what)) { printf("cannot write in %s\n", dir.string().c_str()); return 1; }
    for (int i = 0; i < 50; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(100)); std::string a; if (readFile(dir / "answer.txt", a) && a.compare(0, id.size() + 1, id + "\n") == 0) { fs::remove(dir / "answer.txt", e); printf("%s", a.c_str() + id.size() + 1); return 0; } }
    fs::remove(dir / "command.txt", e); printf("no server answers in %s\n", dir.string().c_str()); return 1;
}
static int usage(int code) {
    printf("ccr-server: hosts online games of ChuChu Rocket! Re-Nyastered\n\n  --port N           UDP port (default %d)\n  --name TEXT        name shown to players, up to %d letters\n  --max-rooms N      rooms at the same time (default 32)\n  --max-players N    connected devices (default 128)\n  --per-address N    devices from one internet address (default 8)\n"
           "  --open-port        ask the router to open the port (UPnP / NAT-PMP)\n  --local-only       only this computer can connect (for trying it out)\n  --quiet            no log lines\n  --data FOLDER      keep bans and players' reports in this folder; without it bans end with the server and nobody can report\n  --words FILE       more words that names may not use, one on each line\n  --hide-addresses   players never see each other's addresses; everything goes through the server\n  --tell COMMAND     with --data: give a command to the server that is running with this folder\n  --run-seconds N    stop by itself after this time\n  --version, --help\n\nPlayers type this computer's address in the game. Stop the server with Ctrl+C.\nWhile it runs you can type commands: \"help\" lists them.\n", kDefaultPort, (int)kNameMax); return code; }
int main(int argc, char** argv) {
    ServerConfig c; int port = kDefaultPort, seconds = 0; bool open = false, local = false, quiet = false; std::string data, words, command;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i]; auto number = [&](int low, int high, int& out) { if (i + 1 >= argc) return false; char* e = nullptr; const long v = strtol(argv[++i], &e, 10); if (!e || *e || v < low || v > high) { printf("%s needs a number from %d to %d\n", a.c_str(), low, high); return false; } out = (int)v; return true; };
        if (a == "--help" || a == "-h") return usage(0);
        else if (a == "--version") { printf("protocol %d, rules %08x\n", kProtocol, kSimId); return 0; }
        else if (a == "--open-port") open = true; else if (a == "--local-only") local = true; else if (a == "--quiet") quiet = true;
        else if (a == "--hide-addresses") c.relayOnly = true; else if (a == "--data" && i + 1 < argc) data = argv[++i]; else if (a == "--words" && i + 1 < argc) words = argv[++i]; else if (a == "--tell" && i + 1 < argc) command = argv[++i];
        else if (a == "--name" && i + 1 < argc) { c.name.clear(); for (char ch : std::string(argv[++i])) if (ch >= 32 && ch < 127 && c.name.size() < kNameMax) c.name += ch; }
        else if (a == "--port") { if (!number(1, 65535, port)) return 2; } else if (a == "--max-rooms") { if (!number(1, 1000, c.maxRooms)) return 2; } else if (a == "--max-players") { if (!number(1, 4000, c.maxPlayers)) return 2; }
        else if (a == "--per-address") { if (!number(1, 4000, c.maxPerAddress)) return 2; } else if (a == "--run-seconds") { if (!number(1, 1 << 30, seconds)) return 2; }
        else { printf("unknown option: %s\n\n", a.c_str()); return usage(2); }
    }
    if (!command.empty()) { if (data.empty()) { printf("--tell needs the --data folder of the running server\n"); return 2; } return tell(data, command); }
    const fs::path dir = data; std::string banText, wordText; std::error_code fault; if (!data.empty()) { fs::create_directories(dir, fault); if (!fs::is_directory(dir, fault)) { printf("cannot use the folder %s\n", data.c_str()); return 1; } fs::remove(dir / "command.txt", fault); c.reports = true; }
    if (!words.empty() && !readFile(words, wordText)) { printf("cannot read %s\n", words.c_str()); return 1; }
    if (!data.empty() && fs::exists(dir / "bans.txt", fault) && !readFile(dir / "bans.txt", banText)) { printf("cannot read %s\n", (dir / "bans.txt").string().c_str()); return 1; }   // never start without the bans, or write over them
    std::signal(SIGINT, onSignal); std::signal(SIGTERM, onSignal);
    ServerThread s; if (!quiet) s.log = line;
    s.prepare = [&](Server& v) {
        std::istringstream in(wordText); for (std::string w; std::getline(in, w);) if (!w.empty() && w[0] != '#') v.words.add(w); if (data.empty()) return; v.readBans(banText); size_t lines = 0; std::istringstream b(banText); for (std::string l; std::getline(b, l);) lines += l.size() > 1;
        if (lines != v.bans.size()) { std::error_code e; fs::copy_file(dir / "bans.txt", dir / "bans-unread.txt", fs::copy_options::overwrite_existing, e); line(std::to_string(lines - v.bans.size()) + " lines of bans.txt make no sense; a copy is in bans-unread.txt"); }
        Server* p = &v; v.bansChanged = [p, dir] { if (!writeFile(dir / "bans.txt", p->bansText())) line("bans.txt could not be written"); }; v.reported = [dir](const Report& r) { writeReport(dir, r); };
    };
    if (!s.start(c, (uint16_t)port, local)) { printf("UDP port %d is in use or not allowed; try another with --port\n", port); return 1; }
    line("\"" + c.name + "\" is open on UDP port " + std::to_string(port) + (local ? " for this computer only" : "") + ": " + std::to_string(c.maxRooms) + " rooms, " + std::to_string(c.maxPlayers) + " devices");
    static std::atomic<bool> closing{false}; std::thread([&s] { for (std::string l; !closing && std::getline(std::cin, l);) { if (l == "quit" || l == "stop") { quit = 1; return; } if (!closing) s.ask(l, [](const std::string& a) { printf("%s", a.c_str()); fflush(stdout); }); } }).detach();   // the owner's commands; a service has nothing to read and uses --tell
    PortMapper map; if (open && !local) map.start((uint16_t)port); int shown = PortMapper::Trying; const double t0 = clockMs(); double report = t0;
    while (!quit && (!seconds || clockMs() - t0 < seconds * 1000.0)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::string order; if (!data.empty() && readFile(dir / "command.txt", order)) { std::error_code e; fs::remove(dir / "command.txt", e); const size_t n = order.find('\n'); if (!e && n != std::string::npos) s.ask(order.substr(n + 1, 300), [dir, id = order.substr(0, n)](const std::string& a) { writeFile(dir / "answer.txt", id + "\n" + a); }); }
        if (open && map.state() != shown) { shown = map.state(); line(shown == PortMapper::Open ? "the router opened the port" : shown == PortMapper::DoubleNat ? "the router opened the port, but it has no public address of its own: players from outside cannot reach it" : "the router did not open the port; open it by hand (docs/hosting.md)"); }
        if (!quiet && clockMs() - report > 3600000) { report = clockMs(); line(std::to_string(s.players) + " devices in " + std::to_string(s.rooms) + " rooms; refused packets: " + std::to_string(s.bad + s.dropped)); }
    }
    line("closing"); closing = true; s.stop(); map.stop(); fflush(stdout); std::_Exit(0);   // the thread that reads commands may still wait for a line
}
