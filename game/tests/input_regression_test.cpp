#define main ccrApplicationMain
#include <random>
#include "../app/main.cpp"
#undef main

static void check(bool passed, const char* name) {
    if (!passed) { fprintf(stderr, "FAILED: %s\n", name); std::exit(1); }
    printf("passed: %s\n", name);
}

// The online screens in both looks: hosting with a name and a password, rules, seats, a friend who joins, starting, leaving; and no text wider than its window. Only this computer's own address is used.
template<class Mode> static void netPagesLook(App& app, Mode& m, const std::string& look) {
    uint16_t port = 0; { net::Udp u; port = u.open(0, true); }   // a free port of this run's own
    net::Online friendly; { net::Online::Setup s; s.loopback = true; s.ports = {port}; app.online.setup(s); friendly.setup(s); friendly.boards = app.online.boards; friendly.gbaBoards = app.online.gbaBoards; friendly.rom = app.online.rom; friendly.saved.name = "Bea"; }
    auto key = [&](SDL_Keycode k) { SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.keysym.sym = k; m.event(app, e); };
    auto fits = [&] { if (!app.dcLook) return true; for (const auto& r : m.rows(app)) { if (r.left.size() + r.right.size() > 22) { printf("too wide: %s %s\n", r.left.c_str(), r.right.c_str()); return false; } size_t from = 0; int lines = 0;
        while (from <= r.about.size()) { const size_t end = std::min(r.about.find('\n', from), r.about.size()); if (end - from + (lines ? 0 : 6) > 24 || ++lines > 5) { printf("does not fit: %s\n", r.about.c_str()); return false; } from = end + 1; } } return true; };
    auto until = [&](auto done) { for (int i = 0; i < 4000; ++i) { app.online.tick(); friendly.tick(); m.tick(app); m.draw(app, 1); if (done()) return true; SDL_Delay(1); } return false; };
    auto pick = [&](int act, int arg = -1) { const auto v = m.rows(app); for (size_t i = 0; i < v.size(); ++i) if (v[i].act == act && (arg < 0 || v[i].arg == arg)) { m.sel = (int)i; key(SDLK_RETURN); return true; } return false; };
    auto named = [&](const char* what) { return look + ": " + what; };
    if (m.page == NetPages::Players) key(SDLK_RETURN);
    check(m.page == NetPages::Servers && fits(), named("the list of games opens").c_str());
    { const bool hid = app.online.saved.hide; check(pick(NetPages::HideMine) && app.online.saved.hide != hid && fits() && pick(NetPages::HideMine) && app.online.saved.hide == hid, named("My address can be hidden").c_str()); }
    check(pick(NetPages::HostGame) && m.typing(), named("Host a game asks for a name").c_str()); { SDL_Event e{}; e.type = SDL_TEXTINPUT; strcpy(e.text.text, "X"); m.event(app, e); } check(m.typed() == "ChuChu Rocket!X", named("a keyboard types the name").c_str()); key(SDLK_BACKSPACE); key(SDLK_RETURN);
    check(m.typing() && m.typed().empty(), named("then for a password").c_str()); { SDL_Event e{}; e.type = SDL_TEXTINPUT; strcpy(e.text.text, "abc"); m.event(app, e); } key(SDLK_RETURN);
    check(until([&] { return m.page == NetPages::Room && app.online.isHost(); }) && fits(), named("the room opens").c_str());
    pick(NetPages::OpenRules); const int time = app.online.rules.minutes; bool found = false; { const auto v = m.rows(app); for (size_t i = 0; i < v.size(); ++i) if (v[i].act == NetPages::Rule && v[i].arg == 3) { m.sel = (int)i; found = true; } } key(SDLK_LEFT);
    const int want = (time - 2 + 3) % 3 + 1; check(found && fits() && until([&] { return app.online.client()->room.rules.minutes == want; }), named("a changed rule reaches the room").c_str()); key(SDLK_ESCAPE);
    friendly.connect("127.0.0.1:" + std::to_string(port)); check(until([&] { return friendly.lockedRoom != 0; }), named("a friend is asked for the password").c_str()); friendly.joinRoom(friendly.lockedRoom, "abc");
    pick(NetPages::Side, 1); check(m.page == NetPages::Seat && m.sel == 0, named("an open seat starts on its first row").c_str()); check(until([&] { return m.sitter >= 0; }) && m.rows(app)[(size_t)m.sel].act == NetPages::Quit, named("a friend who sits down there moves the choice to Back").c_str()); m.go(NetPages::Room);
    check(until([&] { return friendly.stage() == net::Online::Room; }) && friendly.client()->room.rules.minutes == want, named("the friend comes in and has the same rules").c_str());
    check(until([&] { const auto& q = app.online.client()->room.seats[1]; return q.kind == net::SeatInfo::Person; }) && m.seatName(app, 1) == "Bea" && fits(), named("the friend's name is on seat 2").c_str());
    { const net::Who bea = app.online.client()->room.members[1].who; pick(NetPages::Side, 1); check(m.page == NetPages::Seat && m.rows(app)[(size_t)m.sel].act == NetPages::Quit, named("a taken seat opens on Back").c_str());
      for (int act : {NetPages::Kick, NetPages::KeepOut, NetPages::Block}) pick(act); check(m.page == NetPages::Seat && app.online.client()->room.members[1].here && !app.online.blocked(bea) && !app.online.client()->busy(), named("a double press sends nobody away").c_str()); { int n = 0; until([&] { return ++n > 30; }); }
      check(m.pingText(app, 0) == m.t(app, tHost) && m.pingText(app, 1).rfind("Ping ", 0) == 0 && m.pingText(app, 3) == "Free for a player.", named("the seats say who hosts, how good the line is and what is free").c_str());
      check(m.page == NetPages::Seat && fits() && NetPages::Row(m.rows(app)[1]).act == NetPages::KeepOut && pick(NetPages::Block) && app.online.blocked(bea), named("the friend can be blocked").c_str());
      check(until([&] { return friendly.stage() == net::Online::Failed; }) && friendly.failure() == net::Banned, named("and is sent away").c_str()); friendly.dismiss(); until([&] { return !app.online.client()->room.members[1].here; });
      m.back(app); check(m.page == NetPages::Leave && pick(NetPages::OpenMet) && m.page == NetPages::Met && fits() && m.rows(app)[0].left == "Bea" && !m.rows(app)[0].right.empty(), named("Players met lists the friend as blocked").c_str()); m.sel = 0; key(SDLK_RETURN);
      check(m.page == NetPages::Person && fits() && pick(NetPages::Block) && !app.online.blocked(bea), named("Unblock").c_str()); m.back(app); m.back(app); check(m.page == NetPages::Leave && pick(NetPages::Stay) && m.page == NetPages::Room, named("and back to the room").c_str());
      friendly.block(net::whoIs(net::playerId(app.online.saved.key)), true); friendly.connect("127.0.0.1:" + std::to_string(port)); check(until([&] { return friendly.warnRoom != 0; }), named("a game with a blocked player gives a warning").c_str()); friendly.joinAnyway(); check(until([&] { return friendly.lockedRoom != 0; }), named("which can be passed").c_str()); friendly.joinRoom(friendly.lockedRoom, "abc"); check(until([&] { return friendly.stage() == net::Online::Room && app.online.client()->room.members[1].here; }), named("the friend is back").c_str());
      m.page = NetPages::Reasons; check(fits() && m.rows(app).size() == 4, named("the reasons of a report").c_str()); m.page = NetPages::Warn; check(fits() && m.rows(app).size() == 2, named("the warning").c_str()); m.go(NetPages::Room); }
    pick(NetPages::Side, 2); check(m.page == NetPages::Seat && fits() && pick(NetPages::Cpu, 1), named("a seat can get a computer").c_str()); check(until([&] { const auto& q = app.online.client()->room.seats[2]; return q.kind == net::SeatInfo::Computer && q.level == 1; }), named("and the room shows it").c_str());
    { MatchRules r = app.online.client()->room.rules; r.wins = 0; app.online.client()->setRules(r); } until([&] { return !app.online.client()->busy(); }); check(until([&] { const auto& q = app.online.client()->room; bool ready = true; for (int i = 0; i < 4; ++i) ready &= i == q.me || !q.members[i].here || q.members[i].ready; return q.rules.wins == 0 && ready; }), named("one win is enough").c_str());
    check(until([&] { return !app.online.client()->busy(); }) && pick(NetPages::Start) && until([&] { return app.online.newMatch() && friendly.client()->matchOn; }), named("Start game starts it for both").c_str());
    for (net::Client* c : {app.online.client(), friendly.client()}) for (BattleMatch* b : {&c->session.confirmed, &c->session.predicted}) { check(b->tick < 60, "the match has only begun"); b->game.roundFrames = 200; b->game.score.player[0] = 500; }   // a round of three seconds, which player 1 wins whatever the match's random mice bring
    { BattleMode battle; check(battle.loadOnline(app, app.online), named("the online battle opens").c_str()); bool over = false; std::vector<int> counted;
      for (const double end = net::clockMs() + 25000; !over && net::clockMs() < end; SDL_Delay(4)) { app.online.tick(); friendly.tick(); battle.tick(app); over = battle.mode == 5; for (const auto& b : battle.banners) if (b.kind == 0 && b.mode < 3 && (counted.empty() || counted.back() != b.mode)) counted.push_back(b.mode); }
      check(counted == std::vector<int>{2, 1, 0}, named("the last three seconds are counted 3, 2, 1").c_str());
      check(over && battle.wins[0] == 1 && battle.roundWinner == 0, named("the last round ends in the winner's screen").c_str()); battle.unhookMatch(); }
    app.online.client()->backToRoom(); m.sentRules = false; m.begin(app); { int n = 0; until([&] { return ++n > 150 && !app.online.client()->busy(); }); } check(m.message.empty() && app.online.client()->room.match, named("the host comes back while a friend still looks at the result: no message").c_str());
    friendly.leave(); m.back(app); check(m.page == NetPages::Leave && fits() && pick(NetPages::Out) && until([&] { return app.online.stage() == net::Online::Closed && m.page == NetPages::Servers; }), named("Disconnect closes the game").c_str());
    app.online.saved.address.clear(); pick(NetPages::TypeAddress); { SDL_Event e{}; e.type = SDL_TEXTINPUT; strcpy(e.text.text, "no such address!"); m.event(app, e); } key(SDLK_RETURN); check(until([&] { return !m.message.empty(); }), named("a wrong address gives a message").c_str()); key(SDLK_RETURN); check(m.message.empty() && m.page == NetPages::Servers && m.rows(app)[(size_t)m.sel].act == NetPages::TypeAddress, named("which A closes, on Enter an address again").c_str());
    // a separate server with rooms, whose owner takes reports
    std::atomic<int> reported{0}; net::ServerThread server; server.prepare = [&](net::Server& v) { v.reported = [&](const net::Report& r) { reported = r.name == "Bea" && r.reason == net::Spoiling ? 1 : -1; }; }; net::ServerConfig cfg; cfg.reports = true; const std::string at = "127.0.0.1:" + std::to_string(server.start(cfg, 0, true));
    const net::Who me = net::whoIs(net::playerId(app.online.saved.key)); friendly.block(me, false); friendly.connect(at); check(until([&] { return friendly.stage() == net::Online::Rooms; }), named("a friend reaches the server").c_str()); friendly.createRoom("Bea's", "", friendly.rules); check(until([&] { return friendly.stage() == net::Online::Room; }), named("and opens a room").c_str());
    const net::Who bea = net::whoIs(net::playerId(friendly.saved.key)); app.online.block(bea, true); app.online.connect(at); check(until([&] { return m.page == NetPages::Rooms && app.online.client()->rooms.size() == 1; }) && fits() && pick(NetPages::Enter) && m.page == NetPages::Warn && fits(), named("entering the room of a blocked player gives the warning").c_str()); key(SDLK_ESCAPE); check(m.page == NetPages::Rooms, named("which leads back to the rooms").c_str());
    pick(NetPages::Enter); check(pick(NetPages::Anyway) && until([&] { return m.page == NetPages::Room; }) && m.seatName(app, 0) == m.t(app, tPlayer), named("or in, without the blocked player's name").c_str()); app.online.block(bea, false); check(m.seatName(app, 0) == "Bea", named("unblocking shows the name").c_str());
    pick(NetPages::Side, 0); check(m.page == NetPages::Seat && fits() && pick(NetPages::Report) && m.page == NetPages::Reasons && pick(NetPages::Why, net::Spoiling) && until([&] { return !m.message.empty(); }) && m.message == m.t(app, tReported) && until([&] { return reported != 0; }) && reported == 1, named("a report reaches the owner of the server").c_str()); key(SDLK_RETURN); friendly.leave(); app.online.leave(); server.stop(); app.online.met.clear(); app.online.blocks.clear();
}
static void unlockTest(App& app) {   // EndScreen: a group's last open puzzle, or Challenge 25 the first time, then a press
    const bool run = app.testRun, loaded = app.challengeMaskLoaded; const int set = app.stageSet; const uint32_t mask = app.challengeMask; app.testRun = true; app.stageSet = 0; app.loadProgress(); uint32_t clears[4]; std::copy(app.clr, app.clr + 4, clears);
    PuzzleMode puzzle; if (puzzle.load(app.root, 0)) {
        for (int left : {2, 1, 0}) { app.clr[0] = 0x1ffffff & ~((1u << left) - 1); puzzle.reset(); puzzle.cur = 0; puzzle.recordClear(app); puzzle.back = false; puzzle.nextPuzzle(); const char* to = puzzle.next(); check(left == 1 ? to && std::string(to) == "UNLOCK_0" : !to, "only the last open puzzle of a group leads to the unlock screen"); }
    }
    ChallengeMode challenge; if (challenge.load(app.root, 24)) {
        app.challengeMaskLoaded = true; app.challengeMask = 0xffffff;
        for (bool first : {true, false}) { challenge.begin(24); challenge.saveResult(app); check(challenge.mobileUnlock == first, "Challenge 25 leads to the unlock screen on its first clear only"); }
    }
    MobileUnlockMode m(0); SDL_Event press{}; press.type = SDL_KEYDOWN; press.key.keysym.sym = SDLK_RETURN;
    m.event(app, press); for (int k = 0; k < 40; ++k) m.tick(app); check(m.phase == 1 && m.music() == 12 && !m.next(), "the unlock screen fades in, plays its song and waits");
    m.event(app, press); for (int k = 0; k < 40 && !m.leave; ++k) m.tick(app); const char* to = m.next(); check(to && std::string(to) == "STAGES", "a press leaves the unlock screen for Stage Select");
    std::copy(clears, clears + 4, app.clr); app.testRun = run; app.stageSet = set; app.challengeMask = mask; app.challengeMaskLoaded = loaded;
}
static void japaneseTabletText(App& app) {   // HD 1.0's Japanese: numbered glyphs of font image 1, two bytes each in a string
    const int kept = app.lang; app.lang = 5; app.applyLocale();
    check(app.hdJa && app.hdFontJa.fr.size() == 375, "Japanese tablet text: the glyph font and its texts load together");
    if (app.hdJa) {
        const std::string* row = app.hdString(0x1cd); int texts = 0, bad = 0;
        for (int k = 0x14d; k <= 0x24b; ++k) if (const std::string* t = app.hdString(k)) { ++texts; for (size_t i = 0; i < t->size(); ++i) { const unsigned char lead = (unsigned char)(*t)[i]; if (lead < 32 && !(lead >= 1 && lead <= 4 && i + 1 < t->size() && ((unsigned char)(*t)[i + 1] & 0x80))) bad += lead != '\n'; else if (lead < 5) ++i; } }
        check(row && texts > 200 && bad == 0, "Japanese tablet text: every text is whole glyphs");
        const std::string page = app.hdFormat(0x17f, {"2", "7"});
        check(page.find('%') == std::string::npos && page.find(app.hdOwn("2")) != std::string::npos && page.find(app.hdOwn("7")) != std::string::npos, "Japanese tablet text: numbers are filled in with the same glyphs");
        const std::string* help = app.hdString(0x150); std::vector<uint16_t> out;
        if (help) { const int lines = App::wrapText(app.hdFontW1, *help, out, 0x100, 240, 1.0f); bool whole = lines > 0; for (int k = 0; k < lines; ++k) whole &= out[(size_t)k] % 2 == 0 || help->find('\n') != std::string::npos; check(whole, "Japanese tablet text: lines end between glyphs"); }
    }
    app.lang = kept; app.applyLocale(); check(!app.hdJa || kept == 5, "Japanese tablet text: the other languages keep their letters");
}

static void netPagesTest(App& app) {
    const bool look = app.dcLook; const std::string kept = app.settings.presentation, art = app.root + "/ret_all/"; app.readyOnline(); app.loadDcSheets(art);
    const auto there = [](const std::string& f) { return std::filesystem::exists(f); };   // these screens are tested wherever their files are
    app.dcLook = true; check(DcNetMode::available(app) || !there(art + "dc_editor_files.tex.bin") || !there(art + "dc_bios_ansi.tex.bin"), "the Dreamcast online screens are there to test"); if (DcNetMode::available(app)) { DcNetMode m(app); netPagesLook(app, m, "Dreamcast online screens"); }
    app.dcLook = false; const std::string dir = app.retDir; const bool wanted = app.phoneWanted; app.retDir = art; if (!app.hdFont.tex) app.loadSheet(art + "hd_font0", app.hdFont);
    for (const bool phone : {true, false}) {
        app.phoneWanted = phone; app.retLoaded = app.retLayLoaded = false; app.retTexts.clear(); app.retCache.clear();
        check(MobileNetMode::available(app) || !there(art + "loc_en/img_99.tex.bin") || (phone && !there(art + "phone_ret/layout.bin") && !there(art + "phone_and/layout.bin")), phone ? "the Phone online screens are there to test" : "the Tablet online screens are there to test");
        if (MobileNetMode::available(app)) { MobileNetMode m(app, false); netPagesLook(app, m, phone ? "Phone online screens" : "Tablet online screens"); }
        if (!phone) { if (!app.hdFont1.tex) app.loadSheet(art + "hd_font1", app.hdFont1); app.loadHdText(art); app.applyLocale(); }
        if (!phone && there(art + "loc_ja/hd_text.tsv")) japaneseTabletText(app);
        if (MobileUnlockMode::layout(app)) unlockTest(app);
        else check(!there(art + "phone_img/and_160.tex.bin"), "the unlock screen is there to test");
    }
    app.retDir = dir; app.phoneWanted = wanted;
    app.dcLook = look; app.settings.presentation = kept;
}

// A folder of this run's own, so that two runs at once do not delete each other's files.
static const std::filesystem::path& testTemp() {
    struct Own { std::filesystem::path at; Own() { at = std::filesystem::temp_directory_path() / ("ccr_input_test_" + std::to_string(std::random_device{}())); std::filesystem::create_directories(at); } ~Own() { std::error_code ec; std::filesystem::remove_all(at, ec); } };
    static const Own own; return own.at;
}
int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);   // a crash then shows how far the test came
    if (argc != 2) { fprintf(stderr, "usage: input_regression_test <assets>\n"); return 2; }
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    check(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) == 0, "headless SDL initialization");
    check(dcMouseFrameForDraw(true, -1, 3034, 0) == 1 &&
          dcMouseFrameForDraw(true, -1, 3033, 0) == 0 &&
          dcMouseFrameForDraw(false, -1, 3034, 6) == 5 &&
          dcMouseFrameForDraw(true, 14, 3034, 0) == 6 &&
          dcMouseEntryPoseFromWalkPose(6) == 5 && dcMouseEntryPoseFromWalkPose(0) == 7 &&
          dcMousePoseClock(true, 3034, 0) == 2 &&
          dcMousePoseClock(false, 3035, 2) == 2 &&
          dcMousePoseClock(true, 3035, 2) == 3 &&
          dcBattleCursorAngle(0, 0) == 0 && dcBattleCursorAngle(1, 0) == 0x4000 &&
          dcBattleCursorAngle(2, 1) == 0x9000 && dcBattleCursorAngle(3, 3) == 0xf000 &&
          dcBattleCursorAngle(0, 524288) == 0 &&
          dcBattleCursorAngle(1, 524289) == 0x5000 &&
          dcBattleCursorAngle(3, 0x7fffffff) == 0xb000 &&
          dcPuzzleCursorNextPasses(0, false) == 1 &&
          dcPuzzleCursorNextPasses(1, true) == 3 &&
          dcBattleCursorAngle(0, dcPuzzleCursorNextPasses(1, true)) == 0x3000 &&
          dcFailureFocusAge(1, false) == 1 && dcFailureFocusAge(1, true) == 2 &&
          dcFailureFocusScale(0) == 16.0f && dcFailureFocusScale(29) == 1.5f && dcFailureFocusScale(30) == 1.0f &&
          dcFailureFocusVisible(1, false) && dcFailureFocusVisible(89, true) &&
          dcFailureFocusAge(179, false) == kDcFailureFocusLifetimePasses - 1 &&
          dcFailureFocusVisible(179, false, 200) &&
          dcFailureFocusAge(180, false) == kDcFailureFocusLifetimePasses &&
          !dcFailureFocusVisible(180, false, 200) &&
          dcFailureFocusAge(89, true) == kDcFailureFocusLifetimePasses - 2 &&
          dcFailureFocusVisible(89, true, 200) &&
          dcFailureFocusAge(90, true) == kDcFailureFocusLifetimePasses &&
          !dcFailureFocusVisible(90, true, 200) && dcFailureFocusVisible(120, false) &&
          !dcFailureFocusVisible(120, true, 150) && !dcFailureFocusVisible(121, false) &&
          !dcFailureFocusVisible(0, false) &&
          dcBattleCursorIntroPass(0) == false &&
          dcBattleCursorIntroPass(24) == false &&
          dcBattleCursorIntroPass(25) == true &&
          dcBattleCursorIntroPass(120) == true &&
          dcBattleCursorPasses(true, 0, 0) == 0 &&
          dcBattleCursorPasses(true, 96, 24) == 96 &&
          dcBattleCursorPasses(true, 96, 120) == 96 &&
          dcBattleCursorPasses(false, 120, 120) == 120 &&
          battleTaskMaskForRouletteStatus(0) == 0 &&
          battleTaskMaskForRouletteStatus(1) == 0x1f &&
          battleTaskMaskForRouletteStatus(2) == 0x13 &&
          battleTaskMaskForRoulette(true, false, false, false) == 0x1f &&
          battleTaskMaskForRoulette(false, true, false, false) == 0x1f &&
          battleTaskMaskForRoulette(false, false, true, false) == 0x1f &&
          battleTaskMaskForRoulette(false, false, false, true) == 0x13 &&
          battleTaskMaskForRoulette(false, false, false, false) == 0 &&
          battleTaskClassRuns(4, battleTaskMaskForRouletteStatus(1)) == false &&
          battleTaskClassRuns(4, battleTaskMaskForRouletteStatus(2)) == true &&
          battleTaskClassRuns(0, battleTaskMaskForRouletteStatus(1)) == true &&
          battleTaskClassRuns(4, battleTaskMaskForRouletteStatus(0)) == true &&
          dcBattleCursorTaskRuns(true, 0x1f) == false &&
          dcBattleCursorTaskRuns(true, 0x13) == true &&
          dcBattleCursorTaskRuns(true, 0) == true &&
          dcBattleCursorTaskRuns(false, 0x1f) == true &&
          dcBattleAcceptsArrow(true, 0x1f, false) == false &&
          dcBattleAcceptsArrow(true, 0x13, false) == true &&
          dcBattleAcceptsArrow(true, 0, true) == false &&
          dcBattleAcceptsArrow(false, 0x1f, false) == true &&
          !dcBattleSamplesPad(true, 24, false, 0, false) &&
          dcBattleSamplesPad(true, 25, false, 0, false) &&
          dcBattleSamplesPad(true, 120, false, 0, false) &&
          !dcBattleSamplesPad(true, 121, false, 0, false) &&
          dcBattleSamplesPad(true, 121, true, 0, false) &&
          !dcBattleSamplesPad(true, 25, false, 0x1f, false) &&
          dcBattleSamplesPad(true, 121, true, 0x13, true) &&
          dcBattleSamplesPad(true, 121, true, 0x13, false) &&
          !dcBattleSamplesPad(false, 25, false, 0, false) &&
          !dcBattleSamplesPad(false, 121, true, 0, true) &&
          dcBattleSamplesPad(false, 121, true, 0, false),
          "Dreamcast Battle pad sampling follows its task gate while arrow input stays separately gated");
    {
        ccr::DcCursor boundary;
        constexpr int xBoundaryCells[] = {1, 2, 3, 4, 4, 6, 7, 8, 8, 9, 11, 11};
        constexpr int yBoundaryCells[] = {1, 2, 3, 4, 4, 6, 7, 8, 8};
        bool sourceBoundaries = true;
        for (int i = 0; i < 12; ++i) {
            boundary.x = std::nextafter(15.0f * (i + 1), 0.0f);
            sourceBoundaries &= boundary.cellX() == xBoundaryCells[i];
        }
        for (int i = 0; i < 9; ++i) {
            boundary.y = std::nextafter(15.0f * (i + 1), 0.0f);
            sourceBoundaries &= boundary.cellY() == yBoundaryCells[i];
        }
        check(sourceBoundaries,
              "Dreamcast cursor cell conversion matches source rounding below every grid boundary");
        ccr::DcCursor stick;
        stick.x = 45.0f; stick.y = 60.0f;
        stick.tick(0, 3, 0);   // 3 * 256 * 0.00009 = 0.06912, below 0.09 at 0x8c014220
        check(stick.x == 45.0f && stick.y == 60.0f,
              "Dreamcast analog cursor ignores the last axis bin below the source dead zone");
        stick.tick(0, 4, 0);   // 4 * 256 * 0.00009 = 0.09216, the first accepted axis bin
        check(std::fabs(stick.x - (45.0f + 4.0f * 256.0f * 0.00009f)) < 1e-6f && stick.y == 60.0f,
              "Dreamcast analog cursor accepts the first axis bin above the source dead zone");
    }
    check(dcMouseFrameForEntity(true, true, true, true, 2, 5, -1) == 2 &&
          dcMouseFrameForEntity(true, true, true, false, 2, 5, -1) == 5 &&
          dcMouseFrameForEntity(true, true, false, true, 2, 5, -1) == 5 &&
          dcMouseFrameForEntity(true, true, true, true, 2, 5, 7) == 7,
          "Dreamcast rendering uses a held per-mouse frame for blocked/entry states unless a frame override is forced");
    {
        check(std::fabs(interpolateLoopPhase(2.0f, 3.0f, 0.5f, 24.0f) - 2.5f) < 1e-6f &&
              std::fabs(interpolateLoopPhase(23.75f, 0.0f, 0.5f, 24.0f) - 23.875f) < 1e-6f &&
              interpolateLoopPhase(5.0f, 6.0f, -1.0f, 24.0f) == 5.0f &&
              interpolateLoopPhase(5.0f, 6.0f, 2.0f, 24.0f) == 6.0f,
              "cat morph phase interpolates across ticks and wraps on the source 24-frame loop");
        App frozen; frozen.cphase = {3.25f}; frozen.cphasePrev = {3.0f}; frozen.cphaseSampleTime = 100;
        frozen.globalTime = 101;   // the cat task ran on the latest tick
        check(std::fabs(frozen.drawnCatPhase(0, 0.5f) - 3.125f) < 1e-6f, "a walking cat's pose is interpolated between task passes");
        frozen.globalTime = 102;   // the latest tick did not run it (roulette spin)
        check(frozen.drawnCatPhase(0, 0.0f) == 3.25f && frozen.drawnCatPhase(0, 0.9f) == 3.25f, "a frozen cat holds one pose at every display time");
    }
    {
        check(CursorTrail::opacityAtAge(0) == 64 &&
              CursorTrail::opacityAtAge(2) == 58 &&
              CursorTrail::opacityAtAge(9) == 40 &&
              CursorTrail::opacityAtAge(23) == 2 &&
              CursorTrail::opacityAtAge(24) == 0,
              "Dreamcast cursor trail alpha follows the source age curve and truncation");
        const auto padTrail = CursorTrail::projectPadQuad(dcBattleField.x(5.0f), dcBattleField.y(3.0f), dcBattleField.cell);
        check(std::fabs(padTrail.size / 1.6f - 39.22f) < 0.01f &&
              std::fabs(padTrail.centerX - (GW / 2.0f + (dcBattleField.x(5.0f) - GW / 2.0f) * (218.0f / 212.0f) + padTrail.size / 2.0f)) < 1e-4f,
              "Dreamcast Puzzle pad trail uses the source 218-to-212 depth projection and 39.22-pixel quad");
        CursorTrail trail;
        trail.tick(10.0f, 20.0f, true, false);
        trail.tick(11.0f, 20.0f, true, false);
        const auto visibleGhosts = [&]() {
            return std::count_if(trail.history.begin(), trail.history.end(),
                                 [](const CursorTrail::Sample& sample) { return sample.visible; });
        };
        check(visibleGhosts() == 1 && trail.history[1].x == 10.0f && trail.history[1].y == 20.0f,
              "Dreamcast Battle cursor trail records the prior visible position after movement");
        trail.tick(11.0f, 20.0f, true, false);
        check(visibleGhosts() == 1,
              "Dreamcast Battle cursor trail does not add a ghost while stationary");
        // Cursor ghosts are separate class-0 tasks, so mask 0x1f freezes
        // the visual cursor (class 4) but lets trail ages continue.
        for (int i = 0; i < CursorTrail::lifetime; ++i)
            if (battleTaskClassRuns(0, 0x1f)) trail.tick(11.0f, 20.0f, true, false);
        check(visibleGhosts() == 0,
              "Dreamcast Battle cursor trail class 0 expires during the cursor class-4 freeze");
        trail.tick(12.0f, 20.0f, true, false);
        check(visibleGhosts() == 1 && battleTaskClassRuns(4, 0x13),
              "Place Arrows Again keeps the cursor class-4 pulse running while entities freeze");
    }
    {
        Stage hopStage{};
        hopStage.tiles[4 * kCols + 5] = T_MouseS + East;
        Sim hop;
        hop.battle = true;
        hop.dreamcastMouseHop = true;
        hop.load(hopStage);
        check(hop.ents.size() == 1 && hop.ents[0].height == -10.0f &&
              hop.ents[0].verticalVelocity == 6.0f,
              "Dreamcast Battle mouse constructor seeds source-traced hop state");
        hop.tick();
        check(std::abs(hop.ents[0].height - (-4.0f)) < 0.0001f &&
              std::abs(hop.ents[0].verticalVelocity - 5.2f) < 0.0001f &&
              hop.ents[0].previousHeight == -10.0f,
              "Dreamcast Battle mouse integrates height and gravity once per entity pass");
        for (int tick = 1; tick < 140; ++tick) hop.tick();
        check(hop.ents[0].height == 0.0f && hop.ents[0].verticalVelocity == 0.0f,
              "Dreamcast Battle mouse hop clamps at ground");
        Sim noHop;
        noHop.battle = true;
        noHop.load(hopStage);
        noHop.tick();
        check(noHop.ents[0].height == 0.0f && noHop.ents[0].verticalVelocity == 0.0f,
              "non-Dreamcast Battle simulation keeps mouse height grounded");
        BattleGame dcBattle;
        dcBattle.dreamcastRng = true;
        dcBattle.start(hopStage, 1);
        check(dcBattle.sim.dreamcastMouseHop && dcBattle.sim.ents[0].height == -10.0f,
              "Dreamcast Battle enables the source-traced hop from round setup");
        BattleGame dcTeamBattle;
        dcTeamBattle.teamMode = true;
        dcTeamBattle.dreamcastRng = true;
        dcTeamBattle.start(hopStage, 1);
        check(dcTeamBattle.sim.dreamcastMouseHop && dcTeamBattle.sim.ents[0].height == -10.0f,
              "Dreamcast Team Battle enables the source-traced hop from round setup");
        Sim monopolyHop;
        monopolyHop.battle = true;
        monopolyHop.dreamcastMouseHop = true;
        monopolyHop.load(hopStage);
        Entity& monopolyMouse = monopolyHop.ents[0];
        monopolyMouse.height = 3.0f;
        monopolyMouse.previousHeight = 2.0f;
        monopolyMouse.verticalVelocity = 1.0f;
        monopolyMouse.jime = true;
        const float monopolyZ = monopolyMouse.z;
        monopolyHop.tick();
        check(monopolyMouse.height == 0.0f && monopolyMouse.previousHeight == 0.0f &&
              monopolyMouse.verticalVelocity == 1.0f && monopolyMouse.z != monopolyZ,
              "Dreamcast Battle Monopoly callback grounds the mouse without advancing the replaced run-task hop");
        dcBattle.sim.spawn(true, 0, 8, 4, East, true);
        check(dcBattle.sim.ents.back().height == -10.0f &&
              dcBattle.sim.ents.back().verticalVelocity == 6.0f,
              "Dreamcast Battle initializes hop state for mice spawned during play");
        BattleGame hdBattle;
        hdBattle.start(hopStage, 1);
        check(!hdBattle.sim.dreamcastMouseHop && hdBattle.sim.ents[0].height == 0.0f,
              "non-Dreamcast Battle setup leaves source-specific hop disabled");
        {   // The computers read a shared clock that goes up once per pass: they think and move on every second one (CT_CompThink0Exec, iPad 0x1eae4).
            BattleGame g; g.setCpu(1, 3); g.cpuEnv.globalTime = 40; g.start(hopStage, 1);
            int moves[2] = {0, 0}; bool clock = true;
            for (int i = 0; i < 600; ++i) { const int count = g.cpu[1].count, timer = g.cpu[1].timer, now = g.cpuEnv.globalTime; g.tick(); clock = clock && g.cpuEnv.globalTime == now + 1; moves[now & 1] += g.cpu[1].count != count || g.cpu[1].timer != timer; }
            check(clock && moves[0] > 250 && moves[1] == 0, "Computer players act on every second pass of the shared clock");
            uint32_t kinds = 0; for (int t = 0; t < 4; ++t) { BattleGame r; r.setCpu(1, 4); r.cpuEnv.globalTime = t; r.start(hopStage, 1); for (int k = 0; k < 4; ++k) if (r.cpu[1].flags == CpuPlayer::kLevelFlags[k]) kinds |= 1u << k; }
            check(kinds == 15, "A Random computer player's type follows the clock at the start");
            BattleGame team; team.teamMode = true; team.start(hopStage, 1); check(team.cpuEnv.gameType == 1 && g.cpuEnv.gameType == 0, "Team Battle's computers choose between both rockets of the other side");
            ChallengeBattleGame last; last.startTime = 6; last.start(hopStage, 24, 1); const int before = last.game.cpuEnv.globalTime; last.tick(); check(before == 7 && last.game.cpuEnv.globalTime == 8, "Stage Challenge's computers run on the clock through the intro");
        }
    }
    check(puzzleTitleForAsciiUi("ChuChu Challenge", 4) == "ChuChu Challenge" &&
          puzzleTitleForAsciiUi("", 4) == "PUZZLE 5" &&
          puzzleTitleForAsciiUi(std::string("JP\x82\xa0", 4), 4) == "PUZZLE 5" &&
          puzzleTitleForAsciiUi(std::string("bad\x01title", 9), 4) == "PUZZLE 5",
          "Dreamcast puzzle titles use a numbered fallback when unavailable to the ASCII UI");
    int device = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
        SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
    check(device >= 0, "virtual controller attachment");
    App app;
    app.headless = true;
    app.root = argv[1];
    gApp = &app;
    {
        App::CleanPause clean; clean.press(0, 1, true); clean.press(0, 2, true); check(!clean.hidden, "X and Y do nothing outside a pause");
        clean.press(0, 1, false); clean.press(0, 2, false); check(clean.show(), "a pause opens with its menu");
        clean.press(0, 1, true); check(!clean.hidden, "X alone keeps the pause menu"); clean.press(1, 2, true); check(!clean.hidden, "nor do X and Y of two controllers hide it");
        clean.press(0, 2, true); check(clean.hidden && !clean.show(), "X and Y together hide the pause menu"); clean.frame(); clean.show();
        clean.press(0, 2, false); clean.press(0, 2, true); check(!clean.hidden, "and bring it back");
        clean.hidden = true; clean.frame(); clean.frame(); check(clean.show(), "the next pause has its menu again");
    }
    {
        PuzzleMode dashTrail;
        dashTrail.state = 1; dashTrail.running = true; dashTrail.dash = true; dashTrail.totalMice = 1;
        dashTrail.cursorTrail.previous = {0.0f, 0.0f, true, false};
        dashTrail.cursorTrail.tick(1.0f, 0.0f, true, false);
        check(dashTrail.cursorTrail.history[0].visible && dashTrail.cursorTrail.next == 1,
              "Puzzle trail seed creates one visible ghost");
        dashTrail.tick(app);
        check(dashTrail.cursorTrail.next == 3 && dashTrail.cursorTrail.history[0].visible,
              "Puzzle Dash advances the cursor trail twice per outer tick (0x8c02c376)");
        for (int i = 0; i < 10; ++i) dashTrail.tick(app);
        check(dashTrail.cursorTrail.history[0].visible,
              "Puzzle Dash cursor trail remains visible through age 22");
        dashTrail.tick(app);
        check(!dashTrail.cursorTrail.history[0].visible,
              "Puzzle Dash cursor trail expires after 24 task passes");
    }
    {
        SDL_Event pad{}; pad.type = SDL_CONTROLLERBUTTONDOWN; pad.cbutton.button = SDL_CONTROLLER_BUTTON_A;
        DcStartupMode sonic; sonic.phase = 1; sonic.t = 40;
        sonic.event(app, pad);
        check(sonic.request < 0, "Dreamcast Sonic Team startup ignores non-Start controller buttons");
        pad.cbutton.button = SDL_CONTROLLER_BUTTON_START;
        sonic.event(app, pad);
        check(sonic.request == 41,
              "Dreamcast Sonic Team Start fade is timestamped at the next source callback age");

        DcStartupMode earlyTitle; earlyTitle.phase = 2; earlyTitle.t = 70;
        earlyTitle.event(app, pad);
        check(earlyTitle.next() == nullptr,
              "first Dreamcast Title ignores Start before source age 72");
        earlyTitle.t = 71;
        earlyTitle.event(app, pad);
        const char* destination = earlyTitle.next();
        check(destination && std::string(destination) == "DC_VMU_SELECT" && app.dcTitleInputGateOpened,
              "Dreamcast Title age 72 accepts Start and latches the original input gate");

        App returnedTitleApp;
        returnedTitleApp.dcTitleInputGateOpened = true;
        DcStartupMode returnedTitle; returnedTitle.phase = 2; returnedTitle.t = 0;
        returnedTitle.event(returnedTitleApp, pad);
        destination = returnedTitle.next();
        check(destination && std::string(destination) == "DC_VMU_SELECT",
              "Dreamcast Title re-entry accepts Start immediately after the source gate has latched");

        App tickingTitleApp;
        DcStartupMode age72Title; age72Title.phase = 2; age72Title.t = 71;
        age72Title.tick(tickingTitleApp);
        check(tickingTitleApp.dcTitleInputGateOpened,
              "Dreamcast Title opens the input gate when callback age reaches 72 without a press");

        DcStartupMode lastTitleTick; lastTitleTick.phase = 2; lastTitleTick.t = 586;
        lastTitleTick.event(returnedTitleApp, pad);
        destination = lastTitleTick.next();
        check(destination && std::string(destination) == "DC_VMU_SELECT",
              "Dreamcast Title accepts Start at source age 587 before its fade");
        DcStartupMode fadingTitle; fadingTitle.phase = 2; fadingTitle.t = 587;
        fadingTitle.event(returnedTitleApp, pad);
        check(fadingTitle.next() == nullptr,
              "Dreamcast Title ignores Start when the age-588 fade begins");

        App keyboardTitleApp;
        SDL_Event key{}; key.type = SDL_KEYDOWN; key.key.keysym.sym = SDLK_RETURN;
        DcStartupMode keyboardTitle; keyboardTitle.phase = 2; keyboardTitle.t = 20;
        keyboardTitle.event(keyboardTitleApp, key);
        destination = keyboardTitle.next();
        check(destination && std::string(destination) == "DC_VMU_SELECT",
              "port keyboard shortcut still enters the Dreamcast VMU picker");
    }
    {
        auto oldSfx = std::move(app.sfx);
        auto oldVoices = std::move(app.voices);
        app.sfx.resize(20);
        app.sfx[0] = {50, 50}; app.sfx[2] = {100, 100}; app.sfx[3] = {200, 200}; app.sfx[19] = {300, 300};
        SDL_AudioSpec want{}; want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 64;
        want.callback = App::audioCb; want.userdata = &app;
        app.adev = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
        check(app.adev != 0, "dummy audio device for Dreamcast VMU picker cues");
        SDL_PauseAudioDevice(app.adev, 1);
        DcVmuSelectMode picker;
        check(picker.music() == -2, "Dreamcast VMU picker keeps the Title music request active");
        SDL_Event pad{}; pad.type = SDL_CONTROLLERBUTTONDOWN; pad.cbutton.button = SDL_CONTROLLER_BUTTON_A;
        picker.event(app, pad);
        const char* destination = picker.next();
        check(destination && std::string(destination) == "MENU" && app.voices.size() == 1 && app.voices[0].d == &app.sfx[2],
              "Dreamcast VMU picker A enters Mode Select and requests cue 2");
        check(picker.next() == nullptr, "Dreamcast VMU picker consumes its A confirmation once");

        DcVmuSelectMode startPicker;
        app.voices.clear(); pad.cbutton.button = SDL_CONTROLLER_BUTTON_START; startPicker.event(app, pad);
        destination = startPicker.next();
        check(destination && std::string(destination) == "MENU" && app.voices.size() == 1 && app.voices[0].d == &app.sfx[2],
              "Dreamcast VMU picker Start confirms the A1 slot with cue 2");

        DcVmuSelectMode cancelPicker;
        app.voices.clear(); pad.cbutton.button = SDL_CONTROLLER_BUTTON_B; cancelPicker.event(app, pad);
        destination = cancelPicker.next();
        check(destination && std::string(destination) == "DC_TITLE" && app.voices.size() == 1 && app.voices[0].d == &app.sfx[3],
              "Dreamcast VMU picker B returns to Title with cue 3");

        DcVmuSelectMode keyboardPicker;
        app.voices.clear();
        SDL_Event key{}; key.type = SDL_KEYDOWN; key.key.keysym.sym = SDLK_RETURN;
        keyboardPicker.event(app, key);
        destination = keyboardPicker.next();
        check(destination && std::string(destination) == "MENU" && app.voices.size() == 1 && app.voices[0].d == &app.sfx[2],
              "keyboard Enter confirms the Dreamcast VMU picker with cue 2");

        {
            DcEditMode edit;
            edit.titleEntry = true;
            app.sfx[1] = {75, 75};
            auto input = [&](SDL_GameControllerButton button, int cue, size_t count) {
                app.voices.clear();
                pad.cbutton.button = (Uint8)button;
                edit.event(app, pad);
                check(app.voices.size() == count, "Puzzle Edit keyboard/list cue count");
                for (auto& voice : app.voices)
                    check(cue >= 0 && voice.d == &app.sfx[cue], "Puzzle Edit keyboard/list cue identity");
            };
            input(SDL_CONTROLLER_BUTTON_X, -1, 0);
            for (int i = 0; i < 3; ++i) {
                input(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 0, 1);
                input(SDL_CONTROLLER_BUTTON_A, 1, 1);
            }
            edit.titleKey = 12;
            input(SDL_CONTROLLER_BUTTON_A, 1, 1);
            input(SDL_CONTROLLER_BUTTON_Y, -1, 0);
            check(edit.titleEntry && edit.titleInput == "123" && edit.titleCursor == 2,
                  "Puzzle Edit Y leaves the mid-text cursor and text alone");
            input(SDL_CONTROLLER_BUTTON_X, 1, 1);
            check(edit.titleInput == "13" && edit.titleCursor == 1,
                  "Puzzle Edit X removes the preceding character and preserves the suffix");
            input(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 1, 1);
            input(SDL_CONTROLLER_BUTTON_B, 3, 1);
            input(SDL_CONTROLLER_BUTTON_DPAD_UP, -1, 0);
            input(SDL_CONTROLLER_BUTTON_DPAD_DOWN, 0, 2);
            input(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, -1, 0);
            input(SDL_CONTROLLER_BUTTON_DPAD_LEFT, -1, 0);
            check(edit.slotCursor == 1, "Puzzle Edit horizontal inputs retain the empty save slot");
            for (float x : {83.f, 54.5f, 40.25f, 33.125f, 29.5625f, 27.78125f, 26.890625f, 26.f}) {
                edit.tick(app);
                check(edit.legendX == x, "Puzzle Edit legend follows Flycast frames 421–428");
            }
            check(edit.legendQuad().x == 212.f, "Puzzle Edit legend reaches left edge");
            key.key.keysym.sym = SDLK_RIGHT;
            edit.event(app, key);
            for (int i = 0; i < 8; ++i) edit.tick(app);
            check(edit.legendQuad().x == 512.f && edit.slotCursor == 1, "Puzzle Edit legend returns without changing slots");
            key.key.keysym.sym = SDLK_RETURN;
            input(SDL_CONTROLLER_BUTTON_DPAD_UP, 0, 2);
            input(SDL_CONTROLLER_BUTTON_B, 3, 1);
            app.sfx[4] = {125, 125};
            edit.listRows = {0, 1};
            for (int screen : {2, 1}) {
                edit.fileScreen = screen;
                edit.listCursor = 0;
                input(SDL_CONTROLLER_BUTTON_DPAD_DOWN, 0, 2);
                input(SDL_CONTROLLER_BUTTON_DPAD_DOWN, -1, 0);
                input(SDL_CONTROLLER_BUTTON_DPAD_UP, 0, 2);
                input(SDL_CONTROLLER_BUTTON_A, 4, 1);
                input(SDL_CONTROLLER_BUTTON_B, 3, 1);
                check(!edit.fileConfirm && edit.fileScreen == screen, "No returns to the same file list");
                if (screen == 1) {
                    input(SDL_CONTROLLER_BUTTON_A, 4, 1);
                    input(SDL_CONTROLLER_BUTTON_A, 2, 1);
                    check(edit.fileScreen == 0 && edit.currentSlot == 0, "Load confirms without a back cue");
                } else input(SDL_CONTROLLER_BUTTON_B, 3, 1);
            }
        }

        check(DcModeSelect::catFrame(0) == DcModeSelect::Cat &&
              DcModeSelect::catFrame(19) == DcModeSelect::Cat &&
              DcModeSelect::catFrame(20) == DcModeSelect::Cat + 1 &&
              DcModeSelect::catFrame(39) == DcModeSelect::Cat + 1 &&
              DcModeSelect::catFrame(40) == DcModeSelect::Cat,
              "Dreamcast Mode Select cat animation follows the original 40-tick frame cycle");
        check(DcModeSelect::cursorFrame(0) == 0 && DcModeSelect::cursorFrame(3) == 0 &&
              DcModeSelect::cursorFrame(4) == 1 && DcModeSelect::cursorFrame(47) == 11 &&
              DcModeSelect::cursorFrame(48) == 0,
              "Dreamcast Mode Select cursor effect advances every four draws and wraps after 12 frames");

        DcModeSelect menu;
        app.voices.clear(); pad.type = SDL_CONTROLLERBUTTONDOWN; pad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_DOWN; menu.event(app, pad);
        pad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_UP; menu.event(app, pad);
        pad.cbutton.button = SDL_CONTROLLER_BUTTON_A; menu.event(app, pad);
        destination = menu.next();
        check(destination && std::string(destination) == "BATTLE" && app.voices.size() == 3 &&
              app.voices[0].d == &app.sfx[0] && app.voices[1].d == &app.sfx[0] && app.voices[2].d == &app.sfx[2],
              "Dreamcast Mode Select navigation requests cue 0 and A confirms with cue 2");

        DcModeSelect netMenu; netMenu.selected = 6;
        app.voices.clear(); pad.cbutton.button = SDL_CONTROLLER_BUTTON_A; netMenu.event(app, pad);
        const char* netNext = netMenu.next();
        check(netNext && std::string(netNext) == "DC_NET_LOBBY" && app.voices.size() == 1 && app.voices[0].d == &app.sfx[2],
              "Dreamcast Mode Select Network row routes to DC_NET_LOBBY with cue 2");

        {   // the disc's Japanese label places (sprite table 0x8c0b6730), measured from each rocket
            const int dx[] = {24, -8, 8, 8, 40, 8, 8, 24, 40}, dy[] = {4, 2, 2, 2, 2, 2, 2, 2, 4}; const bool was = app.dcJapanese; app.dcJapanese = true;
            for (int item = 0; item < 9; ++item) { if (item == DcModeSelect::kHomepage) continue; const SDL_Point p = DcModeSelect::rocketAt(app, item), l = DcModeSelect::labelAt(app, item); check(l.x - p.x == dx[item] && l.y - p.y == dy[item], "Mode Select's Japanese labels stand where the disc has them"); }
            app.dcJapanese = was;
        }
        for (int row = 0; row < DcModeSelect::rowCount(app); ++row) {
            const int item = DcModeSelect::itemAt(app, row);
            check(item != DcModeSelect::kHomepage && DcModeSelect::rowOf(app, item) == row && (item == DcModeSelect::kCharEdit || DcModeSelect::destinations[item]), "every Dreamcast Mode Select row leads somewhere and Homepage is gone");
        }

        DcModeSelect heldKeyMenu;
        app.voices.clear(); SDL_Event heldKey{}; heldKey.type = SDL_KEYDOWN; heldKey.key.keysym.sym = SDLK_DOWN;
        heldKeyMenu.event(app, heldKey); heldKey.key.repeat = 1; heldKeyMenu.event(app, heldKey);
        check(heldKeyMenu.selected == 2 && app.voices.size() == 1 && app.voices[0].d == &app.sfx[0],
              "Dreamcast Mode Select ignores repeated keyboard navigation events");
        DcModeSelect heldConfirmMenu; heldConfirmMenu.selected = 6;
        app.voices.clear(); heldKey.key.repeat = 0; heldKey.key.keysym.sym = SDLK_RETURN; heldConfirmMenu.event(app, heldKey);
        heldKey.key.repeat = 1; heldConfirmMenu.event(app, heldKey);
        check(heldConfirmMenu.next() != nullptr && app.voices.size() == 1 && app.voices[0].d == &app.sfx[2],
              "Dreamcast Mode Select ignores repeated keyboard confirmations");
        SDL_CloseAudioDevice(app.adev); app.adev = 0;
        app.voices = std::move(oldVoices); app.sfx = std::move(oldSfx);
    }
    {
        OpenControllers opened; opened.openExisting();
        const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(device);
        check(opened.find(id) && SDL_GameControllerFromInstanceID(id),
              "startup controller discovery opens a connected Dreamcast pad before gameplay screens");
        {
            SDL_GameController* stickPad = SDL_GameControllerFromInstanceID(id);
            SDL_Joystick* stickJoystick = SDL_GameControllerGetJoystick(stickPad);
            PadAim stickAim(90.0f, 67.5f);
            check(SDL_JoystickSetVirtualAxis(stickJoystick, SDL_CONTROLLER_AXIS_LEFTX, -768) == 0,
                  "virtual controller sets the negative dead-zone boundary axis");
            SDL_JoystickUpdate();
            check(SDL_GameControllerGetAxis(stickPad, SDL_CONTROLLER_AXIS_LEFTX) == -768,
                  "virtual controller exposes the expected signed SDL axis sample");
            stickAim.tick(stickPad);
            check(stickAim.x == 90.0f && stickAim.y == 67.5f,
                  "Dreamcast PadAim ignores negative bin 3 after SDL axis conversion");
            check(SDL_JoystickSetVirtualAxis(stickJoystick, SDL_CONTROLLER_AXIS_LEFTX, -1024) == 0,
                  "virtual controller sets the first accepted negative axis bin");
            SDL_JoystickUpdate();
            stickAim.tick(stickPad);
            check(std::fabs(stickAim.x - (90.0f - 4.0f * 256.0f * 0.00009f)) < 1e-6f && stickAim.y == 67.5f,
                  "Dreamcast PadAim accepts negative bin 4 through SDL axis conversion");
            SDL_JoystickSetVirtualAxis(stickJoystick, SDL_CONTROLLER_AXIS_LEFTX, 0);
            SDL_JoystickUpdate();
        }
        DcModeSelect menu;
        SDL_Event down{}; down.type = SDL_CONTROLLERBUTTONDOWN; down.cbutton.which = id;
        down.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_DOWN; menu.event(app, down);
        SDL_Event up = down; up.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_UP; menu.event(app, up);
        SDL_Event accept = down; accept.cbutton.button = SDL_CONTROLLER_BUTTON_A; menu.event(app, accept);
        const char* destination = menu.next();
        check(destination && std::string(destination) == "BATTLE",
              "opened controller events navigate and accept the Dreamcast Mode Select route");
        DcModeSelect idleMenu;
        for (int tick = 0; tick < 1800; ++tick) idleMenu.tick(app);
        check(idleMenu.next() == nullptr, "Dreamcast Mode Select remains active through idle tick 1800");
        idleMenu.tick(app);
        destination = idleMenu.next();
        check(destination && std::string(destination) == "DC_TITLE",
              "Dreamcast Mode Select returns to Title after idle tick 1800");
        DcModeSelect resetMenu;
        for (int tick = 0; tick < 900; ++tick) resetMenu.tick(app);
        resetMenu.event(app, down);
        for (int tick = 0; tick < 1800; ++tick) resetMenu.tick(app);
        check(resetMenu.next() == nullptr,
              "Dreamcast Mode Select D-pad movement resets the idle timeout");
        resetMenu.tick(app);
        destination = resetMenu.next();
        check(destination && std::string(destination) == "DC_TITLE",
              "Dreamcast Mode Select timeout restarts after navigation");
        DcModeSelect backMenu;
        SDL_Event back = down; back.cbutton.button = SDL_CONTROLLER_BUTTON_B;
        backMenu.event(app, back);
        destination = backMenu.next();
        check(destination && std::string(destination) == "DC_TITLE",
              "Dreamcast Mode Select B returns to Title");
        opened.remove(id);
        check(!opened.find(id), "startup controller registry releases disconnected devices");
        opened.add(device);
        check(opened.find(id), "controller hotplug registration opens a newly connected gamepad");
        opened.remove(id);
    }
    {
        const std::string dlcStagesPath = app.root + "/gba/dlc_stages.bin";
        if (std::filesystem::exists(dlcStagesPath)) {
            if (std::filesystem::exists(app.root + "/dlc/PuzzleP.VMS")) {
                Stages puzzleP;
                const bool loaded = loadStageSet(app.root, 4, puzzleP);
                check(loaded && puzzleP.list.size() == 25 && std::string(puzzleP.list[0].title) == "PuzzleP 01" &&
                      puzzleP.list[0].stock == std::array<uint8_t, 4>{0, 0, 1, 1} &&
                      puzzleP.list[4].stock == std::array<uint8_t, 4>{0, 9, 0, 0},
                      "PuzzleP without glyphs uses a numbered title and keeps its arrow stock");
                const auto previous = gTitleReady;
                gTitleReady = [](const std::string&) { return true; };
                Stages named;
                const bool available = loadStageSet(app.root, 4, named);
                gTitleReady = previous;
                Stages exported;
                check(available && loadStages(dlcStagesPath.c_str(), exported, 2) &&
                      named.list.size() == 25 && exported.list.size() == 25 &&
                      stageTitle(named.list[0]) == stageTitle(exported.list[0]) &&
                      stageKey(named.list[0]) == stageKey(puzzleP.list[0]),
                      "PuzzleP with glyphs keeps the exported title and the same progress key");
            }
            if (std::filesystem::exists(app.root + "/dlc/PuzzleP.VMS") && std::filesystem::exists(app.root + "/dlc/DEPuzzle.VMS")) {   // solving a whole pack: the staff roll, with the message PuzzleP hides in its slots
                Stages pack; loadStageSet(app.root, 4, pack); const App::PackEnd end = app.dcPackEnd(4, pack.list[7]); check(end.found && end.place == 7 && end.count == 25 && end.password.size() == 30 && (unsigned char)end.password[0] == 0x82, "PuzzleP hides a message for the player who solves it all");
                Stages express; loadStageSet(app.root, 2, express); const App::PackEnd plain = app.dcPackEnd(2, express.list[3]); check(plain.found && plain.place == 3 && plain.password.empty(), "Dreamcast Express hides none");
                app.dcPassword = end.password; app.dcPasswordRoll = true; { DcStaffRollMode roll(app); check(roll.lines.size() >= 3 && roll.lines[2] == end.password && !app.dcPasswordRoll, "the staff roll shows the hidden message once asked for"); }
                app.dcPassword.clear(); app.dcPasswordRoll = true; { DcStaffRollMode roll(app); check(roll.lines.empty(), "a pack without one has a plain staff roll"); }
            }
            if (std::filesystem::exists(app.root + "/dlc/DEPuzzle.VMS")) {
                Stages dePuzzle;
                check(loadStageSet(app.root, 2, dePuzzle) && dePuzzle.list.size() == 25,
                      "Dreamcast Express remains selectable alongside optional PuzzleP");
            }
        }
    }
    {   // settings puzzle_boards / battle_boards (docs/combine.md rows "Puzzle main 100", "Battle stages"): each value loads a different board set
        auto sameBoard = [](const Stage& x, const Stage& y) { return !memcmp(x.tiles, y.tiles, sizeof x.tiles) && !memcmp(x.hw, y.hw, sizeof x.hw) && !memcmp(x.vw, y.vw, sizeof x.vw); };
        Stages dcMain, gbaMain;
        if (loadStageSet(app.root, 0, dcMain) && loadStageSet(app.root, 0, gbaMain, true) && dcMain.list.size() >= 100 && gbaMain.list.size() >= 100 && gbaMain.list[0].src == 0 && dcMain.list[0].src != 0) {
            int differ = 0; for (int k = 0; k < 100; ++k) differ += !sameBoard(dcMain.list[k].st, gbaMain.list[k].st);
            check(differ == 2 && !sameBoard(dcMain.list[3].st, gbaMain.list[3].st) && !sameBoard(dcMain.list[12].st, gbaMain.list[12].st),
                  "puzzle_boards = gba loads the GBA main 100: stages 4 (Bus) and 13 (Dream catch!) differ, the other 98 match");
        } else printf("skipped: puzzle_boards (needs the GBA ROM and the Dreamcast or mobile puzzles)\n");
        Stages dcBattle, gbaBattle;
        if (gbaBattleBoardsInstalled(app.root) && loadBattleBoards(app.root, dcBattle, false) && loadBattleBoards(app.root, gbaBattle, true)) {
            int same = 0; for (int k = 0; k < 24; ++k) same += sameBoard(dcBattle.list[k].st, gbaBattle.list[k].st);
            check(gbaBattle.list.size() == 24 && gbaBattle.list[0].src == kGbaBattleSource && dcBattle.list[0].src == 2 && same == 18 && !sameBoard(dcBattle.list[3].st, gbaBattle.list[3].st),
                  "battle_boards = gba loads the GBA's 24 boards: 18 match the Dreamcast board of the same index, 6 are GBA-only");
        } else printf("skipped: battle_boards (needs the GBA ROM)\n");
        if (gbaChallengeInstalled(app.root)) {   // challenge_boards: the GBA set has its own boards and rules (final: 30 s, player against CPU player 1)
            Stages dcCh, gbaCh; gChallengeGba = false; const bool dcOk = loadChallengeBoards(app.root, dcCh); gChallengeGba = true; const bool gbaOk = loadChallengeBoards(app.root, gbaCh); gChallengeGba = false;
            int same = 0; for (int k = 0; k < 25 && dcOk && gbaOk; ++k) same += sameBoard(dcCh.list[k].st, gbaCh.list[k].st);
            ChallengeBattleGame dcFinal, gbaFinal; gbaFinal.gba = true;
            dcFinal.start(dcCh.list[24].st, 24, 1u); gbaFinal.start(gbaCh.list[24].st, 24, 1u);
            ChallengeBattleGame gbaSoccer; gbaSoccer.gba = true; gbaSoccer.start(gbaCh.list[4].st, 4, 1u);
            check(dcOk && gbaOk && gbaCh.list.size() == 25 && gbaCh.list[0].src == kGbaChallengeSource && same < 25 && std::string(gbaCh.list[24].title) == "Final battle !!" &&
                  dcFinal.limitTicks() == 3600 && gbaFinal.limitTicks() == 1800 && dcFinal.game.teamMode && !gbaFinal.game.teamMode && gbaFinal.game.gbaCpu && gbaFinal.game.gbaType[1] == 4 &&
                  gbaFinal.game.cpuLevel[3] < 0 && gbaSoccer.game.gbaCpu && gbaSoccer.game.gbaType[1] == 2 && gbaSoccer.game.gbaMode == 6 && gbaSoccer.game.cpuLevel[3] < 0,
                  "challenge_boards = gba loads the GBA's 25 Challenge boards and its rules (final 30 s, one GBA CPU)");
            // tools/oracle/gba_challenge_survey.py, no input: stages 1, 15, 16, 21 fail at GBA frames 1020, 612, 925, 640, the other puzzle-type stages time out at 2268
            // (port frame = GBA frame + 2 for every stage, failures included, since the GBA drops each cell's overshoot: Sim::gbaCells, docs/gba_notes.md).
            bool surveyOk = true;
            for (int k = 0; k < 24; ++k) if (k % 5 <= 2) {
                ChallengeGame g; g.gba = true; g.start(gbaCh.list[k].st, k); int f = 0;
                while (g.phase != ChallengeGame::Failure && g.phase != ChallengeGame::Success && f < 4000) { g.tick(); ++f; }
                const int gbaFrame = k == 1 ? 1020 : k == 15 ? 612 : k == 16 ? 925 : k == 21 ? 640 : 2268;
                if (g.phase != ChallengeGame::Failure || f != gbaFrame + 2) surveyOk = false;
            }
            check(surveyOk, "GBA Challenge puzzle-type stages with no input end like the original survey, to the frame");
        } else printf("skipped: challenge_boards (needs the GBA ROM)\n");
    }
    app.win = SDL_CreateWindow("test", 0, 0, GW, GH, SDL_WINDOW_HIDDEN);
    app.ren = ccrCreateRenderer(app.win, SDL_RENDERER_SOFTWARE);
    check(app.ren != nullptr, "software renderer creation");
    {
        SDL_Texture* tile = SDL_CreateTexture(app.ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 1, 1);
        const Uint32 white = 0xffffffff;
        SDL_UpdateTexture(tile, nullptr, &white, 4);
        SDL_RenderSetLogicalSize(app.ren, 384, 384); // scale 2, 128 output pixels on each side
        SDL_SetRenderDrawColor(app.ren, 0, 0, 0, 255); SDL_RenderClear(app.ren);
        app.copySprite(tile, nullptr, SDL_Rect{10, 10, 10, 10}, SDL_FLIP_HORIZONTAL);
        float sx, sy; SDL_RenderGetScale(app.ren, &sx, &sy);
        check(sx == 2 && sy == 2, "mirrored tile restores logical scale");
        SDL_RenderSetLogicalSize(app.ren, 0, 0);
        SDL_Rect pixel{158, 30, 1, 1}; Uint32 color = 0;
        check(SDL_RenderReadPixels(app.ren, &pixel, SDL_PIXELFORMAT_ARGB8888, &color, 4) == 0 &&
              (color & 0xffffff) == 0xffffff, "mirrored tile uses the pillarbox origin once");
        // A quarter turn and two neighbours at a fractional scale, both beside the pillarbox.
        auto at = [&](int x, int y) { SDL_Rect one{x, y, 1, 1}; Uint32 c = 0; SDL_RenderReadPixels(app.ren, &one, SDL_PIXELFORMAT_ARGB8888, &c, 4); return c & 0xffffff; };
        SDL_SetRenderDrawColor(app.ren, 0, 0, 0, 255); SDL_RenderClear(app.ren); SDL_RenderSetLogicalSize(app.ren, 384, 384);
        SDL_RenderGetScale(app.ren, &sx, &sy); SDL_Rect port; SDL_RenderGetViewport(app.ren, &port);
        const float ox = port.x * sx, oy = port.y * sy;
        app.copySprite(tile, nullptr, SDL_Rect{10, 10, 10, 10}, SDL_FLIP_NONE, 90.0);
        SDL_RenderSetLogicalSize(app.ren, 0, 0);
        check(at(int(ox + 15 * sx), int(oy + 15 * sy)) == 0xffffff, "a turned picture stays in its own place");
        SDL_SetRenderDrawColor(app.ren, 0, 0, 0, 255); SDL_RenderClear(app.ren); SDL_RenderSetLogicalSize(app.ren, 300, 300); // scale 2.56
        SDL_RenderGetScale(app.ren, &sx, &sy); SDL_RenderGetViewport(app.ren, &port);
        const int left = int(port.x * sx + 10 * sx) + 2, row = int(port.y * sy + 13 * sy);
        for (int k = 0; k < 20; ++k) app.copySprite(tile, nullptr, SDL_Rect{10 + 7 * k, 10, 7, 7}, SDL_FLIP_NONE);
        SDL_RenderSetLogicalSize(app.ren, 0, 0);
        int gaps = 0; for (int x = left; x < left + int(140 * 2.56) - 4; ++x) gaps += at(x, row) != 0xffffff;
        check(gaps == 0, "enlarged neighbouring tiles leave no gap");
        SDL_DestroyTexture(tile);
    }
    if (std::filesystem::exists(app.root + "/ret_all/hd_ss_panel.tex.bin")) {   // HD 1.0 art: absent from disc-only and Android-only caches
        Sheet oldPanel = std::move(app.ssPanel), oldArrows = std::move(app.ssArrows);
        check(app.loadSheet(app.root + "/ret_all/hd_ss_panel", app.ssPanel) &&
              app.loadSheet(app.root + "/ret_all/hd_ss_arrows", app.ssArrows) &&
              app.ssPanel.w == 2048 && app.ssPanel.fr.size() == 3 &&
              app.ssPanel.fr[2].w == 42 && app.ssPanel.fr[2].h == 110 &&
              app.ssPanel.sz[2].x - 2 == 40 && app.ssPanel.sz[2].y - 2 == 108 &&
              app.ssArrows.w == 2048 && app.ssArrows.fr.size() == 2,
              "HD Stage Select atlases pad frame edges while retaining logical sprite dimensions");
        std::vector<std::string> draws; app.uiLog = &draws;
        app.rtexScaled(app.ssPanel, 2, 508, 351, app.ssPanel.sz[2].x - 2, app.ssPanel.sz[2].y - 2);
        app.uiLog = nullptr;
        check(draws.size() == 1 && draws[0] == "RT 508.0 351.0 40 108",
              "HD Stage Select connector panel uses its anchored size shorts (render 0x10b54 +0x5c, SetTextureAnchor -2)");
        app.freeSheet(app.ssPanel); app.freeSheet(app.ssArrows);
        app.ssPanel = std::move(oldPanel); app.ssArrows = std::move(oldArrows);
    }
    const std::string keyboardSheet = app.root + "/ret_all/dc_editor_keyboard";
    if (std::filesystem::exists(keyboardSheet + ".tex.bin")) {
        check(app.loadSheet(keyboardSheet, app.dcEditorKeyboard) &&
              (app.dcEditorKeyboard.fr.size() == 35 || app.dcEditorKeyboard.fr.size() == 8 /* an older setup */) && app.dcEditorKeyboard.fr[0].w == 512 && app.dcEditorKeyboard.fr[0].h == 256 &&
              app.dcEditorKeyboard.fr[1].w == 512 && app.dcEditorKeyboard.fr[4].w == 128,
              "Dreamcast Puzzle Edit keyboard sheet loads the key bed, moji labels, legend and phrase balloon parts");
    }
    { std::string typed; for (const auto& page : DcEditMode::kKbTyped) for (const char* row : page) typed += row;
      check(typed.size() == 148 && typed.find('`') != std::string::npos && typed.find('~') != std::string::npos,
            "Puzzle Edit comment keyboard pages follow the original English table 0x8c0cc0a4 (2 pages x 74 keys)"); }
    check(app.dcTitleForUi("Normal 01", "NORMAL 01") == "Normal 01",
          "Dreamcast hint keeps ASCII text with the generated no-BIOS font");
    if (!app.dcBiosSjis.tex)
        check(app.dcTitleForUi(std::string("Puzzle \x82\xa0", 9), "English stage") == "English stage",
              "Dreamcast hint falls back when the selected language has unavailable Shift-JIS glyphs");
    {
        app.dcBiosSjis.tex = reinterpret_cast<SDL_Texture*>(uintptr_t{1});
        app.dcSjisCodes = {0x82a0}; app.dcBiosSjis.fr = {{0, 0, 24, 24}};
        check(app.dcTitleGlyphsAvailable(std::string("PUZZLE \x82\xa0", 9)) &&
              !app.dcTitleGlyphsAvailable(std::string("PUZZLE \x82\xa2", 9)) &&
              !app.dcTitleGlyphsAvailable(std::string("BAD\x01TITLE", 9)),
              "Dreamcast BIOS title rendering accepts mapped Shift-JIS and rejects missing glyphs or control bytes");
        app.dcBiosSjis.tex = nullptr; app.dcBiosSjis.fr.clear(); app.dcSjisCodes.clear();
    }
    if (std::filesystem::exists(app.root + "/ret_all/dc_editor.tex.bin")) {
        Sheet oldEditor = std::move(app.dcEditor), oldBios = std::move(app.dcBiosAnsi);
        app.dcEditor = Sheet{}; app.dcBiosAnsi = Sheet{};
        check(app.loadSheet(app.root + "/ret_all/dc_editor", app.dcEditor), "editor confirmation art loads");
        int logicalW = 0, logicalH = 0; SDL_RenderGetLogicalSize(app.ren, &logicalW, &logicalH);
        DcEditMode editor; editor.dialog = true; editor.draw(app, 0.0f);
        int outputW = 0, outputH = 0; SDL_GetRendererOutputSize(app.ren, &outputW, &outputH);
        for (int line = 0; line < 3; ++line) {
            SDL_Rect area{210 * outputW / 640, (line == 0 ? 170 : line == 1 ? 194 : 221) * outputH / 480,
                          232 * outputW / 640, 24 * outputH / 480};
            std::vector<Uint8> pixels(area.w * area.h * 4);
            check(SDL_RenderReadPixels(app.ren, &area, SDL_PIXELFORMAT_RGBA32, pixels.data(), area.w * 4) == 0,
                  "read editor confirmation text line");
            int ink = 0;
            for (size_t i = 0; i < pixels.size(); i += 4)
                ink += pixels[i] == 8 && pixels[i + 1] == 8 && pixels[i + 2] == 132;
            check(ink > 30, "all three editor confirmation lines remain readable when the font atlas is missing");
        }
        VmsPuzzle slot;
        slot.tiles[0] = T_MouseS; slot.tiles[1] = T_CatS;
        slot.tiles[2] = T_Rocket; slot.tiles[3] = T_Hole;
        editor.drawPreviewBoard(app, slot);
        check(app.fieldObjects.size() == 3 &&
              std::count_if(app.fieldObjects.begin(), app.fieldObjects.end(),
                            [](const auto& obj) { return obj.rocket; }) == 1,
              "Puzzle Edit Load preview submits both animals and one dome");
        check(editor.st.tiles[0] == T_Floor && editor.sim.ents.empty(),
              "preview preserves the working puzzle");
        editor.drawPreviewBoard(app, VmsPuzzle{});
        check(app.fieldObjects.empty(), "changing preview clears the previous slot's objects");
        if (!app.useModels3d()) {
            DcEditMode launch;
            launch.st.tiles[0] = T_MouseS + 3;
            launch.st.tiles[1] = T_Rocket;
            launch.startPlay();
            for (int t = 0; t < 20 && launch.endAge < 0; ++t) launch.tickPass(app);
            check(launch.endAge == 0, "Puzzle Edit reaches clear with the adjacent rocket");
            launch.lids[1].tick(8, 1);
            launch.lids[1].tick(9, 1);
            launch.endAge = 2;
            launch.draw(app, 0.0f);
            auto submitted = [&](int lift) {
                return std::any_of(app.fieldObjects.begin(), app.fieldObjects.end(),
                                   [=](const auto& o) { return o.lift == lift; });
            };
            check(submitted(1) && submitted(2), "2D Puzzle Edit submits the rising rocket and smoke");
        }
        SDL_RenderSetLogicalSize(app.ren, logicalW, logicalH);
        app.freeSheet(app.dcEditor); app.dcEditor = std::move(oldEditor); app.dcBiosAnsi = std::move(oldBios);
    }
    {
        DcEditMode titleEditor;
        titleEditor.titleEntry = true; SDL_StartTextInput();
        SDL_Event typed{}; typed.type = SDL_TEXTINPUT; SDL_strlcpy(typed.text.text, "A title ", sizeof typed.text.text); titleEditor.event(app, typed);
        typed = SDL_Event{}; typed.type = SDL_TEXTINPUT; SDL_strlcpy(typed.text.text, "with extras beyond twenty", sizeof typed.text.text); titleEditor.event(app, typed);
        check(titleEditor.titleInput == "A title with extras " && titleEditor.titleInput.size() == 20,
              "Puzzle Edit title entry accepts printable ASCII and enforces the VMS 20-character limit");
        SDL_Event titleDone{}; titleDone.type = SDL_KEYDOWN; titleDone.key.keysym.sym = SDLK_RETURN; titleEditor.event(app, titleDone);
        check(titleEditor.titleConfirmed && !titleEditor.titleEntry, "Puzzle Edit title entry confirms on Enter");
        check(titleEditor.currentPuzzle(1).title == titleEditor.titleInput, "Puzzle Edit exports the entered title bytes unchanged");
        DcEditMode padTitle; padTitle.titleEntry = true;   // the original comment keyboard (Flycast local/kbcap): opens on '`', overwrites at the cursor, wide keys, wrap
        auto press = [&](DcEditMode& m, SDL_GameControllerButton b) { SDL_Event ev{}; ev.type = SDL_CONTROLLERBUTTONDOWN; ev.cbutton.button = (Uint8)b; m.event(app, ev); };
        press(padTitle, SDL_CONTROLLER_BUTTON_A);
        check(padTitle.titleInput == "`", "Puzzle Edit comment keyboard opens on the '`' key");
        press(padTitle, SDL_CONTROLLER_BUTTON_X);
        check(padTitle.titleInput.empty(), "Puzzle Edit comment keyboard X deletes the previous character");
        press(padTitle, SDL_CONTROLLER_BUTTON_DPAD_RIGHT); press(padTitle, SDL_CONTROLLER_BUTTON_DPAD_DOWN); press(padTitle, SDL_CONTROLLER_BUTTON_A);
        check(padTitle.titleInput == "B", "Puzzle Edit comment keyboard moves by one key and one row");
        press(padTitle, SDL_CONTROLLER_BUTTON_DPAD_UP); press(padTitle, SDL_CONTROLLER_BUTTON_DPAD_UP); press(padTitle, SDL_CONTROLLER_BUTTON_A);
        check(padTitle.titleInput == "BHello!" && padTitle.titleCursor == 7, "Puzzle Edit comment keyboard phrase key types its phrase (0x8c0cc134)");
        padTitle.titleKey = 12; press(padTitle, SDL_CONTROLLER_BUTTON_A); press(padTitle, SDL_CONTROLLER_BUTTON_A);
        padTitle.titleKey = 28; press(padTitle, SDL_CONTROLLER_BUTTON_A);
        check(padTitle.titleInput == "BHell=!" && padTitle.titleCursor == 6, "Puzzle Edit comment keyboard left arrow moves the cursor and keys overwrite");
        padTitle.titleKey = 30; press(padTitle, SDL_CONTROLLER_BUTTON_A);
        check(padTitle.titleInput == "BHell=", "Puzzle Edit comment keyboard Delete removes the character under the cursor");
        padTitle.titleKey = 14; press(padTitle, SDL_CONTROLLER_BUTTON_A);
        check(padTitle.titleInput == "BHell" && padTitle.titleCursor == 5, "Puzzle Edit comment keyboard Back Space removes the previous character");
        padTitle.titleKey = 78; press(padTitle, SDL_CONTROLLER_BUTTON_A);
        press(padTitle, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER); padTitle.titleKey = 17; press(padTitle, SDL_CONTROLLER_BUTTON_A);
        check(padTitle.titleInput == "BHell !" && padTitle.titlePage == 1, "Puzzle Edit comment keyboard Space key and the L/R symbol page");
        padTitle.titleKey = 16; press(padTitle, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
        check(padTitle.titleKey == 30, "Puzzle Edit comment keyboard wraps left onto the wide Delete key");
        padTitle.titleKey = 1; press(padTitle, SDL_CONTROLLER_BUTTON_DPAD_UP);
        check(padTitle.titleKey == 81, "Puzzle Edit comment keyboard wraps up from the phrase row to the bottom row");
        padTitle.titleKey = 14; press(padTitle, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
        check(padTitle.titleKey == 0, "Puzzle Edit comment keyboard treats Back Space as one key and wraps right");
        DcEditMode longTitle; longTitle.titleEntry = true; longTitle.titleKey = 7; press(longTitle, SDL_CONTROLLER_BUTTON_A);
        check(longTitle.titleInput == "Congrats! You're goo", "Puzzle Edit comment keyboard caps a phrase at 20 characters");
        press(padTitle, SDL_CONTROLLER_BUTTON_START);
        check(padTitle.titleConfirmed && !padTitle.titleEntry && padTitle.currentPuzzle(1).title == "BHell !",
              "Puzzle Edit comment keyboard Start (Done) confirms the comment");
        DcEditMode backTitle; backTitle.titleEntry = true; press(backTitle, SDL_CONTROLLER_BUTTON_B);
        check(!backTitle.titleEntry && !backTitle.titleConfirmed, "Puzzle Edit comment keyboard B (Previous) leaves without saving");
        DcEditMode mouseTitle; mouseTitle.titleEntry = true;
        SDL_Event mouseKey{}; mouseKey.type = SDL_MOUSEBUTTONDOWN; mouseKey.button.button = SDL_BUTTON_LEFT; mouseKey.button.x = 32 + 28 + 14; mouseKey.button.y = 286 + 28 + 14; mouseTitle.event(app, mouseKey);
        check(mouseTitle.titleInput == "1", "Puzzle Edit title keyboard supports clicking its displayed key");
        DcEditMode editor;
        check(editor.music() == 11,
              "Dreamcast Puzzle Edit requests CD track 15 from initializer 0x8c02dcc6");
        editor.startPlay();
        check(editor.fileScreen == 6 && !editor.playing,
              "Dreamcast Puzzle Edit refuses Play when there is no mouse");
        editor.st.tiles[0] = T_MouseS;
        editor.fileScreen = 0;
        editor.startPlay();
        check(editor.playing, "Dreamcast Puzzle Edit starts Play when a mouse exists");
        check(editor.music() == 11, "Puzzle Edit Play retains the editor's original CD track");
        {
            DcEditMode mouseEntry; mouseEntry.tool = 1; mouseEntry.st.tiles[0] = T_MouseS + East; mouseEntry.st.tiles[2] = T_Rocket;
            mouseEntry.arrows.push_back({1, 0, East}); mouseEntry.startPlay();
            std::vector<int> cues; mouseEntry.sfx = [&](int cue) { cues.push_back(cue); };
            for (int i = 0; i < 42 && (mouseEntry.sim.saved == 0 || cues.empty()); ++i) mouseEntry.tickPass(app);
            check(mouseEntry.sim.saved == 1 && cues == std::vector<int>{6},
                  "Puzzle Edit Play dispatches the original cue 6 when a mouse enters a rocket (0x8c019678)");
        }
        {
            DcEditMode failedEntry; failedEntry.playing = true; failedEntry.failureAge = 0;
            Entity pending; pending.mouse = true; pending.rocketIn = true; pending.puzzleRocketEntryPending = true;
            failedEntry.sim.ents.push_back(pending);
            std::vector<int> cues; failedEntry.sfx = [&](int cue) { cues.push_back(cue); };
            failedEntry.tickPass(app);
            check(failedEntry.sim.ents[0].done && cues == std::vector<int>{6},
                  "Puzzle Edit failure hold still dispatches a pending rocket finalizer cue");
        }
        {
            DcEditMode catEntry; catEntry.tool = 1; catEntry.st.tiles[0] = T_CatS + East; catEntry.st.tiles[2] = T_Rocket; catEntry.st.tiles[8 * kCols + 11] = T_MouseS;
            catEntry.arrows.push_back({1, 0, East}); catEntry.startPlay();
            std::vector<int> cues; catEntry.sfx = [&](int cue) { cues.push_back(cue); };
            for (int i = 0; i < 80 && catEntry.sim.catsInRocket == 0; ++i) catEntry.tickPass(app);
            check(catEntry.sim.catsInRocket == 1 && cues == std::vector<int>{7},
                  "Puzzle Edit Play dispatches the original cue 7 when a cat enters a rocket (0x8c011532)");
        }
        DcEditMode failedPlay; failedPlay.tool = 1; failedPlay.st.tiles[0] = T_MouseS + 3; failedPlay.st.tiles[1] = T_Hole;
        failedPlay.startPlay();
        for (int i = 0; i < 20 && failedPlay.failureAge < 0; ++i) failedPlay.tickPass(app);
        check(failedPlay.playing && failedPlay.failureAge == 0 && failedPlay.sim.killed == 1 &&
              failedPlay.failureFocusTarget() == 0,
              "Puzzle Edit mouse-hole failure enters its result phase and focuses the falling mouse");
        const int failureTick = failedPlay.sim.now;
        const float deathScale = failedPlay.sim.ents[0].rocketCounter;
        const float deathX = failedPlay.sim.ents[0].x;
        const int deathAngle = app.angs[0];
        for (int i = 0; i < 10; ++i) failedPlay.tickPass(app);
        check(failedPlay.playing && failedPlay.failureAge == 10 && failedPlay.sim.now == failureTick + 10 &&
              failedPlay.sim.ents[0].rocketCounter < deathScale && failedPlay.sim.ents[0].rocketCounter > 0.0f &&
              failedPlay.sim.ents[0].x == deathX && app.angs[0] == ((deathAngle + 10 * 0x1000) & 0xffff),
              "Puzzle Edit failure freezes movement but continues the original shrinking and spinning mouse death animation");
        std::vector<std::pair<float, int>> layers;
        auto collect = [&](float scale, int alpha) { layers.emplace_back(scale, alpha); };
        App::mobileFocusLayers(failedPlay.failureAge, 1, collect);
        check(layers.size() == 3 && layers[0].second == 200 && layers[1].second == 120 && layers[2].second == 60 &&
              layers[0].first < layers[1].first && layers[1].first < layers[2].first,
              "Mobile editor failure draws the contracting ring and two fading positions");
        layers.clear();
        App::mobileFocusLayers(40, 2, collect);
        check(layers.size() == 1 && layers[0].first == 0.8f && layers[0].second == 200,
              "Mobile failure draws the settled ring once even when fast forwarding");
        for (int i = 10; i < 119; ++i) failedPlay.tickPass(app);
        check(failedPlay.playing && failedPlay.failureAge == 119 && failedPlay.sim.now == failureTick + 119 &&
              failedPlay.sim.ents[0].rocketCounter > 0.0f && failedPlay.sim.ents[0].rocketCounter < 0.3f,
              "Puzzle Edit failure result holds while the task server continues the 150-pass death animation");
        failedPlay.tickPass(app);
        check(!failedPlay.playing && failedPlay.failureAge == -1 && failedPlay.sim.killed == 0 &&
              failedPlay.st.tiles[0] == T_MouseS + 3 && failedPlay.st.tiles[1] == T_Hole,
              "Puzzle Edit failure returns to the edited board after the original 120-frame phase");
        DcEditMode catRocketFailure; catRocketFailure.tool = 1;
        catRocketFailure.st.tiles[0] = T_MouseS;
        catRocketFailure.st.tiles[1] = T_CatS + 3;
        catRocketFailure.st.tiles[2] = T_Rocket;
        catRocketFailure.startPlay();
        for (int i = 0; i < 100 && catRocketFailure.failureAge < 0; ++i) catRocketFailure.tickPass(app);
        check(catRocketFailure.playing && catRocketFailure.failureAge == 0 && catRocketFailure.sim.catsInRocket == 1 &&
              catRocketFailure.failureFocusTarget() == 1,
              "Puzzle Edit cat entering a rocket starts the shared failure phase and focuses the cat");
        const float catEntryScale = catRocketFailure.sim.ents[1].rocketCounter;
        const float catEntryX = catRocketFailure.sim.ents[1].x;
        const int catEntryAngle = app.angs[1];
        float rocketStep;
        const uint32_t rocketStepBits = kRocketStepBits;
        std::memcpy(&rocketStep, &rocketStepBits, sizeof rocketStep);
        const float puzzleCatStep = 0.2f * rocketStep;
        float expectedCatScale = catEntryScale;
        for (int i = 0; i < 10; ++i) {
            expectedCatScale = std::max(0.0f, expectedCatScale + puzzleCatStep);
            catRocketFailure.tickPass(app);
        }
        check(catRocketFailure.failureAge == 10 && catRocketFailure.sim.ents[1].rocketCounter == expectedCatScale &&
              catRocketFailure.sim.ents[1].x == catEntryX && app.angs[1] != catEntryAngle,
              "Puzzle cat rocket entry shrinks by the source mode factor 0.2/30 per pass and spins during failure hold");
        DcEditMode catHoleFailure; catHoleFailure.tool = 1;
        catHoleFailure.st.tiles[0] = T_CatS + 3;
        catHoleFailure.st.tiles[1] = T_Hole;
        catHoleFailure.st.tiles[8 * kCols + 11] = T_MouseS;
        catHoleFailure.startPlay();
        for (int i = 0; i < 40 && !catHoleFailure.sim.catLostInHole(); ++i) catHoleFailure.tickPass(app);
        check(catHoleFailure.playing && catHoleFailure.failureAge < 0 && catHoleFailure.sim.catLostInHole(),
              "a cat falling in a hole does not fail a Puzzle Edit run (0x8c02df40 reads only the cat-in-rocket flag)");
        float expectedHoleScale = catHoleFailure.sim.ents[0].rocketCounter;
        for (int i = 0; i < 10; ++i) {
            expectedHoleScale = std::max(0.0f, expectedHoleScale + puzzleCatStep);
            catHoleFailure.tickPass(app);
        }
        check(catHoleFailure.sim.catLostInHole() && catHoleFailure.sim.ents[0].rocketCounter == expectedHoleScale,
              "Puzzle cat hole fall uses CatWalkExe's shared 0.2/30 shrink callback (0x8c0115c0 -> 0x8c011340)");
    }
    {
        check(DcEditMode::editCue(5, false) == 1 && DcEditMode::editCue(5, true) == 4 &&
              DcEditMode::editCue(3, true) == 4 && DcEditMode::editCue(4, true) == 4 &&
              DcEditMode::editCue(6, true) == 4 && DcEditMode::editCue(2, false) == 1,
              "Puzzle Edit object and arrow caps use the original error cue");
        {
            DcEditMode edges;
            edges.tool = 2; edges.cx = 11; edges.cy = 8;
            auto closed = [&] {
                return std::count(std::begin(edges.st.hw), std::end(edges.st.hw), 1) == 24 &&
                       std::count(std::begin(edges.st.vw), std::end(edges.st.vw), 1) == 18;
            };
            check(closed(), "Puzzle Edit starts with the 42 perimeter walls");
            edges.edit(0); edges.edit(1);
            check(!edges.st.hw[11] && !edges.st.hw[119] && !edges.st.vw[104] && !edges.st.vw[116] &&
                  !(edges.sim.coll[8][11] & (kWallS | kWallE)) && !(edges.sim.coll[0][11] & kWallN) &&
                  !(edges.sim.coll[8][0] & kWallW), "Puzzle Edit opens both ends of each wraparound path");
            edges.cy = 0; edges.edit(3);
            edges.cy = 8; edges.cx = 0; edges.edit(2);
            check(closed(), "Puzzle Edit closes both paths from the opposite edges");
            edges.cx = 3; edges.cy = 3; edges.edit(0);
            check(edges.st.hw[4 * kCols + 3] && !edges.st.hw[3 * kCols + 3], "Interior edge stays local");
            edges.tool = 0; edges.edit(0); edges.edit(0);
            check(closed() && !edges.st.hw[4 * kCols + 3], "Create resets editor border and inner walls");
        }
        DcEditMode cappedMice; cappedMice.tool = 3; cappedMice.cx = 11; cappedMice.cy = 8;
        for (int i = 0; i < 100; ++i) cappedMice.st.tiles[i] = T_MouseS;
        const auto fullMouseBoard = cappedMice.st.tiles;
        cappedMice.edit(0);
        check(cappedMice.st.tiles == fullMouseBoard && DcEditMode::editCue(3, true) == 4,
              "Puzzle Edit rejects a 101st mouse without changing the board and selects cue 4");
        DcEditMode cappedCats; cappedCats.tool = 4; cappedCats.cx = 11; cappedCats.cy = 8;
        for (int i = 0; i < 20; ++i) cappedCats.st.tiles[i] = T_CatS;
        const auto fullCatBoard = cappedCats.st.tiles;
        cappedCats.edit(0);
        check(cappedCats.st.tiles == fullCatBoard && DcEditMode::editCue(4, true) == 4,
              "Puzzle Edit rejects a 21st cat without changing the board and selects cue 4");
        DcEditMode cappedRockets; cappedRockets.tool = 6; cappedRockets.cx = 11; cappedRockets.cy = 8;
        for (int i = 0; i < 30; ++i) cappedRockets.st.tiles[i] = T_Rocket;
        const auto fullRocketBoard = cappedRockets.st.tiles;
        cappedRockets.edit(0);
        check(cappedRockets.st.tiles == fullRocketBoard && DcEditMode::editCue(6, true) == 4,
              "Puzzle Edit rejects a 31st rocket without changing the board and selects cue 4");
        cappedRockets.cx = 0; cappedRockets.cy = 0;
        cappedRockets.edit(0);
        check(cappedRockets.st.tiles[0] == T_Floor,
              "Puzzle Edit Set toggles an existing rocket off, even at the 30-rocket limit");
        cappedRockets.edit(0);
        check(cappedRockets.st.tiles[0] == T_Rocket,
              "Puzzle Edit Set adds a rocket back after its toggle frees a slot");
        DcEditMode holeToggle; holeToggle.tool = 7; holeToggle.cx = 3; holeToggle.cy = 2;
        holeToggle.edit(0); holeToggle.edit(0);
        check(holeToggle.st.tiles[2 * kCols + 3] == T_Floor,
              "Puzzle Edit Hole Set toggles an existing hole back to floor");
        DcEditMode solution;
        solution.tool = 5; solution.cx = 2; solution.cy = 3;
        solution.edit(0);  // A: down (0)
        check(solution.arrows == std::vector<std::array<int, 3>>{{2, 3, 0}},
              "Puzzle Edit Solution A places a down arrow at the cursor");
        solution.edit(0);
        check(solution.arrows.empty(),
              "Puzzle Edit Solution repeats remove a same-direction arrow (original FUN_8c02eca0)");
        solution.edit(0); solution.edit(1);
        check(solution.arrows == std::vector<std::array<int, 3>>{{2, 3, 3}},
              "Puzzle Edit Solution replaces a cursor arrow when its direction differs");
        solution.arrows = {{0, 0, 0}, {2, 3, 3}, {4, 0, 1}};
        solution.edit(3);
        check(solution.arrows == std::vector<std::array<int, 3>>{{0, 0, 0}, {2, 3, 2}, {4, 0, 1}},
              "Puzzle Edit Solution changes direction in place without reordering arrows");
        solution.arrows.clear();
        for (int i = 0; i < 12; ++i) solution.arrows.push_back({i, 0, 0});
        solution.cx = 11; solution.cy = 0;
        solution.edit(1);
        check(solution.arrows.size() == 12 && solution.arrows.back() == std::array<int, 3>{11, 0, 3},
              "Puzzle Edit Solution replaces at the 12-arrow limit without increasing the count");
        solution.cx = 11; solution.cy = 1;
        solution.st.tiles[solution.cy * kCols + solution.cx] = T_Rocket;
        const auto fullArrowList = solution.arrows;
        solution.edit(0);
        check(solution.arrows == fullArrowList && solution.st.tiles[solution.cy * kCols + solution.cx] == T_Rocket &&
              DcEditMode::editCue(5, true) == 4,
              "Puzzle Edit Solution rejects a thirteenth arrow without changing the board and selects error cue 4");
        solution.arrows.clear();
        solution.cx = 2; solution.cy = 3; solution.st.tiles[3 * kCols + 2] = T_Rocket;
        solution.edit(0);
        check(solution.st.tiles[3 * kCols + 2] == T_Floor && solution.arrows.size() == 1,
              "Puzzle Edit Solution clears a rocket before placing a new arrow");
        solution.st.tiles[3 * kCols + 2] = T_Hole;
        solution.edit(1);
        check(solution.st.tiles[3 * kCols + 2] == T_Hole && solution.arrows[0][2] == 3,
              "Puzzle Edit Solution direction replacement does not clear the underlying tile");
        solution.cx = 3; solution.st.tiles[3 * kCols + 3] = T_Hole;
        solution.edit(0);
        check(solution.st.tiles[3 * kCols + 3] == T_Floor && solution.arrows.size() == 2,
              "Puzzle Edit Solution clears a hole before appending a new arrow");
    }
    {
        namespace fs = std::filesystem;
        const std::string oldSaveDir = app.saveDir;
        const fs::path dir = testTemp() / "ccr_editor_delete_slots_test";
        std::error_code ec;
        fs::remove_all(dir, ec); fs::create_directories(dir / "puzzle_edit", ec);
        app.saveDir = dir.string();
        const fs::path atomicPath = dir / "atomic.vms", invalidChild = atomicPath / "child.vms";
        { FILE* f = fopen(atomicPath.string().c_str(), "wb"); if (f) { fwrite("old", 1, 3, f); fclose(f); } }
        check(writeFileAtomic(atomicPath.string(), std::vector<uint8_t>{'n', 'e', 'w'}), "atomic file replacement succeeds");
        std::vector<uint8_t> atomicBytes; { FILE* f = fopen(atomicPath.string().c_str(), "rb"); if (f) { uint8_t b[8]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) atomicBytes.insert(atomicBytes.end(), b, b + n); fclose(f); } }
        check(atomicBytes == std::vector<uint8_t>({'n', 'e', 'w'}), "atomic replacement writes the complete new file");
        { FILE* f = fopen(atomicPath.string().c_str(), "wb"); if (f) { fwrite("safe", 1, 4, f); fclose(f); } }
        check(!writeFileAtomic(invalidChild.string(), std::vector<uint8_t>{'b', 'a', 'd'}), "atomic write failure is reported");
        atomicBytes.clear(); { FILE* f = fopen(atomicPath.string().c_str(), "rb"); if (f) { uint8_t b[8]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) atomicBytes.insert(atomicBytes.end(), b, b + n); fclose(f); } }
        check(atomicBytes == std::vector<uint8_t>({'s', 'a', 'f', 'e'}), "atomic write failure preserves the previous file");
        uint32_t oldClear[4]; memcpy(oldClear, app.clr, sizeof oldClear); const uint32_t oldTutorial = app.tutDone; const bool oldClrLoaded = app.clrLoaded;
        const bool oldTestRun = app.testRun;
        app.clrLoaded = true; memset(app.clr, 0, sizeof app.clr); app.tutDone = 0; app.testRun = false;
        const fs::path progressPath = dir / "progress.bin";
        { FILE* f = fopen(progressPath.string().c_str(), "wb"); if (f) { fwrite("prior-progress", 1, 14, f); fclose(f); } }
        fs::create_directory(progressPath.string() + ".tmp", ec);
        check(!app.setCleared(0) && app.clr[0] == 0,
              "failed clear save reports failure without exposing unsaved progress in memory");
        std::string priorProgress; check(readFile(progressPath.string(), priorProgress) && priorProgress == "prior-progress",
              "failed clear save preserves the existing progress file");
        {
            const bool oldLook = app.dcLook; const int oldStageSet = app.stageSet;
            SDL_Texture* oldStart = app.dcPuzzleStart.tex; SDL_Texture* oldCancel = app.dcPuzzleCancel.tex;
            SDL_Texture* oldRoll = app.dcStaffRoll.tex;
            app.dcLook = true; app.stageSet = 0;
            app.dcPuzzleStart.tex = app.dcPuzzleCancel.tex = app.dcStaffRoll.tex = reinterpret_cast<SDL_Texture*>(1);
            app.clr[0] = 0x1fffffe; app.clr[1] = app.clr[2] = app.clr[3] = 0;
            PuzzleMode failedClear; failedClear.cur = 24; failedClear.recordClear(app);
            check(!failedClear.clearSaved && !failedClear.staffRoll && app.clr[0] == 0x1fffffe,
                  "failed group-clear save neither commits progress nor queues an unlock roll");
            app.dcLook = oldLook; app.stageSet = oldStageSet;
            app.dcPuzzleStart.tex = oldStart; app.dcPuzzleCancel.tex = oldCancel; app.dcStaffRoll.tex = oldRoll;
        }
        fs::remove_all(progressPath.string() + ".tmp", ec);
        app.clr[0] = app.clr[1] = app.clr[2] = app.clr[3] = 0;
        app.tutDone = 0;
        check(app.setCleared(1), "Normal 02 clear writes progress successfully");
        std::string savedProgress;
        std::string expectedProgress(40, '\0'); expectedProgress[0] = '\x02';
        check(readFile(progressPath.string(), savedProgress) && savedProgress == expectedProgress,
              "Normal 02 clear serializes the four clear masks, the tutorial word, the visits to Help and the four star masks as 02 00 00 00 followed by zeros");
        {
            App menuApp;
            menuApp.headless = menuApp.menuOk = menuApp.clrLoaded = true;
            menuApp.settings.unlockAll = false;
            menuApp.root = app.root;
            MenuMode phone;
            phone.choose(menuApp);
            check(phone.next() != nullptr, "missing tutorial assets leave Puzzle reachable");
            SDL_Texture* stub = reinterpret_cast<SDL_Texture*>(&menuApp);
            menuApp.hdButton.tex = menuApp.hdFrame73.tex = menuApp.hdFont.tex = stub;
            menuApp.hdFont.box.resize(92);
            menuApp.hdFontW.resize(256);
            menuApp.hdTextMap[0x1be] = 1;
            menuApp.hdText[1] = "Tutorial";
            SDL_Event accept{}; accept.type = SDL_CONTROLLERBUTTONDOWN; accept.cbutton.button = SDL_CONTROLLER_BUTTON_A;
            HdMenuMode hd; hd.phase = 0xf;
            for (int i = 1; i <= 3; ++i) {
                phone.sel = hd.sel = i;
                phone.event(menuApp, accept); hd.event(menuApp, accept);
                check(!phone.next() && hd.chosen == -1, "both mobile menus lock Puzzle, Challenge and Battle");
            }
            check(HdMenuMode::locked(menuApp, 5) && HdMenuMode::locked(menuApp, HdMenuMode::CharEdit) && !HdMenuMode::locked(menuApp, 0) && !HdMenuMode::locked(menuApp, 4), "Stage Edit and Character Edit wait for the tutorial too; Basics and Options do not");
            {   // closed until the tutorial is done, from every row of the mobile Options
                check(HdMenuMode::basicsAvailable(menuApp) && menuApp.gbaRomInstalled(), "the tutorial and the GBA ROM are installed here"); menuApp.loadProgress(); const bool all = menuApp.settings.unlockAll; const auto done = std::exchange(menuApp.tutDone, 0); const bool look = std::exchange(menuApp.dcLook, false); menuApp.settings.unlockAll = false;
                OptionsMode wait; wait.portAct(menuApp, App::PortCharEdit); const char* no = wait.next();
                RetOptionsMode list; list.open(menuApp, RetOptionsMode::Settings); list.sel = App::PortCharEdit; list.change(menuApp, 1); const char* phoneNo = list.next();
                list.open(menuApp, RetOptionsMode::Costumes); list.sel = list.listRows() - 1; list.change(menuApp, 1);
                check(!no && !phoneNo && !list.next() && menuApp.characterEditLabel() == "Character Edit (Locked)" && menuApp.portSettingHelp(App::PortCharEdit).find("Tutorial") != std::string::npos, "Options keep Character Edit closed until the tutorial is done and say so");
                menuApp.dcLook = true; check(!menuApp.characterEditWaits(), "the Dreamcast look locks nothing"); menuApp.dcLook = false;
                menuApp.tutDone = 1; wait.portAct(menuApp, App::PortCharEdit); no = wait.next(); check(no && std::string(no) == "GBA_CHAR_EDIT", "and open it afterwards");
                menuApp.tutDone = done; menuApp.dcLook = look; menuApp.settings.unlockAll = all; if (gApp) gApp->optionsAt = {};
            }
            phone.sel = 0; phone.event(menuApp, accept);
            const char* route = phone.next();
            check(route && !strcmp(route, "BASICS"), "controller can enter Basics while locked");
            menuApp.settings.unlockAll = true;
            phone.sel = 3; phone.event(menuApp, accept);
            check(phone.next() && !menuApp.tutDone, "unlock-all bypass leaves tutorial progress unchanged");
            menuApp.settings.unlockAll = false;
            PuzzleMode lesson; lesson.basics = true; lesson.cur = 2;
            lesson.nextPuzzle();
            menuApp.saveDir = app.saveDir; menuApp.clrLoaded = false;
            SDL_Event enter{}; enter.type = SDL_KEYDOWN; enter.key.keysym.sym = SDLK_RETURN;
            phone.sel = 1; phone.event(menuApp, enter);
            check(lesson.back && phone.next() && menuApp.tutDone && menuApp.clr[0] == 2,
                  "third Basics clear persists the unlock alongside prior progress");
            menuApp.hdButton.tex = menuApp.hdFrame73.tex = menuApp.hdFont.tex = nullptr;
        }
        // Every added stage set: a clear reaches the disk and a newly started game shows it, on that puzzle and on no different board.
        {
            const int oldStageSet = app.stageSet; const auto oldExtra = app.extraClears; const bool oldExtraLoaded = app.extraClearsLoaded;
            {
                Stages clean, reused; const bool have = loadStageSet(app.root, 0, clean); reused.list.assign(25, Stages::E{}); loadStageSet(app.root, 0, reused);
                check(have && reused.list.size() == clean.list.size() && memcmp(reused.list[0].st.tiles, clean.list[0].st.tiles, sizeof clean.list[0].st.tiles) == 0, "coming back from the blank Original page shows Normal's own boards");
                uint32_t oldClr[4], oldStar[4]; memcpy(oldClr, app.clr, sizeof oldClr); memcpy(oldStar, app.excellent, sizeof oldStar); app.stageSet = 0; app.clr[0] = app.excellent[0] = 0;
                PuzzleMode lesson; lesson.basics = true; lesson.cur = 0; lesson.stock[0] = 1; lesson.recordClear(app);
                check(app.clr[0] == 0 && app.excellent[0] == 0 && !lesson.clearSaved, "a Tutorial lesson with arrows left gives Puzzle 1 neither a clear nor a star");
                memcpy(app.clr, oldClr, sizeof oldClr); memcpy(app.excellent, oldStar, sizeof oldStar);
            }
            for (const int set : {1, 2, 4, 5}) {
                Stages stages; if (!loadStageSet(app.root, set, stages)) { printf("stage set %d is not installed: its clear marks were not tested\n", set); continue; }
                fs::remove(dir / "extra_clears.bin", ec); app.extraClears.clear(); app.extraClearsLoaded = false; app.stageSet = set;
                const int count = (int)stages.list.size(), picks[3] = {0, count / 2, count - 1};
                for (const int pick : picks) { PuzzleMode play; play.stages = stages; play.cur = pick; play.recordClear(app); check(play.clearSaved, "clearing a puzzle of an added set reports a save"); }
                App later; later.saveDir = app.saveDir; later.stageSet = set;
                std::unordered_map<uint64_t, int> boards; for (const auto& e : stages.list) ++boards[stageKey(e)];
                bool kept = true, others = true;
                std::unordered_set<uint64_t> cleared; for (const int pick : picks) { cleared.insert(stageKey(stages.list[pick])); kept = kept && later.isCleared(stages, pick); }
                for (int i = 0; i < count; ++i) others = others && later.isCleared(stages, i) == (cleared.count(stageKey(stages.list[i])) != 0);
                check(kept, "a restarted game shows the clears of an added set");
                check(others, "a clear in an added set marks no other board");
                printf("stage set %d: %d puzzles, %d different boards\n", set, count, (int)boards.size());
            }
            app.stageSet = oldStageSet; app.extraClears = oldExtra; app.extraClearsLoaded = oldExtraLoaded;
        }
        // The GBA's Stage Challenge keeps its clears and best times apart from the Dreamcast's: a slower repeat leaves the time alone.
        {
            const bool oldGba = gChallengeGba, oldLoaded = app.challengeMaskLoaded; const uint32_t oldMask = app.challengeMask;
            for (const bool gba : {false, true}) {
                gChallengeGba = gba; app.challengeMaskLoaded = false;
                ChallengeMode play; if (!play.load(app.root, 3)) { printf("challenge set %d is not installed: its records were not tested\n", (int)gba); continue; }
                play.game.playTick = play.bgame.playTick = 9 * 60 + 30;
                play.saveResult(app);
                const int seconds = play.battle ? play.bgame.clearSeconds() : play.game.clearSeconds();
                const auto saved = ChallengeMode::loadSave(app.challengeSavePath());
                check(saved.mask == 1u << 3 && saved.best[3] == (uint32_t)seconds, "a Stage Challenge clear and its time reach that set's own file");
                ChallengeMode::Save faster = saved; faster.best[3] = 1;
                std::vector<uint8_t> bytes(sizeof faster); memcpy(bytes.data(), &faster, sizeof faster); writeFileAtomic(app.challengeSavePath(), bytes);
                check(seconds > 1, "the tested clear has a time");
                play.saveResult(app); check(ChallengeMode::loadSave(app.challengeSavePath()).best[3] == 1, "a slower Stage Challenge clear keeps the best time");
                writeFileAtomic(app.challengeSavePath(), std::vector<uint8_t>(sizeof(ChallengeMode::Save), 0));
            }
            gChallengeGba = oldGba; app.challengeMaskLoaded = oldLoaded; app.challengeMask = oldMask;
        }
        memcpy(app.clr, oldClear, sizeof oldClear); app.tutDone = oldTutorial; app.clrLoaded = oldClrLoaded; app.testRun = oldTestRun;
        DcEditMode emptyEditor;
        emptyEditor.openFiles(1);
        const bool emptyLoad = emptyEditor.fileScreen == 4 && emptyEditor.savedPuzzles.empty() &&
            std::string(emptyEditor.noDataPrompt()) == "Select a file to load.";
        emptyEditor.openFiles(2);
        check(emptyLoad && emptyEditor.fileScreen == 4 && emptyEditor.savedPuzzles.empty() &&
              std::string(emptyEditor.noDataPrompt()) == "Select a file to delete.",
              "Dreamcast Puzzle Edit shows the matching no-data prompt for empty Load and Delete screens");
        VmsPuzzle first, second, third;
        first.title = "FIRST"; second.title = "SECOND"; third.title = "THIRD";
        auto writePack = [&](const fs::path& path, const std::vector<VmsPuzzle>& puzzles) {
            const auto bytes = vms::writePack(puzzles); FILE* f = fopen(path.string().c_str(), "wb");
            if (f) { fwrite(bytes.data(), 1, bytes.size(), f); fclose(f); }
        };
        const fs::path firstPack = dir / "puzzle_edit" / "a.VMS", secondPack = dir / "puzzle_edit" / "b.VMS";
        writePack(firstPack, {first, second}); writePack(secondPack, {third});
        { FILE* f = fopen((dir / "puzzle_edit" / "b.VMI").string().c_str(), "wb"); if (f) { fputc(1, f); fclose(f); } }
        fs::create_directories(dir / "imports", ec);
        VmsPuzzle imported; imported.title = "IMPORTED"; imported.tiles[7] = T_MouseS + 2; imported.tiles[19] = T_Rocket; imported.arrows.push_back({4, 2, 3});
        const fs::path importedPack = dir / "imports" / "DreamcastPack.VMS"; writePack(importedPack, {imported});
        DcEditMode editor; editor.refreshPuzzleFiles();
        check(editor.savedPuzzles.size() == 3 && editor.puzzleSlots == std::vector<int>({0, 1, 0}),
              "Dreamcast Puzzle Edit tracks each slot within its own VMS pack");
        editor.openFiles(1);
        auto importedIt = std::find_if(editor.puzzlePaths.begin(), editor.puzzlePaths.end(), [&](const std::string& path) { return fs::path(path).filename() == importedPack.filename(); });
        const bool importedLoadListed = editor.fileScreen == 1 && importedIt != editor.puzzlePaths.end();
        if (importedLoadListed) { const int k = (int)(importedIt - editor.puzzlePaths.begin()); editor.listCursor = (int)(std::find(editor.listRows.begin(), editor.listRows.end(), 100 + k) - editor.listRows.begin()); editor.loadSelected(); }
        check(importedLoadListed && editor.st.tiles[7] == T_MouseS + 2 && editor.st.tiles[19] == T_Rocket &&
              editor.arrows == std::vector<std::array<int, 3>>{{4, 2, 3}},
              "Puzzle Edit Load imports a Dreamcast VMS puzzle with its board and solution arrows");
        editor.openFiles(2);
        check(editor.fileScreen == 2 && std::none_of(editor.puzzlePaths.begin(), editor.puzzlePaths.end(), [&](const std::string& path) { return fs::path(path).filename() == importedPack.filename(); }) &&
              std::filesystem::exists(importedPack),
              "Puzzle Edit Delete lists local saves only and leaves imported VMS packs untouched");
        editor.refreshPuzzleFiles();
        editor.listCursor = 2; editor.deleteSelected();
        check(!fs::exists(secondPack) && !fs::exists(dir / "puzzle_edit" / "b.VMI") && editor.savedPuzzles.size() == 2,
              "Dreamcast Puzzle Edit deletes a puzzle in a later VMS pack");
        editor.listCursor = 1; editor.deleteSelected();
        std::vector<uint8_t> bytes; { FILE* f = fopen(firstPack.string().c_str(), "rb"); if (f) { uint8_t buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + n); fclose(f); } }
        std::vector<VmsPuzzle> remaining;
        check(vms::readPack(bytes, remaining) == 1 && remaining[0].title == "FIRST",
              "Dreamcast Puzzle Edit deletes the selected slot within a multi-puzzle pack");
        {   // Puzzle Edit slot files (0x8c02fa60 save list, 0x8c030c00 load, 0x8c02ffc0 delete): one CHU_CHU__Enn file per slot
            const bool oldRun = app.testRun; app.testRun = false;
            DcEditMode ed; ed.st.tiles[0] = T_MouseS + 3; ed.st.tiles[1] = T_Rocket; ed.sim.load(ed.st);   // a mouse facing right into a rocket: saveable
            ed.beginTitleEntry(); check(ed.fileScreen == 7 && ed.slotCursor == 0 && !ed.titleEntry, "Puzzle Edit Save opens the 25-slot save list first");
            ed.fileKey(app, false, false, false, true); check(ed.titleEntry && ed.saveSlot == 0 && ed.fileScreen == 0, "A on a free slot opens the comment keyboard");
            ed.titleInput = "HI"; ed.confirmTitle();
            std::vector<uint8_t> e01; { FILE* f = fopen((dir / "puzzle_edit" / "CCRE01.VMS").string().c_str(), "rb"); if (f) { uint8_t buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) e01.insert(e01.end(), buf, buf + n); fclose(f); } }
            VmsPuzzle back; check(vms::readEditFile(e01, back) == 1 && back.title == "HI                  " && back.tiles[1] == T_Rocket && ed.currentSlot == 0 && fs::exists(dir / "puzzle_edit" / "CCRE01.VMI"),
                  "Done writes CHU_CHU__E01 (comment padded to 20) and makes it the current file");
            ed.beginTitleEntry(); ed.fileKey(app, false, true, false, false); ed.fileKey(app, true, false, false, false); ed.fileKey(app, true, false, false, false);
            check(ed.slotCursor == 0, "the save list moves one row per press and does not wrap at the top");
            ed.fileKey(app, false, false, false, true); check(ed.titleEntry && !ed.fileConfirm && ed.titleInput == "HI", "the current file's slot saves without asking; the keyboard starts from its comment");
            ed.titleEntry = false; ed.currentSlot = -1; ed.beginTitleEntry(); ed.fileKey(app, false, false, false, true);
            check(ed.fileConfirm && !ed.titleEntry, "another file's slot asks 'Puzzle data exists ... Are you sure?'");
            ed.fileKey(app, false, false, true, false); check(!ed.fileConfirm && ed.fileScreen == 7, "No returns to the save list");
            for (int k = 0; k < 30; ++k) ed.fileKey(app, false, true, false, false);
            check(ed.slotCursor == 24 && ed.slotTop == 13, "the save list stops at E25 with E14-E25 shown");
            ed.fileKey(app, false, false, true, false); check(ed.fileScreen == 0, "B leaves the save list");
            ed.st = Stage{}; ed.openFiles(1); ed.listCursor = 0;
            check(ed.fileScreen == 1 && !ed.listRows.empty() && ed.listRows[0] == 0, "Load lists the saved slot file first");
            ed.fileKey(app, false, false, false, true); check(ed.fileConfirm, "Load asks 'The current puzzle will be lost. Are you sure?'");
            ed.fileKey(app, false, false, false, true); check(ed.fileScreen == 0 && ed.st.tiles[1] == T_Rocket && ed.currentSlot == 0, "Yes loads the slot and makes it the current file");
            ed.openFiles(2); ed.listCursor = 0; ed.fileKey(app, false, false, false, true); check(ed.fileConfirm, "Delete asks 'The selected puzzle will be deleted. Are you sure?'");
            ed.fileKey(app, false, false, false, true); check(!fs::exists(dir / "puzzle_edit" / "CCRE01.VMS") && ed.currentSlot == -1, "Yes deletes the slot file");
            app.testRun = oldRun;
        }
        {   // the keyboard through real events: Save, A on E02, type, Enter
            const bool oldRun = app.testRun; app.testRun = false;
            DcEditMode namedSaver; namedSaver.st.tiles[0] = T_MouseS + 3; namedSaver.st.tiles[1] = T_Rocket; namedSaver.beginTitleEntry();
            namedSaver.fileKey(app, false, true, false, false); namedSaver.fileKey(app, false, false, false, true);
            SDL_Event nameText{}; nameText.type = SDL_TEXTINPUT; SDL_strlcpy(nameText.text.text, "Named Puzzle", sizeof nameText.text.text); namedSaver.event(app, nameText);
            SDL_Event nameDone{}; nameDone.type = SDL_KEYDOWN; nameDone.key.keysym.sym = SDLK_RETURN; namedSaver.event(app, nameDone);
            std::vector<uint8_t> namedBytes; { FILE* f = fopen((dir / "puzzle_edit" / "CCRE02.VMS").string().c_str(), "rb"); if (f) { uint8_t buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) namedBytes.insert(namedBytes.end(), buf, buf + n); fclose(f); } }
            VmsPuzzle named; check(!namedSaver.titleEntry && vms::readEditFile(namedBytes, named) == 2 && named.title == "Named Puzzle        ",
                  "Dreamcast Puzzle Edit title entry saves the entered name into its slot file");
            fs::create_directories(dir / "puzzle_edit" / "CCRE03.VMS", ec);   // a directory where the file goes: the write fails
            DcEditMode failing; failing.st.tiles[0] = T_MouseS + 3; failing.st.tiles[1] = T_Rocket; failing.saveSlot = 2; failing.savePuzzle();
            check(failing.fileScreen == 5 && failing.currentSlot == -1, "a failed slot write reports the error and keeps no current file");
            app.testRun = oldRun;
        }
        app.saveDir = oldSaveDir; fs::remove_all(dir, ec);
    }
    check(dcMouseModelName(0, 3) == "mouse3" &&
          dcMouseModelName(1, 3) == "mouse_b" &&
          dcMouseModelName(2, 3) == "mouse_a" &&
          dcMouseModelName(0, 3, 1) == "chao3" &&
          dcMouseModelName(0, 3, 2) == "pian3" &&
          dcMouseModelName(1, 3, 1) == "chao_gold" &&
          dcMouseModelName(1, 3, 2) == "pian3" &&
          dcMouseModelName(2, 3, 1) == "chao_roulette" &&
          dcMouseModelName(2, 3, 2) == "pian3",
          "Dreamcast 3D mouse type and costume select the expected model");
    check(dcCharacterChoices(false, false) == std::vector<int>{0} &&
          dcCharacterChoices(true, false) == (std::vector<int>{0, 1}) &&
          dcCharacterChoices(false, true) == (std::vector<int>{0, 2}) &&
          dcCharacterChoices(true, true) == (std::vector<int>{0, 1, 2}),
          "Dreamcast costume selector follows Challenge and Mania unlock availability");
    {
        namespace fs = std::filesystem;
        const Settings oldSettings = app.settings;
        const std::string oldSaveDir = app.saveDir;
        const uint32_t oldChallengeMask = app.challengeMask;
        const bool oldChallengeMaskLoaded = app.challengeMaskLoaded;
        uint32_t oldProgress[4]; std::memcpy(oldProgress, app.clr, sizeof oldProgress);
        const bool oldProgressLoaded = app.clrLoaded;
        const fs::path dir = testTemp() / "ccr_costume_selector_test";
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        app.saveDir = dir.string();
        app.settings.unlockAll = false;
        app.settings.characterStyle = 2;
        app.challengeMask = 0; app.challengeMaskLoaded = false;
        std::memset(app.clr, 0, sizeof app.clr); app.clrLoaded = false;
        check(app.dcCharacterStyle() == 0 && app.dcAvailableCharacterStyles() == std::vector<int>{0},
              "locked Dreamcast costumes remain unavailable and fall back to Normal");
        ChallengeMode::Save challenge{}; challenge.mask = 0x1ffffff;
        { FILE* f = fopen((app.saveDir + "/challenge.bin").c_str(), "wb"); if (f) { fwrite(&challenge, sizeof challenge, 1, f); fclose(f); } }
        uint32_t progress[4] = {0, 0, 0, 0x1ffffff};
        { FILE* f = fopen((app.saveDir + "/progress.bin").c_str(), "wb"); if (f) { fwrite(progress, sizeof progress, 1, f); fclose(f); } }
        app.challengeMaskLoaded = false; app.clrLoaded = false;
        check(app.dcCostumeUnlocked(1) && app.dcCostumeUnlocked(2) &&
              app.dcAvailableCharacterStyles() == (std::vector<int>{0, 1, 2}) && app.dcCharacterStyle() == 2,
              "Dreamcast costume availability reads the original Challenge and Mania save masks");
        DcOptionsMode options; options.page = 0; options.genRow = 0; options.genCharacter = 0;
        options.adjust(app, 1);
        check(app.settings.characterStyle == 1 && options.genCharacter == 1,
              "General Settings selects and persists the Chao style");
        options.adjust(app, 1);
        check(app.settings.characterStyle == 2 && options.genCharacter == 2,
              "General Settings advances to the Pian style");
        options.genRow = 5;
        options.accept(app);
        check(app.settings.characterStyle == 0,
              "Return to Initial Settings resets the Dreamcast character style");
        app.settings = oldSettings; app.saveDir = oldSaveDir;
        app.challengeMask = oldChallengeMask; app.challengeMaskLoaded = oldChallengeMaskLoaded;
        std::memcpy(app.clr, oldProgress, sizeof oldProgress); app.clrLoaded = oldProgressLoaded;
        fs::remove_all(dir, ec);
    }
    {
        const std::string packPath = app.root + "/dreamcast/models.bin";
        if (std::filesystem::exists(packPath)) {
            ModelPack costumeModels;
            check(costumeModels.load(app.ren, packPath), "load exported Dreamcast costume models");
            bool validRuns = !costumeModels.models.empty();
            for (const auto& model : costumeModels.models) {
                size_t first = 0;
                for (size_t end : model.surfaceEnds) {
                    if (end <= first || end > model.tris.size()) { validRuns = false; break; }
                    const auto& a = model.tris[first];
                    for (size_t i = first; i < end; ++i) {
                        const auto& b = model.tris[i];
                        if (a.mat != b.mat || a.alphaStrip != b.alphaStrip || a.untextured != b.untextured)
                            validRuns = false;
                    }
                    first = end;
                }
                if (first != model.tris.size() || first * 3 != model.index.size()) validRuns = false;
            }
            check(validRuns, "GPU surface runs cover every model index in order with matching texture and blend flags");
            bool allPoses = true;
            for (int i = 0; i < 8; ++i) {
                const Model3D* chao = costumeModels.find("chao" + std::to_string(i));
                const Model3D* pian = costumeModels.find("pian" + std::to_string(i));
                allPoses = allPoses && chao && pian && chao->tris.size() == 100 && pian->tris.size() == 90;
            }
            check(allPoses, "Dreamcast model pack contains all eight Chao/Pian poses with the disc mesh sizes");
            bool specialMousePoses = true;
            const char* specialNames[] = {"chao_gold", "chao_roulette"};
            const size_t specialTriangles[] = {104, 100};
            const size_t specialFrames[] = {9, 8};
            for (size_t i = 0; i < 2; ++i) {
                const Model3D* model = costumeModels.find(specialNames[i]);
                bool varying = false;
                if (model) for (size_t frame = 1; frame < model->frames.size(); ++frame)
                    varying = varying || model->frames[frame] != model->frames[0];
                specialMousePoses = specialMousePoses && model && model->tris.size() == specialTriangles[i] &&
                    model->frames.size() == specialFrames[i] && varying;
            }
            check(specialMousePoses, "Dreamcast Chao golden and roulette mice export their animated disc models");
        }
    }
    {
        const Settings savedSettings = app.settings;
        const std::string oldOptionsSaveDir = app.saveDir;
        const auto optionsSaveDir = testTemp() / "ccr_options_settings_test";
        std::error_code optionsEc;
        std::filesystem::remove_all(optionsSaveDir, optionsEc);
        std::filesystem::create_directories(optionsSaveDir, optionsEc);
        app.saveDir = optionsSaveDir.string();
        DcOptionsMode options;
        SDL_Event dpad{};
        dpad.type = SDL_CONTROLLERBUTTONDOWN;
        dpad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
        options.page = 1;
        options.bRow = 0;
        options.bTime = 1;
        options.event(app, dpad);
        check(options.bTime == 2, "D-pad right adjusts Dreamcast Battle play time");
        options.bRow = 1;
        options.bSpeed = 3;
        options.event(app, dpad);
        check(options.bSpeed == 4, "D-pad right adjusts Dreamcast Battle speed");
        options.bRow = 2;
        options.bMice = 0;
        options.event(app, dpad);
        check(options.bMice == 1, "D-pad right toggles high-mouse setting");
        options.bRow = 3;
        options.bArrow = 0;
        options.event(app, dpad);
        check(options.bArrow == 1, "D-pad right toggles arrow reset");
        options.page = 0;
        options.genRow = 3;
        options.genMusic = 0;
        options.event(app, dpad);
        check(options.genMusic == 1, "D-pad right selects a Dreamcast music test track");
        dpad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_LEFT;
        options.event(app, dpad);
        check(options.genMusic == 0, "D-pad left selects the previous Dreamcast music test track");
        options.genMusic = 14;
        dpad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
        options.event(app, dpad);
        check(options.genMusic == 0, "Dreamcast Music Test wraps after CD track 18");
        dpad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_LEFT;
        options.event(app, dpad);
        check(options.genMusic == 14, "Dreamcast Music Test wraps back to CD track 4");
        options.genSe = 127;
        options.genRow = 4;
        dpad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
        options.event(app, dpad);
        check(options.genSe == 0 && app.settings.seTest == 0,
              "Dreamcast SE Test wraps after cue 127");
        dpad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_LEFT;
        options.event(app, dpad);
        check(options.genSe == 127 && app.settings.seTest == 127,
              "Dreamcast SE Test wraps back to cue 0");
        app.settings.musicTest = 99;
        app.settings.seTest = 999;
        options.sel = 0;
        options.openRow(app);
        check(options.genMusic == 14 && options.genSe == 127,
              "General Settings restores bounded persisted test selections");
        options.genMusic = 1;
        options.genRow = 3;
        options.page = 0;
        {   // Options values stop at their ends (cue 11); the menu's last row resets every page but the sound output
            DcOptionsMode ends; ends.page = 1; ends.bRow = 0; ends.bTime = 3; dpad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT; ends.event(app, dpad); check(ends.bTime == 3, "Dreamcast Battle play time stops at 3 minutes");
            ends.bRow = 1; ends.bSpeed = 1; dpad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_LEFT; ends.event(app, dpad); check(ends.bSpeed == 1, "Dreamcast Battle speed stops at 1");
            app.settings.battleTime = 1; app.settings.battleMice = 1; app.settings.jumpPack = 1; app.settings.soundOutput = 0; app.settings.phrases[3] = "Go!"; ends.page = -1; ends.sel = 6; ends.openRow(app);
            check(ends.page == -1 && app.settings.battleTime == 3 && !app.settings.battleMice && !app.settings.jumpPack && !app.settings.soundOutput && app.settings.phrases[3].empty(), "Dreamcast Return to Initial Settings resets every page and keeps the sound output");
            app.settings.soundOutput = 1;
            // Keyboard F-key Settings: a phrase is written with the comment keyboard, asked about, kept, typed by its key and marked.
            if (DcOptionsMode::fkeyPage(app)) {
                auto pad = [&](SDL_GameControllerButton b) { SDL_Event ev{}; ev.type = SDL_CONTROLLERBUTTONDOWN; ev.cbutton.button = (Uint8)b; ends.event(app, ev); };
                ends.sel = 4; ends.openRow(app); check(ends.page == 4 && ends.fKey == 0, "Dreamcast Options opens Keyboard F-key Settings");
                pad(SDL_CONTROLLER_BUTTON_DPAD_LEFT); check(ends.fKey == 11, "the F-key cursor goes round"); pad(SDL_CONTROLLER_BUTTON_DPAD_RIGHT); pad(SDL_CONTROLLER_BUTTON_A); check(ends.kb.titleEntry && ends.kb.titleMax == 24, "A opens the keyboard for a phrase of 24 characters");
                pad(SDL_CONTROLLER_BUTTON_START); check(ends.kb.titleEntry, "an empty phrase is not taken");
                ends.kb.titleKey = 1; pad(SDL_CONTROLLER_BUTTON_A); ends.kb.titleKey = 78; pad(SDL_CONTROLLER_BUTTON_A); pad(SDL_CONTROLLER_BUTTON_START); check(ends.fConfirm && !ends.kb.titleEntry, "Done asks before the key is overwritten");
                pad(SDL_CONTROLLER_BUTTON_B); check(!ends.fConfirm && ends.kb.titleEntry && ends.kb.titleInput == "Hello! ", "No goes back to the phrase"); pad(SDL_CONTROLLER_BUTTON_START); pad(SDL_CONTROLLER_BUTTON_A);
                check(!ends.fConfirm && ends.page == 4 && app.settings.phrases[0] == "Hello!" && app.dcPhrase(0) == "Hello!", "Yes keeps the phrase without its last spaces");
                DcEditMode typed; typed.titleEntry = true; typed.titleKey = 0; SDL_Event ev{}; ev.type = SDL_CONTROLLERBUTTONDOWN; ev.cbutton.button = SDL_CONTROLLER_BUTTON_A; typed.event(app, ev); check(typed.titleInput == "Hello!", "the phrase key types the player's phrase");
                pad(SDL_CONTROLLER_BUTTON_DPAD_DOWN); pad(SDL_CONTROLLER_BUTTON_A); check(app.settings.phrases[0].empty() && app.dcPhrase(0) == "OK!", "Return to Initial Settings brings the language's phrases back"); pad(SDL_CONTROLLER_BUTTON_B); check(ends.page == -1, "B leaves the F-key page");
            }
        }
        if (!app.dcProgramText(0x8c0cc76c, 1).empty()) {   // the program's own texts
            const int oldLang = app.lang; const bool oldJapanese = app.dcJapanese; app.lang = 1; check(app.dcPhrase(1) == "Bonjour!", "French phrases come from the disc's program");
            app.lang = 5; app.dcJapanese = true; if (!app.dcSjisCodes.empty()) { check((unsigned char)app.dcPhrase(1)[0] == 0x82 && app.dcLine(0x8c082d58, "Records") != "Records", "Japanese texts come from the disc's program"); check(DcEditMode::kbShown(app, 1, 0, 0) == "\x82\xa0" && DcEditMode::kbPageCount(5) == 3, "the Japanese keyboard's second page is hiragana"); }
            app.lang = oldLang; app.dcJapanese = oldJapanese;
        }
        App::Song savedSongs[15];
        for (int i = 0; i < 15; ++i) {
            savedSongs[i] = app.songs[i];
            app.songs[i].tried = true;
            app.songs[i].pcm.assign(8, 123);
            app.songs[i].loopStart = 0;
            app.songs[i].loopEnd = app.songs[i].pcm.size();
        }
        SDL_AudioSpec want{};
        want.freq = 44100;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 64;
        want.callback = App::audioCb;
        want.userdata = &app;
        app.adev = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
        check(app.adev != 0, "dummy audio device for Dreamcast Music Test");
        SDL_PauseAudioDevice(app.adev, 1);
        SDL_Event confirm{};
        confirm.type = SDL_CONTROLLERBUTTONDOWN;
        confirm.cbutton.button = SDL_CONTROLLER_BUTTON_A;
        bool allTracksPlay = true;
        for (int i = 0; i < 15; ++i) {
            options.genMusic = i;
            options.event(app, confirm);
            allTracksPlay = allTracksPlay && app.curTrack == i && app.music.active && app.music.pos == 0;
        }
        check(allTracksPlay,
              "confirm plays all Dreamcast Music Test selections (CD tracks 4-18)");
        app.stopSong();
        check(app.curTrack == -1 && !app.music.active,
              "stopSong clears active track and playback state");
        app.playSong(0);
        app.pumpMusic(-2);
        check(app.curTrack == 0 && app.music.active,
              "pumpMusic(-2) preserves active Dreamcast CD track across screens");
        app.fadeSong(1);
        check(app.music.fadeTotal > 0 && app.music.fadeLeft == app.music.fadeTotal,
              "fadeSong arms linear fade-out on active track");
        app.pumpMusic(-1);
        check(app.curTrack == -1 && !app.music.active,
              "pumpMusic(-1) stops active Dreamcast CD track");
        SDL_CloseAudioDevice(app.adev);
        app.adev = 0;
        for (int i = 0; i < 15; ++i) app.songs[i] = std::move(savedSongs[i]);
        app.settings = savedSettings;
        app.saveDir = oldOptionsSaveDir;
        std::filesystem::remove_all(optionsSaveDir, optionsEc);
    }
    {
        namespace fs = std::filesystem;
        const std::string oldSaveDir = app.saveDir;
        const fs::path saveDir = testTemp() / "ccr_records_chord_test";
        std::error_code ec;
        fs::remove_all(saveDir, ec);
        fs::create_directories(saveDir, ec);
        app.saveDir = saveDir.string();
        ChallengeMode::Save seed{};
        seed.mask = 0x15;
        seed.best[0] = 91;
        seed.best[24] = 123;
        { FILE* f = fopen((app.saveDir + "/challenge.bin").c_str(), "wb"); check(f != nullptr, "create Challenge save"); if (f) { check(fwrite(&seed, sizeof seed, 1, f) == 1, "seed Challenge records"); fclose(f); } }
        const char unrelated[] = "keep progress";
        { FILE* f = fopen((app.saveDir + "/progress.bin").c_str(), "wb"); check(f != nullptr, "create unrelated progress save"); if (f) { check(fwrite(unrelated, 1, sizeof unrelated, f) == sizeof unrelated, "seed unrelated progress save"); fclose(f); } }
        DcOptionsMode options;
        options.page = 2;
        const SDL_JoystickID instance = SDL_JoystickGetDeviceInstanceID(device);
        SDL_Event trigger{};
        trigger.type = SDL_CONTROLLERAXISMOTION;
        trigger.caxis.which = instance;
        trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERLEFT;
        trigger.caxis.value = SDL_JOYSTICK_AXIS_MAX;
        options.event(app, trigger);
        trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
        options.event(app, trigger);
        SDL_Event button{};
        button.type = SDL_CONTROLLERBUTTONDOWN;
        button.cbutton.which = instance;
        button.cbutton.button = SDL_CONTROLLER_BUTTON_A;
        options.event(app, button);   // 0x8c054600: A is only "Previous"; the delete chord needs Start (the footer's triangle)
        check(options.page == -1 && ChallengeMode::loadSave(app.saveDir + "/challenge.bin").mask == 0x15,
              "Records L+R+A returns without deleting (the chord is L+R+Start)");
        options.page = 2;
        options.event(app, trigger);   // the right trigger is still held; press the left again
        trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERLEFT;
        options.event(app, trigger);
        app.settings.characterStyle = 1;   // Chao needs every Challenge clear, so the original resets it to Normal
        button.cbutton.button = SDL_CONTROLLER_BUTTON_START;
        options.event(app, button);
        const ChallengeMode::Save cleared = ChallengeMode::loadSave(app.saveDir + "/challenge.bin");
        check(cleared.mask == 0 && std::all_of(std::begin(cleared.best), std::end(cleared.best), [](uint32_t t) { return t == 0; }),
              "Dreamcast L+R+Start clears only Stage Challenge records");
        check(app.settings.characterStyle == 0, "Records delete resets the Chao costume to Normal");
        check(options.page == -1, "Records L+R+Start returns after deleting (Start is also Previous)");
        std::string preserved;
        check(readFile((app.saveDir + "/progress.bin").c_str(), preserved) && preserved == std::string(unrelated, sizeof unrelated),
              "Records delete preserves unrelated progress save");
        const std::string challengePath = app.saveDir + "/challenge.bin";
        const fs::path challengeTemp = challengePath + ".tmp";
        { FILE* f = fopen(challengePath.c_str(), "wb"); if (f) { fwrite(&seed, sizeof seed, 1, f); fclose(f); } }
        fs::create_directory(challengeTemp, ec);
        check(!options.deleteChallengeRecords(app), "Challenge record deletion reports atomic temp-file failure");
        const auto stillSeeded = ChallengeMode::loadSave(app.saveDir + "/challenge.bin");
        check(stillSeeded.mask == seed.mask && stillSeeded.best[0] == seed.best[0] && stillSeeded.best[24] == seed.best[24],
              "failed Challenge record deletion preserves the existing mask and times");
        fs::remove_all(challengeTemp, ec);
        trigger.caxis.value = 0;
        trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERLEFT;
        options.event(app, trigger);
        trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
        options.event(app, trigger);
        options.page = 2;
        app.settings.characterStyle = 2;
        button.cbutton.button = SDL_CONTROLLER_BUTTON_START;
        options.event(app, button);
        check(options.page == -1 && app.settings.characterStyle == 2, "Start alone returns from Records and keeps the Pian costume");
        options.page = 2;
        button.type = SDL_CONTROLLERBUTTONDOWN;
        button.cbutton.button = SDL_CONTROLLER_BUTTON_B;
        options.event(app, button);
        check(options.page == -1, "B returns from Dreamcast Records page");
        app.saveDir = oldSaveDir;
        fs::remove_all(saveDir, ec);
    }
    {
        PuzzleMode puzzle;
        {   // Dreamcast mouse arrow callback 0x8c0109b0: occupied tap deletes; same direction deletes only; a different direction deletes then places.
            const bool oldLook = app.dcLook;
            SDL_Texture* oldStart = app.dcPuzzleStart.tex; SDL_Texture* oldCancel = app.dcPuzzleCancel.tex;
            app.dcLook = true;
            app.dcPuzzleStart.tex = app.dcPuzzleCancel.tex = reinterpret_cast<SDL_Texture*>(uintptr_t{1});
            SDL_RenderSetLogicalSize(app.ren, GW, GH);
            SDL_AudioSpec mouseAudio{}; mouseAudio.freq = 44100; mouseAudio.format = AUDIO_S16SYS;
            mouseAudio.channels = 2; mouseAudio.samples = 64; mouseAudio.callback = App::audioCb; mouseAudio.userdata = &app;
            app.adev = SDL_OpenAudioDevice(nullptr, 0, &mouseAudio, nullptr, 0);
            check(app.adev != 0, "dummy audio device for Dreamcast Puzzle mouse placement cues");
            SDL_PauseAudioDevice(app.adev, 1);
            const size_t oldSfxSize = app.sfx.size();
            std::array<std::vector<int16_t>, 4> oldClips{};
            if (app.sfx.size() < 20) app.sfx.resize(20);
            for (int id : {0, 1, 3, 19}) oldClips[id == 0 ? 0 : id == 1 ? 1 : id == 3 ? 2 : 3] = app.sfx[id];
            app.sfx[0] = {0, 0}; app.sfx[1] = {101, 101}; app.sfx[3] = {303, 303}; app.sfx[19] = {1919, 1919};
            app.voices.clear();
            PuzzleMode mousePuzzle;
            check(mousePuzzle.load(app.root, 0), "mouse-input Puzzle load");
            Stage mouseStage{}; mouseStage.tiles[0] = T_MouseS; mouseStage.tiles[kCols - 1] = T_Rocket;
            mousePuzzle.stages.list[0].st = mouseStage; mousePuzzle.reset(); mousePuzzle.introAge = 120;
            mousePuzzle.stock[0] = mousePuzzle.stock[1] = mousePuzzle.stock[2] = mousePuzzle.stock[3] = 4;
            const float mx = dcBattleField.x(4.0f) + dcBattleField.cell * 0.5f;
            const float my = dcBattleField.y(4.0f) + dcBattleField.cell * 0.5f;
            auto mouseButton = [&](Uint32 type, int x, int y) {
                SDL_Event event{}; event.type = type; event.button.button = SDL_BUTTON_LEFT; event.button.x = x; event.button.y = y;
                mousePuzzle.event(app, event);
            };
            auto drag = [&](int dx) { mouseButton(SDL_MOUSEBUTTONDOWN, (int)mx, (int)my); mouseButton(SDL_MOUSEBUTTONUP, (int)mx + dx, (int)my); };
            auto liveArrow = [&]() -> const Arrow* { for (const auto& arrow : mousePuzzle.sim.arrows) if (arrow.live && arrow.x == 4 && arrow.y == 4) return &arrow; return nullptr; };
            drag(10);
            check(liveArrow() && liveArrow()->dir == 3, "Dreamcast mouse drag places a right-pointing arrow on its origin cell");
            mouseButton(SDL_MOUSEBUTTONDOWN, (int)mx, (int)my); mouseButton(SDL_MOUSEBUTTONUP, (int)mx, (int)my);
            check(!liveArrow(), "Dreamcast mouse tap removes an arrow from its cell");
            drag(10); drag(10);
            check(!liveArrow(), "repeating a drag in the same direction deletes instead of replacing the arrow");
            drag(10); drag(-10);
            check(liveArrow() && liveArrow()->dir == 1, "dragging a different direction replaces the existing arrow");
            mousePuzzle.stock[3] = 0;
            mousePuzzle.sim.coll[0][kCols - 1] = kGenerator;   // isolate the source collision query's 0xF00 generator bit (0x200)
            const bool blockedPlaced = mousePuzzle.putAtDreamcast(app, kCols - 1, 0, 3);
            const bool freeCellPlaced = mousePuzzle.putAtDreamcast(app, 4, 3, 3);
            check(!blockedPlaced && !freeCellPlaced, "Dreamcast blocked and no-stock cells reject the arrow");
            mousePuzzle.reset(); mousePuzzle.introAge = 120;
            mousePuzzle.stock[0] = 12; mousePuzzle.stock[3] = 4;
            bool filledToCap = true;
            for (int i = 0; i < 12; ++i) filledToCap = mousePuzzle.putAtDreamcast(app, i, 2, 0) && filledToCap;
            check(filledToCap && mousePuzzle.arrowCount() == 12, "Dreamcast places twelve arrows before reaching the cap");
            const bool capPlaced = mousePuzzle.putAtDreamcast(app, 11, 3, 3);
            check(!capPlaced && mousePuzzle.arrowCount() == 12, "Dreamcast refuses a thirteenth arrow");
            const bool replacedAtCap = mousePuzzle.putAtDreamcast(app, 0, 2, 3);
            const Arrow* capReplacement = nullptr;
            for (const auto& arrow : mousePuzzle.sim.arrows)
                if (arrow.live && arrow.x == 0 && arrow.y == 2) capReplacement = &arrow;
            check(replacedAtCap && capReplacement && capReplacement->dir == 3 &&
                  mousePuzzle.arrowCount() == 12 && mousePuzzle.used(0) == 11 && mousePuzzle.used(3) == 1,
                  "Dreamcast can change an arrow direction while at the 12-arrow cap");
            const std::array<int, 24> expectedCues{1, 3, 1, 3, 1, 3, 1, 0, 19,
                1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 19, 3, 1};
            bool cuesMatch = app.voices.size() == expectedCues.size();
            if (cuesMatch) for (size_t i = 0; i < expectedCues.size(); ++i)
                cuesMatch = cuesMatch && app.voices[i].d == &app.sfx[expectedCues[i]];
            check(cuesMatch, "Dreamcast arrow actions request cues 1/3; blocked cue 0 precedes valid-cell no-stock cue 19");
            mousePuzzle.reset(); mousePuzzle.introAge = 120; mousePuzzle.stock[3] = 1;
            bool compacted = true;
            for (int i = 0; i < 100; ++i) {
                compacted = mousePuzzle.putAtDreamcast(app, 3, 3, 3) && compacted;
                compacted = mousePuzzle.putAtDreamcast(app, 3, 3, -1) && compacted;
                compacted = compacted && mousePuzzle.sim.arrows.size() <= 12;
            }
            check(compacted && mousePuzzle.sim.arrows.empty(), "Dreamcast Puzzle arrow deletion compacts records across repeated place/delete cycles");
            app.voices.clear();
            {   // Exercise the actual Dreamcast Cancel event routes, not only the shared undo helper.
                PuzzleMode cancel;
                check(cancel.load(app.root, 0), "Dreamcast Cancel event Puzzle load");
                cancel.stages.list[0].st = mouseStage; cancel.reset(); cancel.introAge = 120;
                cancel.stock[0] = cancel.stock[1] = cancel.stock[2] = cancel.stock[3] = 4;
                auto placeTwo = [&]() {
                    cancel.reset(); cancel.introAge = 120;
                    cancel.stock[0] = cancel.stock[1] = cancel.stock[2] = cancel.stock[3] = 4;
                    return cancel.putAtDreamcast(app, 2, 3, 0) && cancel.putAtDreamcast(app, 4, 5, 1);
                };
                auto live = [&](int x, int y) {
                    for (const auto& arrow : cancel.sim.arrows)
                        if (arrow.live && arrow.x == x && arrow.y == y) return true;
                    return false;
                };
                auto checkCancel = [&](SDL_Event event, const char* label) {
                    app.voices.clear();
                    const bool placed = placeTwo(); app.voices.clear();
                    cancel.event(app, event);
                    const bool cue = app.voices.size() == 1 && app.voices[0].d == &app.sfx[3];
                    check(placed && live(2, 3) && !live(4, 5) && cue, label);
                };
                SDL_Event cancelKey{}; cancelKey.type = SDL_KEYDOWN;
                cancelKey.key.keysym.sym = SDLK_q;
                checkCancel(cancelKey, "Q invokes Dreamcast Cancel through Puzzle event dispatch");
                cancelKey.key.keysym.sym = SDLK_BACKSPACE;
                checkCancel(cancelKey, "Backspace invokes Dreamcast Cancel through Puzzle event dispatch");
                SDL_Event shoulder{}; shoulder.type = SDL_CONTROLLERBUTTONDOWN;
                shoulder.cbutton.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(cancel.pad));
                shoulder.cbutton.button = SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
                checkCancel(shoulder, "left shoulder invokes Dreamcast Cancel through Puzzle event dispatch");
                SDL_Event trigger{}; trigger.type = SDL_CONTROLLERAXISMOTION;
                trigger.caxis.which = shoulder.cbutton.which;
                trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERLEFT; trigger.caxis.value = 20000;
                app.voices.clear(); const bool placed = placeTwo(); app.voices.clear();
                cancel.event(app, trigger); cancel.event(app, trigger);  // held trigger must not pop twice
                bool onlyNewestPopped = placed && live(2, 3) && !live(4, 5) && app.voices.size() == 1 && app.voices[0].d == &app.sfx[3];
                trigger.caxis.value = 0; cancel.event(app, trigger);
                trigger.caxis.value = 20000; cancel.event(app, trigger);
                check(onlyNewestPopped && !live(2, 3) && app.voices.size() == 2 && app.voices[1].d == &app.sfx[3],
                      "L trigger Cancel is rising-edge gated and can pop the next arrow after release");
                trigger.caxis.value = 0; cancel.event(app, trigger);
                const bool reloaded = placeTwo(); app.voices.clear();
                trigger.caxis.value = 20000; cancel.event(app, trigger);  // latch L as held on the old controller
                SDL_Event removed{}; removed.type = SDL_CONTROLLERDEVICEREMOVED;
                removed.cdevice.which = trigger.caxis.which;
                cancel.event(app, removed);
                SDL_Event added{}; added.type = SDL_CONTROLLERDEVICEADDED;
                added.cdevice.which = device;
                cancel.event(app, added);
                trigger.caxis.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(cancel.pad));
                cancel.event(app, trigger);  // a held button on the replacement device is a fresh edge
                check(reloaded && !live(2, 3) && !live(4, 5) && app.voices.size() == 2 &&
                      app.voices[0].d == &app.sfx[3] && app.voices[1].d == &app.sfx[3],
                      "controller removal clears L-trigger latch for the replacement pad");
                {
                    const auto oldRunCue = app.sfx[2], oldDashCue = app.sfx[12];
                    app.sfx[2] = {202, 202}; app.sfx[12] = {1212, 1212}; app.voices.clear();
                    cancel.reset(); cancel.introAge = 120;
                    SDL_Event right{}; right.type = SDL_CONTROLLERAXISMOTION;
                    right.caxis.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(cancel.pad));
                    right.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERRIGHT; right.caxis.value = 20000;
                    cancel.event(app, right);
                    right.caxis.value = 24000; cancel.event(app, right);
                    check(cancel.running && !cancel.dash && app.voices.size() == 1 &&
                          app.voices[0].d == &app.sfx[2],
                          "one held Dreamcast R trigger starts Puzzle once without engaging Dash");
                    right.caxis.value = 0; cancel.event(app, right);
                    right.caxis.value = 20000; cancel.event(app, right);
                    right.caxis.value = 24000; cancel.event(app, right);
                    check(cancel.dash && app.voices.size() == 2 && app.voices[1].d == &app.sfx[12],
                          "a fresh Dreamcast R-trigger press engages Dash once");
                    SDL_Event removeRight{}; removeRight.type = SDL_CONTROLLERDEVICEREMOVED;
                    removeRight.cdevice.which = right.caxis.which; cancel.event(app, removeRight);
                    SDL_Event addRight{}; addRight.type = SDL_CONTROLLERDEVICEADDED;
                    addRight.cdevice.which = device; cancel.event(app, addRight);
                    cancel.reset(); cancel.introAge = 120; app.voices.clear();
                    right.caxis.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(cancel.pad));
                    right.caxis.value = 20000; cancel.event(app, right);
                    check(cancel.running && !cancel.dash && app.voices.size() == 1 &&
                          app.voices[0].d == &app.sfx[2],
                          "controller removal clears the R-trigger latch for the replacement pad");
                    app.voices.clear(); app.sfx[2] = oldRunCue; app.sfx[12] = oldDashCue;
                }
                cancel.reset(); cancel.introAge = 120; cancel.stock[3] = 1;
                const int focusMouseX = (int)(dcBattleField.x(4.0f) + dcBattleField.cell * 0.5f);
                const int focusMouseY = (int)(dcBattleField.y(4.0f) + dcBattleField.cell * 0.5f);
                SDL_Event focusDown{}; focusDown.type = SDL_MOUSEBUTTONDOWN; focusDown.button.button = SDL_BUTTON_LEFT;
                focusDown.button.x = focusMouseX; focusDown.button.y = focusMouseY; cancel.event(app, focusDown);
                const bool dragStarted = cancel.drag.on;
                SDL_Event focusLost{}; focusLost.type = SDL_WINDOWEVENT; focusLost.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
                cancel.event(app, focusLost);
                SDL_Event focusRelease = focusDown; focusRelease.type = SDL_MOUSEBUTTONUP; focusRelease.button.x += 10;
                cancel.event(app, focusRelease);
                const bool staleReleaseIgnored = !cancel.drag.on &&
                    std::none_of(cancel.sim.arrows.begin(), cancel.sim.arrows.end(), [](const Arrow& arrow) { return arrow.live && arrow.x == 4 && arrow.y == 4; });
                check(dragStarted && staleReleaseIgnored,
                      "window focus loss cancels a Puzzle mouse drag and ignores the stale release");
                {
                    PuzzleMode arbitration;
                    check(arbitration.load(app.root, 0), "Puzzle mouse/keyboard handoff load");
                    arbitration.introAge = 120; arbitration.mouseCursor = false;
                    SDL_Event heldRight{}; heldRight.type = SDL_KEYDOWN; heldRight.key.keysym.sym = SDLK_RIGHT;
                    arbitration.event(app, heldRight);
                    for (int i = 0; i < 3; ++i) arbitration.tick(app);
                    SDL_Event mouseMove{}; mouseMove.type = SDL_MOUSEMOTION;
                    mouseMove.motion.x = (int)dcBattleField.x(2.5f);
                    mouseMove.motion.y = (int)dcBattleField.y(2.5f);
                    arbitration.event(app, mouseMove);
                    const float handoffX = arbitration.padAim.x, handoffY = arbitration.padAim.y;
                    for (int i = 0; i < 30; ++i) arbitration.tick(app);
                    check(arbitration.kb.held == 0 && arbitration.padAim.targetX == -1 && arbitration.padAim.targetY == -1 &&
                          arbitration.padAim.x == handoffX && arbitration.padAim.y == handoffY && arbitration.mouseCursor,
                          "mouse steering cancels held keyboard cursor motion until keyboard input resumes");
                    const bool oldCursorLook = app.dcLook;
                    app.dcLook = true;
                    PuzzleMode keyRelease;
                    check(keyRelease.load(app.root, 0), "keyboard release Puzzle load");
                    keyRelease.introAge = 120;
                    SDL_Event cursorRight{}; cursorRight.type = SDL_KEYDOWN; cursorRight.key.keysym.sym = SDLK_RIGHT;
                    keyRelease.event(app, cursorRight); keyRelease.tick(app);
                    SDL_Event cursorRightUp{}; cursorRightUp.type = SDL_KEYUP; cursorRightUp.key.keysym.sym = SDLK_RIGHT;
                    keyRelease.event(app, cursorRightUp);
                    for (int i = 0; i < 20; ++i) keyRelease.tick(app);
                    const float stoppedX = keyRelease.padAim.x;
                    for (int i = 0; i < 20; ++i) keyRelease.tick(app);
                    check(keyRelease.kb.held == 0 && keyRelease.padAim.cellX() == 7 && keyRelease.padAim.targetX == -1 &&
                          keyRelease.padAim.x == stoppedX,
                          "keyboard key-up completes one cursor cell step without repeating into the next cell");
                    app.dcLook = oldCursorLook;
                }
                cancel.reset(); cancel.introAge = 120; app.voices.clear();
                const auto oldGoCue = app.sfx[2]; app.sfx[2] = {202, 202};
                SDL_Event goKey{}; goKey.type = SDL_KEYDOWN; goKey.key.keysym.sym = SDLK_SPACE;
                cancel.event(app, goKey);
                check(cancel.state == 1 && cancel.running && !cancel.dash && app.voices.size() == 1 &&
                      app.voices[0].d == &app.sfx[2], "Dreamcast keyboard Go starts the run and requests cue 2");
                goKey.key.repeat = 1; cancel.event(app, goKey);
                check(cancel.state == 1 && !cancel.dash && app.voices.size() == 1,
                      "repeated Dreamcast Go key neither dashes nor retriggers cue 2");
                app.voices.clear(); app.sfx[2] = oldGoCue;
                {
                    const bool oldLook = app.dcLook;
                    SDL_Texture* oldResult = app.dcPuzzleResult.tex;
                    app.dcLook = true; app.dcPuzzleResult.tex = nullptr;
                    PuzzleMode introGate; check(introGate.load(app.root, 0), "Puzzle intro gate load without result art");
                    introGate.introAge = 100;
                    const bool gatedWithoutArt = introGate.dcIntroTimerActive() && !introGate.dcIntroActive() && introGate.goBlocked();
                    // The intro uses result frames 14..19. Newer atlases append Excellent!! at 20.
                    auto resultSheet = std::move(app.dcPuzzleResult);
                    auto introSheet = std::move(app.dcPuzzleIntro);
                    app.dcPuzzleResult.tex = app.dcPuzzleIntro.tex = reinterpret_cast<SDL_Texture*>(uintptr_t{1});
                    app.dcPuzzleIntro.fr.resize(11);
                    for (size_t count : {19u, 20u, 21u}) {
                        app.dcPuzzleResult.fr.resize(count);
                        check(introGate.dcIntroActive() == (count >= 20), "Dreamcast intro accepts both complete result atlases");
                    }
                    app.dcPuzzleResult = std::move(resultSheet);
                    app.dcPuzzleResult.tex = nullptr;
                    app.dcPuzzleIntro = std::move(introSheet);
                    introGate.stock[3] = 1;
                    const bool placementBlocked = !introGate.putAtDreamcast(app, 4, 4, 3);
                    SDL_Event goDuringIntro{}; goDuringIntro.type = SDL_KEYDOWN; goDuringIntro.key.keysym.sym = SDLK_SPACE;
                    introGate.event(app, goDuringIntro);
                    bool goBlocked = introGate.state == 0 && !introGate.running && app.voices.empty();
                    SDL_Event goPad{}; goPad.type = SDL_CONTROLLERBUTTONDOWN;
                    goPad.cbutton.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(introGate.pad));
                    goPad.cbutton.button = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
                    introGate.event(app, goPad);
                    goBlocked = goBlocked && introGate.state == 0 && !introGate.running && app.voices.empty();
                    SDL_Event goTrigger{}; goTrigger.type = SDL_CONTROLLERAXISMOTION;
                    goTrigger.caxis.which = goPad.cbutton.which; goTrigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERRIGHT; goTrigger.caxis.value = 20000;
                    introGate.event(app, goTrigger);
                    goBlocked = goBlocked && introGate.state == 0 && !introGate.running && app.voices.empty();
                    SDL_Event goClick{}; goClick.type = SDL_MOUSEBUTTONDOWN; goClick.button.button = SDL_BUTTON_LEFT;
                    goClick.button.x = (int)(PuzzleMode::dcStartRect.x + PuzzleMode::dcStartRect.w / 2.0f);
                    goClick.button.y = (int)(PuzzleMode::dcStartRect.y + PuzzleMode::dcStartRect.h / 2.0f);
                    introGate.event(app, goClick);
                    goBlocked = goBlocked && introGate.state == 0 && !introGate.running && app.voices.empty();
                    app.dcPuzzleResult.tex = oldResult;
                    check(gatedWithoutArt && placementBlocked && goBlocked,
                          "Dreamcast Puzzle intro blocks Go and cue 2 across keyboard, pad, trigger and mouse without presentation art");
                    const std::vector<int16_t> oldPauseCue = app.sfx[4];
                    const std::vector<int16_t> oldCancelCue = app.sfx[3];
                    app.sfx[4] = {404, 404}; app.sfx[3] = {303, 303}; app.voices.clear();
                    introGate.introAge = 4;
                    const bool skipTooEarly = !introGate.skipDcIntro() && introGate.introAge == 4;
                    SDL_Event skipIntro{}; skipIntro.type = SDL_CONTROLLERBUTTONDOWN;
                    skipIntro.cbutton.which = goPad.cbutton.which; skipIntro.cbutton.button = SDL_CONTROLLER_BUTTON_A;
                    introGate.introAge = 5; introGate.mouseCursor = true; introGate.event(app, skipIntro);
                    const bool skipAtFive = introGate.introAge == 120 && introGate.state == 0 && introGate.arrowCount() == 0 && !introGate.mouseCursor && app.voices.empty();
                    introGate.introAge = 119;
                    const bool skipAt119 = introGate.skipDcIntro() && introGate.introAge == 120;
                    introGate.introAge = 120;
                    const bool noSkipAfterEnd = !introGate.skipDcIntro() && introGate.introAge == 120;
                    introGate.introAge = 5; introGate.paused = false; introGate.state = 0;
                    skipIntro.cbutton.button = SDL_CONTROLLER_BUTTON_START; introGate.event(app, skipIntro);
                    const bool startSkipsAndPauses = introGate.introAge == 120 && introGate.paused && introGate.state == 0 &&
                        introGate.arrowCount() == 0 && !introGate.mouseCursor && app.voices.size() == 1 && app.voices[0].d == &app.sfx[4];
                    check(skipTooEarly && skipAtFive && skipAt119 && noSkipAfterEnd && startSkipsAndPauses,
                          "Dreamcast A skips Puzzle intro; Start skips and then pauses, only from passes 5 through 119");
                    introGate.introAge = 120; introGate.paused = false; introGate.pauseState.resume(); introGate.stock[3] = 1;
                    const bool arrowSeeded = introGate.putAtDreamcast(app, 4, 4, 3);
                    app.voices.clear();
                    introGate.introAge = 100;
                    const bool cancelBlocked = !introGate.undoLastArrow(app) && introGate.arrowCount() == 1 && app.voices.empty();
                    introGate.introAge = 120;
                    const bool cancelWorks = introGate.undoLastArrow(app) && introGate.arrowCount() == 0 &&
                        app.voices.size() == 1 && app.voices[0].d == &app.sfx[3];
                    check(arrowSeeded && cancelBlocked && cancelWorks,
                          "Dreamcast Puzzle intro blocks Cancel edits until the 120-pass input gate ends");
                    app.sfx[4] = oldPauseCue; app.sfx[3] = oldCancelCue; app.dcLook = oldLook;
                }
                cancel.reset(); cancel.introAge = 120; cancel.stock[3] = 1;
                check(cancel.putAtDreamcast(app, 4, 4, 3), "Puzzle arrow seeded before pause mouse freeze check");
                const int pauseMouseX = (int)(dcBattleField.x(4.0f) + dcBattleField.cell * 0.5f);
                const int pauseMouseY = (int)(dcBattleField.y(4.0f) + dcBattleField.cell * 0.5f);
                SDL_Event mouseDown{}; mouseDown.type = SDL_MOUSEBUTTONDOWN; mouseDown.button.button = SDL_BUTTON_LEFT;
                mouseDown.button.x = pauseMouseX; mouseDown.button.y = pauseMouseY; cancel.event(app, mouseDown);
                SDL_Event pauseKey{}; pauseKey.type = SDL_KEYDOWN; pauseKey.key.keysym.sym = SDLK_p;
                cancel.event(app, pauseKey);
                SDL_Event staleMouseUp{}; staleMouseUp.type = SDL_MOUSEBUTTONUP; staleMouseUp.button.button = SDL_BUTTON_LEFT;
                staleMouseUp.button.x = pauseMouseX - 10; staleMouseUp.button.y = pauseMouseY; cancel.event(app, staleMouseUp);
                SDL_Event pausedMouseDown = mouseDown; pausedMouseDown.button.x = pauseMouseX + (int)dcBattleField.cell; cancel.event(app, pausedMouseDown);
                SDL_Event pausedMouseUp = pausedMouseDown; pausedMouseUp.type = SDL_MOUSEBUTTONUP; pausedMouseUp.button.x += 10; cancel.event(app, pausedMouseUp);
                auto seededArrow = std::find_if(cancel.sim.arrows.begin(), cancel.sim.arrows.end(), [](const Arrow& arrow) { return arrow.live && arrow.x == 4 && arrow.y == 4; });
                const bool mouseFrozen = seededArrow != cancel.sim.arrows.end() && seededArrow->dir == 3 &&
                    std::none_of(cancel.sim.arrows.begin(), cancel.sim.arrows.end(), [](const Arrow& arrow) { return arrow.live && arrow.x == 5 && arrow.y == 4; });
                check(mouseFrozen && !cancel.drag.on, "Dreamcast pause cancels an active mouse drag and ignores paused mouse edits");
                SDL_Event resumeClick{}; resumeClick.type = SDL_MOUSEBUTTONDOWN; resumeClick.button.button = SDL_BUTTON_LEFT;
                resumeClick.button.x = 300; resumeClick.button.y = 350;
                cancel.event(app, resumeClick);
                check(!cancel.paused, "Dreamcast pause Resume remains clickable while board mouse input is frozen");
                cancel.reset(); SDL_Event pauseAgain = pauseKey; pauseAgain.key.repeat = 0; cancel.event(app, pauseAgain);
                SDL_Event quitClick = resumeClick; quitClick.button.x = 740;
                cancel.event(app, quitClick);
                check(!cancel.paused && cancel.back, "Dreamcast pause Quit remains clickable while board mouse input is frozen");
                cancel.back = false; cancel.reset(); cancel.introAge = 120; cancel.stock[3] = 1;
                check(cancel.putAtDreamcast(app, 4, 4, 3), "Puzzle arrow reseeded after pause-menu click checks");
                cancel.event(app, pauseKey);
                pausedMouseDown = mouseDown; pausedMouseDown.button.x = pauseMouseX + (int)dcBattleField.cell; cancel.event(app, pausedMouseDown);
                pausedMouseUp = pausedMouseDown; pausedMouseUp.type = SDL_MOUSEBUTTONUP; pausedMouseUp.button.x += 10; cancel.event(app, pausedMouseUp);
                seededArrow = std::find_if(cancel.sim.arrows.begin(), cancel.sim.arrows.end(), [](const Arrow& arrow) { return arrow.live && arrow.x == 4 && arrow.y == 4; });
                check(seededArrow != cancel.sim.arrows.end() && seededArrow->dir == 3 && !cancel.drag.on,
                      "clicking the paused board still cannot edit arrows");
                cancel.reset(); cancel.introAge = 120; cancel.mouseCursor = false;
                cancel.padAim.x = cancel.padAim.previousX = 97.5f; cancel.padAim.targetX = 7;
                cancel.padAim.targetY = -1; cancel.kb.held = 0x80;
                cancel.openPause(app);
                SDL_Event pausedMotion{}; pausedMotion.type = SDL_MOUSEMOTION; pausedMotion.motion.x = pauseMouseX;
                pausedMotion.motion.y = pauseMouseY; cancel.event(app, pausedMotion);
                const bool cursorFrozen = cancel.padAim.x == 97.5f && cancel.padAim.targetX == 7 && cancel.kb.held == 0x80;
                cancel.tick(app);
                SDL_Event resumeCursor{}; resumeCursor.type = SDL_KEYDOWN; resumeCursor.key.keysym.sym = SDLK_RETURN;
                cancel.event(app, resumeCursor); cancel.tick(app);
                check(cursorFrozen && !cancel.paused && cancel.padAim.x > 97.5f && cancel.padAim.targetX == 7,
                      "Dreamcast pause mouse movement preserves the frozen cursor task until resume");
                cancel.reset(); cancel.introAge = 120; cancel.event(app, pauseKey);
                SDL_Event repeatedPause = pauseKey; repeatedPause.key.repeat = 1;
                cancel.event(app, repeatedPause);
                check(cancel.paused && !cancel.dcPauseOverlayVisible(), "repeated Dreamcast Start key does not resume pause");
                cancel.pauseQuit = false;
                SDL_Event repeatedLeft{}; repeatedLeft.type = SDL_KEYDOWN; repeatedLeft.key.keysym.sym = SDLK_LEFT; repeatedLeft.key.repeat = 1;
                cancel.event(app, repeatedLeft);
                SDL_Event repeatedAccept = repeatedLeft; repeatedAccept.key.keysym.sym = SDLK_RETURN;
                cancel.event(app, repeatedAccept);
                check(cancel.paused && !cancel.pauseQuit, "repeated Dreamcast pause navigation/accept leaves the menu unchanged");
                bool hidden = !cancel.dcPauseOverlayVisible();
                for (int pass = 0; pass < 3; ++pass) { cancel.tick(app); hidden = hidden && !cancel.dcPauseOverlayVisible(); }
                cancel.tick(app);
                check(hidden && cancel.dcPauseOverlayVisible(), "Dreamcast pause overlay appears on fourth pass");
                SDL_Event resume{}; resume.type = SDL_KEYDOWN; resume.key.keysym.sym = SDLK_RETURN;
                cancel.event(app, resume);
                pauseKey.key.keysym.sym = SDLK_p; cancel.event(app, pauseKey);
                hidden = !cancel.dcPauseOverlayVisible();
                for (int pass = 0; pass < 3; ++pass) { cancel.tick(app); hidden = hidden && !cancel.dcPauseOverlayVisible(); }
                cancel.tick(app);
                check(hidden && cancel.dcPauseOverlayVisible(), "rapid re-pause resets the overlay delay to four passes");
                resume.key.keysym.sym = SDLK_RETURN; cancel.event(app, resume);
                SDL_Event start{}; start.type = SDL_CONTROLLERBUTTONDOWN;
                start.cbutton.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(cancel.pad));
                start.cbutton.button = SDL_CONTROLLER_BUTTON_START; cancel.event(app, start);
                check(cancel.paused && !cancel.dcPauseOverlayVisible(), "controller Start enters Puzzle pause");
                hidden = true;
                for (int pass = 0; pass < 3; ++pass) { cancel.tick(app); hidden = hidden && !cancel.dcPauseOverlayVisible(); }
                check(hidden, "controller Start keeps pause overlay hidden for three passes");
                cancel.tick(app);
                check(cancel.dcPauseOverlayVisible(), "controller Start shows pause overlay on pass four");
            }
            app.voices.clear(); SDL_CloseAudioDevice(app.adev); app.adev = 0;
            app.sfx[0] = std::move(oldClips[0]); app.sfx[1] = std::move(oldClips[1]); app.sfx[3] = std::move(oldClips[2]); app.sfx[19] = std::move(oldClips[3]);
            app.sfx.resize(oldSfxSize);
            app.dcLook = oldLook; app.dcPuzzleStart.tex = oldStart; app.dcPuzzleCancel.tex = oldCancel;
        }
        check(puzzle.load(app.root, 0), "Puzzle load");
        check(puzzle.pad != nullptr, "Puzzle adopts an already-connected controller");
        {
            PuzzleMode cursorClock; check(cursorClock.load(app.root, 0), "Puzzle cursor task clock load");
            cursorClock.tick(app);
            check(cursorClock.cursorTaskPasses == 1, "Puzzle cursor task advances once on a normal task-server pass");
            cursorClock.running = true; cursorClock.dash = true; cursorClock.tick(app);
            check(cursorClock.cursorTaskPasses == 3 && dcBattleCursorAngle(0, cursorClock.cursorTaskPasses) == 0x3000,
                  "Puzzle cursor pulse follows both task-server passes during Dash");
            cursorClock.paused = true; cursorClock.pauseState.freeze = true;
            cursorClock.tick(app);
            check(cursorClock.cursorTaskPasses == 3, "Puzzle cursor task phase freezes with the paused task server");
            cursorClock.paused = false; cursorClock.pauseState.resume();
            cursorClock.state = 3; cursorClock.running = false; cursorClock.dash = true;
            const int failureSky = cursorClock.skyPasses, failureSim = cursorClock.sim.now;
            cursorClock.tick(app);
            check(cursorClock.cursorTaskPasses == 5 && cursorClock.skyPasses == failureSky + 2 &&
                  cursorClock.sim.now == failureSim + 2,
                  "Puzzle Dash flag keeps both task passes through the failure hold after running becomes false");
            cursorClock.reset();
            check(cursorClock.cursorTaskPasses == 0, "Puzzle stage recreation resets its cursor task phase");
        }
        {   // FUN_8c0113f0 is created during Dreamcast Puzzle setup and advances the cat's 24-frame morph every task pass; clear/result holds keep it running.
            const bool oldLook = app.dcLook;
            const auto oldAngs = app.angs; const auto oldFallPose = app.fallPose;
            const auto oldCphase = app.cphase; const auto oldCphasePrev = app.cphasePrev;
            const uint32_t oldCphaseSampleTime = app.cphaseSampleTime;
            const uint32_t oldGlobalTime = app.globalTime;
            app.dcLook = true;
            const float step = app.useModels3d() ? 0.25f : 0.45f;
            PuzzleMode placingCat; placingCat.stages = puzzle.stages;
            Entity idleCat; idleCat.mouse = false; placingCat.sim.ents.push_back(idleCat);
            app.cphase.clear(); app.cphasePrev.clear(); app.cphaseSampleTime = UINT32_MAX;
            placingCat.tick(app);
            check(std::fabs(app.cphase[0] - step) < 1e-6f,
                  "Dreamcast Puzzle cat morph starts on the first placing task pass from CatControl's zero phase");
            PuzzleMode resultHold; resultHold.stages = puzzle.stages; resultHold.state = 2;
            resultHold.launchSoundStarted = true; resultHold.sim.ents.clear();
            Entity cat; cat.mouse = false; resultHold.sim.ents.push_back(cat);
            app.cphase = {2.0f}; app.cphasePrev = {2.0f}; app.cphaseSampleTime = app.globalTime;
            resultHold.tick(app);
            check(std::fabs(app.cphase[0] - (2.0f + step)) < 1e-6f,
                  "Puzzle clear hold advances the cat morph once per task pass");
            resultHold.dash = true;
            resultHold.tick(app);
            check(std::fabs(app.cphase[0] - (2.0f + 3.0f * step)) < 1e-6f,
                  "Puzzle clear hold advances the cat morph on both Dash task passes");
            Sim rocketEntry;
            Entity enteringCat; enteringCat.mouse = false; enteringCat.rocketIn = true;
            rocketEntry.ents.push_back(enteringCat);
            app.cphase = {7.5f}; app.cphasePrev = {7.5f}; app.cphaseSampleTime = app.globalTime;
            app.stepCatWalk(rocketEntry);
            if (app.useModels3d()) check(app.cphase[0] == 7.5f && app.drawnCatPhase(0, 0.75f) == 7.5f,
                  "Dreamcast cat holds its walk morph after switching to rocket-entry callbacks");
            app.globalTime = 101; app.cphase = {23.75f}; app.cphasePrev = {23.5f}; app.cphaseSampleTime = 100;
            Sim wrapping; Entity walkingCat; walkingCat.mouse = false; wrapping.ents.push_back(walkingCat);
            app.stepCatWalk(wrapping);
            if (app.useModels3d()) check(app.cphase[0] == 0.0f && app.cphasePrev[0] == 23.75f &&
                  std::fabs(app.drawnCatPhase(0, 0.5f) - 23.875f) < 1e-6f,
                  "Dreamcast cat advances through 23.75 to the source 24-frame wrap and interpolates across it");
            Sim unregisteredRespawn;
            Entity respawnedCat; respawnedCat.mouse = false; respawnedCat.catWalkScale = 0.1f;
            unregisteredRespawn.ents.push_back(respawnedCat);
            app.cphase = {7.5f}; app.cphasePrev = {7.5f}; app.cphaseSampleTime = app.globalTime;
            app.stepCatWalk(unregisteredRespawn);
            if (app.useModels3d()) check(std::fabs(app.cphase[0] - 7.75f) < 1e-6f,
                  "Dreamcast cat morph advances when respawned but not yet movement-registered");
            App mobileAnim; mobileAnim.settings.models3d = false;
            Sim mobileEntry;
            Entity mobileCat; mobileCat.mouse = false; mobileCat.rocketIn = true;
            mobileEntry.ents.push_back(mobileCat);
            mobileAnim.cphase = {7.5f}; mobileAnim.cphasePrev = {7.5f};
            mobileAnim.stepCatWalk(mobileEntry);
            check(std::fabs(mobileAnim.cphase[0] - 7.95f) < 1e-5f,
                  "mobile cat phase keeps advancing during rocket shrink");
            Sim mobileUnregistered;
            Entity mobileRespawn; mobileRespawn.mouse = false; mobileRespawn.catWalkScale = 0.1f;
            mobileUnregistered.ents.push_back(mobileRespawn);
            mobileAnim.cphase = {7.5f}; mobileAnim.cphasePrev = {7.5f};
            mobileAnim.stepCatWalk(mobileUnregistered);
            check(mobileAnim.cphase[0] == 7.5f,
                  "mobile cat retains its registration hold after respawn");
            app.angs = oldAngs; app.fallPose = oldFallPose;
            app.cphase = oldCphase; app.cphasePrev = oldCphasePrev;
            app.cphaseSampleTime = oldCphaseSampleTime; app.globalTime = oldGlobalTime; app.dcLook = oldLook;
        }
        {   // Dreamcast task angle is smoothed toward the current heading; check its source-derived per-pass update, not an unsupported absolute offset from a heading that may have just changed.
            ChallengeMode play; check(play.load(app.root, 0), "Challenge turn-step test load");
            int worstStep = -1; long checked = 0; bool stepsMatch = true;
            long overQuarter = 0, unsettled = 0, quarterTurns = 0, aboutFaces = 0;   // what a player sees: a quarter turn never draws more than 90 degrees off, and every turn finishes
            for (int stage = 0; stage < 25; ++stage) {
                play.begin(stage); play.skipIntro(app);
                std::vector<int> lastHeading, turnLeft, turnKind;   // turnLeft: angle still allowed for the current turn, reduced by each pass's own step (a slowed mouse turns slower)
                for (int tick = 0; tick < 700; ++tick) {
                    const Sim& beforeSim = play.simRef();
                    const int beforeNow = beforeSim.now;
                    const int beforePhase = play.phase();
                    const std::vector<int> previousAngles = app.angs;
                    if (lastHeading.size() > beforeSim.ents.size()) lastHeading.clear();   // the board was rebuilt
                    turnLeft.resize(lastHeading.size()); turnKind.resize(lastHeading.size());
                    while (lastHeading.size() < beforeSim.ents.size()) { lastHeading.push_back(beforeSim.ents[lastHeading.size()].heading); turnLeft.push_back(0); turnKind.push_back(0); }   // before the tick: a mouse that starts against a wall turns on its first pass
                    play.tick(app);
                    const Sim& sm = play.simRef();
                    if (sm.now == beforeNow || beforePhase == ChallengeGame::Failure) { if (beforePhase == ChallengeGame::Failure) lastHeading.clear(); continue; }
                    while (lastHeading.size() < sm.ents.size()) { lastHeading.push_back(sm.ents[lastHeading.size()].heading); turnLeft.push_back(0); turnKind.push_back(0); }   // spawned during this pass
                    for (size_t i = 0; i < sm.ents.size() && i < app.angs.size() && i < previousAngles.size(); ++i) {
                        const Entity& e = sm.ents[i];
                        if (!e.mouse || !e.alive || e.rocketIn || e.fallingInHole() || e.done) continue;
                        const int expected = stepAngle(previousAngles[i], e.heading, sm.mouseSpeed);
                        const int step = diffAngle(previousAngles[i], app.angs[i]);
                        worstStep = std::max(worstStep, step - (int)(sm.mouseSpeed * 32768.0f / 12.0f)); ++checked;   // never more than one pass's step at the current speed (a speed-up event in the final battle doubles it)
                        if (app.angs[i] != expected) stepsMatch = false;
                        if (e.heading != lastHeading[i]) { turnKind[i] = (e.heading - lastHeading[i]) & 3; (turnKind[i] == 2 ? aboutFaces : quarterTurns)++; lastHeading[i] = e.heading; turnLeft[i] = 0x8000; }
                        turnLeft[i] -= (int)(sm.mouseSpeed * 32768.0f / 12.0f);
                        const int offset = diffAngle(app.angs[i], (e.heading << 14) & 0xffff);
                        if (offset > 0x4000 && turnKind[i] != 2) ++overQuarter;
                        if (offset && turnLeft[i] <= 0) ++unsettled;
                    }
                }
            }
            check(checked > 1000 && stepsMatch && worstStep <= 0, "Challenge mouse turn updates match the Dreamcast task step on all 25 stages");
            check(quarterTurns > 1000 && aboutFaces > 100 && overQuarter == 0 && unsettled == 0, "Challenge mice finish every turn and are drawn facing their heading");
            printf("Challenge turn step: %ld mouse-ticks checked, largest angular change %d of 65536\n", checked, worstStep);
        }
        {   // Puzzle pause holds the task-driven background until resume (source pause gate: `0x8c018546`).
            const bool oldLook = app.dcLook; const StarBackground oldStars = app.stars;
            app.dcLook = false;
            PuzzleMode pausedStars; check(pausedStars.load(app.root, 0), "Puzzle background-pause load");
            const float starX = app.stars.stars[0].x;
            const int twinkleAge = app.stars.twinkles[0].remaining;
            SDL_Event pauseStars{}; pauseStars.type = SDL_KEYDOWN; pauseStars.key.keysym.sym = SDLK_p;
            pausedStars.event(app, pauseStars); pausedStars.tick(app);
            const bool backgroundFrozen = pausedStars.paused && app.stars.stars[0].x == starX &&
                                          app.stars.twinkles[0].remaining == twinkleAge;
            pausedStars.event(app, pauseStars); pausedStars.tick(app);
            check(backgroundFrozen && !pausedStars.paused && app.stars.stars[0].x != starX,
                  "Puzzle pause freezes background animation and resumes it after unpause");
            app.dcLook = oldLook; app.stars = oldStars;
        }
        {   // Sky task 0x8c01f272 ages once per Puzzle pass, twice under Dash (0x8c02c376), and freezes with the task server while paused (0x8c018546).
            const StarBackground oldStars = app.stars;
            PuzzleMode skyPass; check(skyPass.load(app.root, 0), "Puzzle sky-pass load");
            const int initial = skyPass.skyPasses;
            skyPass.tick(app);
            const bool normalPass = skyPass.skyPasses == initial + 1;
            skyPass.running = true; skyPass.dash = true;
            skyPass.tick(app);
            const bool dashPasses = skyPass.skyPasses == initial + 3;
            skyPass.paused = true; skyPass.pauseState.freeze = true;
            skyPass.tick(app);
            check(normalPass && dashPasses && skyPass.skyPasses == initial + 3,
                  "Puzzle sky task advances once normally, twice under Dash, and freezes while paused");
            app.stars = oldStars;
        }
        {   // Dreamcast Puzzle pause overlay timing from Flycast (local/pause-entry-20261201): nothing is drawn on the first three passes after the press
            const bool oldLook = app.dcLook; SDL_Texture* oldStart = app.dcPuzzleStart.tex; SDL_Texture* oldCancel = app.dcPuzzleCancel.tex;
            app.dcLook = true; if (!app.dcPuzzleStart.tex) app.dcPuzzleStart.tex = reinterpret_cast<SDL_Texture*>(1); if (!app.dcPuzzleCancel.tex) app.dcPuzzleCancel.tex = reinterpret_cast<SDL_Texture*>(1);
            PuzzleMode pause; check(pause.load(app.root, 0), "pause timing Puzzle load");
            check(pause.dreamcastPuzzleControls(app), "Dreamcast Puzzle controls active for the pause timing test");
            {
                for (int i = 0; i < 40; ++i) pause.tick(app);
                SDL_Event press{}; press.type = SDL_KEYDOWN; press.key.keysym.sym = SDLK_p; pause.event(app, press);
                bool hidden = true;
                for (int pass = 1; pass <= 3; ++pass) { pause.tick(app); hidden = hidden && pause.paused && !pause.dcPauseOverlayVisible(); }
                pause.tick(app);
                check(hidden && pause.dcPauseOverlayVisible(), "Dreamcast pause overlay first shows on the fourth pass after the press (Flycast shot 8)");
                SDL_Event resume{}; resume.type = SDL_KEYDOWN; resume.key.keysym.sym = SDLK_RETURN; pause.event(app, resume); pause.tick(app);
                check(!pause.paused && !pause.dcPauseOverlayVisible(), "the pause overlay leaves on the next pass after Resume (Flycast shot 31)");
            }
            app.dcLook = oldLook; app.dcPuzzleStart.tex = oldStart; app.dcPuzzleCancel.tex = oldCancel;
        }
        {   // adaptive 3D raster scale: backs off on big outputs only while drawing runs over budget, and returns when there is room
            ModelPack big; big.lastOutputScale = 2.0f; double smoothed = 5.0;
            for (int i = 0; i < 80; ++i) adaptRasterScale(big, smoothed, 30.0, false);
            check(big.scaleCap >= 1.2f - 1e-4f && big.scaleCap <= 1.3f, "slow frames on a big output lower the raster scale to its 1.2 floor");
            for (int i = 0; i < 400; ++i) adaptRasterScale(big, smoothed, 4.0, false);
            check(big.scaleCap == 100.0f, "fast frames restore the full raster scale");
            ModelPack fits; fits.lastOutputScale = 1.2f; smoothed = 5.0;
            for (int i = 0; i < 80; ++i) adaptRasterScale(fits, smoothed, 30.0, false);
            check(fits.scaleCap == 100.0f, "an output that already renders at 1.2 or less is never capped");
            ModelPack pinned; pinned.lastOutputScale = 2.0f; pinned.scaleCap = 1.5f; smoothed = 5.0;
            for (int i = 0; i < 80; ++i) adaptRasterScale(pinned, smoothed, 30.0, true);
            check(pinned.scaleCap == 1.5f, "a pinned cap is left alone");
        }
        {   // frame pacing: one tick per frame on a jittery 60 Hz display, and exactly 60 ticks per second at every display rate
            const double step = 1.0 / 60.0;
            auto run = [&](double hz, double jitterMs, int frames, int& worst) {
                double acc = 0, debt = 0, usual = 0; int ticks = 0; worst = 0;
                for (int i = 0; i < frames; ++i) {
                    const double wobble = jitterMs / 1000.0 * ((i & 1) ? 1 : -1);
                    paceFrame(acc, debt, usual, 1.0 / hz + wobble, step, true);
                    int n = 0; while (acc >= step) { acc -= step; ++n; }
                    ticks += n; worst = std::max(worst, std::abs(n - 1));
                }
                return ticks;
            };
            int worst = 0;
            check(std::abs(run(60.0, 1.5, 3600, worst) - 3600) <= 1 && worst == 0, "a jittery 60 Hz display gets exactly one tick per frame");
            {   // a slow tablet (Fire HD 10): frames handed over after 10 to 26 ms, shown evenly at 60.08 Hz
                double acc = 0, debt = 0, usual = 0, late = 0; int ticks = 0, odd = 0; uint32_t r = 1;
                for (int i = 0; i < 7200; ++i) {
                    r = r * 1664525u + 1013904223u; const double next = (r >> 16) / 65536.0 * 0.0095;   // how late this frame is handed over
                    paceFrame(acc, debt, usual, 1.0 / 60.08 + next - late, step, true); late = next;
                    int n = 0; while (acc >= step) { acc -= step; ++n; }
                    ticks += n; if (i >= 60) odd += n != 1;
                }
                check(odd <= 14 && std::abs(ticks - 7200 * 60.0 / 60.08) <= 2.0, "a tablet's uneven frame times still give one tick per frame, at the right speed");
            }
            for (double hz : {30.0, 50.0, 57.0, 59.94, 65.0, 75.0, 90.0, 120.0, 144.0}) {
                const int frames = (int)(hz * 60);
                check(std::abs(run(hz, 0.5, frames, worst) - frames * 60.0 / hz) <= 2.0, "the game speed is 60 ticks per second at every display rate");
            }
        }
        {   // dome pulse (0x8c01cbc8 adds 0.2 per arrival, cap 1.5; 0x8c01c380 takes 0.05 per pass, floor 1): the same rise and fall on every arrival
            PuzzleMode pulse;
            check(pulse.load(app.root, 0), "dome pulse Puzzle load");
            Stage stage{};
            stage.tiles[4 * kCols + 1] = T_MouseS + 3;     // heading east
            stage.tiles[4 * kCols + 4] = T_Rocket;
            stage.tiles[0] = T_CatS; stage.tiles[kCols * kRows - 1] = T_CatS;
            pulse.stages.list[0].st = stage;
            pulse.reset();
            SDL_Event go{}; go.type = SDL_KEYDOWN; go.key.keysym.sym = SDLK_SPACE; pulse.event(app, go);
            float peak = 1.0f, previous = 1.0f; bool rose = false, fellBy005 = false;
            for (int i = 0; i < 400; ++i) {   // the clear state keeps decaying the pulse each pass
                pulse.tick(app);
                if (pulse.domePulse > previous + 0.14f) rose = true;   // +0.2 on the arrival pass, -0.05 in the same pass
                if (rose && pulse.domePulse < previous && std::fabs((previous - pulse.domePulse) - 0.05f) < 1e-4f) fellBy005 = true;
                peak = std::max(peak, pulse.domePulse); previous = pulse.domePulse;
            }
            check(rose && peak <= 1.5f + 1e-4f, "a mouse entering a rocket raises the dome pulse by 0.2 (cap 1.5)");
            check(fellBy005, "the dome pulse then decays by 0.05 per pass");
        }
        {   // keyboard-only play in the Dreamcast-style cursor model (user playtest 2026-12-01: arrow keys did nothing without the mouse)
            PuzzleMode keys;
            check(keys.load(app.root, 0), "keyboard Puzzle load");
            keys.mouseCursor = false; keys.aim.inside = false;
            const int startCell = keys.padAim.cellX();
            SDL_Event key{}; key.type = SDL_KEYDOWN; key.key.keysym.sym = SDLK_RIGHT; keys.event(app, key);
            for (int i = 0; i < 40; ++i) keys.tick(app);
            check(keys.padAim.cellX() > startCell, "held Right arrow moves the keyboard cursor");
            key.type = SDL_KEYUP; keys.event(app, key);
            for (int i = 0; i < 40; ++i) keys.tick(app);
            const int stopped = keys.padAim.cellX();
            for (int i = 0; i < 40; ++i) keys.tick(app);
            check(keys.padAim.cellX() == stopped, "released arrow stops the keyboard cursor");
            const size_t before = keys.sim.arrows.size();
            for (SDL_Keycode place : {SDLK_w, SDLK_a, SDLK_s, SDLK_d}) {
                SDL_Event wasd{}; wasd.type = SDL_KEYDOWN; wasd.key.keysym.sym = place; keys.event(app, wasd);
                if (keys.sim.arrows.size() > before) break;
            }
            bool onCursorCell = false;
            for (const auto& arrow : keys.sim.arrows) if (arrow.live && arrow.x == keys.padAim.cellX() && arrow.y == keys.padAim.cellY()) onCursorCell = true;
            check(onCursorCell, "WASD places an arrow on the keyboard cursor's cell without the mouse");
            {   // Dreamcast Cancel (0x8c02bce0 -> 0x8c010b38): pops only the newest placed arrow
                keys.reset(); keys.introAge = 120; keys.stock[0] = keys.stock[1] = 1;
                const bool a1 = keys.putAt(2, 3, 0), a2 = keys.putAt(4, 5, 1);
                auto live = [&](int x, int y) { for (const auto& ar : keys.sim.arrows) if (ar.live && ar.x == x && ar.y == y) return true; return false; };
                check(a1 && a2 && live(2, 3) && live(4, 5), "two arrows placed for the Cancel check");
                check(keys.undoLastArrow(app) && live(2, 3) && !live(4, 5), "Cancel removes only the newest arrow");
                check(keys.undoLastArrow(app) && !live(2, 3), "a second Cancel removes the next newest arrow");
                check(!keys.undoLastArrow(app), "Cancel with no arrows does nothing");
            }
        }
        {
            PuzzleMode walkFrames;
            check(walkFrames.load(app.root, 0), "Puzzle mouse pose-hold stage load");
            Stage blocked{};
            blocked.tiles[0] = T_MouseS + East;
            blocked.tiles[2] = T_MouseS + East;
            blocked.hw[0] = blocked.hw[kCols] = 1;
            blocked.vw[0] = blocked.vw[1] = 1;
            walkFrames.stages.list[0].st = blocked;
            walkFrames.reset();
            walkFrames.state = 1; walkFrames.running = true; walkFrames.introAge = 120;
            const uint32_t oldGlobalTime = app.globalTime;
            app.globalTime = 100; walkFrames.tick(app);
            check(walkFrames.sim.ents[0].walkFrameHeld && walkFrames.sim.ents[0].walkFrame == 0 &&
                  !walkFrames.sim.ents[1].walkFrameHeld && walkFrames.sim.ents[1].walkFrame == 3,
                  "all-walls-blocked mouse holds its last pose while an unblocked mouse samples the shared clock");
            app.globalTime = 101; walkFrames.tick(app);
            check(walkFrames.sim.ents[0].walkFrame == 0 && walkFrames.sim.ents[1].walkFrame == 4,
                  "a held mouse pose stays local as the shared walk frame advances");
            walkFrames.sim.coll[0][0] = 0;
            app.globalTime = 102; walkFrames.tick(app);
            check(!walkFrames.sim.ents[0].walkFrameHeld && walkFrames.sim.ents[0].walkFrame == 5,
                  "mouse resumes sampling its walk frame after the blocked cell opens");
            app.globalTime = oldGlobalTime;
        }
        {
            Stage holeStage{};
            holeStage.tiles[0] = T_MouseS + East;
            holeStage.tiles[1] = T_Hole;
            Sim mouseHole;
            mouseHole.load(holeStage);
            Entity& mouse = mouseHole.ents[0];
            mouse.gx = 1; mouse.x = 22.5f; mouse.walkFrame = 6;
            mouseHole.tick();
            bool poseHeldThroughFall = mouse.drawsHoleFall() && mouse.walkFrameHeld && mouse.walkFrame == 6;
            for (int sharedPose = 3; sharedPose < 7; ++sharedPose) {
                mouseHole.tick();
                poseHeldThroughFall &= mouse.drawsHoleFall() && mouse.walkFrameHeld && mouse.walkFrame == 6 &&
                                       dcMouseFrameForEntity(true, true, true, mouse.walkFrameHeld, mouse.walkFrame, sharedPose, -1) == 6;
            }
            check(poseHeldThroughFall,
                  "Dreamcast mouse hole callback holds the last walk pose across later shared-clock updates");
        }
        {
            Stage entryStage{};
                entryStage.tiles[0] = T_MouseS + 3;
                entryStage.tiles[1] = T_Rocket;
                Sim mouseEntry;
                mouseEntry.load(entryStage);
                int sharedPose = 0;
                for (int i = 0; i < 20 && mouseEntry.saved == 0; ++i) {
                    mouseEntry.tick();
                    for (auto& entity : mouseEntry.ents)
                        if (entity.mouse && !entity.walkFrameHeld) entity.walkFrame = sharedPose & 7;
                    ++sharedPose;
                }
                const int entryPose = mouseEntry.ents[0].walkFrame;
                check(mouseEntry.saved == 1 && mouseEntry.ents[0].puzzleRocketEntryPending &&
                      mouseEntry.ents[0].walkFrameHeld && mouseEntry.ents[0].walkFrame == entryPose &&
                      dcMouseFrameForEntity(true, true, true, mouseEntry.ents[0].walkFrameHeld, entryPose, sharedPose & 7, -1) == entryPose &&
                      mouseEntry.ents[0].drawsRocketEntry() && !mouseEntry.ents[0].done &&
                      std::none_of(mouseEntry.events.begin(), mouseEntry.events.end(), [](const Event& event) { return event.kind == Event::PuzzleRocketCue; }),
                      "Puzzle mouse holds its last written pose after rocket contact; cue waits for the next-pass finalizer (0x8c019986 -> 0x8c0195d4)");
                mouseEntry.events.clear();
                mouseEntry.tick();
                for (auto& entity : mouseEntry.ents)
                    if (entity.mouse && !entity.walkFrameHeld) entity.walkFrame = sharedPose & 7;
                check(mouseEntry.saved == 1 && mouseEntry.ents[0].done && !mouseEntry.ents[0].drawsRocketEntry() &&
                      mouseEntry.ents[0].walkFrameHeld && mouseEntry.ents[0].walkFrame == entryPose &&
                      std::any_of(mouseEntry.events.begin(), mouseEntry.events.end(), [](const Event& event) { return event.kind == Event::PuzzleRocketCue; }),
                      "Puzzle mouse finalizer requests cue 6 and deletes it on the next task pass (0x8c019678, 0x8c01f0ec)");
            PuzzleMode catHolePuzzle;
            check(catHolePuzzle.load(app.root, 0), "Puzzle cat-hole failure stage load");
            Stage stage{};
            stage.tiles[0] = T_CatS + 3;
            stage.tiles[1] = T_Hole;
            stage.tiles[8 * kCols + 11] = T_MouseS;
            catHolePuzzle.stages.list[0].st = stage;
            catHolePuzzle.reset();
            catHolePuzzle.state = 1; catHolePuzzle.running = true;
            for (int i = 0; i < 40; ++i) catHolePuzzle.tick(app);
            check(catHolePuzzle.state == 1 && catHolePuzzle.sim.catLostInHole(), "a cat falling in a hole does not fail a Puzzle run (0x8c02bdde reads only the cat-in-rocket flag)");
            stage.tiles[1] = T_Rocket;   // the same cat reaching a rocket does fail it
            catHolePuzzle.stages.list[0].st = stage;
            catHolePuzzle.reset();
            SDL_AudioSpec failureAudio{};
            failureAudio.freq = 44100; failureAudio.format = AUDIO_S16SYS;
            failureAudio.channels = 2; failureAudio.samples = 64;
            failureAudio.callback = App::audioCb; failureAudio.userdata = &app;
            app.adev = SDL_OpenAudioDevice(nullptr, 0, &failureAudio, nullptr, 0);
            check(app.adev != 0, "dummy audio device for Puzzle failure cue timing");
            SDL_PauseAudioDevice(app.adev, 1);
            if (app.sfx.size() < 128) app.sfx.resize(128);
            const std::vector<int16_t> oldFailureCue = app.sfx[27];
            app.sfx[27] = {101, 102, 103, 104};
            app.voices.clear();
            catHolePuzzle.state = 1; catHolePuzzle.running = true;
            for (int i = 0; i < 40 && catHolePuzzle.state == 1; ++i) catHolePuzzle.tick(app);
            check(catHolePuzzle.state == 3 && catHolePuzzle.sim.killed == 0 && catHolePuzzle.sim.catsInRocket == 1 &&
                  catHolePuzzle.failureFocusTarget() == 0,
                  "a cat in a rocket fails a Puzzle run and is the focused entity");
            check(app.voices.size() == 1 && app.voices[0].d == &app.sfx[27],
                  "Puzzle failure requests cue 27 on the same tick the failure transition is detected");
            const std::vector<int16_t> oldArrivalCue = app.sfx[6];
            app.sfx[6] = {201, 202, 203, 204};
            Entity pendingEntry; pendingEntry.mouse = true; pendingEntry.rocketIn = true; pendingEntry.puzzleRocketEntryPending = true;
            catHolePuzzle.sim.ents.push_back(pendingEntry);
            catHolePuzzle.tick(app);
            check(app.voices.size() == 2 && app.voices[1].d == &app.sfx[6] && catHolePuzzle.sim.ents.back().done,
                  "Puzzle failure hold dispatches the pending next-pass rocket cue");
            catHolePuzzle.tick(app);
            check(app.voices.size() == 2, "Puzzle failure hold does not repeat failure or rocket cues");
            app.voices.clear(); app.sfx[27] = oldFailureCue; app.sfx[6] = oldArrivalCue;
            SDL_CloseAudioDevice(app.adev); app.adev = 0;
        }
        puzzle.curX = 4; puzzle.curY = 4;
        puzzle.sim.removeArrow(4, 4);
        puzzle.stock[0] = 100;
        SDL_Event button{};
        button.type = SDL_CONTROLLERBUTTONDOWN;
        button.cbutton.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(puzzle.pad));
        button.cbutton.button = app.padMap.arrow[0];
        puzzle.event(app, button);
        check(puzzle.used(0) == 1, "controller places arrow before run");
        for (int phase : {1, 3}) {
            puzzle.state = phase;
            puzzle.sim.removeArrow(4, 4);
            puzzle.sim.placeArrow(4, 4, 1);
            puzzle.event(app, button);
            check(puzzle.used(0) == 0 && puzzle.used(1) == 1,
                  "controller preserves arrows during run and failure");
        }
        {   // Dreamcast cursor input dispatches newly pressed face buttons through 0x8c01442a to the Puzzle placement callback.
            const bool oldLook = app.dcLook;
            SDL_Texture* oldStart = app.dcPuzzleStart.tex; SDL_Texture* oldCancel = app.dcPuzzleCancel.tex;
            const PadMap oldMap = app.padMap;
            app.dcLook = true;
            app.dcPuzzleStart.tex = app.dcPuzzleCancel.tex = reinterpret_cast<SDL_Texture*>(uintptr_t{1});
            app.padMap = PadMap{};
            puzzle.state = 0; puzzle.paused = false; puzzle.introAge = 120; puzzle.mouseCursor = false;
            puzzle.sim.load(Stage{}); puzzle.stock[0] = puzzle.stock[1] = puzzle.stock[2] = puzzle.stock[3] = 4;
            bool directionsMatch = true;
            for (int direction = 0; direction < 4; ++direction) {
                puzzle.curX = 2 + direction; puzzle.curY = 4;
                button.cbutton.button = app.padMap.arrow[direction];
                puzzle.event(app, button);
                const auto placed = std::find_if(puzzle.sim.arrows.begin(), puzzle.sim.arrows.end(), [&](const Arrow& arrow) {
                    return arrow.live && arrow.x == puzzle.curX && arrow.y == puzzle.curY;
                });
                directionsMatch = directionsMatch && placed != puzzle.sim.arrows.end() && placed->dir == direction;
            }
            check(directionsMatch && puzzle.arrowCount() == 4,
                  "Dreamcast virtual-pad A/X/Y/B event dispatch places south/west/north/east arrows through PuzzleMode::event");
            app.padMap = oldMap; app.dcLook = oldLook;
            app.dcPuzzleStart.tex = oldStart; app.dcPuzzleCancel.tex = oldCancel;
        }
        puzzle.state = 2;
        puzzle.clearFrames = 211;
        {
            PuzzleMode bannerAge;
            bannerAge.state = 2; bannerAge.clearFrames = 211;
            check(bannerAge.resultReady() && bannerAge.saveCompletedAge() == 1,
                  "Dreamcast Save Completed age advances once per normal result task pass");
            bannerAge.dash = true; bannerAge.clearFrames = 106;
            check(bannerAge.resultReady() && bannerAge.saveCompletedAge() == 2,
                  "Dreamcast Dash Save Completed age counts both task passes on the first result frame");
            ++bannerAge.clearFrames;
            check(bannerAge.saveCompletedAge() == 4,
                  "Dreamcast Dash Save Completed blink and expiry age advances twice per display frame");
        }
        SDL_Event accept{};
        accept.type = SDL_CONTROLLERBUTTONDOWN;
        accept.cbutton.which = button.cbutton.which;
        accept.cbutton.button = SDL_CONTROLLER_BUTTON_A;
        puzzle.event(app, accept);
        check(puzzle.cur == 1, "already-connected controller advances after Puzzle clear");
        puzzle.state = 2; puzzle.clearFrames = 211; puzzle.staffRoll = true;
        accept.cbutton.button = SDL_CONTROLLER_BUTTON_Y;
        puzzle.event(app, accept);
        check(puzzle.staffRoll, "Dreamcast Y does not replace the original Puzzle result Start shortcut");
        accept.cbutton.button = SDL_CONTROLLER_BUTTON_START;
        puzzle.event(app, accept);
        check(std::string(puzzle.next()) == "DC_STAFFROLL",
              "Dreamcast Start leaves a queued Puzzle result for the staff roll");
        {
            const bool oldDcLook = app.dcLook;
            SDL_Texture* oldStart = app.dcPuzzleStart.tex;
            SDL_Texture* oldCancel = app.dcPuzzleCancel.tex;
            app.dcLook = true;
            app.dcPuzzleStart.tex = app.dcPuzzleCancel.tex = reinterpret_cast<SDL_Texture*>(1);
            puzzle.state = 0;
            for (bool quit : {false, true}) {
                for (int ignored : {SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_Y}) {
                    puzzle.back = false; puzzle.paused = true; puzzle.pauseQuit = quit;
                    puzzle.pauseState.pressNow();
                    accept.cbutton.button = static_cast<Uint8>(ignored);
                    puzzle.event(app, accept);
                    const int before = puzzle.sim.now; puzzle.tick(app);
                    check(!puzzle.back && puzzle.paused && puzzle.pauseQuit == quit && puzzle.sim.now == before,
                          "Dreamcast Puzzle pause ignores B/Y on either selection and stays frozen");
                }
                for (int confirm : {SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_START}) {
                    puzzle.back = false; puzzle.paused = true; puzzle.pauseQuit = quit;
                    puzzle.pauseState.pressNow();
                    accept.cbutton.button = static_cast<Uint8>(confirm); puzzle.event(app, accept);
                    check(quit ? puzzle.back : (!puzzle.back && !puzzle.paused && !puzzle.pauseState.freeze),
                          "Dreamcast Puzzle pause A/Start acts on the selected Resume/Quit item");
                }
            }
            for (SDL_Keycode key : {SDLK_b, SDLK_ESCAPE}) {
                puzzle.back = false; puzzle.paused = true; puzzle.pauseState.pressNow();
                SDL_Event cancel{}; cancel.type = SDL_KEYDOWN; cancel.key.keysym.sym = key;
                puzzle.event(app, cancel);
                check(!puzzle.back && puzzle.paused, "Dreamcast Puzzle keyboard B/back mapping does not bypass pause selection");
            }
            app.dcLook = false; puzzle.back = false; puzzle.paused = true;
            accept.cbutton.button = SDL_CONTROLLER_BUTTON_B; puzzle.event(app, accept);
            check(puzzle.back, "mobile Puzzle pause retains B-to-leave convenience");
            app.dcLook = true; puzzle.paused = false; puzzle.pauseQuit = false; puzzle.pauseState.resume();
            {
                const int secondDevice = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
                    SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
                SDL_GameController* secondPad = secondDevice >= 0 ? SDL_GameControllerOpen(secondDevice) : nullptr;
                check(secondPad != nullptr, "second virtual controller for Dreamcast result input");
                accept.cbutton.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(secondPad));
                puzzle.staffRoll = false; puzzle.back = false; puzzle.cur = 0;
                puzzle.state = 2; puzzle.clearFrames = 211;
                accept.cbutton.button = SDL_CONTROLLER_BUTTON_A;
                puzzle.event(app, accept);
                check(puzzle.cur == 1, "Dreamcast Puzzle result accepts A from a second controller");
                puzzle.cur = 0; puzzle.back = false;
                puzzle.state = 2; puzzle.clearFrames = 211;
                accept.cbutton.button = SDL_CONTROLLER_BUTTON_B;
                puzzle.event(app, accept);
                check(puzzle.back, "Dreamcast Puzzle result accepts B from a second controller");
                SDL_GameControllerClose(secondPad);
                SDL_JoystickDetachVirtual(secondDevice);
                accept.cbutton.which = button.cbutton.which;
            }
            puzzle.staffRoll = false; puzzle.back = false; puzzle.cur = 0;
            puzzle.state = 2; puzzle.clearFrames = 211;
            accept.cbutton.button = SDL_CONTROLLER_BUTTON_Y;
            puzzle.event(app, accept);
            check(puzzle.cur == 0, "Dreamcast Y is ignored on an ordinary Puzzle result");
            accept.cbutton.button = SDL_CONTROLLER_BUTTON_START;
            puzzle.event(app, accept);
            check(puzzle.cur == 1, "Dreamcast Start advances an ordinary Puzzle result");
            puzzle.cur = 0; puzzle.state = 2; puzzle.clearFrames = 211;
            accept.cbutton.button = SDL_CONTROLLER_BUTTON_B;
            puzzle.event(app, accept);
            check(puzzle.back, "Dreamcast B leaves an ordinary Puzzle result");
            app.loadProgress();
            const std::array<uint32_t, 4> oldClears = {app.clr[0], app.clr[1], app.clr[2], app.clr[3]};
            const int oldStageSet = app.stageSet;
            app.stageSet = 0;
            const bool oldTestRun = app.testRun;
            SDL_Texture* oldStaffRoll = app.dcStaffRoll.tex;
            app.testRun = true; app.dcStaffRoll.tex = reinterpret_cast<SDL_Texture*>(1);
            for (bool simultaneous : {false, true}) {
                app.clr[0] = app.clr[1] = 0x1ffffff;
                app.clr[2] = 0x1fffffe; app.clr[3] = simultaneous ? 0x1fffffe : 0;
                puzzle.cur = 50; puzzle.back = false;
                puzzle.recordClear(app);
                check(puzzle.staffRoll == !simultaneous && app.clr[2] == 0x1ffffff && puzzle.clearSaved,
                      "Puzzle clear checks the Special/Mania exception before recording progress");
                puzzle.state = 2; puzzle.clearFrames = 211;
                accept.cbutton.button = SDL_CONTROLLER_BUTTON_B; puzzle.event(app, accept);
                check(std::string(puzzle.next()) == (simultaneous ? "STAGES" : "DC_STAFFROLL"),
                      "Puzzle B follows the original pending minus-one versus zero clear route");
            }
            app.testRun = oldTestRun; app.dcStaffRoll.tex = oldStaffRoll;
            for (bool allGroups : {false, true}) {
                for (int group = 0; group < 4; ++group) app.clr[group] = allGroups || group == 0 ? 0x1ffffff : 0;
                puzzle.cur = 24; puzzle.back = false; puzzle.staffRoll = false;
                puzzle.state = 2; puzzle.clearFrames = 211;
                accept.cbutton.button = SDL_CONTROLLER_BUTTON_START;
                puzzle.event(app, accept);
                const char* destination = puzzle.next();
                check(destination && std::string(destination) == (allGroups ? "DC_STAFFROLL_PLAIN" : "STAGES"),
                      "Dreamcast replayed Puzzle group uses the original progress gate for credits");
            }
            puzzle.cur = 24; puzzle.back = false; puzzle.state = 2; puzzle.clearFrames = 211;
            accept.cbutton.button = SDL_CONTROLLER_BUTTON_B; puzzle.event(app, accept);
            check(std::string(puzzle.next()) == "STAGES", "Dreamcast B leaves a fully completed replay group");
            std::copy(oldClears.begin(), oldClears.end(), app.clr); app.stageSet = oldStageSet;
            app.dcLook = false;
            puzzle.cur = 0; puzzle.back = false; puzzle.state = 2; puzzle.clearFrames = 211;
            accept.cbutton.button = SDL_CONTROLLER_BUTTON_Y;
            puzzle.event(app, accept);
            check(puzzle.cur == 1, "mobile-look Puzzle result retains its Y next-stage control");
            app.dcLook = oldDcLook;
            app.dcPuzzleStart.tex = oldStart;
            app.dcPuzzleCancel.tex = oldCancel;
            puzzle.back = false;
        }
        puzzle.state = 1;
        puzzle.running = true;
        puzzle.openPause(app);
        SDL_Event click{};
        click.type = SDL_MOUSEBUTTONDOWN;
        click.button.button = SDL_BUTTON_LEFT;
        click.button.x = 200; click.button.y = 350;
        puzzle.hudButton(app, click);
        check(!puzzle.paused && !puzzle.pauseQuit && !puzzle.pauseState.freeze, "mouse resumes mobile Puzzle on the first press");
        puzzle.openPause(app);
        click.button.which = SDL_TOUCH_MOUSEID;
        click.button.x = 700;
        puzzle.hudButton(app, click);
        check(puzzle.pauseQuit && puzzle.paused && !puzzle.back, "tablet Puzzle selects Quit before acting");
        click.button.x = 200;
        puzzle.hudButton(app, click);
        check(!puzzle.pauseQuit && puzzle.paused, "tablet Puzzle switches back to Resume");
        SDL_Event resumeKey{}; resumeKey.type = SDL_KEYDOWN; resumeKey.key.keysym.sym = SDLK_RETURN;
        puzzle.event(app, resumeKey);
        check(!puzzle.paused && !puzzle.pauseState.freeze && !puzzle.back, "Enter accepts the visible choice after touch");
        puzzle.openPause(app);
        resumeKey.key.keysym.sym = SDLK_ESCAPE;
        puzzle.event(app, resumeKey);
        check(puzzle.paused && puzzle.pauseQuit && !puzzle.back, "tablet Puzzle Back selects Quit without losing the board");
        resumeKey.key.keysym.sym = SDLK_p;
        puzzle.event(app, resumeKey);
        check(!puzzle.paused && !puzzle.pauseQuit && !puzzle.back, "tablet Puzzle pause key resumes and clears Quit");
        int before = puzzle.sim.now;
        puzzle.tick(app);
        check(puzzle.sim.now > before, "simulation advances after mouse resume");
        puzzle.state = 1;
        puzzle.running = true;
        SDL_Event start{};
        start.type = SDL_CONTROLLERBUTTONDOWN;
        start.cbutton.which = button.cbutton.which;
        start.cbutton.button = app.padMap.pause;
        const int pressFrame = puzzle.sim.now;
        puzzle.event(app, start);
        for (int i = 0; i < 10; ++i) puzzle.tick(app);
        check(puzzle.paused && puzzle.sim.now == pressFrame, "a mobile-look Start press pauses at once and holds the board (PA_PauseController gates PuzzleLoop)");
        puzzle.event(app, start);
        const int afterControllerResume = puzzle.sim.now;
        check(!puzzle.paused && !puzzle.pauseState.freeze, "controller Start resumes the mobile-look pause");
        puzzle.tick(app);
        check(puzzle.sim.now > afterControllerResume,
              "Puzzle simulation advances after controller resume");

        const bool oldDcLook = app.dcLook;
        SDL_Texture* oldStart = app.dcPuzzleStart.tex;
        SDL_Texture* oldCancel = app.dcPuzzleCancel.tex;
        auto failureStartIgnored = [&](bool dreamcast, SDL_Event input, const char* name) {
            app.dcLook = dreamcast;
            app.dcPuzzleStart.tex = dreamcast ? reinterpret_cast<SDL_Texture*>(1) : oldStart;
            app.dcPuzzleCancel.tex = dreamcast ? reinterpret_cast<SDL_Texture*>(1) : oldCancel;
            puzzle.state = 3; puzzle.running = false; puzzle.failureFrames = 1;
            puzzle.paused = false; puzzle.pauseState.resume();
            const int failureFrame = puzzle.sim.now;
            puzzle.event(app, input);
            check(!puzzle.paused && !puzzle.pauseState.freeze, name);
            puzzle.tick(app);
            check(puzzle.sim.now > failureFrame,
                  "failed Puzzle effects continue while pause is disabled");
        };
        failureStartIgnored(true, start, "Dreamcast controller Start is ignored during failure");
        SDL_Event keyboardStart{};
        keyboardStart.type = SDL_KEYDOWN;
        keyboardStart.key.keysym.sym = SDLK_p;
        failureStartIgnored(true, keyboardStart, "Dreamcast keyboard pause is ignored during failure");
        failureStartIgnored(false, start, "Mobile controller Start is ignored during failure");
        failureStartIgnored(false, keyboardStart, "Mobile keyboard pause is ignored during failure");
        app.dcLook = false;
        puzzle.state = 1; puzzle.running = true; puzzle.paused = false;
        puzzle.state = 0; puzzle.running = false; puzzle.event(app, keyboardStart);
        check(puzzle.paused && puzzle.state == 0, "mobile-look P pauses the placing board without starting the run");
        puzzle.paused = false; puzzle.pauseState.resume(); puzzle.reset(); puzzle.introAge = 120; puzzle.stock[0] = 2;
        SDL_Event cancelKey{}; cancelKey.type = SDL_KEYDOWN; cancelKey.key.keysym.sym = SDLK_BACKSPACE;
        int cancelX = -1, cancelY = -1; for (int y = 0; y < kRows && cancelX < 0; ++y) for (int x = 0; x < kCols; ++x) if (!puzzle.sim.coll[y][x]) { cancelX = x; cancelY = y; break; }
        check(cancelX >= 0 && puzzle.putAt(cancelX, cancelY, 0) && puzzle.arrowCount() == 1, "mobile-look arrow placed for the Cancel check");
        puzzle.event(app, cancelKey);
        check(puzzle.arrowCount() == 0, "mobile-look Backspace acts as the Cancel button");
        SDL_Event cancelPad = start; cancelPad.cbutton.button = SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
        check(puzzle.putAt(cancelX, cancelY, 0), "mobile-look arrow placed for the pad Cancel check");
        puzzle.event(app, cancelPad);
        check(puzzle.arrowCount() == 0, "mobile-look left shoulder acts as the Cancel button");
        app.dcLook = oldDcLook;
        app.dcPuzzleStart.tex = oldStart;
        app.dcPuzzleCancel.tex = oldCancel;
    }
    {
        const bool oldDcLook = app.dcLook;
        SDL_Texture* oldFailure = app.dcChallengeFailure.tex;
        app.dcLook = true;
        app.dcChallengeFailure.tex = reinterpret_cast<SDL_Texture*>(1);
        ChallengeMode failureInput;
        failureInput.game.phase = ChallengeGame::Failure;
        SDL_Event down{}; down.type = SDL_KEYDOWN; down.key.keysym.sym = SDLK_DOWN;
        down.key.repeat = 1; failureInput.event(app, down);
        check(failureInput.failureChoice == 0,
              "Dreamcast Challenge failure ignores repeated keyboard navigation");
        down.key.repeat = 0; failureInput.event(app, down);
        check(failureInput.failureChoice == 1,
              "Dreamcast Challenge failure accepts a fresh keyboard navigation press");
        app.dcChallengeFailure.tex = oldFailure;
        app.dcLook = oldDcLook;
    }
    {
        MouseAim aim;
        aim.field = App::phoneField;
        for (int r = 0; r < kRows; ++r) for (int c = 0; c < kCols; ++c) {
            aim.x = App::kPhX + 2 * (61 + (c + 0.5f) * 35);
            aim.y = App::kPhY + 2 * (4 + (r + 0.5f) * 35);
            check(aim.field.x(c + 0.5f) == aim.x && aim.field.y(r + 0.5f) == aim.y &&
                  aim.cellX() == c && aim.cellY() == r, "phone board and aim share Android cell centres");
        }
        ChallengeMode challenge;
        check(challenge.load(app.root, 4), "Team Battle Challenge stage load");
        check(challenge.battle && challenge.bgame.game.teamMode,
              "Challenge team stage enables Team Battle lid pairing");
        const int* soloPartners = ChallengeMode::rocketPartnerLids(false);
        const int* teamPartners = ChallengeMode::rocketPartnerLids(true);
        check(soloPartners[0] == 2 && soloPartners[1] == -1 &&
              soloPartners[2] == -1 && soloPartners[3] == -1,
              "solo Challenge keeps only its blue/red goal dome");
        check(teamPartners[0] == 2 && teamPartners[1] == 3 &&
              teamPartners[2] == 0 && teamPartners[3] == 1,
              "Team Battle Challenge pairs both team lid colours");
        challenge.begin(24);
        check(challenge.battle && challenge.bgame.game.teamMode,
              "final Challenge battle also enables Team Battle lid pairing");
        for (int stage : {0, 24}) {   // a new board must not inherit the previous board's per-entity facing (user report 2026-12-01: Challenge mice faced wrong ways)
            app.angs.assign(256, 0x8000); app.cphase.assign(256, 7.0f); app.fallPose.assign(256, 3);
            challenge.begin(stage);
            check(app.angs.empty() && app.cphase.empty() && app.fallPose.empty(), "Challenge stage start clears per-entity draw state");
            const Sim& sim = challenge.simRef(); app.stepAngles(sim, true);
            bool aligned = true;
            for (size_t i = 0; i < sim.ents.size(); ++i) aligned = aligned && app.angs[i] == (sim.ents[i].heading << 14);
            check(aligned, "Challenge entities start facing their simulation heading");
        }
        {
            namespace fs = std::filesystem;
            const bool oldDcLook = app.dcLook, oldTestRun = app.testRun;
            const std::string oldSaveDir = app.saveDir;
            const uint32_t oldChallengeMask = app.challengeMask;
            const bool oldChallengeLoaded = app.challengeMaskLoaded;
            SDL_Texture* oldStaffRoll = app.dcStaffRoll.tex;
            SDL_Texture* oldChallengeResult = app.dcChallengeResult.tex;
            const fs::path saveDir = testTemp() / "ccr_challenge_unlock_roll_test";
            std::error_code ec;
            fs::remove_all(saveDir, ec);
            fs::create_directories(saveDir, ec);
            ChallengeMode::Save seed{}; seed.mask = 0x00ffffff;
            { FILE* f = fopen((saveDir.string() + "/challenge.bin").c_str(), "wb"); check(f != nullptr, "create final Challenge result save"); if (f) { fwrite(&seed, sizeof seed, 1, f); fclose(f); } }
            app.saveDir = saveDir.string(); app.testRun = false; app.dcLook = true;
            app.challengeMask = seed.mask; app.challengeMaskLoaded = true;
            app.dcStaffRoll.tex = reinterpret_cast<SDL_Texture*>(1);
            app.dcChallengeResult.tex = reinterpret_cast<SDL_Texture*>(1);
            challenge.begin(24); challenge.bgame.phase = ChallengeGame::Result;
            challenge.saveResult(app);
            check(challenge.finalChallengeComplete && challenge.chaoRollQueued &&
                  app.challengeMask == 0x1ffffff,
                  "final Challenge clear sets the complete mask and queues pending value 1");
            SDL_Event confirm{}; confirm.type = SDL_CONTROLLERBUTTONDOWN;
            confirm.cbutton.button = SDL_CONTROLLER_BUTTON_START;
            challenge.event(app, confirm);
            check(std::string(challenge.next()) == "DC_STAFFROLL_CHAO",
                  "final Challenge Start result input enters the Chao staff roll");
            DcStaffRollMode roll(app, true);
            check(roll.lines == (std::vector<std::string>{"You can now select Chao", "in the Options Menu!"}),
                  "final Challenge staff roll displays the Chao unlock text");
            challenge.begin(24); challenge.bgame.phase = ChallengeGame::Result;
            challenge.finalChallengeComplete = true; challenge.chaoRollQueued = true;
            SDL_Event confirmA{}; confirmA.type = SDL_CONTROLLERBUTTONDOWN;
            confirmA.cbutton.button = SDL_CONTROLLER_BUTTON_A;
            challenge.event(app, confirmA);
            check(std::string(challenge.next()) == "DC_STAFFROLL_CHAO",
                  "final Challenge A result input enters the pending-value-1 Chao staff roll");
            challenge.begin(24); challenge.bgame.phase = ChallengeGame::Result;
            challenge.finalChallengeComplete = true; challenge.chaoRollQueued = true;
            SDL_Event confirmB{}; confirmB.type = SDL_CONTROLLERBUTTONDOWN;
            confirmB.cbutton.button = SDL_CONTROLLER_BUTTON_B;
            challenge.event(app, confirmB);
            check(std::string(challenge.next()) == "DC_STAFFROLL_CHAO",
                  "final Challenge B result input also enters the pending-value-1 Chao staff roll");
            challenge.begin(24); challenge.bgame.phase = ChallengeGame::Result;
            challenge.saveResult(app); // the first clear above already wrote the complete save
            check(challenge.finalChallengeComplete && !challenge.chaoRollQueued,
                  "repeat final Challenge clear does not queue the Chao unlock message");
            challenge.event(app, confirmA);
            check(std::string(challenge.next()) == "DC_STAFFROLL_PLAIN",
                  "repeat final Challenge A enters credits without unlock text");
            challenge.begin(24); challenge.bgame.phase = ChallengeGame::Result;
            challenge.saveResult(app); challenge.event(app, confirmB);
            check(std::string(challenge.next()) == "CHALLENGE_SELECT",
                  "repeat final Challenge B returns to stage selection");
            DcStaffRollMode plainRoll(app, false, false);
            check(plainRoll.lines.empty(), "pending minus one suppresses all staff-roll unlock text");
            challenge.begin(24); challenge.bgame.phase = ChallengeGame::Result;
            int oldLogicalWidth = 0, oldLogicalHeight = 0;
            SDL_RenderGetLogicalSize(app.ren, &oldLogicalWidth, &oldLogicalHeight);
            SDL_Event click{}; click.type = SDL_MOUSEBUTTONDOWN;
            click.button.button = SDL_BUTTON_LEFT; click.button.x = 100 * GW / 640; click.button.y = 398 * GH / 480;
            challenge.event(app, click);
            check(challenge.back && !challenge.nextStageRequested &&
                  std::string(challenge.next()) == "CHALLENGE_SELECT",
                  "final Challenge mouse Next returns to select when completion is not queued");
            challenge.begin(24); challenge.bgame.phase = ChallengeGame::Result;
            challenge.finalChallengeComplete = true; challenge.chaoRollQueued = true;
            challenge.event(app, click);
            check(std::string(challenge.next()) == "DC_STAFFROLL_CHAO",
                  "final Challenge mouse Next enters the queued Chao staff roll");
            for (uint32_t mask : {0x007fffffu, 0x00ffffffu}) {
                app.challengeMask = mask; app.challengeMaskLoaded = true;
                challenge.begin(23); challenge.bgame.phase = ChallengeGame::Result;
                confirmA.cbutton.button = SDL_CONTROLLER_BUTTON_A;
                challenge.event(app, confirmA); challenge.tick(app);
                check(challenge.cur == (mask == 0x00ffffff ? 24 : 0),
                      "Dreamcast Next gates stage 25 on all first 24 clears");
            }
            app.dcLook = false;
            for (uint32_t mask : {0x007fffffu, 0x00ffffffu}) {   // HD 1.0 0x361da: 23 -> 24 only with all 24 clears, else 0
                app.challengeMask = mask; app.challengeMaskLoaded = true;
                challenge.begin(23); challenge.bgame.phase = ChallengeGame::Result;
                challenge.nextStageRequested = true; challenge.tick(app);
                check(challenge.cur == (mask == 0x00ffffff ? 24 : 0), "mobile Challenge Next gates stage 25 on all first 24 clears");
            }
            app.challengeMask = 0;
            SDL_RenderSetLogicalSize(app.ren, oldLogicalWidth, oldLogicalHeight);
            app.dcLook = oldDcLook; app.testRun = oldTestRun; app.saveDir = oldSaveDir;
            app.challengeMask = oldChallengeMask; app.challengeMaskLoaded = oldChallengeLoaded;
            app.dcStaffRoll.tex = oldStaffRoll; app.dcChallengeResult.tex = oldChallengeResult;
            fs::remove_all(saveDir, ec);
        }
    }
    {
        DcStaffRollMode roll(app);
        check(roll.music() == 12,
              "Dreamcast staff roll requests CD track 16 (song 12) from initializer 0x8c050abc");
        {
            const bool oldDcLook = app.dcLook;
            Sheet oldBiosFont = std::move(app.dcBiosAnsi);
            app.dcLook = false;
            SDL_SetRenderDrawColor(app.ren, 0, 0, 0, 255); SDL_RenderClear(app.ren);
            roll.drawUnlockText(app, "Unlock", 100, 100);
            SDL_Rect sample{100, 105, 1, 1}; Uint8 pixel[4]{};
            const bool read = SDL_RenderReadPixels(app.ren, &sample, SDL_PIXELFORMAT_RGBA32, pixel, 4) == 0;
            check(read && pixel[0] == 255 && pixel[1] == 255 && pixel[2] == 255,
                  "Dreamcast staff-roll unlock text uses the built-in font when no BIOS font is available");
            app.dcBiosAnsi = std::move(oldBiosFont); app.dcLook = oldDcLook;
        }
        if (app.dcStaffRoll.tex) {
            check(roll.mouse.alive, "staff-roll mouse loads its script from the extracted Dreamcast executable");
            int catSpawns = 0;
            // Original frame-loop RAM, local/staff-mouse-20261126/i_watch.bin.
            // Full 4037-age comparison is tools/oracle/staff_mouse_compare.py.
            for (int age = 1; age <= 4037; ++age) {
                catSpawns += roll.mouse.tick() ? 1 : 0;
                if (age == 361) check(roll.mouse.row == 1 && roll.mouse.angle == 0 && roll.mouse.pos[2] == 30.5f,
                                      "staff mouse starts translating on the pass after its 360-degree turn");
                if (age == 1246) check(roll.mouse.row == 8 && roll.mouse.angle == 180 && roll.mouse.pos[2] == 90.0f && roll.mouse.pose() == 7 && roll.mouse.yaw() == 32768,
                                       "staff mouse matches the original walk pose and position at age 1246");
                if (age == 2046) check(roll.mouse.row == 46 && roll.mouse.angle == 90 && roll.mouse.pos[0] == 162.0f,
                                       "staff mouse follows the original repeated square path");
            }
            check(!roll.mouse.alive && roll.mouse.pos[0] == 160.0f && roll.mouse.pos[2] == 130.0f && catSpawns == 1,
                  "staff mouse retires at original age 4037 after emitting one cat spawn");
            DcStaffRollMode actors(app);
            for (int age = 1; age <= 4099; ++age) {
                actors.tick(app);
                if (age == 931) check(actors.cat.alive && actors.cat.age == 0,
                                      "new staff cat waits until the next task-server pass before updating");
                if (age == 1246) check(actors.cat.age == 315 && actors.cat.row == 3 && actors.cat.pos[2] == 115.0f && actors.cat.phase() == 6.75f,
                                       "staff cat matches original task RAM at age 315");
                if (age == 2646) check(actors.cat.row == 65 && actors.cat.roll == 35,
                                       "staff cat executes its original Z rotation script");
                if (age == 2881) check(actors.flock.size() == 6 && actors.flock[0].age == 0 && actors.flock[5].x() == 175.0f,
                                       "first staff flock contains six newly created, unadvanced tasks");
                if (age == 2972) check(actors.flock.size() == 84 && actors.flock.back().born == 2041,
                                       "staff cat creates all fourteen original six-mouse groups");
                if (age == 3846) check(actors.cat.roll == -90 && actors.cat.wait == 101,
                                       "staff cat preserves the signed roll and unused wait channel");
            }
            check(!actors.cat.alive && actors.cat.age == 3168,
                  "staff cat retires at original age 3168");
            check(std::all_of(actors.flock.begin(), actors.flock.end(), [](const DcStaffFlockMouse& m) { return !m.alive && m.age == 501; }),
                  "all 84 flock tasks retire on the pass after old age 500");
        }
        SDL_Event start{}; start.type = SDL_CONTROLLERBUTTONDOWN;
        start.cbutton.button = SDL_CONTROLLER_BUTTON_START;
        roll.event(app, start);
        check(std::string(roll.next()) == "DC_TITLE",
              "Dreamcast Start exits the staff roll to the title as part of input mask 0x60e");
    }
    {
        BattleMode gbaSkill; gbaSkill.lv[0] = -1; gbaSkill.lv[1] = 0; gbaSkill.lv[2] = 2; gbaSkill.lv[3] = 4;
        ccrSetEnv("CCR_CPU", "gba", 1); ccrSetEnv("CCR_NEXT_BOARD", "random", 1);
        check(gbaSkill.load(app.root, 3, 7), "GBA skill Battle load");
        check(gbaSkill.game.gbaCpu && gbaSkill.game.gbaType[1] == 1 && gbaSkill.game.gbaType[2] == 3 && gbaSkill.game.gbaType[3] == 5, "GBA CPU skill per player follows the set-up choice (Weak 1, Loves Mice 3, Random 5)");
        const int n = (int)gbaSkill.stages.list.size(); bool other = false, inRange = true, repeat = false;
        for (int i = 0; i < 200; ++i) { const int last = gbaSkill.cur; gbaSkill.cur = gbaSkill.nextBoard(); inRange = inRange && gbaSkill.cur >= 0 && gbaSkill.cur < n; other = other || gbaSkill.cur != (last + 1) % n; repeat = repeat || gbaSkill.cur == last; }
        check(gbaSkill.randomNextBoard && inRange && other && !repeat, "Next Board: Random draws boards in range, not in order, never the last one");
        ccrSetEnv("CCR_NEXT_BOARD", "next", 1); BattleMode nextOrder; check(nextOrder.load(app.root, 3, 7) && !nextOrder.randomNextBoard && nextOrder.nextBoard() == 4, "Next Board: Next keeps GA_SetStageNumber(stage + 1)");
        ccrSetEnv("CCR_CPU", "", 1); ccrSetEnv("CCR_NEXT_BOARD", "", 1);
    }
    {
        BattleMode cpuBattle;
        cpuBattle.lv[0] = -1;
        cpuBattle.lv[1] = cpuBattle.lv[2] = cpuBattle.lv[3] = 0;
        check(cpuBattle.load(app.root, 0, 1), "CPU cursor Battle load");
        cpuBattle.dcProjection = true;
        cpuBattle.field = dcBattleField;
        const int startX = cpuBattle.game.cpu[1].cx;
        const int startY = cpuBattle.game.cpu[1].cy;
        cpuBattle.intro = 120;
        bool cpuMoved = false; for (int i = 0; i < 900 && !cpuMoved; ++i) { cpuBattle.tickBattle(app); cpuMoved = cpuBattle.cursorCell(1) != std::pair<int, int>{startX, startY}; }   // Weak thinks long at the original's pace
        check(cpuMoved,
              "Dreamcast CPU cursor tracks AI movement during live Battle");
    }
    {
        BattleMode battleMusic;
        battleMusic.game.dreamcastRng = true;
        check(battleMusic.load(app.root, 0, 1), "Battle result music load");
        std::vector<int> setupCues;
        battleMusic.game.sfx = [&](int id) { setupCues.push_back(id); };
        battleMusic.restart();
        check(setupCues == std::vector<int>{5},
              "Dreamcast Battle task setup requests cue 5 once at round initialization");
        battleMusic.game.dreamcastRng = true;
        battleMusic.game.rouletteManager = false;
        Stage emptyBattle{};
        battleMusic.game.start(emptyBattle, 1);
        std::vector<std::pair<int, int>> dcCountdownCues;
        battleMusic.game.sfx = [&](int id) { dcCountdownCues.push_back({battleMusic.game.clock, id}); };
        battleMusic.intro = 120;
        for (const auto [remaining, cue] : {std::pair{2 * 60 * 60, 125}, {60 * 60, 126}, {30 * 60, 127}}) {
            battleMusic.game.clock = battleMusic.game.roundFrames - remaining - 1;
            battleMusic.tickBattle(app);
            battleMusic.tickBattle(app);
        }
        check(dcCountdownCues == std::vector<std::pair<int, int>>{{battleMusic.game.roundFrames - 2 * 60 * 60, 125},
                      {battleMusic.game.roundFrames - 60 * 60, 126},
                      {battleMusic.game.roundFrames - 30 * 60, 127}},
              "Dreamcast Battle requests timer warning cues once at 2:00, 1:00 and 0:30");
        const auto expectedWarnings = dcCountdownCues;
        battleMusic.game.dreamcastRng = false;
        dcCountdownCues.clear();
        for (int remaining : {7200, 3600, 1800}) {
            battleMusic.game.clock = battleMusic.game.roundFrames - remaining - 2;
            for (int tick = 0; tick < 3; ++tick) battleMusic.tickBattle(app);
        }
        check(dcCountdownCues == expectedWarnings, "Mobile Battle voices at 2:00, 1:00 and 0:30 use the same dispatcher cues as Dreamcast");
        dcCountdownCues.clear();
        const bool oldGbaSound = app.gbaSound;
        app.gbaSound = true;
        std::vector<int> gbaWarnings;
        const auto oldGbaSfx = battleMusic.game.gbaSfx;
        battleMusic.game.gbaSfx = [&](int id) { gbaWarnings.push_back(id); return true; };
        for (int remaining : {7200, 3600, 1800}) {
            battleMusic.game.clock = battleMusic.game.roundFrames - remaining - 1;
            battleMusic.tickBattle(app);
        }
        check(dcCountdownCues.empty() && gbaWarnings == std::vector<int>{0x4c, 0x4d, 0x4e},
              "GBA Battle announcer plays without a second countdown voice");
        battleMusic.game.gbaSfx = oldGbaSfx;
        app.gbaSound = oldGbaSound;
        battleMusic.game.dreamcastRng = true;
        static constexpr int rouletteSongs[4] = {6, 5, 3, 4};
        for (int outcome = 0; outcome < 8; ++outcome) {
            const int normal = outcome < 4 ? 2 : 1;
            check(battleMusicSong(battleMusicEventKind(-1, -1), normal) == normal,
                  "Battle roulette keeps the normal song before the wheel is visible");
            check(battleMusicSong(battleMusicEventKind(outcome, -1), normal) ==
                      (outcome < 4 ? rouletteSongs[outcome] : normal),
                  "Android/HD Battle roulette first-visible-tick music matches all outcome branches");
            check(battleMusicSong(battleMusicEventKind(outcome, -1), normal, false) == normal,
                  "Dreamcast Battle keeps its regular music when the roulette wheel appears");
            check(battleMusicSong(battleMusicEventKind(-1, outcome), normal) ==
                      (outcome < 4 ? rouletteSongs[outcome] : normal),
                  "Android/HD Battle roulette music remains selected while its event task runs");
            check(battleMusicSong(battleMusicEventKind(-1, outcome), normal, false) == normal,
                  "Dreamcast Battle keeps its regular music throughout roulette events");
        }
        battleMusic.game.dreamcastRng = true;
        battleMusic.game.clock = 0;
        check(battleMusic.music() == 1,
              "Dreamcast Battle retains CD track 5/song 1 during the round");
        battleMusic.game.clock = battleMusic.game.roundFrames - 60 * 20;
        check(battleMusic.music() == 1,
              "Dreamcast Battle does not switch to Android urgent music at 30 seconds");
        battleMusic.mode = 4;
        battleMusic.drawFlag = 0;
        check(battleMusic.music() == 7,
              "Dreamcast Battle selects CD track 11/song 7 for the winning between-round result");
        battleMusic.drawFlag = 1;
        check(battleMusic.music() == 7,
              "Dreamcast Battle draw result follows the common track-11 result transition");
        battleMusic.mode = 5;
        battleMusic.intro = 120;
        battleMusic.sub5 = 1;
        battleMusic.cnt5 = 0;
        check(battleMusic.music() == 1,
              "Battle match-end keeps ordinary music during the 30-tick wait");
        battleMusic.tickBattle(app);
        check(battleMusic.sub5 == 2 && battleMusic.cnt5 == 0xb4 && battleMusic.music() == 1,
              "Battle match-end retains Dreamcast track 5/song 1 during the 180-tick wait");
        battleMusic.sub5 = 2;
        battleMusic.cnt5 = 0;
        battleMusic.tickBattle(app);
        check(battleMusic.sub5 == 3 && battleMusic.cnt5 == 0 && battleMusic.music() == 13,
              "Battle match-end selects Dreamcast track 17/song 13 after the 180-tick wait");
        dcCountdownCues.clear();
        battleMusic.sub5 = 3;
        battleMusic.cnt5 = 0x1f;
        battleMusic.tickBattle(app);
        check(dcCountdownCues == std::vector<std::pair<int, int>>{{battleMusic.game.clock, 21}},
              "Dreamcast Battle congratulations rocket cue 21 fires at tick 32");
        battleMusic.cnt5 = 0x3f;
        battleMusic.tickBattle(app);
        check(dcCountdownCues.size() == 2 && dcCountdownCues.back().second == 21,
              "Dreamcast Battle congratulations rocket cue 21 fires again at tick 64");
        battleMusic.cnt5 = 0xef;
        battleMusic.tickBattle(app);
        check(dcCountdownCues.size() == 3 && dcCountdownCues.back().second == 20 && battleMusic.congra,
              "Dreamcast Battle congratulations cue 20 fires with the banner at tick 240");
        dcCountdownCues.clear();
        battleMusic.back = false;
        battleMusic.tapped = true;
        battleMusic.tickBattle(app);
        check(battleMusic.back && dcCountdownCues.size() == 2 && dcCountdownCues[0].second == 3 &&
                  dcCountdownCues[1].second == 7,
              "Dreamcast Battle match-end input exits with cues 3 then 7");
        dcCountdownCues.clear();
        battleMusic.back = false;
        battleMusic.tapped = false;
        battleMusic.sub5 = 3;
        battleMusic.cnt5 = 0x538;
        battleMusic.tickBattle(app);
        check(battleMusic.back && dcCountdownCues.size() == 2 && dcCountdownCues[0].second == 3 &&
                  dcCountdownCues[1].second == 7,
              "Dreamcast Battle match-end timeout exits with cues 3 then 7");
    }
    if (ChallengeMode versus; versus.load(app.root, 4)) {
        const bool was = app.dcLook; app.dcLook = true; versus.begin(4);
        check(versus.cpuPointer(0).first < 0 && versus.cpuPointer(1).first >= 0 && versus.cpuPointer(2).first < 0 && versus.cpuPointer(3).first >= 0, "Cat soccer shows the pointers of its two computer players");
        versus.begin(3); check(versus.cpuPointer(1).first < 0, "100 mice has no computer pointer");
        versus.mouseCursor = false; versus.bgame.phase = ChallengeGame::Play; versus.cursorTrail.previous = {0.0f, 0.0f, true, false}; versus.tick(app);
        check(versus.cursorTrail.history[0].visible, "the pointer leaves a trail in Challenge, as in the original's mode 14");
        if (app.dcChallengeSelect.tex) check(app.hasDcChallengeScore(), "the versus stages have the disc's score panels");
        app.dcLook = was;
    }
    {
        const bool oldVibration = app.settings.vibration;
        app.vibrationPending = false;
        app.settings.vibration = true;
        PuzzleMode puzzle;
        check(puzzle.load(app.root, 0), "vibration puzzle load");
        puzzle.state = 2;
        puzzle.tick(app);
        check(app.vibrationPending, "Puzzle departure requests rumble");
        app.flushVibration();
        puzzle.tick(app);
        check(!app.vibrationPending, "Puzzle departure does not repeat on the next tick");
        ChallengeMode solo;
        check(solo.load(app.root, 0) && !solo.battle, "vibration solo Challenge load");
        solo.game.phase = ChallengeGame::Success;
        solo.tick(app);
        check(app.vibrationPending, "solo Challenge departure requests rumble");
        app.flushVibration();
        solo.tick(app);
        check(!app.vibrationPending, "solo Challenge departure requests only once");

        BattleMode four;
        check(four.load(app.root, 0, 1), "vibration Four Battle load");
        four.game.puku[0] = 1.5f; four.game.puku[1] = 1.02f;
        four.game.tick();
        check(std::fabs(four.game.puku[0] - 1.45f) < 1e-4f && four.game.puku[1] == 1.0f, "rockets shrink back after a mouse enters in every look");
        four.game.score.player[1] = 10;
        four.mode = 3;
        four.tickAfter(app);
        int open = 0, openCell = -1;
        for (int c = 0; c < kCols * kRows; ++c) if (!four.after.lids[(size_t)c].parked) { ++open; openCell = c; }
        check(open == 1 && openCell == four.game.sim.rocketPos[1][1] * kCols + four.game.sim.rocketPos[1][0], "only the winner's rocket lifts off when the clock stops");
        check(app.vibrationPending, "Four Battle winner departure requests rumble");
        app.flushVibration();
        four.endRound();
        check(four.rockets_.size() == 1 && four.rockets_[0].tx == 297.0f,
              "Four Battle rocket targets the result strip after timeout, clear of the score");
        check(!app.vibrationPending, "the result panels do not rumble again");
        four.intro = 120; four.mode = 5; four.sub5 = 3; four.cnt5 = 238;
        four.tickBattle(app);
        check(!app.vibrationPending, "no early congratulations rumble");
        four.tickBattle(app);
        check(app.vibrationPending && four.congra, "congratulations requests rumble with the banner");
        app.flushVibration();
        if (GbaEndingMode::available(app)) {   // the GBA's cat behind the sign
            SDL_Event tab{}; tab.type = SDL_KEYDOWN; tab.key.keysym.sym = SDLK_TAB;
            four.event(app, tab); check(four.signCat.count == 0, "the sign's cat waits until the sign has its size");
            for (int k = 0; k < 8; ++k) four.tickBattle(app);
            four.event(app, tab); check(four.signCat.count == 0x50 && !four.back, "Tab calls the cat behind the sign");
            for (int k = 0; k < 30; ++k) four.tickBattle(app); check(four.signCat.reach() == 1.0f, "the cat is out after 30 ticks");
            const int side = four.signCat.side; for (int k = 0; k < 20; ++k) four.tickBattle(app); check(four.signCat.reach() == 1.0f, "the cat stays 20 ticks");
            four.event(app, tab); check(four.signCat.count == 30 && four.signCat.side == side, "it does not start again before it is back");
            for (int k = 0; k < 30; ++k) four.tickBattle(app); check(four.signCat.count == 0 && four.congra, "the cat is back behind the sign");
            printf("passed: GBA cat behind the congratulations sign\n");
        }

        BattleMode battle;
        check(battle.load(app.root, 0, 1), "Team Battle result rocket load");
        battle.game.teamMode = true;
        battle.game.score.team[0] = 12;
        battle.game.score.team[1] = 30;
        battle.mode = 3;
        battle.tickAfter(app);
        battle.endRound();
        check(app.vibrationPending, "Team winner departure requests rumble");
        struct Motors { int calls = 0; Uint16 low = 0, high = 0; } motors;
        SDL_VirtualJoystickDesc desc{};
        desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        desc.naxes = SDL_CONTROLLER_AXIS_MAX; desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
        desc.userdata = &motors;
        desc.Rumble = [](void* data, Uint16 low, Uint16 high) {
            auto& out = *static_cast<Motors*>(data);
            ++out.calls; out.low = low; out.high = high;
            return 0;
        };
        const int index = SDL_JoystickAttachVirtualEx(&desc);
        check(index >= 0, "attach virtual rumble controller");
        OpenControllers rumblePads;
        rumblePads.add(index);
        auto* previousPads = app.pads;
        app.pads = &rumblePads;
        const bool look = std::exchange(app.dcLook, false);
        app.pads = nullptr; app.flushVibration(); app.pads = &rumblePads;   // the requests of the stages above
        app.requestVibration(1, 4); app.flushVibration();
        check(motors.calls == 0, "Mobile looks: a cat in a rocket does not rumble");
        app.dcLook = true; app.seatTeams = false; SDL_GameController* seats[4] = {nullptr, nullptr, rumblePads.devices.front(), nullptr};
        app.seatPads = seats; app.requestVibration(0, 4); app.flushVibration();
        check(motors.calls == 0, "Dreamcast look: another player's controller stays still");
        app.seatPads = seats; app.requestVibration(2, 2); app.requestVibration(2, 4); app.flushVibration();
        check(motors.calls == 1 && motors.low == 37448, "Dreamcast look: the player's controller, a cat at level 4");
        app.seatPads = seats; app.seatTeams = true; app.requestVibration(0, 2); app.flushVibration();
        check(motors.calls == 2 && motors.low == 18724, "Team Battle: both controllers of the side, a mouse at level 2");
        app.seatTeams = false; app.dcLook = false; motors = {};
        app.requestVibration();
        app.flushVibration();
        app.dcLook = look;
        check(!app.vibrationPending && motors.calls == 1 && motors.low == 0x8000 && motors.high == 0x8000,
              "coalesced departure reaches both virtual SDL motors");
        app.pads = previousPads;
        rumblePads.closeAll();
        if (index >= 0) SDL_JoystickDetachVirtual(index);
        const float expectedX = app.layF(0x3e8) + app.layF(0x3e4) +
            app.layF(0x30c + battle.winPoint * 0x14 + 0x64);
        check(battle.mode == 4 && battle.roundWinner == 1 && battle.rockets_.size() == 1 &&
              battle.rockets_[0].player == 5 && std::fabs(battle.rockets_[0].x - expectedX) < 0.001f &&
              battle.rockets_[0].y == 620.0f && battle.rockets_[0].tx == 340.0f,
              "Team Battle winner gets a result rocket in its team-colored icon lane");
        battle.intro = 120;
        for (int i = 0; i < 180; ++i) battle.tickBattle(app);
        check(battle.rockets_[0].state == 2,
              "Team Battle result rocket rises, pulses, then settles like the original result effect");
        BattleMode teamZero;
        check(teamZero.load(app.root, 0, 1), "Team Battle team-0 result load");
        teamZero.game.teamMode = true;
        teamZero.game.score.team[0] = 30;
        teamZero.game.score.team[1] = 12;
        app.settings.vibration = false;
        teamZero.mode = 3;
        teamZero.tickAfter(app);
        teamZero.endRound();
        check(!app.vibrationPending, "disabled vibration suppresses Team departure");
        app.settings.vibration = true;
        check(teamZero.rockets_.size() == 1 && teamZero.rockets_[0].player == 4 &&
              std::fabs(teamZero.rockets_[0].x - (app.layF(0x3e4) + app.layF(0x30c + teamZero.winPoint * 0x14))) < 0.001f,
              "Team Battle team-0 rocket uses its corresponding icon lane");
        BattleMode tie;
        check(tie.load(app.root, 0, 1), "Team Battle draw result load");
        tie.game.teamMode = true;
        tie.game.score.team[0] = tie.game.score.team[1] = 30;
        tie.mode = 3;
        tie.tickAfter(app);
        tie.endRound();
        check(!app.vibrationPending, "draw has no departure rumble");
        app.settings.vibration = oldVibration;
        check(tie.drawFlag == 1 && tie.rockets_.empty(),
              "Team Battle draw does not launch a winner rocket");
    }
    {
        BattleMode battle;
        app.settings.battleTime = 2;
        ccrSetEnv("CCR_MINUTES", "1", 1);
        check(battle.load(app.root, 0, 1), "Battle load with timer override");
        battle.dcProjection = true;
        battle.field = dcBattleField;
        battle.game.cpu[1].cx = 5;
        battle.game.cpu[1].cy = 6;
        check(battle.cursorCell(1) == std::pair<int, int>{5, 6},
              "Dreamcast Battle CPU cursor follows its AI cell");
        battle.game.gbaCpu = true;
        battle.game.gbaEnv.curx[1] = 16;
        battle.game.gbaEnv.cury[1] = 10;
        check(battle.cursorCell(1) == std::pair<int, int>{7, 4},
              "Dreamcast Battle GBA CPU cursor follows its ROM cell");
        battle.game.gbaCpu = false;
        battle.dcProjection = true;
        check(!battle.unassignedPads.empty(), "Battle adopts an already-connected controller");
        const auto instance = SDL_JoystickInstanceID(
            SDL_GameControllerGetJoystick(battle.unassignedPads.front()));
        SDL_Event join{};
        join.type = SDL_CONTROLLERBUTTONDOWN;
        join.cbutton.which = instance;
        join.cbutton.button = SDL_CONTROLLER_BUTTON_A;
        battle.event(app, join);
        check(battle.pads[0] != nullptr,
              "Battle assigns an adopted controller on press-to-join");
        join.cbutton.button = app.padMap.pause;
        battle.event(app, join);
        check(battle.paused, "Dreamcast Battle Start pauses during the round intro");
        const int introFrame = battle.game.sim.now;
        const int introTicks = battle.intro;
        const int skyAtPause = battle.skyPasses;
        battle.tick(app);
        check(battle.game.sim.now == introFrame && battle.intro == introTicks &&
                  battle.skyPasses == skyAtPause,
              "Battle Start pause freezes the round intro, simulation, and sky task");
        battle.event(app, join);
        check(!battle.paused, "Dreamcast Battle Start resumes the round intro");
        battle.tick(app);
        check(battle.skyPasses == skyAtPause + 1,
              "Dreamcast Battle sky task advances once per active frame after resume");
        join.cbutton.button = app.padMap.pause;
        battle.event(app, join);
        check(battle.paused && !battle.pauseQuit, "Dreamcast Battle pause menu opens with Resume selected");
        SDL_Event repeatedKey{};
        repeatedKey.type = SDL_KEYDOWN;
        repeatedKey.key.repeat = 1;
        repeatedKey.key.keysym.sym = SDLK_RIGHT;
        battle.event(app, repeatedKey);
        check(battle.paused && !battle.pauseQuit,
              "Dreamcast Battle pause ignores OS key-repeat navigation");
        repeatedKey.key.keysym.sym = SDLK_RETURN;
        battle.event(app, repeatedKey);
        check(battle.paused && !battle.pauseQuit,
              "Dreamcast Battle pause ignores repeated accept keys");
        join.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
        battle.event(app, join);
        check(battle.paused && battle.pauseQuit, "Dreamcast Battle horizontal input selects Quit");
        join.cbutton.button = SDL_CONTROLLER_BUTTON_B;
        battle.event(app, join);
        join.cbutton.button = SDL_CONTROLLER_BUTTON_Y;
        battle.event(app, join);
        check(battle.paused && battle.pauseQuit, "Dreamcast Battle pause ignores B and Y");
        join.cbutton.button = SDL_CONTROLLER_BUTTON_A;
        battle.event(app, join);
        check(!battle.paused && battle.quitToStages && std::string(battle.next()) == "DC_BATTLE_STAGES" && !battle.quitToStages,
              "Dreamcast Battle A accepts Quit and routes to Stage Select");
        battle.game.teamMode = true;
        join.cbutton.button = app.padMap.pause;
        battle.event(app, join);
        join.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
        battle.event(app, join);
        join.cbutton.button = SDL_CONTROLLER_BUTTON_A;
        battle.event(app, join);
        check(!battle.paused && battle.quitToStages && std::string(battle.next()) == "DC_BATTLE_STAGES" && !battle.quitToStages,
              "Dreamcast Team Battle shares pause selection and Quit routing to Stage Select");
        battle.game.teamMode = false;
        join.cbutton.button = app.padMap.pause;
        battle.event(app, join);
        check(battle.paused && !battle.pauseQuit, "Dreamcast Battle pause can be reopened with Resume selected");
        battle.event(app, join);
        check(!battle.paused, "Dreamcast Battle Start accepts Resume");
        battle.dcProjection = false;
        battle.intro = 120;
        {   // Dreamcast phrase task 0x8c0565e0 (L/R taunts): held frames pick the phrase, release requests cue 29 + phrase + 22 x player and spawns balloon 0x8c056ba4
            std::vector<int> cues; auto oldSfx = battle.game.sfx; const bool oldRng = battle.game.dreamcastRng, oldLook = app.dcLook, oldOver = battle.game.over, oldTeam = battle.game.teamMode;
            battle.game.sfx = [&](int id) { cues.push_back(id); }; battle.game.dreamcastRng = true; app.dcLook = true; battle.game.over = false; battle.game.teamMode = false;
            battle.restart(); battle.intro = 120; battle.banners.clear(); const int oldLv0 = battle.lv[0]; battle.lv[0] = -1; cues.clear();   // restart requests the round-start cue 5 (0x8c027ada)
            SDL_Event trigger{}; trigger.type = SDL_CONTROLLERAXISMOTION; trigger.caxis.which = instance;
            trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERRIGHT; trigger.caxis.value = 20000; battle.event(app, trigger);
            for (int i = 0; i < 45; ++i) battle.phraseTick(app);
            check(battle.phrases[0].countR == 45 && battle.phrases[0].held == 1 && battle.phrases[0].x == 142.0f && battle.phrases[0].y == 354.0f && cues.empty() && battle.banners.empty(),
                  "held Battle R shows phrase counter / 30 at (142 + 120p, 354) with no cue and no time banner");
            trigger.caxis.value = 0; battle.event(app, trigger); battle.phraseTick(app);
            check(cues.size() == 1 && cues.back() == 30 && battle.phraseBalloons.size() == 1 && battle.phraseBalloons[0].index == 1 && battle.phraseBalloons[0].t == 0 &&
                  battle.phrases[0].age == 0.0f && battle.phrases[0].held == -1,
                  "releasing R after 40 passes requests cue 29 + 1 and spawns the balloon (first drawn next pass)");
            trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERLEFT; trigger.caxis.value = 20000; battle.event(app, trigger); battle.phraseTick(app);
            trigger.caxis.value = 0; battle.event(app, trigger); battle.phraseTick(app);
            check(cues.size() == 1 && battle.phrases[0].countL == 1, "a release within 40 passes of the last phrase is silent");
            for (int i = 0; i < 39; ++i) battle.phraseTick(app);   // t = 2 after the L press and release passes
            check(battle.phraseBalloons.size() == 1 && battle.phraseBalloons[0].t == 41, "the balloon lives 41 passes");
            battle.phraseTick(app);
            check(battle.phraseBalloons.empty(), "the balloon is deleted after the pass where t > 40");
            battle.phrases[0].countL = 30; trigger.caxis.value = 20000; battle.event(app, trigger); battle.phraseTick(app);
            trigger.caxis.value = 0; battle.event(app, trigger); battle.phraseTick(app);
            check(cues.size() == 2 && cues.back() == 29 + 12, "L phrases are 11 + counter / 30");
            battle.phrases[0].countR = 329; trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERRIGHT; trigger.caxis.value = 20000; battle.event(app, trigger); battle.phraseTick(app);
            check(battle.phrases[0].countR == 0 && battle.phrases[0].held == 10, "the R counter wraps at 330");
            battle.game.teamMode = true; battle.phraseTick(app); battle.lv[1] = -1;
            check(battle.phrases[0].x == 139.0f && battle.phrases[0].y == 354.0f, "Team Battle places player 1's phrase at (139, 354)");
            battle.game.over = true; battle.phraseTick(app);
            check(battle.phrases[0].x == 60.0f && battle.phrases[0].y == 300.0f, "after time-out the phrase uses table 0x8c083474");
            trigger.caxis.value = 0; battle.event(app, trigger); battle.phraseTick(app);
            battle.lv[0] = oldLv0; battle.game.sfx = oldSfx; battle.game.dreamcastRng = oldRng; app.dcLook = oldLook; battle.game.over = oldOver; battle.game.teamMode = oldTeam;
            battle.restart(); battle.intro = 120;
        }
        bool freeCellFound = false;
        for (int y = 0; y < kRows && !freeCellFound; ++y) for (int x = 0; x < kCols; ++x) {
            if (!(battle.game.sim.coll[y][x] & (kRocket | kHole | kArrow | kGenerator))) {
                battle.curX[0] = x;
                battle.curY[0] = y;
                freeCellFound = true;
                break;
            }
        }
        check(freeCellFound, "Battle stage has a free arrow cell");
        join.cbutton.button = app.padMap.arrow[0];
        battle.event(app, join);
        check(std::any_of(battle.game.sim.arrows.begin(), battle.game.sim.arrows.end(),
                          [](const auto& arrow) { return arrow.live && arrow.owner == 0; }),
              "joined Battle controller places an arrow");
        join.cbutton.button = app.padMap.pause;
        battle.event(app, join);
        check(battle.paused, "assigned Battle controller pauses the round");
        const int frozenFrame = battle.game.sim.now;
        battle.tick(app);
        check(battle.game.sim.now == frozenFrame, "Battle simulation stays frozen while paused");
        size_t arrowCount = std::count_if(battle.game.sim.arrows.begin(), battle.game.sim.arrows.end(),
                                          [](const auto& arrow) { return arrow.live; });
        bool secondCellFound = false;
        for (int y = 0; y < kRows && !secondCellFound; ++y) for (int x = 0; x < kCols; ++x) {
            if ((x != battle.curX[0] || y != battle.curY[0]) &&
                !(battle.game.sim.coll[y][x] & (kRocket | kHole | kArrow | kGenerator))) {
                battle.curX[0] = x; battle.curY[0] = y; secondCellFound = true; break;
            }
        }
        check(secondCellFound, "Battle has another free cell while paused");
        join.cbutton.button = app.padMap.arrow[1];
        battle.event(app, join);
        check(std::count_if(battle.game.sim.arrows.begin(), battle.game.sim.arrows.end(),
                            [](const auto& arrow) { return arrow.live; }) == arrowCount,
              "paused Battle rejects controller arrow placement");
        join.cbutton.button = app.padMap.pause;
        battle.event(app, join);
        check(!battle.paused, "assigned Battle controller resumes the round");
        battle.tick(app);
        check(battle.game.sim.now > frozenFrame, "Battle simulation advances after controller resume");
        const int skyBeforeRestart = battle.skyPasses;
        battle.togglePause(app);
        SDL_Event restart{};
        restart.type = SDL_KEYDOWN;
        restart.key.keysym.sym = SDLK_r;
        battle.event(app, restart);
        check(!battle.paused && battle.game.frame == 0 && battle.skyPasses == skyBeforeRestart,
              "restarting a paused Battle preserves the live sky-task phase");
        check(battle.game.roundFrames == 3600, "explicit timer overrides saved settings");
        check(battle.game.baseScale == 1.0f &&
              battle.game.generatorParams.pSpecial2 == GenParams{}.pSpecial2 &&
              !battle.game.rotateOwn,
              "default Dreamcast Battle options apply");
        // An absent environment variable uses the saved duration and the other 4P/Team settings.
#ifdef _WIN32
        _putenv_s("CCR_MINUTES", "");
#else
        unsetenv("CCR_MINUTES");
#endif
        app.settings.battleSpeed = 5;
        // Board 0, seed 1, identical normal mouse at the centre. Check actual
        // displacement on the first active frame as well as the menu scale.
        BattleMode trial;
        for (const char* field : {"mobile", "gba", "dreamcast"}) {
            app.settings.battleField = field;
            check(trial.load(app.root, 0, 1), "speed comparison battle loads");
            auto& sim = trial.game.sim;
            check(sim.gbaCells == (app.settings.battleField == "gba"), "only GBA snaps to the next cell");
            const auto index = sim.ents.size();
            sim.spawn(true, 0, 5, 4, East);
            const auto initial = sim.ents[index];
            trial.game.tick();
            const auto& moved = sim.ents[index];
            const float step = std::abs(moved.x - initial.x) + std::abs(moved.z - initial.z);
            const float expected = app.settings.battleField == "gba" ? 1025.f * 15 / 4096 :
                                   app.settings.battleField == "mobile" ? 3.f : 6.f;
            check(std::abs(step - expected) < 0.0001f, "fastest Battle field changes actual mouse travel");
            trial.restart();
            check(std::abs(sim.mouseSpeed - expected) < 0.0001f, "field speed survives round restart");
        }
        app.settings.battleField = "dreamcast";
        app.settings.battleMice = 1;
        app.settings.battleArrow = 1;
        check(battle.load(app.root, 0, 1), "Battle load with saved options");
        check(battle.game.roundFrames == 7200, "saved duration applies without override");
        check(battle.game.baseScale == 4.0f &&
              battle.game.generatorParams.pSpecial2 == GenParams{}.pSpecial2 * 5.0f &&
              battle.game.rotateOwn,
              "saved speed, high-mouse frequency, and arrow reset apply");
        auto findFreeArrowCell = [&](int avoidX, int avoidY, int& x, int& y) {
            for (int row = 0; row < kRows; ++row) for (int col = 0; col < kCols; ++col) {
                if ((col != avoidX || row != avoidY) &&
                    !(battle.game.sim.coll[row][col] & (kRocket | kHole | kArrow | kGenerator))) {
                    x = col; y = row; return true;
                }
            }
            return false;
        };
        int ownX = -1, ownY = -1, otherX = -1, otherY = -1;
        check(findFreeArrowCell(-1, -1, ownX, ownY), "Arrow reset test finds a free cell");
        check(battle.game.placeArrow(0, ownX, ownY, 0), "Arrow reset test places the player's panel");
        battle.game.tick(); // Original arrow tasks register collision on the following tick.
        battle.game.rotateOwn = false;
        check(!battle.game.placeArrow(0, ownX, ownY, 1),
              "Arrow reset Off refuses to rewrite the player's existing panel");
        battle.game.rotateOwn = true;
        check(battle.game.placeArrow(0, ownX, ownY, 1),
              "Arrow reset On rewrites the player's existing panel direction");
        check(std::count_if(battle.game.sim.arrows.begin(), battle.game.sim.arrows.end(),
                            [&](const auto& arrow) { return arrow.live && arrow.owner == 0; }) == 1 &&
              battle.game.sim.arrows.back().dir == 1,
              "Arrow reset reuses the panel rather than adding another slot");
        check(findFreeArrowCell(ownX, ownY, otherX, otherY), "Arrow reset test finds another free cell");
        check(battle.game.placeArrow(1, otherX, otherY, 2), "Arrow reset test places another player's panel");
        battle.game.tick();
        check(!battle.game.placeArrow(0, otherX, otherY, 3),
              "Arrow reset cannot rewrite another player's panel");

        // Control Method meaningfulness gate: Pro, Rotate A/B and A + D-pad produce distinct placements from identical button presses.
        auto runControlCase = [&](const std::string& method) -> std::pair<int, int> {
            app.settings.controlMethod = method;
            battle.game.rotateOwn = true;
            const int d1 = gbaControlPlaceDir(method, app.padMap, SDL_CONTROLLER_BUTTON_A, false, -1);
            const int d2 = gbaControlPlaceDir(method, app.padMap, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, true, d1);
            return {d1, d2};
        };
        const auto proDirs = runControlCase("pro");
        const auto rotDirs = runControlCase("rotate");
        const auto dpadDirs = runControlCase("dpad");
        check(proDirs.first == 0 && proDirs.second == -1, "Control Method Pro: A places Down, D-pad does not place");
        check(rotDirs.first == 2 && rotDirs.second == -1, "Control Method Rotate A/B: A starts North");
        check(dpadDirs.first == -1 && dpadDirs.second == 3, "Control Method A + D-pad: A alone does not place, A+Right places East");
        app.settings.controlMethod = "pro";

        // Puzzle Edit de/fr/es keyboard layouts (1ST_READ.BIN 0x8c0cc438 / 0x8c0cc9ac / 0x8c0ccf38; lang: 0=en, 1=fr, 3=de, 4=es).
        check(DcEditMode::kbTypedRow(0, 0, 0)[0] == '`' &&
              (unsigned char)DcEditMode::kbTypedRow(1, 0, 0)[2] == 0xe9 &&
              (unsigned char)DcEditMode::kbTypedRow(3, 0, 0)[11] == 0xdf &&
              (unsigned char)DcEditMode::kbTypedRow(4, 0, 0)[0] == 0xba &&
              (unsigned char)DcEditMode::kbTypedRow(4, 0, 2)[12] == 0xd1 &&
              (unsigned char)DcEditMode::kbTypedRow(3, 2, 1)[15] == 0xa2 &&
              (unsigned char)DcEditMode::kbTypedRow(1, 2, 1)[15] == 0xa4,
              "Puzzle Edit en/fr/de/es keyboards match 1ST_READ.BIN Latin-1 tables");

        // Puzzle Edit Japanese kana entry (1ST_READ.BIN 0x8c0c8510 hiragana, 0x8c0c85b5 katakana, 0x8c0c865a ASCII).
        check(DcEditMode::kbSjisKey(5, 1, 0, 0) == 0x82a0 &&
              DcEditMode::kbSjisKey(5, 1, 2, 9) == 0x82f1 &&
              DcEditMode::kbSjisKey(5, 2, 0, 0) == 0x8341 &&
              DcEditMode::kbSjisKey(5, 2, 2, 9) == 0x8393 &&
              DcEditMode::kbSjisKey(5, 0, 0, 0) == 0 &&
              DcEditMode::kbTypedRow(5, 0, 0)[0] == '1',
              "Puzzle Edit Japanese kana pages match 1ST_READ.BIN Shift-JIS tables");
        {
            DcEditMode jaEdit;
            jaEdit.titleInput.clear();
            jaEdit.titleCursor = 0;
            jaEdit.kbPutSjis(0x82a0);
            jaEdit.kbPutSjis(0x8341);
            check(jaEdit.titleInput.size() == 4 && jaEdit.titleCursor == 4 &&
                  (unsigned char)jaEdit.titleInput[0] == 0x82 && (unsigned char)jaEdit.titleInput[1] == 0xa0 &&
                  (unsigned char)jaEdit.titleInput[2] == 0x83 && (unsigned char)jaEdit.titleInput[3] == 0x41,
                  "Puzzle Edit kbPutSjis inserts 2-byte Shift-JIS kana");
            jaEdit.kbBackspace();
            check(jaEdit.titleInput.size() == 2 && jaEdit.titleCursor == 2,
                  "Puzzle Edit kbBackspace removes a full 2-byte Shift-JIS character");
            jaEdit.titleInput.assign(19, 'a');
            jaEdit.titleCursor = 19;
            jaEdit.kbPutSjis(0x82a0);
            check(jaEdit.titleInput.size() == 19,
                  "Puzzle Edit kbPutSjis respects the 20-byte comment cap");
        }

        // Rule Set preset (docs/combine.md §4): Dreamcast -> Mobile -> GBA -> Custom on single-row edit.
        const Settings savedRules = app.settings;
        applyRuleSet(app.settings, "dreamcast");
        check(ruleSetName(app.settings) == "dreamcast", "Rule Set starts at Dreamcast");
        app.portSettingChange(App::PortRuleSet, 1);
        check(ruleSetName(app.settings) == "mobile" && app.settings.battleField == "mobile",
              "Rule Set cycles Dreamcast -> Mobile");
        if (app.gbaRomInstalled()) {
        app.portSettingChange(App::PortRuleSet, 1);
        check(app.settings.cpuStyle == "gba" && app.settings.battleField == "gba" &&
              app.settings.battleNextBoard == "random" && app.settings.battleCats == "gba",
              "Rule Set cycles Mobile -> GBA");
        app.portSettingChange(App::PortBattleCats, 1);
        check(ruleSetName(app.settings) == "custom",
              "Rule Set switches to Custom when a single rule row changes");
        }
        app.settings = savedRules;
        app.saveSettings();

        // Unlockables & Unlock All cross-check: costumes (Chao/Pian), puzzle groups 0..3, tutorial gate, Challenge stage 25.
        {
            const bool savedUnlock = app.settings.unlockAll;
            const uint32_t savedClr[4] = {app.clr[0], app.clr[1], app.clr[2], app.clr[3]};
            const uint32_t savedTut = app.tutDone;
            const uint32_t savedChal = app.challengeMask;
            const bool savedClrLoaded = app.clrLoaded, savedChalLoaded = app.challengeMaskLoaded;
            app.clrLoaded = true; app.challengeMaskLoaded = true;
            memset(app.clr, 0, sizeof app.clr); app.tutDone = 0; app.challengeMask = 0;
            app.settings.unlockAll = false;
            HdChallengeSelectMode cs; cs.progress.mask = 0;
            check(app.dcAvailableCharacterStyles() == std::vector<int>({0}) && app.maxStage() == 0 &&
                  !app.isTutorialCleared() && !cs.finalAvailable(),
                  "Locked state: only Normal costume, puzzle group 0, tutorial gate, and Challenge stage 25 locked");
            app.settings.unlockAll = true;
            check(app.dcAvailableCharacterStyles() == std::vector<int>({0, 1, 2}) && app.maxStage() == 3 &&
                  app.isTutorialCleared() && cs.finalAvailable(),
                  "Unlock All opens Chao/Pian costumes, all 4 puzzle groups, tutorial gate, and Challenge stage 25");
            app.settings.unlockAll = savedUnlock;
            memcpy(app.clr, savedClr, sizeof app.clr); app.tutDone = savedTut; app.challengeMask = savedChal;
            app.clrLoaded = savedClrLoaded; app.challengeMaskLoaded = savedChalLoaded;
        }

        // Challenge clear variants (types 0, 2, 3) and End stage (cur == 24) -> Chao costume & Next wrap.
        {
            const bool savedTestRun = app.testRun;
            const bool savedGba = gChallengeGba;
            const uint32_t savedChal = app.challengeMask;
            const bool savedChalLoaded = app.challengeMaskLoaded;
            const bool savedUnlock = app.settings.unlockAll;
            app.testRun = true;
            gChallengeGba = false;
            app.settings.unlockAll = false;
            ChallengeMode ch;
            check(ch.load(app.root, 0), "ChallengeMode loads 25 stages");
            ch.saveResult(app);
            check((app.challengeMask & 1u) != 0 && !ch.finalChallengeComplete,
                  "Challenge stage 0 saveResult sets bit 0 without finalChallengeComplete");
            ch.begin(2); ch.saveResult(app);
            check((app.challengeMask & (1u << 2)) != 0,
                  "Challenge type-2 stage saveResult sets bit 2");
            ch.begin(3);
            check(ch.battle && ChallengeBattleGame::supports(3),
                  "Challenge type-3 stage runs on ChallengeBattleGame");
            ch.saveResult(app);
            check((app.challengeMask & (1u << 3)) != 0,
                  "Challenge type-3 stage saveResult sets bit 3");
            app.challengeMask = 0xffffffu; app.challengeMaskLoaded = true;
            ch.begin(24);
            ch.saveResult(app);
            check(ch.finalChallengeComplete && (app.challengeMask & 0x1ffffffu) == 0x1ffffffu &&
                  app.dcCostumeUnlocked(1),
                  "Challenge End stage (24) completes 25-bit mask and unlocks Chao costume");
            app.challengeMask = 0; app.challengeMaskLoaded = true;
            ch.begin(23);
            ch.nextStageRequested = true;
            ch.tick(app);
            check(ch.cur == 0, "Challenge Next from stage 23 wraps to 0 when stage 24 is locked");
            app.challengeMask = 0xffffffu; app.challengeMaskLoaded = true;
            ch.begin(23);
            ch.nextStageRequested = true;
            ch.tick(app);
            check(ch.cur == 24, "Challenge Next from stage 23 enters End stage 24 when 0..23 cleared");
            ch.nextStageRequested = true;
            ch.tick(app);
            check(ch.cur == 0, "Challenge Next from End stage 24 wraps to 0");
            app.testRun = savedTestRun;
            gChallengeGba = savedGba;
            app.challengeMask = savedChal;
            app.challengeMaskLoaded = savedChalLoaded;
            app.settings.unlockAll = savedUnlock;
        }
        {
            const std::vector<float> savedCphase = app.cphase;
            const std::vector<float> savedCphasePrev = app.cphasePrev;
            const uint32_t savedSampleTime = app.cphaseSampleTime;
            DcEditMode edit;
            edit.st.tiles[1] = T_CatS;
            edit.sim.load(edit.st);
            app.cphase.clear(); app.cphasePrev.clear();
            edit.tick(app);
            check(!app.cphase.empty() && app.cphase[0] > 0.0f,
                  "DcEditMode advances cat walk phase on editor board");
            const float editorPhase = app.cphase[0];
            edit.slotUsed[0] = true;
            edit.slotPuzzle[0] = edit.currentPuzzle(1);
            edit.slotPuzzle[0].title = "`";
            edit.fileScreen = 7;
            edit.slotCursor = 0;
            edit.tick(app);
            check(!app.cphase.empty() && app.cphase[0] > editorPhase &&
                  edit.slotPuzzle[0].title[0] == 0x60,
                  "DcEditMode advances cat walk phase on file preview and preserves comment byte 0x60");
            app.cphase = savedCphase;
            app.cphasePrev = savedCphasePrev;
            app.cphaseSampleTime = savedSampleTime;
        }
        {
            DcBattleSetupMode setup;
            auto pressKey = [&](SDL_Keycode sym) {
                SDL_Event ev{}; ev.type = SDL_KEYDOWN; ev.key.keysym.sym = sym;
                setup.event(app, ev);
            };
            setup.at[0] = 5; setup.type[1] = 1;
            pressKey(SDLK_RETURN);
            check(setup.list[0] && setup.type[1] == 1, "A on Computer opens its list at the type it has (0x8c0255ac)");
            pressKey(SDLK_DOWN);
            check(setup.type[1] == 2 && !setup.human[1], "the list changes the type as it moves");
            for (int i = 0; i < 5; ++i) pressKey(SDLK_DOWN);
            check(setup.type[1] == 5, "the list stops at None"); for (int i = 0; i < 9; ++i) pressKey(SDLK_UP); check(setup.type[1] == 0, "and at Weak");
            pressKey(SDLK_DOWN); pressKey(SDLK_ESCAPE);
            check(!setup.list[0] && setup.type[1] == 1 && !setup.leave, "B closes the list and keeps the type, as in the original");
            pressKey(SDLK_UP); pressKey(SDLK_UP); check(setup.at[0] == 1, "up from Human stays"); pressKey(SDLK_LEFT); pressKey(SDLK_LEFT); check(setup.at[0] == 3, "left from the first plate goes to the row's last");
            pressKey(SDLK_RIGHT); check(setup.at[0] == 4, "right from the last Human goes to the first Computer"); pressKey(SDLK_RETURN);
            check(setup.human[0] && !setup.list[0], "the last person cannot become a computer");
            { DcBattleSetupMode again; again.recall(app); check(again.at[0] == 4 && again.type[1] == 1, "Select Players is found as it was left"); app.battleSetup = {}; }
            setup.phase = 1; setup.stage = 24;
            {   // back from a match: Battle's own Stage Select with the setup as it was (original mode 7), and a cursor that runs on through the numbers (0x8c023af6)
                DcBattleSetupMode again; App::BattleReturn r; r.set = r.team = true; r.stage = 0; r.points = 4; r.human[1] = true; r.type[2] = 3; again.resume(r);
                check(again.phase == 1 && again.team && again.stage == 0 && again.points == 4 && again.level(1) == -1 && again.level(2) == 3, "Dreamcast Battle returns to its own Stage Select with the same setup");
                auto press = [&](SDL_Keycode k) { SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.keysym.sym = k; again.event(app, e); return again.stage; };
                check(press(SDLK_LEFT) == 24 && press(SDLK_RIGHT) == 0 && press(SDLK_UP) == 20 && press(SDLK_LEFT) == 19 && press(SDLK_RIGHT) == 20 && press(SDLK_DOWN) == 0, "Dreamcast Battle Stage Select runs on through the numbers");
            }
            check(setup.chosenStage(29) == 5, "DcBattleSetupMode stage '?' chooses seed % 24");
            if (DcBattleSetupMode::available(app) && setup.load(app)) setup.draw(app, 1.0f);
        }
        for (bool grid : {false, true}) {
            // Exercise both the fallback bars and the iPad grid (handleInput 0x246c8).
            Sheet panel = std::move(app.ssPanel), cells = std::move(app.ssCells), bubble = std::move(app.ssBubble);
            auto mouse = app.imgCache.extract(0x35);
            app.ssPanel = {}; app.ssCells = {}; app.ssBubble = {};
            if (grid) {
                const std::string base = app.root + "/ret_all/";
                check(app.loadSheet(base + "hd_ss_panel", app.ssPanel) &&
                      app.loadSheet(base + "hd_ss_cells", app.ssCells) &&
                      app.loadSheet(base + "hd_ss_bubble", app.ssBubble) &&
                      app.loadSheet(base + "img/hd_53", app.imgCache[0x35]), "Load iPad Costumes art");
            }
            check(OptionsMode::cells(app) == grid, "Costumes uses the requested input layout");
            const int savedStyle = app.settings.characterStyle;
            const bool savedUnlock = app.settings.unlockAll;
            const uint32_t savedChal = app.challengeMask;
            const bool savedChalLoaded = app.challengeMaskLoaded;
            const auto savedBarsBox = app.mnBars.box;
            const auto savedArrowsSz = app.ssArrows.sz;
            if (app.mnBars.box.empty()) app.mnBars.box.push_back({400, 60});
            if (app.ssArrows.sz.empty()) app.ssArrows.sz.push_back({80, 80});
            OptionsMode opt;
            opt.phase = 0x12;
            opt.sel = 4;
            auto click = [&](float lx, float ly) {
                SDL_Event ev{}; ev.type = SDL_MOUSEBUTTONDOWN; ev.button.button = SDL_BUTTON_LEFT;
                ev.button.x = (int)lx; ev.button.y = (int)ly;
                opt.event(app, ev);
            };
            click(OptionsMode::px[4] + 20.0f, OptionsMode::py[4] + 10.0f);
            check(opt.sub == 4, "OptionsMode Costumes opens sub 4");
            if (grid) {
                // HD HelpOptionsScreen, five updates of 16384 us, back, then open again.
                for (int frame = 1; frame <= 5; ++frame) {
                    opt.tick(app);
                    check(opt.pose == (frame < 3 ? 0 : 1), "Costumes preview takes its first step on update three");
                }
                click(10.0f, 750.0f);
                for (int tap = 0; tap < 2; ++tap) click(600, 555);
                check(opt.sub == 4 && opt.pose == 0 && opt.anim == 0, "Reopening Costumes restarts the running mouse");
            }
            app.settings.unlockAll = false;
            app.challengeMask = 0; app.challengeMaskLoaded = true;
            app.settings.characterStyle = 0;
            opt.sel = 1;
            const int extra = (int)app.costumeSkins().size();
            const auto bar = [&](int i) { if (OptionsMode::cells(app)) { const SDL_Rect r = OptionsMode::cell(i); click((float)r.x + 20.0f, (float)r.y + 10.0f); } else click((float)opt.barX(i, extra) + 20.0f, (float)opt.barY(i, extra) + 10.0f); };
            bar(2);
            check(app.settings.characterStyle == 0, "Locked Chao costume does not equip");
            app.settings.unlockAll = true;
            bar(2);
            check(app.settings.characterStyle == 1, "Unlocked Chao costume equips from Costumes sub");
            click(10.0f, 750.0f);
            check(opt.sub == 0 && opt.sel == 0, "Costumes back arrow returns to Options main list");
            const std::string savedDlc = app.settings.dlcSkin;
            opt.sub = 4; opt.sel = 3;
            bar(3);
            check(app.settings.dlcSkin == "Cartoony" && app.settings.characterStyle == 0,
                  "OptionsMode Costumes selects Cartoony DLC skin");
            opt.sel = 0;
            bar(0);
            check(app.settings.dlcSkin.empty(), "Default costume clears dlcSkin");
            if (grid) {
                SDL_Event right{}; right.type = SDL_KEYDOWN; right.key.keysym.sym = SDLK_RIGHT;
                opt.event(app, right);
                check(opt.sel == 1 && app.settings.characterStyle == 2, "Costumes: the next cell is Pian, worn at once");
                bar(3 + extra);
                check(opt.sel == 1 && !opt.charEdit, "Costumes: no number after the costumes, and no way into Character Edit");
                opt.sel = 2 + extra; opt.event(app, right);
                check(opt.sel == 2 + extra, "Costumes: the keys stop at the last costume");
                opt.charEdit = true;
            } else { opt.sel = 3 + extra; bar(3 + extra); }
            const char* to = opt.next();
            check(to && std::string(to) == "GBA_CHAR_EDIT", "Costume rows end with Character Edit");
            { OptionsMode back; app.optionsAt = {4, 3 + extra}; back.reopen(app); check(back.sub == 4 && back.sel == (grid ? OptionsMode::equippedCostume(app) : 3 + extra) && app.optionsAt.page < 0, "Character Edit returns to its place in Costumes");
              OptionsMode set; app.optionsAt = {3, App::PortCharEdit}; set.reopen(app); check(set.sub == 3 && set.sel == App::PortCharEdit && set.page == OptionsMode::pageOf(App::PortCharEdit), "and to its row in the settings");
              DcOptionsMode disc; app.optionsAt = {DcOptionsMode::kPortPage, App::PortCharEdit}; disc.reopen(app); check(disc.page == DcOptionsMode::kPortPage && disc.portRow == App::PortCharEdit, "in the Dreamcast Options too");
              OptionsMode fresh; fresh.reopen(app); check(fresh.sub == 0 && fresh.sel == 0, "Options otherwise opens on its first row"); }
            app.settings.dlcSkin = "UFOCow";
            check(OptionsMode::equippedCostume(app) >= 3, "Costumes opens on the costume in use");
            app.settings.dlcSkin = savedDlc;
            app.mnBars.box = savedBarsBox;
            app.ssArrows.sz = savedArrowsSz;
            app.settings.characterStyle = savedStyle;
            app.settings.unlockAll = savedUnlock;
            app.challengeMask = savedChal;
            app.challengeMaskLoaded = savedChalLoaded;
            app.freeSheet(app.ssPanel); app.freeSheet(app.ssCells); app.freeSheet(app.ssBubble);
            app.ssPanel = std::move(panel); app.ssCells = std::move(cells); app.ssBubble = std::move(bubble);
            app.freeSheet(app.imgCache[0x35]); app.imgCache.erase(0x35);
            if (!mouse.empty()) app.imgCache.insert(std::move(mouse));
        }
        {   // every unlock of the original games, earned by clears that are written to disk and read back by a new start
            namespace fs = std::filesystem; const fs::path dir = testTemp() / "ccr_unlock_test"; fs::remove_all(dir); fs::create_directories(dir); App* const was = gApp; const bool gbaSet = gChallengeGba; gChallengeGba = false;
            auto fresh = [&](auto&& what) { App one; one.headless = one.menuOk = true; one.root = app.root; one.saveDir = dir.string(); one.settings.unlockAll = false; gApp = &one; what(one); gApp = was; };
            auto lastStage = [&](App& one) { ChallengeSelectMode disc; HdChallengeSelectMode mobile; disc.progress = mobile.progress = ChallengeMode::loadSave(one.challengeSavePath()); check(disc.finalUnlocked() == mobile.finalAvailable(), "Both looks open Challenge stage 25 together"); return disc.finalUnlocked(); };
            using Styles = std::vector<int>;
            fresh([&](App& one) { check(one.maxStage() == 0 && !one.isTutorialCleared() && !lastStage(one) && !one.downloadCornerOpen() && one.dcAvailableCharacterStyles() == Styles({0}), "A new save starts with everything locked");
                one.settings.unlockAll = true; check(one.maxStage() == 3 && one.isTutorialCleared() && lastStage(one) && one.downloadCornerOpen() && one.dcAvailableCharacterStyles() == Styles({0, 1, 2}), "Unlock All opens every lock in both looks"); });
            check(!fs::exists(dir / "progress.bin") && !fs::exists(dir / "challenge.bin"), "Unlock All writes no progress");
            for (int group = 0; group < 4; ++group) {
                fresh([&](App& one) { for (int i = 0; i < 24; ++i) one.setCleared(group * 25 + i); });
                fresh([&](App& one) { check(one.maxStage() == std::min(group, 3) && one.dcAvailableCharacterStyles() == Styles({0}), "24 clears in a puzzle group open nothing"); one.setCleared(group * 25 + 24); });
                fresh([&](App& one) { check(one.maxStage() == std::min(group + 1, 3) && one.dcCostumeUnlocked(2) == (group == 3) && !one.dcCostumeUnlocked(1), "The 25th clear opens the next puzzle group, and Pians after Mania"); });
            }
            for (int stage = 0; stage < 25; ++stage) fresh([&](App& one) { check(lastStage(one) == (stage == 24) && !one.dcCostumeUnlocked(1), "Challenge stage 25 opens after stages 1 to 24, and Chao after all 25"); ChallengeMode play; play.cur = stage; play.saveResult(one); });
            fresh([&](App& one) { check(one.dcAvailableCharacterStyles() == Styles({0, 1, 2}) && !one.isTutorialCleared(), "Both costumes stay open after a new start; the Tutorial is its own lock"); one.setTutorialCleared(); });
            for (int visit = 1; visit <= 8; ++visit) { fresh([&](App& one) { one.countHelpVisit(); }); fresh([&](App& one) { check(one.downloadCornerOpen() == (visit >= 4) && one.isTutorialCleared() && one.maxStage() == 3, "The Download corner opens on the fourth visit to Help, and the other progress stays"); }); }
            { std::string all; check(readFile((dir / "progress.bin").string(), all) && all.size() == 40, "progress.bin holds ten words"); all.resize(20); std::ofstream((dir / "progress.bin").string(), std::ios::binary) << all; }
            fresh([&](App& one) { check(one.maxStage() == 3 && one.isTutorialCleared() && !one.downloadCornerOpen(), "progress.bin of an earlier release keeps its clears and the Tutorial"); check(!one.isExcellent(3), "progress.bin of an earlier release has no stars"); one.setCleared(3, true); one.setCleared(4); });
            fresh([&](App& one) { check(one.isExcellent(3) && !one.isExcellent(4) && one.isCleared(3) && one.isCleared(4), "A clear with panels left over keeps its star after a new start"); one.setCleared(3); one.setCleared(4, true); });
            fresh([&](App& one) { check(one.isExcellent(3) && one.isExcellent(4) && one.maxStage() == 3 && one.isTutorialCleared(), "A later clear without panels left keeps the star, and one with them earns it"); });
            fs::remove_all(dir); gChallengeGba = gbaSet;
        }
        if (PuzzleMode lesson; lesson.basics = true, lesson.load(app.root, 0)) {   // the Tutorial's own three boards, cleared as its texts say
            check(lesson.stages.list.size() == 3, "The Tutorial has three boards");
            const std::array<std::array<int, 4>, 3> arrows{{{1, 1, 1, 1}, {0, 0, 1, 0}, {0, 1, 0, 0}}}; bool same = true;
            for (int n = 0; n < 3; ++n) for (int d = 0; d < 4; ++d) same = same && lesson.stages.list[(size_t)n].stock[(size_t)d] == arrows[(size_t)n][(size_t)d];
            check(same, "The lessons give one arrow each way, one Up arrow and one Left arrow");
            int solved = 0;
            for (int n = 0; n < 3; ++n) {
                bool clear = false;
                for (int d = 0; d < 4 && !clear; ++d) if (arrows[(size_t)n][(size_t)d]) for (int cell = 0; cell < kCols * kRows && !clear; ++cell) {
                    PuzzleMode play; play.stages = lesson.stages; play.basics = true; play.cur = n; play.reset(); if (!play.putAt(cell % kCols, cell / kCols, d) || !play.startRun()) continue;
                    for (int t = 0; t < 900 && play.state == 1; ++t) play.tick(app);
                    clear = play.state == 2;
                }
                if (!clear) printf("lesson %d is not cleared by one arrow\n", n + 1);
                solved += clear;
            }
            check(solved == 3, "One arrow clears each lesson");
            app.setGlow(9, 5); check(app.glowSize == 1.0f && app.glowFlags == 9, "The highlight rests for 20 passes"); app.setGlow(2, 28); check(app.glowSize > 1.49f && app.glowSize <= 1.5f, "and grows by half at 90 degrees"); app.setGlow(0, 0);
        }
        {   // the swipe's arrows and threshold: 18 units, 9 from an edge cell
            DragGesture swipe; swipe.cx = 5; swipe.cy = 4; check(swipe.limit() == 324.0f, "A swipe starts after 18 units"); swipe.cx = 11; check(swipe.limit() == 81.0f, "A swipe from the edge starts after 9");
            check(DragGesture::direction(3, 2) == 3 && DragGesture::direction(-3, 2) == 1 && DragGesture::direction(1, 2) == 0 && DragGesture::direction(1, -2) == 2, "The longer side of a swipe decides the arrow");
        }
        if (app.downloadCharacters().size() == 6) {   // the GBA's six ready-made characters
            using CE = GbaCharEditMode; namespace fs = std::filesystem; const fs::path dir = testTemp() / "ccr_download_test"; fs::remove_all(dir); fs::create_directories(dir);
            const std::string savedDir = app.saveDir; const bool run = app.testRun, unlock = app.settings.unlockAll; App* const was = gApp; const uint32_t visits = app.helpVisits; app.loadProgress(); app.saveDir = dir.string(); app.testRun = false; app.settings.unlockAll = false; app.helpVisits = 3; gApp = &app; app.forgetGbaSlots();
            const auto& six = app.downloadCharacters(); std::string names; for (const auto& one : six) names += one.name + " "; check(names == "Cow UFO Balloon Pin Snow Fire ", "The six characters come in the order of the GBA's page");
            CE ce; auto pad = [&](int b) { SDL_Event ev{}; ev.type = SDL_CONTROLLERBUTTONDOWN; ev.cbutton.button = (Uint8)b; ce.event(app, ev); ev.type = SDL_CONTROLLERBUTTONUP; ce.event(app, ev); };
            ce.slot.paint(0, 3, 3, 5); pad(SDL_CONTROLLER_BUTTON_LEFTSHOULDER); pad(SDL_CONTROLLER_BUTTON_X); check(ce.page == CE::List && ce.hasDownloads(app), "The files to load lead to the Download corner"); pad(SDL_CONTROLLER_BUTTON_X); check(ce.page == CE::List, "The Download corner is closed before the fourth visit");
            app.helpVisits = 4; pad(SDL_CONTROLLER_BUTTON_X); check(ce.page == CE::Download, "The Download corner opens"); pad(SDL_CONTROLLER_BUTTON_DPAD_DOWN); pad(SDL_CONTROLLER_BUTTON_DPAD_RIGHT); pad(SDL_CONTROLLER_BUTTON_A); check(ce.page == CE::List && ce.action == CE::Save && ce.row == 1 && !ce.hasDownloads(app), "A picked cat asks for a file, starting on a cat's");
            pad(SDL_CONTROLLER_BUTTON_B); check(ce.page == CE::Download && !ce.incoming, "Go back returns to the corner"); pad(SDL_CONTROLLER_BUTTON_A); pad(SDL_CONTROLLER_BUTTON_A); app.forgetGbaSlots(); check(ce.page == CE::Download && app.gbaSlot(1) && app.gbaSlot(1)->name == "Pin" && app.gbaSlot(1)->pixels == six[3].pixels && app.gbaSlot(1)->palette == six[3].palette, "The character is saved under its own name");
            pad(SDL_CONTROLLER_BUTTON_DPAD_UP); pad(SDL_CONTROLLER_BUTTON_A); check(ce.row == 1, "The next cat starts on the same file"); pad(SDL_CONTROLLER_BUTTON_A); check(ce.page == CE::Ask, "A used file asks first"); pad(SDL_CONTROLLER_BUTTON_B); check(ce.page == CE::List && app.gbaSlot(1)->name == "Pin", "No keeps the file"); pad(SDL_CONTROLLER_BUTTON_A); pad(SDL_CONTROLLER_BUTTON_A); check(ce.page == CE::Download && app.gbaSlot(1)->name == "UFO", "Yes replaces it");
            check(ce.slot.pixel(0, 3, 3) == 5 && app.costumeSkinName("GBA_CUSTOM") == "UFO", "The drawing in the editor stays, and the character is a costume"); pad(SDL_CONTROLLER_BUTTON_B); pad(SDL_CONTROLLER_BUTTON_B); check(ce.page == CE::Edit, "Go back twice leads to the editor");
            app.saveDir = savedDir; app.testRun = run; app.settings.unlockAll = unlock; app.helpVisits = visits; gApp = was; app.forgetGbaSlots(); fs::remove_all(dir);
        }
        if (GbaHelpMode::available(app)) {   // the GBA's pretend home page: its visits, its pages and the way to a download and back
            using HM = GbaHelpMode; namespace fs = std::filesystem; const fs::path dir = testTemp() / "ccr_home_page_test"; fs::remove_all(dir); fs::create_directories(dir);
            const std::string savedDir = app.saveDir; const bool run = app.testRun, unlock = app.settings.unlockAll; const int lang = app.lang; App* const was = gApp; app.loadProgress(); const uint32_t visits = app.helpVisits; app.saveDir = dir.string(); app.testRun = false; app.settings.unlockAll = false; app.helpVisits = 0; app.lang = 0; gApp = &app; app.forgetGbaSlots();
            auto pad = [&](HM& h, int b) { SDL_Event ev{}; ev.type = SDL_CONTROLLERBUTTONDOWN; ev.cbutton.button = (Uint8)b; h.event(app, ev); ev.type = SDL_CONTROLLERBUTTONUP; h.event(app, ev); }; const int A = SDL_CONTROLLER_BUTTON_A, B = SDL_CONTROLLER_BUTTON_B;
            auto connect = [&](HM& h) { int ticks = 0; while (h.section == HM::Connecting && ticks < 1000) { h.tick(app); ++ticks; } return ticks; };
            { HM h; pad(h, A); check(h.section == HM::Connecting, "A does nothing while the home page connects"); check(connect(h) == 151 && h.section == HM::Connected, "The home page connects after 151 frames"); pad(h, B); check(h.section == HM::Connected && !h.next(), "B does nothing on the connected screen"); pad(h, A); check(h.section == HM::Menu && app.helpVisits == 1 && h.isNew, "Entering counts a visit and marks what is new"); }
            for (int visit = 2; visit <= 7; ++visit) { HM h; connect(h); pad(h, A); check(HM::visits(app) == std::min(10, 4 + visit) && h.isNew == (visit < 6) && app.downloadCornerOpen() == (visit >= 4), "The home page grows with the visits"); }
            { HM h; app.helpVisits = 1; h.section = HM::Menu; int open = 0; for (int row = 0; row < 9; ++row) { static const int px[9] = {30, 30, 30, 180, 180, 30, 30, 30, 30}, py[9] = {33, 49, 65, 33, 49, 81, 97, 113, 129}; open += h.under(app, px[row], py[row]) == row + 1; } check(open == 5, "The first visit opens five entries"); app.helpVisits = 6; open = 0; for (int row : {5, 6, 7, 8}) open += h.under(app, 30, 81 + 16 * (row - 5)) == row + 1; check(open == 4, "The sixth visit opens all"); }
            { HM h; int pages = 0; for (int s : {0, 1, 2, 3, 4, 5, 6, 8}) { h.go(s); h.x = 60; h.y = 125; int n = 1; while (h.section == s && n < 20) { pad(h, A); if (h.section == s) ++n; } check(h.section == HM::Menu, "Next leads from the last page to the menu"); pages += n; } check(pages == 21, "The home page has 21 pages of text besides the Download corner"); h.go(1, 2); pad(h, B); check(h.section == 1 && h.sub == 1, "B goes back a page"); pad(h, B); pad(h, B); check(h.section == HM::Menu, "and from the first to the menu"); pad(h, B); const char* n = h.next(); check(n && std::string(n) == "HELP_LIST", "B leaves the menu"); }
            { HM h; h.go(HM::Downloads1); h.x = 60; h.y = 125; pad(h, A); check(h.section == HM::Downloads2, "Next leads to the characters"); h.x = 200; h.y = 95; pad(h, A); const char* n = h.next(); check(n && std::string(n) == "HELP_DOWNLOAD" && app.helpDownload == 3, "The second row's Cats button picks that character");
                GbaCharEditMode edit; edit.fromHelp = true; edit.home = "GBA_HELP_BACK"; edit.original = app.helpDownload; edit.pickOriginal(app); check(edit.page == GbaCharEditMode::List && edit.row == 1 && !edit.next(), "It asks for a file"); edit.pickRow(app); n = edit.next(); check(app.gbaSlot(1) && app.gbaSlot(1)->name == "Pin" && n && std::string(n) == "GBA_HELP_BACK", "The character is saved and the home page comes back");
                HM again; again.go(HM::Downloads2); again.x = app.helpPointer.x; again.y = app.helpPointer.y;
                again.x = 160; again.y = 114; pad(again, A); n = again.next();
                check(n && std::string(n) == "HELP_DOWNLOAD" && app.helpDownload == 4 && !again.next(), "Returning from Cats picks the new Mouse exactly once");
                GbaCharEditMode no; no.original = app.helpDownload; no.fromHelp = true; no.home = "GBA_HELP_BACK"; no.pickOriginal(app); no.back(app); n = no.next(); check(n && std::string(n) == "GBA_HELP_BACK", "Go back from the files leads to the home page too"); }
            { HM h; int good = 0; for (int l : {0, 1, 2, 3, 4, 5}) for (int s = 0; s <= HM::Menu; ++s) for (int k = 0; k <= HM::lastSub(s); ++k) { app.lang = l; h.go(s, k); h.loadPage(app); good += h.page != nullptr && h.corner != 0; } check(good == 6 * 26, "All 26 pictures are there in every language"); }
            app.saveDir = savedDir; app.testRun = run; app.settings.unlockAll = unlock; app.helpVisits = visits; app.lang = lang; gApp = was; app.forgetGbaSlots(); fs::remove_all(dir);
        }
        if (app.gbaRomInstalled()) {   // stages made with stage creation: made, saved, chosen and played
            namespace fs = std::filesystem; using G = ccr::GbaStage; using SE = GbaStageEditMode; const fs::path dir = testTemp() / "ccr_made_test"; fs::remove_all(dir); fs::create_directories(dir);
            App* const was = gApp; gApp = &app; const std::string savedDir = app.saveDir, savedNext = app.settings.battleNextBoard; const bool run = app.testRun; const int set = app.stageSet; app.saveDir = dir.string(); app.testRun = false; app.forgetMade(); gMadePage = false;
            auto press = [&](Screen& to, std::initializer_list<SDL_Keycode> keys) { for (SDL_Keycode k : keys) { SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.keysym.sym = k; to.event(app, e); e.type = SDL_KEYUP; to.event(app, e); } };
            constexpr SDL_Keycode kA = SDLK_RETURN, kB = SDLK_BACKSPACE, kX = SDLK_c, kY = SDLK_v, kL = SDLK_q, kR = SDLK_TAB;
            {   // 4P: the refusals, then a board with everything
                SE ed; press(ed, {kA}); check(ed.view == SE::Board && ed.kind == G::FourPlayer && ed.toolId() == G::Walls, "Stage creation: 4 Player Battle opens the board on Walls");
                press(ed, {kA}); check(!ed.made.wall(0, 0, SE::BtnA), "Stage creation: open the rim");
                press(ed, {kA}); check(ed.made.wall(0, 0, SE::BtnA), "Stage creation: close it again");
                press(ed, {kL, kL, kA}); check(ed.view == SE::Message && ed.message == G::NeedHatch, "Stage creation: a board without a hatch is not saved"); press(ed, {kA, kB}); check(ed.message == G::NoFiles, "Stage creation: nothing to load yet"); press(ed, {kA});
                press(ed, {kR, kR, kR, kA, SDLK_RIGHT, kB, SDLK_RIGHT, kX, SDLK_RIGHT, kY, SDLK_RIGHT, kA}); check(ed.view == SE::Message && ed.message == G::BlueFull, "Stage creation: one blue rocket only");
                press(ed, {kA, kR, kA, kL, kL, kL, kL, kA}); check(ed.view == SE::Slots && ed.slotAction == SE::Save, "Stage creation: a complete board asks where to save"); press(ed, {SDLK_DOWN, kA});
                check(ed.view == SE::Board && app.made(G::FourPlayer, 1) && fs::exists(dir / "gba_stages" / "battle02.bin"), "Stage creation: the board is on disk"); app.forgetMade(); check(app.made(G::FourPlayer, 1) && *app.made(G::FourPlayer, 1) == ed.made, "Stage creation: and comes back the same");
                press(ed, {kR, kA}); check(ed.view == SE::Trial && ed.battle, "Stage creation: Play runs the board"); for (int i = 0; i < 400; ++i) ed.tick(app); check(!ed.battle->sim.ents.empty(), "Stage creation: mice come out"); press(ed, {kB}); check(ed.view == SE::Board, "Stage creation: B stops it");
            }
            for (int k = 0, end = 117; k < 4; ++k) { const SDL_Rect r = SE::slotButton(SE::Disc, k); check(r.x > end && r.x + r.w <= 632, "Stage creation: the disc's four plates stay apart and on its strip"); end = r.x + r.w - 1; }
            for (int kind = 0; kind <= G::CatSoccer; ++kind) check(SE::toolBox(SE::Disc, (int)G::tools(kind).size() - 1).y + 30 <= 421, "Stage creation: every tool is inside the disc's panel");
            {   // the Dreamcast look has the button places of the disc's Puzzle Edit, the mobile looks the GBA's
                const bool look = app.dcLook;
                for (const bool disc : {true, false}) {
                    app.dcLook = disc; SE ed; if ((SE::skin(app) == SE::Disc) != disc) continue;
                    ed.open(app, G::FourPlayer); ed.button(app, SE::BtnA); check(!ed.made.wall(0, 0, disc ? SE::BtnB : SE::BtnA), "Stage creation: A faces down on the disc's buttons and up on the GBA's"); ed.heldButton = -1;
                    ed.button(app, SE::BtnB); check(ed.made.wall(0, 0, disc ? SE::BtnY : SE::BtnB), "Stage creation: B faces right, or down"); ed.heldButton = -1;
                    ed.setTool(app, 0); ed.button(app, disc ? SE::BtnA : SE::BtnX); check(ed.asking == SE::NewBoard, "Stage creation: Create New"); ed.answerStage(app, false);
                    ed.button(app, disc ? SE::BtnB : SE::BtnY); check(ed.view == SE::Slots ? ed.slotAction == SE::Delete : ed.message == G::NoFiles, "Stage creation: Delete"); ed.view = SE::Board;
                    ed.button(app, disc ? SE::BtnX : SE::BtnB); check(ed.view == SE::Slots ? ed.slotAction == SE::Load : ed.message == G::NoFiles, "Stage creation: Load"); ed.view = SE::Board;
                    ed.button(app, disc ? SE::BtnY : SE::BtnA); check(ed.view == SE::Message && ed.message == G::NeedHatch, "Stage creation: Save");
                    ed.view = SE::Trial; ed.setTool(app, 1); ed.fast = false; ed.button(app, disc ? SE::BtnX : SE::BtnY); check(ed.fast, "Stage creation: the trial runs fast with the disc's X or the GBA's place"); ed.button(app, SE::BtnA); check(!ed.fast, "Stage creation: and at its own speed with A"); ed.view = SE::Board;
                }
                app.dcLook = look;
            }
            if (app.dcEditor.tex) check(app.dcRoundButtons != nullptr, "The disc's round buttons are cut from its editor sheet");
            for (const SE::Skin s : {SE::Phone, SE::Tablet}) {   // the pictures reach 0.64 of a cell above the board and 0.125 below it
                const FieldLayout f = SE::field(s); const float z = SE::boardZoom(s), off = s == SE::Tablet ? (float)SE::kTabletY : 0; const float ears = (f.top - 0.64f * f.cell) / z, wall = (f.top + 9.125f * f.cell) / z - off;
                check(ears >= (s == SE::Tablet ? 60.0f : 0.0f), "Stage creation: a cat on the first row is whole"); for (int k = 0; k < 4; ++k) check(wall <= (float)SE::slotButton(s, k).y && wall <= (float)SE::okBox(s).y, "Stage creation: the buttons are clear of the wall");
                check(SE::keyRect(s, 5, 0).y + SE::keyRect(s, 5, 0).h <= SE::backRect(s).y, "the keyboard's last row is clear of Back");
            }
            check(SE::spaced("a\xa0" "b") == "a b" && SE::spaced("\x82\xa0 x") == "\x82\xa0 x", "a no-break space is drawn as a space, and a kana stays whole");
            for (int l = 0; l < 6; ++l) for (int id = 0; id < StageTexts; ++id) check(stageText(l, id).find("\xc2\xa0") == std::string::npos && !stageText(l, id).empty(), "Stage creation: every text is there in one encoding");
            {   // 0x0800C31E: the trial closes 128 frames after its result
                SE ed; ed.kind = G::GetMice; ed.made = G{}; ed.made.use(G::GetMice, G::Mice, G::BtnR, 0, 0); ed.made.use(G::GetMice, G::Rockets, 0, 2, 0); ed.play(app, false); check(ed.view == SE::Trial, "Stage creation: a mouse and a rocket can be tried");
                int until = 0, after = 0; while (until < 400 && !ed.trialEnd) { ed.tick(app); ++until; } while (after < 400 && ed.view == SE::Trial) { ed.tick(app); ++after; } check(until < 400 && after == 128, "Stage creation: the board comes back 128 frames after the result");
            }
            auto keep = [&](int kind, int slot, const char* name, std::initializer_list<std::array<int, 4>> uses) { G g; for (const auto& u : uses) g.use(kind, u[0], u[1], u[2], u[3]); g.name = name; check(app.saveMade(kind, slot, g), "a made stage is saved"); };
            keep(G::FourPlayer, 24, "", {{G::Hatch, 0, 5, 4}, {G::Rockets, 0, 0, 0}, {G::Rockets, 1, 11, 0}, {G::Rockets, 2, 0, 8}, {G::Rockets, 3, 11, 8}}); keep(G::Team, 3, "", {{G::Hatch, 0, 5, 4}, {G::Rockets, 0, 0, 0}, {G::Rockets, 0, 11, 8}, {G::Rockets, 1, 11, 0}, {G::Rockets, 1, 0, 8}});
            keep(G::GetMice, 0, "Two steps", {{G::Mice, G::BtnR, 0, 0}, {G::Rockets, 0, 2, 0}}); keep(G::CatSoccer, 4, "", {{G::Hatch, 0, 5, 4}, {G::Rockets, 0, 0, 0}, {G::Rockets, 0, 11, 8}, {G::Rockets, 1, 11, 0}, {G::Rockets, 1, 0, 8}});
            {
                SE ed;
                ed.kind = G::FourPlayer;
                ed.slotAction = SE::Load;
                ed.openSlots(app);
                ed.moveSlot(app, -1);
                check(ed.fileCount() == 2 && ed.selectedFile() == 1, "Read starts at Battle 02 and skips empty slots");
                ed.moveSlot(app, 1); ed.moveSlot(app, 1);
                check(ed.selectedFile() == 24, "Read stops at Battle 25");
                ed.pickSlot(app);
                check(ed.view == SE::Board && ed.made == *app.made(G::FourPlayer, 24), "Read loads the file behind the second row");
                ed.slotAction = SE::Delete;
                ed.openSlots(app); ed.moveSlot(app, 1); ed.pickSlot(app);
                check(ed.asking == SE::Remove && ed.selectedFile() == 24, "Delete asks about the selected occupied file");
                ed.answerStage(app, false);
                check(app.made(G::FourPlayer, 24) && ed.view == SE::Slots, "Declining removal keeps Battle 25");
                ed.slotAction = SE::Save;
                ed.openSlots(app); ed.moveSlot(app, 6);
                check(ed.slotTop == 1 && ed.selectedFile() == 6, "The seventh file scrolls one row");
                ed.moveSlot(app, 25);
                check(ed.slotTop == 19 && ed.selectedFile() == 24, "Save ends on the sixth visible row at Battle 25");
            }
            auto choose = [&](auto& cs, auto selected, const char* what) {   // the page switch, an empty place, and E5 in both Challenge select screens
                press(cs, {SDLK_TAB}); check(gMadePage && cs.stages.list.size() == 25 && cs.stages.list[0].src == App::kMadeSource && cs.stages.list[1].src < 0 && stageTitle(cs.stages.list[0]) == "Two steps", what); (void)selected; };
            if (ChallengeSelectMode::available(app)) {
                ChallengeSelectMode cs; check(cs.load(app, 5), "Challenge select loads"); choose(cs, cs.selected, "Challenge select: Tab opens the made stages"); check(cs.selected == 0, "the cursor goes to the first place");
                auto ink = [&] { const SDL_Rect area{385, 185, 220, 40}; std::vector<Uint32> px((size_t)area.w * area.h); cs.draw(app, 1); if (SDL_RenderReadPixels(app.ren, &area, SDL_PIXELFORMAT_ARGB8888, px.data(), area.w * 4)) return -1; return (int)std::count_if(px.begin(), px.end(), [&](Uint32 c) { return c != px[0]; }); };
                const int made = ink(); cs.selected = 1; const int none = ink(); cs.selected = 0; check(made > 100 && none == 0, "the bubble names the kind of a made stage and stays blank over None");
                press(cs, {SDLK_RIGHT, SDLK_RETURN}); check(!cs.next(), "an empty place does not start"); cs.draw(app, 1); press(cs, {SDLK_LEFT, SDLK_LEFT}); check(cs.selected == 24, "E5 is open at once"); cs.draw(app, 1); app.nextStage = -1; press(cs, {SDLK_RETURN}); const char* to = cs.next(); check(to && std::string(to) == "CHALLENGE_FROM_SELECT" && app.nextStage == 24, "and starts"); app.nextStage = -1; press(cs, {SDLK_TAB}); check(!gMadePage && cs.stages.list[0].src != App::kMadeSource, "Tab goes back to the game's own");
            }
            {
                HdChallengeSelectMode cs; if (cs.load(app)) { gMadePage = false; cs.phase = 0x29; choose(cs, cs.sel, "mobile Challenge select: Tab opens the made stages"); cs.sel = 1; cs.start(app, 1); check(cs.phase == 0x29, "an empty place does not start on the mobile screen"); cs.sel = 24; check(cs.finalAvailable(), "the mobile E5 is open"); cs.start(app, 24); check(cs.phase == 0x2a && cs.chosen == 24, "and starts too"); }
            }
            {   // playing: the rules of the kind, the made records, on to the next made stage
                gMadePage = true; ChallengeMode play; check(play.load(app.root, 24) && play.cur == 24 && play.battle && play.bgame.type == 4 && play.bgame.gba, "a made E5 is Cat soccer"); check(!challengeFinal(24), "and not the last stage");
                ChallengeMode first; check(first.load(app.root, 0) && !first.battle && first.game.gba, "a made A1 is a puzzle kind with the GBA's speeds"); first.saveResult(app); const auto r = app.madeRecord();
                check(r.mask == 1 && !fs::exists(dir / "challenge.bin") && !first.mobileUnlock && !first.chaoRollQueued, "a clear goes into the made records only"); first.nextStageRequested = true; first.tick(app); check(first.cur == 24, "Next stage goes to the next place with a stage"); first.nextStageRequested = true; first.tick(app); check(first.cur == 0, "and round");
                app.saveMade(G::GetMice, 0, *app.made(G::GetMice, 0)); check(app.madeRecord().mask == 0, "saving over a stage clears its record");
            }
            for (int team = 0; team < 2; ++team) {
                gMadePage = true; app.settings.battleNextBoard = "next"; BattleMode b; const int slot = team ? 3 : 24; check(b.load(app.root, slot, 7, nullptr, team) && b.place() == slot && (int)b.stages.list.size() == (team ? 1 : 2), "a made board is played"); b.nextRound(); check(b.place() == (team ? 3 : 1), "the next round takes the next made board");
                gMadePage = false; app.settings.battleNextBoard = "random"; BattleMode mix; check(mix.load(app.root, 2, 7, nullptr, team) && mix.place() == 2 && (int)mix.stages.list.size() == (team ? 25 : 26), "the GBA's random boards include the made ones"); app.settings.battleNextBoard = savedNext;
            }
            if (DcBattleSetupMode::available(app)) {
                DcBattleSetupMode st; st.phase = 1; check(st.load(app), "battle select loads"); press(st, {SDLK_TAB}); check(gMadePage && st.stages.list[1].src == App::kMadeSource && st.stages.list[0].src < 0, "Battle Stage Select: Tab opens the made boards"); press(st, {SDLK_RETURN}); check(!st.next(), "an empty board does not start"); st.draw(app, 1); press(st, {SDLK_LEFT}); check(st.stage == 24 && st.chosenStage(29) == 24, "25 is a board there, not a random one"); st.draw(app, 1); press(st, {SDLK_RETURN}); check(st.next() != nullptr, "and starts"); gMadePage = false;
            }
            {
                BattleSetupMode st; st.frame.state = 0x25; st.frame.pane = 1; press(st, {SDLK_TAB}); check(gMadePage && st.settings.stage == 0, "mobile battle set-up: Tab opens the made boards"); st.settingsResult(app, st.settings.act(26, false)); check(st.frame.state == 0x25 && !st.settings.launching, "an empty board does not start there"); st.settings.stage = 1; st.settingsResult(app, st.settings.act(26, false)); check(st.frame.state == 0x27, "a made one does"); gMadePage = false;
            }
            {   // puzzles: a stage set of their own, gone with the last one
                gMadePuzzles = [](Stages& out) { return gApp->madePuzzles(out); }; Stages none; check(!loadStageSet(app.root, 6, none), "no set without a made puzzle"); keep(G::Puzzle, 2, "Round trip", {{G::Mice, G::BtnR, 0, 4}, {G::Solution, G::BtnA, 5, 4}, {G::Rockets, G::BtnA, 5, 1}}); app.forgetMade();
                Stages own; check(loadStageSet(app.root, 6, own) && own.list.size() == 1 && stageTitle(own.list[0]) == "Round trip" && own.list[0].stock[North] == 1, "a made puzzle is in the set My Puzzles with its arrows");
                { const bool look = app.dcLook; const int set = app.stageSet; PuzzleMode play; play.stages = own; play.cur = 0; app.stageSet = 6; app.dcLook = true; check(play.shownNumber() == 3, "Dreamcast look: a made puzzle plays under the number of its place"); app.dcLook = false; check(play.shownNumber() == 1, "the other looks count the made puzzles"); app.dcLook = look; app.stageSet = set; }
                if (app.models3d.find("wall")) {   // open outer edges are where mice cross to the other side: no wall is drawn there
                    SDL_Texture* const was = SDL_GetRenderTarget(app.ren); SDL_Texture* const pic = SDL_CreateTexture(app.ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, GW, GH); SDL_SetRenderTarget(app.ren, pic);
                    auto inked = [&](const Stage& st) { SDL_SetRenderDrawColor(app.ren, 0, 0, 0, 255); SDL_RenderClear(app.ren); app.walls3d(st, 0, FieldLayout{}); std::vector<uint32_t> px((size_t)(GW * GH)); SDL_RenderReadPixels(app.ren, nullptr, SDL_PIXELFORMAT_ABGR8888, px.data(), GW * 4); return std::count_if(px.begin(), px.end(), [](uint32_t c) { return (c & 0xffffff) != 0; }); };
                    Stage open{}, one{}; one.vw[13] = 1; check(inked(open) == 0, "Dreamcast board: no wall on an open outer edge"); check(inked(one) > 0, "Dreamcast board: a wall on a closed outer edge"); SDL_SetRenderTarget(app.ren, was); SDL_DestroyTexture(pic);
                }
                app.stageSet = 6; StageSelectMode sel; check(sel.load(app.root, 0) && sel.stages.list.size() == 1 && app.stageSet == 6, "Puzzle Select shows it"); check(sel.oneGroup() == (sel.sets.size() > 1), "one group of puzzles needs no arrows");
               
                if (!app.dcPuzzleSelect.tex) app.loadSheet(app.root + "/ret_all/dc_puzzle_select", app.dcPuzzleSelect);
                if (app.dcPuzzleSelect.fr.size() > 16) {
                    const bool look = app.dcLook; app.dcLook = true; app.stageSet = 0; StageSelectMode disc; check(disc.load(app.root, 0) && disc.dc(), "Dreamcast Puzzle Select loads");
                    while (app.stageSet == 0 && disc.cur / 25 < app.maxStage()) press(disc, {SDLK_PAGEDOWN}); press(disc, {SDLK_PAGEDOWN}); check(disc.onOriginal() && disc.cur == 0 && disc.stages.list.size() == 25 && disc.emptyPlace(0) && !disc.emptyPlace(2), "R after the last open page shows the Original page and its empty places");
                    press(disc, {SDLK_RETURN}); check(!disc.next() && app.stageSet == 6, "an empty place does not start"); disc.draw(app, 1); press(disc, {SDLK_RIGHT, SDLK_RIGHT}); disc.draw(app, 1); press(disc, {SDLK_RETURN}); const char* to = disc.next(); check(to && std::string(to) == "PUZZLE" && app.nextStage == 0, "the player's own puzzle starts from its place");
                    StageSelectMode again; check(again.load(app.root, 0) && again.cur == 2, "and Puzzle Select comes back to that place"); press(again, {SDLK_PAGEUP}); check(app.stageSet == 0 && again.cur / 25 == app.maxStage(), "L goes back to the last open page"); app.nextStage = -1;
        {   // the look-alike letters reach below the 12 x 24 cell, the BIOS's own stay in it
            SDL_Texture* to = SDL_CreateTexture(app.ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 12, 40); SDL_Texture* keep = SDL_GetRenderTarget(app.ren);
            const auto depth = [&](int w, int h) { Sheet f; f.w = w; f.h = h; f.fr = {{0, 0, w, h}}; f.tex = SDL_CreateTexture(app.ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h); std::vector<uint32_t> px((size_t)(w * h), 0xffffffffu); SDL_UpdateTexture(f.tex, nullptr, px.data(), w * 4);
                SDL_SetRenderTarget(app.ren, to); SDL_SetRenderDrawColor(app.ren, 0, 0, 0, 255); SDL_RenderClear(app.ren); drawBiosLetter(app.ren, f, 0, {0, 0, 12, 24}); uint32_t got[12 * 40]; SDL_RenderReadPixels(app.ren, nullptr, SDL_PIXELFORMAT_ARGB8888, got, 48); SDL_DestroyTexture(f.tex);
                int rows = 0; while (rows < 40 && (got[rows * 12 + 6] & 0xff) > 128) ++rows; return rows; };
            const int bios = depth(12, 24), old = depth(24, 48), tails = depth(24, 52); check(bios == 24 && old == 24 && tails == 26, "the replacement letters keep their whole tails"); SDL_SetRenderTarget(app.ren, keep); SDL_DestroyTexture(to);
        }
                    {   // L and R turn through every installed set, and back the same way
                        StageSelectMode all; check(all.load(app.root, 0), "Puzzle Select loads for the walk"); std::vector<std::pair<int, int>> there, back;
                        for (int k = 0; k < 400; ++k) { there.push_back({app.stageSet, all.cur / 25}); press(all, {SDLK_PAGEDOWN}); if (there.back() == std::make_pair(app.stageSet, all.cur / 25)) break; }
                        for (int k = 0; k < 400; ++k) { back.push_back({app.stageSet, all.cur / 25}); press(all, {SDLK_PAGEUP}); if (back.back() == std::make_pair(app.stageSet, all.cur / 25)) break; }
                        std::reverse(back.begin(), back.end()); std::unordered_set<int> seen; for (const auto& p : there) seen.insert(p.first);
                        check(there == back && there.front() == std::make_pair(0, 0) && there[(size_t)app.maxStage() + 1].first == 6 && there.back().first == all.sets.back() && seen.size() == all.sets.size() + 1, "L and R go through every puzzle set, Original after the main ones, and back");
                        if (std::find(all.sets.begin(), all.sets.end(), 1) != all.sets.end()) {   // the GBA's 100 pages
                            const auto until = [&](int set) { for (int k = 0; k < kStageSets && app.stageSet != set; ++k) press(all, {SDLK_TAB}); }; until(1);
                            SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_PAGEDOWN; all.event(app, e); check(app.stageSet == 1 && all.cur / 25 == 1, "R turns one page at once");
                            SDL_Event again = e; again.key.repeat = 1; for (int k = 0; k < 29; ++k) { all.event(app, again); all.tick(app); } check(all.cur / 25 == 1, "and waits half a second, whatever the keyboard repeats"); all.tick(app); check(all.cur / 25 == 2, "before a hold turns the next");
                            int ticks = 0; while (all.cur / 25 < 99 && ticks < 1000) { all.tick(app); ++ticks; } check(all.cur / 25 == 99 && ticks < 600, "a hold reaches the last of the GBA's 100 pages within ten seconds");
                            for (int k = 0; k < 100; ++k) all.tick(app); check(app.stageSet == 1 && all.cur / 25 == 99, "and stops there"); e.type = SDL_KEYUP; all.event(app, e);
                            press(all, {SDLK_PAGEUP}); for (int k = 0; k < 100; ++k) all.tick(app); check(all.cur / 25 == 98, "a short press turns one page only");
                            press(all, {SDLK_TAB}); check(app.stageSet != 1, "X leaves the set"); until(1); check(all.cur / 25 == 98, "which opens again on its page");
                            const auto name = [&](int from, int to) { SDL_RenderSetLogicalSize(app.ren, 640, 480); SDL_Event m{}; m.button.button = SDL_BUTTON_LEFT; int x = 0, y = 0; SDL_RenderLogicalToWindow(app.ren, (float)from, 320, &x, &y); m.type = SDL_MOUSEBUTTONDOWN; m.button.x = x; m.button.y = y; all.event(app, m);
                                SDL_RenderSetLogicalSize(app.ren, 640, 480); SDL_RenderLogicalToWindow(app.ren, (float)to, 320, &x, &y); m.type = SDL_MOUSEBUTTONUP; m.button.x = x; all.event(app, m); };
                            const int at = (int)(std::find(all.sets.begin(), all.sets.end(), 1) - all.sets.begin()), n = (int)all.sets.size();
                            name(168, 168); check(app.stageSet == all.sets[(size_t)((at + 1) % n)], "a tap on the set's name goes to the next set"); name(130, 210); check(app.stageSet == 1, "a swipe to the right goes to the one before"); name(210, 130); check(app.stageSet == all.sets[(size_t)((at + 1) % n)], "a swipe to the left goes on");
                            until(1); all.back = true; all.next(); check(app.setPage[1] == 98 && app.nextStage < 0, "the page is kept for the next visit");
                            std::fill(std::begin(app.setPage), std::end(app.setPage), -1); app.stageSet = 0;
                        }
                    }
                    app.dcLook = look; app.stageSet = 6;
                }
                app.deleteMade(G::Puzzle, 2); StageSelectMode after; check(after.load(app.root, 0) && app.stageSet == 0, "and shows the hundred again when it is deleted");
            }
            app.stageSet = set; app.saveDir = savedDir; app.testRun = run; app.forgetMade(); gMadePage = false; gApp = was; fs::remove_all(dir);
        }
        {
            using CE = GbaCharEditMode; CE ce;
            auto send = [&](CE& to, SDL_Keycode sym, bool down = true) { SDL_Event ev{}; ev.type = down ? SDL_KEYDOWN : SDL_KEYUP; ev.key.keysym.sym = sym; to.event(app, ev); };
            auto pressKey = [&](SDL_Keycode sym) { send(ce, sym); send(ce, sym, false); };
            auto pad = [&](int b) { SDL_Event ev{}; ev.type = SDL_CONTROLLERBUTTONDOWN; ev.cbutton.button = (Uint8)b; ce.event(app, ev); ev.type = SDL_CONTROLLERBUTTONUP; ce.event(app, ev); };
            check(ce.tool == CE::Write && ce.color == 1 && ce.slot.palette == GbaCharSlot::defaultPalette(), "Character Edit opens on Write with color 1 and the GBA's colors");
            pressKey(SDLK_RIGHT); pressKey(SDLK_DOWN); check(ce.cx == 1 && ce.cy == 1, "Character Edit: the arrows move the cursor");
            pressKey(SDLK_v); check(ce.color == 2, "Character Edit: Y takes the next color"); pressKey(SDLK_RETURN); check(ce.slot.pixel(0, 1, 1) == 2, "Character Edit: A paints"); pressKey(SDLK_BACKSPACE); check(ce.slot.pixel(0, 1, 1) == 0, "Character Edit: B deletes");
            send(ce, SDLK_RETURN); send(ce, SDLK_RIGHT); for (int i = 0; i < 22; ++i) ce.tick(app); send(ce, SDLK_RIGHT, false); send(ce, SDLK_RETURN, false);
            check(ce.cx == 4 && ce.slot.pixel(0, 4, 1) == 2 && ce.slot.pixel(0, 5, 1) == 0, "Character Edit: a held arrow repeats after 15 ticks and every 7, and paints while A is held");
            pressKey(SDLK_LEFT); pressKey(SDLK_LEFT); pressKey(SDLK_LEFT); pressKey(SDLK_LEFT); pressKey(SDLK_LEFT); check(ce.cx == 15, "Character Edit: the cursor wraps round");
            pressKey(SDLK_c); check(ce.box == 1, "Character Edit: X opens the next box");
            pressKey(SDLK_TAB); check(ce.tool == CE::Color && ce.channel == 0, "Character Edit: Tab steps to Color"); const int red = ce.channelValue(0); pressKey(SDLK_UP); check(ce.channelValue(0) == red + 1, "Character Edit: Up raises the color"); pressKey(SDLK_x); check(ce.channelValue(0) == red, "Character Edit: B lowers it"); pressKey(SDLK_LEFT); check(ce.channel == 2, "Character Edit: Left goes round to blue");
            pad(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER); check(ce.tool == CE::Animation, "Character Edit: R steps to Animation"); int shown = 0; for (int i = 0; i < 32; ++i) { ce.tick(app); shown |= 1 << ce.current(); } check(shown == 15 && ce.box == 1, "Character Edit: Animation plays the four boxes and keeps the edited one");
            pad(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER); pad(SDL_CONTROLLER_BUTTON_X); pad(SDL_CONTROLLER_BUTTON_X); pad(SDL_CONTROLLER_BUTTON_X); pad(SDL_CONTROLLER_BUTTON_B); pad(SDL_CONTROLLER_BUTTON_X); check(ce.box == 1 && ce.clip == ce.slot.pixels[0], "Character Edit: B copies the box");
            pad(SDL_CONTROLLER_BUTTON_A); check(ce.page == CE::Ask, "Character Edit: A asks before pasting"); pad(SDL_CONTROLLER_BUTTON_B); check(ce.page == CE::Edit && ce.slot.pixel(1, 4, 1) == 0, "Character Edit: No keeps the box"); pad(SDL_CONTROLLER_BUTTON_A); pad(SDL_CONTROLLER_BUTTON_A); check(ce.slot.pixel(1, 4, 1) == 2, "Character Edit: Yes pastes it");
            namespace fs = std::filesystem; const fs::path dir = testTemp() / "ccr_char_edit_test"; fs::remove_all(dir); fs::create_directories(dir); const std::string savedDir = app.saveDir; const bool run = app.testRun; App* const was = gApp;
            app.saveDir = dir.string(); app.testRun = false; gApp = &app;
            pad(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER); check(ce.tool == CE::File, "Character Edit: the tools go round to File"); pad(SDL_CONTROLLER_BUTTON_Y); check(ce.page == CE::List && ce.action == CE::Save, "Character Edit: Y opens the save list"); pad(SDL_CONTROLLER_BUTTON_DPAD_DOWN); pad(SDL_CONTROLLER_BUTTON_A); check(ce.page == CE::Name && ce.name.empty(), "Character Edit: an empty file asks for the name");
            pad(SDL_CONTROLLER_BUTTON_DPAD_DOWN); pad(SDL_CONTROLLER_BUTTON_A); pad(SDL_CONTROLLER_BUTTON_A); pad(SDL_CONTROLLER_BUTTON_X); check(ce.name == "A", "Character Edit: the on-screen keyboard types and deletes");
            { SDL_Event ev{}; ev.type = SDL_TEXTINPUT; strcpy(ev.text.text, "nna, the 1st mouse!!"); ce.event(app, ev); } check(ce.name == "Anna, the 1st mouse!", "Character Edit: a real keyboard types up to 20 characters"); ce.name.resize(4); ce.cursor = 4;
            pressKey(SDLK_RETURN); check(ce.page == CE::Edit && fs::file_size(dir / "gba_char_slot1.bin") == GbaCharSlot::kSerializedBytes, "Character Edit: Enter saves the file"); app.forgetGbaSlots();
            check(!app.gbaSlot(0) && app.gbaSlot(1) && app.gbaSlot(1)->name == "Anna" && app.gbaSlot(1)->pixel(1, 4, 1) == 2, "Character Edit: the file keeps the drawing and the name");
            { const auto skins = app.costumeSkins(); check(!skins.empty() && skins.back() == "GBA_CUSTOM" && app.costumeSkinName("GBA_CUSTOM") == "Anna" && std::find(skins.begin(), skins.end(), "GBA_CUSTOM2") == skins.end(), "The drawn character is offered as a costume under its name"); }
            pressKey(SDLK_v); check(ce.row == 1, "Character Edit: the list remembers the file"); pressKey(SDLK_RETURN); check(ce.page == CE::Ask && ce.question == CE::AskOverwrite, "Character Edit: a used file asks before it is replaced"); pressKey(SDLK_ESCAPE); pressKey(SDLK_ESCAPE); check(ce.page == CE::Edit, "Character Edit: Escape closes the question and the list");
            pressKey(SDLK_RETURN); pressKey(SDLK_RETURN); check(ce.slot.pixel(0, 4, 1) == 0 && ce.tool == CE::Write && ce.color == 1, "Character Edit: Create New clears the boxes");
            pressKey(SDLK_q); pressKey(SDLK_c); pressKey(SDLK_UP); pressKey(SDLK_RETURN); check(ce.page == CE::List, "Character Edit: an empty file cannot be loaded"); pressKey(SDLK_DOWN); pressKey(SDLK_RETURN); check(ce.page == CE::Edit && ce.slot.pixel(0, 4, 1) == 2 && ce.slot.name == "Anna", "Character Edit: Load opens the file");
            pressKey(SDLK_BACKSPACE); pressKey(SDLK_RETURN); pressKey(SDLK_RETURN); check(ce.page == CE::Edit && !fs::exists(dir / "gba_char_slot1.bin") && !app.gbaSlot(1), "Character Edit: Delete removes the file after Yes");
            { auto old = ce.slot.serialize(); old.resize(GbaCharSlot::kUnnamedBytes); writeFileAtomic(app.gbaSlotPath(0), old); app.forgetGbaSlots(); check(app.gbaSlot(0) && app.gbaSlot(0)->pixels == ce.slot.pixels && app.costumeSkinName("GBA_CUSTOM") == "Character 1", "A drawing saved by an earlier release still opens"); }
            pressKey(SDLK_ESCAPE); check(ce.paused && !ce.next(), "Character Edit: Escape pauses"); ce.onBackButton(app); check(!ce.paused, "Character Edit: Back resumes"); pad(SDL_CONTROLLER_BUTTON_START); pad(SDL_CONTROLLER_BUTTON_DPAD_RIGHT); pad(SDL_CONTROLLER_BUTTON_A);
            const char* nx = ce.next(); check(nx && std::string(nx) == "OPTIONS", "Character Edit: Quit returns to Options");
            app.saveDir = savedDir; app.testRun = run; gApp = was; fs::remove_all(dir);
        }
        {   // content that only one version had, now in both looks
            const auto key = [&](Screen& m, SDL_Keycode k) { SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.keysym.sym = k; m.event(app, e); };
            const bool look = app.dcLook, unlock = app.settings.unlockAll, run = app.testRun; const int set = app.stageSet, style = app.settings.characterStyle; const std::string dlc = app.settings.dlcSkin; App* const was = gApp;
            app.testRun = true; gApp = &app; app.settings.unlockAll = true;
            Stages gba, extra;
            if (loadStageSet(app.root, 1, gba)) {
                check(gba.list.size() == 2500 && stageTitle(gba.list[1750]) == "Simple City" && stageTitle(gba.list[2499]) == "Too many Arrows", "GBA puzzles carry the cartridge's own titles");
                bool named = true; for (const auto& e : gba.list) named = named && !stageTitle(e).empty();
                check(named, "every GBA puzzle has a name");
            }
            if (loadStageSet(app.root, 5, extra)) check(extra.list.size() == 400 && stageTitle(extra.list[0]) == "Go around", "the mobile versions' 16 further puzzle groups load");
            if (app.gbaPuzzlesInstalled())
            { const std::string rom = app.root; const std::filesystem::path none = testTemp() / "ccr_no_sources"; std::filesystem::create_directories(none); app.root = none.string(); app.rouletteLabels = RouletteLabels(); DcOptionsMode o; o.page = DcOptionsMode::kPortPage; o.portRow = App::PortCharEdit;   // nothing was set up: no version's content is offered
              key(o, SDLK_RETURN); check(!o.next() && app.characterEditLabel() == "Character Edit (No ROM)", "Without the GBA ROM Character Edit is closed and says so");
              check(app.downloadCharacters().empty() && !app.gbaPicture(true) && !app.gbaPicture(false) && !app.gbaPuzzlesInstalled() && !gbaBattleBoardsInstalled(app.root) && !gbaChallengeInstalled(app.root) && !app.gbaRouletteInstalled(), "Without the GBA ROM none of its characters, pictures, boards or roulette events are offered");
                { const Settings mine = app.settings; applyRuleSet(app.settings, "gba"); const Settings now = app.rules();
                  check(now.cpuStyle == "dreamcast" && now.battleField == "dreamcast" && now.battleCats == "dreamcast" && now.battleNextBoard == "next" && ruleSetName(now) == "dreamcast" && app.settings.cpuStyle == "gba", "Without the GBA ROM a saved GBA rule set plays by the Dreamcast's rules and stays saved");
                  for (const int row : {App::PortCpu, App::PortBattleCats, App::PortNextBoard}) { app.portSettingChange(row, 1); check(app.portSettingLabel(row).find("No ROM") != std::string::npos, "Without the GBA ROM a GBA rule row says so"); } check(app.settings.cpuStyle == "gba" && app.settings.battleCats == "gba" && app.settings.battleNextBoard == "random", "and does not change");
                  app.settings.battleField = "dreamcast"; app.portSettingChange(App::PortBattleField, 1); check(app.settings.battleField == "mobile", "Battle Field goes to Mobile"); app.portSettingChange(App::PortBattleField, 1); check(app.settings.battleField == "dreamcast", "Battle Field skips the GBA without its ROM");
                  applyRuleSet(app.settings, "dreamcast"); app.portSettingChange(App::PortRuleSet, 1); app.portSettingChange(App::PortRuleSet, 1); check(ruleSetName(app.settings) == "dreamcast", "Rule Set skips the GBA without its ROM"); app.portSettingChange(App::PortRuleSet, -1); check(ruleSetName(app.settings) == "mobile", "in both directions"); app.settings = mine; }
                for (const int set : {0, 1, 2, 4, 5}) { Stages found; check(!loadStageSet(app.root, set, found), "Without its source files a puzzle set is not offered"); }
              app.root = rom; app.rouletteLabels = RouletteLabels(); std::filesystem::remove_all(none); check(app.gbaRomInstalled() && app.gbaPuzzlesInstalled() && app.gbaRouletteInstalled(), "With the GBA ROM they are"); }
            if (GbaEndingMode::available(app)) {   // the GBA's ending
                uint32_t kept[4]; app.loadProgress(); memcpy(kept, app.clr, sizeof kept); memset(app.clr, 0, sizeof app.clr); app.clr[0] = 0x1ffffff;
                GbaEndingMode roll(app, GbaEndingMode::Puzzles); check(roll.unlocked == 0 && roll.music() == App::kGbaRoll, "GBA ending: after Normal, Hard can be selected");
                for (int i = 0; i < 300; ++i) roll.tick(app); check(roll.y == 0x68 + 100, "GBA ending: the roll moves a line every third frame");
                key(roll, SDLK_BACKSPACE); for (int i = 0; i < 100; ++i) roll.tick(app); check(roll.y == 0x68 + 200, "GBA ending: B held makes it three times as fast");
                while (roll.y < GbaEndingMode::kStop) roll.tick(app); for (int i = 0; i < 100; ++i) roll.tick(app); check(roll.y == GbaEndingMode::kStop && !roll.card, "GBA ending: it rests at the last lines");
                for (int i = 0; i < 300 && !roll.card; ++i) roll.tick(app); check(roll.card && !roll.next(), "GBA ending: the words follow"); key(roll, SDLK_RETURN); check(roll.next() != nullptr, "GBA ending: A leaves");
                app.clr[1] = app.clr[2] = app.clr[3] = 0x1ffffff; check(GbaEndingMode(app, GbaEndingMode::Puzzles).unlocked == -1 && GbaEndingMode(app, GbaEndingMode::Challenge).unlocked == -1 && GbaEndingMode(app, GbaEndingMode::All2500).unlocked == 3, "GBA ending: what follows the roll");
                memcpy(app.clr, kept, sizeof kept);
                const bool wasGba = gChallengeGba, wasPage = gMadePage, wasRun = app.testRun; gMadePage = false; app.testRun = true; const uint32_t mask = app.challengeMask; ChallengeMode ch; ch.cur = 24;
                gChallengeGba = true; ch.saveResult(app); ch.confirmResult(app); ch.back = true; const char* to = ch.next(); check(to && std::string(to) == "GBA_ENDING" && app.gbaEnding == GbaEndingMode::Challenge, "GBA Challenge: stage 25 opens the GBA's ending");
                gChallengeGba = false; ch.saveResult(app); check(!ch.gbaEnd, "the Dreamcast and mobile Challenge keep their own ending"); gChallengeGba = wasGba; gMadePage = wasPage; app.testRun = wasRun; app.challengeMask = mask; app.gbaEnding = -1;
            }
            if (app.gbaBank.data.empty()) app.gbaBank.load(app.root + "/gba/sound.bin");
            if (!app.gbaBank.data.empty()) {   // the GBA's BGM Test, SE Test and Records
                app.portSettingChange(App::PortGbaTunes, 1); check(app.portSettingLabel(App::PortGbaTunes) == "GBA BGM Test: 00" && app.optionsSong(true) == App::kGbaSong + 1, "GBA BGM Test: the first tune plays");
                app.portSettingChange(App::PortGbaTunes, -1); check(app.tuneTest == 17 && app.optionsSong(true) == App::kGbaSong + 23, "GBA BGM Test: back from the first tune comes the last"); app.portSettingChange(App::PortGbaTunes, 1); check(app.tuneTest == -1 && app.optionsSong(true) == 5, "GBA BGM Test: after the last tune the menu's own returns");
                app.portSettingChange(App::PortGbaTunes, 1); check(app.optionsSong(false) == 5 && app.tuneTest == -1, "GBA BGM Test ends when the page closes");
                app.portSettingChange(App::PortGbaSounds, -1); check(app.portSettingLabel(App::PortGbaSounds) == "GBA SE Test: 43" && !app.gbaClips[75].empty(), "GBA SE Test: the 44th sound"); app.optionsSong(false);
                const int won = app.settings.gbaWins[0]; app.settings.gbaWins[0] = 7; check(app.portSettingHelp(App::PortGbaRecords).find("4P 7, Team") != std::string::npos, "GBA Records show the rounds won"); app.settings.gbaWins[0] = won;
            }
            if (app.dcOptions.fr.size() >= 10 && !app.costumeSkins().empty()) {
                DcOptionsMode o; o.page = 0; o.genRow = 0; o.genCharacter = 0; app.settings.characterStyle = 0; app.settings.dlcSkin.clear();
                key(o, SDLK_LEFT); check(app.settings.dlcSkin.empty() && app.settings.characterStyle == 0, "Dreamcast Character row stops at Normal");
                for (int i = 0; i < 12; ++i) key(o, SDLK_RIGHT); check(app.settings.dlcSkin == app.costumeSkins().back(), "and ends at the last Download costume");
                o.genRow = 5; key(o, SDLK_RETURN); check(app.settings.dlcSkin.empty(), "Return to Initial Settings takes the costume off");
                o.page = DcOptionsMode::kPortPage; o.portRow = App::PortCharEdit; key(o, SDLK_RETURN); const char* n = o.next(); check(n && std::string(n) == "GBA_CHAR_EDIT", "Dreamcast settings open Character Edit");
            }
            if (app.gbaRomInstalled()) {   // Character Edit on the main menus: the last row in the Mobile look, after Puzzle Edit in the Dreamcast look, and gone without the GBA game's files
                HdMenuMode m; m.phase = 0xf; const int rows = HdMenuMode::count(app); key(m, SDLK_UP); check(m.sel == rows - 1 && HdMenuMode::item(app, m.sel) == HdMenuMode::CharEdit, "Mobile main menu ends with Character Edit");
                key(m, SDLK_RETURN); m.leave = true; const char* n = m.next(); check(n && std::string(n) == "MENU_CHAR_EDIT", "Mobile Character Edit row opens the editor");
                check(HdMenuMode::barY(app, rows - 1) + app.mnBars.box[0].y < 768 && HdMenuMode::barX(app, rows - 1) + app.mnBars.box[0].x <= GW, "and stands on the screen");
                GbaCharEditMode edit; edit.home = "MENU"; edit.leave = true; n = edit.next(); check(n && std::string(n) == "MENU", "Character Edit goes back to the menu it was opened from");
                GbaCharEditMode costumes; costumes.leave = true; n = costumes.next(); check(n && std::string(n) == "OPTIONS", "and to the costumes when opened from there");
                if (DcModeSelect::charRow(app)) {
                    DcModeSelect d; d.selected = 5; key(d, SDLK_DOWN); check(d.selected == DcModeSelect::kCharEdit, "Mode Select has Character Edit after Puzzle Edit"); key(d, SDLK_RETURN); n = d.next(); check(n && std::string(n) == "MENU_CHAR_EDIT", "and it opens the editor");
                    key(d, SDLK_DOWN); check(d.selected == 6, "Network follows Character Edit"); key(d, SDLK_UP); key(d, SDLK_UP); check(d.selected == 5, "and Up goes back to Puzzle Edit");
                    d.selected = 8; key(d, SDLK_DOWN); check(d.selected == 0, "Mode Select wraps from Options to Help");
                    for (int row = 0; row < DcModeSelect::rowCount(app); ++row) { const int i = DcModeSelect::itemAt(app, row); const SDL_Point p = DcModeSelect::rocketAt(app, i); float fx = p.x + 100.0f, fy = p.y + 18.0f; int wx, wy; SDL_RenderSetLogicalSize(app.ren, 640, 480); SDL_RenderLogicalToWindow(app.ren, fx, fy, &wx, &wy);
                        SDL_Event click{}; click.type = SDL_MOUSEBUTTONDOWN; click.button.button = SDL_BUTTON_LEFT; click.button.x = wx; click.button.y = wy; DcModeSelect c; c.selected = i == 0 ? 1 : 0; c.event(app, click); check(c.selected == i, "a click picks the Mode Select row under it"); }
                }
                app.gbaRomFound = false;
                check(HdMenuMode::count(app) == rows - (app.dcEditor.tex ? 1 : 2) && HdMenuMode::barY(app, 1) == HdMenuMode::py[1], "Without the GBA game's files the Mobile menu has no Character Edit, no stage creation without the disc either, and its first places");
                DcModeSelect d; d.selected = 5; key(d, SDLK_DOWN); check(DcModeSelect::rowCount(app) == 8 && d.selected == 6, "nor has Mode Select");
                app.gbaRomFound = true;
            }
            if (app.dcEditor.tex) {
                HdMenuMode m; m.phase = 0xf; for (int up = HdMenuMode::count(app) - 5; up > 0; --up) key(m, SDLK_UP); check(m.sel == 5, "Mobile main menu has Puzzle Edit as its sixth row"); key(m, SDLK_RETURN); m.leave = true; const char* n = m.next();
                check(n && std::string(n) == "DC_EDIT", "Mobile Puzzle Edit opens the editor");
            }
            { DcHelpMode h; const int tr = DcHelpMode::tutorialRow(app); if (tr >= 0) { h.sel = 0; for (int s = 0; s < tr; ++s) key(h, SDLK_DOWN); key(h, SDLK_RETURN); const char* n = h.next(); check(n && std::string(n) == "BASICS", "Dreamcast Help opens the Tutorial"); } const int hr = DcHelpMode::homeRow(app); if (hr >= 0) { h.sel = 0; for (int s = 0; s < hr; ++s) key(h, SDLK_DOWN); key(h, SDLK_RETURN); const char* n = h.next(); check(n && std::string(n) == "GBA_HELP", "Dreamcast Help opens the GBA Homepage"); } }
            app.dcLook = true; app.stageSet = 0; StageSelectMode p;
            if (p.load(app.root, 0) && p.dc() && p.sets.size() > 1) { key(p, SDLK_TAB); check(app.stageSet == p.sets[1] && p.cur == 0, "Dreamcast Stage Select goes to the next puzzle set"); }
            app.dcLook = look; app.settings.unlockAll = unlock; app.testRun = run; app.stageSet = set; app.settings.characterStyle = style; app.settings.dlcSkin = dlc; gApp = was;
        }
        {   // keyboard and controller on the touch-only Mobile menus
            const auto key = [&](Screen& m, SDL_Keycode k) { SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.keysym.sym = k; m.event(app, e); };
            const auto pad = [&](Screen& m, int b) { SDL_Event e{}; e.type = SDL_CONTROLLERBUTTONDOWN; e.cbutton.button = (Uint8)b; m.event(app, e); };
            const bool look = app.dcLook; const int set = app.stageSet; app.dcLook = false; app.stageSet = 0;
            const std::pair<const char*, Sheet*> art[] = {{"hd_font1", &app.hdFont1}, {"hd_ss_bg", &app.ssBg}, {"hd_ss_bubble", &app.ssBubble}, {"hd_ss_cells", &app.ssCells}, {"hd_ss_tab", &app.ssTab},
                {"hd_ss_panel", &app.ssPanel}, {"hd_ss_arrows", &app.ssArrows}, {"loc_en/hd_ss_hdr", &app.ssHdr}};
            for (const auto& [name, sheet] : art) if (!sheet->tex) check(app.loadSheet(app.root + "/ret_all/" + name, *sheet), "Mobile Puzzle select art loads");
            StageSelectMode puzzle;
            const bool loaded = puzzle.load(app.root, 0);
            check(loaded && puzzle.orig(), "Mobile Puzzle select uses the original layout");
            if (loaded && puzzle.orig()) {
                key(puzzle, SDLK_RIGHT); check(puzzle.sel == 0, "Mobile Puzzle select ignores keys while it fades in");
                puzzle.phase = 0x21; puzzle.timer = 0;
                key(puzzle, SDLK_LEFT); check(puzzle.sel == 0, "Mobile Puzzle select stops at the first stage");
                key(puzzle, SDLK_RIGHT); pad(puzzle, SDL_CONTROLLER_BUTTON_DPAD_DOWN); check(puzzle.sel == 6 && puzzle.phase == 0x21, "Mobile Puzzle select moves by key and D-pad");
                pad(puzzle, SDL_CONTROLLER_BUTTON_LEFTSHOULDER); check(puzzle.selPage == 0, "Mobile Puzzle select has no page before the first");
                pad(puzzle, SDL_CONTROLLER_BUTTON_A); check(puzzle.phase == 0x22 && puzzle.chosen == 6 && !puzzle.leaveBack, "Mobile Puzzle select starts the selected stage");
                app.settings.unlockAll = true; puzzle.phase = 0x21; pad(puzzle, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER); check(puzzle.selPage == 1, "Mobile Puzzle select turns the page"); for (int k = 0; k < 200; ++k) puzzle.tick(app); check(puzzle.selPage == 3, "and a held R goes on to the last one"); app.settings.unlockAll = false;
                puzzle.phase = 0x21; pad(puzzle, SDL_CONTROLLER_BUTTON_B); check(puzzle.phase == 0x22 && puzzle.leaveBack, "Mobile Puzzle select goes back");
            }
            if (app.loadBattlePreview() && app.phoneBattleAtlas.ready()) {
                const auto solo = app.battlePreviewPixels(0, false, true);
                const auto team = app.battlePreviewPixels(0, true, true);
                check(team.size() == 910 * 700 && solo.size() == team.size() &&
                      team[40 * 910 + 40] != 0x8080 && team[10 * 910 + 10] == 0x8080 && team != solo,
                      "Retina Battle uses the inset phone field and changes the lids for teams");
            }
            BattleSetupMode setup; setup.frame.state = 0x25;
            key(setup, SDLK_RIGHT); check(setup.frame.team == 1, "Mobile battle set-up switches to Team Battle");
            key(setup, SDLK_LEFT); check(setup.frame.team == 0, "Mobile battle set-up switches back to 4P Battle");
            pad(setup, SDL_CONTROLLER_BUTTON_A); check(setup.frame.pane == 1, "Mobile battle set-up opens the stage page");
            setup.settings.stage = 0; pad(setup, SDL_CONTROLLER_BUTTON_DPAD_RIGHT); key(setup, SDLK_DOWN); check(setup.settings.stage == 6, "Mobile battle set-up picks a stage");
            pad(setup, SDL_CONTROLLER_BUTTON_B); check(setup.frame.pane == 0 && setup.frame.state == 0x25, "Mobile battle set-up returns to the players");
            key(setup, SDLK_RETURN); key(setup, SDLK_RETURN); check(setup.frame.state == 0x27, "Mobile battle set-up starts the match");
            BattleSetupMode leaving; leaving.frame.state = 0x25; key(leaving, SDLK_ESCAPE); for (int t = 0; t < 200; ++t) leaving.tick(app); { const char* to = leaving.next(); check(to && !strcmp(to, "MENU"), "Mobile battle set-up goes back to the menu"); }
            HelpMode help; help.phase = 0x15;
            pad(help, SDL_CONTROLLER_BUTTON_DPAD_DOWN); pad(help, SDL_CONTROLLER_BUTTON_DPAD_UP); check(help.sel == 0, "Mobile Help moves by D-pad");
            pad(help, SDL_CONTROLLER_BUTTON_A); check(help.topic == 0 && help.a34 == 2, "Mobile Help opens a topic");
            help.a34 = 1; pad(help, SDL_CONTROLLER_BUTTON_DPAD_RIGHT); check(help.page == 1, "Mobile Help turns the page");
            pad(help, SDL_CONTROLLER_BUTTON_B); check(help.a32 && help.a34 == 2, "Mobile Help closes a topic");
            for (const auto& [name, sheet] : art) app.freeSheet(*sheet);
            app.dcLook = look; app.stageSet = set;
        }
        {
            BattleSetupMode splitSetup;
            splitSetup.frame.state = 0x25;
            splitSetup.frame.pane = 1;
            splitSetup.frame.team = 0;
            splitSetup.settings.rules.split = true;
            splitSetup.frame.state = 0x27;
            splitSetup.stateTicks = 0;
            for (int i = 0; i < 60 && !splitSetup.destination; ++i) splitSetup.tick(app);
            check(splitSetup.destination && std::string(splitSetup.destination) == "BATTLE_MATCH",
                  "BattleSetupMode split=true launches 4P BATTLE_MATCH");
            BattleSetupMode splitTeam;
            splitTeam.frame.state = 0x27;
            splitTeam.frame.team = 1;
            splitTeam.settings.rules.split = true;
            for (int i = 0; i < 60 && !splitTeam.destination; ++i) splitTeam.tick(app);
            check(splitTeam.destination && std::string(splitTeam.destination) == "BATTLE_MATCH",
                  "BattleSetupMode split=true launches Team BATTLE_MATCH");
        }
        {   // battles draw from the session's stream: no match or round repeats another, unless the seed is fixed
            const auto spawns = [](BattleMode& b) { ccr::Rng r = b.game.gen->rng(); std::vector<float> v; for (int i = 0; i < 8; ++i) v.push_back(r.next()); return v; };
            const auto saved = app.battleRandom;
            for (bool dreamcast : {true, false}) {
                app.battleRandom.live = false;
                std::vector<float> fixed;
                for (int run = 0; run < 2; ++run) {
                    BattleMode b; b.game.dreamcastRng = dreamcast;
                    check(b.load(app.root, 0, 1), "battle with a fixed seed loads");
                    if (run == 0) fixed = spawns(b); else check(spawns(b) == fixed, "a fixed seed repeats its battle");
                }
                app.battleRandom.title();
                std::vector<std::vector<float>> seen;
                for (int match = 0; match < 2; ++match) {
                    BattleMode b; b.game.dreamcastRng = dreamcast;
                    check(b.load(app.root, 0, 1), "battle from the session stream loads");
                    seen.push_back(spawns(b));
                    b.nextRound(); seen.push_back(spawns(b));
                }
                bool distinct = std::find(seen.begin(), seen.end(), fixed) == seen.end();
                for (size_t i = 0; i < seen.size(); ++i) for (size_t j = 0; j < i; ++j) distinct = distinct && seen[i] != seen[j];
                check(distinct, dreamcast ? "Dreamcast matches and rounds never repeat the random stream" : "mobile matches and rounds never repeat the random stream");
            }
            DcAttractMode demo;
            if (demo.loadDemo(app)) {
                BattleMode plain; app.battleRandom.live = false; for (int& level : plain.lv) level = -1; plain.game.dreamcastRng = true;
                check(plain.load(app.root, 0, 0xdead0cabu, nullptr, 0) && spawns(demo) == spawns(plain), "the attract demo keeps its recorded seed");
            }
            app.battleRandom = saved;
        }
        {
            std::string ops;
            float fade = 0.0f;
            const int req = playersFlowStep(0x27, 40, 0, 0, 1, 0, 16384.0f, fade, ops);
            check(req >= 0 || !ops.empty(), "playersFlowStep handles net=1 lobby transition");
        }
        {
            GbaCharSlot drawn; drawn.paint(2, 5, 6, 7);
            SDL_Texture* gbaTex = app.buildGbaCharTexture(drawn);
            int tw = 0, th = 0;
            check(gbaTex != nullptr && SDL_QueryTexture(gbaTex, nullptr, nullptr, &tw, &th) == 0 && tw == 64 && th == 16,
                  "buildGbaCharTexture builds 64x16 ARGB8888 sprite sheet");
            if (gbaTex) SDL_DestroyTexture(gbaTex);

            BattleMode splitDraw;
            check(splitDraw.load(app.root, 0, 1), "BattleMode split-screen draw load");
            splitDraw.splitScreen = true;
            splitDraw.dcProjection = false;
            splitDraw.draw(app, 1.0f); check(SDL_GetRenderTarget(app.ren) == nullptr && !splitDraw.pane && app.splitTex[0], "Split screen: the board is painted once and put before every player");
            splitDraw.paused = true; splitDraw.draw(app, 1.0f); check(app.splitTex[1] != nullptr, "Split screen: every player gets a pause panel"); splitDraw.paused = false;
            {   // the board seen from the side when the clock stops: corners through each game's own camera
                auto closeTo = [](SDL_FPoint p, float x, float y) { return std::fabs(p.x - x) < 0.1f && std::fabs(p.y - y) < 0.1f; };
                check(closeTo(SideView::tablet().at(184, 32), 220.9f, 264.6f) && closeTo(SideView::tablet().at(952, 608), 970.9f, 466.1f) && closeTo(SideView::tablet().at(568, 320, 64), 512.0f, 286.1f), "View from the side: the iPad's camera");
                check(closeTo(SideView::phone().at(122, 8), 212.6f, 189.0f) && closeTo(SideView::phone().at(962, 638), 942.0f, 364.6f) && closeTo(SideView::android().at(122, 8), 212.3f, 155.6f) && closeTo(SideView::android().at(962, 638), 929.7f, 365.6f), "View from the side: the iPhone's and Android's cameras");
                splitDraw.mode = 3; splitDraw.tickAfter(app); splitDraw.draw(app, 1.0f); check(splitDraw.after.on && !app.side && app.splitTex[2] && SDL_GetRenderTarget(app.ren) == nullptr, "View from the side: the board is laid down once the clock has stopped");
            }
            splitDraw.mode = 4; splitDraw.roundWinner = 3; splitDraw.draw(app, 1.0f); check(SDL_GetRenderTarget(app.ren) == nullptr, "Split screen: the results of a far player turn round");

            const auto skins = app.availableDlcSkins();
            check(std::find(skins.begin(), skins.end(), "Cartoony") != skins.end() &&
                  std::find(skins.begin(), skins.end(), "DEChar") != skins.end() &&
                  std::find(skins.begin(), skins.end(), "UFOCow") != skins.end(),
                  "availableDlcSkins discovers Cartoony, DEChar, and UFOCow");
            {
                const std::string prevSkin = app.settings.dlcSkin;
                app.settings.dlcSkin = "Cartoony";
                const bool loadedSkin = app.ensureDlcSkinTextures();
                int dw = 0, dh = 0;
                const bool texOk = loadedSkin && app.dlcSkinTex[0] && SDL_QueryTexture(app.dlcSkinTex[0].get(), nullptr, nullptr, &dw, &dh) == 0 && dw == 32 && dh == 32;
                check(texOk, "ensureDlcSkinTextures decodes Cartoony.VMS 32x32 textures");
                if (texOk) {
                    BattleMode dlcBattle;
                    check(dlcBattle.load(app.root, 0, 1), "BattleMode loads with Cartoony DLC skin");
                    dlcBattle.draw(app, 1.0f);
                }
                app.settings.dlcSkin = prevSkin;
                app.ensureDlcSkinTextures();
            }
            {
                const std::string prevSave = app.saveDir;
                const std::string prevSkin = app.settings.dlcSkin;
                const std::filesystem::path gbaDir = testTemp() / "ccr_test_gba_custom";
                std::filesystem::create_directories(gbaDir);
                app.saveDir = gbaDir.string();
                GbaCharSlot drawn;
                drawn.setColorRgb5(1, 31, 0, 16);
                for (int d = 0; d < GbaCharSlot::kFrames; ++d)
                    for (int y = 3; y < 13; ++y)
                        for (int x = 3; x < 13; ++x)
                            drawn.paint(d, x, y, 1);
                const bool run = app.testRun; app.testRun = false; check(app.saveGbaSlot(0, drawn), "saveGbaSlot writes gba_char_slot0.bin"); app.testRun = run;
                app.settings.dlcSkin = "GBA_CUSTOM";
                const bool gbaOk = app.ensureGbaCharTexture();
                int gw = 0, gh = 0;
                check(gbaOk && app.gbaCharTex && SDL_QueryTexture(app.gbaCharTex.get(), nullptr, nullptr, &gw, &gh) == 0 && gw == 64 && gh == 16,
                      "ensureGbaCharTexture loads gba_char_slot0.bin as 64x16 sheet");
                if (gbaOk) {
                    BattleMode gbaBattle;
                    check(gbaBattle.load(app.root, 0, 1), "BattleMode loads with GBA_CUSTOM sprite");
                    gbaBattle.draw(app, 1.0f);
                    Sim line; line.ents.resize(4); for (int k = 0; k < 4; ++k) { line.ents[(size_t)k].mouse = true; line.ents[(size_t)k].heading = k; } app.resetEntityAnim(); app.stepAngles(line);
                    gbaBattle.game.sim.ents = line.ents; gbaBattle.draw(app, 1.0f); check(app.customFace.size() >= 4 && app.customFace[0] == 1 && app.customFace[1] == 1 && app.customFace[2] == 0 && app.customFace[3] == 0, "A drawn character faces right for right and down, left for left and up");
                    gbaBattle.game.sim.ents[0].heading = 3; gbaBattle.game.sim.ents[2].heading = 1; gbaBattle.draw(app, 1.0f); check(app.customFace[0] == 1 && app.customFace[2] == 0, "Turning up or down it keeps its side");
                    check(!app.gbaCatTex, "A character with only a mouse leaves the cats as they are"); app.testRun = false; app.saveGbaSlot(1, drawn); check(app.ensureGbaCharTexture() && app.gbaCharTex && app.gbaCatTex, "The second file of a character is its cat"); app.deleteGbaSlot(0); check(app.ensureGbaCharTexture() && !app.gbaCharTex && app.gbaCatTex && app.costumeSkins().back() == "GBA_CUSTOM", "A character with only a cat can be worn"); app.testRun = run;
                    for (auto& en : gbaBattle.game.sim.ents) en.mouse = false; gbaBattle.game.sim.ents[1].gbaEaten = 60; gbaBattle.draw(app, 1.0f);
                }
                app.settings.dlcSkin = prevSkin;
                app.saveDir = prevSave;
                app.ensureGbaCharTexture();
                std::filesystem::remove_all(gbaDir);
            }
            {
                BattleSetupMode setup; setup.frame.state = 0x25; setup.settings.stage = 2; setup.goOnline(app, true); const char* to = setup.next();
                check(to && std::string(to) == "NET_HOST" && app.online.rules.stage == 2, "Host on the player screen opens the online screens with the chosen stage");
                setup.goOnline(app, false); to = setup.next(); check(to && std::string(to) == "NET_JOIN", "Join on the player screen opens the online screens");
            }
            {
                const std::string stagesPath = app.root + "/battle_stages.bin";
                FILE* bf = fopen(stagesPath.c_str(), "rb");
                if (bf) {
                    uint32_t bn = 0; fread(&bn, 4, 1, bf);
                    Stage st24{}; bool found24 = false;
                    for (uint32_t i = 0; i < bn; ++i) {
                        uint8_t hdr[4]; uint8_t walls[237]; char title[32];
                        if (fread(hdr, 1, 4, bf) != 4 || fread(st24.tiles, 1, 108, bf) != 108 ||
                            fread(walls, 1, 237, bf) != 237 || fread(title, 1, 32, bf) != 32) break;
                        for (int r = 0; r < 10; ++r) for (int c = 0; c < 12; ++c) st24.hw[r * 12 + c] = walls[25 * r + c];
                        for (int r = 0; r < 9; ++r) for (int c = 0; c < 13; ++c) st24.vw[r * 13 + c] = walls[25 * r + 12 + c];
                        if (hdr[0] == 3 && (hdr[2] | (hdr[3] << 8)) == 24) { found24 = true; break; }
                    }
                    fclose(bf);
                    if (found24) {
                        ChallengeBattleGame cb; cb.cpuClock = false;   // tools/oracle/challenge_probe.py calls ChallengeLoop alone: its clock stays at 0
                        cb.start(st24, 24, 3000u);
                        int phase4At = -1, phase5At = -1, w8At4850 = -1;
                        for (int fr = 1; fr <= 5100; ++fr) {
                            if (fr >= 480 && (fr - 480) % 40 == 0) {
                                const int k = (fr - 480) / 40;
                                const uint32_t h = (3000u * 1000003u + (uint32_t)k * 7919u) * 2654435761u;
                                cb.placeArrow((int)(h % 12), (int)((h >> 8) % 9), (int)((h >> 16) % 4));
                            }
                            cb.tick();
                            if (fr == 4850) w8At4850 = cb.teamScore(0);
                            if (phase4At < 0 && cb.phase == ChallengeBattleGame::Success) phase4At = fr;
                            if (phase5At < 0 && cb.phase == ChallengeBattleGame::Result) phase5At = fr;
                        }
                        check(w8At4850 == 8 && phase4At == 4860 && phase5At == 5070,
                              "Challenge stage 24 seed 3000 matches original (w8=8 @ f4850, phase 4 @ f4860, phase 5 @ f5070)");
                    }
                }
            }
            {
                const std::string stagesPath = app.root + "/battle_stages.bin";
                FILE* bf = fopen(stagesPath.c_str(), "rb");
                if (bf) {
                    uint32_t bn = 0; fread(&bn, 4, 1, bf);
                    Stage st0{}; bool found0 = false;
                    for (uint32_t i = 0; i < bn; ++i) {
                        uint8_t hdr[4]; uint8_t walls[237]; char title[32];
                        if (fread(hdr, 1, 4, bf) != 4 || fread(st0.tiles, 1, 108, bf) != 108 ||
                            fread(walls, 1, 237, bf) != 237 || fread(title, 1, 32, bf) != 32) break;
                        for (int r = 0; r < 10; ++r) for (int c = 0; c < 12; ++c) st0.hw[r * 12 + c] = walls[25 * r + c];
                        for (int r = 0; r < 9; ++r) for (int c = 0; c < 13; ++c) st0.vw[r * 13 + c] = walls[25 * r + 12 + c];
                        if (hdr[0] == 2) { found0 = true; break; }
                    }
                    fclose(bf);
                    if (found0) {
                        bool same = false;   // the capture did not record the shared clock the computers read: one of its first 32 values must give the capture's battle
                        for (int clock = 0; clock < 32 && !same; ++clock) {
                            BattleGame bg;
                            bg.dreamcastRng = true;
                            bg.freezeOnRoll = true;
                            bg.rotateOwn = false;
                            bg.gtOff = -1;
                            bg.setCpu(1, 0); bg.setCpu(2, 0); bg.setCpu(3, 0);
                            bg.cpuEnv.globalTime = clock;
                            bg.start(st0, 0x0002b0f5u);
                            for (int t = 0; t < 464; ++t) bg.tick();
                            same = bg.gen->rng().dreamcastState() == 0xdcc0a294u;
                        }
                        check(same,
                              "SH-4 whole-battle 4P parity: 464 ticks from 0x0002b0f5 end at 0xdcc0a294");
                    }
                }
            }
            {
                ChallengeSelectMode cs;
                cs.progress.mask = ChallengeSelectMode::kRegularClearMask;
                check(cs.finalUnlocked(), "ChallengeSelectMode unlocks End capsule when stages 0..23 are cleared");
                cs.selected = 23;
                cs.move(app, 1);
                check(cs.selected == 24, "ChallengeSelectMode navigates into End capsule when unlocked");

                BattleMode splitInput;
                for (int& level : splitInput.lv) level = -1;
                check(splitInput.load(app.root, 0, 1), "BattleMode split-screen input test loads");
                splitInput.splitScreen = true; splitInput.dcProjection = false; splitInput.intro = 120; splitInput.mode = 2;
                int winW = 1, winH = 1; SDL_GetWindowSize(SDL_RenderGetWindow(app.ren), &winW, &winH);
                auto finger = [&](uint32_t type, int id, float x, float y) { int wx = 0, wy = 0; SDL_RenderSetLogicalSize(app.ren, GW, GH); SDL_RenderLogicalToWindow(app.ren, x, y, &wx, &wy); SDL_Event t{}; t.type = type; t.tfinger.fingerId = id; t.tfinger.x = (float)wx / (float)winW; t.tfinger.y = (float)wy / (float)winH; splitInput.event(app, t); };
                // Four fingers at once, each a player at their own side of the table: board (0, 0) lies at (35, 400), (604, 400) and, turned round, (989, 368), (420, 368); cells are 32 wide.
                const float at[4][2] = {{35 + 2.5f * 32, 400 + 2.5f * 32}, {604 + 4.5f * 32, 400 + 4.5f * 32}, {989 - 5.5f * 32, 368 - 3.5f * 32}, {420 - 7.5f * 32, 368 - 6.5f * 32}};
                const int cell[4][3] = {{2, 2, 3}, {4, 4, 3}, {5, 3, 1}, {7, 6, 1}};   // all four swipe to the right of the screen: left for the far side
                splitInput.game.sim.coll[2][2] &= ~0xF00; for (const auto& t : cell) splitInput.game.sim.coll[t[1]][t[0]] &= ~0xF00;
                for (int p = 0; p < 4; ++p) finger(SDL_FINGERDOWN, 10 + p, at[p][0], at[p][1]);
                bool all = true; for (const auto& f : splitInput.fingers) all = all && f.drag.on; check(all, "Split screen: four fingers hold four players' boards at once");
                for (int p = 0; p < 4; ++p) finger(SDL_FINGERMOTION, 10 + p, at[p][0] + 25, at[p][1]);
                splitInput.draw(app, 1.0f);
                for (int p = 0; p < 4; ++p) finger(SDL_FINGERUP, 10 + p, at[p][0] + 25, at[p][1]);
                for (int p = 0; p < 4; ++p) { bool has = false; for (const auto& ar : splitInput.game.sim.arrows) has = has || (ar.live && ar.owner == p && ar.x == cell[p][0] && ar.y == cell[p][1] && ar.dir == cell[p][2]); check(has, "Split screen: each player's swipe puts their own arrow, seen from their side"); }
                finger(SDL_FINGERDOWN, 20, 510, 27); check(splitInput.paused && splitInput.pausedBy >= 2, "Split screen: the far Pause label pauses");
                finger(SDL_FINGERDOWN, 21, 100, 250); check(splitInput.paused && splitInput.pauseQuit, "Split screen: a far player's Quit is chosen first");
                finger(SDL_FINGERDOWN, 22, 670, 515); check(splitInput.paused && !splitInput.pauseQuit, "Split screen: another player goes back to Resume");
                finger(SDL_FINGERDOWN, 23, 350, 250); check(!splitInput.paused && !splitInput.back, "Split screen: a second touch on Resume goes on");

                if (app.models3d.find("roulette")) {   // a roll repaints only the faces that differ: the same picture as painting all of it
                    const Model3D* drum = app.models3d.find("roulette"); const size_t tex = drum->matTex[drum->tris[0].mat]; bool same = true; int rolls = 0;
                    for (int spin = 0; spin < 40; ++spin) { const int outcome = (spin * 7) % 13; app.paintDrumAhead(); app.prepareRoulette(true, outcome, spin % 9 != 0, spin); const auto quick = app.models3d.cpuPixels[tex]; app.rouletteKey.clear(); app.drumShown.clear(); app.prepareRoulette(true, outcome, spin % 9 != 0, spin); same &= quick == app.models3d.cpuPixels[tex]; ++rolls; }
                    check(same && rolls == 40, "Roulette drum: painting the faces that differ gives the whole drum");
                }
                netPagesTest(app);
            }

            DcEditMode ex;
            ex.st.tiles[2] = T_MouseS;
            ex.titleConfirmed = true; ex.titleInput = "ExportTest";
            const std::filesystem::path exDir = testTemp() / "ccr_test_export";
            check(ex.exportVmsPair(exDir.string(), 3), "DcEditMode exportVmsPair writes VMS+VMI");
            std::vector<uint8_t> vmsBytes;
            if (FILE* f = fopen((exDir / "CCRE03.VMS").string().c_str(), "rb")) {
                fseek(f, 0, SEEK_END); const long sz = ftell(f); rewind(f);
                if (sz > 0) { vmsBytes.resize((size_t)sz); if (fread(vmsBytes.data(), 1, (size_t)sz, f) != (size_t)sz) vmsBytes.clear(); }
                fclose(f);
            }
            VmsPuzzle decoded;
            check(!vmsBytes.empty() &&
                  vms::readEditFile(vmsBytes, decoded) == 3 &&
                  decoded.title.substr(0, 10) == "ExportTest",
                  "DcEditMode exportVmsPair round-trips via vms::readEditFile");
            std::error_code ec; std::filesystem::remove_all(exDir, ec);

            {
                int origW = 0, origH = 0;
                SDL_GetWindowSize(app.win, &origW, &origH);
                SDL_SetWindowSize(app.win, 2800, 1320);
                SDL_RenderSetLogicalSize(app.ren, GW, GH);
                ccrResetLogicalViewport(app.ren);
                float sx1 = 0, sy1 = 0, cx1 = 0, cy1 = 0;
                SDL_RenderWindowToLogical(app.ren, 1400, 660, &sx1, &sy1);
                ccrWindowToLogical(app.ren, 1400, 660, &cx1, &cy1);
                SDL_RenderSetLogicalSize(app.ren, 640, 480);
                ccrResetLogicalViewport(app.ren);
                float sx2 = 0, sy2 = 0, cx2 = 0, cy2 = 0;
                SDL_RenderWindowToLogical(app.ren, 1400, 660, &sx2, &sy2);
                ccrWindowToLogical(app.ren, 1400, 660, &cx2, &cy2);
                check(std::fabs(cx1 - 512.0f) < 1.0f && std::fabs(cy1 - 384.0f) < 1.0f &&
                      std::fabs(sx1 - cx1) < 1.5f && std::fabs(sy1 - cy1) < 1.5f &&
                      std::fabs(cx2 - 320.0f) < 1.0f && std::fabs(cy2 - 240.0f) < 1.0f &&
                      std::fabs(sx2 - cx2) < 1.5f && std::fabs(sy2 - cy2) < 1.5f,
                      "ccrResetLogicalViewport keeps widescreen 1024x768 and 640x480 logical viewports centered");

                auto logicalToWin = [&](int lw, int lh, float lx, float ly) -> std::pair<int, int> {
                    SDL_RenderSetLogicalSize(app.ren, lw, lh);
                    int wx = 0, wy = 0;
                    SDL_RenderLogicalToWindow(app.ren, lx, ly, &wx, &wy);
                    return {wx, wy};
                };

                if (app.downloadCharacters().size() == 6) {
                    using HM = GbaHelpMode; using CE = GbaCharEditMode; using SE = GbaStageEditMode;
                    const bool dc = app.dcLook; app.dcLook = true;
                    for (Uint32 device : {Uint32(0), Uint32(SDL_TOUCH_MOUSEID)}) {
                        auto clickRow = [&](Screen& screen, SDL_Rect r, int w = 640, int h = 480) {
                            auto [wx, wy] = logicalToWin(w, h, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
                            SDL_Event e{}; e.type = SDL_MOUSEBUTTONDOWN; e.button.button = SDL_BUTTON_LEFT; e.button.which = device;
                            e.button.x = wx; e.button.y = wy; screen.event(app, e); e.type = SDL_MOUSEBUTTONUP; screen.event(app, e);
                        };
                        CE editor; editor.page = CE::Download;
                        for (int i : {5, 4, 1, 2, 3, 0}) {
                            HM home; home.go(HM::Downloads2);
                            clickRow(home, {153 + 40 * (i % 2), 84 + 16 * (i / 2), 2, 2}, HM::W, HM::H);
                            check(home.download == i, "Help picks the current character at the lower left of each red button");
                            clickRow(editor, CE::originalRect(CE::Disc, i));
                            check(editor.page == CE::List && editor.incoming && editor.incoming->name == app.downloadCharacters()[(size_t)i].name, "One press picks the new download");
                            editor.back(app);
                        }
                        editor.back(app); editor.openList(app, CE::Save);
                        clickRow(editor, CE::rowRect(CE::Disc, 4));
                        check(editor.row == 4 && (editor.page == CE::Name || editor.page == CE::Ask), "One press opens the character file");
                        editor.back(app);
                        SE stage; clickRow(stage, stage.kindRow(CE::Disc, 2));
                        check(stage.view == SE::ChallengeList, "One press opens the challenge list");
                        clickRow(stage, stage.kindRow(CE::Disc, 1));
                        check(stage.view == SE::Board && stage.kind == SE::G::RunAway, "One press chooses the challenge");
                        for (int kind = 0; kind < SE::G::Kinds; ++kind) {
                            SE board;
                            board.open(app, kind);
                            for (int y = 0; y < 9; ++y) for (int x = 0; x < 12; ++x)
                                check(board.made.at(x, y) == ((x == 0 ? 0x4000 : x == 11 ? 0x1000 : 0) |
                                                             (y == 0 ? 0x8000 : y == 8 ? 0x2000 : 0)),
                                      "New stage matches the ROM perimeter");
                            board.press(app, CE::BtnA);
                            check(board.made.at(0, 0) == 0x4000 && board.made.at(0, 8) == 0x4000,
                                  "Opening the top edge also opens the bottom");
                            board.question(app, SE::NewBoard);
                            board.answerStage(app, true);
                            check(board.made.at(0, 0) == 0xc000 && board.made.at(0, 8) == 0x6000,
                                  "Create New restores both edges");
                        }
                        stage.view = SE::Slots; clickRow(stage, SE::slotRect(CE::Disc, 1));
                        check(stage.slotRow == 1 && (stage.page == CE::Name || stage.asking == SE::Overwrite), "One press opens the stage file");
                        stage.back(app);
                        for (int prompt : {SE::Overwrite, SE::Remove}) {
                            stage.view = SE::Slots;
                            stage.question(app, prompt);
                            for (auto skin : {CE::Disc, CE::Tablet, CE::Phone}) {
                                const SDL_Rect box = stage.messageBox(skin), no = stage.answerBox(skin, false);
                                check(box.y >= SE::slotPicture(skin).y && no.y >= box.y && no.y + no.h <= box.y + box.h,
                                      "Named stage dialog clears the comment and contains No");
                            }
                            clickRow(stage, stage.answerBox(CE::Disc, false));
                            check(stage.view == SE::Slots && stage.asking == SE::NoQuestion && stage.slotRow == 1,
                                  "One press on No keeps the selected Challenge file");
                        }
                        SE files;
                        files.kind = SE::G::FourPlayer;
                        files.openSlots(app);
                        const SDL_Rect last = SE::slotRect(CE::Disc, 5);
                        clickRow(files, {last.x, last.y + last.h, last.w, 36});
                        check(files.view == SE::Slots && files.slotTop == 5, "The page arrow clears the file footer");
                        const SDL_Rect first = SE::slotRect(CE::Disc, 0);
                        clickRow(files, {first.x, first.y - 34, first.w, 34});
                        check(files.view == SE::Slots && files.slotTop == 0, "The upper arrow returns to the first page");
                    }
                    app.dcLook = dc;
                }
                DcHelpMode help;
                auto [hx, hy] = logicalToWin(640, 480, 320.0f, 168.0f);
                SDL_Event tev{};
                tev.type = SDL_MOUSEBUTTONDOWN;
                tev.button.button = SDL_BUTTON_LEFT;
                tev.button.which = SDL_TOUCH_MOUSEID;
                tev.button.x = hx; tev.button.y = hy;
                help.event(app, tev);
                check(help.sel == 0 && (help.page >= 0 || help.leave),
                      "DcHelpMode responds to widescreen touch tap on topic row");
                if (help.page >= 0) {
                    help.onBackButton(app);
                    check(help.page < 0, "DcHelpMode onBackButton returns from topic page to menu");
                }

                DcOptionsMode dcOpt;
                auto [ox, oy] = logicalToWin(640, 480, 300.0f, (float)DcOptionsMode::kRows[DcOptionsMode::kPortMenuRow]);
                tev.button.x = ox; tev.button.y = oy;
                dcOpt.event(app, tev);
                check(dcOpt.sel == DcOptionsMode::kPortMenuRow && dcOpt.page == DcOptionsMode::kPortPage,
                      "DcOptionsMode widescreen touch opens Re-Nyastered Settings row");
                dcOpt.onBackButton(app);
                check(dcOpt.page == -1, "DcOptionsMode onBackButton closes subpage");

                ChallengeMode chTouch;
                if (chTouch.load(app.root, 0)) {
                    chTouch.skipIntro(app);
                    for (int t = 0; t < 180 && chTouch.phase() != ChallengeGame::Play; ++t) chTouch.tick(app);
                    int tx = 4, ty = 4;
                    for (int r = 1; r < kRows - 1; ++r)
                        for (int c = 1; c < kCols - 1; ++c)
                            if ((chTouch.simRef().coll[r][c] & 0xF00) == 0) { tx = c; ty = r; r = kRows; break; }
                    const FieldLayout cf = chTouch.pf(app);
                    auto [c0x, c0y] = logicalToWin(GW, GH, cf.x(tx + 0.5f), cf.y(ty + 0.5f));
                    auto [c1x, c1y] = logicalToWin(GW, GH, cf.x(tx + 0.5f) + 8.0f, cf.y(ty + 0.5f) + 4.0f);
                    auto [c2x, c2y] = logicalToWin(GW, GH, cf.x(tx + 0.5f) + 42.0f, cf.y(ty + 0.5f));
                    tev.type = SDL_MOUSEBUTTONDOWN; tev.button.x = c0x; tev.button.y = c0y;
                    chTouch.event(app, tev);
                    tev.type = SDL_MOUSEBUTTONUP; tev.button.x = c1x; tev.button.y = c1y;
                    chTouch.event(app, tev);
                    chTouch.tick(app); chTouch.tick(app);
                    check(chTouch.simRef().arrows.empty() && chTouch.touchInput && !chTouch.mouseCursor,
                          "Touch tap jitter within deadzone does not place accidental arrow or spawn desktop cursor");
                    tev.type = SDL_MOUSEBUTTONDOWN; tev.button.x = c0x; tev.button.y = c0y;
                    chTouch.event(app, tev);
                    tev.type = SDL_MOUSEBUTTONUP; tev.button.x = c2x; tev.button.y = c2y;
                    chTouch.event(app, tev);
                    chTouch.tick(app); chTouch.tick(app);
                    bool eastArrow = false;
                    for (const auto& ar : chTouch.simRef().arrows)
                        if (ar.live && ar.x == tx && ar.y == ty && ar.dir == 3) eastArrow = true;
                    check(eastArrow, "ChallengeMode touch swipe places directional arrow (East)");
                }

                {   // Mobile Options: rows, sub pages and volume with keys
                    OptionsMode options; options.phase = 0x12; options.fade = 0;
                    auto press = [&](SDL_Keycode key) { SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.keysym.sym = key; options.event(app, e); };
                    press(SDLK_DOWN); check(options.sel == 1, "Down moves to the next Mobile Options row");
                    press(SDLK_RETURN); check(options.sub == 1, "Enter opens Sounds");
                    const int music = app.musicVol, effects = app.sfxVol; app.musicVol = 100;
                    press(SDLK_UP); check(options.slider == 0, "Up selects the music volume");
                    press(SDLK_RIGHT); check(app.musicVol == 113 && app.sfxVol == effects, "Right raises only the selected volume");
                    app.musicVol = music;
                    press(SDLK_ESCAPE); check(options.sub == 0 && options.phase == 0x12, "Escape returns from Sounds to the Mobile Options list");
                    press(SDLK_UP); check(options.sel == 5, "Up wraps to the last Mobile Options row, not the back arrow");
                    press(SDLK_ESCAPE); check(options.phase == 0x13 && options.chosen == 7, "Escape leaves Mobile Options");
                }
                {   // Mobile Battle: the Pause label is a button, and its menu takes keys
                    const bool look = app.dcLook; app.dcLook = false;
                    BattleMode pausing; pausing.lv[0] = -1;
                    if (check(pausing.load(app.root, 0, 1), "Mobile Battle loads for the pause checks"); !pausing.dcProjection) {
                        for (int t = 0; t < 600 && pausing.mode != 2; ++t) pausing.tick(app);
                        auto tap = [&](float x, float y) { auto [wx, wy] = logicalToWin(GW, GH, x, y); tev.type = SDL_MOUSEBUTTONDOWN; tev.button.x = wx; tev.button.y = wy; pausing.event(app, tev); };
                        auto press = [&](SDL_Keycode key) { SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.keysym.sym = key; pausing.event(app, e); };
                        tap(82.0f, 720.0f); check(pausing.mode == 2 && pausing.paused, "Mobile Battle pauses with a tap on its Pause label");
                        press(SDLK_RETURN); check(!pausing.paused && !pausing.back, "Enter resumes from the Mobile Battle pause menu");
                        tap(82.0f, 720.0f); press(SDLK_RIGHT); press(SDLK_RETURN);
                        check(!pausing.paused && pausing.back, "Right and Enter quit from the Mobile Battle pause menu");
                    } else check(false, "Mobile Battle has the mobile layout");
                    app.dcLook = look;
                }

                {   // Mobile Layout: Auto / Phone / Tablet, and the phone layout's own touch areas
                    const bool look = app.dcLook, wanted = app.phoneWanted; const Settings kept = app.settings; const std::string dir = app.saveDir, ret = app.retDir;
                    namespace fs = std::filesystem; const fs::path tmp = testTemp() / "ccr_phone_layout_test"; fs::remove_all(tmp); fs::create_directories(tmp);
                    app.saveDir = tmp.string(); app.dcLook = false;
                    check(!App::smallScreen(0) && App::smallScreen(6.9f) && !App::smallScreen(7.0f) && !App::smallScreen(24), "Mobile Layout: only a known screen under 7 inches is small");
                    auto saved = [&] { std::ifstream in(tmp / "settings.ini", std::ios::binary); return std::string(std::istreambuf_iterator<char>(in), {}); };
                    const std::string root = app.root; fs::create_directories(tmp / "bare"); app.root = (tmp / "bare").string(); app.settings.mobileLayout = "phone"; ccrSetEnv("CCR_LAYOUT", "", 1); app.resolveLayout();
                    check(!app.phoneLayout() && app.portSettingLabel(App::PortLayout) == "Mobile Layout: Phone (No Art)", "Mobile Layout: without the iPhone art the tablet layout stays, and the setting says so");
                    fs::create_directories(tmp / "art/ret_all/phone_ret"); std::ofstream(tmp / "art/ret_all/phone_ret/layout.bin") << 1; app.root = (tmp / "art").string();
                    app.settings.mobileLayout = "tablet"; app.resolveLayout(); check(app.phoneLayout() && app.portSettingLabel(App::PortLayout) == "Mobile Layout: Tablet (No Art)", "Mobile Layout: without the iPad art the phone's screens stay, and the setting says so");
                    std::ofstream(tmp / "art/hd10_layout.bin") << 1;   // the setting itself needs only these files
                    app.settings.mobileLayout = "auto"; app.resolveLayout(); const bool automatic = app.phoneWanted;
                    app.portSettingChange(App::PortLayout, 1);
                    check(app.settings.mobileLayout == "phone" && app.phoneLayout() && app.portSettingLabel(App::PortLayout) == "Mobile Layout: Phone" && saved().find("mobile_layout = phone") != std::string::npos, "Mobile Layout: Phone is chosen, used and saved");
                    app.dcLook = true; check(!app.phoneLayout(), "Mobile Layout leaves the Dreamcast look alone"); app.dcLook = false;
                    app.portSettingChange(App::PortLayout, 1);
                    check(app.settings.mobileLayout == "tablet" && !app.phoneLayout() && saved().find("mobile_layout = tablet") != std::string::npos, "Mobile Layout: Tablet is chosen, used and saved");
                    app.portSettingChange(App::PortLayout, 1); check(app.settings.mobileLayout == "auto" && app.phoneWanted == automatic, "Mobile Layout: Auto goes back to the screen's own size");
                    app.portSettingChange(App::PortLayout, -1); check(app.settings.mobileLayout == "tablet", "Mobile Layout also steps backwards");
                    app.root = root; app.settings.mobileLayout = "phone"; app.resolveLayout(); app.retDir = app.root + "/ret_all/"; app.retLoaded = app.retLayLoaded = false; app.retTexts.clear(); app.retCache.clear();   // read afresh from the assets
                    SDL_Event ev{}; ev.button.button = SDL_BUTTON_LEFT;
                    auto touch = [&](Screen& screen, float x, float y) { auto [wx, wy] = logicalToWin(App::kPhW, App::kPhH, x, y); ev.type = SDL_MOUSEBUTTONDOWN; ev.button.which = SDL_TOUCH_MOUSEID; ev.button.x = wx; ev.button.y = wy; screen.event(app, ev); };
                    const bool haveRetina = std::filesystem::exists(app.retDir + "phone_ret/layout.bin") || std::filesystem::exists(app.retDir + "phone_and/layout.bin"); check(!haveRetina || (app.retReady() && app.retBattleReady()), "The extracted iPhone or Android phone screens load");
                    if (app.retReady()) {
                        BattleSetupMode setup; setup.frame.state = 0x25;
                        const int before = app.settings.handicap[1]; touch(setup, 361, (float)BattleSetupMode::kPhoneHcapY + 23);
                        check(app.settings.handicap[1] == (before + 1) % 6 && saved().find("handicap") != std::string::npos, "Phone battle set-up: a tap on Handicap changes and saves it");
                        touch(setup, 918, 598); check(setup.frame.pane == 1, "Phone battle set-up: the right arrow opens the stage page");
                        touch(setup, 42, 598); check(setup.frame.pane == 0 && setup.frame.state == 0x25, "Phone battle set-up: the left arrow returns to the players");
                        touch(setup, 42, 598); check(setup.frame.state == 0x26, "Phone battle set-up: the left arrow leaves");
                    }
                    if (app.retBattleReady()) {
                        BattleMode battle; battle.lv[0] = -1; check(battle.load(app.root, 0, 1) && battle.phoneArt, "Phone Battle loads with the phone's screen");
                        for (int t = 0; t < 600 && battle.mode != 2; ++t) battle.tick(app);
                        touch(battle, 60, 595); check(battle.paused, "Phone Battle: a tap on Pause pauses");
                        touch(battle, 480, 500); check(battle.paused && !battle.back, "Phone Battle: a tap beside the buttons does nothing");
                        touch(battle, 228, 215); check(!battle.paused && !battle.back, "Phone Battle: a tap on Resume resumes");
                        touch(battle, 60, 595); touch(battle, 718, 215); check(!battle.paused && battle.back, "Phone Battle: a tap on Quit leaves");
                    }
                    auto key = [&](Screen& screen, SDL_Keycode code) { SDL_Event k{}; k.type = SDL_KEYDOWN; k.key.keysym.sym = code; screen.event(app, k); };
                    auto pad = [&](Screen& screen, SDL_GameController* c, int button) { SDL_Event b{}; b.type = SDL_CONTROLLERBUTTONDOWN; b.cbutton.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)); b.cbutton.button = (Uint8)button; screen.event(app, b); };
                    if (app.retPuzzleReady()) {
                        const int set = app.stageSet; const bool run = app.testRun, loaded = app.clrLoaded; uint32_t clr[4]; memcpy(clr, app.clr, sizeof clr);
                        app.stageSet = 0; app.testRun = false; app.clrLoaded = true; memset(app.clr, 0, sizeof app.clr);
                        PuzzleMode puzzle; check(puzzle.load(app.root, 0) && puzzle.phoneArt, "Phone Puzzle loads with the phone's screen"); puzzle.introAge = 120;
                        touch(puzzle, 50, 610); check(puzzle.paused, "Phone Puzzle: a tap on Pause pauses");
                        touch(puzzle, 470, 320); check(puzzle.paused && !puzzle.back, "Phone Puzzle: a tap between the pause buttons does nothing");
                        touch(puzzle, 250, 320); check(!puzzle.paused && !puzzle.back, "Phone Puzzle: a tap on Resume resumes");
                        touch(puzzle, 50, 40); check(puzzle.state == 1 && puzzle.running && !puzzle.dash, "Phone Puzzle: a tap on Start starts the mice");
                        touch(puzzle, 50, 40); check(puzzle.dash, "Phone Puzzle: a second tap runs at double speed");
                        touch(puzzle, 50, 130); check(puzzle.state == 0 && !puzzle.running, "Phone Puzzle: a tap on Cancel stops the mice");
                        touch(puzzle, 50, 610); key(puzzle, SDLK_RIGHT); check(puzzle.pauseQuit, "Phone Puzzle: Right moves to Quit"); key(puzzle, SDLK_RETURN); check(puzzle.back, "Phone Puzzle: Enter on Quit leaves");
                        puzzle.back = false; puzzle.paused = puzzle.pauseQuit = false;
                        touch(puzzle, 50, 610); touch(puzzle, 700, 320); check(puzzle.back, "Phone Puzzle: a tap on Quit leaves"); puzzle.back = false;
                        auto cleared = [&] { puzzle.state = 2; puzzle.running = false; puzzle.dash = false; puzzle.clearFrames = 0; puzzle.recordClear(app); for (int t = 0; t < 400 && !puzzle.resultReady(); ++t) puzzle.tick(app); };
                        cleared(); check(puzzle.resultReady() && app.isCleared(0) && fs::exists(tmp / "progress.bin"), "Phone Puzzle: a clear is saved");
                        touch(puzzle, 480, 510); check(puzzle.cur == 0 && !puzzle.back, "Phone Puzzle result: a tap between the buttons does nothing");
                        touch(puzzle, 480, 460); check(puzzle.cur == 1 && puzzle.state == 0, "Phone Puzzle result: a tap on Next opens the next puzzle");
                        cleared(); key(puzzle, SDLK_RETURN); check(puzzle.cur == 2, "Phone Puzzle result: Enter takes Next");
                        cleared(); key(puzzle, SDLK_DOWN); key(puzzle, SDLK_RETURN); check(puzzle.cur == 2 && puzzle.back, "Phone Puzzle result: Down and Enter take Stage Select");
                        puzzle.back = false; cleared(); touch(puzzle, 480, 560); check(puzzle.back, "Phone Puzzle result: a tap on Stage Select leaves");
                        if (puzzle.pad) {
                            puzzle.back = false; cleared(); pad(puzzle, puzzle.pad, SDL_CONTROLLER_BUTTON_A); check(puzzle.cur == 3, "Phone Puzzle result: the controller's A takes Next");
                            cleared(); pad(puzzle, puzzle.pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN); pad(puzzle, puzzle.pad, SDL_CONTROLLER_BUTTON_A); check(puzzle.back, "Phone Puzzle result: the controller reaches Stage Select");
                        } else printf("skipped: phone Puzzle controller checks (no controller)\n");
                        for (int how = 0; how < 2; ++how) {   // Android's Back, and Escape / the controller's B: the fade must end at the menu
                            BattleSetupMode setup; setup.frame.state = 0x25; if (how) key(setup, SDLK_ESCAPE); else setup.onBackButton(app);
                            for (int t = 0; t < 200; ++t) setup.tick(app); const char* to = setup.next(); check(to && !strcmp(to, "MENU"), "Phone battle set-up: Back returns to the menu");
                        }
                        {   // the pause screen covers the lesson's speech bubble: its buttons take the press, not Continue
                            PuzzleMode lesson; app.nextStage = -1; check(lesson.load(app.root, 0) && lesson.phoneArt, "Phone Tutorial loads with the phone's screen"); lesson.basics = true; lesson.tut.enabled = true; lesson.tut.reset(-1);
                            for (int t = 0; t < 200; ++t) lesson.tick(app);
                            const int text = lesson.tut.text; check(text >= 0, "Phone Tutorial: the first speech bubble is open");
                            touch(lesson, 50, 610); check(lesson.paused, "Phone Tutorial: a tap on Pause pauses");
                            touch(lesson, 250, 320); check(!lesson.paused && !lesson.back && lesson.tut.text == text && lesson.tut.a70 <= 0, "Phone Tutorial: a tap on Resume resumes and leaves the bubble alone");
                            touch(lesson, 50, 610); touch(lesson, 700, 320); check(lesson.back && lesson.tut.a70 <= 0, "Phone Tutorial: a tap on Quit leaves");
                        }
                        app.stageSet = set; app.testRun = run; app.clrLoaded = loaded; memcpy(app.clr, clr, sizeof clr);
                    }
                    if (app.retReady() && app.ret(0x83)) {
                        auto drag = [&](Screen& screen, float x, float y) { auto [wx, wy] = logicalToWin(App::kPhW, App::kPhH, x, y); SDL_Event m{}; m.type = SDL_MOUSEMOTION; m.motion.which = SDL_TOUCH_MOUSEID; m.motion.x = wx; m.motion.y = wy; screen.event(app, m); };
                        using CE = GbaCharEditMode; for (const char* look : {"phone", "tablet"}) {
                            app.settings.mobileLayout = look; app.resolveLayout(); const CE::Skin s = CE::skin(app); check(s == (look[0] == 'p' ? CE::Phone : CE::Tablet), "Character Edit uses the chosen layout"); const CE::Layout& l = CE::layout(s);
                            const float ox = s == CE::Tablet ? (float)CE::kTabletX : 0, oy = s == CE::Tablet ? (float)CE::kTabletY : 0; const int lw = s == CE::Tablet ? GW : App::kPhW, lh = s == CE::Tablet ? GH : App::kPhH;
                            auto at = [&](CE& to, float x, float y, Uint32 type = SDL_MOUSEBUTTONDOWN) { auto [wx, wy] = logicalToWin(lw, lh, x + ox, y + oy); SDL_Event e{}; e.type = type; if (type == SDL_MOUSEMOTION) { e.motion.which = SDL_TOUCH_MOUSEID; e.motion.x = wx; e.motion.y = wy; } else { e.button.which = SDL_TOUCH_MOUSEID; e.button.button = SDL_BUTTON_LEFT; e.button.x = wx; e.button.y = wy; } to.event(app, e); };
                            auto tap = [&](CE& to, const SDL_Rect& r) { at(to, (float)r.x + (float)r.w * 0.5f, (float)r.y + (float)r.h * 0.5f); at(to, 0, 0, SDL_MOUSEBUTTONUP); }; auto cell = [&](int x, int y) { return SDL_Rect{l.canvas.x + x * l.cell, l.canvas.y + y * l.cell, l.cell, l.cell}; };
                            CE edit; tap(edit, cell(7, 16)); check(edit.color == 7, "Touch Character Edit: a tap picks a color"); const SDL_Rect a = cell(2, 3), b = cell(3, 3);
                            at(edit, (float)a.x + 9, (float)a.y + 9); at(edit, (float)b.x + 9, (float)b.y + 9, SDL_MOUSEMOTION); at(edit, 0, 0, SDL_MOUSEBUTTONUP); check(edit.slot.pixel(0, 2, 3) == 7 && edit.slot.pixel(0, 3, 3) == 7, "Touch Character Edit: a tap paints and a drag goes on painting");
                            tap(edit, CE::buttonRect(s, CE::BtnB)); tap(edit, a); check(edit.slot.pixel(0, 2, 3) == 0 && edit.slot.pixel(0, 3, 3) == 7, "Touch Character Edit: Delete picks the eraser");
                            tap(edit, l.bars[1]); check(edit.tool == CE::Color && edit.channel == 1 && std::abs(edit.channelValue(1) - 16) <= 1, "Touch Character Edit: a tap on a color bar sets it"); tap(edit, CE::forwardRect(s)); check(edit.box == 1, "Touch Character Edit: Next Box opens the next box");
                            tap(edit, CE::toolRect(s, CE::Copy)); tap(edit, CE::buttonRect(s, CE::BtnB)); tap(edit, CE::buttonRect(s, CE::BtnA)); tap(edit, CE::yesRect(s, false)); check(edit.tool == CE::Copy && edit.page == CE::Edit, "Touch Character Edit: No closes the question");
                            const bool run = app.testRun; app.testRun = false; app.forgetGbaSlots(); tap(edit, CE::toolRect(s, CE::File)); tap(edit, CE::buttonRect(s, CE::BtnY)); tap(edit, CE::rowRect(s, 2)); check(edit.page == CE::Name, "Touch Character Edit: a tap on a file opens the name page");
                            tap(edit, CE::keyRect(s, 2, 1)); tap(edit, CE::keyRect(s, 4, 14)); tap(edit, CE::keyRect(s, 0, 14)); tap(edit, CE::keyRect(s, 4, 0)); check(edit.name == "Ba", "Touch Character Edit: the keys type"); tap(edit, CE::keyRect(s, 5, 14)); check(edit.page == CE::Edit && fs::exists(tmp / "gba_char_slot2.bin") && app.costumeSkinName("GBA_CUSTOM2") == "Ba", "Touch Character Edit: Enter writes the file");
                            if (app.downloadCharacters().size() == 6) { const uint32_t visits = app.helpVisits; const bool unlock = app.settings.unlockAll; app.settings.unlockAll = false; app.helpVisits = 0; tap(edit, CE::buttonRect(s, CE::BtnX)); tap(edit, CE::downloadRect(false)); check(edit.page == CE::List, "Touch Character Edit: the Download corner is closed at first"); app.helpVisits = 4; tap(edit, CE::downloadRect()); check(edit.page == CE::Download && !edit.pencil, "Touch Character Edit: a tap opens the Download corner, without the hand"); edit.step(app, 1, 0); check(edit.pencil && edit.original == 1 && app.gbaPicture(true) && app.gbaPicture(false), "Character Edit: the direction buttons bring the GBA's hand"); edit.original = 0;
                                tap(edit, CE::originalRect(s, 4)); tap(edit, CE::rowRect(s, 6)); check(edit.page == CE::Download && app.gbaSlot(6) && app.gbaSlot(6)->name == "Snow", "Touch Character Edit: a tap on Mice, then on a file, saves the character"); tap(edit, CE::backRect(s)); tap(edit, CE::backRect(s)); check(edit.page == CE::Edit, "Touch Character Edit: the red arrow leaves the Download corner"); app.helpVisits = visits; app.settings.unlockAll = unlock; fs::remove(tmp / "gba_char_slot6.bin"); }
                            fs::remove(tmp / "gba_char_slot2.bin"); app.forgetGbaSlots(); app.testRun = run; tap(edit, CE::backRect(s)); check(edit.paused, "Touch Character Edit: the red arrow pauses"); tap(edit, s == CE::Tablet ? SDL_Rect{200, 230, 60, 60} : SDL_Rect{200, 330, 60, 60}); check(!edit.paused && !edit.leave, "Touch Character Edit: Resume"); tap(edit, CE::backRect(s)); tap(edit, s == CE::Tablet ? SDL_Rect{660, 230, 60, 60} : SDL_Rect{660, 330, 60, 60}); check(edit.leave, "Touch Character Edit: Quit leaves");
                            for (const SDL_Point p : s == CE::Tablet ? std::array<SDL_Point, 3>{{{28, 739}, {8, 719}, {49, 760}}} : std::array<SDL_Point, 3>{{{42, 598}, {12, 568}, {72, 628}}}) { CE fresh; at(fresh, (float)p.x - ox, (float)p.y - oy); check(fresh.paused, "Touch Character Edit: Back answers where the red arrow is drawn (57 x 57 from 0, 711; the phone 84 x 84 from 0, 556)"); }
                        }
                        app.settings.mobileLayout = "phone"; app.resolveLayout();
                    }
                    if (fs::exists(app.root + "/hd10_layout.bin")) {
                        app.settings.mobileLayout = "tablet"; app.resolveLayout();
                        if (!app.hdFont.tex) check(app.loadSheet(app.retDir + "hd_font0", app.hdFont), "Tablet Challenge font");
                        if (!app.hdPause.tex) check(app.loadSheet(app.retDir + "loc_en/hd_pause79", app.hdPause), "Tablet Challenge banner");
                        // The earlier bare layout fixture can cache a missing image.
                        for (int id : {0x68, 0x9e, 0x80}) {
                            if (auto it = app.imgCache.find(id); it != app.imgCache.end() && !it->second.tex)
                                app.imgCache.erase(it);
                            check(app.imgSheet(id) != nullptr, "Tablet Challenge HUD art");
                        }
                        const bool gba = gChallengeGba; gChallengeGba = false;
                        ChallengeMode ch;
                        const bool tabletReady = ch.load(app.root, 0) && ch.ipad(app);
                        check(tabletReady, "Tablet Challenge loads for pause navigation");
                        if (tabletReady) {
                            ch.game.phase = ChallengeGame::Play;
                            key(ch, SDLK_p); key(ch, SDLK_RETURN);
                            check(!ch.paused && !ch.back, "Tablet Challenge confirms Resume immediately");
                            key(ch, SDLK_p);
                            auto [x, y] = logicalToWin(GW, GH, 700, 350);
                            SDL_Event tap{}; tap.type = SDL_MOUSEBUTTONDOWN; tap.button.button = SDL_BUTTON_LEFT;
                            tap.button.which = SDL_TOUCH_MOUSEID; tap.button.x = x; tap.button.y = y;
                            ch.event(app, tap);
                            check(ch.paused && ch.pauseQuit && !ch.back, "Tablet Challenge selects Quit on the first tap");
                            SDL_Event pad{}; pad.type = SDL_CONTROLLERBUTTONDOWN; pad.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_LEFT;
                            ch.event(app, pad); pad.cbutton.button = SDL_CONTROLLER_BUTTON_A; ch.event(app, pad);
                            check(!ch.paused && !ch.back, "Tablet Challenge accepts Resume after switching from touch to controller");
                            key(ch, SDLK_p); key(ch, SDLK_RIGHT); key(ch, SDLK_RETURN);
                            check(ch.back, "Tablet Challenge accepts Quit with Right and Enter");
                        }
                        gChallengeGba = gba;
                        app.settings.mobileLayout = "phone"; app.resolveLayout();
                    }
                    if (app.retChallengeReady()) {
                        const bool run = app.testRun, loaded = app.challengeMaskLoaded, gba = gChallengeGba; gChallengeGba = false; const uint32_t mask = app.challengeMask; const int next = app.nextStage;
                        app.testRun = false; app.challengeMask = 0; app.challengeMaskLoaded = true;
                        ChallengeMode challenge; check(challenge.load(app.root, 0) && challenge.phoneRet(app) && !challenge.battle, "Phone Challenge loads with the phone's screen");
                        challenge.game.phase = ChallengeGame::Play;
                        touch(challenge, 60, 595); check(challenge.paused, "Phone Challenge: a tap on Pause pauses");
                        touch(challenge, 470, 360); check(challenge.paused && !challenge.back, "Phone Challenge: a tap between the pause buttons does nothing");
                        touch(challenge, 240, 360); check(!challenge.paused && !challenge.back, "Phone Challenge: a tap on Resume resumes");
                        touch(challenge, 60, 595); key(challenge, SDLK_RIGHT); key(challenge, SDLK_RETURN); check(challenge.back, "Phone Challenge: Right and Enter quit");
                        challenge.back = false; touch(challenge, 60, 595); touch(challenge, 700, 360); check(challenge.back, "Phone Challenge: a tap on Quit leaves"); challenge.back = false;
                        auto result = [&] { challenge.game.phase = ChallengeGame::Result; challenge.resultChoice = 0; challenge.back = challenge.nextStageRequested = false; };
                        challenge.saveResult(app); check((app.challengeMask & 1) && fs::exists(tmp / "challenge.bin"), "Phone Challenge: a clear is saved");
                        result(); touch(challenge, 480, 470); check(challenge.nextStageRequested, "Phone Challenge result: a tap on Next goes on");
                        result(); touch(challenge, 480, 565); check(challenge.back, "Phone Challenge result: a tap on Stage Select leaves");
                        result(); key(challenge, SDLK_DOWN); key(challenge, SDLK_RETURN); check(challenge.back, "Phone Challenge result: Down and Enter take Stage Select");
                        if (challenge.controller) {
                            result(); pad(challenge, challenge.controller, SDL_CONTROLLER_BUTTON_A); check(challenge.nextStageRequested, "Phone Challenge result: the controller's A takes Next");
                            result(); pad(challenge, challenge.controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN); pad(challenge, challenge.controller, SDL_CONTROLLER_BUTTON_A); check(challenge.back, "Phone Challenge result: the controller reaches Stage Select");
                        } else printf("skipped: phone Challenge controller checks (no controller)\n");
                        auto failed = [&] { challenge.begin(0); challenge.back = false; challenge.failureChoice = 0; challenge.game.phase = ChallengeGame::Failure; challenge.game.phaseFrame = 0x80; };
                        failed(); check(challenge.failureInputOpen(), "Phone Challenge: the failed panel opens");
                        touch(challenge, 480, 400); check(challenge.phase() != ChallengeGame::Failure && !challenge.back, "Phone Challenge failed: a tap on Try Again restarts");
                        failed(); touch(challenge, 480, 520); check(challenge.back, "Phone Challenge failed: a tap on Stage Select leaves");
                        app.testRun = run; app.challengeMaskLoaded = loaded; app.challengeMask = mask; app.nextStage = next; gChallengeGba = gba;
                    }
                    if (app.retReady()) {   // the added content on the phone layout: touch, keys, controller
                        auto button = [&](Screen& screen, int id) { SDL_Event b{}; b.type = SDL_CONTROLLERBUTTONDOWN; b.cbutton.button = (Uint8)id; screen.event(app, b); };
                        auto lift = [&](Screen& screen) { ev.type = SDL_MOUSEBUTTONUP; screen.event(app, ev); };
                        const int set = app.stageSet; app.stageSet = 0;
                        {
                            StageSelectMode select; check(select.load(app.root, 0) && select.phone(), "Phone Puzzle select loads"); select.phase = 0x21;
                            if (select.sets.size() > 1) {
                                const int first = select.sets[1], count = (int)select.sets.size();
                                touch(select, 54, 505); lift(select); check(app.stageSet == select.sets.back(), "Phone Puzzle select: left wraps to the last pack");
                                touch(select, 444, 505); lift(select); check(app.stageSet == 0, "Phone Puzzle select: right wraps back to the first pack");
                                touch(select, 249, 505); lift(select); check(app.stageSet == first, "Phone Puzzle select: a tap on the set button changes the set");
                                key(select, SDLK_TAB); check(app.stageSet == select.sets[2 % count], "Phone Puzzle select: Tab changes the set");
                                button(select, SDL_CONTROLLER_BUTTON_X); check(app.stageSet == select.sets[3 % count], "Phone Puzzle select: the controller's X changes the set");
                            } else printf("skipped: phone puzzle sets (only one installed)\n");
                            touch(select, 918, 598); check(select.phase == 0x22 && !select.leaveBack, "Phone Puzzle select: the right arrow starts the stage"); app.stageSet = set;
                        }
                        {
                            RetOptionsMode options; options.phase = 0x12; options.open(app, RetOptionsMode::Settings); options.select(app, App::PortLayout, -1); const std::string first = app.settings.mobileLayout;
                            touch(options, 730, 225); check(app.settings.mobileLayout != first, "Phone settings: a tap on the plate changes the setting");
                            key(options, SDLK_LEFT); check(app.settings.mobileLayout == first, "Phone settings: Left changes it back");
                            button(options, SDL_CONTROLLER_BUTTON_DPAD_DOWN); check(options.sel == App::PortLayout + 1, "Phone settings: the D-pad moves to the next setting");
                            app.settings.mobileLayout = "phone"; app.resolveLayout();
                            options.toMain(app); options.open(app, RetOptionsMode::Costumes); options.select(app, options.listRows() - 1, -1);
                            touch(options, 918, 598); const char* to = options.next(); check(to && std::string(to) == "GBA_CHAR_EDIT", "Phone costumes: the right arrow opens Character Edit");
                            key(options, SDLK_RETURN); to = options.next(); check(to && std::string(to) == "GBA_CHAR_EDIT", "Phone costumes: Enter opens Character Edit");
                            if (!options.skins.empty()) {
                                options.select(app, 3, 0); check(app.settings.dlcSkin == options.skins[0] && saved().find(options.skins[0]) != std::string::npos, "Phone costumes: an add-on costume is worn and saved");
                                options.select(app, 0, 0); check(app.settings.dlcSkin.empty(), "Phone costumes: Normal takes it off");
                            } else printf("skipped: phone add-on costumes (none installed)\n");
                        }
                        {
                            RetMenuMode menu; menu.phase = 0xf; app.settings.unlockAll = true; if (!app.dcEditor.tex) app.loadSheet(app.root + "/ret_all/dc_editor", app.dcEditor);
                            if (app.gbaRomInstalled()) {
                                const int row = menu.count(app) - 1; RetMenuMode last; last.phase = 0xf; touch(last, (float)last.barX(app, row) + 100, (float)last.barY(app, row) + 30); for (int t = 0; t < 80 && !last.leave; ++t) last.tick(app); const char* to = last.next(); check(to && std::string(to) == "MENU_CHAR_EDIT", "Phone menu: a tap opens Character Edit");
                            }
                            if (app.dcEditor.tex) {
                                key(menu, SDLK_UP); menu.sel = 5; key(menu, SDLK_RETURN); for (int t = 0; t < 80 && !menu.leave; ++t) menu.tick(app); const char* to = menu.next(); check(to && std::string(to) == "DC_EDIT", "Phone menu: Enter opens Puzzle Edit");
                                RetMenuMode again; again.phase = 0xf; touch(again, (float)again.barX(app, 5) + 100, (float)again.barY(app, 5) + 30); for (int t = 0; t < 80 && !again.leave; ++t) again.tick(app); to = again.next(); check(to && std::string(to) == "DC_EDIT", "Phone menu: a tap opens Puzzle Edit");
                            } else printf("skipped: phone Puzzle Edit entry (not installed)\n");
                        }
                        {
                            auto tap = [&](Screen& screen, float x, float y) { auto [wx, wy] = logicalToWin(640, 480, x, y); ev.type = SDL_MOUSEBUTTONDOWN; ev.button.which = SDL_TOUCH_MOUSEID; ev.button.x = wx; ev.button.y = wy; screen.event(app, ev); lift(screen); };
                            DcEditMode edit; tap(edit, 70, 180 + 30 * 3 + 15); check(edit.tool == 3, "Phone Puzzle Edit: a tap picks Mice"); const auto before = edit.st.tiles[2 * kCols + 4];
                            tap(edit, DcEditMode::field.x(4.5f) / 1.6f, DcEditMode::field.y(2.5f) / 1.6f); check(edit.cx == 4 && edit.cy == 2 && edit.st.tiles[2 * kCols + 4] != before, "Phone Puzzle Edit: a tap on the board places one");
                            button(edit, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER); check(edit.tool == 4, "Phone Puzzle Edit: the controller steps the tools"); key(edit, SDLK_q); check(edit.tool == 3, "Phone Puzzle Edit: keys step the tools");
                            tap(edit, 70, 60); check(edit.paused, "Phone Puzzle Edit: a tap on Exit opens the way out");
                        }
                    }
                    fs::remove_all(tmp); app.settings = kept; app.saveDir = dir; app.retDir = ret; app.dcLook = look; app.phoneWanted = wanted;
                }

                const bool gbaLook = app.dcLook; app.dcLook = true; app.resolveLayout();
                GbaCharEditMode gbaEd; const auto gbaSkin = GbaCharEditMode::skin(app); check(gbaSkin == GbaCharEditMode::Disc, "Character Edit has its Dreamcast look here"); const auto& gbaAt = GbaCharEditMode::layout(gbaSkin);
                auto gbaTap = [&](float x, float y) { auto [gx, gy] = logicalToWin(640, 480, x, y); tev.type = SDL_MOUSEBUTTONDOWN; tev.button.x = gx; tev.button.y = gy; gbaEd.event(app, tev); tev.type = SDL_MOUSEBUTTONUP; gbaEd.event(app, tev); };
                if (app.downloadCharacters().size() == 6) { using CE = GbaCharEditMode; const uint32_t visits = app.helpVisits; const bool unlock = app.settings.unlockAll; app.settings.unlockAll = false; app.helpVisits = 0; tev.button.which = 0; auto on = [&](const SDL_Rect& r) { gbaTap((float)r.x + (float)r.w * 0.5f, (float)r.y + (float)r.h * 0.5f); };
                    on(CE::toolRect(CE::Disc, CE::File)); on(CE::buttonRect(CE::Disc, CE::BtnX)); gbaTap(550, 453); check(gbaEd.page == CE::List && gbaEd.action == CE::Load, "Dreamcast Character Edit: the Download corner is closed at first"); app.helpVisits = 4; gbaTap(550, 453); check(gbaEd.page == CE::Download, "Dreamcast Character Edit: a click opens the Download corner");
                    on(CE::originalRect(CE::Disc, 5)); check(gbaEd.original == 5 && gbaEd.page == CE::List && gbaEd.incoming && gbaEd.incoming->name == "Fire", "Dreamcast Character Edit: one click picks Fire");
                    gbaTap(500, 453); check(gbaEd.page == CE::Download, "Dreamcast Character Edit: Go back under the files returns to the corner"); gbaTap(500, 453); gbaTap(400, 453); check(gbaEd.page == CE::Edit, "Dreamcast Character Edit: Go back leaves the corner and the list"); app.helpVisits = visits; app.settings.unlockAll = unlock; gbaEd = GbaCharEditMode(); }
                gbaTap((float)gbaAt.canvas.x + 3.5f * (float)gbaAt.cell, (float)gbaAt.canvas.y + 2.5f * (float)gbaAt.cell); check(gbaEd.slot.pixel(0, 3, 2) == 1 && !gbaEd.pencil, "Dreamcast Character Edit: a click paints, without the pencil"); gbaEd.keyboard(app, SDLK_RIGHT, true, false); gbaEd.keyboard(app, SDLK_RIGHT, false, false); check(gbaEd.pencil && gbaEd.cx == 4, "Dreamcast Character Edit: the arrow keys bring the pencil back"); gbaTap(560, 254); check(gbaEd.color == 2, "Dreamcast Character Edit: a click on Y takes the next color"); { const SDL_Rect r = GbaCharEditMode::toolRect(GbaCharEditMode::Disc, GbaCharEditMode::Color); gbaTap((float)r.x + 40, (float)r.y + 17); } check(gbaEd.tool == GbaCharEditMode::Color, "Dreamcast Character Edit: a click on a tool opens it"); gbaTap(70, 50); check(gbaEd.paused, "Dreamcast Character Edit: a click on Exit pauses"); app.dcLook = gbaLook; app.resolveLayout();

                if (origW > 0 && origH > 0) SDL_SetWindowSize(app.win, origW, origH);
                SDL_RenderSetLogicalSize(app.ren, GW, GH);
            }
        }
    }
    app.releaseTextures();
    check(!app.dcRoundButtons && !app.dcNetQuestion && !app.dcCharEditLabels && !app.dcHelpLabels, "no texture outlives the renderer");
    SDL_JoystickDetachVirtual(device);
    {   // a pointer event keeps its window position whatever canvas is set while it arrives (Android pushes touches during a draw)
        SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
        {   // without the second watch SDL does move it: the check below tests something
            SDL_DelEventWatch(truePointer::restore, nullptr); SDL_RenderSetLogicalSize(app.ren, 480, 320); SDL_Event in{}, out{};
            in.type = SDL_MOUSEBUTTONDOWN; in.button.windowID = SDL_GetWindowID(app.win); in.button.x = 337; in.button.y = 211; SDL_PushEvent(&in); bool moved = false;
            while (SDL_PollEvent(&out)) if (out.type == SDL_MOUSEBUTTONDOWN) moved = out.button.x != 337 || out.button.y != 211;
            check(moved, "SDL rewrites pointer positions by itself"); SDL_AddEventWatch(truePointer::restore, nullptr);
        }
        for (const SDL_Point size : {SDL_Point{640, 480}, SDL_Point{1024, 768}, SDL_Point{480, 320}}) {
            SDL_RenderSetLogicalSize(app.ren, size.x, size.y); const Uint32 id = SDL_GetWindowID(app.win); SDL_Event in{}, out{};
            in.type = SDL_MOUSEBUTTONDOWN; in.button.windowID = id; in.button.button = SDL_BUTTON_LEFT; in.button.x = 337; in.button.y = 211; SDL_PushEvent(&in);
            in = SDL_Event{}; in.type = SDL_MOUSEMOTION; in.motion.windowID = id; in.motion.x = 91; in.motion.y = 402; SDL_PushEvent(&in);
            in = SDL_Event{}; in.type = SDL_FINGERDOWN; in.tfinger.windowID = id; in.tfinger.x = 0.125f; in.tfinger.y = 0.875f; SDL_PushEvent(&in);
            bool button = false, motion = false, finger = false;
            while (SDL_PollEvent(&out)) {
                if (out.type == SDL_MOUSEBUTTONDOWN) button = out.button.x == 337 && out.button.y == 211;
                if (out.type == SDL_MOUSEMOTION) motion = out.motion.x == 91 && out.motion.y == 402;
                if (out.type == SDL_FINGERDOWN) finger = out.tfinger.x == 0.125f && out.tfinger.y == 0.875f;
            }
            check(button && motion && finger, "pointer events keep window coordinates");
        }
    }
    SDL_DestroyRenderer(app.ren); app.ren = nullptr;
    SDL_DestroyWindow(app.win); app.win = nullptr;
    gApp = nullptr;
    SDL_Quit();
}
