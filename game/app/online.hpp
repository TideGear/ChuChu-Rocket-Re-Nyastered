// Online play as the screens see it: hosting from inside the game, finding and joining games, and coming back after the line broke or the game was closed. It draws nothing and knows
// nothing of the App, so online_test runs it on 127.0.0.1. The App owns one and calls tick() once per game tick, whatever screen is open.
#pragma once
#include "../core/net_portmap.hpp"
#include <cstdio>
#include <ctime>
#include <memory>
namespace ccr { namespace net {

class Online {
public:
    struct Setup { std::string saveFile; bool loopback = false; std::vector<uint16_t> ports; bool router = true; Line::Trouble trouble; };   // loopback: tests and captures never touch the real network; router: ask it to open the port
    struct Saved { std::string name = "Player", address, game = "ChuChu Rocket!"; int people = 1; uint64_t token = 0; Address server; long long when = 0; std::string key; bool hide = false; } saved;   // key: the secret that makes this player the same one next time (PlayerId); hide: Client::hide
    enum Stage { Closed, LookingUp, Connecting, Rooms, Room, Match, Failed };

    struct Known { Who who = 0; std::string name; }; std::vector<Known> met, blocks;   // people of the last rooms, the latest first; and those this player wants nothing to do with
    NameFilter words;
    std::unique_ptr<Line> line; ServerThread server; PortMapper mapper; Finder finder;
    MatchBoards boards, gbaBoards; bool rom = false;
    MatchRules rules; bool rulesSet = false;            // the rules this player hosts with, kept from room to room
    std::function<PadInput(int local, int tick)> pad;   // the battle screen's; without one nothing is pressed
    int moved = 0;                                      // ticks the match went on in this pass
    int matchSeen = 0;                                  // Client::matchSerial of the match the battle screen shows
    uint16_t lockedRoom = 0;                            // this game wants a password: the screens ask and call joinRoom
    bool wrongPassword = false;                         // ... and the last one was not it

    uint16_t warnRoom = 0;                              // a player blocked here is in this game: the screens ask and call joinAnyway or leave

    // ---- blocking: they cannot come into a room this player hosts, their name is not shown, and joining a room they are in brings a warning
    bool blocked(Who who) const { for (const Known& k : blocks) if (k.who == who) return true; return false; }
    bool blockedIn(const RoomLine& r) const { for (const Known& k : blocks) for (uint32_t w : r.who) if (w == (uint32_t)k.who) return true; return false; }
    std::string knownName(Who who) const { for (const auto* list : {&met, &blocks}) for (const Known& k : *list) if (k.who == who) return k.name; return "Player"; }
    void block(Who who, bool on) {
        if (!who || on == blocked(who)) return; if (on) { if (blocks.size() >= 500) blocks.erase(blocks.begin()); blocks.push_back({who, knownName(who)}); }
        else { const std::string name = knownName(who); blocks.erase(std::remove_if(blocks.begin(), blocks.end(), [who](const Known& k) { return k.who == who; }), blocks.end()); if (line) { for (MemberInfo& m : line->client.room.members) if (m.here && m.who == who) m.name = name; if (isHost()) line->client.letIn(who); } } save();
    }
    void joinAnyway() { warned_ = true; warnRoom = 0; entering_ = true; }

    ~Online() { close(); }
    void setup(Setup s) { setup_ = std::move(s); load(); }
    bool ready() const { return !boards.empty(); }

    Stage stage() const {
        if (failure_) return Failed; if (looking_) return LookingUp; if (!line) return Closed; const Client& c = line->client;
        return c.where == Client::Failed ? Failed : c.where == Client::Connecting ? Connecting : c.where == Client::Lobby ? (entering_ ? Connecting : Rooms) : c.where == Client::InRoom ? Room : c.where == Client::InMatch ? Match : Closed;
    }
    Code failure() const { return failure_ ? failure_ : line && line->client.where == Client::Failed ? line->client.failure : Ok; }
    Client* client() { return line ? &line->client : nullptr; }
    bool hosting() const { return server.active(); }
    bool isHost() const { return line && line->client.room.host == line->client.room.me && (line->client.where == Client::InRoom || line->client.where == Client::InMatch); }
    bool newMatch() const { return line && line->client.matchOn && line->client.matchSerial != matchSeen; }
    bool canReturn() const { return saved.token && std::time(nullptr) - saved.when < 170; }   // the server keeps a seat for three minutes
    Address hostAddress() const { return server.active() && !setup_.loopback ? lanAddress(server.port()) : Address::of4(127, 0, 0, 1, server.port()); }

