// Settings parsing/round trip, portable data folder choice and log rotation (core/userdata.hpp).
#include "../core/userdata.hpp"
#include <cassert>
#include <cstdio>
using namespace ccr;
namespace fs = std::filesystem;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
    std::error_code ec; const fs::path tmp = fs::temp_directory_path() / "ccr_userdata_test"; fs::remove_all(tmp, ec); fs::create_directories(tmp / "prog", ec); fs::create_directories(tmp / "assets", ec);
    // defaults are written, commented, and read back unchanged
    Settings d = loadOrCreateSettings((tmp / "assets").string()); std::string text; CHECK(readFile((tmp / "assets/settings.ini").string(), text));
    CHECK(text.find("# Start in fullscreen") != std::string::npos); Settings r = parseSettings(text);
    CHECK(r.fullscreen == d.fullscreen && r.vsync == d.vsync && r.filter == d.filter && r.logLevel == d.logLevel && r.logMaxKb == d.logMaxKb && r.logKeepFiles == d.logKeepFiles);
    CHECK(d.models3d && r.models3d && !parseSettings("models_3d = false").models3d);
    // edited values, comments, bad values
    Settings e = parseSettings("fullscreen = yes # comment\nvsync=off\nfilter = nearest\nwindow_width = 1280\nwindow_height=720\nlog_level = 9\nlog_keep_files = 0\nunknown = 1\nfilter2\n");
    CHECK(e.fullscreen && !e.vsync && e.filter == "nearest" && e.width == 1280 && e.height == 720 && e.logLevel == 2 && e.logKeepFiles == 1);
    CHECK(parseSettings("filter = blurry\n").filter == "linear");
    CHECK(parseSettings("cpu_style = gba").cpuStyle == "gba" && parseSettings("cpu_style = x").cpuStyle == "dreamcast" && r.cpuStyle == "dreamcast");
    CHECK(r.puzzleBoards == "dreamcast" && r.battleBoards == "dreamcast" && parseSettings("puzzle_boards = gba").puzzleBoards == "gba" && parseSettings("battle_boards = x").battleBoards == "dreamcast");
    { Settings s; s.puzzleBoards = "gba"; s.battleBoards = "gba"; const Settings t = parseSettings(settingsText(s)); CHECK(t.puzzleBoards == "gba" && t.battleBoards == "gba"); }
    { Settings s; s.mobileLayout = "phone"; CHECK(r.mobileLayout == "auto" && parseSettings(settingsText(s)).mobileLayout == "phone" && parseSettings("mobile_layout = tablet").mobileLayout == "tablet" && parseSettings("mobile_layout = x").mobileLayout == "auto"); }
    { Settings s; s.gbaWins[0] = 12; s.gbaWins[1] = 3; const Settings back = parseSettings(settingsText(s)); CHECK(back.gbaWins[0] == 12 && back.gbaWins[1] == 3 && parseSettings("gba_wins = 60000 -1").gbaWins[0] == 49999 && parseSettings("gba_wins = 60000 -1").gbaWins[1] == 0); }
    { Settings s; s.phrases[0] = "Hi # there"; s.phrases[11] = "\x82\xb1\xe9"; const Settings back = parseSettings(settingsText(s)); CHECK(back.phrases[0] == s.phrases[0] && back.phrases[11] == s.phrases[11] && back.phrases[5].empty() && parseSettings("phrase_f13 = 41").phrases[0].empty()); }
    { Settings s; s.battleNextBoard = "random"; CHECK(r.battleNextBoard == "next" && parseSettings(settingsText(s)).battleNextBoard == "random" && parseSettings("battle_next_board = x").battleNextBoard == "next"); }
    { Settings s; s.battleField = "gba"; CHECK(r.battleField == "dreamcast" && parseSettings(settingsText(s)).battleField == "gba" && parseSettings("battle_field = x").battleField == "dreamcast"); }
    { Settings s; s.battleField = "mobile"; CHECK(parseSettings(settingsText(s)).battleField == "mobile"); }
    { Settings s; s.battleCats = "gba"; s.handicap[0] = 2; s.handicap[3] = 5; const Settings t = parseSettings(settingsText(s)); CHECK(r.battleCats == "dreamcast" && t.battleCats == "gba" && t.handicap[0] == 2 && t.handicap[1] == 0 && t.handicap[3] == 5);
      CHECK(parseSettings("battle_handicap = 9 -1 3 1").handicap[0] == 5 && parseSettings("battle_handicap = 9 -1 3 1").handicap[1] == 0 && parseSettings("battle_handicap = 1 2").handicap[0] == 0 && parseSettings("battle_cats = x").battleCats == "dreamcast"); }
    CHECK(!r.unlockAll && parseSettings("unlock_all = yes").unlockAll && parseSettings(settingsText(parseSettings("unlock_all = true"))).unlockAll);
    CHECK(parseSettings("character_style=2\n").characterStyle == 2 &&
          parseSettings("character_style=9\n").characterStyle == 2 &&
          parseSettings("character_style=-1\n").characterStyle == 0);
    CHECK(parseSettings(settingsText(parseSettings("character_style=1\n"))).characterStyle == 1);
    CHECK(parseSettings("").presentation == "auto" && parseSettings("").soundSource == "auto");
    CHECK(parseSettings("presentation = mobile\nsound_source = dreamcast\n").presentation == "mobile" &&
          parseSettings("presentation = mobile\nsound_source = dreamcast\n").soundSource == "dreamcast");
    CHECK(parseSettings("presentation = gba\nsound_source = loud\n").presentation == "auto" &&
          parseSettings("presentation = gba\nsound_source = loud\n").soundSource == "auto");
    { Settings s; s.soundSource = "gba"; CHECK(parseSettings(settingsText(s)).soundSource == "gba"); }
    { Settings s; s.presentation = "dreamcast"; s.soundSource = "mobile"; const Settings r = parseSettings(settingsText(s));
      CHECK(r.presentation == "dreamcast" && r.soundSource == "mobile" && r.logMaxKb == s.logMaxKb && r.logKeepFiles == s.logKeepFiles); }   // the larger text still fits the buffer (the last keys survive)
    Settings dreamcastTests = parseSettings("music_test=99\nse_test=999\n");
    CHECK(dreamcastTests.musicTest == 17 && dreamcastTests.seTest == 127);
    Settings dreamcastRoundTrip = parseSettings(settingsText(dreamcastTests));
    CHECK(dreamcastRoundTrip.musicTest == 17 && dreamcastRoundTrip.seTest == 127);
    CHECK(parseSettings("music_test=-1\nse_test=-1\n").musicTest == 0 &&
          parseSettings("music_test=-1\nse_test=-1\n").seTest == 0);
    Settings battle = parseSettings("battle_time=2\nbattle_speed=5\nbattle_mice=1\nbattle_arrow=1\n");
    CHECK(battle.battleTime == 2 && battle.battleSpeed == 5 && battle.battleMice == 1 && battle.battleArrow == 1);
    CHECK(parseSettings(settingsText(battle)).battleTime == 2 && parseSettings(settingsText(battle)).battleArrow == 1);
    CHECK(r.controlMethod == "pro" && parseSettings("control_method = rotate").controlMethod == "rotate" &&
          parseSettings("control_method = dpad").controlMethod == "dpad" &&
          parseSettings("control_method = bogus").controlMethod == "pro");
    { Settings s; s.controlMethod = "rotate"; s.dlcSkin = "Cartoony"; CHECK(parseSettings(settingsText(s)).controlMethod == "rotate" && parseSettings(settingsText(s)).dlcSkin == "Cartoony"); }
    { Settings s; CHECK(ruleSetName(s) == "dreamcast");
      s.presentation = "mobile"; s.soundSource = "dreamcast";
      applyRuleSet(s, "mobile"); CHECK(ruleSetName(s) == "mobile" && s.presentation == "mobile" && s.soundSource == "dreamcast");
      applyRuleSet(s, "gba"); CHECK(ruleSetName(s) == "gba" && s.cpuStyle == "gba" && s.battleField == "gba" && s.battleNextBoard == "random" && s.battleCats == "gba" && s.gbaRoulette && s.puzzleBoards == "gba" && s.battleBoards == "gba" && s.challengeBoards == "gba" && s.presentation == "mobile");
      s.battleCats = "dreamcast"; CHECK(ruleSetName(s) == "custom");
      applyRuleSet(s, "dreamcast"); CHECK(ruleSetName(s) == "dreamcast"); }
    // data folder
    CHECK(resolveDataDir((tmp / "prog").string(), (tmp / "assets").string(), false) == (tmp / "assets").string());
    CHECK(resolveDataDir((tmp / "prog").string(), (tmp / "assets").string(), true) == (tmp / "prog" / "data").generic_string() && fs::is_directory(tmp / "prog" / "data"));
    writeFile((tmp / "prog/portable.txt").string(), "x"); CHECK(resolveDataDir((tmp / "prog").string(), (tmp / "assets").string(), false) == (tmp / "prog" / "data").generic_string());
    // rotation: 1 KB limit, keep 3
    RotatingLog log; log.open((tmp / "assets").string(), 1, 1, 3); std::string line(100, 'x');
    for (int i = 0; i < 100; i++) log.write(1, line.c_str());
    log.write(2, "not written at level 1");
    CHECK(fs::exists(tmp / "assets/logs/ccr.log") && fs::exists(tmp / "assets/logs/ccr.1.log") && fs::exists(tmp / "assets/logs/ccr.2.log") && fs::exists(tmp / "assets/logs/ccr.3.log") && !fs::exists(tmp / "assets/logs/ccr.4.log"));
    CHECK(fs::file_size(tmp / "assets/logs/ccr.log", ec) < 2048);
    std::string cur; readFile((tmp / "assets/logs/ccr.log").string(), cur); CHECK(cur.find("not written") == std::string::npos);
    RotatingLog off; off.open((tmp / "assets2").string(), 0, 1, 3); off.write(1, "x"); CHECK(!fs::exists(tmp / "assets2"));
    fs::remove_all(tmp, ec);
    printf("userdata test: %s\n", fails ? "FAILED" : "ok"); return fails ? 1 : 0;
}
