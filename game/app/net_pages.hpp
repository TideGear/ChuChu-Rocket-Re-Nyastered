// What the online screens do, for both looks: the pages, their rows and what each row starts. DcNetMode and MobileNetMode draw them.
#pragma once
struct NetPages : Screen {
    enum Page { Players, Servers, Rooms, Room, Seat, Rules, Leave, Met, Person, Reasons, Warn };
    enum Act { None, HostGame, Found, Return, Last, TypeAddress, MyName, NewRoom, Enter, Refresh, Start, Side, OpenRules, Quit, Sit, Cpu, OpenSeat, Kick, Rule, Stay, Out, Rejoin, People, HideMine, OpenMet, OpenPerson, Block, Report, Why, KeepOut, Anyway };
    struct Row { std::string left, right; Act act = None; int arg = 0; std::string about; bool on = true; };
    Page page = Players; int sel = 0, top = 0, ticks = 0, seat = 0, people = 1; const char* destination = nullptr; std::string message; bool failed = false;
    enum Ask { NoAsk, AskGame, AskGamePassword, AskRoom, AskRoomPassword, AskJoin, AskAddress, AskName } ask = NoAsk; std::string gameName; uint16_t joinId = 0; bool sentRules = false; net::Who who = 0; Page metFrom = Servers, whyFrom = Seat; bool reporting = false; Act tried = None; int openedAt = -1000, sitter = -1;   // who: the person of the pages Person and Reasons; tried: the row that started the connection; openedAt, sitter: when the seat page opened, and whose seat it shows (-1: nobody's)
    virtual int words(App&) const { return 0; }          // the language of the words
    virtual void openKeyboard(const std::string& text, int most) = 0;
    virtual bool typing() const = 0;
    virtual bool hasPlayersPage(App&) const { return false; }
    std::string t(App& a, int id, const std::string& in = {}) const { return netText(words(a), id, in); }
    void begin(App& a) {
        people = a.online.saved.people; const bool ready = a.readyOnline(); if (!ready) say(t(a, tNoStages)), failed = true;
        if (a.online.stage() == net::Online::Room || a.online.stage() == net::Online::Match) { page = Room; a.online.rules = a.online.client()->room.rules; sentRules = true; } else if (a.online.stage() == net::Online::Rooms) page = Rooms; else if (a.online.stage() != net::Online::Closed || !hasPlayersPage(a)) page = Servers;
        if (!a.online.rulesSet) { a.online.rules = a.onlineRules(false, 24, 3); a.online.rulesSet = true; } a.online.look(page == Servers);
        if (a.headless) if (const char* p = getenv("CCR_NET_PAGE")) { page = (Page)std::clamp(atoi(p), 0, (int)Warn); seat = page == Seat; if (page >= Person && !a.online.met.empty()) who = a.online.met[0].who; a.online.look(page == Servers); }
    }
    ~NetPages() override { if (gApp) gApp->online.look(false); }
    void say(const std::string& text) { message = text; }
    static std::string fit(std::string s, size_t n) { if (s.size() > n) s.resize(n); for (char& c : s) if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7e) c = '?'; return s; }

    // ---- the lists
    static constexpr int kRules = 17;
    std::string onOff(App& a, int v) const { return t(a, v ? tOn : tOff); }
    std::string ruleName(App& a, int i) const { return i < 13 ? t(a, tRule0 + i) : t(a, tRuleHandicap, std::to_string(i - 12)); }
    std::string ruleValue(App& a, const MatchRules& r, int i) const {
        switch (i) { case 0: return t(a, r.team ? tTeamBattle : tBattle); case 1: return r.stage == 24 ? "?" : std::to_string(r.stage + 1); case 2: return r.gbaBoards ? "GBA" : "Dreamcast"; case 3: return t(a, tMinutes, std::to_string(r.minutes)); case 4: return std::to_string(r.wins + 1); case 5: return std::to_string(r.speed + 1); case 6: return t(a, r.highMice ? tHigh : tNormal);
            case 7: return onOff(a, r.rotateOwn); case 8: return onOff(a, r.gbaRoulette); case 9: return r.gbaCats ? "GBA" : "Dreamcast"; case 10: return r.field == 2 ? "GBA" : r.field == 1 ? "Mobile" : "Dreamcast"; case 11: return r.gbaCpu ? "GBA" : "Dreamcast"; case 12: return t(a, r.randomNext ? tRandomStage : tNextStage); default: return std::to_string(r.handicap[i - 13]); }
    }
    static bool ruleIsGba(int i) { return i == 2 || i == 8 || i == 9 || i == 11 || i == 12; }
    static void changeRule(MatchRules& r, int i, int d, bool rom) {
        auto turn = [d](uint8_t& v, int lo, int hi) { const int n = hi - lo + 1; v = (uint8_t)(lo + ((v - lo + d) % n + n) % n); };
        switch (i) { case 0: turn(r.team, 0, 1); break; case 1: turn(r.stage, 0, 24); break; case 2: turn(r.gbaBoards, 0, 1); break; case 3: turn(r.minutes, 1, 3); break; case 4: turn(r.wins, 0, 4); break; case 5: turn(r.speed, 0, 4); break; case 6: turn(r.highMice, 0, 1); break; case 7: turn(r.rotateOwn, 0, 1); break;
            case 8: turn(r.gbaRoulette, 0, 1); break; case 9: turn(r.gbaCats, 0, 1); break; case 10: turn(r.field, 0, rom ? 2 : 1); break; case 11: turn(r.gbaCpu, 0, 1); break; case 12: turn(r.randomNext, 0, 1); break; default: turn(r.handicap[i - 13], 0, 5); }
    }
    std::string level(App& a, int l) const { return t(a, tLevel0 + std::clamp(l, 0, 4)); }
    const net::RoomInfo* room(App& a) const { return a.online.client() ? &a.online.client()->room : nullptr; }
    std::string seatName(App& a, int p) const { const auto& r = *room(a); const auto& s = r.seats[p]; if (s.kind == net::SeatInfo::Computer) return "CPU " + level(a, s.level); if (s.kind == net::SeatInfo::Open) return "(" + t(a, tOpen) + ")"; std::string n = r.members[s.member].name; if (n.empty()) n = t(a, tPlayer); if (s.local) n = n.substr(0, 14) + " " + std::to_string(s.local + 1); return n; }
    std::string title(App& a) const { switch (page) { case Servers: return t(a, tServer); case Rooms: return t(a, tRooms); case Room: return room(a) ? fit(room(a)->name, 21) : ""; case Seat: return t(a, tPlayer) + " " + std::to_string(seat + 1); case Rules: return t(a, tRules); case Met: return t(a, tPlayersMet); case Person: return fit(a.online.knownName(who), 21); case Reasons: return t(a, tReport); case Warn: return t(a, tRooms); default: return t(a, tMenu); } }
    std::vector<Row> rows(App& a) const {
        std::vector<Row> v; net::Online& o = a.online; const net::Client* c = o.client();
        if (page == Servers) {
            if (o.canReturn()) v.push_back({t(a, tBackToGame), "", Return, 0, "Your last game\nReturn to the game you\nwere playing.\n\nPress A to enter"});
            v.push_back({t(a, tHostGame), "", HostGame, 0, "Host a game\nOther players come to\nyou. You can set a\npassword if you want to.\nPress A to create"});
            for (size_t i = 0; i < o.finder.found.size(); ++i) { const auto& f = o.finder.found[i]; v.push_back({fit(f.name, 16), f.sameVersion ? "" : t(a, tUpdate), Found, (int)i, "Nearby game\nThis game is in your own\nnetwork.\n\nPress A to enter", f.sameVersion}); }
            if (!o.saved.address.empty()) v.push_back({fit(o.saved.address, 22), "", Last, 0, "Server\nThe address you typed\nlast.\n\nPress A to enter"});
            v.push_back({t(a, tEnterAddress), "", TypeAddress, 0, "Enter an address\nType the address of a\nserver or of the player\nwho hosts.\nPress A to enter"});
            if (!hasPlayersPage(a)) v.push_back({t(a, tPeopleHere), std::to_string(o.saved.people), People, 0, ""});
            v.push_back({t(a, tName), fit(o.saved.name, 16), MyName, 0, "Player\nThe name the others see.\n\n\nPress A to enter"});
            v.push_back({t(a, tMyAddress), t(a, o.saved.hide ? tHidden : tShown), HideMine, 0, "My address\nHidden: only the server\nor host sees it. Moves\ntake a little longer.\nPress A to change"}); v.push_back({t(a, tPlayersMet), "", OpenMet, 0, "Players met\nBlock or unblock people\nfrom your last rooms.\n\nPress A to enter"}); v.push_back({t(a, tExit), "", Quit, 0, "Exit\nLeave your current\nlocation.\n\nPress A to exit"});
        } else if (page == Rooms && c) {
            v.push_back({t(a, tCreateRoom), "", NewRoom, 0, "Create a room\nCreate a new room.\nYou can set a password\nif you want to.\nPress A to create"});
            for (const auto& r : c->rooms) v.push_back({fit(r.name, 16), std::string(r.locked ? "*" : "") + std::to_string(r.people) + "/4", Enter, r.id, std::string("Rooms\n") + (r.team ? "Team Battle" : "4P Battle") + (r.playing ? ", playing" : "") + (r.locked ? "\nA password is needed." : "\n") + (r.rom ? "\nNeeds the GBA game." : "\n") + "\nPress A to enter"});
            if (c->pages > 1) v.push_back({t(a, tMoreRooms), std::to_string(c->page + 1) + "/" + std::to_string(c->pages), Refresh, (c->page + 1) % c->pages, "Rooms\nShow the next rooms.\n\n\nPress A to enter"}); v.push_back({t(a, tExit), "", Quit, 0, "Exit\nLeave your current\nlocation.\n\nPress A to exit"});
        } else if (page == Room && c) {
            const auto& r = c->room; if (r.match) v.push_back({t(a, tJoinGame), "", Rejoin, 0, "Join the game\nThe others are playing.\nTake your seat again.\n\nPress A to enter"});
            else if (o.isHost()) v.push_back({t(a, tStartGame), "", Start, 0, "Start game\nStart an online game.\nComputers play in open\nseats.\nPress A to start"}); else v.push_back({t(a, tHostStarts), "", None, 0, "Start game\nPlease wait until the\nhost starts the game.", false});
            for (int p = 0; p < 4; ++p) v.push_back({std::to_string(p + 1) + " " + fit(seatName(a, p), 17), r.rules.team ? (p & 1 ? "B" : "A") : "", Side, p, std::string("Player ") + std::to_string(p + 1) + (r.rules.team ? p & 1 ? "\nTeam B: players 2 and 4\n" : "\nTeam A: players 1 and 3\n" : "\n\n") + pingText(a, p) + "\n\nPress A to change"});
            v.push_back({t(a, tRules), "", OpenRules, 0, std::string("Rules\n") + (o.isHost() ? "Stage, time, speed and\nmore. The same rules\ncount for everyone.\nPress A to change" : "What the host has chosen\nfor this room.\n\nPress A to see")}); v.push_back({t(a, tExit), "", Quit, 0, "Exit\nLeave your current\nlocation.\n\nPress A to exit"});
        } else if (page == Seat && c) {
            const auto& r = c->room; const auto& s = r.seats[seat]; int mine = 0; for (const auto& q : r.seats) mine += q.kind == net::SeatInfo::Person && q.member == r.me;
            if (s.kind != net::SeatInfo::Person) { for (int l = 0; l < mine; ++l) v.push_back({mine > 1 ? t(a, tPlayerHere, std::to_string(l + 1)) : t(a, tPlayHere), "", Sit, l, "Player\nTake this place. In Team\nBattle this also chooses\nyour side.\nPress A to enter"});
                if (o.isHost()) { for (int l = 0; l < 5; ++l) v.push_back({"CPU " + level(a, l), "", Cpu, l, "Computer\nA computer plays here.\n\n\nPress A to enter"}); v.push_back({t(a, tOpen), "", OpenSeat, 0, "Open\nKeep this place free for\nanother player.\n\nPress A to enter"}); } }
            else if (s.member != r.me) {
                if (o.isHost()) { v.push_back({t(a, tRemovePlayer), "", Kick, s.member, "Remove player\nSend this player out of\nthe room.\n\nPress A to enter"}); v.push_back({t(a, tKeepOut), "", KeepOut, s.member, "Keep out\nRemove this player, who\ncannot come back into\nthis room.\nPress A to enter"}); }
                personRows(a, v, r.members[s.member].who); }
            v.push_back({t(a, tBack), "", Quit, 0, "Exit\nReturn to the room.\n\n\nPress A to exit"});
        } else if (page == Rules) {
            const MatchRules& r = shownRules(a); for (int i = 0; i < kRules; ++i) if (o.rom || !ruleIsGba(i) || ruleOn(r, i)) v.push_back({ruleName(a, i), ruleValue(a, r, i), Rule, i, "Rules\n" + ruleHelp(i), o.isHost() || !c});
            v.push_back({t(a, tBack), "", Quit, 0, "Exit\nReturn to the room.\n\n\nPress A to exit"});
        } else if (page == Met) {
            for (const auto& k : o.met) v.push_back({fit(k.name, o.blocked(k.who) ? 14 : 16), o.blocked(k.who) ? t(a, tBlocked) : "", OpenPerson, (int)(&k - o.met.data()), metHelp(a)});
            for (const auto& k : o.blocks) if (std::none_of(o.met.begin(), o.met.end(), [&](const auto& m) { return m.who == k.who; })) v.push_back({fit(k.name, 14), t(a, tBlocked), OpenPerson, 1000 + (int)(&k - o.blocks.data()), metHelp(a)});
            if (v.empty()) v.push_back({t(a, tNobodyMet), "", None, 0, "Players met\nPeople you share a room\nwith are listed here.", false}); v.push_back({t(a, tBack), "", Quit, 0, "Exit\nReturn to the menu.\n\n\nPress A to exit"});
        } else if (page == Person) { personRows(a, v, who); v.push_back({t(a, tBack), "", Quit, 0, "Exit\nReturn to the list.\n\n\nPress A to exit"});
        } else if (page == Reasons) {
            for (int i = 0; i < 3; ++i) v.push_back({t(a, tWhyName + i), "", Why, i, "Report\nThe owner of the server\ngets your report.\n\nPress A to send"}); v.push_back({t(a, tBack), "", Quit, 0, "Exit\nSend no report.\n\n\nPress A to exit"});
        } else if (page == Warn) {
            v.push_back({t(a, tJoinAnyway), "", Anyway, 0, "Rooms\nA player you blocked is\nin this room.\n\nPress A to enter"}); v.push_back({t(a, tBack), "", Quit, 0, "Exit\nDo not enter this room.\n\n\nPress A to exit"});
        } else if (page == Leave) { v.push_back({t(a, tContinue), "", Stay, 0, "Menu\n\n\n\nPress A to enter"}); v.push_back({t(a, tPlayersMet), "", OpenMet, 0, std::string("Players met\nBlock or ") + (reports(a) ? "report" : "unblock") + " people\nfrom your last rooms.\n\nPress A to enter"}); v.push_back({t(a, tDisconnect), "", Out, 0, o.hosting() ? "Disconnect\nYou are the host: this\ncloses it for everyone.\n\nPress A to exit" : "Disconnect\nLeave your current\nlocation.\n\nPress A to exit"}); }
        return v;
    }
    std::string metHelp(App& a) const { return std::string("Players met\nBlock or ") + (reports(a) ? "report" : "unblock") + " this\nplayer.\n\nPress A to enter"; }
    void personRows(App& a, std::vector<Row>& v, net::Who w) const {
        const net::Online& o = a.online; const bool is = o.blocked(w); v.push_back({t(a, is ? tUnblock : tBlock), "", Block, 0, is ? "Unblock\nThis player may join\nyour games again.\n\nPress A to change" : "Block\nKeep this player out of\nyour games and hide the\nname.\nPress A to change"});
        if (reports(a)) v.push_back({t(a, tReport), "", Report, 0, "Report\nTell the owner of the\nserver about them.\n\nPress A to enter"});
    }
    static bool ruleOn(const MatchRules& r, int i) { return i == 2 ? r.gbaBoards : i == 8 ? r.gbaRoulette : i == 9 ? r.gbaCats : i == 11 ? r.gbaCpu : i == 12 && r.randomNext; }
    static std::string ruleHelp(int i) {
        static const char* const h[kRules] = {"4P Battle: everyone for\nthemselves. Team Battle:\n1 and 3 against 2 and 4.", "The first stage.\n? is a surprise.", "The battle stages of the\nGame Boy Advance game.", "The length of a round.", "Rounds to win for the\ngame.", "1 is slow, 5 is fast.", "How often the ? mice\ncome.", "On: turn your own arrows\nby placing again.",
            "All 13 events of the\nGame Boy Advance game.", "How cats grow and what\nthey cost: as on the GBA\nor not.", "The speeds of one of the\nversions.", "How the computers think.", "The order of the stages.", "0 is none, 5 is hardest.", "0 is none, 5 is hardest.", "0 is none, 5 is hardest.", "0 is none, 5 is hardest."}; return h[i];
    }
    std::string pingText(App& a, int p) const {         // who plays there and how good the line is: a device's line says nothing about its own players, and Host stands once
        const auto& r = *room(a); const auto& s = r.seats[p]; if (s.kind == net::SeatInfo::Open) return "Free for a player."; if (s.kind != net::SeatInfo::Person) return "A computer plays here."; const auto& m = r.members[s.member];
        return !m.connected ? t(a, tGone) : s.member == r.host && !s.local ? t(a, tHost) : s.member == r.me ? t(a, tYou) : "Ping " + std::to_string(m.ping) + " ms";
    }
    bool reports(App& a) const { return a.online.line && a.online.line->client.takesReports; }
    const MatchRules& shownRules(App& a) const { const net::RoomInfo* r = room(a); return a.online.isHost() || !r ? a.online.rules : r->rules; }

    // ---- what a row does
    void go(Page p) { page = p; sel = top = 0; if (gApp) gApp->online.look(p == Servers); }
    void open(Ask what, const std::string& text, int most) { ask = what; openKeyboard(text, most); }
    virtual std::string typed() const = 0;
    virtual const char* home() const { return "MENU"; }
    void entered(App& a) {
        const std::string t = [&] { std::string s = typed(); while (!s.empty() && s.back() == ' ') s.pop_back(); return s; }(); const Ask was = ask; ask = NoAsk; net::Online& o = a.online; a.playSfx(2);
        if ((was == AskGame || was == AskRoom || was == AskName) && o.words.bad(t)) { say(this->t(a, tOtherName)); return; }
        switch (was) {
        case AskGame: case AskRoom: gameName = t.empty() ? "ChuChu Rocket!" : t; open(was == AskGame ? AskGamePassword : AskRoomPassword, "", 16); return;
        case AskGamePassword: tried = HostGame; o.host(gameName, t, o.rules); break; case AskRoomPassword: o.createRoom(gameName, t, o.rules); break; case AskJoin: o.joinRoom(joinId, t); break;
        case AskAddress: if (!t.empty()) tried = o.connect(t) ? Last : TypeAddress;   /* what cannot be an address is not kept */ break; case AskName: if (!t.empty()) { o.saved.name = t; o.save(); } break; default: break; }
    }
    void cancelled(App& a) { const Ask was = ask; ask = NoAsk; if (was == AskJoin && a.online.client() && a.online.client()->roomLimit == 1) a.online.leave(); }
    void act(App& a, int turn = 0) {                    // turn: Left / Right on a rule
        const auto v = rows(a); if (sel >= (int)v.size()) return; const Row& r = v[(size_t)sel]; net::Online& o = a.online; net::Client* c = o.client(); if (turn && r.act != Rule && r.act != People) return;
        if (!r.on || r.act == None) { a.playSfx(0x13); return; } if (page == Seat && (r.act == Kick || r.act == KeepOut || r.act == Block) && ticks - openedAt < 30) return;   /* the second press of a double press that opened the seat */ a.playSfx(r.act == Quit || r.act == Out ? 3 : r.act == Rule || r.act == People ? 1 : 2);
        switch (r.act) {
        case HostGame: open(AskGame, o.saved.game, 16); break; case Found: tried = Found; if (r.arg < (int)o.finder.found.size()) o.connect(o.finder.found[(size_t)r.arg].address); break; case Return: o.comeBack(); break; case Last: { tried = Last; const std::string t = o.saved.address; o.connect(t); break; }
        case TypeAddress: open(AskAddress, o.saved.address, 48); break; case MyName: open(AskName, o.saved.name, 16); break; case NewRoom: open(AskRoom, o.saved.game, 16); break; case Refresh: c->showPage(r.arg); sel = top = 0; break;
        case Enter: { bool warn = false; for (const auto& l : c->rooms) warn |= l.id == r.arg && o.blockedIn(l); joinId = (uint16_t)r.arg; if (warn) go(Warn); else enter(a); break; }
        case Anyway: go(Rooms); if (o.warnRoom) o.joinAnyway(); else enter(a); break; case HideMine: o.saved.hide = !o.saved.hide; o.save(); break;
        case OpenMet: metFrom = page; go(Met); break; case OpenPerson: { const auto& list = r.arg < 1000 ? o.met : o.blocks; const size_t i = (size_t)(r.arg % 1000); if (i < list.size()) { who = list[i].who; go(Person); } break; }
        case Block: { const bool host = o.isHost(); if (page == Seat) who = c->room.members[c->room.seats[seat].member].who; o.block(who, !o.blocked(who)); if (page == Seat && host) go(Room); break; }
        case Report: if (page == Seat) who = c->room.members[c->room.seats[seat].member].who; whyFrom = page; go(Reasons); break; case Why: c->report(who, (net::Reason)r.arg); reporting = true; go(whyFrom); break; case KeepOut: c->kick(r.arg, true); go(Room); break;
        case Start: c->start(); break; case Rejoin: c->intoMatch(); break; case Side: seat = r.arg; go(Seat); openSeat(a); break; case OpenRules: go(Rules); break;
        case Sit: c->takeSeat(r.arg, seat); go(Room); sel = 1 + seat; break; case Cpu: c->setComputer(seat, true, r.arg); go(Room); sel = 1 + seat; break; case OpenSeat: c->setComputer(seat, false, 3); go(Room); sel = 1 + seat; break; case Kick: c->kick(r.arg); go(Room); break;
        case Rule: changeRule(o.rules, r.arg, turn ? turn : 1, o.rom); sentRules = false; break; case Stay: go(Room); break; case Out: o.leaveRoom(); go(o.client() ? Rooms : Servers); break;
        case People: { const int most = canPlay(a); o.saved.people = (o.saved.people - 1 + (turn ? turn : 1) + most) % most + 1; o.save(); break; }
        case Quit: back(a, false); break; default: break; }
    }
    int sitting(App& a) const { const auto& s = room(a)->seats[seat]; return s.kind == net::SeatInfo::Person ? s.member : -1; }
    void openSeat(App& a) { sitter = sitting(a); openedAt = ticks; top = 0; sel = sitter < 0 ? 0 : (int)rows(a).size() - 1; }   // somebody sits there: Back is chosen, not Remove player
    void enter(App& a) { bool locked = false; for (const auto& l : a.online.client()->rooms) if (l.id == joinId) locked = l.locked; if (locked) open(AskJoin, "", 16); else a.online.joinRoom(joinId, ""); }
    void back(App& a, bool cue = true) {
        if (cue) a.playSfx(3);
        if (page == Players) destination = home(); else if (page == Servers) { if (hasPlayersPage(a)) go(Players); else destination = home(); } else if (page == Rooms) { a.online.leave(); go(Servers); } else if (page == Room) go(Leave); else if (page == Met) go(metFrom); else if (page == Person) go(Met); else if (page == Reasons) go(whyFrom); else if (page == Warn) { if (a.online.warnRoom) { a.online.leave(); go(Servers); } else go(Rooms); } else { const Page was = page; go(Room); if (was == Rules) sel = 5; else if (was == Seat) sel = 1 + seat; }
    }
    int canPlay(App& a) const { int n = 0; if (a.pads) n = (int)a.pads->devices.size(); return std::clamp(n + 1, 1, 3); }   // player 1 has the keyboard, the mouse or the screen; the others a controller each
    void choosePlayers(App& a, int n) { if (n > canPlay(a)) { a.playSfx(0x13); return; } a.playSfx(2); people = n; a.online.saved.people = n; a.online.save(); go(Servers); }

    bool busy(App& a) const { const auto s = a.online.stage(); return s == net::Online::LookingUp || s == net::Online::Connecting; }
    std::string busyText(App& a) const { const net::Client* c = a.online.client(); return t(a, c && c->where == net::Client::Lobby && c->roomLimit == 1 && !a.online.hosting() ? tJoining : tConnecting); }   // the server has answered: now the room
    bool window(App& a) const { return !message.empty() || busy(a); }
    void windowPress(App& a, bool ok, bool no) {        // the green window: A closes a message, B gives up waiting
        if (!message.empty()) { if (ok || no) { message.clear(); a.playSfx(ok ? 2 : 3); if (failed) destination = home(); } } else if (no || ok) { a.online.leave(); a.playSfx(3); }
    }
    void move(App& a, int d) { const int n = page == Players ? 3 : (int)rows(a).size(); if (n < 1) return; sel = (sel + d + n) % n; a.playSfx(0); }
    void tick(App& a) override {
        ++ticks; net::Online& o = a.online; net::Client* c = o.client(); const auto s = o.stage();
        if (s == net::Online::Failed) { if (message.empty() && !typing()) { say(t(a, netText(o.failure()))); o.dismiss(); go(Servers); a.playSfx(0x13); const auto v = rows(a); for (size_t i = 0; i < v.size(); ++i) if (tried != None && v[i].act == tried) { sel = (int)i; break; } tried = None; } return; }   // on the row that was tried, to try again
        if (o.lockedRoom && !typing() && message.empty()) { joinId = o.lockedRoom; const bool wrong = o.wrongPassword; open(AskJoin, "", 16); if (wrong) { say(t(a, tWrongPassword)); o.wrongPassword = false; } return; }
        if (c && c->answered && c->answer != net::Ok) { const net::Code why = c->answer; c->answered = false; if (why == net::NeedsRom || why == net::OtherBoards) { o.rules = c->room.rules; sentRules = true; } if (!o.lockedRoom) { say(t(a, netText(why))); a.playSfx(0x13); } }
        if (reporting && c && c->answered) { reporting = false; if (c->answer == net::Ok) say(t(a, tReported)); }
        if (o.warnRoom && page != Warn) { go(Warn); a.playSfx(0x13); }
        if (s == net::Online::Room) { tried = None; if (page < Room || page == Warn) { go(Room); a.playSfx(2); o.rules = c->room.rules; sentRules = true; }
            if (c->room.match && (page == Seat || page == Rules || page == Reasons)) go(Room);
            if (page == Seat && sitting(a) != sitter) openSeat(a);   // a player came or went, and the rows with them
            if (o.isHost() && !sentRules && !c->busy() && !c->room.match) { sentRules = true; c->setRules(o.rules); } else if (!o.isHost()) { o.rules = c->room.rules; sentRules = true; } }
        else if (s == net::Online::Rooms && page != Rooms && page != Warn) go(Rooms); else if (s == net::Online::Closed && page > Servers && page != Met && page != Person && !a.headless) go(Servers);
        if (c && c->where == net::Client::Lobby && (c->notice == net::Kicked || c->notice == net::Banned) && message.empty()) { say(t(a, netText(c->notice))); c->notice = net::Ok; }
    }
    const char* next() override { return std::exchange(destination, nullptr); }

};