    // ---- what the screens ask for
    bool host(const std::string& name, const std::string& password, const MatchRules& rules) {   // a server for one room, for as long as its owner stays
        leave(); ServerConfig c; c.name = name; c.maxRooms = 1; c.maxPlayers = 12; c.maxPerAddress = 6; const uint16_t first = setup_.ports.empty() ? kDefaultPort : setup_.ports[0];
        const uint16_t port = server.start(c, first, setup_.loopback, 3); if (!port) { failure_ = NoNetwork; return false; }
        if (!setup_.loopback && setup_.router) mapper.start(port);
        make_ = true; makeName_ = name; makePassword_ = password; makeRules_ = rules; saved.game = name; begin(Address::of4(127, 0, 0, 1, port)); save(); return failure_ == Ok;
    }
    bool connect(const std::string& text) {             // "name", "name:port" or an address
        leave(); lookup_ = std::make_unique<Lookup>(); if (!lookup_->start(text)) { lookup_.reset(); failure_ = BadAddress; return false; }
        saved.address = text; looking_ = true; save(); return true;
    }
    void connect(const Address& a) { if (canReturn() && a == saved.server) comeBack(); else { leave(); begin(a); } }
    void dismiss() { leave(true); }                     // the player has read why it failed; a seat in a running match stays theirs
    void comeBack() { const Address a = saved.server; const uint64_t t = saved.token; leave(true); begin(a, t); }
    bool ownPassword() const { return hosting() && !makePassword_.empty(); }   // the host's own screen says that friends need it
    void createRoom(const std::string& name, const std::string& password, const MatchRules& r) { if (line) { line->client.create(name, password, r, saved.people); saved.game = name; save(); } }
    void joinRoom(uint16_t id, const std::string& password) { if (line) { lockedRoom = 0; wrongPassword = false; line->client.join(id, password, saved.people); } }
    void leaveRoom() {                                  // back to the server's list, or out if the server has only this room
        if (!line) return; forget(); if (server.active() || line->client.roomLimit == 1) { leave(); return; } line->client.leave(); inside_ = false;
    }
    void leave(bool keepSeat = false) {
        if (line) line->close(); line.reset(); lookup_.reset(); server.stop(); mapper.stop(); looking_ = entering_ = make_ = alone_ = inside_ = wrongPassword = false; failure_ = Ok; lockedRoom = warnRoom = 0; warned_ = false; moved = 0; matchSeen = 0; pad = nullptr; if (!keepSeat) forget();
    }
    void close() { if (line && line->client.matchOn && !server.active()) { line.reset(); lookup_.reset(); } leave(true); finder.stop(); }   // closing the program in a match keeps the seat: the server notices and holds it
    void look(bool on) { if (on && !finder.active()) finder.start(setup_.loopback, setup_.ports); else if (!on && finder.active()) finder.stop(); }

    void tick() {                                       // once per game tick
        moved = 0; const double now = clockMs(); if (finder.active()) finder.update(now);
        if (looking_ && lookup_->done()) { const Address a = lookup_->take(); looking_ = false; lookup_.reset(); if (a.valid()) begin(a); else failure_ = BadAddress; }
        if (!line) return; Client& c = line->client;
        moved = line->frame([this](int local, int tick) { return pad ? pad(local, tick) : PadInput(); });
        if (c.where == Client::Lobby && !c.busy() && c.listed) {
            if ((alone_ || c.roomLimit == 1) && inside_) { const Code why = c.notice ? c.notice : NoSuchRoom; leave(); failure_ = why; return; }   // sent away, or the game is over
            if (make_) { make_ = false; line->client.create(makeName_, makePassword_, makeRules_, saved.people); }
            else if (c.answered && c.answer != Ok && alone_) { const Code why = c.answer; if (why == WrongPassword && !c.rooms.empty()) { entering_ = false; if (!lockedRoom) { lockedRoom = c.rooms[0].id; wrongPassword = true; } } else { leave(); failure_ = why; return; } }
            else if (entering_ && !c.answered) { if (c.roomLimit == 1 && c.rooms.size() == 1) { alone_ = true; if (!warned_ && blockedIn(c.rooms[0])) { warnRoom = c.rooms[0].id; entering_ = false; } else if (c.rooms[0].locked) { lockedRoom = c.rooms[0].id; entering_ = false; } else c.join(c.rooms[0].id, "", saved.people); } else entering_ = false; }
            else if (c.answered) entering_ = false;
        }
        if (c.where == Client::InRoom || c.where == Client::InMatch) {
            entering_ = false; inside_ = true; people(c);
            if (c.where == Client::InRoom && !c.busy() && !c.room.match && c.room.host != c.room.me && !c.room.members[c.room.me].ready) c.setReady(true);   // being on the room's screen is being ready, as in both originals
        }
        const uint64_t seat = c.matchOn && !server.active() ? c.token : 0;
        if (seat && (seat != saved.token || std::time(nullptr) - saved.when > 20)) { saved.token = seat; saved.server = c.server; saved.when = (long long)std::time(nullptr); save(); }
        else if (!seat && saved.token && c.where == Client::InRoom) forget();
    }

