// Where the player's data lives, the readable settings file and the rotating log. No SDL here so it can be tested headlessly (tests/userdata_test.cpp).
//  Portable mode: a file named "portable.txt" beside the program, the command line flag --portable, or CCR_PORTABLE=1 keeps saves, settings and logs in "<program folder>/data".
//  Otherwise saves stay in the extracted asset folder (as before), settings and logs go beside them.
#pragma once
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
namespace ccr {
struct Settings {
    bool fullscreen = false;     // start in fullscreen
    bool vsync = true;           // wait for the display refresh
    std::string filter = "linear";   // "linear" or "nearest" scaling
    int width = 0, height = 0;   // window size, 0 = default
    std::string cpuStyle = "dreamcast";   // computer opponents in Battle: "dreamcast" (the Dreamcast/iOS/Android placement rules) or "gba"
    std::string puzzleBoards = "dreamcast";   // Puzzle main 100: "dreamcast" (Dreamcast/mobile boards) or "gba" (the GBA's own 100; #3 and #12 differ)
    std::string challengeBoards = "dreamcast";   // Stage Challenge: "dreamcast" (Dreamcast/mobile CHSTAGE25 and rules) or "gba" (the GBA's 25 boards and its rules; own records file)
    std::string battleBoards = "dreamcast";   // Battle boards: "dreamcast" (Dreamcast/mobile, BTSTAGE25) or "gba" (the GBA's 24 boards, 6 of them GBA-only)
    std::string battleField = "dreamcast";  // Dreamcast and Mobile differ at top speed. GBA has its own movement and cap.
    std::string mobileLayout = "auto";   // screens of the mobile look: "phone" (960x640), "tablet" (1024x768), or "auto" (by the size of the screen in inches)
    std::string battleNextBoard = "next";   // Board of the next battle round: "next" (the following board, GA_SetStageNumber(stage + 1)) or "random" (GBA Start Immediately: a random board, redrawn up to 5 times while it equals the last one, 0x080213B4)
    std::string battleCats = "dreamcast";   // Battle cats: "dreamcast" (a cat in a rocket takes a third, rounded up) or "gba" (cats grow after 50 mice, a big cat takes half, over 99 it leaves; docs/gba_notes.md "GBA cats")
    int handicap[4] = {0, 0, 0, 0};   // 4P/Team handicap per human player, 0-5 (GBA 0x08003466): levels 1-4 cut what a cat takes by 20% steps, 5 = nothing
    int gbaWins[2] = {0, 0};     // rounds won in online 4P and Team matches (the GBA's Records count those of link cable matches, 0x08005C68), up to 49999
    bool gbaRoulette = false;    // Battle: the GBA game's 13 roulette outcomes and weights (needs the GBA ROM at setup)
    std::string rouletteGraphics = "auto";   // labels on the roulette drum: "dreamcast" or "hd" (GBA pictures for the GBA-only names), "gba", or "auto" (HD when installed, else Dreamcast)
    std::string presentation = "auto";   // screens, menus, HUDs and fonts: "dreamcast", "mobile", or "auto" (Dreamcast when its art is installed, else mobile)
    std::string soundSource = "auto";    // music and effects: "dreamcast" (CD tracks, CHU2_SE cues), "mobile" (iOS/Android Ogg files), "gba" (the ROM's own tunes and sounds), or "auto" (Dreamcast first, mobile fills gaps)
    bool models3d = true;        // mobile presentation only: draw the field with the Dreamcast 3D characters and board when dreamcast/models.bin exists (the Dreamcast presentation always does)
    bool unlockAll = false;      // open every puzzle group and costume without clearing the stages (the original opens group n after all 25 stages of group n-1 are cleared)
    bool vibration = true;       // mobile only: rumble a pad on a 50 or ? mouse entering a rocket, a rocket departure and the congratulations (Android Core::vibrate)
    std::string controlMethod = "pro";   // controller arrow placement: "pro" (4 buttons), "rotate" (A/B, GBA 0x08004D48), or "dpad" (hold A/B + D-pad)
    int characterStyle = 0;      // Dreamcast mouse appearance: 0 Normal, 1 Chao, 2 Pians
    std::string dlcSkin;         // Optional DLC character-pack .VMS stem (e.g. Cartoony, DEChar, UFOCow)
    int battleTime = 3, battleSpeed = 3, battleMice = 0, battleArrow = 0;
    int soundOutput = 1, jumpPack = 0, musicTest = 0, seTest = 0;
    std::string phrases[12];     // Dreamcast Options, Keyboard F-key Settings: the phrases the player wrote (at most 24 bytes in the disc's text code); empty = the language's own
    int logLevel = 1;            // 0 = no log, 1 = sessions and results, 2 = also every screen change
    int logKeepFiles = 5;        // rotated log files kept
    int logMaxKb = 256;          // size at which the log rotates
};
// Rule-set presets (docs/combine.md §4): Dreamcast, Mobile, GBA, or Custom. Look and Sound stay independent.
inline std::string ruleSetName(const Settings& s) {
    if (s.cpuStyle == "dreamcast" && s.battleNextBoard == "next" && s.battleCats == "dreamcast" && !s.gbaRoulette &&
        s.puzzleBoards == "dreamcast" && s.battleBoards == "dreamcast" && s.challengeBoards == "dreamcast") {
        if (s.battleField == "dreamcast") return "dreamcast";
        if (s.battleField == "mobile") return "mobile";
    }
    if (s.cpuStyle == "gba" && s.battleField == "gba" && s.battleNextBoard == "random" && s.battleCats == "gba" &&
        s.gbaRoulette && s.puzzleBoards == "gba" && s.battleBoards == "gba" && s.challengeBoards == "gba") {
        return "gba";
    }
    return "custom";
}
inline void applyRuleSet(Settings& s, const std::string& preset, bool gbaRomInstalled = true) {
    if (preset == "gba") {
        s.cpuStyle = "gba"; s.battleField = "gba"; s.battleNextBoard = "random"; s.battleCats = "gba";
        if (gbaRomInstalled) { s.gbaRoulette = true; s.puzzleBoards = "gba"; s.battleBoards = "gba"; s.challengeBoards = "gba"; }
        return;
    }
    s.cpuStyle = "dreamcast"; s.battleField = preset == "mobile" ? "mobile" : "dreamcast";
    s.battleNextBoard = "next"; s.battleCats = "dreamcast"; s.gbaRoulette = false;
    s.puzzleBoards = "dreamcast"; s.battleBoards = "dreamcast"; s.challengeBoards = "dreamcast";
}
inline Settings withoutGbaRules(Settings s) {   // the same settings where the GBA ROM is not set up: the GBA's choices fall back to the defaults
    if (s.cpuStyle == "gba") s.cpuStyle = "dreamcast";
    if (s.battleField == "gba") s.battleField = "dreamcast";
    if (s.battleCats == "gba") s.battleCats = "dreamcast";
    s.battleNextBoard = "next"; s.gbaRoulette = false; s.puzzleBoards = s.battleBoards = s.challengeBoards = "dreamcast";
    return s;
}
inline std::string trim(std::string s) { const char* w = " \t\r\n"; s.erase(0, s.find_first_not_of(w)); const size_t e = s.find_last_not_of(w); s.erase(e == std::string::npos ? 0 : e + 1); return s; }
inline bool parseBool(const std::string& v, bool def) { std::string t; for (char c : v) t += (char)tolower((unsigned char)c); if (t == "1" || t == "true" || t == "yes" || t == "on") return true; if (t == "0" || t == "false" || t == "no" || t == "off") return false; return def; }
inline std::string hexText(const std::string& s) { std::string r; for (unsigned char c : s) { char b[3]; snprintf(b, sizeof b, "%02x", c); r += b; } return r; }
inline std::string unhexText(const std::string& h) { std::string r; for (size_t i = 0; i + 1 < h.size(); i += 2) { const int c = (int)strtol(h.substr(i, 2).c_str(), nullptr, 16); if (c >= 0x20) r += (char)c; } return r; }
inline Settings parseSettings(const std::string& text) {
    Settings s; size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos); if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos); pos = nl + 1;
        const size_t hash = line.find('#'); if (hash != std::string::npos) line.erase(hash);
        const size_t eq = line.find('='); if (eq == std::string::npos) continue;
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1)); if (v.empty()) continue;
        if (k == "fullscreen") s.fullscreen = parseBool(v, s.fullscreen);
        else if (k == "vsync") s.vsync = parseBool(v, s.vsync);
        else if (k == "filter") { if (v == "linear" || v == "nearest") s.filter = v; }
        else if (k == "presentation") { if (v == "auto" || v == "dreamcast" || v == "mobile") s.presentation = v; }
        else if (k == "mobile_layout") { if (v == "auto" || v == "phone" || v == "tablet") s.mobileLayout = v; }
        else if (k == "sound_source") { if (v == "auto" || v == "dreamcast" || v == "mobile" || v == "gba") s.soundSource = v; }
        else if (k == "models_3d") s.models3d = parseBool(v, s.models3d);
        else if (k == "unlock_all") s.unlockAll = parseBool(v, s.unlockAll);
        else if (k == "vibration") s.vibration = parseBool(v, s.vibration);
        else if (k == "control_method") { if (v == "pro" || v == "rotate" || v == "dpad") s.controlMethod = v; }
        else if (k == "character_style") s.characterStyle = std::max(0, std::min(2, atoi(v.c_str())));
        else if (k == "dlc_skin") s.dlcSkin = v;
        else if (k == "battle_time") s.battleTime = std::max(1, std::min(3, atoi(v.c_str())));
        else if (k == "battle_speed") s.battleSpeed = std::max(1, std::min(5, atoi(v.c_str())));
        else if (k == "battle_mice") s.battleMice = std::max(0, std::min(1, atoi(v.c_str())));
        else if (k == "battle_arrow") s.battleArrow = std::max(0, std::min(1, atoi(v.c_str())));
        else if (k == "sound_output") s.soundOutput = std::max(0, std::min(1, atoi(v.c_str())));
        else if (k == "jump_pack") s.jumpPack = std::max(0, std::min(1, atoi(v.c_str())));
        else if (k == "music_test") s.musicTest = std::max(0, std::min(17, atoi(v.c_str())));   // 15 songs, or the GBA's 18: the Options page keeps to the list in use
        else if (k == "se_test") s.seTest = std::max(0, std::min(127, atoi(v.c_str())));
        else if (k == "cpu_style") { if (v == "dreamcast" || v == "gba") s.cpuStyle = v; }
        else if (k == "puzzle_boards") { if (v == "dreamcast" || v == "gba") s.puzzleBoards = v; }
        else if (k == "challenge_boards") { if (v == "dreamcast" || v == "gba") s.challengeBoards = v; }
        else if (k == "battle_boards") { if (v == "dreamcast" || v == "gba") s.battleBoards = v; }
        else if (k == "battle_field") { if (v == "dreamcast" || v == "mobile" || v == "gba") s.battleField = v; }
        else if (k == "battle_next_board") { if (v == "next" || v == "random") s.battleNextBoard = v; }
        else if (k == "battle_cats") { if (v == "dreamcast" || v == "gba") s.battleCats = v; }
        else if (k == "battle_handicap") { int h[4] = {0, 0, 0, 0}; if (sscanf(v.c_str(), "%d %d %d %d", h, h + 1, h + 2, h + 3) == 4) for (int p = 0; p < 4; p++) s.handicap[p] = std::max(0, std::min(5, h[p])); }
        else if (k == "gba_wins") { int w[2] = {0, 0}; if (sscanf(v.c_str(), "%d %d", w, w + 1) == 2) for (int i = 0; i < 2; i++) s.gbaWins[i] = std::max(0, std::min(49999, w[i])); }
        else if (k == "gba_roulette") s.gbaRoulette = parseBool(v, s.gbaRoulette);
        else if (k == "roulette_graphics") { if (v == "auto" || v == "dreamcast" || v == "hd" || v == "gba") s.rouletteGraphics = v; }
        else if (k == "window_width") s.width = std::max(0, atoi(v.c_str()));
        else if (k == "window_height") s.height = std::max(0, atoi(v.c_str()));
        else if (k.rfind("phrase_f", 0) == 0) { const int n = atoi(k.c_str() + 8); if (n >= 1 && n <= 12) s.phrases[n - 1] = unhexText(v).substr(0, 24); }
        else if (k == "log_level") s.logLevel = std::max(0, std::min(2, atoi(v.c_str())));
        else if (k == "log_keep_files") s.logKeepFiles = std::max(1, std::min(50, atoi(v.c_str())));
        else if (k == "log_max_kb") s.logMaxKb = std::max(16, std::min(65536, atoi(v.c_str())));
    }
    return s;
}
inline std::string settingsText(const Settings& s) {
    char b[6000];
    snprintf(b, sizeof b,
        "# ChuChu Rocket! Re-Nyastered settings (an unofficial fan project, not affiliated with SEGA).\n"
        "# Edit with any text editor; the game reads this file at start. Lines starting with # are comments.\n"
        "# Environment variables (CCR_FULLSCREEN, CCR_VSYNC, CCR_FILTER, CCR_SIZE) and launcher options override these values.\n\n"
        "# Start in fullscreen: true or false.\nfullscreen = %s\n\n"
        "# Wait for the display refresh (stops tearing): true or false.\nvsync = %s\n\n"
        "# How the picture is scaled: linear (smooth) or nearest (sharp pixels).\nfilter = %s\n\n"
        "# Window size in pixels; 0 uses the default size.\nwindow_width = %d\nwindow_height = %d\n\n"
        "# Battle computer players: dreamcast or gba (the GBA game's placement rules).\ncpu_style = %s\n\n"
        "# Puzzle main 100 boards: dreamcast (the Dreamcast and mobile boards) or gba (the GBA's 100; two boards differ; needs the GBA ROM at setup).\npuzzle_boards = %s\n\n"
        "# Battle boards: dreamcast (the Dreamcast and mobile boards) or gba (the GBA's 24 boards; needs the GBA ROM at setup).\nbattle_boards = %s\n\n"
        "# Stage Challenge: dreamcast (the Dreamcast and mobile stages) or gba (the GBA's 25 stages and rules, with their own records; needs the GBA ROM at setup).\nchallenge_boards = %s\n\n"
        "# Battle field: dreamcast (4x maximum), mobile (2x maximum) or gba (whole-cell moves, at most 64 mice).\nbattle_field = %s\n\n"
        "# Board of the next battle round: next (the following board, like the Dreamcast and mobile games) or random (like the GBA: a random board, rarely the same one twice).\nbattle_next_board = %s\n\n"
        "# Battle cats: dreamcast (a cat in a rocket takes a third of the score) or gba (cats that eat 50 mice grow and take half; over 99 they leave).\nbattle_cats = %s\n\n"
        "# 4P/Team handicap of players 1-4, 0-5: levels 1-4 cut what a cat takes by 20%% steps, 5 = a cat takes nothing (humans only).\nbattle_handicap = %d %d %d %d\n\n"
        "# Battle roulette of the GBA game: five more events and its own odds (true or false; needs the GBA ROM at setup).\ngba_roulette = %s\n\n"
        "# Labels on the roulette drum: dreamcast or hd (with GBA pictures for the GBA-only events), gba, or auto (hd when installed, otherwise dreamcast).\nroulette_graphics = %s\n\n"
        "# Look of the screens, menus and HUDs: dreamcast, mobile, or auto (Dreamcast when its art was extracted, otherwise mobile).\npresentation = %s\n\n"
        "# Mobile screens: phone (large, for small screens), tablet, or auto (phone on screens under 7 inches).\nmobile_layout = %s\n\n"
        "# Music and sound effects: dreamcast (CD tracks and original cues), mobile (iOS/Android files), gba (the GBA ROM's own), or auto (Dreamcast first; mobile fills gaps).\nsound_source = %s\n\n"
        "# With the mobile presentation: draw cats, mice and boards with the Dreamcast 3D models when setup provides them (the Dreamcast presentation always does).\nmodels_3d = %s\n\n"
        "# Open every puzzle group and costume without playing for them: true or false (the original unlocks them by clearing stages).\nunlock_all = %s\n\n"
        "# Rumble a game controller with rumble on 50 or ? mouse rocket arrivals, rocket departures and congratulations: true or false (mobile only).\nvibration = %s\n\n"
        "# Controller arrow placement: pro (4 buttons), rotate (A starts North / B starts South and rotates clockwise), or dpad (hold A/B + D-pad).\ncontrol_method = %s\n\n"
        "# Dreamcast mouse appearance: 0 = Normal, 1 = Chao, 2 = Pians (requires the original unlock conditions).\ncharacter_style = %d\n\n"
        "# Optional DLC character-pack .VMS stem.\ndlc_skin = %s\n\n"
        "# Dreamcast Options 4P/Team values: play time 1-3, speed 1-5, High mice, and arrow reset.\n"
        "battle_time = %d\nbattle_speed = %d\nbattle_mice = %d\nbattle_arrow = %d\n\n"
        "# Dreamcast Options General values: output, Jump Pack, Music Test 0-14, and SE Test 0-127.\n"
        "sound_output = %d\njump_pack = %d\nmusic_test = %d\nse_test = %d\n\n"
        "# Rounds won in online 4P Battle and Team Battle matches.\ngba_wins = %d %d\n\n"
        "# Log detail: 0 = off, 1 = sessions and match results, 2 = also every screen change.\nlog_level = %d\n\n"
        "# The log file (logs/ccr.log) rotates when it reaches this many kilobytes; this many old files are kept.\nlog_max_kb = %d\nlog_keep_files = %d\n",
        s.fullscreen ? "true" : "false", s.vsync ? "true" : "false", s.filter.c_str(), s.width, s.height, s.cpuStyle.c_str(), s.puzzleBoards.c_str(), s.battleBoards.c_str(), s.challengeBoards.c_str(), s.battleField.c_str(), s.battleNextBoard.c_str(), s.battleCats.c_str(), s.handicap[0], s.handicap[1], s.handicap[2], s.handicap[3], s.gbaRoulette ? "true" : "false", s.rouletteGraphics.c_str(), s.presentation.c_str(), s.mobileLayout.c_str(), s.soundSource.c_str(), s.models3d ? "true" : "false", s.unlockAll ? "true" : "false", s.vibration ? "true" : "false", s.controlMethod.c_str(), s.characterStyle, s.dlcSkin.c_str(),
        s.battleTime, s.battleSpeed, s.battleMice, s.battleArrow, s.soundOutput, s.jumpPack, s.musicTest, s.seTest, s.gbaWins[0], s.gbaWins[1],
        s.logLevel, s.logMaxKb, s.logKeepFiles);
    std::string text = b; bool any = false;
    for (int i = 0; i < 12; ++i) if (!s.phrases[i].empty()) { if (!any) text += "\n# Dreamcast Options, Keyboard F-key Settings: the phrases written there, as hexadecimal bytes.\n"; any = true; text += "phrase_f" + std::to_string(i + 1) + " = " + hexText(s.phrases[i]) + "\n"; }
    return text;
}
inline bool readFile(const std::string& path, std::string& out) { FILE* f = fopen(path.c_str(), "rb"); if (!f) return false; char buf[4096]; size_t n; out.clear(); while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n); fclose(f); return true; }
inline bool writeFile(const std::string& path, const std::string& data) { FILE* f = fopen(path.c_str(), "wb"); if (!f) return false; const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size(); fclose(f); return ok; }
// Reads settings.ini from dir; creates it with the commented defaults when it does not exist (or cannot be read).
inline Settings loadOrCreateSettings(const std::string& dir) {
    const std::string path = dir + "/settings.ini"; std::string text;
    if (readFile(path, text)) return parseSettings(text);
    Settings d; writeFile(path, settingsText(d)); return d;
}
// The folder for saves, settings and logs. Creates it.
inline std::string resolveDataDir(const std::string& programDir, const std::string& assetRoot, bool portableFlag) {
    namespace fs = std::filesystem; std::error_code ec;
    const bool env = getenv("CCR_PORTABLE") && atoi(getenv("CCR_PORTABLE")) != 0;
    const bool portable = portableFlag || env || fs::exists(fs::path(programDir) / "portable.txt", ec);
    const std::string dir = portable ? (fs::path(programDir) / "data").generic_string() : assetRoot;
    fs::create_directories(dir, ec); return dir;
}
// logs/ccr.log, rotated by size: ccr.log -> ccr.1.log -> ... (the oldest beyond keepFiles is deleted).
class RotatingLog {
public:
    void open(const std::string& dir, int level, int maxKb, int keepFiles) {
        namespace fs = std::filesystem; std::error_code ec;
        level_ = level; maxBytes_ = (size_t)std::max(1, maxKb) * 1024; keep_ = std::max(1, keepFiles); base_ = dir + "/logs"; if (level_ <= 0) return;
        fs::create_directories(base_, ec); rotate();
    }
    void write(int level, const char* text) {
        if (level > level_ || level_ <= 0 || base_.empty()) return;
        const std::string path = base_ + "/ccr.log"; FILE* f = fopen(path.c_str(), "ab"); if (!f) return;
        time_t t = time(nullptr); char ts[32]; struct tm tmv;
#ifdef _WIN32
        localtime_s(&tmv, &t);
#else
        localtime_r(&t, &tmv);
#endif
        strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tmv); fprintf(f, "%s %s\n", ts, text); long sz = ftell(f); fclose(f);
        if (sz > 0 && (size_t)sz >= maxBytes_) rotate();
    }
    // Moves ccr.log aside when it is already over the limit (also called at open, so a long session never grows past it).
    void rotate() {
        namespace fs = std::filesystem; std::error_code ec; const fs::path cur = fs::path(base_) / "ccr.log";
        if (!fs::exists(cur, ec) || fs::file_size(cur, ec) < maxBytes_) return;
        fs::remove(numbered(keep_), ec);
        for (int i = keep_ - 1; i >= 1; --i) if (fs::exists(numbered(i), ec)) fs::rename(numbered(i), numbered(i + 1), ec);
        fs::rename(cur, numbered(1), ec);
    }
private:
    int level_ = 0, keep_ = 5; size_t maxBytes_ = 256 * 1024; std::string base_;
    std::filesystem::path numbered(int i) const { return std::filesystem::path(base_) / ("ccr." + std::to_string(i) + ".log"); }
};
} // namespace ccr