    void save() const {
        if (setup_.saveFile.empty()) return; FILE* f = fopen(setup_.saveFile.c_str(), "wb"); if (!f) return;
        fprintf(f, "name=%s\naddress=%s\ngame=%s\npeople=%d\n", saved.name.c_str(), saved.address.c_str(), saved.game.c_str(), saved.people);
        fprintf(f, "key=%s\nhide=%d\n", saved.key.c_str(), saved.hide); for (const auto* list : {&met, &blocks}) for (const Known& k : *list) fprintf(f, "%s=%016llx %s\n", list == &met ? "met" : "block", (unsigned long long)k.who, k.name.c_str());
        if (saved.token) { fprintf(f, "seat=%016llx ", (unsigned long long)saved.token); for (uint8_t b : saved.server.ip) fprintf(f, "%02x", b); fprintf(f, " %u %lld\n", saved.server.port, saved.when); }
        fclose(f);
    }
private:
    Setup setup_; std::unique_ptr<Lookup> lookup_; bool looking_ = false, entering_ = false, make_ = false, alone_ = false, inside_ = false, warned_ = false; Code failure_ = Ok; std::string makeName_, makePassword_; MatchRules makeRules_;
    void people(Client& c) {                            // who is in the room: remembered, and shown the door or without a name when blocked
        bool news = false; const Who mine = whoIs(c.id);
        for (int i = 0; i < 4; ++i) {
            MemberInfo& m = c.room.members[i]; if (!m.here || i == c.room.me || !m.who || m.who == mine) continue;
            if (!m.name.empty()) { auto at = std::find_if(met.begin(), met.end(), [&](const Known& k) { return k.who == m.who; }); if (at == met.end() || at->name != m.name) { if (at != met.end()) met.erase(at); met.insert(met.begin(), {m.who, m.name}); if (met.size() > 20) met.pop_back(); news = true; } }
            if (blocked(m.who)) { m.name.clear(); if (c.room.host == c.room.me && !c.busy()) c.kick(i, true); }
        }
        if (news) save();
    }
    void forget() { if (saved.token) { saved.token = 0; save(); } }
    void begin(const Address& a, uint64_t resume = 0) {
        line = std::make_unique<Line>(); line->trouble = setup_.trouble; if (!line->open(setup_.loopback)) { line.reset(); server.stop(); mapper.stop(); failure_ = NoNetwork; return; }
        Client& c = line->client; c.name = saved.name; c.id = playerId(saved.key); c.hide = saved.hide; c.boards = &boards; c.gbaBoards = &gbaBoards; c.content.rom = rom && !gbaBoards.empty(); c.content.boards = boardsHash(boards); c.content.gbaBoards = gbaBoards.empty() ? 0 : boardsHash(gbaBoards);
        entering_ = true; c.connect(a, clockMs(), resume);
    }
    void load() {
        read(); if (saved.key.size() != 32) { char b[33]; snprintf(b, sizeof b, "%016llx%016llx", (unsigned long long)random64(), (unsigned long long)random64()); saved.key = b; save(); }
    }
    void read() {
        FILE* f = setup_.saveFile.empty() ? nullptr : fopen(setup_.saveFile.c_str(), "rb"); if (!f) return; char b[512];
        while (fgets(b, sizeof b, f)) {
            std::string l = b; while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back(); const size_t e = l.find('='); if (e == std::string::npos) continue; const std::string k = l.substr(0, e), v = l.substr(e + 1);
            if (k == "name" && !v.empty()) saved.name = v.substr(0, kNameMax); else if (k == "address") saved.address = v; else if (k == "game" && !v.empty()) saved.game = v.substr(0, kNameMax); else if (k == "people") saved.people = std::max(1, std::min(3, atoi(v.c_str())));
            else if (k == "key") saved.key = v; else if (k == "hide") saved.hide = v == "1";
            else if ((k == "met" || k == "block") && v.size() > 17) { Known n; n.who = strtoull(v.substr(0, 16).c_str(), nullptr, 16); for (char ch : v.substr(17, kNameMax)) if (ch >= 32 && ch < 127) n.name += ch; auto& list = k == "met" ? met : blocks; if (n.who && list.size() < (k == "met" ? 20u : 500u)) list.push_back(n); }
            else if (k == "seat") { unsigned long long t = 0; char hex[33] = ""; unsigned port = 0; long long when = 0; if (sscanf(v.c_str(), "%16llx %32[0-9a-f] %u %lld", &t, hex, &port, &when) == 4 && strlen(hex) == 32 && port < 65536) { for (int i = 0; i < 16; ++i) { unsigned x = 0; sscanf(hex + 2 * i, "%2x", &x); saved.server.ip[i] = (uint8_t)x; } saved.server.port = (uint16_t)port; saved.token = t; saved.when = when; } }
        }
        fclose(f);
    }
};

} } // namespace ccr::net
