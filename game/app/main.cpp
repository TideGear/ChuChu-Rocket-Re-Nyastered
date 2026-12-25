// Re-Nyastered game app (vertical slice, in progress): menu, puzzle mode and battle mode vs CPU players with extracted iOS art.
// usage: ccr <cache assets dir> [mode: menu|puzzle|battle] [stage] [seed] [cpu levels e.g. 3,3,3]
// Simulation: fixed 60 Hz (verified against the original); drawing is interpolated and resolution independent (logical 768x640 scaled to the window).
// Env: CCR_SIZE=3840x2160 CCR_FULLSCREEN=1 CCR_VSYNC=0 CCR_FILTER=nearest|linear CCR_MINUTES=1..3; CCR_SHOT=<bmp> CCR_TICKS=n renders headlessly (dummy video/audio, software renderer). CCR_KEYS_UP at CCR_KEYUP_TICK releases scripted keys.
#define SDL_MAIN_HANDLED
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif
#include <SDL.h>
#include "draw_log.hpp"
#include "gba_sound.hpp"
#include <ctime>
#include <optional>
#ifdef __ANDROID__
#include <jni.h>
#endif
#include "../core/battle.hpp"
#include "../core/tutorial.hpp"
#include "../core/dc_cursor.hpp"
#include "../core/audio_mix.hpp"
#include "../core/dc_demo.hpp"
#include "../core/dc_staffroll.hpp"
#include "../core/result_camera.hpp"
#include "../core/angle.hpp"
#include "battle_preview.hpp"
#include "roulette_pose.hpp"
#include "roulette_draw.hpp"
#include "rocket_lid.hpp"
#include "dc_rocket.hpp"
#include "../core/challenge.hpp"
#include "../core/challenge_battle.hpp"
#include "../core/userdata.hpp"
#include "../core/padmap.hpp"
#include "../core/puzzle_pause.hpp"
#include "../core/vms.hpp"
#include "../core/editor.hpp"
#include "../core/gba_char_edit.hpp"
#include "online.hpp"
#include "model3d.hpp"
#include <filesystem>
#ifdef _WIN32
#include <windows.h>
#endif
#include "rocket_launch.hpp"
#include "startup.hpp"
#include <array>
#include <fstream>
#include <iterator>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <utility>
#include <string>
#include <functional>
#include <map>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <filesystem>
#include <algorithm>
#include <random>
// Sets an environment variable that getenv() sees on every platform (SDL_setenv does not update the C runtime's copy on Windows).
static void ccrSetEnv(const char* k, const char* v, int overwrite) {
#ifdef _WIN32
    if (!overwrite && getenv(k)) return; _putenv_s(k, v);
#else
    setenv(k, v, overwrite);
#endif
}
static bool writeFileAtomic(const std::string& path, const std::vector<uint8_t>& data) {
    const std::string temp = path + ".tmp";
    FILE* f = fopen(temp.c_str(), "wb"); if (!f) return false;
    const bool written = data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size();
    const bool flushed = written && fflush(f) == 0;
    const bool closed = fclose(f) == 0;
    if (!written || !flushed || !closed) { std::error_code ec; std::filesystem::remove(temp, ec); return false; }
#ifdef _WIN32
    if (!MoveFileExA(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ec; std::filesystem::remove(temp, ec); return false;
    }
#else
    std::error_code ec; std::filesystem::rename(temp, path, ec);
    if (ec) { std::filesystem::remove(temp, ec); return false; }
#endif
    return true;
}
static bool writeTextAtomic(const std::string& path, const std::string& data) {
    return writeFileAtomic(path, std::vector<uint8_t>(data.begin(), data.end()));
}
#ifdef _WIN32
#include "launcher_setup.hpp"
#elif !defined(__EMSCRIPTEN__)
#include "launcher_setup_posix.hpp"
#endif
#include "../setup/sound_render.hpp"
#include "../setup/pack.hpp"
extern "C" {
#include "stb_vorbis.c"
}
using namespace ccr;

static const int CELL = 64, W = 12 * CELL, H = 9 * CELL + 64;
// iPad-class layout (Core::settingsInit iOS 0x135cc + the static layout struct at 0x131028, read 2026-11-14): screen 1024 x 768, cell pitch 64 (= 4.2667 px per world unit), field origin (184, 32); other layouts: Android 800x480 (pitch 50, origin 160,18), 480x320 (pitch 35, origin 61,4).
static const int GW = 1024, GH = 768, OX = 184, OY = 32;
// Mouse events and SDL_GetWindowSize share window coordinates, so map them to the renderer's current logical size ourselves (centred, uniform scale, as SDL_RenderSetLogicalSize
// presents it) instead of SDL_RenderWindowToLogical, whose cached display-scale state gave wrong cells on some Windows setups (Puzzle Stage Select, 2026-11-19).
static void ccrWindowToLogical(SDL_Renderer* ren, int wx, int wy, float* lx, float* ly) {
    int lw = 0, lh = 0; SDL_RenderGetLogicalSize(ren, &lw, &lh);
    SDL_Window* win = SDL_RenderGetWindow(ren); int ww = 0, wh = 0; if (win) SDL_GetWindowSize(win, &ww, &wh);
    if (lw <= 0 || lh <= 0 || ww <= 0 || wh <= 0) { SDL_RenderWindowToLogical(ren, wx, wy, lx, ly); return; }
    const float scale = std::min(ww / (float)lw, wh / (float)lh), ox = (ww - lw * scale) * 0.5f, oy = (wh - lh * scale) * 0.5f;
    *lx = (wx - ox) / scale; *ly = (wy - oy) / scale;
}
// SDL_RenderSetViewport(ren, nullptr) overwrites SDL_RenderSetLogicalSize's centered pillarbox/letterbox viewport with (0,0,outputW,outputH),
// pushing widescreen renders to the top-left and skewing SDL's logical event coordinates. Re-apply the logical size instead so centering stays intact.
static void ccrResetLogicalViewport(SDL_Renderer* ren) {
    int lw = 0, lh = 0; SDL_RenderGetLogicalSize(ren, &lw, &lh);
    if (lw > 0 && lh > 0) SDL_RenderSetLogicalSize(ren, lw, lh);
    else SDL_RenderSetViewport(ren, nullptr);
}
static void ccrSetLogicalSubViewport(SDL_Renderer* ren, int lw, int lh, const SDL_Rect& sub, float subScale) {
    int ow = 0, oh = 0;
    if (lw <= 0 || lh <= 0 || SDL_GetRendererOutputSize(ren, &ow, &oh) < 0 || ow <= 0 || oh <= 0) {
        SDL_RenderSetViewport(ren, &sub);
        SDL_RenderSetScale(ren, subScale, subScale);
        return;
    }
    const float scale = std::min(ow / (float)lw, oh / (float)lh);
    const float ox = (ow - lw * scale) * 0.5f, oy = (oh - lh * scale) * 0.5f;
    SDL_RenderSetLogicalSize(ren, 0, 0);
    const SDL_Rect phys{
        (int)std::lround(ox + sub.x * scale),
        (int)std::lround(oy + sub.y * scale),
        std::max(1, (int)std::lround(sub.w * scale)),
        std::max(1, (int)std::lround(sub.h * scale))
    };
    SDL_RenderSetViewport(ren, &phys);
    SDL_RenderSetScale(ren, scale * subScale, scale * subScale);
}
static bool ccrIsTouchMouse(const SDL_Event& e) {
    if (e.type == SDL_MOUSEMOTION) return e.motion.which == SDL_TOUCH_MOUSEID;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) return e.button.which == SDL_TOUCH_MOUSEID;
    return false;
}
struct FieldLayout {
    float left = OX, top = OY, cell = CELL;
    float wallMagnification = 1.0f;
    SDL_FPoint camera{GW / 2.0f, GH / 2.0f};
    float cameraDistance = 218.0f;

    float x(float cells) const { return left + cells * cell; }
    float y(float cells) const { return top + cells * cell; }
    float scale() const { return cell / CELL; }
    FieldLayout wallPlane() const {
        return {GW / 2.0f + (left - GW / 2.0f) * wallMagnification,
                GH / 2.0f + (top - GH / 2.0f) * wallMagnification,
                cell * wallMagnification};
    }
};

// Battle floor PowerVR quad in the 640x480 Dreamcast viewport, frame 3100.
static constexpr FieldLayout dcBattleField{
    136.92937f * 1.6f, 22.60363f * 1.6f, (457.67653f / 12) * 1.6f,
    218.0f / 215.0f
};
static const SDL_Color pcol[4] = {{60, 120, 255, 255}, {250, 170, 30, 255}, {240, 60, 60, 255}, {40, 190, 70, 255}};   // player order of the original art (arrow sheet r0645, cursor sheet r0732, rocket sheets r0651/r0663/r0675/r0687): blue, orange, red, green

// Built-in 5x7 bitmap font (uppercase, digits, basic punctuation) used when no mobile glyph sheet exists (a Dreamcast-only install has none; the disc's own fonts are not wired yet).
static const char kFontChars[] = "!%'()+,-./0123456789:<=>?ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const uint8_t kFont57[][7] = {{0x04,0x04,0x04,0x04,0x04,0x00,0x04},{0x19,0x1a,0x02,0x04,0x08,0x0b,0x13},{0x04,0x04,0x08,0x00,0x00,0x00,0x00},{0x02,0x04,0x08,0x08,0x08,0x04,0x02},{0x08,0x04,0x02,0x02,0x02,0x04,0x08},{0x00,0x04,0x04,0x1f,0x04,0x04,0x00},{0x00,0x00,0x00,0x00,0x06,0x04,0x08},{0x00,0x00,0x00,0x1f,0x00,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x0c,0x0c},{0x01,0x02,0x02,0x04,0x08,0x08,0x10},{0x0e,0x11,0x13,0x15,0x19,0x11,0x0e},{0x04,0x0c,0x04,0x04,0x04,0x04,0x0e},{0x0e,0x11,0x01,0x02,0x04,0x08,0x1f},{0x1e,0x01,0x01,0x0e,0x01,0x01,0x1e},{0x02,0x06,0x0a,0x12,0x1f,0x02,0x02},{0x1f,0x10,0x1e,0x01,0x01,0x11,0x0e},{0x06,0x08,0x10,0x1e,0x11,0x11,0x0e},{0x1f,0x01,0x02,0x04,0x08,0x08,0x08},{0x0e,0x11,0x11,0x0e,0x11,0x11,0x0e},{0x0e,0x11,0x11,0x0f,0x01,0x02,0x0c},{0x00,0x0c,0x0c,0x00,0x0c,0x0c,0x00},{0x02,0x04,0x08,0x10,0x08,0x04,0x02},{0x00,0x00,0x1f,0x00,0x1f,0x00,0x00},{0x08,0x04,0x02,0x01,0x02,0x04,0x08},{0x0e,0x11,0x01,0x02,0x04,0x00,0x04},{0x0e,0x11,0x11,0x1f,0x11,0x11,0x11},{0x1e,0x11,0x11,0x1e,0x11,0x11,0x1e},{0x0e,0x11,0x10,0x10,0x10,0x11,0x0e},{0x1e,0x11,0x11,0x11,0x11,0x11,0x1e},{0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f},{0x1f,0x10,0x10,0x1e,0x10,0x10,0x10},{0x0e,0x11,0x10,0x17,0x11,0x11,0x0f},{0x11,0x11,0x11,0x1f,0x11,0x11,0x11},{0x0e,0x04,0x04,0x04,0x04,0x04,0x0e},{0x07,0x02,0x02,0x02,0x02,0x12,0x0c},{0x11,0x12,0x14,0x18,0x14,0x12,0x11},{0x10,0x10,0x10,0x10,0x10,0x10,0x1f},{0x11,0x1b,0x15,0x15,0x11,0x11,0x11},{0x11,0x19,0x15,0x13,0x11,0x11,0x11},{0x0e,0x11,0x11,0x11,0x11,0x11,0x0e},{0x1e,0x11,0x11,0x1e,0x10,0x10,0x10},{0x0e,0x11,0x11,0x11,0x15,0x12,0x0d},{0x1e,0x11,0x11,0x1e,0x14,0x12,0x11},{0x0f,0x10,0x10,0x0e,0x01,0x01,0x1e},{0x1f,0x04,0x04,0x04,0x04,0x04,0x04},{0x11,0x11,0x11,0x11,0x11,0x11,0x0e},{0x11,0x11,0x11,0x11,0x11,0x0a,0x04},{0x11,0x11,0x11,0x15,0x15,0x1b,0x11},{0x11,0x11,0x0a,0x04,0x0a,0x11,0x11},{0x11,0x11,0x0a,0x04,0x04,0x04,0x04},{0x1f,0x01,0x02,0x04,0x08,0x10,0x1f}};
static const uint8_t* font57(unsigned char c) { if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32); for (size_t i = 0; i + 1 < sizeof kFontChars; i++) if ((unsigned char)kFontChars[i] == c) return kFont57[i]; return nullptr; }
// Lower-case 5 x 7 glyphs (classic public-domain dot-matrix shapes) for the fallback hint text used when no BIOS font was exported.
static const uint8_t kFont57Lower[26][7] = {
    {0,0,0x0e,0x01,0x0f,0x11,0x0f},{0x10,0x10,0x16,0x19,0x11,0x11,0x1e},{0,0,0x0e,0x10,0x10,0x11,0x0e},{0x01,0x01,0x0d,0x13,0x11,0x11,0x0f},{0,0,0x0e,0x11,0x1f,0x10,0x0e},
    {0x06,0x09,0x08,0x1c,0x08,0x08,0x08},{0,0x0f,0x11,0x11,0x0f,0x01,0x0e},{0x10,0x10,0x16,0x19,0x11,0x11,0x11},{0x04,0,0x0c,0x04,0x04,0x04,0x0e},{0x02,0,0x06,0x02,0x02,0x12,0x0c},
    {0x10,0x10,0x12,0x14,0x18,0x14,0x12},{0x0c,0x04,0x04,0x04,0x04,0x04,0x0e},{0,0,0x1a,0x15,0x15,0x11,0x11},{0,0,0x16,0x19,0x11,0x11,0x11},{0,0,0x0e,0x11,0x11,0x11,0x0e},
    {0,0x1e,0x11,0x11,0x1e,0x10,0x10},{0,0x0f,0x11,0x11,0x0f,0x01,0x01},{0,0,0x16,0x19,0x10,0x10,0x10},{0,0,0x0f,0x10,0x0e,0x01,0x1e},{0x08,0x08,0x1c,0x08,0x08,0x09,0x06},
    {0,0,0x11,0x11,0x11,0x13,0x0d},{0,0,0x11,0x11,0x11,0x0a,0x04},{0,0,0x11,0x11,0x15,0x15,0x0a},{0,0,0x11,0x0a,0x04,0x0a,0x11},{0,0x11,0x11,0x11,0x0f,0x01,0x0e},{0,0,0x1f,0x02,0x04,0x08,0x1f}};
static const uint8_t* font57mixed(unsigned char c) { if (c >= 'a' && c <= 'z') return kFont57Lower[c - 'a']; return font57(c); }
// Last-resort text when neither a generated font atlas nor a user BIOS atlas loaded.
static void drawBitmapFallbackText(SDL_Renderer* renderer, const char* text, int x, int y) {
    for (const unsigned char* c = (const unsigned char*)text; *c; ++c, x += 12) {
        if (const uint8_t* glyph = font57mixed(*c)) {
            for (int row = 0; row < 7; ++row) for (int col = 0; col < 5; ++col)
                if (glyph[row] >> (4 - col) & 1) { const SDL_Rect d{x + col * 2, y + 5 + row * 2, 2, 2}; SDL_RenderFillRect(renderer, &d); }
        } else if (*c == '"') {
            const SDL_Rect left{x + 2, y + 5, 2, 4}, right{x + 6, y + 5, 2, 4};
            SDL_RenderFillRect(renderer, &left); SDL_RenderFillRect(renderer, &right);
        }
    }
}

struct Sheet { SDL_Texture* tex = nullptr; int w = 0, h = 0; std::vector<SDL_Rect> fr; std::vector<SDL_Point> off; std::vector<float> fit; std::vector<SDL_Point> box; std::vector<SDL_Point> sz;
    SDL_Texture* inner = nullptr; std::vector<SDL_Rect> in, whole; std::vector<SDL_Point> empty; };   // sz = frame record shorts 0, 1 (the size the panel calls use), box = shorts 2, 3   // box = frame record shorts 2, 3 (the draw box BHLib_RenderTexture callers use, minus 2)   // fit: per-frame scale to the original iPad (HD 1.0) frame width   // off = the frame record's draw offset (xoff, yoff) from the anchor, in sheet pixels

static constexpr int kMobilePuzzleSource = 5;
struct Stages { struct E { Stage st; std::array<uint8_t, 4> stock{}; char title[33]; int src, idx; }; std::vector<E> list; };
static bool loadStages(const char* path, Stages& out, int onlySrc) {
    FILE* f = fopen(path, "rb"); if (!f) return false;
    uint32_t n; if (fread(&n, 4, 1, f) != 1) { fclose(f); return false; }
    for (uint32_t i = 0; i < n; i++) {
        uint8_t h[4], w[237]; Stages::E e;
        if (fread(h, 1, 4, f) != 4 || fread(e.st.tiles, 1, 108, f) != 108 || fread(w, 1, 237, f) != 237) break;
        bool bad = false;
        if (h[0] == kMobilePuzzleSource) {
            bad = fread(e.stock.data(), 1, e.stock.size(), f) != e.stock.size();
        } else {
            for (int i = 0; i < h[1]; ++i) {
                uint8_t arrow[3];
                if (fread(arrow, 1, sizeof arrow, f) != sizeof arrow) { bad = true; break; }
                ++e.stock[arrow[2] & 3];
            }
        }
        std::memset(e.title, 0, sizeof e.title);
        if (bad || fread(e.title, 1, 32, f) != 32) break;
        e.title[32] = 0; e.src = h[0]; e.idx = h[2] | (h[3] << 8);
        for (int r = 0; r < 10; r++) for (int c = 0; c < 12; c++) e.st.hw[r * 12 + c] = w[25 * r + c];
        for (int r = 0; r < 9; r++) for (int c = 0; c < 13; c++) e.st.vw[r * 13 + c] = w[25 * r + 12 + c];
        if (h[0] == onlySrc) out.list.push_back(e);
    }
    fclose(f); return !out.list.empty();
}

// Puzzle stage sets: 0 main, 1 GBA extras, 2 Dreamcast Express, 3 imported packs, 4 PuzzleP DLC, 5 the mobile games' 16 further groups ("Extra" in their text table, 0390).
static const int kStageSets = 6;
static constexpr int kStageSetOrder[kStageSets] = {0, 5, 1, 4, 2, 3};   // the order the set button goes through
static const char* stageSetName(int set) { static const char* const n[kStageSets] = {"Original 100", "GBA 2500", "DEPuzzle", "Imported", "PuzzleP", "Mobile Extra"}; return n[set]; }
static std::string stageGroupName(int set, int group) { static const char* const n[kStageSets] = {"Original", "GBA", "DEPuzzle", "Import", "PuzzleP", "Extra"}; return set == 2 || set == 4 ? n[set] : n[set] + (" " + std::to_string(group + 1)); }
static std::string stageTitle(const Stages::E& e) { std::string t = e.title; while (!t.empty() && t.back() == ' ') t.pop_back(); return t; }
// Boards are remembered by content, so clear marks survive a changed import folder and a board that is in two sets counts in both.
static uint64_t stageKey(const Stages::E& e) {
    uint64_t h = 14695981039346656037ull;
    auto add = [&](const auto& a) { for (const auto v : a) { h ^= (uint8_t)v; h *= 1099511628211ull; } };
    add(e.st.tiles); add(e.st.hw); add(e.st.vw); add(e.stock);
    return h;
}
static bool (*gTitleReady)(const std::string&) = nullptr;   // whether the installed fonts can draw a title (Shift-JIS needs the BIOS glyph sheet)
static bool titleReady(const std::string& t) { if (gTitleReady) return gTitleReady(t); for (const unsigned char c : t) if (c < 0x20 || c > 0x7e) return false; return true; }
static bool gJapanese = false;   // the game's language is Japanese
static std::string gImportDir;   // <data folder>/imports: Dreamcast puzzle packs (.VMS) the player dropped there become stage set 3
static const int kImportedSource = 5;
static std::string puzzleTitleForAsciiUi(const std::string& title, int index) {
    bool printable = !title.empty();
    for (unsigned char c : title) if (c < 0x20 || c > 0x7e) printable = false;
    return printable ? title : "PUZZLE " + std::to_string(index + 1);
}
static bool loadImportedPacks(Stages& out) {
    namespace fs = std::filesystem; std::error_code ec; if (gImportDir.empty() || !fs::is_directory(gImportDir, ec)) return false;
    std::vector<std::string> files;
    for (auto& de : fs::directory_iterator(gImportDir, ec)) { std::string ext = de.path().extension().string(); for (auto& c : ext) c = (char)tolower((unsigned char)c); if (ext == ".vms") files.push_back(de.path().string()); }
    std::sort(files.begin(), files.end());
    int idx = 0;
    for (const auto& path : files) {
        FILE* f = fopen(path.c_str(), "rb"); if (!f) continue;
        std::vector<uint8_t> data; uint8_t buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) data.insert(data.end(), buf, buf + n);
        fclose(f);
        std::vector<VmsPuzzle> puzzles; if (vms::readPack(data, puzzles) <= 0) continue;   // not a puzzle pack (a character pack, or damaged): skipped
        for (const auto& p : puzzles) {
            Stages::E e; std::memset(&e.st, 0, sizeof e.st);
            std::memcpy(e.st.tiles, p.tiles, 108);
            for (int r = 0; r < 10; r++) for (int c = 0; c < 12; c++) e.st.hw[r * 12 + c] = p.walls[25 * r + c];
            for (int r = 0; r < 9; r++) for (int c = 0; c < 13; c++) e.st.vw[r * 13 + c] = p.walls[25 * r + 12 + c];
            for (const auto& ar : p.arrows) ++e.stock[ar.dir & 3];
            const std::string displayTitle = !p.title.empty() && titleReady(p.title) ? p.title : puzzleTitleForAsciiUi(p.title, idx);   // Shift-JIS titles need the BIOS glyph sheet; a number stands in without it
            std::memset(e.title, 0, sizeof e.title);
            std::strncpy(e.title, displayTitle.c_str(), sizeof e.title - 1);
            e.src = kImportedSource; e.idx = idx++; out.list.push_back(e);
        }
    }
    return !out.list.empty();
}
static std::string tutorialFile(const std::string& root) { return root + "/mobile_tutorial.bin"; }   // the mobile versions' record after their hundred puzzles: the three lessons' own boards
static bool loadStageSet(const std::string& root, int set, Stages& out, bool gbaMain = false) {   // gbaMain: settings puzzle_boards = gba (set 0 from the GBA ROM's own 100)
    if (set == 3) return loadImportedPacks(out);
    if (set == 2) return loadStages((root + "/gba/dlc_stages.bin").c_str(), out, 3);
    if (set == 4) return loadStages((root + "/gba/dlc_stages.bin").c_str(), out, 2);
    if (set == 5) return loadStages((root + "/mobile_extra.bin").c_str(), out, kMobilePuzzleSource);
    if (set == 1) {   // the cartridge's own titles; "GBA #1234" where no installed font can draw one. A Japanese title gives way to the English one the mobile games gave the same board.
        if (!loadStages((root + "/gba/gba_stages.bin").c_str(), out, 1)) return false;
        std::unordered_map<uint64_t, std::string> english; Stages named;
        loadStages((root + "/mobile_extra.bin").c_str(), named, kMobilePuzzleSource);
        for (const auto& e : named.list) english.emplace(stageKey(e), stageTitle(e));
        for (size_t i = 0; i < out.list.size(); ++i) {
            std::string title = stageTitle(out.list[i]); bool ascii = !title.empty();
            for (const unsigned char c : title) if (c > 0x7e) ascii = false;
            if (!ascii && (!gJapanese || title.empty() || !titleReady(title))) { const auto it = english.find(stageKey(out.list[i])); if (it != english.end()) title = it->second; }
            if (!titleReady(title)) title.clear();
            char number[16]; std::snprintf(number, sizeof number, "GBA #%04d", (int)i + 1);
            std::snprintf(out.list[i].title, sizeof out.list[i].title, "%s", title.empty() ? number : title.c_str());
        }
        return true;
    }
    if (set == 0 && !gbaMain) {
        // Prefer the Dreamcast's own 100 stages when available. Two GBA main-set records differ from Dreamcast (stage_registry.py); mobile is the fallback when no disc stage export exists.
        if (loadStages((root + "/dreamcast_puzzles.bin").c_str(), out, 4)) return true;
        if (loadStages((root + "/mobile_puzzles.bin").c_str(), out, kMobilePuzzleSource)) return true;
    }
    return loadStages((root + "/gba/gba_stages.bin").c_str(), out, set);
}

// Battle boards: the Dreamcast/mobile set (battle_stages.bin source 2, BTSTAGE25) or, with battle_boards = gba, the GBA's 24 (gba/gba_battle.bin source 6, tools/export_testdata.py).
// Every battle menu offers boards 0..23 plus Random (DC setup chosenStage, HD SettingsLevelList), so both sets fill it.
static constexpr int kGbaBattleSource = 6;
static bool gbaBattleBoardsInstalled(const std::string& root) { Stages s; return loadStages((root + "/gba/gba_battle.bin").c_str(), s, kGbaBattleSource) && s.list.size() >= 24; }
static bool loadBattleBoards(const std::string& root, Stages& out, bool gba) {
    if (gba && loadStages((root + "/gba/gba_battle.bin").c_str(), out, kGbaBattleSource) && out.list.size() >= 24) return true;
    out.list.clear(); return loadStages((root + "/battle_stages.bin").c_str(), out, 2);
}
// Stage Challenge boards: the Dreamcast/mobile 25 (battle_stages.bin source 3) or, with challenge_boards = gba, the GBA's 25 (gba/gba_challenge.bin source 7).
static constexpr int kGbaChallengeSource = 7;
static bool gChallengeGba = false;   // App::gbaChallenge(), mirrored for the board loaders below App
static bool gbaChallengeInstalled(const std::string& root) { Stages s; return loadStages((root + "/gba/gba_challenge.bin").c_str(), s, kGbaChallengeSource) && s.list.size() >= 25; }
static bool loadChallengeBoards(const std::string& root, Stages& out) {
    if (gChallengeGba && loadStages((root + "/gba/gba_challenge.bin").c_str(), out, kGbaChallengeSource) && out.list.size() >= 25) return true;
    out.list.clear(); return loadStages((root + "/battle_stages.bin").c_str(), out, 3);
}
static bool challengeBoardsAvailable(const std::string& root) { Stages s; return loadChallengeBoards(root, s) && s.list.size() >= 25; }
static std::vector<int> dcCharacterChoices(bool challengeCleared, bool maniaCleared) {
    std::vector<int> styles{0};
    if (challengeCleared) styles.push_back(1);   // Chao is style 1
    else if (maniaCleared) styles.push_back(2);  // Pians occupy the first unlocked slot if Challenge is still incomplete
    if (challengeCleared && maniaCleared) styles.push_back(2);
    return styles;
}
static int dcMousePoseClock(bool taskPass, uint32_t globalTime, int previousPose) {
    return taskPass ? static_cast<int>(globalTime & 7u) : (previousPose & 7);
}
static int dcBattleCursorAngle(int player, int taskPasses) {
    const uint32_t angle = (static_cast<uint32_t>(player) << 14) +
                           static_cast<uint32_t>(taskPasses) * 0x1000u;
    return static_cast<int>(angle & 0xffffu);
}
static int dcPuzzleCursorNextPasses(int taskPasses, bool dash) { return taskPasses + (dash ? 2 : 1); }
static constexpr int kDcFailureFocusLifetimePasses = 180;   // FocusControll update 0x8c02c4e0 retires at age 180
static int dcFailureFocusAge(int failureFrames, bool dash) {
    return failureFrames * (dash ? 2 : 1);   // Puzzle Dash executes two task-server passes per displayed frame
}
static bool dcFailureFocusVisible(int failureFrames, bool dash, int holdFrames = 120) {
    return failureFrames > 0 && failureFrames <= holdFrames && dcFailureFocusAge(failureFrames, dash) < kDcFailureFocusLifetimePasses;
}
static float dcFailureFocusScale(int age) {
    return age < 30 ? 16.0f - 0.5f * static_cast<float>(age) : 1.0f;   // FocusControll draw 0x8c02c4f8
}
static int dcBattleCursorPasses(bool dreamcastBattle, int taskPasses, int frame) {
    return dreamcastBattle ? taskPasses : frame;
}
static bool dcBattleCursorIntroPass(int introTick) {
    return introTick > 24 && introTick <= 120;
}
static bool dcBattleCursorTaskRuns(bool dreamcastBattle, uint32_t taskMask) {
    return !dreamcastBattle || battleTaskClassRuns(4, taskMask);
}
static bool dcBattleAcceptsArrow(bool dreamcastBattle, uint32_t taskMask, bool rollPending) {
    return dcBattleCursorTaskRuns(dreamcastBattle, taskMask) && !rollPending;
}
static bool dcBattleSamplesPad(bool dreamcastBattle, int introTick, bool playing,
                               uint32_t taskMask, bool rollPending) {
    if (!dreamcastBattle) return playing && !rollPending;
    return dcBattleCursorTaskRuns(true, taskMask) &&
           (playing || dcBattleCursorIntroPass(introTick));
}
static int dcMouseFrameForDraw(bool dcProjection, int modePoseOverride, uint32_t globalTime, int simNow) {
    if (modePoseOverride >= 0) return modePoseOverride & 7;
    return dcProjection ? static_cast<int>((globalTime - 1u) & 7u) : (std::max(0, simNow - 1) & 7);
}
static int dcMouseFrameForEntity(bool dcProjection, bool modePoseOverride, bool mouse,
                                 bool frameHeld, int heldFrame, int sharedFrame, int forcedFrame) {
    if (forcedFrame >= 0) return forcedFrame & 7;
    return dcProjection && modePoseOverride && mouse && frameHeld ? heldFrame & 7 : sharedFrame & 7;
}
// Entry callback 0x8c0195d4 leaves task+52 at the prior walk pose; draw 0x8c01946c consumes it.
static int dcMouseEntryPoseFromWalkPose(int walkPose) { return (walkPose + 7) & 7; }
static float interpolateLoopPhase(float previous, float current, float alpha, float period) {
    if (period <= 0.0f) return current;
    float delta = current - previous;
    if (delta < -period * 0.5f) delta += period;
    else if (delta > period * 0.5f) delta -= period;
    float phase = previous + delta * std::clamp(alpha, 0.0f, 1.0f);
    phase = std::fmod(phase, period);
    return phase < 0.0f ? phase + period : phase;
}
static std::string dcMouseModelName(int type, int frame, int style = 0) {
    if (style == 2) return "pian" + std::to_string(frame & 7);  // FUN_8c019e26 selects the Pian frame mesh for all mouse types
    if (type == 1) return style == 1 ? "chao_gold" : "mouse_b";
    if (type == 2) return style == 1 ? "chao_roulette" : "mouse_a";
    if (style == 1) return "chao" + std::to_string(frame & 7);
    return "mouse" + std::to_string(frame & 7);
}

struct App;
struct OpenControllers;
struct StarBackground {
    struct Star { float x, y, speed; int frame; };
    struct Twinkle { float x, y; int period, remaining; };
    std::array<Star, 322> stars;
    std::array<Twinkle, 161> twinkles;
    StarBackground() {
        // Use the original generator on a separate stream so visuals cannot affect play.
        Rng rng(1);
        for (auto& star : stars) {
            star.x = static_cast<float>(rng.u32() % GW);
            star.y = static_cast<float>(rng.u32() % GH);
            star.speed = (rng.u32() & 255) * (1.0f / 64) + 0.3f;
            star.frame = rng.u32() & 31;
        }
        for (auto& star : twinkles) {
            star.x = static_cast<float>(rng.u32() % GW);
            star.y = static_cast<float>(rng.u32() % GH);
            star.period = 3 + (rng.u32() & 63);
            star.remaining = rng.u32() % star.period;
        }
    }
    void tick(bool vertical) {
        for (auto& star : stars) {
            if (vertical) {
                star.y += 2.0f * star.speed;
                if (star.y > GH) star.y -= GH;
            } else {
                star.x = static_cast<float>(star.x - 1.5 * star.speed);
                if (star.x < 0.0f) star.x += GW;
            }
        }
        for (auto& star : twinkles) if (--star.remaining < 0) star.remaining = star.period;
    }
    void draw(App& a) const;
};

struct App {
    uint32_t globalTime = 0; // 0x8c016cc8: once per outer task pass, including menus
    uint32_t dcModeSelectCatDraws = 0; // 0x8c0b6bd8: global draw counter; Mode Select cat uses its remainder modulo 40.
    uint32_t dcModeSelectCursorDraws = 0; // 0x8c0b6bdc: selected-row effect counter; frame = (counter / 4) % 12.
    bool dcTitleInputGateOpened = false; // Original RAM latch 0x8c0b8ae4: first Title callback opens it at age 72; no reset at menu return.
    StarBackground stars;
    SDL_Window* win = nullptr; SDL_Renderer* ren = nullptr; std::string root, saveDir; net::Online online; RotatingLog log; PadMap padMap; QuitHold quitHold; DreamcastTitleChord titleChord; Settings settings; ModelPack models3d; bool models3dTried = false, mobileSheetsMissing = false;
    // Presentation (settings.ini "presentation", CCR_PRESENTATION overrides): dcLook = the Dreamcast screens, menus, HUDs, cursors and 3D field; otherwise the mobile ones.
    // Resolved once at start by resolvePresentation(): "auto" takes the Dreamcast look whenever its art was extracted, and either choice falls back to the other when its own art is missing.
    bool dcLook = false, mobileArt = false, dcArt = false;
    // The mobile games have two layouts: phone (480x320, Android 1.15 and iOS 1.1.2) and tablet (1024x768, HD 1.0). settings.ini "mobile_layout" chooses; "auto" takes the phone one on a screen under 7 inches.
    bool phoneWanted = false; static inline bool phoneArtInstalled = false;
    bool phoneLayout() const { return phoneWanted && !dcLook; }
    static bool smallScreen(float inches) { return inches > 0 && inches < 7.0f; }
    static float screenInches() {   // 0 = unknown (a headless run, or a system that does not say)
        SDL_DisplayMode m; float d = 0, h = 0, v = 0; if (SDL_GetDesktopDisplayMode(0, &m) != 0 || SDL_GetDisplayDPI(0, &d, &h, &v) != 0 || h <= 1 || v <= 1) return 0;
        const float x = (float)m.w / h, y = (float)m.h / v; return std::sqrt(x * x + y * y);
    }
    void resolveLayout() {   // CCR_LAYOUT = phone or tablet: headless checks
        const char* e = getenv("CCR_LAYOUT"); const std::string want = e && *e ? e : settings.mobileLayout;
#if defined(__ANDROID__)
        static const bool small = !SDL_IsTablet();   // the system's own test: a diagonal of 7 inches
#else
        static const bool small = smallScreen(screenInches());
#endif
        std::error_code ec; phoneArtInstalled = std::filesystem::exists(root + "/ret_all/phone_ret/layout.bin", ec);   // iOS 1.1 or 1.1.2, or an older setup; without it every screen stays as in the tablet layout
        phoneWanted = phoneArtInstalled && (want == "phone" || (want != "tablet" && small));
    }
    bool titlePad() const { return padOk && !(phoneLayout() && tbg.tex && tprompt.tex && trocket.tex && tlogo.tex); }
    bool menuPad() const { return padOk && !(phoneLayout() && menuOk); }
    bool vibrationPending = false; OpenControllers* pads = nullptr;   // mobile vibration: an event sets the flag when settings.vibration is on; flushVibration() rumbles the pads once per tick
    void requestVibration() { if (settings.vibration) vibrationPending = true; }
    void flushVibration();
    bool padHasRumble() const;
    bool mobileSound = false;   // sound_source = mobile and the iOS/Android audio is installed: mobile music and cues 0..28 first, Dreamcast fills the rest
    bool gbaSound = false;      // sound_source = gba and gba/sound.bin is installed: the ROM's own tunes and sounds, Dreamcast or mobile ones for what it does not have
    gbasound::Bank gbaBank;     // loaded whenever it is installed: the five GBA-only roulette events and Character Edit have tunes of their own
    bool useModels3d() { if (!models3dTried) { models3dTried = true; const char* force = getenv("CCR_MODELS"); if (dcLook || (force && *force ? atoi(force) != 0 : settings.models3d)) models3d.load(ren, root + "/dreamcast/models.bin"); } return !models3d.models.empty(); }
    // An environment/launcher override (CCR_PRESENTATION, CCR_SOUND_SOURCE) wins until the player changes that row in Options, which clears it.
    static std::string requestedChoice(const char* env, const std::string& setting) { const char* e = getenv(env); const std::string v = e && *e ? e : setting; return v == "dreamcast" || v == "mobile" || v == "gba" ? v : "auto"; }
    void resolvePresentation() {
        std::error_code ec; resolveLayout();
        dcArt = dcModeSelect.tex && dcStartup.tex && std::filesystem::exists(root + "/dreamcast/models.bin", ec);
        const std::string want = requestedChoice("CCR_PRESENTATION", settings.presentation);
        dcLook = want == "mobile" ? !mobileArt && dcArt : want == "dreamcast" ? dcArt || !mobileArt : dcArt;
        const std::string got = dcLook ? "dreamcast" : "mobile";
        char line[200]; snprintf(line, sizeof line, "presentation %s (requested %s; Dreamcast art %s, mobile art %s)", got.c_str(), want.c_str(), dcArt ? "yes" : "no", mobileArt ? "yes" : "no");
        log.write(1, line); if (want != "auto" && want != got) printf("%s\n", line);
    }
    // This port's own settings rows, shared by the mobile Options page and the Dreamcast Options "Re-Nyastered Settings" page (neither original has them).
    enum PortRow { PortLook, PortSound, Port3d, PortRuleSet, PortCpu, PortGbaRoulette, PortBattleCats, PortBattleField, PortNextBoard, PortRouletteArt, PortUnlock, PortPuzzleBoards, PortBattleBoards, PortChallengeBoards, PortLayout, PortVibration, PortControlMethod, PortFullscreen, PortVsync, PortFilter, PortLog, PortPack, PortRemap, PortCharEdit, PortRowCount };   // PortCharEdit opens the GBA character editor; PortPack makes the file for another device (setup/pack.hpp)
    ccr::pack::Job packJob;
#ifdef __ANDROID__
    // Android is always full screen, so its row opens setup instead: some home screens (Fire tablets) show no menu when the app's icon is held.
    static void openAndroidSetup() {
        JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv()); jobject activity = env ? static_cast<jobject>(SDL_AndroidGetActivity()) : nullptr; if (!activity) return;
        jclass type = env->GetObjectClass(activity);
        if (jmethodID open = env->GetMethodID(type, "openSetup", "()V")) env->CallVoidMethod(activity, open);
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(type); env->DeleteLocalRef(activity);
    }
#endif
    std::string packFolder() const { std::error_code e; const auto up = std::filesystem::absolute(root, e).lexically_normal(); return (up.has_filename() ? up : up.parent_path()).parent_path().string(); }   // beside the assets folder: on Android the CCRR folder
    static const char* choiceName(const std::string& v) { return v == "dreamcast" ? "Dreamcast" : v == "mobile" ? "Mobile" : v == "gba" ? "GBA" : "Auto"; }
    static std::string nextChoice(const std::string& v, int dir, int count = 3) { static const char* const order[4] = {"auto", "dreamcast", "mobile", "gba"}; int i = 0; while (i < count - 1 && v != order[i]) ++i; if (v != order[i]) i = 0; return order[(i + count + (dir < 0 ? -1 : 1)) % count]; }
    std::string portSettingLabel(int i) const {
        const Settings& st = settings; char b[96]; rouletteLabels.load(root);
        switch (i) {
        case PortLook: snprintf(b, sizeof b, "Look: %s%s", choiceName(st.presentation), st.presentation == "auto" ? (dcLook ? " (Dreamcast)" : " (Mobile)") : (st.presentation == "dreamcast") == dcLook ? "" : " (Missing)"); return b;
        case PortLayout: return std::string("Mobile Layout: ") + (st.mobileLayout == "phone" ? phoneArtInstalled ? "Phone" : "Phone (No Art)" : st.mobileLayout == "tablet" ? "Tablet" : phoneWanted ? "Auto (Phone)" : "Auto (Tablet)");
        case PortSound: snprintf(b, sizeof b, "Sound: %s%s", choiceName(st.soundSource), st.soundSource == "mobile" && !mobileSound ? " (Missing)" : st.soundSource == "gba" && !gbaSound ? " (No ROM)" : ""); return b;
        case Port3d: return dcLook ? std::string("3D Characters: On (Dreamcast Look)") : std::string("3D Characters: ") + (st.models3d ? "On" : "Off");
        case PortRuleSet: { const std::string rs = ruleSetName(rules()); return std::string("Rule Set: ") + (rs == "mobile" ? "Mobile" : rs == "gba" ? "GBA" : rs == "custom" ? "Custom" : "Dreamcast"); }
        case PortCpu: return "Battle CPU: " + std::string(!gbaRomInstalled() ? "DC/Mobile (No ROM)" : st.cpuStyle == "gba" ? "GBA" : "DC/Mobile");   // one Dreamcast/Mobile CPU (docs/cpu_ai.md), the GBA one
        case PortBattleCats: return std::string("Battle Cats: ") + (!gbaRomInstalled() ? "DC/Mobile (No ROM)" : st.battleCats == "gba" ? "GBA" : "DC/Mobile");
        case PortBattleField: return std::string("Battle Field: ") + (rules().battleField == "gba" ? "GBA" : st.battleField == "mobile" ? "Mobile" : "Dreamcast");
        case PortNextBoard: return std::string("Next Board: ") + (!gbaRomInstalled() ? "Next (No ROM)" : st.battleNextBoard == "random" ? "Random (GBA)" : "Next");   // the board of the next battle round
        case PortGbaRoulette: return std::string("GBA Roulette: ") + (!rouletteLabels.has(RouletteLabels::Gba) ? "No ROM" : st.gbaRoulette ? "On" : "Off");
        case PortRouletteArt: { const auto s = rouletteLabels.resolve(st.rouletteGraphics); return std::string("Roulette Art: ") + (s == RouletteLabels::Gba ? "GBA Only" : s == RouletteLabels::Hd ? "HD + GBA" : "DC + GBA"); }
        case PortPuzzleBoards: return std::string("Puzzle 100: ") + (!gbaPuzzlesInstalled() ? "DC/Mobile (No ROM)" : st.puzzleBoards == "gba" ? "GBA" : "DC/Mobile");
        case PortBattleBoards: return std::string("Battle Boards: ") + (!gbaBattleBoardsInstalled(root) ? "DC/Mobile (No ROM)" : st.battleBoards == "gba" ? "GBA" : "DC/Mobile");
        case PortChallengeBoards: return std::string("Challenge: ") + (!gbaChallengeInstalled(root) ? "DC/Mobile (No ROM)" : st.challengeBoards == "gba" ? "GBA" : "DC/Mobile");
        case PortUnlock: return std::string("Unlock All: ") + (st.unlockAll ? "On" : "Off");
        case PortVibration: return std::string("Vibration: ") + (st.vibration ? "On" : "Off") + (padHasRumble() ? "" : " (No Pad)");
        case PortControlMethod: return std::string("Control Method: ") + (st.controlMethod == "rotate" ? "Rotate A/B" : st.controlMethod == "dpad" ? "A + D-pad" : "Pro");
#ifdef __ANDROID__
        case PortFullscreen: return "Add Game Files";
#else
        case PortFullscreen: return std::string("Fullscreen: ") + (st.fullscreen ? "On" : "Off");
#endif
        case PortVsync: return std::string("VSync: ") + (st.vsync ? "On" : "Off");
        case PortFilter: return std::string("Scaling: ") + (st.filter == "nearest" ? "Nearest" : st.filter == "linear" ? "Linear" : st.filter.c_str());
        case PortLog: snprintf(b, sizeof b, "Log Detail: %d", st.logLevel); return b;
        case PortPack: { const int s = packJob.state; if (s == 1) { snprintf(b, sizeof b, "Device Pack: %d%%", packJob.progress / 10); return b; } return s == 2 ? "Device Pack: Ready" : s == 3 ? "Device Pack: Failed" : "Device Pack: Make"; }
        case PortCharEdit: return characterEditLabel();
        default: return "Remap: " + padArrowPrompt(padMap, st.controlMethod);
        }
    }
    // One plain sentence per row, shown under the settings list on both pages: what the choice changes.
    const char* portSettingHelp(int i) const {
        switch (i) {
        case PortLook: return "Screens, menus and HUDs: Dreamcast or mobile style. Auto uses Dreamcast when its art is installed.";
        case PortLayout: return !phoneArtInstalled ? "The phone layout needs the files of iOS 1.1 or 1.1.2. Add them and run setup again; until then the tablet layout is used." : "Mobile look: Phone has larger buttons for small screens. Auto goes by screen size. Applies on leaving Options.";
        case PortSound: return "Music and sound effects: Dreamcast CD tracks, the mobile files or the GBA's own. Auto prefers Dreamcast.";
        case Port3d: return "In the mobile look, draw cats, mice and boards with the Dreamcast's 3D models.";
        case PortRuleSet: return "Preset for all version rule choices: Dreamcast, Mobile or GBA (needs the GBA ROM). Editing any rule switches to Custom.";
        case PortCpu: return "Battle computer players: the Dreamcast/mobile AI, or the GBA's AI and its skill types (needs the GBA ROM).";
        case PortGbaRoulette: return "Battle roulette: add the GBA's five extra events and its odds (needs the GBA ROM).";
        case PortBattleCats: return "DC/Mobile: a cat in a rocket takes a third of the mice. GBA (needs the ROM): cats grow after 50 mice and take half.";
        case PortBattleField: return "Top speed is 4x on Dreamcast and 2x on Mobile. GBA (needs the ROM) uses whole tiles and caps mice at 64.";
        case PortNextBoard: return "Next: each round uses the following board. Random (GBA, needs the ROM): a random board each round.";
        case PortRouletteArt: return "Which pictures label the events on the battle roulette wheel.";
        case PortUnlock: return "Open every puzzle group and costume without earning them first.";
        case PortPuzzleBoards: return "Puzzle mode's main 100 boards: the DC/Mobile set or the GBA's (needs the GBA ROM).";
        case PortBattleBoards: return "Battle boards: the DC/Mobile set or the GBA's 24, six of them GBA-only (needs the GBA ROM).";
        case PortChallengeBoards: return "Stage Challenge: DC/Mobile stages, or the GBA's 25 stages with their own rules and records.";
        case PortVibration: return "Rumble the controller on mouse-rocket arrivals, departures and wins.";
        case PortControlMethod: return "Controller arrow placement: Pro (4 buttons), Rotate A/B, or hold A/B + D-pad.";
#ifdef __ANDROID__
        case PortFullscreen: return "Opens setup again, for more original files or a Device Pack. Your progress and settings are kept.";
#else
        case PortFullscreen: return "Fill the whole screen instead of a window.";
#endif
        case PortVsync: return "Wait for the display refresh, which stops tearing.";
        case PortFilter: return "Linear: a smooth picture. Nearest: sharp pixels.";
        case PortLog: return "How much goes into logs/ccr.log: 0 nothing, 1 sessions and results, 2 also every screen.";
        case PortPack: { const int s = packJob.state;
            return s == 1 ? "You can keep playing while the pack is made." : s == 2 ? "ChuChuRocket.ccrpack is in the game's data folder. Copy it to the other device and choose it on the app's first screen." : s == 3 ? "The pack could not be made. Check the free space on this device, then try again."
                : "Puts the finished game data into one file, so an Android phone or tablet needs no long setup. Saves are not included."; }
        case PortCharEdit: if (!gbaRomInstalled()) return "From the GBA game. Set up your GBA ROM to use it."; return "Draw your own character, like on the GBA. It then appears with the costumes.";
        default: return "Choose which controller buttons place the down, left, up and right arrows.";
        }
    }
    // Changes one row (dir -1 or +1; the On/Off rows toggle) and saves settings.ini. PortRemap is handled by the page, which captures controller buttons.
    void portSettingChange(int i, int dir) {
        Settings& st = settings;
        switch (i) {
        case PortLook: st.presentation = nextChoice(st.presentation, dir); ccrSetEnv("CCR_PRESENTATION", "", 1); resolvePresentation(); models3d.clear(); models3dTried = false; break;
        case PortLayout: {
            static constexpr const char* layouts[] = {"auto", "phone", "tablet"}; const int at = st.mobileLayout == "phone" ? 1 : st.mobileLayout == "tablet" ? 2 : 0;
            st.mobileLayout = layouts[(at + (dir < 0 ? 2 : 1)) % 3]; ccrSetEnv("CCR_LAYOUT", "", 1); resolveLayout(); break;
        }
        case PortSound: st.soundSource = nextChoice(st.soundSource, dir, 4); ccrSetEnv("CCR_SOUND_SOURCE", "", 1); reloadSounds(); break;
        case Port3d: if (dcLook) return; st.models3d = !st.models3d; models3d.clear(); models3dTried = false; break;
        case PortRuleSet: {
            static constexpr const char* presets[] = {"dreamcast", "mobile", "gba"};
            const std::string cur = ruleSetName(rules());
            const int idx = cur == "mobile" ? 1 : cur == "gba" ? 2 : 0, count = gbaRomInstalled() ? 3 : 2;
            const std::string next = cur == "custom" ? (dir < 0 ? presets[count - 1] : "dreamcast") : presets[(idx + (dir < 0 ? count - 1 : 1)) % count];
            const bool hasGba = gbaRouletteInstalled() && gbaPuzzlesInstalled() && gbaBattleBoardsInstalled(root) && gbaChallengeInstalled(root);
            applyRuleSet(st, next, hasGba);
            syncChallengeSet();
            battlePreviewLoaded = false; battlePreviewStages.list.clear(); battlePreviewKey = -1;
            break;
        }
        case PortCpu: if (!gbaRomInstalled()) return; st.cpuStyle = st.cpuStyle == "gba" ? "dreamcast" : "gba"; break;
        case PortBattleCats: if (!gbaRomInstalled()) return; st.battleCats = st.battleCats == "gba" ? "dreamcast" : "gba"; break;
        case PortBattleField: {
            static constexpr const char* fields[] = {"dreamcast", "mobile", "gba"};
            const std::string now = rules().battleField; const int index = now == "gba" ? 2 : now == "mobile" ? 1 : 0, count = gbaRomInstalled() ? 3 : 2;
            st.battleField = fields[(index + (dir < 0 ? count - 1 : 1)) % count];
            break;
        }
        case PortNextBoard: if (!gbaRomInstalled()) return; st.battleNextBoard = st.battleNextBoard == "random" ? "next" : "random"; break;
        case PortGbaRoulette: if (!gbaRouletteInstalled()) return; st.gbaRoulette = !st.gbaRoulette; break;
        case PortRouletteArt: {   // only the label sets that are installed
            static const char* const names[] = {"dreamcast", "hd", "gba"};
            rouletteLabels.load(root); int s = rouletteLabels.resolve(st.rouletteGraphics);
            for (int k = 0; k < 3; ++k) { s = (s + (dir < 0 ? 2 : 1)) % 3; if (rouletteLabels.has((RouletteLabels::Source)s)) break; }
            st.rouletteGraphics = names[s]; break; }
        case PortUnlock: st.unlockAll = !st.unlockAll; break;
        case PortChallengeBoards: if (!gbaChallengeInstalled(root)) return; st.challengeBoards = st.challengeBoards == "gba" ? "dreamcast" : "gba"; syncChallengeSet(); break;
        case PortPuzzleBoards: if (!gbaPuzzlesInstalled()) return; st.puzzleBoards = st.puzzleBoards == "gba" ? "dreamcast" : "gba"; break;
        case PortBattleBoards: if (!gbaBattleBoardsInstalled(root)) return; st.battleBoards = st.battleBoards == "gba" ? "dreamcast" : "gba"; battlePreviewLoaded = false; battlePreviewStages.list.clear(); battlePreviewKey = -1; break;
        case PortVibration: st.vibration = !st.vibration; break;
        case PortControlMethod: {
            static constexpr const char* methods[] = {"pro", "rotate", "dpad"};
            const int idx = st.controlMethod == "dpad" ? 2 : st.controlMethod == "rotate" ? 1 : 0;
            st.controlMethod = methods[(idx + (dir < 0 ? 2 : 1)) % 3];
            break;
        }
#ifdef __ANDROID__
        case PortFullscreen: openAndroidSetup(); return;
#else
        case PortFullscreen: st.fullscreen = !st.fullscreen; if (win) SDL_SetWindowFullscreen(win, st.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0); break;
#endif
        case PortVsync: st.vsync = !st.vsync; vsync = st.vsync; if (ren) SDL_RenderSetVSync(ren, vsync); break;
        case PortFilter: st.filter = st.filter == "linear" ? "nearest" : "linear"; break;
        case PortLog: st.logLevel = (st.logLevel + (dir < 0 ? 2 : 1)) % 3; break;
#ifndef __EMSCRIPTEN__
        case PortPack: {
            if (packJob.state == 2) {   // ready: show where it is
#ifndef __ANDROID__
                if (!headless && !testRun) {
                    std::string url = "file://"; const std::string folder = std::filesystem::path(packFolder()).generic_string(); if (folder.empty() || folder[0] != '/') url += '/';
                    for (unsigned char c : folder) { char hex[4]; if (isalnum(c) || strchr("/:-_.~", c)) url += (char)c; else { snprintf(hex, sizeof hex, "%%%02X", c); url += hex; } }
                    SDL_OpenURL(url.c_str());
                }
#endif
                return;
            }
            packJob.start(root, packFolder() + "/" + ccr::pack::kFileName); if (testRun && packJob.thread.joinable()) packJob.thread.join();   // captures show the finished row
            return;
        }
#endif
        default: return;
        }
        saveSettings(); log.write(1, ("setting changed: " + portSettingLabel(i)).c_str());
    }
    // Online play needs the board sets of every player to be the same, and knows from the game files here which rules this player can take part in.
    bool readyOnline() {
#ifdef __EMSCRIPTEN__
        return false;                                   // a browser has no UDP
#else
        Stages s; if (!loadBattleBoards(root, s, false) || s.list.size() < 24) return false; online.boards.clear(); for (auto& e : s.list) online.boards.push_back(e.st);
        online.gbaBoards.clear(); if (gbaRomInstalled() && gbaBattleBoardsInstalled(root)) { Stages g; loadBattleBoards(root, g, true); for (auto& e : g.list) online.gbaBoards.push_back(e.st); }
        online.rom = !online.gbaBoards.empty() && gbaRouletteInstalled(); return true;
#endif
    }
    MatchRules onlineRules(bool team, int stage, int points) {   // this player's own Battle settings, as BattleMode::load reads them offline
        MatchRules r; const Settings st = rules(); r.dreamcast = dcLook; r.team = team; r.stage = (uint8_t)stage; r.gbaBoards = gbaBattleBoards(); r.minutes = (uint8_t)settings.battleTime; r.speed = (uint8_t)std::clamp(settings.battleSpeed - 1, 0, 4); r.wins = (uint8_t)(points - 1);
        r.highMice = settings.battleMice != 0; r.rotateOwn = dcLook ? settings.battleArrow != 0 : 1; r.gbaCpu = st.cpuStyle == "gba"; r.gbaCats = st.battleCats == "gba"; r.field = st.battleField == "gba" ? 2 : st.battleField == "dreamcast" ? 0 : 1;
        r.gbaRoulette = settings.gbaRoulette && gbaRouletteInstalled(); r.randomNext = st.battleNextBoard == "random"; for (int p = 0; p < 4; ++p) r.handicap[p] = (uint8_t)settings.handicap[p]; r.clamp(); return r;
    }
    void saveSettings() { writeTextAtomic(saveDir + "/settings.ini", settingsText(settings)); }
    void setSoundOutput(int output) {
        if (adev) SDL_LockAudioDevice(adev);
        soundOutput = output;
        if (adev) SDL_UnlockAudioDevice(adev);
    }
    void savePadMap() { writeTextAtomic(saveDir + "/controls.ini", padMapText(padMap)); } bool headless = false, quit = false, vsync = true; FILE* audioCapture = nullptr;
    int stageSet = 0;     // puzzle stage group: 0 = the 100 main stages, 1 = the 2,500 further GBA stages
    uint32_t clr[4] = {0, 0, 0, 0}, tutDone = 0, helpVisits = 0, excellent[4] = {0, 0, 0, 0}; bool clrLoaded = false;   // VMU puzzle-cleared bits: word = stage / 25, bit = stage % 25 (VMU::isPuzzleCleared 0x37154); persisted in <assets>/progress.bin
    uint32_t challengeMask = 0; bool challengeMaskLoaded = false;
    Sheet dcPuzzleResult, dcPuzzleIntro, dcPuzzleSelect, dcPuzzleSaved;
    void loadProgress() { if (clrLoaded) return; clrLoaded = true; if (FILE* f = fopen((saveDir + "/progress.bin").c_str(), "rb")) { if (fread(clr, 4, 4, f) != 4) memset(clr, 0, sizeof clr); else { uint32_t t = 0; if (fread(&t, 4, 1, f) == 1) tutDone = t; if (fread(&t, 4, 1, f) == 1) helpVisits = t; if (fread(excellent, 4, 4, f) != 4) memset(excellent, 0, sizeof excellent); } fclose(f); }   // fifth word: VMU::isTutorialCleared (0x37008, VMU +4); older 16-byte files read as not cleared
        if (getenv("CCR_CLEAR_ALL")) for (int i = 0; i < 4; i++) clr[i] = 0x1ffffff;
        if (const char* g = getenv("CCR_CLEAR_GROUPS")) { const int m = atoi(g); for (int i = 0; i < 4; i++) clr[i] = (m >> i) & 1 ? 0x1ffffff : 0; } }   // headless: bit i clears Puzzle group i
    bool saveProgress() {
        if (testRun) return true;
        std::vector<uint8_t> data(sizeof clr + sizeof tutDone + sizeof helpVisits + sizeof excellent);
        memcpy(data.data(), clr, sizeof clr); memcpy(data.data() + sizeof clr, &tutDone, sizeof tutDone); memcpy(data.data() + sizeof clr + sizeof tutDone, &helpVisits, sizeof helpVisits);   // the sixth word is ours: visits to Help, for the GBA's Download corner
        memcpy(data.data() + data.size() - sizeof excellent, excellent, sizeof excellent);   // the last four: puzzles cleared with panels to spare (Dreamcast 0x8c22d8bc)
        return writeFileAtomic(saveDir + "/progress.bin", data);
    }
    bool isExcellent(int s) { loadProgress(); return s >= 0 && s < 100 && ((excellent[s / 25] >> (s % 25)) & 1); }   // the Dreamcast list's star (0x8c02c740)
    bool isCleared(int s) { loadProgress(); return s >= 0 && s < 100 && ((clr[s / 25] >> (s % 25)) & 1); }
    std::unordered_set<uint64_t> extraClears; bool extraClearsLoaded = false;   // cleared puzzles outside the original 100, by board (stageKey); extra_clears.bin
    bool isExtraCleared(uint64_t key) {
        if (!extraClearsLoaded) {
            extraClearsLoaded = true;
            if (FILE* f = fopen((saveDir + "/extra_clears.bin").c_str(), "rb")) { uint64_t k; while (fread(&k, sizeof k, 1, f) == 1) extraClears.insert(k); fclose(f); }
        }
        return extraClears.count(key) != 0 || getenv("CCR_CLEAR_ALL");
    }
    bool setExtraCleared(uint64_t key) {
        isExtraCleared(key);
        if (!extraClears.insert(key).second || testRun) return true;
        std::vector<uint8_t> data; for (const uint64_t k : extraClears) { const auto* b = reinterpret_cast<const uint8_t*>(&k); data.insert(data.end(), b, b + sizeof k); }
        if (writeFileAtomic(saveDir + "/extra_clears.bin", data)) return true;
        extraClears.erase(key); return false;
    }
    bool isCleared(const Stages& stages, int s) { return s >= 0 && s < (int)stages.list.size() && (stageSet == 0 && s < 100 ? isCleared(s) : isExtraCleared(stageKey(stages.list[s]))); }
    uint32_t challengeClearedMask() {
        if (!challengeMaskLoaded) { challengeMaskLoaded = true; challengeMask = 0; if (FILE* f = fopen(challengeSavePath().c_str(), "rb")) { (void)fread(&challengeMask, sizeof challengeMask, 1, f); fclose(f); } }
        return challengeMask;
    }
    bool dcCostumeUnlocked(int style) {
        if (style == 0 || settings.unlockAll) return true;
        if (style == 1) return (dreamcastChallengeMask() & 0x1ffffff) == 0x1ffffff;
        if (style == 2) { loadProgress(); return (clr[3] & 0x1ffffff) == 0x1ffffff; }
        return false;
    }
    int dcCharacterStyle() { return dcCostumeUnlocked(settings.characterStyle) ? settings.characterStyle : 0; }
    std::vector<int> dcAvailableCharacterStyles() {
        return dcCharacterChoices(dcCostumeUnlocked(1), dcCostumeUnlocked(2));
    }
    std::vector<std::string> availableDlcSkins() const {
        std::vector<std::string> out;
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(root + "/dlc", ec)) {
            if (!e.is_regular_file()) continue;
            const auto ext = e.path().extension().string();
            if (ext != ".VMS" && ext != ".vms") continue;
            std::vector<uint8_t> bytes;
            if (FILE* f = fopen(e.path().string().c_str(), "rb")) {
                fseek(f, 0, SEEK_END); const long sz = ftell(f); rewind(f);
                if (sz > 0) { bytes.resize((size_t)sz); if (fread(bytes.data(), 1, (size_t)sz, f) != (size_t)sz) bytes.clear(); }
                fclose(f);
            }
            if (!vms::listSkinTextures(bytes).empty())
                out.push_back(e.path().stem().string());
        }
        std::sort(out.begin(), out.end());
        return out;
    }
    std::string dlcSkinKey;
    std::array<std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>, 8> dlcSkinTex{
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>(nullptr, SDL_DestroyTexture),
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>(nullptr, SDL_DestroyTexture),
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>(nullptr, SDL_DestroyTexture),
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>(nullptr, SDL_DestroyTexture),
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>(nullptr, SDL_DestroyTexture),
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>(nullptr, SDL_DestroyTexture),
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>(nullptr, SDL_DestroyTexture),
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>(nullptr, SDL_DestroyTexture)
    };
    bool ensureDlcSkinTextures() {
        if (settings.dlcSkin.empty()) {
            if (!dlcSkinKey.empty()) { dlcSkinKey.clear(); for (auto& t : dlcSkinTex) t.reset(); }
            return false;
        }
        if (dlcSkinKey == settings.dlcSkin) return dlcSkinTex[0] != nullptr;
        dlcSkinKey = settings.dlcSkin;
        for (auto& t : dlcSkinTex) t.reset();
        if (!ren) return false;
        std::vector<uint8_t> bytes;
        const std::string path = root + "/dlc/" + settings.dlcSkin + ".VMS";
        if (FILE* f = fopen(path.c_str(), "rb")) {
            fseek(f, 0, SEEK_END); const long sz = ftell(f); rewind(f);
            if (sz > 0) { bytes.resize((size_t)sz); if (fread(bytes.data(), 1, (size_t)sz, f) != (size_t)sz) bytes.clear(); }
            fclose(f);
        }
        const auto infos = vms::listSkinTextures(bytes);
        if (infos.size() < 8) return false;
        std::vector<uint8_t> rgba, rot;
        for (size_t i = 0; i < 8; ++i) {
            if (!vms::decodeSkinTextureRgba(bytes, infos[i], rgba)) return false;
            const int w = infos[i].width, h = infos[i].height;
            rot.resize((size_t)w * h * 4);
            // .VMS character-pack sprites are stored rotated 90 deg CCW; rotate 90 deg CW to upright east-facing.
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                const size_t s = ((size_t)y * w + x) * 4;
                const size_t d = ((size_t)x * h + (h - 1 - y)) * 4;
                rot[d + 0] = rgba[s + 0]; rot[d + 1] = rgba[s + 1]; rot[d + 2] = rgba[s + 2]; rot[d + 3] = rgba[s + 3];
            }
            SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, h, w);
            if (!tex) return false;
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            SDL_UpdateTexture(tex, nullptr, rot.data(), h * 4);
            dlcSkinTex[i].reset(tex);
        }
        return true;
    }
    // The GBA game's drawn characters: a mouse file and a cat file each, beside the other saves. Skin "GBA_CUSTOM" is the first, "GBA_CUSTOM2".."GBA_CUSTOM4" the others.
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> gbaCharTex{nullptr, SDL_DestroyTexture}, gbaCatTex{nullptr, SDL_DestroyTexture};   // the worn character's mouse and cat; null where it has no drawing
    std::string gbaCharTexKey;
    mutable std::array<std::optional<ccr::GbaCharSlot>, ccr::GbaCharSlot::kSlots> gbaSlots; mutable std::string gbaSlotsDir; mutable bool gbaSlotsRead = false;
    static int gbaSkinCharacter(const std::string& skin) { if (skin == "GBA_CUSTOM") return 0; if (skin.size() == 11 && skin.compare(0, 10, "GBA_CUSTOM") == 0 && skin[10] >= '2' && skin[10] <= '4') return skin[10] - '1'; return -1; }
    static std::string gbaCharacterSkin(int i) { return i ? "GBA_CUSTOM" + std::to_string(i + 1) : std::string("GBA_CUSTOM"); }
    std::string gbaSlotPath(int i) const { return saveDir + "/gba_char_slot" + std::to_string(i) + ".bin"; }
    // What only the GBA game has needs the GBA ROM's files: its rules (below) and Character Edit. Characters drawn before stay on disk and among the costumes.
    mutable std::string gbaRomRoot; mutable bool gbaRomFound = false;
    bool gbaRomInstalled() const {
        if (gbaRomRoot != root) { std::error_code ec; gbaRomRoot = root; gbaRomFound = std::filesystem::exists(root + "/gba/gba_stages.bin", ec); }
        return gbaRomFound;
    }
    Settings rules() const { return gbaRomInstalled() ? settings : withoutGbaRules(settings); }   // the rule choices in force; a saved GBA choice waits for the ROM
    std::string characterEditLabel() const { return gbaRomInstalled() ? "Character Edit" : "Character Edit (No ROM)"; }
    bool enterCharacterEdit(int sound) { const bool open = gbaRomInstalled(); if (!open) playSfx(0x13); else if (sound >= 0) playSfx(sound); return open; }
    void forgetGbaSlots() { gbaSlotsRead = false; gbaCharTexKey.clear(); }
    const ccr::GbaCharSlot* gbaSlot(int i) const {   // a saved character, or null for an empty file
        if (!gbaSlotsRead || gbaSlotsDir != saveDir) {
            gbaSlotsRead = true; gbaSlotsDir = saveDir;
            for (int k = 0; k < ccr::GbaCharSlot::kSlots; ++k) {
                gbaSlots[(size_t)k].reset(); std::vector<uint8_t> bytes(ccr::GbaCharSlot::kSerializedBytes + 1);
                if (FILE* f = fopen(gbaSlotPath(k).c_str(), "rb")) { bytes.resize(fread(bytes.data(), 1, bytes.size(), f)); fclose(f); } else continue;
                ccr::GbaCharSlot read; if (ccr::GbaCharSlot::deserialize(bytes, read) && !read.isEmpty()) gbaSlots[(size_t)k] = read;
            }
        }
        return i >= 0 && i < ccr::GbaCharSlot::kSlots && gbaSlots[(size_t)i] ? &*gbaSlots[(size_t)i] : nullptr;
    }
    bool saveGbaSlot(int i, const ccr::GbaCharSlot& slot) {
        gbaSlot(i); if (!testRun && !writeFileAtomic(gbaSlotPath(i), slot.serialize())) return false;
        gbaSlots[(size_t)i] = slot; gbaCharTexKey.clear(); return true;   // the costume's picture is rebuilt from the new drawing
    }
    void deleteGbaSlot(int i) { gbaSlot(i); if (!testRun) std::remove(gbaSlotPath(i).c_str()); gbaSlots[(size_t)i].reset(); gbaCharTexKey.clear(); }
    bool ensureGbaCharTexture() {
        const int at = gbaSkinCharacter(settings.dlcSkin); const auto worn = [&] { return gbaCharTex || gbaCatTex; };
        if (at < 0) { if (worn()) { gbaCharTexKey.clear(); gbaCharTex.reset(); gbaCatTex.reset(); } return false; }
        if (gbaCharTexKey.size() == saveDir.size() + 1 && gbaCharTexKey.back() == (char)('0' + at) && gbaCharTexKey.compare(0, saveDir.size(), saveDir) == 0) return worn();
        gbaCharTex.reset(); gbaCatTex.reset(); if (!ren) return false; gbaCharTexKey = saveDir + (char)('0' + at);
        if (const ccr::GbaCharSlot* slot = gbaSlot(2 * at)) gbaCharTex.reset(buildGbaCharTexture(*slot));
        if (const ccr::GbaCharSlot* slot = gbaSlot(2 * at + 1)) gbaCatTex.reset(buildGbaCharTexture(*slot));
        return worn();
    }
    void drawSkinPortrait(const SDL_Rect& at, int pose) {   // the worn add-on costume, on the costume page of the phone layout
        if (ensureGbaCharTexture()) { const int k = ccr::GbaCharSlot::kSize; const SDL_Rect src{pose / 3 % ccr::GbaCharSlot::kFrames * k, 0, k, k}; SDL_RenderCopy(ren, gbaCharTex ? gbaCharTex.get() : gbaCatTex.get(), &src, &at); }
        else if (ensureDlcSkinTextures()) SDL_RenderCopy(ren, dlcSkinTex[(size_t)pose % dlcSkinTex.size()].get(), nullptr, &at);
    }
    std::string costumeSkinName(const std::string& skin) const { const int at = gbaSkinCharacter(skin); if (at < 0) return "DLC: " + skin; for (int k = 0; k < 2; ++k) if (const ccr::GbaCharSlot* slot = gbaSlot(2 * at + k); slot && slot->name.find_first_not_of(' ') != std::string::npos) return slot->name; return "Character " + std::to_string(at + 1); }
    std::vector<std::string> costumeSkins() const {
        auto skins = availableDlcSkins();
        for (int i = 0; i < ccr::GbaCharSlot::kCharacters; ++i) if (gbaSlot(2 * i) || gbaSlot(2 * i + 1)) skins.push_back(gbaCharacterSkin(i));
        return skins;
    }
    SDL_Texture* buildGbaCharTexture(const ccr::GbaCharSlot& slot) {
        if (!ren) return nullptr;
        constexpr int w = ccr::GbaCharSlot::kSize * ccr::GbaCharSlot::kFrames;
        constexpr int h = ccr::GbaCharSlot::kSize;
        uint32_t px[w * h]{};
        for (int f = 0; f < ccr::GbaCharSlot::kFrames; ++f) {
            for (int y = 0; y < h; ++y) for (int x = 0; x < ccr::GbaCharSlot::kSize; ++x) {
                const uint8_t idx = slot.pixel(f, x, y);
                if (!idx) continue;
                const uint16_t c = slot.palette[idx];
                const uint32_t r = (uint32_t)((c & 31) * 255 / 31), g = (uint32_t)(((c >> 5) & 31) * 255 / 31), b = (uint32_t)(((c >> 10) & 31) * 255 / 31);
                px[y * w + f * ccr::GbaCharSlot::kSize + x] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
        SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
        if (tex) { SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(tex, SDL_ScaleModeNearest); SDL_UpdateTexture(tex, nullptr, px, w * 4); }
        return tex;
    }
    int maxStage() { if (settings.unlockAll) return 3; loadProgress(); for (int i = 0; i < 3; i++) if ((clr[i] & 0x1ffffff) != 0x1ffffff) return i; return 3; }   // VMU::getPuzzleMaxStage 0x372b4
    bool testRun = false;   // headless captures and tests: progress changes stay in memory, so a test never writes save data into the asset cache it runs from
    bool setCleared(int s, bool spare = false) {   // spare: panels were left over (0x8c02c7ac); a later clear without any keeps the mark
        loadProgress(); if (s < 0 || s >= 100) return false;
        uint32_t& group = clr[s / 25];
        const uint32_t previous = group, star = excellent[s / 25];
        group |= 1u << (s % 25); if (spare) excellent[s / 25] |= 1u << (s % 25);
        if (saveProgress()) return true;
        group = previous; excellent[s / 25] = star;
        return false;
    }
    bool isTutorialCleared() { loadProgress(); return tutDone != 0 || settings.unlockAll || getenv("CCR_CLEAR_ALL"); }   // The gate on Puzzle / Challenge / Battle (MenuScreen::handleInput 0xf584); Options > unlock-all bypasses it
    bool setTutorialCleared() {   // VMU::setTutorialCleared 0x3701c
        loadProgress(); tutDone = 1;
        return saveProgress(); }
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> gbaPictureTex[3]{{nullptr, SDL_DestroyTexture}, {nullptr, SDL_DestroyTexture}, {nullptr, SDL_DestroyTexture}}; std::string gbaPictureRoot;
    SDL_Texture* gbaPicture(int which) {   // the GBA game's pencil (0) and pointing hand (1) for Character Edit and the special Mouse Mania's "Special!" bubble (2) (gba/*.bin: 16 x 16 RGBA, the bubble 64 x 32), enlarged four times so that scaling keeps their pixels square; null without a GBA ROM
        if (gbaPictureRoot != root) for (int k = 0; k < 3; ++k) {
            static const char* const files[3] = {"/gba/pencil.bin", "/gba/hand.bin", "/gba/special.bin"}; const int w = k == 2 ? 64 : 16, h = k == 2 ? 32 : 16; constexpr int up = 4;
            gbaPictureRoot = root; auto& tex = gbaPictureTex[k]; tex.reset(); std::string px; if (!readFile(root + files[k], px) || px.size() != (size_t)(w * h * 4)) continue;
            std::vector<uint8_t> big((size_t)(w * up * h * up * 4)); for (int y = 0; y < h * up; ++y) for (int x = 0; x < w * up; ++x) std::memcpy(&big[(size_t)(y * w * up + x) * 4], &px[(size_t)(y / up * w + x / up) * 4], 4);
            tex.reset(SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w * up, h * up)); if (!tex) continue;
            SDL_UpdateTexture(tex.get(), nullptr, big.data(), w * up * 4); SDL_SetTextureBlendMode(tex.get(), SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(tex.get(), SDL_ScaleModeLinear);
        }
        return gbaPictureTex[which].get();
    }
    // The GBA's Download corner: six ready-made characters (gba/characters.bin). Its pretend home page, in Help, counts each visit (0x08018F90: byte 0x030035BC from 4, up to 10) and opens the corner at 8 (0x0801A3EC), the fourth visit.
    static constexpr uint32_t kDownloadVisits = 4, kMostVisits = 6;
    bool downloadCornerOpen() { loadProgress(); return helpVisits >= kDownloadVisits || settings.unlockAll || getenv("CCR_CLEAR_ALL"); }
    int helpDownload = 0; SDL_FPoint helpPointer{120, 80};   // the character picked on the home page, and where its pointer was
    void countHelpVisit() { loadProgress(); if (helpVisits < kMostVisits) { ++helpVisits; if (!saveProgress()) --helpVisits; } }
    std::vector<ccr::GbaCharSlot> gbaCharacters; std::string gbaCharactersRoot;
    const std::vector<ccr::GbaCharSlot>& downloadCharacters() {   // Sonic Team Original 1 mice, 1 cats, 2 mice ... or none without a GBA ROM
        if (gbaCharactersRoot == root) return gbaCharacters;
        gbaCharactersRoot = root; gbaCharacters.clear(); std::string all; if (!readFile(root + "/gba/characters.bin", all) || all.size() != 6 * ccr::GbaCharSlot::kSerializedBytes) return gbaCharacters;
        for (size_t at = 0; at < all.size(); at += ccr::GbaCharSlot::kSerializedBytes) { ccr::GbaCharSlot one; if (ccr::GbaCharSlot::deserialize({all.begin() + (ptrdiff_t)at, all.begin() + (ptrdiff_t)(at + ccr::GbaCharSlot::kSerializedBytes)}, one)) gbaCharacters.push_back(one); }
        return gbaCharacters;
    }
    struct BattleReturn { bool set = false, team = false; int stage = 0, points = 3; bool human[4] = {true, false, false, false}; int type[4] = {0, 0, 0, 0}; } battleReturn;   // the Dreamcast battle setup a match was started from
    int nextStage = -1;   // stage chosen on the stage-select screen (consumed when the puzzle starts)
    Sheet atlas, cat, mouse, gold, digits, crowns, timefont, font;
    BattlePreviewAtlas battlePreviewAtlas;
    RouletteDraw rouletteDraw;
    mutable RouletteLabels rouletteLabels;
    std::string rouletteKey, drumKey, drumShown; RouletteLabels::Faces drumNames{}; LabelImage drumBase; std::map<int, LabelImage> drumFaces; int drumSource = 0; bool drumJapanese = false; std::vector<uint8_t> dcDrum; SDL_Point dcDrumSize{0, 0}; int drumWidth = 0, drumWarm = 0;
    static constexpr int kDrumScale = 4;                 // room for the sharper HD and GBA labels
    static SDL_Rect drumFaceRect(int face) { const auto& f = RouletteLabels::kDcFace[face]; const int k = kDrumScale, l = std::max(0, (f.x - 1) * k), t = std::max(0, (f.y - 1) * k); return {l, t, std::min(256 * k, (f.x + f.w + 1) * k) - l, std::min(256 * k, (f.y + f.h + 1) * k) - t}; }
    const LabelImage& drumFace(int face, int name) {    // one face of the drum with a label that is not its own, painted once
        LabelImage& o = drumFaces[face * 16 + name]; if (o.ok()) return o;
        const SDL_Rect r = drumFaceRect(face); const auto& f = RouletteLabels::kDcFace[face]; const int k = kDrumScale; o = LabelImage{r.w, r.h, {}}; o.rgba.reserve((size_t)r.w * r.h * 4);
        for (int y = r.y; y < r.y + r.h; ++y) { const uint8_t* row = &drumBase.rgba[((size_t)y * drumBase.w + r.x) * 4]; o.rgba.insert(o.rgba.end(), row, row + (size_t)r.w * 4); }
        if (const LabelImage* label = rouletteLabels.image((RouletteLabels::Source)drumSource, drumJapanese, name)) RouletteLabels::paint(o.rgba, r.w, r.h, RouletteLabels::turn(*label), {f.x * k - r.x, f.y * k - r.y, f.w * k, f.h * k}, k);
        return o;
    }
    void paintDrumAhead() {                             // GBA roulette: one of the 32 faces a roll may need, each frame, so that no roll has to wait for them
        if (drumShown.empty() || drumBase.w != 256 * kDrumScale || drumFaces.size() >= 32) return; for (int i = 0; i < 32; ++i) if (!drumFaces.count(i / 4 * 16 + 8 + i % 4)) { drumFace(i / 4, 8 + i % 4); return; }
    }
    void fitLabelsAhead() {                             // the Mobile drum: one label each frame at the size of its face, for the same reason
        rouletteLabels.load(root); const char* forced = getenv("CCR_ROULETTE_GRAPHICS"); const auto source = rouletteLabels.resolve(forced ? forced : settings.rouletteGraphics); const bool japanese = lang == 5;
        for (int n = 0; n < RouletteLabels::NameCount; ++n) if (n >= 8 || japanese || source != RouletteLabels::Hd) if (const LabelImage* label = rouletteLabels.image(source, japanese, n)) if (rouletteDraw.fitAhead(label)) return;
    }
    // Puts the labels of the Roulette Graphics option on the drum that is about to be drawn. A drum whose eight labels are its own is left as it came.
    void prepareRoulette(bool dcModel, int outcome, bool gbaRoulette, int spin) {
        rouletteLabels.load(root);
        const char* forced = getenv("CCR_ROULETTE_GRAPHICS");
        const auto source = rouletteLabels.resolve(forced ? forced : settings.rouletteGraphics);
        const bool japanese = lang == 5;
        const auto names = RouletteLabels::faces(outcome, gbaRoulette, spin);
        std::string key = std::string(dcModel ? "d" : "m") + char('0' + source) + (japanese ? "j" : "e"); for (int n : names) key += char('a' + n);
        const Model3D* drum = dcModel ? models3d.find("roulette") : nullptr;
        const int texture = drum && !drum->tris.empty() && drum->tris[0].mat < drum->matTex.size() ? (int)drum->matTex[drum->tris[0].mat] : -1;
        if (dcModel && (texture < 0 || texture >= (int)models3d.cpuPixels.size())) return;
        if (key == rouletteKey && (!dcModel || models3d.cpuSize[texture].x == drumWidth)) return;   // the width differs after the model pack was loaded again
        rouletteKey = key;
        std::array<const LabelImage*, 8> art{}; bool own = true;
        const auto native = dcModel ? RouletteLabels::Dreamcast : RouletteLabels::Hd;
        for (int i = 0; i < 8; ++i) {
            art[i] = rouletteLabels.image(source, japanese, names[i]);
            if (names[i] == i && !japanese && source == native) art[i] = nullptr;   // the drum already carries this label
            own = own && !art[i];
        }
        if (!dcModel) { rouletteDraw.setFaces(root + "/ret_all/loc_en/img_99", art); return; }
        if (dcDrum.empty()) { dcDrum = models3d.cpuPixels[texture]; dcDrumSize = models3d.cpuSize[texture]; }
        if (own || dcDrumSize.x != 256 || dcDrumSize.y != 256) { models3d.setCpuTexture(texture, dcDrumSize.x, dcDrumSize.y, dcDrum); drumWidth = dcDrumSize.x; drumShown.clear(); return; }
        constexpr int k = kDrumScale;
        const auto put = [&](LabelImage& on, int i, const LabelImage* label) { const auto& r = RouletteLabels::kDcFace[i]; if (label) RouletteLabels::paint(on.rgba, on.w, on.h, RouletteLabels::turn(*label), {r.x * k, r.y * k, r.w * k, r.h * k}, k); };
        const std::string usual = key.substr(0, 3); if (drumKey != usual) { drumKey = usual; drumFaces.clear(); drumSource = source; drumJapanese = japanese; drumBase = resampleLabel({256, 256, dcDrum}, 256 * k, 256 * k); for (int i = 0; i < 8; ++i) if (japanese || source != native) put(drumBase, i, rouletteLabels.image(source, japanese, i)); }   // the drum with its eight usual labels is kept: a roll paints at most two others
        if (drumShown == usual && models3d.cpuSize[texture].x == drumBase.w && drumWidth == drumBase.w) {   // the drum of an earlier roll: only the faces that differ (all of it took 40 ms on a phone, at every roll)
            for (int i = 0; i < 8; ++i) if (names[i] != drumNames[i]) {
                const SDL_Rect r = drumFaceRect(i); auto& to = models3d.cpuPixels[texture]; const LabelImage* face = names[i] == i ? nullptr : &drumFace(i, names[i]);
                for (int y = 0; y < r.h; ++y) std::copy_n(face ? &face->rgba[(size_t)y * r.w * 4] : &drumBase.rgba[((size_t)(r.y + y) * drumBase.w + r.x) * 4], r.w * 4, &to[((size_t)(r.y + y) * drumBase.w + r.x) * 4]);
                models3d.cpuTextureChanged(texture, r);
            }
            drumNames = names; return;
        }
        LabelImage big = drumBase; for (int i = 0; i < 8; ++i) if (names[i] != i) put(big, i, art[i]);
        models3d.setCpuTexture(texture, big.w, big.h, std::move(big.rgba)); drumWidth = big.w; drumShown = usual; drumNames = names;
    }
    bool gbaPuzzlesInstalled() const { Stages s; return loadStageSet(root, 0, s, true) && s.list.size() >= 100; }
    bool gbaPuzzleMain() const { return settings.puzzleBoards == "gba" && gbaPuzzlesInstalled(); }
    bool gbaBattleBoards() const { return settings.battleBoards == "gba"; }
    // The GBA Challenge set keeps its own records (challenge_gba.bin); costumes and the Dreamcast Records page read challenge.bin only.
    void syncChallengeSet() { gChallengeGba = settings.challengeBoards == "gba" && gbaChallengeInstalled(root); challengeMaskLoaded = false; }
    std::string challengeSavePath() const { return saveDir + (gChallengeGba ? "/challenge_gba.bin" : "/challenge.bin"); }
    uint32_t dreamcastChallengeMask() { if (!gChallengeGba) return challengeClearedMask(); uint32_t m = 0; if (FILE* f = fopen((saveDir + "/challenge.bin").c_str(), "rb")) { if (fread(&m, 4, 1, f) != 1) m = 0; fclose(f); } return m; }
    bool gbaRouletteInstalled() { rouletteLabels.load(root); return rouletteLabels.has(RouletteLabels::Gba); }
    unsigned rocketsInDark = 0;     // Night Time: bit per player whose rocket is in the dark, so its crown on the board is left out
    bool hideCharacters = false;    // GBA Blindfold the Winner: mice and cats are not drawn, their 50 and ? marks are
    Stages battlePreviewStages;
    bool battlePreviewLoaded = false;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> battlePreviewTexture{nullptr, SDL_DestroyTexture};
    void releaseTextures() {   // before the renderer goes: whatever App would otherwise free after it
        for (auto& t : dlcSkinTex) t.reset();
        for (auto& t : gbaPictureTex) t.reset();
        gbaCharTex.reset(); gbaCatTex.reset(); battlePreviewTexture.reset(); rouletteDraw.reset(); models3d.clear();
    }
    int battlePreviewKey = -1;

    bool loadBattlePreview() {
        if (!battlePreviewLoaded) {
            battlePreviewLoaded = true;
            loadBattleBoards(root, battlePreviewStages, gbaBattleBoards());
            std::error_code error;
            for (const auto& entry : std::filesystem::directory_iterator(root + "/ios", error))
                if (battlePreviewAtlas.load(entry.path() / "ccrpad")) break;
        }
        return !battlePreviewStages.list.empty() && battlePreviewAtlas.ready();
    }

    std::vector<uint16_t> battlePreviewPixels(int stage, bool team) {
        loadBattlePreview();
        if (stage < 0 || stage >= static_cast<int>(battlePreviewStages.list.size())) return {};
        return battlePreviewAtlas.compose(battlePreviewStages.list[stage].st, stage, team);
    }

    void drawBattlePreview(int stage, bool team, const SDL_Rect& dst) {
        int key = stage * 2 + team;
        if (battlePreviewKey != key) {
            battlePreviewKey = key;
            battlePreviewTexture.reset();
            const auto pixels = battlePreviewPixels(stage, team);
            if (pixels.empty()) return;
            SDL_RendererInfo info{}; const bool native = SDL_GetRendererInfo(ren, &info) == 0 && std::count(info.texture_formats, info.texture_formats + info.num_texture_formats, (Uint32)SDL_PIXELFORMAT_RGBA4444);
            std::vector<uint32_t> wide;   // GPUs do not take this format, and SDL's own conversion took 20 ms on a phone
            if (!native) { wide.reserve(pixels.size()); for (const uint32_t p : pixels) wide.push_back(((p >> 12) | (p & 0xf00) | (p & 0xf0) << 12 | (p & 0xf) << 24) * 17u); }
            const void* const data = native ? static_cast<const void*>(pixels.data()) : wide.data();
            battlePreviewTexture.reset(SDL_CreateTexture(ren, native ? SDL_PIXELFORMAT_RGBA4444 : SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC,
                                                         BattlePreviewAtlas::width, BattlePreviewAtlas::height));
            if (!battlePreviewTexture) return;
            if (SDL_UpdateTexture(battlePreviewTexture.get(), nullptr, data,
                                  BattlePreviewAtlas::width * static_cast<int>(native ? sizeof(uint16_t) : sizeof(uint32_t))) != 0) {
                battlePreviewTexture.reset();
                return;
            }
            SDL_SetTextureBlendMode(battlePreviewTexture.get(), SDL_BLENDMODE_BLEND);
        }
        if (battlePreviewTexture) SDL_RenderCopy(ren, battlePreviewTexture.get(), nullptr, &dst);
    }
    Sheet arw, cur, rk[4], hdTime, hdHud65, hdHud68, hdPhud, hdStageNum, hdFrame78, hdFrame73, hdButton, hdFont, hdFont1, hdPause, ssBg, ssBubble, ssCells, ssTab, ssPanel, ssArrows, ssHdr, hdBub9, hdBubTail, mnBg, mnBars, mnMasc, mnDeco, opBg, opHdr, langJa, opSnd, opSld, hlHdr, hlTab, hlFrm, hlDia, plPanels, plLabels, plBottom, plTiles; std::vector<std::string>* bubbleLog = nullptr; SDL_Texture* ssPrev = nullptr; int ssPrevKey = -1; std::vector<uint8_t> hdFontW, hdFontW1; std::map<int, std::string> hdText; std::map<int, int> hdTextMap; bool gameArtOk = false;   // original in-play art: arrows (r0645, frame = owner), cursors (r0732: frames 0..3 = players, 4 = square bracket), closed rocket sphere = frame 0 of r0651/r0663/r0675/r0687
    Sheet catV[3], mouseV[3], goldV[3]; bool walkOk = false;   // walk cycles per view (0 side, 1 back, 2 front): cat r0420/r0429/r0438 (20 frames), mouse r0491/r0495/r0499 and gold mouse r0472/r0476/r0480 (11 frames)
    Sheet tbg, tprompt, trocket, tlogo, mbg, mbtn, mdeco, dlogo, dpress; bool dlogoOk = false, dpressOk = false;
    Sheet dcBattleFx, dcNet, dcEditor, dcCharEdit, dcEditorFiles, dcBiosAnsiThin, dcEditorKeyboard, dcStaffRoll, dcHelpPages, dcOptions, dcHelp, dcBattleSetup, dcStartup, dcVmuSelect, dcSelectClock, dcBiosAnsi, dcModeSelect, dcChallengeSelect, dcChallengeIntro, dcChallengeFailure, dcChallengeResult, dcArrows, dcPuzzleStart, dcPuzzleCancel, dcPuzzlePanel, dcPuzzleStage, dcPuzzleDigits, dcPuzzlePlate, dcPuzzleLabels, dcPause, dcPauseBoxes, dcBattleResult, dcPauseTeam, dcPauseMarks, dcCursorBracket, dcCursors, dcCursorTrail, dcBattleHud, dcBattleCount, dcBattleRound, dcBiosWide, dcBiosSjis, dcGamevoice;
    Sheet pbg, pprompt, procket, pdeco, pbtn, pmbg; bool padOk = false; bool titleOk = false, menuOk = false;   // iPad HD layout: the highest-resolution mobile art (tools/export_tilemaps.py, tools/export_pad_ui.py)
    Sheet phonePuzzleHud, phonePauseButton, phonePauseTitle, phonePausePanel;
    std::map<int, std::string> strs;   // localized UI strings (Android resources, tools/export_strings.py), text as single-byte codes of the glyph sheet
    const std::string& str(int id) { static const std::string none; auto it = strs.find(id); return it == strs.end() ? none : it->second; }
    std::map<int, std::vector<uint16_t>> phoneJa;
    std::vector<uint8_t> phoneJaWidths;
    void loadPhoneJa() {
        std::ifstream widths(root + "/ret_all/phone_img/font1_widths.bin", std::ios::binary);
        phoneJaWidths.assign(std::istreambuf_iterator<char>(widths), std::istreambuf_iterator<char>());
        std::ifstream table(root + "/strings/ja_glyphs.tsv");
        std::string line;
        while (std::getline(table, line)) {
            if (line.size() < 9 || line[4] != '\t' || line.size() % 5 != 4) continue;
            std::vector<uint16_t> codes;
            for (size_t i = 5; i < line.size(); i += 5) {
                char* end;
                auto code = std::strtoul(line.c_str() + i, &end, 16);
                if (end != line.c_str() + i + 4 || (*end && *end != ',') ||
                    (code != 10 && (code < 32 || code - 32 >= phoneJaWidths.size()))) {
                    codes.clear();
                    break;
                }
                codes.push_back((uint16_t)code);
            }
            if (!codes.empty()) phoneJa[atoi(line.c_str())] = std::move(codes);
        }
    }
    void loadStrings() {
        const char* lg = getenv("CCR_LANG"); std::string lang = lg ? lg : "en";
        if (lang == "ja") {
            loadPhoneJa();
            if (!phoneJa.empty() && !phoneImg(1)) phoneJa.clear();
            lang = "en"; // Latin-only screens and incomplete phone packs
        }
        FILE* f = fopen((root + "/strings/" + lang + ".tsv").c_str(), "rb"); if (!f) return;
        std::string all; char buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) all.append(buf, n); fclose(f);
        size_t pos = 0; while (pos < all.size()) { size_t e = all.find(0x0a, pos); if (e == std::string::npos) e = all.size(); std::string line = all.substr(pos, e - pos); pos = e + 1; size_t t = line.find(0x09); if (t == std::string::npos) continue;
            std::string txt = line.substr(t + 1), out; for (size_t i = 0; i < txt.size(); i++) { unsigned char c = (unsigned char)txt[i];
                if (c == 0x5c && i + 1 < txt.size() && txt[i + 1] == 'n') { out += (char)0x0a; i++; }
                else if (c < 0x80) out += (char)c; else if ((c & 0xe0) == 0xc0 && i + 1 < txt.size()) { unsigned cp = ((c & 0x1f) << 6) | ((unsigned char)txt[i + 1] & 0x3f); i++; out += cp < 256 ? (char)cp : '?'; } else { while (i + 1 < txt.size() && ((unsigned char)txt[i + 1] & 0xc0) == 0x80) i++; out += '?'; } }
            strs[atoi(line.substr(0, t).c_str())] = out; }
    }   // Android title screen art (tools/export_android_ui.py)
    // Audio: one callback-driven mixer (looped music stream + one-shot SFX voices), device format 44.1 kHz stereo s16.
    SDL_AudioDeviceID adev = 0; // Music: the 15 songs of the original (song n = mobile file Mnn = Dreamcast CD track n+4). Loaded on demand; loops from the end of the disc's 2 s lead-in over the length of the mobile file (the disc stores four repetitions of some songs).
    struct Song { std::vector<int16_t> pcm; size_t loopStart = 0, loopEnd = 0; bool loop = true, tried = false; }; static constexpr int kGbaSong = 15, kGbaFast = kGbaSong + 8;   // songs 0..14 are CD tracks 4..18; from 15 on, the ROM's own list (its number 8 is empty: here the battle tune at the speed of the last 20 seconds)
    Song songs[kGbaSong + gbasound::kSongCount]; std::vector<int16_t> gbaClips[gbasound::kSongCount]; int curTrack = -1; MusicPlayback music;
    std::vector<std::vector<int16_t>> sfx; struct Voice { const std::vector<int16_t>* d; size_t pos; int slot = -1; uint64_t generation = 0; }; std::vector<Voice> voices;
    std::array<uint64_t, 8> sfxSlotGeneration{}; int nextSfxSlot = 0, nextRouletteSlot = 0; uint32_t lastCue7Time = 0; bool hasCue7Time = false;
    int soundOutput = 1; // Dreamcast General Settings: 0 Monaural, 1 Stereo.
    std::array<std::vector<int16_t>, 8> rouletteVoice, rouletteVoiceJapanese;
    std::vector<std::vector<int16_t>> sfxJapanese;

    // HD 1.0 frame table (int16 w at record offset 16): draw size of each frame on the original iPad
    void loadFit(const std::string& path, Sheet& s) {
        FILE* f = fopen(path.c_str(), "rb"); if (!f) return; uint32_t n = 0; if (fread(&n, 4, 1, f) != 1) { fclose(f); return; }
        std::vector<uint8_t> b(36 * n); size_t got = fread(b.data(), 1, b.size(), f); fclose(f); if (got != b.size()) return;
        s.fit.assign(s.fr.size(), 1.0f);
        for (uint32_t i = 0; i < n && i < s.fr.size(); i++) { int16_t w; memcpy(&w, &b[36 * i + 16], 2); if (s.fr[i].w > 0) s.fit[i] = (float)w / (float)s.fr[i].w; }
    }
    static constexpr int kDcAssetsVersion = 26;   // tools/extract_all.py writes dc_assets_version.txt; 25 adds dc_battle_fx (words, fireworks and explosion over a rocket); 24 adds the disc's network pictures (dc_net); 23 adds the GBA puzzle titles, their Japanese characters and the mobile extra puzzles; 22 corrects the Puzzle Edit file background tile; 21 adds the slot list legend and window pieces (dc_editor_files frames 2-10); 20 adds the comment keyboard's labels, legend and phrase balloon (dc_editor_keyboard frames 1-7); 19 adds the Battle phrase balloons (dc_gamevoice); 18 adds the Challenge launch bodies (launch_team_a/b) to models.bin; 17 adds the raw Puzzle stage-intro sheet; 16 stores the other Puzzle HUD sheets raw too; 15 stores the Puzzle plate/labels raw (sampled with exact UVs); 14 adds the Dreamcast post-Title VMU picker
    bool dcAssetsStale = false;
    // Dreamcast-look sheets; a language's folder dc_loc_<xx> (tools/extract_all.py exports one per disc language folder) replaces the English set.
    std::string dcRoot;   // the main ret_all: BIOS font sheets and per-language stage titles are only there
    std::vector<uint16_t> dcSjisCodes; std::vector<std::string> dcTitles;   // dc_bios_sjis frame codes; this language's Puzzle titles (dreamcast_titles_<xx>.bin)
    void loadDcTitles() {   // assets/dreamcast_titles_<xx>.bin (tools/extract_all.py): the Puzzle hint text in this language; English when the file is missing
        dcTitles.clear();
        for (const char* code : {langDir(lang), "en"}) if (FILE* f = fopen((root + "/dreamcast_titles_" + code + ".bin").c_str(), "rb")) {
            char rec[32]; while (fread(rec, 1, 32, f) == 32) dcTitles.emplace_back(rec, strnlen(rec, 32)); fclose(f); if (dcTitles.size() != 100) dcTitles.clear(); else break; }
    }
    bool dcTitleGlyphsAvailable(const std::string& text) const {
        for (size_t i = 0; i < text.size(); ++i) {
            const unsigned char c = text[i];
            if ((c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xef)) {
                if (i + 1 >= text.size() || !dcBiosSjis.tex || dcSjisCodes.empty()) return false;
                const uint16_t code = (uint16_t)(c << 8 | (unsigned char)text[++i]);
                const auto it = std::lower_bound(dcSjisCodes.begin(), dcSjisCodes.end(), code);
                if (it == dcSjisCodes.end() || *it != code || (size_t)(it - dcSjisCodes.begin()) >= dcBiosSjis.fr.size()) return false;
            } else if (c < 0x20 || c >= 0x80) return false;
        }
        return true;
    }
    std::string dcTitleForUi(const std::string& localized, const std::string& asciiFallback) const {
        return dcTitleGlyphsAvailable(localized) ? localized : asciiFallback;
    }
    bool dcJapanese = false;   // the Dreamcast sheets come from the disc's Japanese folder
    void loadDcSheets(const std::string& dir) {
        if (dcRoot.empty()) dcRoot = dir;
        dcJapanese = dir.find("dc_loc_ja") != std::string::npos;
        loadDcTitles();
        freeSheet(dcModeSelect); loadSheet(dir + "dc_mode_select", dcModeSelect);
        freeSheet(dcChallengeSelect); loadSheet(dir + "dc_challenge_select", dcChallengeSelect);
        freeSheet(dcStartup); loadSheet(dir + "dc_startup", dcStartup);
        freeSheet(dcVmuSelect); loadSheet(dir + "dc_vmu_select", dcVmuSelect);
        freeSheet(dcBattleSetup); loadSheet(dir + "dc_battle_setup", dcBattleSetup);
        freeSheet(dcHelp); loadSheet(dir + "dc_help", dcHelp);
        freeSheet(dcHelpPages); loadSheet(dir + "dc_help_pages", dcHelpPages);
        freeSheet(dcStaffRoll); loadSheet(dir + "dc_staffroll", dcStaffRoll);
        freeSheet(dcEditor); loadSheet(dir + "dc_editor", dcEditor); freeSheet(dcCharEdit); loadSheet(dir + "dc_char_edit", dcCharEdit);
        freeSheet(dcEditorFiles); loadSheet(dir + "dc_editor_files", dcEditorFiles); freeSheet(dcBiosAnsiThin); loadSheet(dir + "dc_bios_ansi_thin", dcBiosAnsiThin);   // BIOS only; absent without one
        freeSheet(dcEditorKeyboard); loadSheet(dir + "dc_editor_keyboard", dcEditorKeyboard);
        freeSheet(dcNet); loadSheet(dir + "dc_net", dcNet);
        freeSheet(dcOptions); loadSheet(dir + "dc_options", dcOptions);
        freeSheet(dcSelectClock); loadSheet(dcRoot + "dc_select_clock", dcSelectClock);
        freeSheet(dcBiosAnsi); loadSheet(dcRoot + "dc_bios_ansi", dcBiosAnsi);
        freeSheet(dcBiosWide); loadSheet(dcRoot + "dc_bios_wide", dcBiosWide);   // full-width Shift-JIS glyphs (tools/export_dc_bios_font.py WIDE)
        freeSheet(dcBiosSjis); loadSheet(dcRoot + "dc_bios_sjis", dcBiosSjis); dcSjisCodes.clear();
        if (FILE* f = fopen((dcRoot + "dc_bios_sjis.codes.bin").c_str(), "rb")) { uint16_t n = 0; if (fread(&n, 2, 1, f) == 1) { dcSjisCodes.resize(n); if (fread(dcSjisCodes.data(), 2, n, f) != n) dcSjisCodes.clear(); } fclose(f); }
        freeSheet(dcChallengeIntro); loadSheet(dir + "dc_challenge_intro", dcChallengeIntro);
        freeSheet(dcChallengeFailure); loadSheet(dir + "dc_challenge_failure", dcChallengeFailure);
        freeSheet(dcChallengeResult); loadSheet(dir + "dc_challenge_result", dcChallengeResult);
        freeSheet(dcArrows); loadSheet(dir + "dc_arrows", dcArrows);
        freeSheet(dcPuzzleStart); loadSheet(dir + "dc_puzzle_start", dcPuzzleStart);
        freeSheet(dcPuzzleCancel); loadSheet(dir + "dc_puzzle_cancel", dcPuzzleCancel);
        freeSheet(dcPuzzlePanel); loadSheet(dir + "dc_puzzle_panel", dcPuzzlePanel);
        freeSheet(dcPuzzleStage); loadSheet(dir + "dc_puzzle_stage", dcPuzzleStage);
        freeSheet(dcPuzzleDigits); loadSheet(dir + "dc_puzzle_digits", dcPuzzleDigits);
        freeSheet(dcPuzzleResult); loadSheet(dir + "dc_puzzle_result", dcPuzzleResult);
        freeSheet(dcPuzzleIntro); loadSheet(dir + "dc_puzzle_intro", dcPuzzleIntro);
        freeSheet(dcPuzzleSaved); loadSheet(dir + "dc_puzzle_saved", dcPuzzleSaved);
        freeSheet(dcPuzzleSelect); loadSheet(dir + "dc_puzzle_select", dcPuzzleSelect);
        freeSheet(dcPuzzlePlate); loadSheet(dir + "dc_puzzle_plate", dcPuzzlePlate);
        freeSheet(dcPuzzleLabels); loadSheet(dir + "dc_puzzle_labels", dcPuzzleLabels);
        freeSheet(dcPause); loadSheet(dir + "dc_pause", dcPause);
        freeSheet(dcBattleCount); loadSheet(dir + "dc_battle_count", dcBattleCount);
        freeSheet(dcBattleRound); loadSheet(dir + "dc_battle_round", dcBattleRound);
        freeSheet(dcGamevoice); loadSheet(dir + "dc_gamevoice", dcGamevoice);
        freeSheet(dcPauseBoxes); loadSheet(dir + "dc_pause_boxes", dcPauseBoxes);
        freeSheet(dcBattleResult); loadSheet(dir + "dc_battle_result", dcBattleResult);
        freeSheet(dcBattleFx); loadSheet(dir + "dc_battle_fx", dcBattleFx);
        freeSheet(dcPauseTeam); loadSheet(dir + "dc_pause_team", dcPauseTeam);
        freeSheet(dcPauseMarks); loadSheet(dir + "dc_pause_marks", dcPauseMarks);
        freeSheet(dcCursorBracket); loadSheet(dir + "dc_cursor_bracket", dcCursorBracket);
        freeSheet(dcCursors); loadSheet(dir + "dc_cursors", dcCursors);
        freeSheet(dcCursorTrail); loadSheet(dir + "dc_cursor_trail", dcCursorTrail);
        freeSheet(dcBattleHud); loadSheet(dir + "dc_battle_hud", dcBattleHud);
    }
    // A sheet as read from its files, before it has textures. Reading touches no renderer, so it can run on another thread (warmImages).
    struct SheetData { std::string name; Sheet sheet; std::vector<uint8_t> px, inner; SDL_Point innerSize{0, 0}; };
    // Mobile frames carry a one-pixel transparent border. Drawn 1:1 it does nothing, but when the 1024x768 screen is scaled to the display the sampler blends it into every
    // tile edge (thin lines across tiled backgrounds, speech bubbles, name frames and the arrow tray). `inner` holds copies with their edge texels repeated one pixel outward:
    // `in` = each frame without its border (rtex draws just that), `whole` = each frame without those of its four edge lines that are empty, for draws of the whole frame;
    // `empty` = how many lines `whole` leaves out on the left and at the top.
    static void readInnerFrames(SheetData& data) {
        Sheet& s = data.sheet; const std::vector<uint8_t>& px = data.px;
        const int atlasW = 2048; int cx = 0, cy = 0, rowH = 0; std::vector<SDL_Rect> src, cells; std::vector<SDL_Point> lead;
        for (const SDL_Rect& r : s.fr) {
            if (r.w < 0 || r.h < 0 || r.w > atlasW || r.x < 0 || r.y < 0 || r.x + r.w > s.w || r.y + r.h > s.h) return;
            if (r.w <= 2 || r.h <= 2) { src.push_back({r.x, r.y, 0, 0}); src.push_back(r); lead.push_back({0, 0}); continue; }   // unused 1 x 1 slots (image 0x68): no inner part, and no reason to leave the other frames unrepaired
            auto blank = [&](int x, int y, int w, int h) { for (int j = y; j < y + h; ++j) for (int i = x; i < x + w; ++i) if (px[((size_t)j * s.w + i) * 4 + 3]) return 0; return 1; };
            const int left = blank(r.x, r.y, 1, r.h), top = blank(r.x, r.y, r.w, 1), right = blank(r.x + r.w - 1, r.y, 1, r.h), bottom = blank(r.x, r.y + r.h - 1, r.w, 1);
            src.push_back({r.x + 1, r.y + 1, r.w - 2, r.h - 2}); src.push_back({r.x + left, r.y + top, r.w - left - right, r.h - top - bottom}); lead.push_back({left, top});
        }
        for (const SDL_Rect& r : src) {
            if (r.w + 2 > atlasW) return;
            if (cx + r.w + 2 > atlasW) { cx = 0; cy += rowH; rowH = 0; }
            cells.push_back({cx + 1, cy + 1, r.w, r.h}); cx += r.w + 2; rowH = std::max(rowH, r.h + 2);
        }
        const int atlasH = cy + rowH; if (cells.empty() || atlasH > 4096) return;
        std::vector<uint8_t> out((size_t)atlasW * atlasH * 4, 0);
        for (size_t i = 0; i < cells.size(); ++i) if (src[i].w > 0 && src[i].h > 0) for (int y = -1; y <= src[i].h; ++y) for (int x = -1; x <= src[i].w; ++x)
            memcpy(&out[((size_t)(cells[i].y + y) * atlasW + cells[i].x + x) * 4], &px[((size_t)(src[i].y + std::clamp(y, 0, src[i].h - 1)) * s.w + src[i].x + std::clamp(x, 0, src[i].w - 1)) * 4], 4);
        data.inner.swap(out); data.innerSize = {atlasW, atlasH};
        for (size_t i = 0; i < cells.size(); i += 2) { s.in.push_back(cells[i]); s.whole.push_back(cells[i + 1]); }
        s.empty.swap(lead);
    }
    void copyInnerRect(Sheet& s, const SDL_Rect& from, const SDL_Rect& dst, SDL_RendererFlip flip) {
        Uint8 r, g, bl, al; SDL_BlendMode mode; SDL_GetTextureColorMod(s.tex, &r, &g, &bl); SDL_GetTextureAlphaMod(s.tex, &al); SDL_GetTextureBlendMode(s.tex, &mode);
        SDL_SetTextureColorMod(s.inner, r, g, bl); SDL_SetTextureAlphaMod(s.inner, al); SDL_SetTextureBlendMode(s.inner, mode);
        SDL_RenderCopyEx(ren, s.inner, &from, &dst, 0.0, nullptr, flip);
    }
    // Draws the frame without its border into dst; false when there is no such copy or the size is not 1:1 (the caller then draws the plain way).
    bool copyInner(Sheet& s, int frame, const SDL_Rect& dst) {
        if (!s.inner || frame < 0 || frame >= (int)s.in.size() || dst.w != s.in[frame].w || dst.h != s.in[frame].h) return false;
        copyInnerRect(s, s.in[frame], dst, SDL_FLIP_NONE); return true;
    }
    // The same for a draw of the whole frame, border included, into dst.
    bool copyWhole(Sheet& s, int frame, const SDL_Rect& dst, SDL_RendererFlip flip = SDL_FLIP_NONE) {
        if (!s.inner || frame < 0 || frame >= (int)s.whole.size() || dst.w != s.fr[frame].w || dst.h != s.fr[frame].h) return false;
        const SDL_Rect& w = s.whole[frame]; const SDL_Point& e = s.empty[frame]; if (w.w <= 0 || w.h <= 0) return true;
        const int left = flip & SDL_FLIP_HORIZONTAL ? dst.w - w.w - e.x : e.x, top = flip & SDL_FLIP_VERTICAL ? dst.h - w.h - e.y : e.y;
        copyInnerRect(s, w, {dst.x + left, dst.y + top, w.w, w.h}, flip); return true;
    }
    bool loadSheet(const std::string& base, Sheet& s, bool anchorRect = false) {
        SheetData data; const bool ok = readSheet(base, data, anchorRect); s = std::move(data.sheet);
        if (ok) makeTextures(data, s);
        return ok;
    }
    void makeTextures(const SheetData& data, Sheet& s) {
        if (!data.inner.empty()) {
            s.inner = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, data.innerSize.x, data.innerSize.y);
            if (s.inner) SDL_UpdateTexture(s.inner, nullptr, data.inner.data(), data.innerSize.x * 4);
        }
        s.tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, s.w, s.h);
        SDL_UpdateTexture(s.tex, nullptr, data.px.data(), s.w * 4); SDL_SetTextureBlendMode(s.tex, SDL_BLENDMODE_BLEND);
        if (drawlog::on) { drawlog::name(s.tex, data.name, s.fr); drawlog::name(s.inner, data.name, s.whole); }
    }
    // The same at any scale, for pieces that must join (phone layout: 2x art): the frame without its empty edge lines, its edges on whole output pixels so neighbours share them. (ax, ay) = the frame's anchor.
    void blitJoined(Sheet& s, int frame, float ax, float ay, float scale) {
        if (frame < 0 || frame >= (int)s.fr.size()) return;
        const bool trimmed = s.inner && frame < (int)s.whole.size();   // sheets loaded by their anchor rectangle have no border to leave out
        const SDL_Rect& w = trimmed ? s.whole[frame] : s.fr[frame]; const SDL_Point e = trimmed ? s.empty[frame] : SDL_Point{0, 0}, &of = s.off[frame]; if (w.w <= 0 || w.h <= 0) return;
        float sx = 1, sy = 1; SDL_RenderGetScale(ren, &sx, &sy); auto snap = [](float v, float k) { return std::round(v * k); };
        const float l = ax + (of.x + e.x) * scale, t = ay + (of.y + e.y) * scale;
        const float x0 = snap(l, sx), y0 = snap(t, sy), x1 = snap(l + w.w * scale, sx), y1 = snap(t + w.h * scale, sy);
        const SDL_FRect d{(x0 + 0.01f) / sx, (y0 + 0.01f) / sy, (x1 - x0 + 0.01f) / sx, (y1 - y0 + 0.01f) / sy};   // the software renderer truncates: stay just above the pixel
        if (!trimmed) { SDL_RenderCopyF(ren, s.tex, &w, &d); return; }
        Uint8 r, g, bl, al; SDL_BlendMode mode; SDL_GetTextureColorMod(s.tex, &r, &g, &bl); SDL_GetTextureAlphaMod(s.tex, &al); SDL_GetTextureBlendMode(s.tex, &mode);
        SDL_SetTextureColorMod(s.inner, r, g, bl); SDL_SetTextureAlphaMod(s.inner, al); SDL_SetTextureBlendMode(s.inner, mode);
        SDL_RenderCopyF(ren, s.inner, &w, &d);
    }
    // The pieces of dc_pause: the board (its two textures are neighbours in the sheet; the transparent bottom row is left out, it would tint the HUD underneath), the RESUME and QUIT boxes in orange and
    // blue with their end caps, the balloon's tip, the two words and the player plate.
    enum DcPausePiece { DpBoard, DpBoxA, DpCapA, DpBoxB, DpCapB, DpTip, DpResume, DpQuit, DpPlate };
    static constexpr SDL_Rect kDcPausePieces[] = {{0, 0, 384, 255}, {0, 256, 128, 64}, {384, 128, 32, 64}, {128, 256, 128, 64}, {416, 128, 32, 64}, {384, 0, 64, 128}, {256, 256, 128, 32}, {384, 256, 128, 32}, {0, 320, 256, 64}};
    static bool readSheet(const std::string& base, SheetData& data, bool anchorRect) {
        data.name = base;   // anchorRect: HD 1.0 BHLib_SetTextureAnchor (0xb194) - the float UVs are ignored; each frame samples its integer pixel rect inset one texel per side and its quad shrinks by 2 (image 0x73's floats assume a 198-wide sheet and would open a seam between nine-slice tiles)
        FILE* f = fopen((base + ".tex.bin").c_str(), "rb"); if (!f) return false;
        uint32_t wh[2]; if (fread(wh, 4, 2, f) != 2) { fclose(f); return false; }
        Sheet& s = data.sheet; std::vector<uint8_t>& px = data.px; s.w = (int)wh[0]; s.h = (int)wh[1]; px.resize((size_t)s.w * s.h * 4);
        if (fread(px.data(), 1, px.size(), f) != px.size()) { fclose(f); return false; }
        fclose(f);
        f = fopen((base + ".frames.bin").c_str(), "rb"); if (!f) return false;
        uint32_t n; if (fread(&n, 4, 1, f) != 1) { fclose(f); return false; }
        std::vector<float> fl(n * 9); if (fread(fl.data(), 4, fl.size(), f) != fl.size()) { fclose(f); return false; } fclose(f);
        for (uint32_t i = 0; i < n; i++) { const float* e = &fl[i * 9];
            if (anchorRect) { int16_t r[4]; memcpy(r, &e[7], 8); s.fr.push_back({r[0] + 1, r[2] + 1, std::max(0, r[1] - r[0] - 2), std::max(0, r[3] - r[2] - 2)}); }
            else s.fr.push_back({(int)std::lround(e[0] * s.w), (int)std::lround(e[1] * s.h), (int)std::lround((e[2] - e[0]) * s.w), (int)std::lround((e[3] - e[1]) * s.h)});
            int16_t v[10]; memcpy(v, &e[4], 20);
            if (!anchorRect && base.find("/hd_") != std::string::npos && v[7] - v[6] == v[0] && v[9] - v[8] == v[1]) {   // HD sheets hold the exact pixel rectangle too; the original uses it, and the rounded float UVs miss it by a pixel on some tiles
                const SDL_Rect exact{v[6], v[8], v[0], v[1]}; SDL_Rect& r = s.fr.back();
                if (exact.w > 0 && exact.h > 0 && std::abs(exact.x - r.x) <= 2 && std::abs(exact.y - r.y) <= 2 && std::abs(exact.w - r.w) <= 2 && std::abs(exact.h - r.h) <= 2) r = exact;
            }
            s.off.push_back({v[4], v[5]}); s.box.push_back({v[2], v[3]}); s.sz.push_back(anchorRect && v[0] ? SDL_Point{v[0] - 2, v[1] - 2} : SDL_Point{v[0], v[1]}); }   // anchorRect: the size shorts as the game holds them (-2)
        if (!anchorRect && base.find("/dc_") == std::string::npos) readInnerFrames(data);
        // Atlas bleed: frames sit edge to edge in the sheet, and when the 640x480 screen is scaled to the window the sampler reads the texel row/column just outside a
        // frame, which belongs to its neighbour (a white one-pixel line along the cursor frame, under the Mode Select labels, ... - user report 2026-12-01; nearest
        // filtering shows it too). Dreamcast sheets with several frames are therefore re-packed with every frame in its own cell and its edge texels repeated one
        // pixel outward, the same clamp the original gets from one texture per sprite. Frame rectangles keep their size, so drawing and 640x480 output are unchanged.
        // The Dreamcast pause sheets are stored as one frame each; their pieces are listed here so that they get the same treatment (lines beside the RESUME tip and the player plate at 1920x1200, 2026-12-24).
        {
            const std::string name = base.substr(base.find_last_of('/') + 1);
            if (name == "dc_pause") s.fr.assign(std::begin(kDcPausePieces), std::end(kDcPausePieces));
            else if (name == "dc_pause_boxes") { s.fr.clear(); for (int p = 0; p < 4; ++p) s.fr.push_back({160 * p, 0, 160, 128}); }
            else if (name == "dc_pause_team") s.fr = {{0, 0, 320, 128}, {320, 0, 320, 128}};
            else if (name == "dc_pause_marks") { s.fr.clear(); for (int x = 0; x + 64 <= s.w; x += 64) s.fr.push_back({x, 0, 64, 64}); }
        }
        if (s.fr.size() > 1 && !getenv("CCR_NO_ATLAS_PAD") && !(getenv("CCR_ATLAS_SKIP") && base.find(getenv("CCR_ATLAS_SKIP")) != std::string::npos)) {
            const int atlasW = 2048; int cx = 0, cy = 0, rowH = 0, atlasH = 0; std::vector<SDL_Point> cells;
            for (const SDL_Rect& r : s.fr) {
                if (r.w < 0 || r.h < 0 || r.w + 2 > atlasW) { cells.clear(); break; }   // an empty frame (an unused slot) draws nothing and only keeps its place
                if (cx + r.w + 2 > atlasW) { cx = 0; cy += rowH; rowH = 0; }
                cells.push_back({cx, cy}); cx += r.w + 2; rowH = std::max(rowH, r.h + 2); atlasH = cy + rowH;
            }
            if (cells.size() == s.fr.size() && atlasH > 0 && atlasH <= 4096) {
                std::vector<uint8_t> out((size_t)atlasW * atlasH * 4, 0);
                for (size_t i = 0; i < s.fr.size(); ++i) {
                    const SDL_Rect r = s.fr[i];
                    if (r.w > 0 && r.h > 0) for (int y = -1; y <= r.h; ++y) for (int x = -1; x <= r.w; ++x) {
                        const int sx = std::clamp(r.x + std::clamp(x, 0, r.w - 1), 0, s.w - 1), sy = std::clamp(r.y + std::clamp(y, 0, r.h - 1), 0, s.h - 1);
                        memcpy(&out[((size_t)(cells[i].y + 1 + y) * atlasW + (cells[i].x + 1 + x)) * 4], &px[((size_t)sy * s.w + sx) * 4], 4);
                    }
                    s.fr[i] = {cells[i].x + 1, cells[i].y + 1, r.w, r.h};
                }
                px.swap(out); s.w = atlasW; s.h = atlasH;
            }
        }
        return true;
    }
    bool init() {
        headless = getenv("CCR_SHOT") || getenv("CCR_HEADLESS") || getenv("CCR_BENCH");
        bool gpu = getenv("CCR_GPU") != nullptr;   // CCR_GPU=1 with CCR_BENCH: accelerated renderer on a HIDDEN window (nothing is shown, no audio)
        if (headless) { if (!gpu) ccrSetEnv("SDL_VIDEODRIVER", "dummy", 1); ccrSetEnv("SDL_AUDIODRIVER", "dummy", 1); if (!gpu) SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software"); }   // never take the user's screen/audio
#ifdef __ANDROID__
        SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
        SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0"); SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");   // names have a keyboard in the game: the phone's own stays closed, one that is plugged in types
#endif
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) { printf("SDL: %s\n", SDL_GetError()); return false; }
        int winW = GW, winH = GH; if (const char* sz = getenv("CCR_SIZE")) { int a = 0, b = 0; if (sscanf(sz, "%dx%d", &a, &b) == 2 && a > 0 && b > 0) { winW = a; winH = b; } }
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, getenv("CCR_FILTER") ? getenv("CCR_FILTER") : "linear");
        Uint32 wf = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (getenv("CCR_FULLSCREEN") ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) | (headless ? SDL_WINDOW_HIDDEN : 0);
#ifdef __ANDROID__
        if (!headless) wf |= SDL_WINDOW_FULLSCREEN;
#endif
#ifdef __EMSCRIPTEN__
        wf = 0;   // browser: fixed canvas of the logical size; the page's CSS scales it (a resizable SDL window would take its size from the CSS box)
#endif
        if (GlRaster::wanted() && (!headless || gpu)) SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        win = SDL_CreateWindow("ChuChu Rocket! Re-Nyastered", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, winW, winH, wf);
        vsync = !(getenv("CCR_VSYNC") && atoi(getenv("CCR_VSYNC")) == 0);
        ren = SDL_CreateRenderer(win, -1, headless ? (gpu ? SDL_RENDERER_ACCELERATED : SDL_RENDERER_SOFTWARE) : (SDL_RENDERER_ACCELERATED | (vsync ? SDL_RENDERER_PRESENTVSYNC : 0)));
        SDL_RenderSetLogicalSize(ren, W, H);
        std::string ret = root + "/ret_all/";
        gameArtOk = loadSheet(ret + "r0645", arw) && loadSheet(ret + "r0732", cur) && loadSheet(ret + "r0651", rk[0]) && loadSheet(ret + "r0663", rk[1]) && loadSheet(ret + "r0675", rk[2]) && loadSheet(ret + "r0687", rk[3]); if (gameArtOk) { loadFit(ret + "hd_arrows.frames.bin", arw); loadFit(ret + "hd_cursors.frames.bin", cur); loadSheet(ret + "hd_time", hdTime); loadSheet(ret + "hd_bhud65", hdHud65); loadSheet(ret + "hd_bhud68", hdHud68); loadSheet(ret + "hd_stagenum", hdStageNum); loadSheet(ret + "hd_frame78", hdFrame78); loadSheet(ret + "img/hd_115", hdFrame73); loadSheet(ret + "img/hd_158", hdButton); loadSheet(ret + "hd_font0", hdFont); loadSheet(ret + "hd_font1", hdFont1); loadSheet(ret + "hd_ss_bg", ssBg); loadSheet(ret + "hd_ss_bubble", ssBubble); loadSheet(ret + "hd_ss_cells", ssCells); loadSheet(ret + "hd_ss_tab", ssTab); loadSheet(ret + "hd_ss_panel", ssPanel); loadSheet(ret + "hd_ss_arrows", ssArrows); loadSheet(ret + "hd_bub9", hdBub9); loadSheet(ret + "hd_mn_bg", mnBg); loadSheet(ret + "hd_mn_bars", mnBars); loadSheet(ret + "hd_mn_masc", mnMasc); loadSheet(ret + "hd_op_bg", opBg); loadSheet(ret + "hd_lang_ja", langJa); loadSheet(ret + "hd_op_snd", opSnd); loadSheet(ret + "hd_hlp_hdr", hlHdr); loadSheet(ret + "hd_hlp_tab", hlTab); loadSheet(ret + "hd_hlp_frm", hlFrm); loadSheet(ret + "hd_hlp_dia", hlDia); loadSheet(ret + "img/hd_35", plPanels); loadSheet(ret + "img/hd_36", plLabels); loadSheet(ret + "img/hd_12", plBottom); loadSheet(ret + "img/hd_28", plTiles); loadSheet(ret + "hd_op_sld", opSld); loadSheet(ret + "hd_bubtail", hdBubTail); loadHdText(ret); loadLocale(ret); }
        loadFit(ret + "hd_crowns.frames.bin", crowns);
        const bool mobileSheets = loadSheet(ret + "r0930", atlas) && loadSheet(ret + "r0447", cat) && loadSheet(ret + "r0503", mouse) && loadSheet(ret + "r0484", gold) && loadSheet(ret + "r0729", digits) &&
              loadSheet(ret + "r0726", crowns) && loadSheet(ret + "r0749", timefont) && loadSheet(ret + "r0023", font);
        mobileArt = mobileSheets;
        if (!mobileSheets) {   // a Dreamcast-only install: the 3D model pack (cats, mice, rockets, floor, walls) carries the field and labels use the built-in bitmap font
            FILE* mp = fopen((root + "/dreamcast/models.bin").c_str(), "rb");
            if (!mp) { printf("missing sprite sheets in %s (tools/export_sprites.py <ccrret> <dir> all) and no Dreamcast model pack\n", ret.c_str()); return false; }
            fclose(mp); mobileSheetsMissing = true; printf("mobile sprite sheets not found: using the Dreamcast model pack and the built-in font\n");
        }
        titleOk = loadSheet(ret + "a0090", tbg) && loadSheet(ret + "a0097", tprompt) &&
                  loadSheet(ret + "a0100", trocket) && loadSheet(ret + "a0042", tlogo);
        menuOk = loadSheet(ret + "a0134", mbg) && loadSheet(ret + "a0113", mbtn) && loadSheet(ret + "a0110", mdeco);
        dlogoOk = loadSheet(ret + "dlogo", dlogo);
        dpressOk = loadSheet(ret + "dpress", dpress);
        loadDcSheets(ret); if (!gameArtOk) loadLocale(ret); else if (dcLangAvailable(lang)) loadDcSheets(retDir + "dc_loc_" + langDir(lang) + "/");   // a Dreamcast-only install has no mobile pack, so its language comes from here
        resolvePresentation();
        if (dcPuzzleStart.tex || dcHelp.tex) {   // Dreamcast art present: warn when it predates the current atlas layout (the picture and the click areas would not match)
            int have = 0; if (FILE* vf = fopen((ret + "dc_assets_version.txt").c_str(), "rb")) { if (fscanf(vf, "%d", &have) != 1) have = 0; fclose(vf); }
            if (have < kDcAssetsVersion) {
                dcAssetsStale = true;
                printf("Dreamcast art in %s is out of date (version %d, need %d): rerun setup (ccr --prepare or Easy Setup)\n", ret.c_str(), have, kDcAssetsVersion);
#if !defined(__ANDROID__)   // the app itself offers setup again (CcrActivity.offerSetup)
                if (!headless) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Game art out of date", "The extracted Dreamcast art and sounds predate this version, so some screens (the rocket launch, panels, click areas) will look or behave wrong and the Dreamcast sound effects will be missing." "\n\n" "Run Easy Setup again in RecompLauncher (or ccr --prepare) to refresh it.", win);
#endif
            }
        }
        padOk = (dlogoOk || imgSheet(7)) && loadSheet(ret + "bg0877", pbg) &&
                loadSheet(ret + "pprompt", pprompt) && loadSheet(ret + "procket", procket) &&
                loadSheet(ret + "pdeco", pdeco) && loadSheet(ret + "pbtn", pbtn) && loadSheet(ret + "bg0879", pmbg);
        titleOk = titleOk || padOk;
        loadStrings();
        const char* phoneLocale = getenv("CCR_LANG");
        const std::string phoneArt = ret + "phone_" + (phoneLocale ? phoneLocale : "en") + "/";
        loadSheet(phoneArt + "puzzle_hud", phonePuzzleHud);
        loadSheet(phoneArt + "pause_button", phonePauseButton);
        loadSheet(phoneArt + "pause_title", phonePauseTitle);
        loadSheet(ret + "phone_pause_panel", phonePausePanel);
        { static const char* cv[3] = {"r0420", "r0429", "r0438"}, *mv[3] = {"r0491", "r0495", "r0499"}, *gv[3] = {"r0472", "r0476", "r0480"}; walkOk = true;
          for (int k = 0; k < 3; k++) { walkOk = loadSheet(ret + cv[k], catV[k]) && loadSheet(ret + mv[k], mouseV[k]) && loadSheet(ret + gv[k], goldV[k]) && walkOk;
            loadFit(ret + "hd_cat" + std::to_string(k) + ".frames.bin", catV[k]); loadFit(ret + "hd_mouse" + std::to_string(k) + ".frames.bin", mouseV[k]); loadFit(ret + "hd_gold" + std::to_string(k) + ".frames.bin", goldV[k]); } }
        if (atlas.fr.size() >= 35 && atlas.fr[8].w == 37) {
            // Phone boards use 37px tiles, including the edge pixels the field builder crops.
            atlas.fit.assign(atlas.fr.size(), (CELL + 2.0f) / 37.0f);
            if (arw.fit.empty()) arw.fit.assign(arw.fr.size(), 66.0f / 37.0f);
            for (auto& rocket : rk) rocket.fit.assign(rocket.fr.size(), 1.8f);
            for (auto* views : {catV, mouseV, goldV})
                for (int view = 0; view < 3; ++view)
                    if (views[view].fit.empty()) views[view].fit.assign(views[view].fr.size(), 1.8f);
        }
        loadFontMetrics();
        soundOutput = settings.soundOutput;
        loadAudio();
        return true;
    }
    static void audioCb(void* ud, Uint8* stream, int len) {
        App* a = (App*)ud; int16_t* out = (int16_t*)stream; int n = len / 4; std::fill(out, out + n * 2, (int16_t)0);
        if (a->music.active && a->curTrack >= 0 && !a->songs[a->curTrack].pcm.empty()) {
            const Song& sg = a->songs[a->curTrack];
            a->music.render(sg.pcm.data(), out, static_cast<size_t>(n), a->musicVol);   // AppData::playSong: volume = +0x54 / 255
            if (!a->music.active) a->curTrack = -1;
        }
        for (auto& v : a->voices) {
            if (v.slot >= 0 && v.generation != a->sfxSlotGeneration[v.slot]) continue;
            const size_t frames = std::min(static_cast<size_t>(n), (v.d->size() - v.pos) / 2);
            ccr::mixSoundVoice(out, v.d->data() + v.pos, frames, a->sfxVol, a->soundOutput == 0);   // playSFX: +0x58 / 255 (the per-sound base volume of the original is not applied)
            v.pos += frames * 2;
        }
        if (a->audioCapture) { fwrite(out, 4, n, a->audioCapture); fflush(a->audioCapture); }   // CCR_AUDIO_CAPTURE: headless record of the mix
        a->voices.erase(std::remove_if(a->voices.begin(), a->voices.end(), [a](const Voice& v) { return (v.slot >= 0 && v.generation != a->sfxSlotGeneration[v.slot]) || v.pos >= v.d->size(); }), a->voices.end());
    }
    static void toStereo44k(const short* pcm, int frames, int ch, int rate, std::vector<int16_t>& out) {
        double step = (double)rate / 44100.0; int outFrames = (int)(frames / step); out.resize((size_t)outFrames * 2);
        for (int i = 0; i < outFrames; i++) { int si = std::min(frames - 1, (int)(i * step)); out[2 * i] = pcm[si * ch]; out[2 * i + 1] = pcm[si * ch + (ch > 1 ? 1 : 0)]; }
    }
    void loadAudio() {
        loadSoundFiles();
        openAudioDevice();
    }
    // Options "Sound" row: drop every decoded song and cue, then load them again from the newly chosen source (music restarts on the next screen request).
    void reloadSounds() {
        finishSongLoad(); pendingSong = -1;
        if (adev) SDL_LockAudioDevice(adev);
        voices.clear(); music.stop(); curTrack = -1;
        for (Song& sg : songs) sg = Song{};
        sfx.clear(); sfxJapanese.clear(); for (auto& v : rouletteVoice) v.clear(); for (auto& v : rouletteVoiceJapanese) v.clear();
        loadSoundFiles();
        if (adev) SDL_UnlockAudioDevice(adev);
    }
    void loadSoundFiles() {
        namespace fs = std::filesystem;
        std::string sfxDir; std::error_code ec;
        for (auto& e : fs::directory_iterator(root + "/ios", ec)) if (fs::exists(e.path() / "audio_sfx" / "000.ogg")) sfxDir = (e.path() / "audio_sfx").string();
        if (sfxDir.empty())
            for (auto& e : fs::directory_iterator(root + "/android", ec))
                if (fs::exists(e.path() / "audio_sfx" / "000.ogg")) { sfxDir = (e.path() / "audio_sfx").string(); break; }
        sfx.resize(128);   // Dreamcast CHU2_SE cue ids 0..127; ids 117..124 dispatch mobile roulette voices
        sfxJapanese.resize(128);
        gbaBank.load(root + "/gba/sound.bin"); gbaSound = !gbaBank.data.empty() && requestedChoice("CCR_SOUND_SOURCE", settings.soundSource) == "gba";
        for (auto& clip : gbaClips) clip.clear();
        if (gbaSound) for (int i = 0; i < gbasound::kSongCount; ++i) if (gbaBank.tracks(i) && !gbasound::isTune(i)) gbaClips[i] = std::move(gbasound::render(gbaBank, i, kGbaGain).pcm);
        mobileSound = !sfxDir.empty() && requestedChoice("CCR_SOUND_SOURCE", settings.soundSource) == "mobile";
        for (int i = 0; i < static_cast<int>(sfx.size()); ++i) {   // the Dreamcast cue is preferred; mobile clips only fill cues the renderer does not support
            if (mobileSound && i < 29) continue;   // sound_source = mobile: the mobile clips 000..028 carry these cue ids
            char cue[512]; snprintf(cue, sizeof cue, "%s/dreamcast/sfx/cue%03d.wav", root.c_str(), i);
            SDL_AudioSpec spec; Uint8* buf; Uint32 len;
            if (!SDL_LoadWAV(cue, &spec, &buf, &len)) continue;
            if (spec.format == AUDIO_S16LSB && spec.channels == 2 && spec.freq == 44100) sfx[i].assign((int16_t*)buf, (int16_t*)(buf + len));
            SDL_FreeWAV(buf);
        }
        for (int i = 0; i < static_cast<int>(sfxJapanese.size()); ++i) {
            char cue[512]; snprintf(cue, sizeof cue, "%s/dreamcast/sfx/ja/cue%03d.wav", root.c_str(), i);
            SDL_AudioSpec spec; Uint8* buf; Uint32 len;
            if (!SDL_LoadWAV(cue, &spec, &buf, &len)) continue;
            if (spec.format == AUDIO_S16LSB && spec.channels == 2 && spec.freq == 44100) sfxJapanese[i].assign((int16_t*)buf, (int16_t*)(buf + len));
            SDL_FreeWAV(buf);
        }
        if (!sfxDir.empty()) {
            const auto loadClip = [&](int id, const char* prefix, std::vector<int16_t>& clip) {
                char name[16];
                snprintf(name, sizeof name, "%s%03d.ogg", prefix, id);
                int ch, rate;
                short* pcm;
                const int frames = stb_vorbis_decode_filename((sfxDir + "/" + name).c_str(), &ch, &rate, &pcm);
                if (frames > 0) { toStereo44k(pcm, frames, ch, rate, clip); free(pcm); }
            };
            for (int i = 0; i < 29; ++i) if (sfx[i].empty()) loadClip(i, "", sfx[i]);
            // Dispatcher cues 117..124 select the correspondingly numbered localized AudioItem file.
            for (int i = 0; i < static_cast<int>(rouletteVoice.size()); ++i) {
                loadClip(117 + i, "", rouletteVoice[i]);
                loadClip(117 + i, "J", rouletteVoiceJapanese[i]);
            }
        }
    }
    void openAudioDevice() {
        if (headless && !getenv("CCR_AUDIO_TEST")) return;   // CCR_AUDIO_TEST=1: open the (dummy) audio device in headless runs to exercise the music code
        SDL_AudioSpec want{}; want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = audioCb; want.userdata = this; SDL_AudioSpec have;
        if (headless && getenv("CCR_AUDIO_CAPTURE")) audioCapture = fopen(getenv("CCR_AUDIO_CAPTURE"), "wb");
        adev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0); if (adev) SDL_PauseAudioDevice(adev, 0);
        if (headless && adev && getenv("CCR_PLAY_SONG")) {   // headless self-test: play one song through the real mixer for CCR_SONG_SECONDS (default 10), then exit
            playSong(atoi(getenv("CCR_PLAY_SONG"))); const int ms = (getenv("CCR_SONG_SECONDS") ? atoi(getenv("CCR_SONG_SECONDS")) : 10) * 1000;
            SDL_Delay(ms); if (audioCapture) fclose(audioCapture); exit(0);
        }
        if (headless && adev && getenv("CCR_PLAY_SFX")) {   // headless self-test: play these cue ids through the real mixer (dummy device), wait until they finish, exit
            for (const char* p = getenv("CCR_PLAY_SFX"); *p;) { char* end; long id = strtol(p, &end, 10); if (end == p) break; playSfx((int)id); p = *end ? end + 1 : end; }
            for (int waited = 0; waited < 60000; waited += 20) { SDL_LockAudioDevice(adev); const bool idle = voices.empty(); SDL_UnlockAudioDevice(adev); if (idle) break; SDL_Delay(20); }
            SDL_Delay(100); if (audioCapture) fclose(audioCapture); exit(0);
        }
    }
    void queueSfxClip(const std::vector<int16_t>* clip, int firstSlot = 0, int slotCount = 5) {
        if (!adev || !clip || clip->empty() || slotCount <= 0 || firstSlot < 0 || firstSlot + slotCount > (int)sfxSlotGeneration.size()) return;
        SDL_LockAudioDevice(adev);
        int& nextSlot = firstSlot == 0 ? nextSfxSlot : nextRouletteSlot;
        const int slot = firstSlot + nextSlot;
        nextSlot = (nextSlot + 1) % slotCount;
        const uint64_t generation = ++sfxSlotGeneration[slot];
        voices.push_back({clip, 0, slot, generation});
        SDL_UnlockAudioDevice(adev);
    }
    void playSfx(int id) {
        { static const bool logSfx = getenv("CCR_SFX_LOG") != nullptr; if (logSfx) fprintf(stderr, "sfx cue %d at globalTime %u\n", id, (unsigned)globalTime); }   // CCR_SFX_LOG: request log for timing comparisons against Flycast captures
        if (id == 7) {   // 1ST_READ FUN_8c01203a @ 8c01203a: every request refreshes the global-frame reference, even when suppressed
            const uint32_t previous = lastCue7Time;
            lastCue7Time = globalTime;
            const bool suppress = hasCue7Time && (uint32_t)(globalTime - previous) < 3;
            hasCue7Time = true;
            if (suppress) return;
        }
        if (gbaSound) if (const int own = gbaCue(id); own >= 0) { playGba(own); return; }
        const std::vector<int16_t>* clip = id >= 0 && id < static_cast<int>(sfx.size()) ? &sfx[id] : nullptr;
        if (lang == 5 && id >= 0 && id < static_cast<int>(sfxJapanese.size()) && !sfxJapanese[id].empty()) clip = &sfxJapanese[id];
        if (headless && id == 7 && clip && getenv("CCR_CAT_AUDIO_TRACE"))
            printf("cat rocket clip 007.ogg %zu samples\n", clip->size());
        if (headless && id == 27 && clip && getenv("CCR_CAT_AUDIO_TRACE"))
            printf("cat cue clip 027.ogg %zu samples\n", clip->size());
        queueSfxClip(clip);
    }
    void playRouletteVoice(int id) {
        if (id < 117 || id > 124) return;
        if (gbaSound) { playGba(gbaCue(id)); return; }
        const int i = id - 117;
        const std::vector<int16_t>* clip = lang == 5 ? &rouletteVoiceJapanese[i] : &rouletteVoice[i];
        if (clip->empty() && lang == 5 && id < (int)sfxJapanese.size() && !sfxJapanese[id].empty())
            clip = &sfxJapanese[id];
        if (clip->empty() && id < (int)sfx.size()) clip = &sfx[id];
        if (headless && getenv("CCR_ROULETTE_AUDIO_TRACE"))
            printf("roulette clip %s%03d.ogg %zu samples\n", lang == 5 ? "J" : "", id, clip->size());
        queueSfxClip(clip, 5, 3);   // the original roulette dispatcher owns slots 5..7, separate from the five ordinary SFX slots
    }
    void playBattleSfx(int id) {
        if (id >= 117 && id <= 124) playRouletteVoice(id);
        else playSfx(id);
    }
    // The GBA's sounds are about 4 dB louder than the CD tracks and the Dreamcast cues (mean level of all tunes), so they are turned down to match.
    static constexpr float kGbaGain = 0.65f;
    // Where the ROM uses its tunes, by song of this port (addresses of the calls in docs/audio.md, "GBA sound"): title and menus 1, battle 7, Speed Up 14, Slow Down 15, Mouse Mania and the stage lists 16, Cat Mania 17, results 9, Challenge 10, Puzzle 2,
    // Character Edit 12, stage editor 11, credits 13 (in the ROM only its BGM Test plays it), SEGA/Sonic Team 75.
    static int gbaTune(int song) { static const int tune[15] = {1, 7, 8, 14, 15, 16, 17, 9, 10, 2, 12, 11, 13, 9, 75}; return song >= 0 && song < 15 ? tune[song] : song - kGbaSong; }
    // The ROM's sound for a cue of the shared list: 0 = it is silent there (placing or refusing an arrow, a mouse being eaten), -1 = it has nothing like it, so the usual clip is played.
    int gbaCue(int id) const {
        static const int cue[29] = {3, 3, 5, 6, 4, -1, 0x25, 0x24, 0, -1, 0x2d, 0x2e, 0x30, 0x31, 0x33, 0x34, 0x35, 0x36, 0x37, 0, 0x39, 0x3a, 0x3b, -1, -1, -1, -1, 0x3e, 0x3c};
        if (id >= 0 && id < 29) return cue[id];
        const bool ja = lang == 5;   // 0x0300169c picks the Japanese or the English voices
        switch (id) { case 117: return 0x4f; case 118: return 0x50; case 119: return ja ? 0x45 : 0x51; case 120: return ja ? 0x46 : 0x52; case 124: return ja ? 0x4a : 0; case 121: case 122: return 0; case 123: return 0; default: return -1; }
    }
    bool playGba(int sound) { if (!gbaSound) return false; if (sound > 0 && sound < gbasound::kSongCount) queueSfxClip(&gbaClips[sound]); return true; }
    void loadSong(int n) { if (!songs[n].tried) songs[n] = decodeSong(root, mobileSound, n, usesGbaTune(n) ? &gbaBank : nullptr); }
    bool usesGbaTune(int n) const { return n >= kGbaSong || gbaSound; }
    // Reads and decodes one song. Touches nothing but its arguments, so it can run on the loader thread.
    static Song decodeSong(const std::string& root, bool mobileSound, int n, const gbasound::Bank* gba) {
        if (gba) { const int tune = gbaTune(n); auto r = gbasound::render(*gba, tune == 8 ? 7 : tune, kGbaGain, tune == 8 ? 0x160 : 0x100); Song s; s.tried = true; s.pcm = std::move(r.pcm); s.loop = r.loop; s.loopStart = r.loopStart; s.loopEnd = r.loopEnd; if (!s.pcm.empty() || n >= kGbaSong) return s; }
        Song sg; sg.tried = true; namespace fs = std::filesystem; std::error_code ec;
        char nm[16]; snprintf(nm, sizeof nm, "M%02d.ogg", n); std::vector<int16_t> mobile; int mobileFrames = 0;
        char wp[512]; snprintf(wp, sizeof wp, "%s/dreamcast/audio/track%02d.wav", root.c_str(), n + 4);
        // Decoding a whole Ogg takes hundreds of ms on a phone; do it only when it will be played (preferred, or no CD track).
        auto decodeMobile = [&] { for (const char* platform : {"ios", "android"}) {
            for (auto& e : fs::directory_iterator(root + "/" + platform, ec)) {
                const auto path = (e.path() / "audio_song" / nm).string();
                if (!fs::exists(path)) continue;
                int ch, rate;
                short* pcm;
                int frames = stb_vorbis_decode_filename(path.c_str(), &ch, &rate, &pcm);
                if (frames <= 0) continue;
                toStereo44k(pcm, frames, ch, rate, mobile);
                free(pcm);
                mobileFrames = frames;
                break;
            }
            if (mobileFrames > 0) break;
        } };
        if (mobileSound) decodeMobile();
        SDL_AudioSpec sp; Uint8* buf; Uint32 len;
        if (!(mobileSound && !mobile.empty()) && SDL_LoadWAV(wp, &sp, &buf, &len)) {   // sound_source = mobile skips the CD track when the mobile song exists                                  // best source: the lossless Dreamcast CD track
            // The extracted WAV retains its 2 s pre-gap; playback starts at index 1 here. Whole-track loop flags below remain provisional:
            // the third word of FUN_8c012350's queue record is a priority, not an established repeat count (docs/audio.md).
            if (sp.format == AUDIO_S16LSB && sp.channels == 2 && sp.freq == 44100) { sg.pcm.assign((int16_t*)buf, (int16_t*)(buf + len)); sg.loopStart = (size_t)(2.0 * 44100) * 2;
                // Original AICA CDDA returns 16/17 are level 15, pan 0x0f/0x1f:
                // disc L goes right and disc R goes left (live Puzzle Edit RAM;
                // fresh-boot WAV matches the swapped track sample-for-sample).
                for (size_t i = 0; i + 1 < sg.pcm.size(); i += 2) std::swap(sg.pcm[i], sg.pcm[i + 1]);
                sg.loopEnd = sg.pcm.size(); sg.loop = !(n == 7 || n == 12 || n == 13 || n == 14); }
            SDL_FreeWAV(buf); }
        if (sg.pcm.empty() && mobile.empty() && !mobileSound) decodeMobile();
        if (sg.pcm.empty() && !mobile.empty()) { sg.pcm = mobile; sg.loopStart = 0; sg.loopEnd = sg.pcm.size(); }   // fallback: the mobile Ogg
        if (n == 14 && sg.loopStart == 0) sg.loop = false;   // song 14 is a 5 s jingle (the mobile fallback)
        return sg;
    }
    // Live play loads songs on a thread so a music change never stalls a frame; the song starts on the first frame after it is ready. Headless runs load in place.
    struct SongLoader { SDL_Thread* thread = nullptr; SDL_atomic_t ready{}; int index = -1; bool mobile = false; const gbasound::Bank* gba = nullptr; std::string root; Song result; } songLoader;
    int pendingSong = -1;   // the song to start once it is loaded
    bool loadSongsInBackground() const {
#ifdef __EMSCRIPTEN__
        return false;
#else
        return !headless;
#endif
    }
    static int songLoaderMain(void* p) { auto* l = static_cast<SongLoader*>(p); l->result = decodeSong(l->root, l->mobile, l->index, l->gba); SDL_AtomicSet(&l->ready, 1); return 0; }
    void finishSongLoad() {   // waits for a running load
        if (!songLoader.thread) return;
        SDL_WaitThread(songLoader.thread, nullptr); songLoader.thread = nullptr;
        if (!songs[songLoader.index].tried) songs[songLoader.index] = std::move(songLoader.result);
        songLoader.result = Song{};
    }
    void serviceSongLoad() {
        if (songLoader.thread && SDL_AtomicGet(&songLoader.ready)) finishSongLoad();
        if (pendingSong < 0) return;
        if (songs[pendingSong].tried) { playSong(pendingSong); return; }
        if (songLoader.thread) return;   // an earlier request is still loading; the pending one follows it
        songLoader.index = pendingSong; songLoader.mobile = mobileSound; songLoader.gba = usesGbaTune(pendingSong) ? &gbaBank : nullptr; songLoader.root = root; SDL_AtomicSet(&songLoader.ready, 0);
        songLoader.thread = SDL_CreateThread(songLoaderMain, "songLoad", &songLoader);
        if (!songLoader.thread) playSong(pendingSong, false);
    }
    // AppData::playSong(song): switch to a song (restarts only when it is a different one)
    void playSong(int n) { playSong(n, loadSongsInBackground()); }
    void playSong(int n, bool background) { if (!adev || n < 0 || n >= kGbaSong + gbasound::kSongCount || (n >= kGbaSong && gbaBank.data.empty())) return; if (gbaSound && n < kGbaSong) n = kGbaSong + gbaTune(n);   // one id for each tune, so screens that share one do not restart it
        if (n == curTrack && music.active) { pendingSong = -1; return; }
        if (background && !songs[n].tried) { if (pendingSong != n) { pendingSong = n; serviceSongLoad(); } return; }
        pendingSong = -1; loadSong(n); if (songs[n].pcm.empty()) return;
        SDL_LockAudioDevice(adev); { const bool faster = n == kGbaFast && curTrack == kGbaSong + 7 && music.active; const size_t at = music.pos; curTrack = n; music.start(songs[n].loopStart, songs[n].loopEnd, songs[n].loop);
            if (n >= kGbaSong) music.pos = faster ? std::min(static_cast<size_t>(at / 1.375) & ~size_t(1), songs[n].loopEnd - 2) : 0; }   // the ROM only raises the tempo there (0x08025764): the tune goes on from the same bar
        SDL_UnlockAudioDevice(adev); }
    void fadeSong(int ticks = 30) { pendingSong = -1; if (!adev) return; SDL_LockAudioDevice(adev); music.startFade(ticks * 44100 / 60); if (!music.active) curTrack = -1; SDL_UnlockAudioDevice(adev); }
    void stopSong() { pendingSong = -1; if (!adev) return; SDL_LockAudioDevice(adev); music.stop(); curTrack = -1; SDL_UnlockAudioDevice(adev); }
    void pumpMusic(int song) { serviceSongLoad(); if (song == -2) return; if (song >= 0) playSong(song); else stopSong(); }
    // --- drawing helpers ---
    void number(int v, int x, int y, int hgt) {
        if (!digits.tex || digits.fr.size() < 10) { text(std::to_string(v), x, y, hgt); return; }
        std::string s = std::to_string(v); int cx = x;
        for (char c : s) { const SDL_Rect& fr = digits.fr[c - '0']; int w = fr.w * hgt / fr.h; SDL_Rect d{cx, y, w, hgt}; SDL_RenderCopy(ren, digits.tex, &fr, &d); cx += w + 2; }
    }
    // Glyph sheet r0023 (frame = character code). Per-glyph record (36 bytes): u0 v0 u1 v1 floats, then int16 w, h, 64, 64, xoff, yoff (drawn at pen + offset, line top at y): the pen advances by xoff + w.
    // hgt is the cap height in pixels (cap glyphs are 39 sheet pixels tall).
    struct GlyphMet { int w = 0, h = 0, xo = 0, yo = 0; }; GlyphMet gm[256];
    void loadFontMetrics() { FILE* f = fopen((root + "/ret_all/r0023.frames.bin").c_str(), "rb"); if (!f) return; uint32_t n = 0; if (fread(&n, 4, 1, f) != 1) { fclose(f); return; }
        for (uint32_t i = 0; i < n && i < 256; i++) { uint8_t rec[36]; if (fread(rec, 1, 36, f) != 36) break; int16_t v[10]; memcpy(v, rec + 16, 20); gm[i] = {v[0], v[1], v[4], v[5]}; } fclose(f); }
    int textWidth(const std::string& s, int hgt) { if (!font.tex) { const int px = std::max(1, hgt / 7); return (int)s.size() * 6 * px; } float sc = hgt / 39.0f, w = 0; for (unsigned char c : s) w += gm[c].h ? (gm[c].xo + gm[c].w) * sc : 20 * sc; return (int)w; }
    void text(const std::string& s, int x, int y, int hgt, int gray = 255) {
        if (!font.tex) {   // built-in bitmap font: one 5x7 glyph per character, white unless gray is given
            const int px = std::max(1, hgt / 7); int pen = x; SDL_SetRenderDrawColor(ren, gray, gray, gray, 255);
            for (unsigned char c : s) { if (const uint8_t* g = font57(c)) for (int row = 0; row < 7; row++) for (int col = 0; col < 5; col++) if (g[row] >> (4 - col) & 1) { SDL_Rect d{pen + col * px, y + row * px, px, px}; SDL_RenderFillRect(ren, &d); } pen += 6 * px; }
            return; }
        float sc = hgt / 39.0f, pen = (float)x;
        for (unsigned char c : s) { const SDL_Rect& fr = font.fr[c]; const GlyphMet& g = gm[c]; if (!fr.h) { pen += 20 * sc; continue; }
            SDL_Rect d{(int)std::lround(pen + g.xo * sc), (int)std::lround(y + (g.yo - 12) * sc), (int)std::lround(g.w * sc), (int)std::lround(g.h * sc)}; SDL_RenderCopy(ren, font.tex, &fr, &d); pen += (g.xo + g.w) * sc; }
    }
    // Original sprite blit: every frame record carries its anchor offset (the frame is centred on its anchor: -w/2, -h/2); sprites are drawn at native pixels (logical 768x576 field = 64 px cells, as the iPad layout).
    void blit(Sheet& sh, int frame, float ax, float ay, float scale = 1.0f, double angle = 0.0, int cropTL = 0) {
        if (frame < 0 || frame >= (int)sh.fr.size()) return;
        if (frame < (int)sh.fit.size()) scale *= sh.fit[frame];   // geometry of the original iPad build
        SDL_Rect fr = sh.fr[frame]; const SDL_Point& of = sh.off[frame];
        SDL_Rect dst{(int)std::lround(ax + of.x * scale), (int)std::lround(ay + of.y * scale), (int)std::lround(fr.w * scale), (int)std::lround(fr.h * scale)};
        if (cropTL) { fr.x += 1; fr.y += 1; fr.w -= 1; fr.h -= 2; dst.x += 1; dst.y += 1; dst.w -= 1; dst.h -= 2; }   // buildPlayfield copies a tile without its first column and first and last row
        if (!cropTL && angle == 0.0 && copyWhole(sh, frame, dst)) return;
        SDL_Point c{(int)std::lround(-of.x * scale), (int)std::lround(-of.y * scale)};
        SDL_RenderCopyEx(ren, sh.tex, &fr, &dst, angle, angle != 0.0 ? &c : nullptr, SDL_FLIP_NONE);
    }
    // Render::buildPlayfield (Android 0x37c50), read from the code: for every cell the floor tile atlas frame 8 + colour * 2 + ((col ^ row) & 1) (a pit, tile 0x11, replaces the floor with frame 7), a rocket cell gets its round base (frame 6), a
    // generator cell the ring frame table[(col >> 2) + 3 * (row / 3)] (frames 26..34); then every wall edge as a bar of frame wallColor (horizontal, edge row 0..9) or wallColor + 3 (vertical, edge column 0..12), anchored at the edge centre.
    // Colours by game type (Render::createPlayfieldPreview, 0x38458): free-for-all and team battle: floor {1,3,4,5}[stage & 3], wall 0; challenge: floor 1, wall 1; puzzle: floor (group & 3) + 2, wall 2.
    // Dreamcast board (models_3d): the floor is the game's single 180 x 135 quad textured with yuka01-06 (floor colour N = yuka N+1), each wall edge a kabetx01-03 piece (wall colour N = kabetx N+1),
    // The Dreamcast holes and generators use separate meshes over the same floor.
    // Floor vertex intensity 0.8 (Flycast frame 2390, state 0x253e10) goes through ta_vtx.cpp:730: satint = int(0.8 * 256) = 204 and the colour is 255 * 204 / 256 = 203 in integers, not 0.8 * 255 = 204.
    static constexpr float kFloorVertexColour = 203.0f / 255.0f;
    bool board3d(int floorColor, int wallColor, FieldLayout field, ModelPack::CachedLayer* capture = nullptr) {
        if (!useModels3d()) return false;
        const Model3D* floorM = models3d.find("floor"); const Model3D* wallM = models3d.find("wall"); if (!floorM || !wallM) return false;
        const int dcFloor = wallColor == 0 ? 0 : floorColor;   // Dreamcast Battle and Team Battle boards all use yuka01 (purple and tan), read from the 25 stage-select previews of the real game; other modes keep the mobile rule until their Dreamcast frames are checked
        const int mat = 29 + std::max(0, std::min(5, getenv("CCR_FLOOR3D") ? atoi(getenv("CCR_FLOOR3D")) : dcFloor)); if (mat >= (int)floorM->matTex.size()) return false;
        // The real floor is one 180 x 135 quad whose texture repeats (yuka01 holds 2 x 2 cells) and is filtered bilinearly across the wrap. It samples the texture backwards across each cell
        // (Flycast frame 3550: a purple-to-tan seam shows texel 0 then texel 63), so cell c, r runs u from u0 + 0.5 down to u0 and v from v0 + 0.5 down to v0; the DC starts the checkerboard
        // in the right-hand quarter. Drawn through the software rasteriser (bilinear, wrapped) at the vertex intensity 0.8.
        std::vector<ModelPack::SoftTri> floorTris; floorTris.reserve(12 * 9 * 2);
        float light = kFloorVertexColour;
        if (models3d.camera3d.on) { float x = 0, y = 1, z = 0; models3d.camera3d.turnNormal(x, y, z); light = std::min(1.0f, 0.3f + std::max(0.0f, 0.5f * y - 0.25f * z)); }
        for (int r = 0; r < 9; r++) for (int c = 0; c < 12; c++) {
            const float x0 = field.x(c), y0 = field.y(r), x1 = field.x(c + 1), y1 = field.y(r + 1);
            // The real floor is one quad (Flycast frame 2390, packet 0x253e10): its V runs 0.99609375 at the top edge to -3.5 at the bottom over 9 cells and its U 0 to 6 over 12 cells.
            // The model pack stores yuka01 transposed relative to the PowerVR texture, so the port's U axis takes the quad's V and its V axis the quad's U.
            constexpr float kV0 = 0.99609375f, kVStep = (0.99609375f + 3.5f) / 9.0f;
            const float qua = c * 0.5f, qub = (c + 1) * 0.5f, qva = kV0 - r * kVStep, qvb = kV0 - (r + 1) * kVStep;
            const float ua = qva, ub = qvb, va = qua, vb = qub;
            const SDL_FPoint P[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; const float U[4] = {ua, ua, ub, ub}, V[4] = {va, vb, vb, va};
            static const int kQuadTris[2][3] = {{0, 1, 2}, {0, 2, 3}};
            for (const int (&idx)[3] : kQuadTris) {
                ModelPack::SoftTri t{}; t.tex = static_cast<int>(floorM->matTex[mat]); t.translucent = false; t.wrap = true;
                for (int k = 0; k < 3; ++k) { t.p[k] = P[idx[k]]; t.u[k] = U[idx[k]]; t.v[k] = V[idx[k]]; t.iw[k] = 1.0f / field.cameraDistance; t.light[k] = light; }
                floorTris.push_back(t);
            }
        }
        models3d.softRender(ren, floorTris, capture);
        return true;
    }
    void walls3d(const Stage& st, int wallColor, FieldLayout field, ModelPack::CachedLayer* capture = nullptr) {
        const Model3D* wallM = models3d.find("wall"); if (!wallM) return;
        const float k = field.cell / 15.0f; const int mat = 35 + std::max(0, std::min(2, wallColor));
        // The game submits the pieces in this order (top row of horizontal pieces, then that row's vertical pieces, then the next row) and they share one depth buffer: render them together.
        std::vector<ModelPack::SoftTri> all;
        for (int r = 0; r <= kRows; ++r) {
            for (int c = 0; c < kCols; ++c) if (st.hw[r * kCols + c] || r == 0 || r == kRows) models3d.appendDcPiece(*wallM, mat, {field.x(c + 0.5f), field.y(r)}, field.camera, k, 0.0f, all, field.cameraDistance);
            if (r == kRows) break;
            for (int c = 0; c <= kCols; ++c) if (st.vw[r * (kCols + 1) + c] || c == 0 || c == kCols) models3d.appendDcPiece(*wallM, mat, {field.x(c), field.y(r + 0.5f)}, field.camera, k, -90.0f, all, field.cameraDistance);
        }
        models3d.softRender(ren, all, capture);
    }
    // The floor, pads and walls only change when the stage, layout or raster scale does, so their rasterised layers are kept between frames. The key covers every input.
    uint64_t boardKey(const Stage& st, int floorColor, int wallColor, const FieldLayout& field) {
        ModelPack::Hash h;
        int ow = 0, oh = 0, lw = 0, lh = 0; SDL_GetRendererOutputSize(ren, &ow, &oh); SDL_RenderGetLogicalSize(ren, &lw, &lh);
        h.add(st.tiles); h.add(st.hw); h.add(st.vw); h.add(field); h.add(floorColor); h.add(wallColor);
        h.add(ow); h.add(oh); h.add(lw); h.add(lh); h.add(models3d.effectiveScale(ren)); h.add(models3d.sceneWidth); h.add(models3d.sceneHeight);
        return h.value;
    }
    void board(const Stage& st, int floorColor, int wallColor, FieldLayout field = {}) {
        // Not cached: render targets and clipped draws, and a depth scene that something else has already drawn into (its depth is not the board's alone).
        const bool cacheable = useModels3d() && !models3d.camera3d.on && !SDL_GetRenderTarget(ren) && !SDL_RenderIsClipEnabled(ren) && (models3d.sceneWidth == 0 || models3d.sceneDepthDirty);
        auto& cache = models3d.boardCache;
        const uint64_t key = cacheable ? boardKey(st, floorColor, wallColor, field) : 0;
        const bool hit = cacheable && cache.valid && cache.key == key;
        if (cacheable && !hit) cache.clear();
        if (hit) models3d.replay(ren, cache.floor);
        const bool three = hit || board3d(floorColor, wallColor, field, cacheable ? &cache.floor : nullptr);
        size_t padIndex = 0;
        struct Flush { App& a; FieldLayout f; ~Flush() { a.flushBrackets(f); } } flushOnExit{*this, field};   // 2D boards: brackets after everything, as before
        const Model3D* hole = three ? models3d.find("hole_out") : nullptr;
        const Model3D* generator = three ? models3d.find("hole_in") : nullptr;
        const float pixelsPerUnit = field.cell / 15.0f;
        std::vector<ModelPack::SoftTri> pad;
        static const int ring[9] = {0x1b, 0x1c, 0x1d, 0x22, 0x1a, 0x1e, 0x21, 0x20, 0x1f};
        for (int r = 0; r < 9; r++) for (int c = 0; c < 12; c++) {
            float ax = field.x(c + 0.5f), ay = field.y(r + 0.5f); uint8_t t = st.tiles[r * 12 + c];
            const bool isGenerator = t >= 5 && t <= 8;
            const Model3D* mesh = t == T_Hole ? hole : isGenerator ? generator : nullptr;
            if (mesh) {
                if (hit) { models3d.replay(ren, cache.pads[padIndex++]); continue; }
                pad.clear();
                models3d.appendDcPiece(*mesh, -1, {ax, ay}, field.camera, pixelsPerUnit, 0.0f, pad, field.cameraDistance);
                // One draw per pad: outside a depth scene each pad covers the floor and its neighbours in draw order (merging them exposes the hole rims).
                if (cacheable) cache.pads.emplace_back();
                models3d.softRender(ren, pad, cacheable ? &cache.pads.back() : nullptr);
                continue;
            }
            if (!three || (t && !dcLook)) models3d.flushBatch(ren);   // 2D pieces follow
            if (t == T_Hole) { blit(atlas, 7, ax, ay, field.scale()); continue; }
            if (!three) {
                const int tile = 8 + floorColor * 2 + ((c ^ r) & 1);
                if (field.cell == phoneField.cell && tile < (int)atlas.fr.size()) {
                    // Android buildPlayfield (0x37c50) copies the interior at the grid pitch.
                    // Crop before scaling so the 37px sheet and larger fallback share edges.
                    SDL_Rect src = atlas.fr[tile];
                    ++src.x; ++src.y; src.w -= 2; src.h -= 2;
                    SDL_Rect dst{int(field.x(c)), int(field.y(r)), int(field.cell), int(field.cell)};
                    SDL_RenderCopy(ren, atlas.tex, &src, &dst);
                } else blit(atlas, tile, ax, ay, 1.0f, 0.0, 1);
            }
            if (t >= 1 && t <= 4) { if (!(three && dcLook)) blit(atlas, 6, ax, ay, field.scale()); }   // mobile rocket pad; the Dreamcast look draws only the 3D dome
            else if (isGenerator) blit(atlas, ring[(c >> 2) + 3 * (r / 3)], ax, ay, field.scale());
        }
        if (three) {
            flushBrackets(field);
            if (hit) models3d.replay(ren, cache.walls); else walls3d(st, wallColor, field, cacheable ? &cache.walls : nullptr);   // walls3d applies the wall plane itself (it was applied twice before)
            const bool cpuDepth = models3d.sceneWidth > 0 && !models3d.gpu.usable(ren);   // the GPU path writes its depth again with every replay
            if (hit) { if (cpuDepth) models3d.restoreDepthScene(cache.depth); }
            else if (cacheable) {
                if (cpuDepth) cache.depth = models3d.sceneDepth;
                cache.key = key; cache.valid = cache.complete();
            }
            return;
        }
        // HD 1.0 createPlayfield draws horizontal and vertical edge rows in
        // alternation. Keep its wall footprint and use the higher-resolution art.
        auto wall = [&](int frame, int x, int y, int w, int h) {
            SDL_Rect src = atlas.fr[frame];
            ++src.x;
            --src.w;
            SDL_Rect dst{static_cast<int>(field.x(x / float(CELL))), static_cast<int>(field.y(y / float(CELL))),
                         static_cast<int>(w * field.scale()), static_cast<int>(h * field.scale())};
            SDL_RenderCopy(ren, atlas.tex, &src, &dst);
        };
        for (int r = 0; r <= kRows; ++r) {
            for (int c = 0; c < kCols; ++c)
                if (st.hw[r * kCols + c]) wall(wallColor, c * CELL - 8, r * CELL - 11, 83, 24);
            if (r == kRows) break;
            for (int c = 0; c <= kCols; ++c)
                if (st.vw[r * (kCols + 1) + c]) wall(wallColor + 3, c * CELL - 9, r * CELL - 10, 23, 84);
        }
    }
    // Field arrows use the Dreamcast's 13.5-unit quad (0x8c075aac), rotated by -dir * 90 degrees (FUN_8c0104e0); the 2D sprite remains as a pack-missing fallback and for HUD icons.
    void arrow(int x, int y, int dir, int owner, int hits = 0, int ttl = -1, FieldLayout field = {}) {
        if (!battleArrowVisible(ttl)) return;   // FUN_8c0103e2 flickers arrows on odd TTL values in their last 60 ticks
        if (dcLook && useModels3d()) {
            static const char* names[4] = {"arrow0", "arrow1", "arrow2", "arrow3"};
            if (const Model3D* mesh = models3d.find(names[owner & 3])) {
                static const float white[3] = {1.0f, 1.0f, 1.0f};
                models3d.drawDcCharacter(ren, *mesh, {field.x(x + 0.5f), field.y(y + 0.5f)}, field.camera,
                                         field.cell / kCell, -90.0f * (dir & 3), 0.0f, white, -1, 0.0f, 1, 1u,
                                         nullptr, 1.0f, 0.0f, hits ? 0.7f : 1.0f, white, 0.0f);
                return;
            }
        }
        const float tileScale = dcLook && dcArrows.tex && dcArrows.fr.size() == 4 ? 13.5f / 15.0f : 1.0f;
        models3d.flushBatch(ren);
        arrowIcon(field.x(x + 0.5f), field.y(y + 0.5f), dir, owner, (hits ? 0.7f : 1.0f) * tileScale * field.scale());
    }
    void arrowIcon(float cx, float cy, int dir, int owner, float sc) {
        static const double rot[4] = {180.0, 270.0, 0.0, 90.0};
        if (dcLook && dcArrows.tex && dcArrows.fr.size() == 4) {
            // The Dreamcast texture points west and covers one cell.
            const SDL_Rect& src = dcArrows.fr[owner & 3];
            const float w = src.w * sc, h = src.h * sc;
            const SDL_FRect dst{cx - w / 2, cy - h / 2, w, h};
            SDL_RenderCopyExF(ren, dcArrows.tex, &src, &dst, rot[dir & 3] + 90.0,
                              nullptr, SDL_FLIP_NONE);
        } else {
            blit(arw, owner & 3, cx, cy, sc, rot[dir & 3]);
        }
    }
    // Cursor (image 0x6b: frame = player; CU_CursorDrawPriority/DispCursorPriority): scale 1 + 0.1 sin(angle), angle = (player << 14) + 0x1000 per tick (CU_CursorCons, FUN_0002b344); over a cell with an object
    // (collision bits 0xF00) the square bracket (frame 4) is drawn with scale 1 + 0.075 sin(2 angle) (CU_CursorDrawPrioritySquare).
    // Render::drawFrame type 5 (HD 1.0 0x1a60c): image 0x78 (frame table record 720: 58 px tiles), tile = 58 - 2; n = width / tile pieces centred on x: frames 0, 1..., 2 at y
    // HD 1.0 text (Render::printString 0x1a19c -> BHLib_PrintString 0x9dc0, Latin branch): font 0 = image 0 (texture ccrpad rec 0, frames rec 3, per-glyph advance = rec 874), glyph index = character code
    // Language packs (Latin languages of HD 1.0; locale index of the original: 0 en, 1 fr, 2 it, 3 de, 4 es, 5 ja = no pack in this build): language-pack sheets and the text table (tools/export_hd_locale.py)
    int lang = 0, musicVol = 75, sfxVol = 100; std::string retDir;   // AppData +0x54 / +0x58 (initializeOptionsData: 0x4b and 100), 0..255
    static const char* langDir(int l) { static const char* n[6] = {"en", "fr", "it", "de", "es", "ja"}; return n[l < 0 || l > 5 ? 0 : l]; }
    void freeSheet(Sheet& s) { if (s.tex) SDL_DestroyTexture(s.tex); if (s.inner) SDL_DestroyTexture(s.inner); s = Sheet(); }
    bool dcLangAvailable(int l) { FILE* f = fopen((retDir + "dc_loc_" + langDir(l) + "/dc_pause.tex.bin").c_str(), "rb"); if (f) fclose(f); return f != nullptr; }
    bool langAvailable(int l) { if (l == 0 || dcLangAvailable(l)) return true; FILE* f = fopen((retDir + "loc_" + langDir(l) + "/hd_text.tsv").c_str(), "rb"); if (f) fclose(f); return f != nullptr; }
    void loadLocale(const std::string& ret) {
        retDir = ret; if (const char* e = getenv("CCR_LANG")) for (int i = 0; i < 6; i++) if (!strcmp(e, langDir(i))) lang = i;
        if (FILE* f = fopen((saveDir + "/options.bin").c_str(), "rb")) { unsigned char c = 0; if (fread(&c, 1, 1, f) == 1 && c < 6 && !getenv("CCR_LANG")) lang = c; unsigned char v[2]; if (fread(v, 1, 2, f) == 2) { musicVol = v[0]; sfxVol = v[1]; } fclose(f); }
        if (!langAvailable(lang)) lang = 0; applyLocale(); }
    void saveOptions() { if (testRun) return; const uint8_t c[3] = {(uint8_t)lang, (uint8_t)std::max(0, std::min(255, musicVol)), (uint8_t)std::max(0, std::min(255, sfxVol))}; writeFileAtomic(saveDir + "/options.bin", std::vector<uint8_t>(c, c + sizeof c)); }
    void setLanguage(int l) { if (!langAvailable(l)) return; lang = l; applyLocale(); saveOptions(); }
    void applyLocale() {
        gJapanese = lang == 5;
        dropImages();
        if (!retDir.empty() && dcPause.tex) loadDcSheets(lang != 0 && dcLangAvailable(lang) ? retDir + "dc_loc_" + langDir(lang) + "/" : retDir);   // Italian has no disc folder: English
        std::string d = retDir + "loc_" + langDir(lang) + "/"; Sheet* sh[5] = {&hdPhud, &hdPause, &ssHdr, &mnDeco, &opHdr}; const char* nm[5] = {"hd_phud5c", "hd_pause79", "hd_ss_hdr", "hd_mn_deco", "hd_op_hdr"};
        for (int i = 0; i < 5; i++) { freeSheet(*sh[i]); loadSheet(d + nm[i], *sh[i]); }
        hdText.clear(); FILE* g = fopen((d + "hd_text.tsv").c_str(), "rb"); if (!g) g = fopen((retDir + "loc_en/hd_text.tsv").c_str(), "rb"); if (!g) return;   // no readable table for this language (Japanese): English, not empty bars
        std::string all; char bb[4096]; size_t n; while ((n = fread(bb, 1, sizeof bb, g)) > 0) all.append(bb, n); fclose(g);
        size_t pos = 0; while (pos < all.size()) { size_t e = all.find((char)10, pos); if (e == std::string::npos) e = all.size(); std::string line = all.substr(pos, e - pos); pos = e + 1; size_t t = line.find((char)9); if (t != std::string::npos) { std::string v = line.substr(t + 1); for (auto& ch : v) if (ch == 11) ch = 10; hdText[atoi(line.c_str())] = v; } } }
    void loadHdText(const std::string& ret) {
        FILE* f = fopen((ret + "hd_font0.widths.bin").c_str(), "rb"); if (f) { hdFontW.resize(256); if (fread(hdFontW.data(), 1, 256, f) != 256) hdFontW.clear(); fclose(f); }
        f = fopen((ret + "hd_font1.widths.bin").c_str(), "rb"); if (f) { hdFontW1.resize(256); if (fread(hdFontW1.data(), 1, 256, f) != 256) hdFontW1.clear(); fclose(f); }
        auto tsv = [&](const char* name, auto&& put) { FILE* g = fopen((ret + name).c_str(), "rb"); if (!g) return; std::string all; char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, g)) > 0) all.append(b, n); fclose(g);
            size_t pos = 0; while (pos < all.size()) { size_t e = all.find((char)10, pos); if (e == std::string::npos) e = all.size(); std::string line = all.substr(pos, e - pos); pos = e + 1; size_t t = line.find((char)9); if (t != std::string::npos) put(atoi(line.c_str()), line.substr(t + 1)); } };
         tsv("hd_textmap.tsv", [&](int k, const std::string& v) { hdTextMap[k] = atoi(v.c_str()); });
    }
    const std::string* hdString(int key) { auto m = hdTextMap.find(key); if (m == hdTextMap.end()) return nullptr; auto t = hdText.find(m->second); return t == hdText.end() ? nullptr : &t->second; }
    int hdTextWidth(const std::string& s, size_t from, float scale, int fontNo = 0) { const std::vector<uint8_t>& fw = fontNo == 1 ? hdFontW1 : hdFontW; int w = 0; for (size_t i = from; i < s.size() && s[i] != 10; i++) w += fw[(uint8_t)s[i]]; return (int)((float)w * scale); }
    // align 0 centred, 1 left, 2 right (BHLib_PrintString param_10); vcenter = param_11 (y -= 0.5 * line height * scale); line height = short at frame 91 + 22 of the frame table (CreateFont: texture + 0x28 -> +0xce6) = 32 for font 0
    void printString(const std::string& s, float x, float y, int r, int g, int b, int al, float scale, int align, bool vcenter, int fontNo = 0) {
        if (uiLog) { char t[300]; std::string q = s; for (auto& ch : q) if (ch == 10) ch = 124; snprintf(t, sizeof t, "PS %s %.1f %.1f %.3f %d", q.c_str(), x, y, scale, align); uiLog->push_back(t); return; }
        printWith(fontNo == 1 ? hdFont1 : hdFont, fontNo == 1 ? hdFontW1 : hdFontW, s, x, y, r, g, b, al, scale, align, vcenter);
    }
    void printWith(Sheet& hdFont, const std::vector<uint8_t>& fw, const std::string& s, float x, float y, int r, int g, int b, int al, float scale, int align, bool vcenter) {   // BHLib_PrintString on a given font (texture + advance widths)
        if (!hdFont.tex || fw.size() < 256 || hdFont.box.size() < 92) return; const float lineH = (float)hdFont.box[91].y;
        int cy = (int)y; if (vcenter) cy = (int)((float)cy + lineH * scale * -0.5f);
        auto startX = [&](size_t from) { int w = 0; for (size_t i = from; i < s.size() && s[i] != 10; i++) w += fw[(uint8_t)s[i]]; w = (int)((float)w * scale); return align == 1 ? (int)x : (int)(x - (float)(align == 0 ? w / 2 : w)); };
        int cx = startX(0); SDL_SetTextureColorMod(hdFont.tex, (Uint8)r, (Uint8)g, (Uint8)b); SDL_SetTextureAlphaMod(hdFont.tex, (Uint8)al);
        for (size_t i = 0; i < s.size(); i++) { uint8_t c = (uint8_t)s[i];
            if (c == 10) { cy = (int)((float)cy + lineH * scale); if (i + 1 < s.size() && align != 1) cx = startX(i + 1); else cx = (int)x; continue; }
            if (c != 0x20 && c < hdFont.fr.size()) { const SDL_Rect& fr = hdFont.fr[c]; const SDL_Point& of = hdFont.off[c];
                int x0 = (int)((float)cx + (float)of.x * scale), y0 = (int)((float)cy + (float)of.y * scale), x1 = (int)((float)cx + (float)(fr.w + of.x) * scale), y1 = (int)((float)cy + (float)(fr.h + of.y) * scale);
                SDL_Rect dst{x0, y0, x1 - x0, y1 - y0}; SDL_RenderCopy(ren, hdFont.tex, &fr, &dst); }
            cx = (int)((float)cx + (float)fw[c] * scale); }
        SDL_SetTextureColorMod(hdFont.tex, 255, 255, 255); SDL_SetTextureAlphaMod(hdFont.tex, 255);
    }
    const SDL_Rect* sjisGlyph(uint16_t code) const {
        const auto it = std::lower_bound(dcSjisCodes.begin(), dcSjisCodes.end(), code); const size_t at = (size_t)(it - dcSjisCodes.begin());
        return dcBiosSjis.tex && it != dcSjisCodes.end() && *it == code && at < dcBiosSjis.fr.size() ? &dcBiosSjis.fr[at] : nullptr;
    }
    // A puzzle title on one line, condensed when it is wider than maxW. font 0 / 1: the Mobile fonts at `size` = their scale;
    // font 2: the Dreamcast's BIOS font at `size` = its height. Japanese titles (Shift-JIS) take their characters from the BIOS sheet in both looks. align as printString (0 centred, 1 left); y is the middle.
    void drawTitle(const std::string& label, float x, float midY, float maxW, float size, int font, int align, SDL_Color c) {
        if (font == 2 && (!dcBiosAnsi.tex || dcBiosAnsi.fr.size() < 95)) font = 3;
        const Sheet* phone = font == 4 ? ret(2) : nullptr; if (font == 4) { if (!phone) return; font = 1; }   // font 4: the phone layout's large font
        const Sheet& sheet = phone ? *phone : font == 1 ? hdFont1 : hdFont; const std::vector<uint8_t>& adv = phone ? retWidths[2] : font == 1 ? hdFontW1 : hdFontW;
        if (font < 2 && (!sheet.tex || adv.size() < 256 || sheet.box.size() < 92)) return;
        const float em = font < 2 ? (float)sheet.box[91].y : 1.0f;   // line height at size 1
        auto lead = [&](unsigned char ch) { return (ch >= 0x81 && ch <= 0x9f) || (lang == 5 && ch >= 0xe0 && ch <= 0xef); };   // in the other languages 0xe0-0xef are letters with accents
        auto width = [&](const std::string& t, float s) { float w = 0; for (size_t i = 0; i < t.size(); ++i) { if (lead((unsigned char)t[i])) { w += em * s * (font < 2 ? 0.8f : 1.0f); ++i; } else w += font < 2 ? (float)adv[(uint8_t)t[i]] * s : s / 2; } return w; };
        auto line = [&](const std::string& t, float mid, float s) {
            const float full = width(t, s), fit = std::min(1.0f, maxW / std::max(1.0f, full)); float cx = align == 1 ? x : x - full * fit / 2;
            SDL_Texture* latin = font < 2 ? sheet.tex : font == 2 ? dcBiosAnsi.tex : nullptr;
            if (latin) SDL_SetTextureColorMod(latin, c.r, c.g, c.b);
            if (dcBiosSjis.tex) SDL_SetTextureColorMod(dcBiosSjis.tex, c.r, c.g, c.b);
            for (size_t i = 0; i < t.size(); ++i) {
                const unsigned char ch = (unsigned char)t[i];
                if (lead(ch) && i + 1 < t.size()) {
                    const float px = em * s * (font < 2 ? 0.8f : 1.0f);
                    if (const SDL_Rect* g = sjisGlyph((uint16_t)(ch << 8 | (unsigned char)t[i + 1]))) { const SDL_FRect d{cx, mid - px / 2, px * fit, px}; SDL_RenderCopyF(ren, dcBiosSjis.tex, g, &d); }
                    cx += px * fit; ++i; continue;
                }
                if (font < 2) {
                    if (ch != 0x20 && ch < sheet.fr.size()) { const SDL_Rect& f = sheet.fr[ch]; const SDL_Point& o = sheet.off[ch]; const SDL_FRect d{cx + (float)o.x * s * fit, mid + ((float)o.y - em / 2) * s, (float)f.w * s * fit, (float)f.h * s}; SDL_RenderCopyF(ren, sheet.tex, &f, &d); }
                    cx += (float)adv[ch] * s * fit; continue;
                }
                if (font == 2 && ch > 0x20 && ch < 0x7f) { const SDL_FRect d{cx, mid - s / 2, s / 2 * fit, s}; SDL_RenderCopyF(ren, dcBiosAnsi.tex, &dcBiosAnsi.fr[ch - 0x20], &d); }
                else if (font == 3) if (const uint8_t* g = font57mixed(ch)) {   // disc-only install without a BIOS image: the built-in 5 x 7 letters
                    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, 255); const float u = s / 12;
                    for (int row = 0; row < 7; ++row) for (int bit = 0; bit < 5; ++bit) if (g[row] >> (4 - bit) & 1) { const SDL_FRect d{cx + (float)bit * u * fit, mid + ((float)row - 3.5f) * u, u * fit, u}; SDL_RenderFillRectF(ren, &d); }
                }
                cx += s / 2 * fit;
            }
            if (latin) SDL_SetTextureColorMod(latin, 255, 255, 255);
            if (dcBiosSjis.tex) SDL_SetTextureColorMod(dcBiosSjis.tex, 255, 255, 255);
        };
        line(label, midY, size);
    }
    // BHLib_RenderTexture(x, y, w, h, frame uv): the frame's pixels are scaled to (w, h); tint white
    std::vector<std::string>* uiLog = nullptr;   // when set, rtex / rtexRaw / printString / fillRect record 'RT x y w h', 'PS text x y scale align' and 'FR x y w h' instead of drawing
    void logRT(float x, float y, int w, int h) { char t[100]; snprintf(t, sizeof t, "RT %.1f %.1f %d %d", x, y, w, h); uiLog->push_back(t); }
    void fillRect(int x, int y, int w, int h, int r, int g, int bl, int al) { if (uiLog) { char t[100]; snprintf(t, sizeof t, "FR %d %d %d %d", x, y, w, h); uiLog->push_back(t); return; } SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(ren, r, g, bl, al); SDL_Rect q{x, y, w, h}; SDL_RenderFillRect(ren, &q); }
    void imgQuad(Sheet& sh, int frame, float x, float y, int w, int h, int alpha = 255) { if (!sh.tex || frame < 0 || frame >= (int)sh.fr.size()) return; SDL_Rect d{(int)x, (int)y, w, h}; SDL_SetTextureAlphaMod(sh.tex, (Uint8)alpha); SDL_RenderCopy(ren, sh.tex, &sh.fr[frame], &d); SDL_SetTextureAlphaMod(sh.tex, 255); }   // imgSheet frames: BHLib_RenderTexture maps the whole inset rect (SetTextureAnchor UVs) onto the quad
    void rtex(Sheet& sh, int frame, float x, float y, int w, int h) { if (uiLog) { logRT(x, y, w, h); return; } if (!sh.tex || frame < 0 || frame >= (int)sh.fr.size()) return; SDL_Rect s = sh.fr[frame]; s.x += 1; s.y += 1; s.w = w; s.h = h; SDL_Rect d{(int)x, (int)y, w, h}; if (!copyInner(sh, frame, d)) SDL_RenderCopy(ren, sh.tex, &s, &d); }   // the 1 px ring around each frame is padding: the call's size (frame box - 2) is the inner area
    void rtexRaw(Sheet& sh, int frame, float x, float y, int w, int h) { if (uiLog) { logRT(x, y, w, h); return; } if (!sh.tex || frame < 0 || frame >= (int)sh.fr.size()) return; SDL_Rect d{(int)x, (int)y, w, h}; SDL_RenderCopy(ren, sh.tex, &sh.fr[frame], &d); }   // frames without the 1 px ring (exact sheets)
    void rtexScaled(Sheet& sh, int frame, float x, float y, int w, int h) { if (uiLog) { logRT(x, y, w, h); return; } if (!sh.tex || frame < 0 || frame >= (int)sh.fr.size()) return; SDL_Rect s = sh.fr[frame]; if (s.w <= 0 || s.h <= 0) return; SDL_Rect d{(int)x, (int)y, w, h}; SDL_RenderCopy(ren, sh.tex, &s, &d); }   // full source frame, independently sized destination for layouts with non-native aspect ratios
    void rtexBox(Sheet& sh, int frame, float x, float y) { if (frame >= 0 && frame < (int)sh.box.size()) rtex(sh, frame, x, y, sh.box[frame].x - 2, sh.box[frame].y - 2); }   // the common call: size = frame box shorts - 2
    void blitFlip(Sheet& sh, int frame, float ax, float ay, float scale, bool mirror) {   // Render::drawImage flags & 2 = swap u0/u1 (horizontal mirror of the frame in place; these frames are centred on their anchor)
        if (frame < 0 || frame >= (int)sh.fr.size()) return; SDL_Rect fr = sh.fr[frame]; const SDL_Point& of = sh.off[frame];
        SDL_Rect dst{(int)std::lround(ax + of.x * scale), (int)std::lround(ay + of.y * scale), (int)std::lround(fr.w * scale), (int)std::lround(fr.h * scale)}; SDL_RenderCopyEx(ren, sh.tex, &fr, &dst, 0.0, nullptr, mirror ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE); }
    // ---- Render::drawBubble (HD 1.0 0x1ae80): word-wrapped text in a bubble built from 34 px tiles of image 0x9c (3 x 3 style body, frames 4..7 = the tail notch), plus a tail image (image 0xb for flag 1, image 0x9c frame 8 scaled 0.6 otherwise).
    // Checked against the original under Unicorn (tools/oracle/hd_bubble_probe.py) by tools/bubble_diff.py.
    static int wrapText(const std::vector<uint8_t>& fw, const std::string& s, std::vector<uint16_t>& out, int maxLines, int maxW, float scale) {   // _BHLib_WrapText 0x9aac, Latin branch
        out.assign(maxLines, 0); int len = (int)s.size(), i = 0, start = 0, line = 0; float acc = 0.0f;
        while (i < len) { unsigned char c = (unsigned char)s[i];
            if (c == 10) { out[line] = (uint16_t)start; line++; if (line == maxLines) return 0; start = i + 1; i++; acc = 0.0f; }
            else { float w = (float)fw[c] * scale; float na = acc + w; if (na <= (float)maxW) { acc = (float)(int)na; i++; }
                else { out[line] = (uint16_t)start; line++; if (line == maxLines) return 0; int j = i - 1; int k = j; while (k >= 0 && s[k] != ' ' && s[k] != 10) k--;
                    if (k < (int)out[line - 1]) k = j; start = k + 1; i = k + 1; acc = 0.0f; } } }
        out[line] = (uint16_t)start; line++; if (line == maxLines) return 0; out[line] = (uint16_t)((start == 0 ? len : i) + 1); return line; }
    void imgDraw(int id, int frame, float x, float y, int flags, float scale, int alpha) {
        if (bubbleLog) { char b[160]; snprintf(b, sizeof b, "drawImage %d %d %.1f %.1f %d %.4f %d", id, frame, x, y, flags, scale, alpha); bubbleLog->push_back(b); return; }
        Sheet& sh = id == 11 ? hdBubTail : hdBub9; if (!sh.tex || frame < 0 || frame >= (int)sh.fr.size()) return; const SDL_Rect& fr = sh.fr[frame]; const SDL_Point& of = sh.off[frame];
        const SDL_Point& size = sh.sz[frame];
        // HD drawImage mirrors the horizontal offset about the anchor before
        // swapping the U coordinates. The tail notch tiles are asymmetric.
        const int offsetX = (flags & 2) ? -of.x - size.x : of.x;
        SDL_Rect dst{static_cast<int>(x + offsetX * scale), static_cast<int>(y + of.y * scale),
                     static_cast<int>(std::lround(size.x * scale)), static_cast<int>(std::lround(size.y * scale))};
        const auto flip = (SDL_RendererFlip)((flags & 2 ? SDL_FLIP_HORIZONTAL : 0) | (flags & 4 ? SDL_FLIP_VERTICAL : 0));
        SDL_SetTextureAlphaMod(sh.tex, (Uint8)alpha); if (!copyWhole(sh, frame, dst, flip)) SDL_RenderCopyEx(ren, sh.tex, &fr, &dst, 0.0, nullptr, flip); SDL_SetTextureAlphaMod(sh.tex, 255); }
    void drawBubbleBorderJoin(int x, int y, int alpha) {
        if (bubbleLog) return;
        // The mirrored notch and the next bottom tile meet at their transparent
        // gutters. Continue the straight bottom edge through those two pixels.
        const SDL_Rect& edge = hdBub9.fr[2];
        SDL_Rect src{edge.x + edge.w / 2, edge.y, 2, edge.h};
        SDL_Rect dst{x, y - edge.h / 2, 2, edge.h};
        SDL_SetTextureAlphaMod(hdBub9.tex, (Uint8)alpha);
        SDL_RenderCopyEx(ren, hdBub9.tex, &src, &dst, 0.0, nullptr, SDL_FLIP_VERTICAL);
        SDL_SetTextureAlphaMod(hdBub9.tex, 255);
    }
    void drawBubble(int x, int y, int width, const std::string& text, int f, int p6, int alpha, int tex = -1) {
        const float L534 = 0.8f; const bool pad = true;   // layout +0x534 (text scale); the global 0x172c10 == 1 on the iPad class
        Sheet& tb = hdBubTail; Sheet& t9 = hdBub9; if (!t9.tex || !tb.tex || hdFontW.empty() || hdFont.box.size() < 92) return;
        float tailW, tailH, tailScale; if (f & 1) { tailH = (float)(tb.box[0].y - 2); tailW = (float)(tb.box[0].x - 2); tailScale = 1.0f; } else { tailH = (float)(t9.box[8].y - 2) * 0.6f; tailW = (float)(t9.box[8].x - 2) * 0.6f; tailScale = 0.6f; }
        const int tile = t9.box[0].x - 2; int ip0 = (int)((float)y + tailH * -0.5f); int s26 = ip0 - tile;
        std::vector<uint16_t> out; int lines = wrapText(hdFontW, text, out, 0x100, (width - 2 * tile) & 0xffff, L534);
        const float fh = (float)hdFont.box[91].y; const float s22 = fh * L534; const float s24 = pad ? fh * 0.9f : s22;
        float total = (float)lines * s22 + (float)tile; int tot = (int)total; int rows = tot / tile; if (tile * rows != tot) rows++; int rt = tile * rows;
        int fb = width / tile, rw = tile * fb; if (rw != width) { fb++; rw = tile * fb; } int lastCol = fb - 1, halfW = rw / 2, sb = tile / 2;
        int tc = (f & 4) == 0 ? fb - 7 : 5; int mode58 = 0; if (pad && (f & 1)) { tc = 4; mode58 = 1; }
        float s28 = 0.0f, s30 = 0.0f; float rowY = (float)(s26 + sb - rt);
        for (int ip = 0; ip < rows + 1; ip++, rowY += (float)tile) {
            int cx = x + sb - halfW, sl = x + tile + sb - halfW, r8 = x + sb - tile - halfW;
            for (int col = 0; col < fb; col++, cx += tile, sl += tile, r8 += tile) {
                int fr = -1, fl = 0, adj = 0;
                if (ip == 0) { if (col == 0) { fr = 0; } else if (col == lastCol) { fr = 0; fl = 2; adj = 2; } else fr = 2; }
                else if (ip == rows - 1) {
                    if (col == 0) { fr = 0; fl = 4; } else if (col == lastCol) { fr = 0; fl = 6; adj = 2; }
                    else if (col == tc) { if ((f & 4) != 0 || mode58 != 0) { fr = 5; fl = 2; adj = 2; } else { fr = 4; } }
                    else if (col == tc + 1) { if ((f & 4) == 0 && mode58 == 0) { fr = 5; } else { fr = 4; fl = 2; adj = 2; } }
                    else { fr = 2; fl = 4; } }
                else if (ip == rows) {
                    if (col == tc) { if ((f & 4) == 0 && mode58 == 0) { s30 = (float)sl; s28 = rowY; fr = 6; } else { fr = 7; fl = 2; adj = 2; } }
                    else if (col == tc + 1) { if ((f & 4) == 0 && mode58 == 0) { fr = 7; } else { s30 = (float)r8; s28 = rowY; fr = 6; fl = 2; adj = 2; } } }
                else { if (col == 0) fr = 1; else if (col == lastCol) { fr = 1; fl = 2; adj = 2; } else fr = 3; }
                if (fr >= 0) imgDraw(0x9c, fr, (float)(cx - adj), rowY, fl, 1.0f, alpha);
                if (fr == 4 && fl == 2 && col + 1 < lastCol) drawBubbleBorderJoin(cx + sb - adj, (int)rowY, alpha);
            }
        }
        float ty = ((float)s26 - (float)lines * s24) + s24 * -0.5f + (float)sb;
        for (int k = 0; k < lines; k++) { int a0 = out[k], len = (int)out[k + 1] - a0; std::string ln = (text + std::string(1, (char)0)).substr(a0, std::max(0, len)); if (!ln.empty()) ln.pop_back();   // strncpy copies the source's terminator for the last line, so only the separator of the other lines is dropped
            if (!ln.empty()) { if (bubbleLog) { char bb[200]; snprintf(bb, sizeof bb, "printString %s %.1f %.4f %d %d %d %d %.4f %d %d %d", ln.c_str(), (float)x, ty, 16, 16, 112, alpha & 255, L534, 0, 1, tex); bubbleLog->push_back(bb); } else printString(ln, (float)x, ty, 16, 16, 112, alpha & 255, L534, 0, true); }
            ty += s22; }
        if (f & 1) { int lr = (f & 4) ? 2 : 0; int s10 = (f & 4) ? (int)(-tailW) : 0; if (mode58) s10 = (int)((float)s10 - tailW); imgDraw(11, p6, (float)s10 + s30, s28 + 0.0f, lr, tailScale, alpha); }
        else { int lr = (f & 4) ? 2 : 0; int hx = (int)(tailW * 0.5f); float tx = (float)((f & 4) ? -hx : hx) + s30; float tyy = (float)(int)(tailH * 0.5f) + s28; imgDraw(0x9c, 8, tx, tyy, lr, tailScale, alpha); } }
    // ---- Render::drawImage(id, frame, x, y, flags, scale, alpha) for any HD image id (tools/export_hd_images.py): the frame is drawn centred on its anchor (+ record offsets) at frame size * scale; flags 2 / 4 mirror
    std::map<int, Sheet> imgCache; std::vector<std::string>* imgLog = nullptr;
    // The Mobile screens' images load when first drawn, which stalled the first frame of a screen that needs many at once (up to 65 ms on a phone). In live play a thread
    // reads them all in advance and each frame turns at most one into a texture; an image that is needed before its turn still loads in place.
    struct ImageWarmer { SDL_Thread* thread = nullptr; SDL_atomic_t done{}, stop{}; std::string dir, locale; std::vector<std::pair<int, SheetData>> images; size_t next = 0; bool started = false; } warmer;
    static bool readImage(const std::string& dir, const std::string& locale, int id, SheetData& data) {
        if (readSheet(dir + "img/hd_" + std::to_string(id), data, true)) return true;
        data = SheetData{}; return readSheet(dir + locale + "/img_" + std::to_string(id), data, true);
    }
    static int warmerMain(void* p) {
        auto* w = static_cast<ImageWarmer*>(p); SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
        for (auto& image : w->images) {
            if (SDL_AtomicGet(&w->stop)) break;
            if (image.first >= kWarmRet) readRetImage(w->dir, w->locale, image.first - kWarmRet, image.second); else readImage(w->dir, w->locale, image.first, image.second);
            SDL_AtomicAdd(&w->done, 1);
        }
        return 0;
    }
    void stopWarming() {   // also after a language change: some images are per language
        SDL_AtomicSet(&warmer.stop, 1); if (warmer.thread) SDL_WaitThread(warmer.thread, nullptr);
        warmer.thread = nullptr; warmer.images.clear(); warmer.next = 0; warmer.started = false; SDL_AtomicSet(&warmer.done, 0); SDL_AtomicSet(&warmer.stop, 0);
    }
    static constexpr int kWarmRet = 0x10000;   // warmer ids from here on: the phone layout's Retina images
    static bool readRetSheet(const std::string& base, SheetData& data, bool solidEnds) {
        if (!readSheet(base, data, true)) return false;
        if (solidEnds && !data.sheet.fr.empty()) {   // a picture whose left and right ends touch other pieces: its last columns go on past the edge
            const SDL_Rect& f = data.sheet.fr[0]; auto column = [&](int from, int to) { if (from >= 0 && to >= 0 && from < data.sheet.w && to < data.sheet.w) for (int y = 0; y < data.sheet.h; ++y) memcpy(&data.px[((size_t)y * data.sheet.w + to) * 4], &data.px[((size_t)y * data.sheet.w + from) * 4], 4); };
            column(f.x, f.x - 1); column(f.x + f.w - 1, f.x + f.w);
        }
        spreadEdgeColor(data.px, data.sheet.w, data.sheet.h); return true;
    }
    static bool readRetImage(const std::string& dir, const std::string& locale, int id, SheetData& data) {   // locale as in "loc_en"
        for (const std::string& base : {dir + "phone_ret_" + locale.substr(4) + "/img_" + std::to_string(id), dir + "phone_ret/img_" + std::to_string(id), dir + "phone_ret_en/img_" + std::to_string(id)}) { data = SheetData{}; if (readRetSheet(base, data, id == 0x2e)) return true; }   // 0x2e: the neck between the list and the box
        data = SheetData{}; return false;
    }
    void warmImages() {
#ifndef __EMSCRIPTEN__
        if (dcLook || retDir.empty() || (headless && !getenv("CCR_WARM"))) return;   // headless runs load in place, or like live play with CCR_WARM=1
        if (!warmer.started) {
            warmer.started = true; warmer.dir = retDir; warmer.locale = std::string("loc_") + langDir(lang);
            std::vector<int> ids{28, 35, 38, 34, 36, 29, 12, 17, 39, 33, 31, 30, 104, 115, 105, 119, 158, 128, 154};   // the set-up screens and the Challenge start first
            if (phoneLayout()) {   // a battle needs all of its images at once (140 ms on a phone), and the signs in the middle of a match
                std::vector<int> ret{0x77, 0x78, 0x79, 0x91, 0x85, 0x86}; for (int id = 0x68; id <= 0x76; ++id) ret.push_back(id); for (int id = 0x94; id <= 0x9f; ++id) ret.push_back(id);
                for (int& id : ret) id += kWarmRet; ids.insert(ids.begin(), ret.begin(), ret.end());
            }
            std::error_code ec;
            for (const std::string& d : {retDir + "img", retDir + warmer.locale}) for (std::filesystem::directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec)) {
                const std::string name = it->path().filename().string(); int id = -1;
                if (name.find(".tex.bin") != std::string::npos && (sscanf(name.c_str(), "hd_%d.", &id) == 1 || sscanf(name.c_str(), "img_%d.", &id) == 1) && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
            }
            for (int id : ids) warmer.images.emplace_back(id, SheetData{});
            warmer.thread = SDL_CreateThread(warmerMain, "images", &warmer);
        }
        if (warmer.next >= warmer.images.size() || (int)warmer.next >= SDL_AtomicGet(&warmer.done)) return;
        auto& [id, data] = warmer.images[warmer.next++];
        auto& cache = id >= kWarmRet ? retCache : imgCache; const int key = id >= kWarmRet ? id - kWarmRet : id;
        if (!data.px.empty() && !data.sheet.fr.empty() && !cache.count(key)) { Sheet& s = cache[key]; s = std::move(data.sheet); makeTextures(data, s); }
        data = SheetData{};
        if (warmer.next == warmer.images.size() && warmer.thread) { SDL_WaitThread(warmer.thread, nullptr); warmer.thread = nullptr; }
#endif
    }
    Sheet* imgSheet(int id) { auto it = imgCache.find(id); if (it != imgCache.end()) return it->second.tex ? &it->second : nullptr; Sheet& s = imgCache[id];
        SheetData data; if (readImage(retDir, std::string("loc_") + langDir(lang), id, data)) { s = std::move(data.sheet); makeTextures(data, s); } return s.tex ? &s : nullptr; }
    std::map<int, Sheet> phoneCache;   // Android phone-layout image slots (tools/export_android_images.py: the game's slot -> record mapping)
    Sheet* phoneImg(int id) { auto it = phoneCache.find(id); if (it != phoneCache.end()) return it->second.tex ? &it->second : nullptr; Sheet& s = phoneCache[id];
        for (const std::string& base : {retDir + "phone_" + (phoneJa.empty() ? langDir(lang) : "ja") + "/img_" + std::to_string(id), retDir + "phone_en/img_" + std::to_string(id), retDir + "phone_img/and_" + std::to_string(id)}) { if (loadSheet(base, s, id != 1)) break; freeSheet(s); s = Sheet{}; }
        return s.tex ? &s : nullptr; }
    void dropImages() { stopWarming(); for (auto& kv : retCache) freeSheet(kv.second); retCache.clear(); retTexts.clear(); for (auto& kv : retPictures) if (kv.second) SDL_DestroyTexture(kv.second); retPictures.clear(); for (auto& kv : imgCache) freeSheet(kv.second); imgCache.clear(); for (auto& kv : recordCache) freeSheet(kv.second); recordCache.clear(); for (auto& kv : phoneCache) freeSheet(kv.second); phoneCache.clear(); }
    bool phoneBattle = false;   // while a battle of the phone layout runs: drawImage and layF take the Retina art and its layout table
    void drawImage(int id, int frame, float x, float y, int flags, float scale, int alpha) {
        if (phoneBattle) { retBattleImage(id, frame, x, y, scale, alpha); return; }
        if (imgLog) { char t[160]; snprintf(t, sizeof t, "drawImage %d %d %.2f %.2f %d %.3f %d", id, frame, x, y, flags, scale, alpha); imgLog->push_back(t); return; }
        Sheet* sh = imgSheet(id); if (!sh || frame < 0 || frame >= (int)sh->fr.size()) return; const SDL_Rect& fr = sh->fr[frame]; const SDL_Point& of = sh->off[frame];
        const SDL_Point& sz = sh->sz[frame]; SDL_Rect dst{(int)std::lround(x + of.x * scale), (int)std::lround(y + of.y * scale), (int)std::lround(sz.x * scale), (int)std::lround(sz.y * scale)};   // Render::drawImage: the quad is the frame's size shorts (after SetTextureAnchor), the UVs its inset rect
        SDL_SetTextureAlphaMod(sh->tex, (Uint8)alpha); SDL_RenderCopyEx(ren, sh->tex, &fr, &dst, 0.0, nullptr, (SDL_RendererFlip)((flags & 2 ? SDL_FLIP_HORIZONTAL : 0) | (flags & 4 ? SDL_FLIP_VERTICAL : 0))); SDL_SetTextureAlphaMod(sh->tex, 255); }

    // Pictures on the board by their iPad number. The phone layout has the iPhone's own (the same list, 11 to 13 places further on); without either file set-up has the plain records.
    std::map<int, Sheet> recordCache;
    Sheet* fieldSheet(int id) {
        const int phone = id + (id <= 0x69 ? 11 : id < 0x7a ? 12 : 13);
        if (phoneLayout()) if (Sheet* sheet = ret(phone)) return sheet;
        if (Sheet* sheet = imgSheet(id)) return sheet;
        if (Sheet* sheet = ret(phone)) return sheet;
        if (id == kGlowImage || id == kSwipeImage) return phoneImg(id + 13);
        static constexpr int record[][2] = {{0x2f, 472}, {0x30, 476}, {0x31, 480}, {0x32, 484}, {0x33, 491}, {0x34, 495}, {0x35, 499}, {0x36, 503}, {0x37, 510}, {0x38, 514}, {0x39, 518}, {0x3a, 522}, {0x56, 651}, {0x57, 663}, {0x58, 675}, {0x59, 687}, {0x5a, 699}, {0x5b, 711}, {102, 743}, {110, 756}, {113, 759}, {0x7a, 786}, {0x7b, 789}, {0x7c, 792}, {0x7d, 795}, {0x7e, 798}, {0x7f, 801}, {138, 827}, {139, 832}, {140, 837}, {141, 842}, {142, 847}, {143, 852}, {0x92, 857}, {150, 888}, {151, 891}, {152, 894}};
        for (const auto& r : record) if (r[0] == id) {
            auto it = recordCache.find(id); if (it == recordCache.end()) { it = recordCache.emplace(id, Sheet{}).first; char name[16]; snprintf(name, sizeof name, "r%04d", r[1]); loadSheet(retDir + name, it->second, true); }
            return it->second.tex ? &it->second : nullptr;
        }
        return nullptr;
    }
    static SDL_BlendMode plainSum() { static const SDL_BlendMode m = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD, SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD); return m; }
    void fieldImage(int id, int frame, float x, float y, int flags, float scale, int alpha = 255, bool sum = false) {   // Render::drawImage on the board; sum: glBlendFunc(GL_ONE, GL_ONE)
        Sheet* sh = fieldSheet(id); if (!sh || frame < 0 || frame >= (int)sh->fr.size()) return;
        const SDL_Point of = sh->off[(size_t)frame], sz = sh->sz[(size_t)frame]; const SDL_FRect dst{x + (float)of.x * scale, y + (float)of.y * scale, (float)sz.x * scale, (float)sz.y * scale};
        if (sum && SDL_SetTextureBlendMode(sh->tex, plainSum()) != 0) SDL_SetTextureBlendMode(sh->tex, SDL_BLENDMODE_ADD);   // the software renderer has no such mode
        SDL_SetTextureAlphaMod(sh->tex, (Uint8)alpha); SDL_RenderCopyExF(ren, sh->tex, &sh->fr[(size_t)frame], &dst, 0.0, nullptr, (SDL_RendererFlip)((flags & 2 ? SDL_FLIP_HORIZONTAL : 0) | (flags & 4 ? SDL_FLIP_VERTICAL : 0)));
        SDL_SetTextureAlphaMod(sh->tex, 255); SDL_SetTextureBlendMode(sh->tex, SDL_BLENDMODE_BLEND);
    }
    // The Tutorial's yellow highlights (Render::getGlowFlag / getGlowScale, iPad 0x1a124, iPhone 0x18fec, Android 0x386b8): 1 the arrows left, 2 Start/Dash, 4 the hole, 8 cats, 0x10 rockets, 0x20 Cancel.
    // Render::process runs the angle only in every other 20 passes: 20 at rest, then 10 to 200 degrees.
    static constexpr int kSwipeImage = 0x9b;   // Input::drawArrowInfo: frames 0 to 3 the chosen arrow in a player's colour, 4 another arrow, 5 to 8 the middle of the cross
    static constexpr int kGlowImage = 0x9d;   // frames 0 Cancel, 1 rocket, 2 cat, 3 square, 4 Start/Dash glows; 5 and 6 those two plates, 7 the hole
    int glowFlags = 0; float glowSize = 1.0f;
    void setGlow(int flags, int pass) { const int n = pass % 40; glowFlags = flags; glowSize = 1.0f + 0.5f * std::sin((n < 20 ? 0.0f : 10.0f * (float)(n - 19)) * 3.14f / 180.0f); }
    bool androidGlow(int id = kGlowImage) { return !(phoneLayout() && ret(id + 13)) && !imgSheet(id) && !ret(id + 13); }
    float glowBase() { return androidGlow() ? 1.0f : 1.2f; }   // the layouts' own size (iPad +0x49c, iPhone +0x4b4)
    void glow(int flag, int frame, float x, float y, float scale) { if (glowFlags & flag) fieldImage(kGlowImage, frame, x, y, 0, glowSize * glowBase() * scale * (androidGlow() ? 2.0f : 1.0f)); }
    void glowPlate(int flag, int frame, int plate, float x, float y, float scale = 1.0f) { if (!(glowFlags & flag)) return; glow(flag, frame, x, y, scale); fieldImage(kGlowImage, plate, x, y, 0, scale * (androidGlow() ? 2.0f : 1.0f)); }
    float fieldImageScale(const FieldLayout& field) const { return phoneBattle ? 1.0f : field.scale(); }   // both games draw their characters 1:1, on 64-pixel cells (iPad) and 70-pixel cells (iPhone)
    // The words, numbers, explosions and fireworks at the rockets (core/field_sign.hpp). Call it after the markers.
    enum DcFxFrame { DfxCrush = 0, DfxNice = 1, DfxMinus = 2, DfxDigit = 3, DfxFlower = 13, DfxBomb = 37, DfxFrames = 53 };
    void dcFxQuad(int frame, float x, float z, float height, float w, float h, const FieldLayout& field, SDL_BlendMode blend = SDL_BLENDMODE_BLEND, int alpha = 255) {   // a flat 13.5-unit quad of the board seen from 218 units above it
        const float persp = 218.0f / (218.0f - height), k = field.cell / kCell * persp, cx = GW / 2.0f, cy = GH / 2.0f;
        const float px = cx + (field.x(x / kCell) - cx) * persp, py = cy + (field.y(z / kCell) - cy) * persp;
        const SDL_FRect dst{px - w * k / 2, py - h * k / 2, w * k, h * k};
        if (SDL_SetTextureBlendMode(dcBattleFx.tex, blend) != 0) SDL_SetTextureBlendMode(dcBattleFx.tex, SDL_BLENDMODE_ADD);
        SDL_SetTextureAlphaMod(dcBattleFx.tex, (Uint8)alpha); SDL_RenderCopyF(ren, dcBattleFx.tex, &dcBattleFx.fr[(size_t)frame], &dst);
        SDL_SetTextureAlphaMod(dcBattleFx.tex, 255); SDL_SetTextureBlendMode(dcBattleFx.tex, SDL_BLENDMODE_BLEND);
    }
    void drawFieldSigns(const Sim& sim, const FieldLayout& field, bool dc, int first = 0, int last = 3) {
        // Dreamcast: by height (bursts 10, "All right!" 10.5, "Ouch!!" 50). iPad: render priorities 0x294 explosion, 0x29e "Ouch!!", 0x2a8 "All right!" and fireworks
        auto layer = [dc](FieldSign::Kind k) { return k == FieldSign::Bomb ? 0 : k == FieldSign::Crush ? (dc ? 3 : 1) : k == FieldSign::Nice && dc ? 2 : dc ? 1 : 2; };
        for (int pass = first; pass <= last && !sim.signs.empty(); ++pass) for (const FieldSign& s : sim.signs) {
            if (!s.started() || s.kind == FieldSign::FlyingCat || layer(s.kind) != pass) continue;
            const float x = s.drawX(), z = s.drawZ(); const int v = std::clamp(s.value, 0, 999), n = v ? 2 + (v >= 10) + (v >= 100) : 1;
            int piece[4] = {-1, 0, 0, 0}; for (int k = n - 1, rest = v; k > 0; --k, rest /= 10) piece[k] = rest % 10; if (n == 1) piece[0] = 0;   // the minus, then the digits; a lone 0 for nothing lost
            if (dc) {
                if (dcBattleFx.fr.size() < DfxFrames || !dcBattleFx.tex) continue;
                switch (s.kind) {
                case FieldSign::Nice: dcFxQuad(DfxNice, x, z, 10.5f, 67.5f, 33.75f, field); break;
                case FieldSign::Crush: dcFxQuad(DfxCrush, x, z, 50.0f, 67.5f, 33.75f, field);
                    for (int k = 0; k < n; ++k) dcFxQuad(piece[k] < 0 ? DfxMinus : DfxDigit + piece[k], x + 5.0f * (float)(4 - n) + 10.0f * (float)k - 25.0f, z + 5.0f, 50.1f, 8.1f, 16.2f, field); break;
                case FieldSign::Flower: dcFxQuad(DfxFlower + 8 * s.burst() + s.frame(), s.burstX(), s.burstZ(), 10.0f, 40.5f, 40.5f, field, SDL_BLENDMODE_ADD, 128); break;
                default: dcFxQuad(DfxBomb + s.frame(), x, z, 10.0f, 81.0f, 81.0f, field, plainSum()); break;
                }
                continue;
            }
            const float scale = fieldImageScale(field); auto at = [&](int id, int frame, float fx, float fz, float k, bool sum = false) { fieldImage(id, frame, field.x(fx / kCell), field.y(fz / kCell), 0, k * scale, 255, sum); };
            static const float digitX[4][4] = {{5}, {0, 9}, {-5, 4, 13}, {-15, -6, 3, 12}};
            switch (s.kind) {
            case FieldSign::Nice: at(112, 0, x, z, 1.0f); break;
            case FieldSign::Crush: at(111, 0, x, z, 2.0f); for (int k = 0; k < n; ++k) at(102, piece[k] < 0 ? 10 : piece[k], x + digitX[n - 1][k], z + 5.0f, 2.0f); break;
            case FieldSign::Flower: at(150 + s.burst(), s.frame(), s.burstX(), s.burstZ(), 4.0f, true); break;
            default: at(113, s.frame(), x, z, 12.0f, true); break;
            }
        }
    }

    bool useDcBattleHud() {
        return dcLook && dcBattleHud.tex && dcBattleHud.fr.size() >= 31 && useModels3d();
    }

    // Round result of the Dreamcast (4P task 0x8c028360, Team task 0x8c028560; win rockets 0x8c01a620, "1 more to win" 0x8c01a7c0): sprites on the 640 x 480 screen.
    enum DcResultFrame { DcrBox = 0, DcrBoxEnd = 4, DcrScore = 8, DcrScoreEnd = 12, DcrWinner = 16, DcrDraw = 17, DcrBurst = 19, DcrBurstEnd = 20, DcrStar = 21, DcrDigit = 23, DcrPlayer = 33, DcrReach = 37, DcrCongra = 39, DcrTeamBox = 42, DcrSmoke = 46, DcrNamePlate = 61, DcrNameCpu = 62, DcrFrames = 63 };
    bool hasDcResult() { return dcLook && dcBattleResult.tex && dcBattleResult.fr.size() >= DcrFrames && dcPauseMarks.tex; }
    static float dcWinMarkX(bool team, int side, int wp, int k) {   // table 0x8c0b46dc, by rounds needed
        static const float dx[6][5] = {{}, {50}, {25, 75}, {8, 48, 88}, {2, 32, 62, 92}, {-3, 22, 47, 72, 97}};
        return (team ? 183.0f + 150.0f * side : 30.0f + 152.0f * side) + dx[std::clamp(wp + 1, 0, 5)][std::clamp(k, 0, 4)];
    }
    void dcResultSprite(Sheet& sheet, int frame, float x, float y, float scale = 1.0f, SDL_Color c = {255, 255, 255, 255}, SDL_BlendMode blend = SDL_BLENDMODE_BLEND) {
        constexpr float k = GW / 640.0f; const SDL_Rect& r = sheet.fr[frame];
        float sx = 1, sy = 1; SDL_RenderGetScale(ren, &sx, &sy); auto snap = [](float v, float s) { return (std::round(v * s) + 0.01f) / s; };   // whole output pixels, so split panels leave no seam (the renderer truncates: stay just above the pixel)
        const float x0 = snap(x * k, sx), y0 = snap(y * k, sy); const SDL_FRect d{x0, y0, snap((x + r.w * scale) * k, sx) - x0 + 0.01f / sx, snap((y + r.h * scale) * k, sy) - y0 + 0.01f / sy};
        SDL_SetTextureColorMod(sheet.tex, c.r, c.g, c.b); SDL_SetTextureAlphaMod(sheet.tex, c.a); SDL_SetTextureBlendMode(sheet.tex, blend);
        SDL_RenderCopyF(ren, sheet.tex, &r, &d);
        SDL_SetTextureColorMod(sheet.tex, 255, 255, 255); SDL_SetTextureAlphaMod(sheet.tex, 255); SDL_SetTextureBlendMode(sheet.tex, SDL_BLENDMODE_BLEND);
    }
    void dcWinMark(int tile, float x, float y, float scale) {
        constexpr float k = GW / 640.0f; const SDL_Rect r = dcPauseMarks.fr[(size_t)tile]; const SDL_FRect d{x * k, y * k, 64 * scale * k, 64 * scale * k};
        SDL_RenderCopyF(ren, dcPauseMarks.tex, &r, &d);
    }
    void drawDcBattleResult(bool team, const int* scores, const int* wins, int winner, bool draw, int wp, int reach, bool rocketShown) {
        auto at = [&](int frame, float x, float y) { dcResultSprite(dcBattleResult, frame, x, y); };
        const int sides = team ? 2 : 4;
        if (team) { at(DcrTeamBox, 16, 267); at(DcrTeamBox + 1, 272, 267); at(DcrTeamBox + 2, 320, 267); at(DcrTeamBox + 3, 576, 267); }
        else for (int p = 0; p < 4; ++p) { const float x = 16.0f + 152.0f * p; at(DcrBox + p, x, 256); at(DcrBoxEnd + p, x + 128, 256); at(DcrScore + p, x, 384); at(DcrScoreEnd + p, x + 128, 384); }
        for (int p = 0; p < sides; ++p) {
            const float x = team ? 199.0f + 154.0f * p : 46.0f + 152.0f * p, y = team ? 396.0f : 398.0f;
            const int s = std::clamp(scores[p], 0, 999); const int digit[3] = {s / 100, s / 10 % 10, s % 10};
            for (int i = 0; i < 3; ++i) at(DcrDigit + digit[i], x + 32.0f * i, y);
        }
        const bool ja = lang == 5;   // language flag 0x8c0521f2: the Japanese banner sits lower and further right
        if (draw) { at(DcrDraw, 162, 84); at(DcrDraw + 1, 418, 84); }
        else {
            static const SDL_Color side[4] = {{21, 78, 197, 255}, {255, 178, 32, 255}, {218, 35, 44, 255}, {0, 167, 83, 255}};   // 0x8c0ba0d8
            at(DcrStar, ja ? 156 : 128, ja ? 60 : 32); at(DcrStar + 1, ja ? 412 : 384, ja ? 60 : 32);
            dcResultSprite(dcBattleResult, DcrBurst, ja ? 200 : 176, ja ? 71 : 64, 1.0f, side[winner & 3]);
            if (!ja) dcResultSprite(dcBattleResult, DcrBurstEnd, 432, 64, 1.0f, side[winner & 3]);
            at(DcrWinner, ja ? 215 : 190, ja ? 87 : 74);
            if (team) { at(DcrPlayer + winner, 120, 208); at(DcrPlayer + winner + 2, 336, 208); } else at(DcrPlayer + winner, 228, 194);
        }
        const float markY = team ? 340.0f : 297.0f;
        for (int p = 0; p < sides; ++p) for (int k = 0; k <= wp; ++k) {
            const bool lit = k < wins[p] - (rocketShown && p == winner ? 1 : 0);   // the round's own win is the flying rocket
            dcWinMark(lit ? (team ? 5 : 1) + p : 0, dcWinMarkX(team, p, wp, k), markY, 1.0f);
        }
        for (int p = 0; p < sides; ++p) if (reach >> p & 1) { const float x = team ? 168.0f + 152.0f * p : 16.0f + 152.0f * p, y = team ? 277.0f : 238.0f; at(DcrReach, x, y); at(DcrReach + 1, x + 128, y); }
    }
    void drawDcCongratulations(bool team, int winner, bool cpu, int age) {   // 0x8c0133e0 / 0x8c013410 / 0x8c0134a4: grows from 0.01 in seven ticks, overshooting once
        static const float grow[7] = {0.05f, 0.13f, 0.29f, 0.61f, 1.25f, 1.0f, 1.0f}; const float s = age < 7 ? grow[std::max(0, age)] : 1.0f;
        static const float cx[3] = {292, 36, -220};
        for (int i = 0; i < 3; ++i) dcResultSprite(dcBattleResult, DcrCongra + i, 320 - cx[i] * s, 184 - 92 * s, s);
        auto at = [&](int frame, float x, float y) { dcResultSprite(dcBattleResult, frame, x, y); };
        if (team) { at(DcrPlayer + winner, 320 - 108 - 94, 298); at(DcrPlayer + winner + 2, 320 + 108 - 94, 298); } else at(DcrPlayer + winner, 320 - 94, 298);   // 0x8c0139ee
        if (cpu) at(DcrNameCpu, 320 - 102, 360);   // 0x8c013a7c: one Computer plate, or a name plate per player (the VMU name itself has no source here)
        else if (team) { at(DcrNamePlate, 320 - 108 - 102, 360); at(DcrNamePlate, 320 + 108 - 102, 360); } else at(DcrNamePlate, 320 - 102, 360);
    }

    void dcBattleSprite(int frame, float x, float y, float width, float height) {
        constexpr float scale = GW / 640.0f;
        const SDL_FRect dst{x * scale, y * scale, width * scale, height * scale};
        SDL_RenderCopyF(ren, dcBattleHud.tex, &dcBattleHud.fr[frame], &dst);
    }

    // The Battle task (0x8c0272a0) submits these sprites at fixed screen
    // coordinates. SDL draws them from far to near instead of sorting by 1/w.
    // The left column shared by the Dreamcast Battle and Challenge screens (Flycast frames 3100 and Challenge A1): purple strip, planet clock, and the nine-rocket time gauge.
    void drawDcTimerColumn(int remainingFrames, int roundFrames) {
        auto sprite = [&](int frame, float x, float y, float width, float height) {
            dcBattleSprite(frame, x, y, width, height);
        };
        sprite(5, 32, 0, 128, 256);
        sprite(6, 32, 256, 128, 256);
        sprite(4, -16, 16, 256, 128);
        const int seconds = (remainingFrames + 59) / 60;
        const int timer[] = {seconds / 60 % 10, 10, seconds / 10 % 6, seconds % 10};
        for (int i = 0; i < 4; ++i) sprite(9 + timer[i], 36 + 16 * i, 55, 16, 32);
        const int lit = std::min(9, 10 * remainingFrames / std::max(1, roundFrames));
        // The rocket vertices use source-alpha additive blending.
        SDL_SetTextureBlendMode(dcBattleHud.tex, SDL_BLENDMODE_ADD);
        for (int i = 0; i < 9; ++i) {
            const bool on = i < lit;
            const int brightness = on ? 255 : 128;
            SDL_SetTextureColorMod(dcBattleHud.tex, i < 3 ? brightness : 0,
                                   i < 3 ? 113 * brightness / 255 : brightness,
                                   (i < 3 ? 57 : 227) * brightness / 255);
            SDL_SetTextureAlphaMod(dcBattleHud.tex, brightness);
            sprite(on ? 7 : 8, 55, 395 - 30 * i, 32, 32);
        }
        SDL_SetTextureColorMod(dcBattleHud.tex, 255, 255, 255);
        SDL_SetTextureAlphaMod(dcBattleHud.tex, 255);
        SDL_SetTextureBlendMode(dcBattleHud.tex, SDL_BLENDMODE_BLEND);
    }

    void drawDcBattleHud(const Scoreboard& score, const int (&cpuLevel)[4],
                         int remainingFrames, int roundFrames) {
        auto sprite = [&](int frame, float x, float y, float width, float height) {
            dcBattleSprite(frame, x, y, width, height);
        };
        drawDcTimerColumn(remainingFrames, roundFrames);
        for (int p = 0; p < 4; ++p) sprite(p, 127 + 120 * p, 368, 128, 88);
        for (int p = 0; p < 4; ++p) {
            const int value = std::max(0, score.player[p]);
            const int digits[] = {(value / 100) % 10, (value / 10) % 10, value % 10};
            for (int i = 0; i < 3; ++i)
                sprite(20 + digits[i], 139 + 120 * p + 32 * i, 403, 32, 32);
        }
        // CPU name plates (0x8c029a20) sit between the digits and the frame.
        for (int p = 0; p < 4; ++p)
            if (cpuLevel[p] >= 0) sprite(30, 132 + 120 * p, 370, 128, 32);
    }

    // The Dreamcast pause overlay (Flycast Puzzle pause frame and Battle pause frame): no dimming, nine quads on the 640 x 480 screen drawn here at 1.6 times that, far to near:
    // the PAUSED board, the bubbles with the cat, then the labels. Battle's is the same shifted up 60 pixels (dy = -60).
    // Draws `dst` from the texel rectangle (u0,v0)-(u1,v1) given in texels, sampled bilinearly with the exact fractional edges (SDL_RenderCopy only takes whole texels). The PowerVR draws
    // the Puzzle HUD sprites over UV 0..255/256, so the texture is sampled raw over that span instead of being resampled when it is exported (which blurred thin strokes).
    void copyTexels(SDL_Texture* tex, int texW, int texH, float u0, float v0, float u1, float v1, const SDL_FRect& dst) {
        const SDL_Color white{255, 255, 255, 255};
        const SDL_Vertex v[4] = {{{dst.x, dst.y}, white, {u0 / texW, v0 / texH}}, {{dst.x + dst.w, dst.y}, white, {u1 / texW, v0 / texH}},
                                 {{dst.x + dst.w, dst.y + dst.h}, white, {u1 / texW, v1 / texH}}, {{dst.x, dst.y + dst.h}, white, {u0 / texW, v1 / texH}}};
        static const int idx[6] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(ren, tex, v, 4, idx, 6);
    }
    void drawDcPause(float dy, float playerPlateY = -1.0f, bool quitSelected = false) {
        if (!dcPause.tex) return;
        struct Part { DcPausePiece piece; float x, y; bool flip; };
        // QUIT highlighted (Flycast Puzzle pause after RIGHT, local/quit 2340): the orange box and its cap move to the QUIT side and the blue ones to RESUME, mirrored.
        static const Part quitParts[] = {
            {DpBoard, 132, 144, false}, {DpBoxB, 133, 199, true}, {DpCapB, 255, 199, false}, {DpBoxA, 379, 199, true}, {DpCapA, 353, 199, true},
            {DpTip, 285, 196, true}, {DpResume, 144, 205, false}, {DpQuit, 400, 205, false}};
        static const Part parts[] = {
            {DpBoard, 132, 144, false}, {DpBoxA, 133, 199, false}, {DpCapA, 255, 199, false}, {DpBoxB, 379, 199, false}, {DpCapB, 353, 199, true},
            {DpTip, 285, 196, true}, {DpResume, 144, 205, false}, {DpQuit, 400, 205, false}};
        for (const Part& pt : quitSelected ? quitParts : parts) {
            const SDL_Rect& src = dcPause.fr[pt.piece];
            // Exact float rectangles: rounding to the 1.6x grid put the board at 143.75 on the 640 x 480 screen and blurred every texel row (Flycast draws it on whole pixels).
            const SDL_FRect dst{pt.x * 1.6f, (pt.y + dy) * 1.6f, src.w * 1.6f, src.h * 1.6f};
            SDL_RenderCopyExF(ren, dcPause.tex, &src, &dst, 0.0, nullptr, pt.flip ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
        }
        if (playerPlateY >= 0) {   // Fixed pause-overlay name plate, separate from animated gameplay-tag task 0x8c013e5e: 256 x 64 at x 230 (Battle y 270, Challenge y 400 in Flycast frames)
            const SDL_Rect src = dcPause.fr[DpPlate], dst{368, (int)std::lround(playerPlateY * 1.6f), 410, 102};
            SDL_RenderCopy(ren, dcPause.tex, &src, &dst);
        }
    }

    // Dreamcast Team Battle HUD (Flycast Team Battle frame 3600): the shared left column, two 256 x 88 team panels (blue and red, orange and green), one three-digit team score
    // in each, and the 128 x 32 Computer plates of the CPU players. Frames 39 and 40 are the panels.
    void drawDcTeamHud(const Scoreboard& score, const int (&cpuLevel)[4], int remainingFrames, int roundFrames) {
        drawDcTimerColumn(remainingFrames, roundFrames);
        dcBattleSprite(39, 124, 384, 256, 88);
        dcBattleSprite(40, 368, 383, 256, 88);
        for (int t = 0; t < 2; ++t) {
            const int value = std::max(0, score.team[t]);
            const int digits[] = {(value / 100) % 10, (value / 10) % 10, value % 10};
            for (int i = 0; i < 3; ++i) dcBattleSprite(20 + digits[i], (t == 0 ? 254 : 382) + 32 * i, 402, 32, 32);
        }
        static const float plate[4][2] = {{135, 387}, {485, 387}, {135, 417}, {485, 417}};
        for (int p = 0; p < 4; ++p)
            if (cpuLevel[p] >= 0) dcBattleSprite(30, plate[p][0], plate[p][1], 128, 32);
    }

    void drawDcTeamCrowns(int tick, const Scoreboard& score) {
        if ((tick & 31) <= 10 || (score.team[0] == 0 && score.team[1] == 0)) return;
        for (int t = 0; t < 2; ++t) {
            const int rank = score.team[t] < score.team[1 - t] ? 1 : 0;
            const int radius = rank == 0 ? 31 : 23, size = (radius + 1) * 2;
            dcBattleSprite(31 + rank, (t == 0 ? 304 : 424) - radius - 1, 371 - radius - 1, size, size);
        }
    }

    void drawDcScoreCrowns(int tick, const Scoreboard& score, const int (&ranks)[4]) {
        if ((tick & 31) <= 10 || std::all_of(score.player, score.player + 4,
                                             [](int value) { return value == 0; })) return;
        for (int p = 0; p < 4; ++p) {
            const int rank = ranks[p];
            const int radius = rank == 0 ? 31 : 23;
            const int size = (radius + 1) * 2;
            dcBattleSprite(31 + rank, 218 + 120 * p - radius, 360 - radius, size, size);
        }
    }

    // FUN_8c029340 -> 8c02971c: a 13.5-unit plane, RotateY(0x8000), Scale(1.2,1,1.2).
    void drawDcRocketCrown(int gridX, int gridY, FieldLayout field) {
        if (!dcBattleHud.tex || dcBattleHud.fr.size() < 32) return;
        constexpr float half = 6.75f * 1.2f;
        const float worldX = gridX * 15.0f + 14.5f, worldZ = gridY * 15.0f + 2.5f;
        constexpr float perspective = 218.0f / (218.0f - 9.5f);
        const float cx = GW / 2.0f, cy = GH / 2.0f;
        const float left = cx + (field.x((worldX - half) / kCell) - cx) * perspective;
        const float top = cy + (field.y((worldZ - half) / kCell) - cy) * perspective;
        const float size = 2.0f * half * field.cell / kCell * perspective;
        const SDL_FRect dest{left, top, size, size};
        SDL_RenderCopyF(ren, dcBattleHud.tex, &dcBattleHud.fr[31], &dest);
    }

    // Tag update at 0x8c013e5e. A full 16-tick bob sums to zero.
    void drawDcPlayerTag(int player, int tick, SDL_FPoint start) {
        constexpr int release = 180;
        constexpr float step = 6.283185307f / 16.0f;
        for (int i = 0; i < std::min(tick, release); ++i)
            start.y -= 2.5f * std::sin(((i + 4 * player) & 15) * step);
        const int fall = std::max(0, tick - release);
        const float angle = (1 - 4 * player) * step;
        float vy = std::sin(angle);
        for (int i = 0; i < fall; ++i) {
            vy += 0.2f;
            start.x += std::cos(angle);
            start.y += vy;
        }
        if (start.y < 480) dcBattleSprite(35 + player, start.x, start.y, 208, 52);
    }

    // HD 1.0 iPad renderFourBattleHud and renderTeamBattleHud (-788),
    // followed by score4pb2D or scoreteam2D (-784) before the field (-780).
    void drawBattleHud(bool team, bool showScores, const Scoreboard& score, const int* lv = nullptr) {   // lv: seats 2 to 4 say "Computer" unless a person plays there
        const auto computer = [&](int p) { return !lv || lv[p] >= 0; };
        auto panel = [&](int id, int frame, float x, float y, int alpha = 255) {
            if (imgLog || (id != 0x65 && id != 0x68)) {
                drawImage(id, frame, x, y, 0, 1.0f, alpha);
            } else {
                Sheet& sheet = id == 0x65 ? hdHud65 : hdHud68;
                if (!sheet.tex) return;
                SDL_SetTextureAlphaMod(sheet.tex, static_cast<Uint8>(alpha));
                blit(sheet, frame, x, y);
                SDL_SetTextureAlphaMod(sheet.tex, 255);
            }
        };
        for (int frame = 6; frame <= 13; ++frame) panel(0x68, frame, 82, 62 + 92 * (frame - 6));
        panel(0x68, 0, 68, 88);
        if (team) {
            panel(0x6a, 8, 374, 685);
            if (computer(2)) panel(0x68, 4, 319, 703, 222);
            panel(0x6a, 9, 759, 685);
            if (computer(3)) panel(0x68, 4, 815, 704, 222);
            if (computer(1)) panel(0x68, 4, 814, 667, 222);
        } else {
            for (int p = 0; p < 4; ++p) {
                float x = 280 + 192 * p;
                panel(0x65, p, x, 680);
                if (p != 0 && computer(p)) panel(0x68, 4, x - 1, 658);
            }
        }
        panel(0x68, 5, 82, 720);
        if (!showScores) return;

        for (int p = 0; p < (team ? 2 : 4); ++p) {
            const int value = team ? score.team[p] : score.player[p];
            const int glyphs[] = {(value / 100) % 10, (value / 10) % 10, value % 10};
            const float x = team ? 404 + 268 * p : 250 + 192 * p;
            const float y = team ? 685 : 691;
            for (int k = 0; k < 3; ++k) {
                if (imgLog || imgSheet(0x5f)) panel(0x5f, glyphs[k], x + k * 30, y);
                else blit(digits, glyphs[k], x + k * 30, y);
            }
        }
    }
    // RankCrawnDrawPriority (0x28f) runs after field objects and before the cursor ring.
    void drawBattleRankOverlay(bool team, bool paused, int tick, const Scoreboard& score,
                               const int (&ranks)[4], const int (&wins)[4], const int (&rockets)[4][2],
                               bool dcScoreCrowns = false, FieldLayout field = {}) {
        if ((tick & 31) <= 10) return;
        const int* scores = team ? score.team : score.player;
        const int count = team ? 2 : 4;
        int total = 0;
        for (int p = 0; p < count; ++p) total += scores[p];
        auto crown = [&](int rank, float x, float y, float scale) {
            if (imgLog || imgSheet(0x5e)) drawImage(0x5e, rank, x, y, 0, scale, 255);
            else blit(crowns, rank, x, y, scale);
        };
        auto rocketCrown = [&](int slot) {
            if (rocketsInDark >> slot & 1) return;
            if (dcScoreCrowns) { drawDcRocketCrown(rockets[slot][0], rockets[slot][1], field); return; }
            if (phoneBattle) { crown(0, field.x((14.5f * (float)rockets[slot][0] + 19.5f) / kCell), field.y((14.5f * (float)rockets[slot][1] + 3.0f) / kCell), 1); return; }
            const double worldX = 14.5 * rockets[slot][0] + 19.5;
            const float worldY = 14.5f * rockets[slot][1] + 3.0f;
            crown(0, field.x(static_cast<float>(worldX / kCell)), field.y(worldY / kCell), field.scale());
        };
        for (int p = 0; p < count; ++p) {
            // GameWinRocketDraw uses the accumulated wins, even at zero score.
            if (!team || !paused) {
                const float start = team ? 298 + 496 * p : 234 + 192 * p;
                const float step = team ? 14 : 12;
                if (phoneBattle) for (int w = 0; w < wins[p]; ++w) drawImage(0x67, team ? p + 4 : p, 12 + 14 * w, team ? 148 + 200 * p : 140 + 112 * p, 0, 1.0f, 255);
                else for (int w = 0; w < wins[p]; ++w)
                    drawImage(0x67, team ? p + 4 : p, start + step * w, team ? 644 : 640, 0, 1.0f, 255);
            }
            if (total == 0) continue;
            const int rank = team ? scores[p] < scores[1 - p] : ranks[p];
            const float x = phoneBattle ? 96 : team ? 430 + 270 * p : 324 + 192 * p;
            const float y = phoneBattle ? (team ? 144 + 200 * p : 132 + 112 * p) : team ? 640 : 644;
            if (!dcScoreCrowns) crown(rank, x, y, rank == 0 ? 1.3f : 1.0f);
            if (rank == 0) {
                rocketCrown(p);
                if (team) rocketCrown(p + 2);
            }
        }
    }
    // Battle banner tasks (HD 1.0 BattleCountDrawPriority 0x1f580 and RoundCountDrawPriority 0x205fc; checked against the original with tools/oracle/hd_task_probe.py)
    static int countLife(int m) { return m > 5 ? 45 : (m <= 2 ? 60 : 120); }
    void battleCount(int m, int t) {
        static const int tab[7][2] = {{107, 0}, {107, 1}, {107, 2}, {108, 2}, {108, 0}, {108, 1}, {109, 0}};   // table at 0xe76a4 (image id, frame); modes 0..2 = the big 3-2-1 digits, 3..5 = 30 seconds / 1 minute / 2 minutes left, 6 = Round START
        float base = m > 5 ? (float)t * 0.09f : (m <= 2 ? 8.0f + (float)t * -0.13f : 4.0f + (float)t * -0.033f);
        if (phoneBattle) { drawImage(tab[m][0], tab[m][1], retLayF(0x5c8), retLayF(0x5cc), 0, base * (m <= 2 ? retLayF(0x5d4) : 1.0f) * retLayF(0x5d0), 255); return; }
        drawImage(tab[m][0], tab[m][1], 600.0f, 350.0f, 0, base * 2.0f, 255); }
    // Dreamcast countdown banner task (update 0x8c028d40, draw 0x8c028d90): NJS_SPRITE 0x8c0bc514 at (360, 208) on the 640 x 480 screen, scale age * 0.09 for START (6),
    // 4 - age * 0.033 for the time-left lines (3-5), 8 - age * 0.13 for the 3-2-1 digits (0-2); texanim 0x8c0bc488 sizes 64x64 / 128x64 / 128x32 with pivots (31,31) / (63,31) / (63,15).
    bool drawDcBattleCount(int m, int t) {
        if (!dcBattleCount.tex || m < 0 || m >= (int)dcBattleCount.fr.size()) return false;
        const float s = m > 5 ? t * 0.09f : m <= 2 ? 8.0f - t * 0.13f : 4.0f - t * 0.033f;
        if (s <= 0.0f) return true;
        const SDL_Rect& src = dcBattleCount.fr[m];
        const float cx = m <= 2 ? 31.0f : 63.0f, cy = m <= 2 ? 31.0f : m == 6 ? 15.0f : 31.0f;
        const SDL_FRect dst{(360.0f - cx * s) * 1.6f, (208.0f - cy * s) * 1.6f, src.w * s * 1.6f, src.h * s * 1.6f};
        SDL_RenderCopyF(ren, dcBattleCount.tex, &src, &dst);
        return true;
    }
    // Dreamcast Battle phrase balloon: njDrawSprite2D (0x8c0e4268) of an NJS_SPRITE with texlist 0x8c085f3c (GAMEVOICE vw01..vw22) and texanim 0x8c0d0214:
    // every entry 64 x 32, pivot (0, 0), so (x, y) is the top-left corner on the 640 x 480 screen; phrase index i draws texture kTex[i]. alpha < 1 is the constant colour (flag 34).
    bool drawDcPhrase(int index, float x, float y, float scale, float alpha) {
        static const int kTex[22] = {16, 1, 2, 17, 3, 6, 19, 0, 4, 18, 15, 13, 8, 14, 21, 20, 9, 5, 7, 12, 11, 10};
        if (!dcGamevoice.tex || index < 0 || index >= 22 || kTex[index] >= (int)dcGamevoice.fr.size()) return false;
        const SDL_Rect& src = dcGamevoice.fr[kTex[index]];
        const SDL_FRect dst{x * 1.6f, y * 1.6f, 64.0f * scale * 1.6f, 32.0f * scale * 1.6f};
        SDL_SetTextureAlphaMod(dcGamevoice.tex, (Uint8)std::clamp((int)(alpha * 255.0f + 0.5f), 0, 255));
        SDL_RenderCopyF(ren, dcGamevoice.tex, &src, &dst);
        SDL_SetTextureAlphaMod(dcGamevoice.tex, 255);
        return true;
    }
    // Dreamcast Round panel task (update 0x8c028fc0: 75 ticks; draw 0x8c028fd8): "Round" sprite 0x8c0bc620 at (375 - 1.67t, 224), 256 x 64 pivot (127, 31);
    // digit sprite 0x8c0bc640 tens at x 375 + 0.33t, ones at 375 + 1.4t, y 224 - 0.21t, 64 x 64 pivot (31, 31) (32 x 32 textures); all at scale 0.02t.
    bool drawDcRoundPanel(int n, int t) {
        if (dcBattleRound.fr.size() < 11) return false;
        const float s = t * 0.02f;
        auto put = [&](int frame, float x, float y, float w, float h, float px, float py) {
            const SDL_FRect dst{(x - px * s) * 1.6f, (y - py * s) * 1.6f, w * s * 1.6f, h * s * 1.6f};
            SDL_RenderCopyF(ren, dcBattleRound.tex, &dcBattleRound.fr[frame], &dst);
        };
        put(0, 375.0f - 1.67f * t, 224.0f, 256, 64, 127, 31);
        put(1 + (n / 10) % 10, 375.0f + 0.33f * t, 224.0f - 0.21f * t, 64, 64, 31, 31);
        put(1 + n % 10, 375.0f + 1.4f * t, 224.0f - 0.21f * t, 64, 64, 31, 31);
        return true;
    }
    void roundPanel(int n, int t) {   // RoundCountDrawPriority: the "Round" label and the two digits of the round number, moving and growing for 75 ticks
        float ft = (float)t; float y = 350.0f + ft * -0.21f;
        if (phoneBattle) {   // the label 30 left and the digits 30 right of the layout's point
            const float x = retLayF(0x5a0), top = retLayF(0x5a4), s = ft * 0.02f;
            retImage(0x79, 1, x - 30 + ft * retLayF(0x5b0), top + ft * retLayF(0x5b4), 0, s * retLayF(0x5a8));
            retImage(0x91, (n / 10) % 10, x + 30 + ft * retLayF(0x5b8), top + ft * retLayF(0x5bc), 0, s * retLayF(0x5ac)); retImage(0x91, n % 10, x + 30 + ft * retLayF(0x5c0), top + ft * retLayF(0x5c4), 0, s * retLayF(0x5ac));
            return;
        }
        drawImage(109, 1, 570.0f + ft * -3.67f, y, 0, ft * 0.04f, 255);
        drawImage(95, (n / 10) % 10, 630.0f + ft * 0.33f, y, 0, ft * 0.08f, 255); drawImage(95, n % 10, 630.0f + ft * 2.4f, y, 0, ft * 0.08f, 255); }
    // iPad layout struct of HD 1.0 (device layout selected in Core::settingsInit; local/cache/assets/hd10_layout.bin, 0x790 bytes: the tables at 0xe7a68 and 0xe81f8 are adjacent)
    std::vector<uint8_t> lay; bool layLoaded = false;
    float layF(int off) { if (phoneBattle) return retLayF(retLayOffset(off)); if (!layLoaded) { layLoaded = true; if (FILE* f = fopen((root + "/hd10_layout.bin").c_str(), "rb")) { lay.resize(0x790); size_t n = fread(lay.data(), 1, lay.size(), f); lay.resize(n); fclose(f); } } float v = 0; if (off + 4 <= (int)lay.size()) memcpy(&v, &lay[off], 4); return v; }
    // JudgeWinPriority (HD 1.0 0x1c99c): the round / match result screen; scores, dense ranks (0 = best), wins shown (already minus the win of this round while it is being awarded), win point target, reach mask
    // checked against the original with tools/oracle/hd_judge_probe.py (tools/judge_diff.py)
    void judgeWin(const int score[4], const int rank[4], const int wins[4], int roundWinner, int drawFlag, int wp, int reach, bool gameFlag = false) {   // gameFlag = GA_GetGameFlag (set by GA_OnGameFlag for the whole battle)
        int cnt = (1 - rank[0] < 0 ? 0 : 1 - rank[0]) + (rank[1] == 0) + (rank[2] == 0) + (rank[3] == 0); int w = rank[3] == 0 ? 3 : rank[2] == 0 ? 2 : rank[1] == 0 ? 1 : 0;   // the (last) player with rank 0
        if (cnt == 1) { drawImage(0x87, 4, layF(0x148), layF(0x14c), 0, layF(0x144), 255); drawImage(0x87, w, layF(0x150), layF(0x154), 0, layF(0x144), 255); drawImage(0x88, 0, layF(0x158), layF(0x15c), 0, 1.0f, 255); drawImage(0x62, w, layF(0x160), layF(0x164), 0, 2.0f, 0xde); }
        else drawImage(0x89, 0, layF(0x10c), layF(0x110), 0, 1.0f, 255);
        for (int k = 0; k < 4; k++) drawImage(0x6a, 2 * k, layF(0x104) + (float)k * layF(0x108), layF(0xfc), 0, 1.0f, 255);
        for (int k = 0; k < 4; k++) drawImage(0x6a, 2 * k + 1, layF(0x104) + (float)k * layF(0x108), layF(0x100), 0, 1.0f, 255);
        float yd = (float)(int)layF(0x184);
        for (int p = 0; p < 4; p++) { int sc = score[p]; float x = (float)(int)((float)p * layF(0x18c) + layF(0x188)); drawImage(0x5f, (sc / 100) % 10, x, yd, 0, layF(0x194), 255); x = (float)(int)(x + layF(0x190)); drawImage(0x5f, (sc / 10) % 10, x, yd, 0, layF(0x194), 255); x = (float)(int)(x + layF(0x190)); drawImage(0x5f, sc % 10, x, yd, 0, layF(0x194), 255); }
        for (int p = 0; p < 4; p++) { float x = layF(0x104) + (float)p * layF(0x108), y = layF(0xfc);
            drawImage(0x6a, p * 2, x, y, 0, 1.0f, 255);
            int shown = wins[p];
            if (!gameFlag && p == roundWinner && drawFlag != 1) shown--;   // [0x2596c4 + 0x28] != 1: the round's win is not counted yet (flag [0x28] set when the round was a draw)
            int lit = shown < 0 ? 0 : shown;
            for (int k = 0; k <= wp; k++) drawImage(0x5d, p, x + layF(0x19c + wp * 0x14 + 4 * k), y + layF(0x198), 0, 1.0f, lit <= k ? 0x22 : 0xff);
            if ((reach >> p) & 1) drawImage(0x91, 0, x + layF(0x200), y + layF(0x204), 0, 1.0f, 255); } }
    // JudgeWinTeamPriority (HD 1.0 0x1ce64): the result screen of team battles (two teams: players 0 / 2 and 1 / 3); checked with tools/oracle/hd_judge_probe.py (tools/judge_team_diff.py)
    void judgeWinTeam(const int tscore[2], const int trank[2], const int wins[2], int roundWinner, int drawFlag, int wp, int reach, bool gameFlag = false) {
        int cnt = (trank[0] == 0) + (trank[1] == 0); int sl = trank[1] == 0 ? 1 : 0;
        if (cnt == 1) { drawImage(0x87, 4, layF(0x148), layF(0x14c), 0, layF(0x144), 255); drawImage(0x87, sl, layF(0x150), layF(0x154), 0, layF(0x144), 255); drawImage(0x88, 0, layF(0x158), layF(0x15c), 0, 1.0f, 255);
            drawImage(0x62, sl, layF(0x3d4), layF(0x3dc), 0, 2.0f, 0xde); drawImage(0x62, sl + 2, layF(0x3d8), layF(0x3dc), 0, 2.0f, 0xde); }
        else drawImage(0x89, 0, layF(0x10c), layF(0x110), 0, 1.0f, 255);
        for (int k = 0; k < 2; k++) drawImage(0x6a, 12 + k, (float)k * layF(0x3e8) + layF(0x3e4), layF(0x3e0), 0, 1.0f, 255);
        float yd = (float)(int)layF(0x400);
        for (int t = 0; t < 2; t++) { int sc = tscore[t]; float x = (float)(int)(t == 0 ? layF(0x3f4) : layF(0x3f8)); drawImage(0x5f, (sc / 100) % 10, x, yd, 0, layF(0x3f0), 255); x = (float)(int)(x + layF(0x3fc)); drawImage(0x5f, (sc / 10) % 10, x, yd, 0, layF(0x3f0), 255); x = (float)(int)(x + layF(0x3fc)); drawImage(0x5f, sc % 10, x, yd, 0, layF(0x3f0), 255); }
        for (int t = 0; t < 2; t++) { float tx = (float)t * layF(0x3e8) + layF(0x3e4), iy = layF(0x404) + layF(0x408);
            int shown = wins[t]; if (!gameFlag && drawFlag != 1 && t == roundWinner) shown--; int lit = shown < 0 ? 0 : shown;
            for (int k = 0; k <= wp; k++) drawImage(0x5d, 4 + t, tx + layF(0x30c + wp * 0x14 + t * 0x64 + 4 * k), iy + layF(0x308), 0, 1.0f, k >= lit ? 0x22 : 0xff);
            if ((reach >> t) & 1) drawImage(0x91, 0, tx + (t == 0 ? layF(0x2fc) : layF(0x300)), iy + layF(0x304), 0, 1.0f, 255); } }
    // ---- iPad Stage Challenge screens (HD 1.0 ChallengeGameScreen::render and the ChallengeLoop render nodes), drawn with the original's layout offsets;
    // checked call by call against the emulated original with tools/challenge_hud_diff.py. Japanese text offsets (AppData +0x664 == 5) are not used: the port has no Japanese HD text table.
    void hdPrint(const std::string* s, float x, float y, int r, int g, int b, int al, float scale, int font) {   // Render::printString (0x1a19c) with align 0 and vcenter; font 2 = AppData +0x384 (font 1), any other = font 0
        if (!s) return;
        if (imgLog) { char t[320]; snprintf(t, sizeof t, "printString %s %.2f %.2f %d %d %d %d %.3f %d", s->c_str(), x, y, r, g, b, al, scale, font == 2 ? 1 : 0); imgLog->push_back(t); return; }
        printString(*s, x, y, r, g, b, al, scale, 0, true, font == 2 ? 1 : 0);
    }
    void hdShade() {   // BHLib_RenderFilledRect(0, 0, layout +0, +4, black, getAlphaRect() = 0xc0)
        if (imgLog) { imgLog->push_back("fillRect 192"); return; }
        fillRect(0, 0, (int)layF(0), (int)layF(4), 0, 0, 0, 0xc0);
    }
    void hdFrame(int id, int x, int y, int w, int h, int alpha) {   // Render::drawFrame (0x1a60c): image table 0xe7424; tile = frame 0 box width - 2; ids 0 and 6 nine-slice (6 adds the tail, frame 9), others one strip
        static const int img[7] = {0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x73};
        if (id < 0 || id > 6) return;
        Sheet* sh = imgSheet(img[id]); if (!sh || sh->box.empty()) return;
        const int t = sh->box[0].x - 2; if (t <= 0) return;
        if (id == 0 || id == 6) {
            const int cols = w / t, rows = h / t, px0 = x - ((t * cols) / 2 - t / 2); int py = y - ((t * rows) / 2 - t / 2);
            for (int r = 0; r < rows; r++, py += t) {
                const int l = r == 0 ? 7 : r == rows - 1 ? 5 : 6, m = r == 0 ? 0 : r == rows - 1 ? 4 : 8, rt = r == 0 ? 1 : r == rows - 1 ? 3 : 2;
                int px = px0;
                for (int c = 0; c < cols; c++, px += t) drawImage(img[id], (c == cols - 2 && id == 6 && r == rows - 1) ? 9 : c == 0 ? l : c == cols - 1 ? rt : m, (float)px, (float)py, 0, 1.0f, alpha);
            }
        } else {
            const int n = w / t; int px = x - ((t * n) / 2 - t / 2);
            for (int c = 0; c < n; c++, px += t) drawImage(img[id], c == 0 ? 0 : c == n - 1 ? 2 : 1, (float)px, (float)y, 0, 1.0f, alpha);
        }
    }
    void hdDrawButton(float x, float y, const std::string* text, bool hi, int sparkle) {   // Render::drawButton (0x1a514): image 0x9e (1 = selected), the sparkle 0x9f (frame = Render::process counter) on the selected one
        const float s = layF(0x10);
        drawImage(0x9e, hi ? 1 : 0, x, y, 0, s, 255);
        if (hi) drawImage(0x9f, sparkle, x + s * layF(0x18), y + s * layF(0x1c), 0, s, 255);
        hdPrint(text, x, 0.0f + y, 255, 255, 255, 255, layF(0x14), -1);
    }
    void hdTimeText(int sec, int x, int y, int step, float scale) {   // CalcDrawTimer (0x35804): "MM:SS" one character at a time, step apart
        const int m = sec / 60, s = sec % 60; const char c[5] = {(char)(m / 10 <= 9 ? '0' + m / 10 : '0'), (char)('0' + m % 10), ':', (char)(s / 10 <= 9 ? '0' + s / 10 : '0'), (char)('0' + s % 10)};
        for (int i = 0; i < 5; i++) { const std::string ch(1, c[i]); hdPrint(&ch, (float)(x + i * step), (float)y, 255, 255, 255, 255, scale, -1); }
    }
    void hdChallengeBanner(int stage, float y, bool success) {   // drawChallengeBanner (0x35db8): strip, left badge, right badge (0x82 clear / 0x83 failed), stage label (letter frame 10 + stage % 5, number frame 1 + stage / 5; 15 for the last stage)
        const float W = layF(0), cx = W * 0.5f, s = layF(0x6c4);
        drawImage(0x80, 0, cx, y, 0, layF(0x6c0), 255);
        drawImage(0x81, 0, W / 5.0f, y, 0, s, 255);
        drawImage(success ? 0x82 : 0x83, 0, W / 5.0f * 4.0f, y, 0, s, 255);
        if (stage == 24) { drawImage(0x84, 15, cx, y, 0, s, 255); return; }
        Sheet* sh = imgSheet(0x84); const int a = stage % 5 + 10, b = stage / 5 + 1;
        if (!sh || (int)sh->box.size() <= std::max(a, b)) return;
        drawImage(0x84, a, (float)sh->box[a].x * s * -0.5f + cx, y, 0, s, 255);
        drawImage(0x84, b, (float)sh->box[b].x * s * 0.5f + cx, y, 0, s, 255);
    }
    // Puzzle's stage card (PuzzleStageDrawPriority 0x3c150) and clear screen (drawPuzzleResult 0x18724), recorded with tools/oracle/hd_puzzle_result.py. group / title: names the original does not have.
    void hdName(int key, const std::string* other, float y, float width) {
        hdFrame(5, 512, (int)y, (int)width, 0, 255);
        if (other) drawTitle(*other, 512, y, width - 40, 1.0f, 0, 0, {0, 0, 0, 255}); else hdPrint(hdString(key), 512, y, 0, 0, 0, 255, 1.0f, -1);
    }
    void hdStageNumber(int number, float x, float y, float scale) {
        const Sheet* sh = imgSheet(0x84); if (!sh || sh->box.size() < 10) return; const float half = (float)sh->box[(size_t)(number / 10)].x * scale * 0.5f;
        drawImage(0x84, number / 10, x - half, y, 0, scale, 255); drawImage(0x84, number % 10, x + half, y, 0, scale, 255);
    }
    void hdPuzzleCard(int level, const std::string* group, int number, int name, const std::string* title) {
        hdShade(); hdName(level, group, 220, 300); drawImage(0x85, 0, 341, 380, 0, 2.5f, 255); hdStageNumber(number, 682, 380, 2.5f); hdName(name, title, 560, 600);
    }
    void hdPuzzleResult(int level, const std::string* group, int number, bool spare, bool lesson, bool last, int choice, int sparkle) {
        hdShade(); hdName(level, group, 80, 420);
        drawImage(0x80, 0, 512, 220, 0, 2.5f, 255); drawImage(0x85, 0, 256, 220, 0, 1.5f, 255); drawImage(0x82, 0, 768, 220, 0, 1.5f, 255); hdStageNumber(number, 512, 220, 1.5f);
        if (spare && !lesson) drawImage(0x86, 0, 512, 340, 0, 1.5f, 255);
        if (!last) { hdDrawButton(512, 440, hdString(0x1a8), choice == 0, sparkle); hdDrawButton(512, 540, hdString(lesson ? 0x1b1 : 0x1a7), choice == 1, sparkle); return; }
        hdFrame(0, 512, 420, 580, 160, 255);
        if (const std::string* str = hdString(0x1c6); str && hdFont.box.size() > 91) {
            std::vector<uint16_t> out; const int lines = wrapText(hdFontW, *str, out, 0x100, (int)layF(0x4c4), 1.0f); const float lh = (float)hdFont.box[91].y; float y = 420.0f - 0.5f * (float)lines * lh + 0.5f * lh;
            for (int k = 0; k < lines; ++k, y += lh) { const std::string line = str->substr(out[(size_t)k], (size_t)std::max(0, (int)out[(size_t)k + 1] - (int)out[(size_t)k])); if (!line.empty()) hdPrint(&line, 512, y, 0, 0, 0, 255, 1.0f, -1); }
        }
        hdDrawButton(512, 565, hdString(0x1b1), true, sparkle);
    }
    void hdStartChallenge(int stage) {   // drawStartChallenge (0x369c4): intro panel; title texts per stage type from table 0xe79c0
        static const int tt[6][4] = {{0x191, 0x192, 0x193, -1}, {0x194, 0x195, 0x196, -1}, {0x197, 0x198, -1, -1}, {0x199, 0x19a, 0x19b, -1}, {0x19c, 0x19d, 0x19e, -1}, {0x19f, 0x1a0, 0x1a1, 0x1a2}};
        const float x = layF(0x670); const int xi = (int)x;
        hdFrame(0, xi, (int)layF(0x67c), (int)layF(0x680), (int)layF(0x684), 255);
        hdFrame(4, xi, (int)layF(0x674), (int)layF(0x678), 0, 255);
        const float ts = layF(0x688), ls = layF(0x6a0);
        hdPrint(hdString(0x18f), x, 0.0f + layF(0x674), 0x37, 0x37, 0xff, 0xff, ts, -1);   // "Stage Challenge"
        hdPrint(hdString(0x190), x + layF(0x690), 0.0f + layF(0x68c), 0xff, 0x37, 0x37, 0xff, ts, -1);   // "Challenge"
        if (stage != 24) {
            const std::string c1(1, (char)('A' + stage % 5)), c2(1, (char)('1' + stage / 5));
            hdPrint(&c1, x + layF(0x694), layF(0x68c), 0x37, 0x37, 0xff, 0xff, ls, -1);
            hdPrint(&c2, x + layF(0x698), layF(0x68c), 0x37, 0x37, 0xff, 0xff, ls, -1);
        } else hdPrint(hdString(0x17e), x + layF(0x69c), layF(0x68c), 0x37, 0x37, 0xff, 0xff, ls, -1);
        const int t = stage == 24 ? 5 : stage % 5;
        hdPrint(hdString(tt[t][0]), x, layF(0x6a4), 0, 0, 0, 0xff, layF(0x6a8), 2);
        float gap = layF(0x6b0); if (tt[t][2] < 0) gap = layF(0x6b4); else if (tt[t][3] < 0) gap = layF(0x6b8);
        float ly = (gap + layF(0x6bc)) + layF(0x6a4);
        for (int k = 0; k < 3; k++) { if (tt[t][1 + k] >= 0) hdPrint(hdString(tt[t][1 + k]), x, ly, 0xff, 0x37, 0x37, 0xff, layF(0x6ac), -1); if (k < 2) ly += gap; }
    }
    void hdChallengeHud(int type, int mice, int s0, int s1) {   // renderChallengeHud (0x37328), iPad branch: the left column (image 0x68), then the counters of types 3 (mice) and 4 / 5 (two scores)
        const float X = (float)(int)layF(0x5e4); float Y = (float)(int)layF(0x5e8);
        drawImage(0x68, 6, X, Y, 0, 1.0f, 255);
        for (int f = 7; f < 14; f++) { Y = (float)(int)(Y + layF(0x5ec)); drawImage(0x68, f, X, Y, 0, 1.0f, 255); }
        drawImage(0x68, 0, layF(0x5f8), layF(0x5fc), 0, 1.0f, 255);
        drawImage(0x68, 5, layF(0x600), layF(0x604), 0, 1.0f, 255);
        auto digits = [&](int v, float x, float y, float sc, float step) {
            drawImage(0x5f, (v / 100) % 10, x, y, 0, sc, 255); x = (float)(int)(x + step);
            drawImage(0x5f, (v / 10) % 10, x, y, 0, sc, 255); x = (float)(int)(x + step);
            drawImage(0x5f, v % 10, x, y, 0, sc, 255); };
        if (type == 3) {
            drawImage(0x72, 1, layF(0x5d0), layF(0x5d4), 0, 1.0f, 255);
            digits(mice, (float)(int)layF(0x5d8), (float)(int)layF(0x5dc), layF(0x5cc), layF(0x5e0));
        } else if (type == 4 || type == 5) {
            for (int i = 0; i < 2; i++) { const float fi = (float)i;
                drawImage(0x72, 2 - 2 * i, (float)(int)(fi * layF(0x610) + layF(0x608)), (float)(int)(fi * layF(0x614) + layF(0x60c)), 0, 1.0f, 255);
                digits(i ? s1 : s0, (float)(int)(fi * layF(0x620) + layF(0x618)), (float)(int)(fi * layF(0x624) + layF(0x61c)), 1.0f, layF(0x628)); }
        }
    }
    void hdChallengeClock(int gameBcd, int bcd, int total) {   // clock2D (0x20e54), iPad branch: M:SS from TI_GetGameBCDTime (image 0x69, scale 0.8), then the nine-segment gauge (image 0x68 frames 15, 15, 15, 14...) lit below TI_GetBCDTime seconds x 10 / total
        const int x = (int)layF(0xf0), step = (int)layF(0xf8); const float y = (float)(int)layF(0xf4);
        drawImage(0x69, (gameBcd >> 16) & 0xf, (float)x, y, 0, 0.8f, 255);
        int x2 = step + x; drawImage(0x69, 10, (float)x2, y, 0, 0.8f, 255);
        x2 += step / 2; drawImage(0x69, (gameBcd >> 12) & 0xf, (float)x2, y, 0, 0.8f, 255);
        drawImage(0x69, (gameBcd >> 8) & 0xf, (float)(x2 + step), y, 0, 0.8f, 255);
        const int secs = ((bcd >> 16) & 0xf) * 60 + ((bcd >> 12) & 0xf) * 10 + ((bcd >> 8) & 0xf), lit = total > 0 ? secs * 10 / total : 0;
        float gy = layF(0xac); const float gx = layF(0xa8);
        for (int k = 0; k < 9; k++) { drawImage(0x68, k <= 2 ? 15 : 14, gx, gy, 0, 1.0f, k >= lit ? 0x40 : 0xf0); gy -= layF(0xb0); }
    }
    void hdChallengeClear(int stage, int clearSec, int prevTotal, int sel, int sparkle) {   // drawChallengeClear (0x363dc): previous total, this stage's time, new total; Next / Stage Select
        hdShade(); hdChallengeBanner(stage, layF(0x6e0), true);
        const float ts = layF(0x6e4), x0 = layF(0x6dc);
        const float ys[3] = {layF(0x6e8), layF(0x6ec), layF(0x6f0)}; const int keys[3] = {0x1a3, 0x1a4, 0x1a5}, vals[3] = {prevTotal, clearSec, prevTotal + clearSec};
        for (int r = 0; r < 3; r++) {
            if (r < 2) hdFrame(2, (int)x0, (int)ys[r], (int)layF(0x6fc), 0, 255); else hdFrame(3, (int)(x0 + layF(0x714)), (int)ys[r], (int)layF(0x710), 0, 255);
            hdFrame(1, (int)(x0 + layF(0x700)), (int)ys[r], (int)layF(0x704), 0, 255);
            hdPrint(hdString(keys[r]), r < 2 ? x0 + layF(0x6f4) : (x0 + layF(0x6f8)) + 0.0f, 0.0f + ys[r], 255, 255, 255, 255, ts, -1);
            hdTimeText(vals[r], (int)(x0 + layF(0x708)), (int)(0.0f + ys[r]), (int)layF(0x70c), ts);
        }
        hdDrawButton(layF(0x718), layF(0x71c), hdString(0x1a8), sel == 0, sparkle);   // Next
        hdDrawButton(layF(0x720), layF(0x724), hdString(0x1a7), sel == 1, sparkle);   // Stage Select
    }
    // ---- iPhone Retina phone layout (iOS 1.1 / 1.1.2 device class 7): 960 x 640 with the game's own pictures, tile maps and text (tools/export_retina_images.py).
    // Every position below is the original's, recorded by running its screens (tools/oracle/ios_screens.py).
    using Wide = std::vector<uint16_t>;
    struct TileMap { int w = 0, h = 0, tw = 0, th = 0; std::vector<uint32_t> cells; };
    std::map<int, Sheet> retCache; TileMap retMaps[10]; std::vector<uint8_t> retWidths[3]; std::vector<Wide> retTexts; bool retLoaded = false;
    void loadRetTables() {
        if (!retLoaded) {
            retLoaded = true;
            for (int k = 0; k < 10; ++k) if (FILE* f = fopen((retDir + "phone_ret/tilemap" + std::to_string(k) + ".bin").c_str(), "rb")) {
                uint32_t h[5]; TileMap m;
                if (fread(h, 4, 5, f) == 5 && h[0] <= 64 && h[1] <= 64) { m.w = (int)h[0]; m.h = (int)h[1]; m.tw = (int)h[2]; m.th = (int)h[3]; m.cells.resize((size_t)h[0] * h[1]); if (fread(m.cells.data(), 4, m.cells.size(), f) == m.cells.size()) retMaps[k] = std::move(m); }
                fclose(f);
            }
            for (int k = 0; k < 3; ++k) if (FILE* f = fopen((retDir + "phone_ret/font" + std::to_string(k) + "_widths.bin").c_str(), "rb")) { retWidths[k].resize(512); retWidths[k].resize(fread(retWidths[k].data(), 1, 512, f)); fclose(f); }
        }
        if (retTexts.empty()) if (FILE* f = fopen((retDir + "phone_ret/text_" + langDir(lang) + ".bin").c_str(), "rb")) {
            uint32_t n = 0; if (fread(&n, 4, 1, f) != 1 || n > 4096) n = 0;
            for (uint32_t i = 0; i < n; ++i) { uint16_t len = 0; if (fread(&len, 2, 1, f) != 1) break; Wide t(len); if (len && fread(t.data(), 2, len, f) != len) break; retTexts.push_back(std::move(t)); }
            fclose(f);
        }
    }
    // Invisible pixels beside visible ones take the visible ones' colour (their alpha stays 0). They are black in the files, and the sampler mixed that black into every edge as soon as the screen was not exactly 960 x 640.
    static void spreadEdgeColor(std::vector<uint8_t>& px, int w, int h) {
        auto at = [&](int x, int y) { return &px[((size_t)y * w + x) * 4]; };
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            uint8_t* p = at(x, y); if (p[3]) continue; int sum[4] = {};
            for (int v = std::max(0, y - 1); v <= std::min(h - 1, y + 1); ++v) for (int u = std::max(0, x - 1); u <= std::min(w - 1, x + 1); ++u) if (const uint8_t* q = at(u, v); q[3]) { for (int c = 0; c < 3; ++c) sum[c] += q[c] * q[3]; sum[3] += q[3]; }
            if (sum[3]) for (int c = 0; c < 3; ++c) p[c] = (uint8_t)(sum[c] / sum[3]);
        }
    }
    Sheet* ret(int id) {
        auto it = retCache.find(id); if (it != retCache.end()) return it->second.tex ? &it->second : nullptr;
        Sheet& sheet = retCache[id]; SheetData data; if (readRetImage(retDir, std::string("loc_") + langDir(lang), id, data)) { sheet = std::move(data.sheet); makeTextures(data, sheet); }
        return sheet.tex ? &sheet : nullptr;
    }
    bool retReady() { if (!phoneLayout()) return false; loadRetTables(); return retMaps[0].w && retMaps[9].w && retTexts.size() > 200 && retWidths[2].size() >= 256 && ret(2) && ret(lang == 5 ? 1 : 0) && ret(0x18) && ret(0x24); }
    const Wide& retText(int key) { static const Wide none; const size_t at = (size_t)(key - 0x18e); return at < retTexts.size() ? retTexts[at] : none; }   // key = iOS 1.1.2 AppData::getActualResourceID key; 0x18e is the first text
    Wide retNumbers(int key, int a, int b) const {   // a text with two %d
        Wide out; int k = 0; const size_t at = (size_t)(key - 0x18e); if (at >= retTexts.size()) return out;
        const Wide& t = retTexts[at]; for (size_t i = 0; i < t.size(); ++i) if (t[i] == '%' && i + 1 < t.size() && t[i + 1] == 'd') { const Wide n = wide(std::to_string(k++ ? b : a)); out.insert(out.end(), n.begin(), n.end()); ++i; } else out.push_back(t[i]);
        return out;
    }
    Wide retFormat(int key, int number, const Wide& word = {}) const {   // a text with %d, %s and %%
        Wide out; const size_t at = (size_t)(key - 0x18e); if (at >= retTexts.size()) return out; const Wide& t = retTexts[at];
        for (size_t i = 0; i < t.size(); ++i) {
            const uint16_t next = t[i] == '%' && i + 1 < t.size() ? t[i + 1] : 0; if (next == 'd' || next == 's' || next == '%') ++i;
            if (next == 'd') { const Wide n = wide(std::to_string(number)); out.insert(out.end(), n.begin(), n.end()); } else if (next == 's') out.insert(out.end(), word.begin(), word.end()); else out.push_back(t[i]);
        }
        return out;
    }
    static Wide wide(const std::string& t) { return Wide(reinterpret_cast<const uint8_t*>(t.data()), reinterpret_cast<const uint8_t*>(t.data()) + t.size()); }
    struct RetStyle { SDL_Color c{255, 255, 255, 255}; int flip = 0; float scale = 1; };   // flip: 1 = mirrored, 2 = upside down
    // A frame at its own size (the size shorts, border left out) with its corner at (x, y). Edges lie on whole output pixels, so tiles that touch share them.
    void retQuad(int id, int frame, float x, float y, const RetStyle& st) {
        Sheet* sheet = ret(id); if (!sheet || frame < 0 || frame >= (int)sheet->fr.size()) return;
        const float w = (float)sheet->sz[frame].x * st.scale, h = (float)sheet->sz[frame].y * st.scale;
        if (uiLog) { char t[160]; snprintf(t, sizeof t, "quad 0x%x %d %.2f %.2f %.2f %.2f %d %d %d %d %s%s", id, frame, x, y, w, h, st.c.r, st.c.g, st.c.b, st.c.a, st.flip & 1 ? "h" : "", st.flip & 2 ? "v" : ""); uiLog->push_back(t); return; }
        float sx = 1, sy = 1; SDL_RenderGetScale(ren, &sx, &sy);
        const float x0 = std::round(x * sx), y0 = std::round(y * sy), x1 = std::round((x + w) * sx), y1 = std::round((y + h) * sy);
        const SDL_FRect d{(x0 + 0.01f) / sx, (y0 + 0.01f) / sy, (x1 - x0 + 0.01f) / sx, (y1 - y0 + 0.01f) / sy};
        SDL_SetTextureColorMod(sheet->tex, st.c.r, st.c.g, st.c.b); SDL_SetTextureAlphaMod(sheet->tex, st.c.a);
        SDL_RenderCopyExF(ren, sheet->tex, &sheet->fr[frame], &d, 0, nullptr, (SDL_RendererFlip)st.flip);
        SDL_SetTextureColorMod(sheet->tex, 255, 255, 255); SDL_SetTextureAlphaMod(sheet->tex, 255);
    }
    void retQuad(int id, int frame, float x, float y) { retQuad(id, frame, x, y, RetStyle{}); }
    void retPart(int id, int frame, float x, float y, int w) {   // the left w pixels of a frame (the filled part of a volume bar)
        Sheet* sheet = ret(id); if (!sheet || frame >= (int)sheet->fr.size() || w <= 0) return; const SDL_Rect all = sheet->fr[(size_t)frame];
        sheet->fr[(size_t)frame].w = std::min(all.w, w); const int full = std::exchange(sheet->sz[(size_t)frame].x, w); retQuad(id, frame, x, y); sheet->sz[(size_t)frame].x = full; sheet->fr[(size_t)frame] = all;
    }
    void retAnchored(int id, int frame, float x, float y, const RetStyle& st) { if (Sheet* sheet = ret(id)) if (frame >= 0 && frame < (int)sheet->off.size()) retQuad(id, frame, x + (float)sheet->off[frame].x * st.scale, y + (float)sheet->off[frame].y * st.scale, st); }   // Render::drawImage
    // Tiles put together from their pixels into one picture at its own size: nothing to join on the screen, whatever its size.
    struct RetPart { int frame, x, y, flip; };
    std::map<std::pair<int, int>, SDL_Texture*> retPictures;
    SDL_Texture* retPicture(int id, int key, int w, int h, const std::vector<RetPart>& parts) {
        const auto it = retPictures.find({id, key}); if (it != retPictures.end()) return it->second;
        SDL_Texture*& tex = retPictures[{id, key}]; tex = nullptr; SheetData data; if (!readSheet(retDir + "phone_ret/img_" + std::to_string(id), data, true) && !readSheet(retDir + "phone_ret_" + langDir(lang) + "/img_" + std::to_string(id), data, true) && !readSheet(retDir + "phone_ret_en/img_" + std::to_string(id), data, true)) return tex;
        std::vector<uint8_t> px((size_t)w * h * 4, 0);
        for (const RetPart& p : parts) {
            if (p.frame < 0 || p.frame >= (int)data.sheet.fr.size()) continue;
            const SDL_Rect& src = data.sheet.fr[(size_t)p.frame];
            for (int y = std::max(0, -p.y); y < src.h && p.y + y < h; ++y) for (int x = std::max(0, -p.x); x < src.w && p.x + x < w; ++x) {
                const uint8_t* from = &data.px[((size_t)(src.y + (p.flip & 2 ? src.h - 1 - y : y)) * data.sheet.w + src.x + (p.flip & 1 ? src.w - 1 - x : x)) * 4];
                uint8_t* to = &px[((size_t)(p.y + y) * w + p.x + x) * 4]; if (from[3] >= to[3]) memcpy(to, from, 4);
            }
        }
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h); if (!tex) return tex;
        SDL_UpdateTexture(tex, nullptr, px.data(), w * 4); SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND); drawlog::name(tex, data.name + "+" + std::to_string(key)); return tex;
    }
    SDL_Texture* retMapPicture(int id, int map) {
        const TileMap& m = retMaps[map]; if (!m.w) return nullptr; std::vector<RetPart> parts;
        if (!retPictures.count({id, -1 - map})) for (int r = 0; r < m.h; ++r) for (int c = 0; c < m.w; ++c) { const uint32_t v = m.cells[(size_t)(r * m.w + c)]; parts.push_back({(int)(v & 0x1fffffff), c * m.tw, r * m.th, (int)((v >> 30 & 1) | (v >> 28 & 2))}); }
        return retPicture(id, -1 - map, m.w * m.tw, m.h * m.th, parts);
    }
    void retTiles(int id, int map, float x, float y) {   // AppData::drawTilemap
        const TileMap& m = retMaps[map];
        if (!uiLog) { if (SDL_Texture* tex = retMapPicture(id, map)) { const SDL_FRect d{x, y, (float)(m.w * m.tw), (float)(m.h * m.th)}; SDL_RenderCopyF(ren, tex, nullptr, &d); } return; }
        for (int r = 0; r < m.h; ++r) for (int c = 0; c < m.w; ++c) {
            const float px = x + (float)(c * m.tw), py = y + (float)(r * m.th); if (px >= kPhW || py >= kPhH || px + (float)m.tw <= 0 || py + (float)m.th <= 0) continue;
            const uint32_t v = m.cells[(size_t)(r * m.w + c)]; RetStyle st; st.flip = (v >> 30 & 1) | (v >> 28 & 2); retQuad(id, (int)(v & 0x1fffffff), px, py, st);
        }
    }
    // BHLib_PrintString. font 0 = AppData +0x6d3c (slot 0; slot 1 and 0.55 as large in Japanese), font 2 = +0x480 (slot 2, Latin only). align 0 centred, 1 left, 2 right. maxW: a longer line is printed smaller.
    float retTextScale(int font) const { return font == 0 && lang == 5 ? 0.55f : 1.0f; }
    int retTextWidth(const Wide& s, size_t from, float k, int font) const { const bool ja = font == 0 && lang == 5; const auto& fw = retWidths[ja ? 1 : font]; int w = 0; for (size_t i = from; i < s.size() && s[i] != 10; ++i) { const int c = (int)s[i] - (ja ? 32 : 0); if (c >= 0 && c < (int)fw.size()) w += fw[(size_t)c]; } return (int)((float)w * k); }
    void retPrint(int font, const Wide& s, float x, float y, SDL_Color c, float scale, int align, float maxW = 0, bool middle = false) {   // middle: y is the line's centre
        const bool ja = font == 0 && lang == 5; Sheet* sheet = ret(ja ? 1 : font); const auto& fw = retWidths[ja ? 1 : font]; if (!sheet || sheet->box.size() < 92 || s.empty()) return;
        float k = scale * retTextScale(font); const float full = (float)retTextWidth(s, 0, k, font), lineH = (float)(int)((float)sheet->box[91].y * retTextScale(font));
        if (maxW > 0 && full > maxW) { const float fit = maxW / full; y += lineH * scale * (1 - fit) / 2; k *= fit; scale *= fit; }
        if (uiLog) { std::string t; for (uint16_t ch : s) { char b[8]; if (ch == 10) t += '|'; else if (ch < 128) t += (char)ch; else { snprintf(b, sizeof b, "<%x>", ch); t += b; } } char tail[120]; snprintf(tail, sizeof tail, " %.2f %.2f %d %d %d %d %.3f %d", x, y, c.r, c.g, c.b, c.a, scale, align); uiLog->push_back("text " + std::to_string(ja ? 1 : font) + " " + t + tail); return; }
        SDL_SetTextureColorMod(sheet->tex, c.r, c.g, c.b); SDL_SetTextureAlphaMod(sheet->tex, c.a);
        auto start = [&](size_t from) { const int w = retTextWidth(s, from, k, font); return align == 1 ? (int)x : (int)(x - (float)(align == 0 ? w / 2 : w)); };
        int cx = start(0), cy = (int)y; if (middle) cy = (int)((float)cy - lineH * scale * (ja ? 1.0f : 0.5f));
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == 10) { cy = (int)((float)cy + lineH * scale); cx = start(i + 1); continue; }
            const int g = (int)s[i] - (ja ? 32 : 0); if (g < 0 || g >= (int)sheet->fr.size() || g >= (int)fw.size()) continue;
            if (s[i] != 0x20) {
                const SDL_Point of = sheet->off[(size_t)g], sz = sheet->sz[(size_t)g];
                const int x0 = (int)((float)cx + (float)of.x * k), y0 = (int)((float)cy + (float)of.y * k), x1 = (int)((float)cx + (float)(of.x + sz.x) * k), y1 = (int)((float)cy + (float)(of.y + sz.y) * k);
                const SDL_Rect d{x0, y0, x1 - x0, y1 - y0}; if (d.w > 0 && d.h > 0) SDL_RenderCopy(ren, sheet->tex, &sheet->fr[(size_t)g], &d);
            }
            cx = (int)((float)cx + (float)fw[(size_t)g] * k);
        }
        SDL_SetTextureColorMod(sheet->tex, 255, 255, 255); SDL_SetTextureAlphaMod(sheet->tex, 255);
    }
    void retFill(float x, float y, float w, float h, SDL_Color c) {
        if (uiLog) { char t[120]; snprintf(t, sizeof t, "fill %.2f %.2f %.2f %.2f %d %d %d %d", x, y, w, h, c.r, c.g, c.b, c.a); uiLog->push_back(t); return; }
        const SDL_FRect d{x, y, w, h}; SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a); SDL_RenderFillRectF(ren, &d);
    }
    void retShade(float x, float y, float w, float h, int top, int bottom) {   // BHLib_RenderAlphaFilledRect: black from one strength at the top edge to another at the bottom edge
        if (uiLog) { char t[120]; snprintf(t, sizeof t, "alphafill %.2f %.2f %.2f %.2f %d %d", x, y, w, h, top, bottom); uiLog->push_back(t); return; }
        const SDL_Color a{0, 0, 0, (Uint8)top}, b{0, 0, 0, (Uint8)bottom}; const SDL_Vertex v[6] = {{{x, y}, a, {}}, {{x + w, y}, a, {}}, {{x, y + h}, b, {}}, {{x + w, y}, a, {}}, {{x + w, y + h}, b, {}}, {{x, y + h}, b, {}}};
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND); SDL_RenderGeometry(ren, nullptr, v, 6, nullptr, 0);
    }
    // ---- battles: images, layout, HUD and pause of iOS 1.1.2 (FourBattleGameScreen 0x20e74, TeamBattleGameScreen 0x401e4), called with the slots and layout offsets of HD 1.0
    std::vector<uint8_t> retLay; bool retLayLoaded = false;
    float retLayF(int off) {   // the Retina layout struct, by its own offsets
        if (!retLayLoaded) { retLayLoaded = true; if (FILE* f = fopen((retDir + "phone_ret/layout.bin").c_str(), "rb")) { retLay.resize(0x800); retLay.resize(fread(retLay.data(), 1, retLay.size(), f)); fclose(f); } }
        float v = 0; if (off >= 0 && off + 4 <= (int)retLay.size()) memcpy(&v, &retLay[(size_t)off], 4); return v;
    }
    static constexpr int retLayOffset(int hd) {   // HD 1.0 -> 1.1.2, found by lining up the two iPad tables
        if (hd == 0x10) return 0x14; if (hd == 0x14) return 0x10;
        return hd + (hd < 0x50 ? 0 : hd < 0x17c ? 4 : hd < 0x208 ? 0xc : hd < 0x308 ? 0x10 : hd < 0x49c ? 0x14 : hd < 0x590 ? 0x18 : hd < 0x6c4 ? 0x1c : 0x20);
    }
    bool retBattleReady() { if (!retReady()) return false; retLayF(0); if (retLay.size() < 0x7a0) return false; for (int id : {0x68, 0x69, 0x6a, 0x6d, 0x70, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x79, 0x85, 0x86, 0x91, 0x94, 0x95, 0x96}) if (!ret(id)) return false; return true; }
    void retBattleImage(int id, int frame, float x, float y, float scale, int alpha) {
        if (id == 0x6a) { if (frame >= 12) { id = 0x76; frame -= 10; } else if (frame >= 8) { id = 0x76; frame -= 8; } else id = 0x75; }
        else if (id == 0x87 && frame < 4) {   // the winner's band: one white picture in the player's colour
            static constexpr SDL_Color c[4] = {{0, 96, 179, 255}, {252, 178, 36, 255}, {236, 40, 36, 255}, {4, 166, 100, 255}};
            RetStyle st; st.c = c[frame & 3]; st.scale = scale; retAnchored(0x94, 0, x, y, st); return;
        }
        else if (id >= 0x5d && id <= 0x69) id += 0xb;
        else if (id == 0x87 || id == 0x88 || id == 0x89 || (id >= 0x90 && id <= 0x92)) id += 0xd;
        else if (id == 107 || id == 108 || id == 109) id = 0x77 + id - 107;
        else return;
        retImage(id, frame, x, y, 0, scale, alpha);
    }
    void retBattleHud(bool team, const Scoreboard& score, const int (&level)[4], int seconds, bool showScores) {
        if (uiLog) { retImage(0x73, 1, 56, 22, 0, 1); for (int k = 0; k < 9; ++k) retImage(0x73, 2, 56, 54.0f + 64.0f * (float)k, 0, 1); retImage(0x73, 3, 56, 614, 0, 1); }
        else {   // the bar's pieces overlap: one picture, so nothing joins on the screen
            std::vector<RetPart> parts{{1, 0, 0, 0}}; for (int k = 0; k < 9; ++k) parts.push_back({2, 0, 16 + 64 * k, 0}); parts.push_back({3, 0, 592, 0});
            if (SDL_Texture* bar = retPicture(0x73, 0, 76, 623, parts)) { const SDL_FRect d{17, 5, 76, 623}; SDL_RenderCopyF(ren, bar, nullptr, &d); }
        }
        retImage(0x73, 0, 30, 68, 0, 1);
        if (team) {
            for (int t = 0; t < 2; ++t) { retImage(0x70, 4 + t, 58, 228.0f + 200.0f * (float)t, 0, 1); if (level[2 + t] >= 0) retImage(0x73, 4, 58, 278.0f + 200.0f * (float)t, 0, 1, 222); }
            if (level[1] >= 0) retImage(0x73, 4, 58, 374, 0, 1, 222);
        } else for (int p = 0; p < 4; ++p) { retImage(0x70, p, 56, 180.0f + 112.0f * (float)p, 0, 1); if (level[p] >= 0) retImage(0x73, 4, 54, 158.0f + 112.0f * (float)p, 0, 1); }
        retImage(0x73, 5, 54, 600, 0, 1);
        const int mm = seconds / 60, ss = seconds % 60, digit[4] = {mm % 10, 10, ss / 10, ss % 10}; const float clockX[4] = {38, 54, 62, 78};   // clock2D 0x2095c
        for (int k = 0; k < 4; ++k) retImage(0x74, digit[k], clockX[k], 64, 0, 0.8f);
        if (!showScores) return;
        for (int p = 0; p < (team ? 2 : 4); ++p) {
            const int v = team ? score.team[p] : score.player[p], d[3] = {v / 100 % 10, v / 10 % 10, v % 10};
            for (int k = 0; k < 3; ++k) retImage(0x6a, d[k], (team ? 24.0f : 22.0f) + 34.0f * (float)k, team ? 228.0f + 200.0f * (float)p : 190.0f + 112.0f * (float)p, 0, 1);
        }
    }
    void retPauseBanner(float y, bool resume) {   // Render::drawPauseBanner 0x1a2cc about (480, y + 18); the chosen half is frame 2
        const bool ja = lang == 5;
        retImage(0x86, 0, 480, y - 137, 0, 1); retImage(0x86, 1, 480, y - 17, 0, 1); retImage(0x86, 2, 480, y + 124, 0, 1);
        retImage(0x85, 0, 470, y - 1, resume ? 1 : 0, 1);
        retImage(0x85, resume ? 2 : 1, 254, y - 31, 0, 1); retImage(0x85, resume ? 1 : 2, 686, y - 31, 1, 1);
        for (int k = 0; k < 2; ++k) retPrint(0, retText(0x1eb + k), k ? 718.0f : 228.0f, y - (ja ? 14.0f : 31.0f), {255, 255, 255, 255}, 1.6f, 0, 0, true);
    }
    void retBattlePause(bool team, const int (&wins)[4], int winPoint, int reach, int by, bool resume) {
        retFill(0, 0, kPhW, kPhH, {0, 0, 0, 0xc0}); retPauseBanner(243, resume);
        for (int p = 0; p < (team ? 2 : 4); ++p) {
            const float x = team ? 240.0f + 480.0f * (float)p : 120.0f + 240.0f * (float)p, y = team ? 594.0f : 564.0f; const int at = team ? 0x30c + winPoint * 0x14 + p * 0x64 : 0x19c + winPoint * 0x14;
            retImage(team ? 0x76 : 0x75, team ? p : 2 * p, x, y, 0, 1);
            for (int k = 0; k <= winPoint; ++k) retImage(0x68, team ? 4 + p : p, x + retLayF(retLayOffset(at + 4 * k)), y + (team ? 4.0f : -30.0f), 0, 1, k < wins[p] ? 255 : 0x22);
            if (reach >> p & 1) retImage(0x9e, 0, team ? x + retLayF(p ? 0x310 : 0x30c) : x + retLayF(0x20c), y + retLayF(team ? 0x314 : 0x210), 0, 1);
        }
        retImage(0x6d, by, 480, team ? 468.0f : 448.0f, 0, 1);
    }
    void retBegin() { if (uiLog) return; SDL_RenderSetLogicalSize(ren, kPhW, kPhH); SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren); }
    // ---- Puzzle (PuzzleGameScreen::render 0x11450, renderPuzzleHudRetina 0x49490, drawPuzzleResult 0x172f8, PuzzleStageDrawPriority 0x41144, drawTutorialDialog)
    bool retPuzzleReady() { if (!retBattleReady() || !retMaps[2].w) return false; for (int id : {0x5f, 0x67, 0x7f, 0x84, 0x8d, 0x8f, 0x92, 0x93, 0xa9, 0xab, 0xac}) if (!ret(id)) return false; return true; }
    void retFrame(int id, int x, int y, int w, int h, int alpha) {   // Render::drawFrame: phFrame's routine with the Retina tiles (0x7f..0x84, 0x7f)
        const int img = id == 6 ? 0x7f : 0x7f + id; const Sheet* sheet = ret(img); if (!sheet || sheet->box.empty()) return; const int t = sheet->box[0].x - 2; if (t <= 0) return;
        const int cols = w / t, px0 = x - ((t * cols) / 2 - t / 2);
        if (id != 0 && id != 6) { for (int c = 0; c < cols; ++c) retImage(img, c == 0 ? 0 : c == cols - 1 ? 2 : 1, (float)(px0 + t * c), (float)y, 0, 1, alpha); return; }
        const int rows = h / t; int py = y - ((t * rows) / 2 - t / 2);
        for (int r = 0; r < rows; ++r, py += t) for (int c = 0; c < cols; ++c) {
            const int left = r == 0 ? 7 : r == rows - 1 ? 5 : 6, middle = r == 0 ? 0 : r == rows - 1 ? 4 : 8, right = r == 0 ? 1 : r == rows - 1 ? 3 : 2;
            retImage(img, id == 6 && r == rows - 1 && c == cols - 2 ? 9 : c == 0 ? left : c == cols - 1 ? right : middle, (float)(px0 + t * c), (float)py, 0, 1, alpha);
        }
    }
    void retButton(float x, float y, const Wide& label, bool hi, int sparkle) {   // Render::drawButton
        retImage(0xab, hi ? 1 : 0, x, y, 0, 1); if (hi) retImage(0xac, sparkle, x - 200, y, 0, 1);
        retPrint(0, label, x, y + (lang == 5 ? 18.0f : 0.0f), {255, 255, 255, 255}, 1.5f, 0, 290, true);
    }
    void retTurned(int id, int frame, float x, float y, float scale, double degrees) {   // a picture turned about its middle
        const Sheet& sheet = *ret(id); const SDL_Point z = sheet.sz[(size_t)frame]; const SDL_FRect d{x - z.x * scale * 0.5f, y - z.y * scale * 0.5f, z.x * scale, z.y * scale};
        if (uiLog) { char t[160]; snprintf(t, sizeof t, "quad 0x%x %d %.2f %.2f %.2f %.2f 255 255 255 255 %.0f", id, frame, d.x, d.y, d.w, d.h, degrees); uiLog->push_back(t); return; }
        SDL_RenderCopyExF(ren, sheet.tex, &sheet.fr[(size_t)frame], &d, degrees, nullptr, SDL_FLIP_NONE);
    }
    void retNumber(int number, float x, float y, float spread, float scale) { retImage(0x91, number / 10 % 10, x - spread, y, 0, scale); retImage(0x91, number % 10, x + spread, y, 0, scale); }   // a stage number
    void retPuzzleHud(const int (&left)[4], int number, bool showStage) {   // left: the arrows still to place, down, left, up, right
        retImage(0x67, 0, 52, 80, 0, 1); glowPlate(2, 4, 5, 54, 53); glowPlate(0x20, 0, 6, 54, 132); retImage(0x73, 5, 58, 616, 0, 1); retImage(0x67, 2, 58, 202, 0, 1);
        for (int k = 0; k < 3; ++k) retImage(0x67, 3, 58, 266.0f + 64.0f * (float)k, 0, 1);
        retImage(0x67, 4, 58, 458, 0, 1); if (showStage) retImage(0x67, 1, 58, 522, 0, 0.8f);
        static constexpr double turn[4] = {180, 270, 0, 90}; float y = 224;
        for (int d = 0; d < 4; ++d) if (left[d] > 0) { glow(1, 3, 40, y, 0.8f); retTurned(0x5f, 0, 39, y - 1, 0.8f, turn[d]); retPrint(0, wide(std::to_string(left[d])), 88, y, {0, 0, 0, 255}, 1.2f, 0, 0, true); y += 72; }
        if (showStage) retNumber(number, 64, 564, 20, 0.5f);
    }
    void retName(const Wide& text, const std::string* other, float y, float width, float scale) {   // a name on its white frame; other = a set the phone game does not have, whose names may be Japanese
        retFrame(5, 480, (int)y, (int)width, 0, 255); if (lang == 5 && scale < 1) { scale = 1; y += 2; }   // the pause's name: Japanese at full size, 11 lower
        if (other) drawTitle(*other, 480, y, width - 60, scale, 0, 0, {0, 0, 0, 255}); else retPrint(0, text, 480, y + (lang == 5 ? 9.0f : 0.0f), {0, 0, 0, 255}, scale, 0, width - 30, true);
    }
    void retPuzzleIntro(const Wide& level, const std::string* group, int number, const Wide& name, const std::string* title) {   // shown for the first 119 passes
        retFill(0, 0, kPhW, kPhH, {0, 0, 0, 0xc0}); retName(level, group, 150, 300, 1); retImage(0x92, 0, 320, 310, 0, 1); retNumber(number, 640, 310, 38, 1); retName(name, title, 490, 600, 1);
    }
    void retLines(const Wide& text, float x, float middle, int width, float scale) {   // wrapped black lines about a middle height
        const bool ja = lang == 5; const auto lines = retWrap(text, 0, width, scale); const float high = (ja ? 23.0f : 32.0f) * scale; float y = middle - 0.5f * (float)lines.size() * high + (ja ? high : 0.5f * high);
        for (const Wide& line : lines) { retPrint(0, line, x, y, {0, 0, 0, 255}, scale, 0, 0, true); y += high; }
    }
    void retTutorial(const Wide& text, bool pressed, int sparkle) { retFrame(6, 510, 180, 730, 280, 200); retImage(0xa9, 8, 840, 390, 0, 0.8f); retLines(text, 520, 180, 620, 1.4f); retButton(510, 460, retText(0x1f3), pressed, sparkle); }
    void retPuzzleResult(const Wide& level, const std::string* group, int number, bool spare, bool tutorialEnd, bool tutorial, int choice, int sparkle) {
        retFill(0, 0, kPhW, kPhH, {0, 0, 0, 0xc0}); retName(level, group, 80, 420, 1); retTiles(0x8d, 2, 0, 145);
        retImage(0x92, 0, 256, 220, 0, 1); retImage(0x8f, 0, 768, 220, 0, lang == 5 ? 0.75f : 1); retNumber(number, 480, 220, 38, 1);
        if (spare && !tutorial) retImage(0x93, 0, 480, 340, 0, 1);
        if (tutorialEnd) {
            retFrame(0, 480, 420, 580, 160, 255); retLines(retText(0x209), 480, 420, 340, 1); retButton(480, 565, retText(0x1f4), choice == 1, sparkle); return;
        }
        retButton(480, 460, retText(0x1ea), choice == 0, sparkle); retButton(480, 560, retText(tutorial ? 0x1f4 : 0x1e9), choice == 1, sparkle);
    }
    // ---- Stage Challenge (renderChallengeHud 0x3b560, its start panel, drawChallengeClear, drawChallengeFailed 0x3b004, ChallengeGameScreen::render 0x3ca50)
    bool retChallengeReady() { if (!retPuzzleReady()) return false; for (int id : {0x6a, 0x73, 0x74, 0x7e, 0x80, 0x81, 0x82, 0x83, 0x8e, 0x90}) if (!ret(id)) return false; return true; }
    void retChallengeHud(int type, int own, int enemy, int seconds) {
        retImage(0x73, 1, 56, 22, 0, 1); for (int k = 0; k < 9; ++k) retImage(0x73, 2, 56, 54.0f + 64.0f * (float)k, 0, 1);
        retImage(0x73, 3, 56, 614, 0, 1); retImage(0x73, 0, 30, 68, 0, 1); retImage(0x73, 5, 54, 592, 0, 1);
        auto digits = [&](int v, float y) { v = std::clamp(v, 0, 999); retImage(0x6a, v / 100, 22, y, 0, 1); retImage(0x6a, v / 10 % 10, 56, y, 0, 1); retImage(0x6a, v % 10, 90, y, 0, 1); };
        if (type == 3) { retImage(0x7e, 1, 56, 200, 0, 1); digits(own, 188); }
        else if (type > 3) { retImage(0x7e, 2, 56, 180, 0, 1); digits(own, 196); retImage(0x7e, 0, 56, 292, 0, 1); digits(enemy, 308); }
        const int clock[4] = {std::min(9, seconds / 60), 10, seconds % 60 / 10, seconds % 10}; static constexpr float at[4] = {38, 54, 62, 78}; for (int k = 0; k < 4; ++k) retImage(0x74, clock[k], at[k], 64, 0, 0.8f);
    }
    int retChallengeTitle(int stage) const { static constexpr int first[6] = {0x1d3, 0x1d6, 0x1d9, 0x1db, 0x1de, 0x1e1}; return first[stage == 24 ? 5 : stage % 5]; }
    void retChallengeStart(int stage) {
        const bool ja = lang == 5; const SDL_Color blue{55, 55, 255, 255}, red{255, 55, 55, 255}; const float letterY = ja ? 196.0f : 180.0f;
        retFrame(0, 540, 280, 720, 480, 255); retFrame(4, 540, 120, 600, 0, 255);
        retPrint(0, retText(0x1d1), 540, ja ? 136.0f : 120.0f, blue, 1.4f, 0, 0, true); retPrint(0, retText(0x1d2), 460, ja ? 194.0f : 180.0f, red, 1.4f, 0, 0, true);
        if (stage == 24) retPrint(0, retText(0x1bf), 630, letterY, blue, 2, 0, 0, true);
        else { retPrint(0, Wide{(uint16_t)('A' + stage % 5)}, ja ? 610.0f : 600.0f, letterY, blue, 2, 0, 0, true); retPrint(0, Wide{(uint16_t)('1' + stage / 5)}, ja ? 670.0f : 660.0f, letterY, blue, 2, 0, 0, true); }
        const int first = retChallengeTitle(stage), type = stage == 24 ? 5 : stage % 5, lines = type == 2 ? 1 : type == 5 ? 3 : 2; retPrint(ja ? 0 : 2, retText(first), 540, 270, {0, 0, 0, 255}, 1.5f, 0, 0, true);
        for (int k = 0; k < lines; ++k) retPrint(0, retText(first + 1 + k), 540, lines == 1 ? 391.6f : lines == 2 ? 376.0f + 78.0f * (float)k : 350.0f + 52.0f * (float)k, red, 2.2f, 0, 0, true);
    }
    void retChallengeBanner(int stage, float y, bool success) {
        retFill(0, 0, kPhW, kPhH, {0, 0, 0, 0xc0}); retTiles(0x8d, 2, 0, y - 80); retImage(0x8e, 0, 192, y, 0, 1); retImage(success ? 0x8f : 0x90, 0, 768, y, 0, 1);
        if (stage == 24) retImage(0x91, 15, 480, y, 0, 1); else { retImage(0x91, 10 + stage % 5, 442, y, 0, 1); retImage(0x91, 1 + stage / 5, 518, y, 0, 1); }
    }
    void retChallengeClear(int stage, int seconds, int before, int choice, int sparkle) {
        retChallengeBanner(stage, 110, true); const int values[3] = {before, seconds, before + seconds}; const float drop = lang == 5 ? 10.0f : 0.0f;
        for (int r = 0; r < 3; ++r) {
            const int y = 240 + 65 * r, v = values[r]; if (r < 2) retFrame(2, 480, y, 730, 0, 255); else retFrame(3, 584, y, 520, 0, 255); retFrame(1, 740, y, 160, 0, 255);
            retPrint(0, retText(0x1e5 + r), r < 2 ? 400.0f : lang == 5 ? 501.0f : 510.0f, (float)y + drop, {255, 255, 255, 255}, 1, 0, 0, true);
            const char t[5] = {(char)('0' + std::min(9, v / 600)), (char)('0' + v / 60 % 10), ':', (char)('0' + v % 60 / 10), (char)('0' + v % 10)};
            for (int k = 0; k < 5; ++k) retPrint(0, Wide{(uint16_t)t[k]}, 726.0f + 14.0f * (float)k, (float)y + drop, {255, 255, 255, 255}, 1, 0, 0, true);
        }
        retButton(480, 470, retText(0x1ea), choice == 0, sparkle); retButton(480, 565, retText(0x1e9), choice == 1, sparkle);
    }
    void retChallengeFailed(int stage, int choice, int sparkle) { retChallengeBanner(stage, 180, false); retButton(480, 400, retText(0x1e8), choice == 0, sparkle); retButton(480, 520, retText(0x1e9), choice == 1, sparkle); }
    void retChallengePause(int stage, bool resume) {
        retFill(0, 0, kPhW, kPhH, {0, 0, 0, 0xc0}); retPauseBanner(399, resume); retFrame(5, 480, 100, 640, 0, 255);
        retPrint(0, retText(retChallengeTitle(stage)), 480, lang == 5 ? 117.0f : 100.0f, {0, 0, 0, 255}, 0.8f, 0, 0, true);
    }
    bool retTitleReady() { return retReady() && retMaps[6].w && ret(0xc) && ret(0xd) && ret(0xe) && ret(0xf); }
    void retTitle(double angle, bool prompt) {   // TitleScreen::render: the iPad's screen moved by (-32, -64); the rocket circles (421, 252)
        const double rad = angle * 0.0174533; retBegin(); retTiles(0xc, 6, -32, -64);
        const Sheet& rocket = *ret(0xf); const SDL_FRect at{(float)(421 + std::cos(rad) * 174 - rocket.sz[0].x * 0.5), (float)(252 + std::sin(rad) * 174 - rocket.sz[0].y * 0.5), (float)rocket.sz[0].x, (float)rocket.sz[0].y};
        if (uiLog) { char t[160]; snprintf(t, sizeof t, "quad 0xf 0 %.2f %.2f %.2f %.2f 255 255 255 255 ", at.x, at.y, at.w, at.h); uiLog->push_back(t); }
        else SDL_RenderCopyExF(ren, rocket.tex, &rocket.fr[0], &at, angle + 180, nullptr, SDL_FLIP_NONE);
        retQuad(0xd, 0, 176, 144); if (prompt) retQuad(0xe, 0, 336, 440);
    }
    void retFade(double timer) { if (timer > 0) retFill(0, 0, kPhW, kPhH, {0, 0, 0, (Uint8)(timer / 500000.0 * 255.0)}); }
    std::vector<Wide> retWrap(const Wide& s, int font, int maxW, float scale) const {   // BHLib_WrapText 0x6578
        const bool ja = font == 0 && lang == 5; const auto& fw = retWidths[ja ? 1 : font]; const float k = ja ? scale * 0.55f : scale; std::vector<Wide> out; size_t start = 0, i = 0; float acc = 0;
        while (i < s.size()) {
            if (s[i] == 10) { out.emplace_back(s.begin() + (long)start, s.begin() + (long)i); start = ++i; acc = 0; continue; }
            const int c = (int)s[i] - (ja ? 32 : 0); const float w = acc + (c >= 0 && c < (int)fw.size() ? (float)fw[(size_t)c] : 0.0f) * k;
            if (w <= (float)maxW || i == start) { acc = (float)(int)w; ++i; continue; }
            size_t cut = i - 1; while (cut > start && s[cut] != ' ') --cut;
            if (cut <= start) cut = i - 1;
            out.emplace_back(s.begin() + (long)start, s.begin() + (long)(cut + (s[cut] == ' ' ? 0 : 1))); start = i = cut + 1; acc = 0;
        }
        out.emplace_back(s.begin() + (long)start, s.end()); return out;
    }
    void retImage(int id, int frame, float x, float y, int flip, float scale, int alpha = 255) {   // Render::drawImage 0x18a8c: about the frame's anchor, a mirrored frame about the mirrored anchor
        const Sheet* sheet = ret(id); if (!sheet || frame < 0 || frame >= (int)sheet->off.size()) return;
        const SDL_Point of = sheet->off[(size_t)frame], sz = sheet->sz[(size_t)frame]; RetStyle st; st.flip = flip; st.scale = scale; st.c.a = (Uint8)alpha;
        retQuad(id, frame, (float)(int)(x + (float)(flip & 1 ? -of.x - sz.x : of.x) * scale), (float)(int)(y + (float)of.y * scale), st);
    }
    // Render::drawBubble 0x1a6c0 on the phone (layout global 2): 32-pixel tiles, the text's lines above (x, y); flags 1 = the hint's tail (0x11), 4 = tail on the other side.
    void retBubble(int x, int y, int width, const Wide& text, int flags, int tailFrame, int alpha = 255) {
        const Sheet *tiles = ret(0xa9), *hint = ret(0x11); if (!tiles || !hint || tiles->sz.size() < 9) return;
        const bool ja = lang == 5; const int tile = tiles->sz[0].x; const float fh = ja ? 23.0f : 32.0f, step = fh * 0.8f * (!ja ? 1.0f : flags & 2 ? 1.25f : 1.5f);
        const float tailH = flags & 1 ? (float)hint->sz[0].y : (float)tiles->sz[8].y * 0.6f, tailW = flags & 1 ? (float)hint->sz[0].x : (float)tiles->sz[8].x * 0.6f;
        const int top = (int)((float)y - tailH * 0.5f) - tile; const auto lines = retWrap(text, 0, width - 2 * tile, 0.8f); const int n = (int)lines.size();
        const int tall = (int)((float)n * step + (float)tile), rows = (tall + tile - 1) / tile, cols = (width + tile - 1) / tile;
        const int x0 = tile / 2 + x - tile * cols / 2, y0 = top + tile / 2 - rows * tile, tc = flags & 1 ? 7 : flags & 4 ? 5 : cols - 7; const bool other = flags & 5; float tx = 0, ty = 0;
        std::vector<RetPart> parts; const int left = x0 - tile / 2 - 2, above = y0 - tile / 2 - 2;
        auto put = [&](int c, int r, int frame, int flip) {
            const SDL_Point of = tiles->off[(size_t)frame], sz = tiles->sz[(size_t)frame]; const int px = x0 + c * tile - (flip & 1 ? 2 : 0) + (flip & 1 ? -of.x - sz.x : of.x), py = y0 + r * tile + of.y;
            RetStyle st; st.flip = flip; if (uiLog) retQuad(0xa9, frame, (float)px, (float)py, st); else parts.push_back({frame, px - left, py - above, flip});
        };
        for (int r = 0; r <= rows; ++r) for (int c = 0; c < cols; ++c) {
            const bool last = c == cols - 1;
            if (r == rows) {
                if (c == tc) { if (other) put(c, r, 7, 1); else { put(c, r, 6, 0); tx = (float)(x0 + (c + 1) * tile); ty = (float)(y0 + r * tile); } }
                else if (c == tc + 1) { if (other) { put(c, r, 6, 1); tx = (float)(x0 + (c - 1) * tile); ty = (float)(y0 + r * tile); } else put(c, r, 7, 0); }
            } else if (r == 0) put(c, r, c == 0 || last ? 0 : 2, last ? 1 : 0);
            else if (r == rows - 1) { if (c == tc) put(c, r, other ? 5 : 4, other ? 1 : 0); else if (c == tc + 1) put(c, r, other ? 4 : 5, other ? 1 : 0); else put(c, r, c == 0 || last ? 0 : 2, last ? 3 : 2); }
            else put(c, r, c == 0 || last ? 1 : 3, last ? 1 : 0);
        }
        if (!uiLog) if (SDL_Texture* tex = retPicture(0xa9, rows * 4096 + cols * 16 + (flags & 7), (cols + 1) * tile, (rows + 2) * tile, parts)) {
            const SDL_FRect d{(float)left, (float)above, (float)((cols + 1) * tile), (float)((rows + 2) * tile)}; SDL_SetTextureAlphaMod(tex, (Uint8)alpha); SDL_RenderCopyF(ren, tex, nullptr, &d);
        }
        float ly = (float)top - (float)n * fh - fh * 0.5f + (float)(tile / 2) - (ja && flags & 1 ? 5.0f : 0.0f);
        for (const Wide& line : lines) { retPrint(0, line, (float)x, ly, {16, 16, 112, (Uint8)alpha}, step / fh, 0, 0, true); ly += step; }
        if (flags & 1) retImage(0x11, tailFrame, (float)(int)((flags & 4 ? -tailW : 0.0f) - tailW) + tx, ty, flags & 4 ? 1 : 0, 1.0f, alpha);
        else retImage(0xa9, 8, (float)(flags & 4 ? -(int)(tailW * 0.5f) : (int)(tailW * 0.5f)) + tx, (float)(int)(tailH * 0.5f) + ty, flags & 4 ? 1 : 0, 0.6f, alpha);
    }
    // One bar of the Menu, Options and Help stairs (335 x 60): its label centred, and the running mouse beside the selected one. Labels of ours are Latin in every language.
    void retBar(int x, int y, const Wide& label, bool selected, int mascot, int alpha = 255, bool latin = false) {
        const bool ja = lang == 5 && !latin; RetStyle st; st.c.a = (Uint8)alpha; retQuad(0x12, selected ? 1 : 0, (float)x, (float)y, st);
        const float scale = ja ? 1.2f : 0.6667f, high = ja ? 23 * 1.2f : 64 * 0.6667f; retPrint(ja ? 0 : 2, label, (float)(x + 335 / 2), (float)y + (60 - high) * 0.5f, {255, 255, 255, (Uint8)alpha}, scale, 0, 300);
        if (const Sheet* m = selected ? ret(0x15) : nullptr) if (!m->sz.empty()) { const SDL_Point z = m->sz[(size_t)mascot % m->sz.size()]; retQuad(0x15, mascot % (int)m->sz.size(), (float)(x + 36 - z.x), (float)(y + (60 - z.y) / 2)); }
    }
    bool retPoint(const SDL_Event& e, int& px, int& py) {   // where a mouse or touch event is on the phone screen
        int x, y; if (e.type == SDL_MOUSEMOTION) { x = e.motion.x; y = e.motion.y; } else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) { if (e.button.button != SDL_BUTTON_LEFT) return false; x = e.button.x; y = e.button.y; } else return false;
        float lx, ly; SDL_RenderSetLogicalSize(ren, kPhW, kPhH); ccrWindowToLogical(ren, x, y, &lx, &ly); px = (int)lx; py = (int)ly; return true;
    }
    // The board preview of the select screens (slot 0xa1, 910 x 700: a 70-pixel cell with 35 to spare on each side), shown at 0.41.
    SDL_Texture* retPreview = nullptr; uint64_t retPreviewKey = 0;
    void drawRetPreview(const Stage& st, int floorColor, int wallColor) {
        const SDL_FRect d{546, 278, 908 * 0.41f, 698 * 0.41f};
        if (uiLog) { uiLog->push_back("preview"); return; }
        const FieldLayout field{35, 35, 70, 1.0f, {455, 350}}; const uint64_t key = boardKey(st, floorColor, wallColor, field) | 1;
        if (!retPreview) { retPreview = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, 910, 700); if (!retPreview) return; SDL_SetTextureBlendMode(retPreview, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(retPreview, SDL_ScaleModeLinear); retPreviewKey = 0; }
        if (key != retPreviewKey) {
            retPreviewKey = key; SDL_SetRenderTarget(ren, retPreview); SDL_SetRenderDrawColor(ren, 0, 0, 0, 0); SDL_RenderClear(ren);
            board(st, floorColor, wallColor, field); SDL_RenderSetViewport(ren, nullptr); SDL_SetRenderTarget(ren, nullptr); SDL_RenderSetLogicalSize(ren, kPhW, kPhH);
        }
        const SDL_Rect inside{1, 1, 908, 698}; SDL_RenderCopyF(ren, retPreview, &inside, &d);
    }
    // The scrolling list of both select screens (StageSelectScreen / ChallengeSelectScreen +0xa30.., class 6..9): a white window (38, 126) 422 x 256 whose middle row is the selected one.
    // Dragging moves it with the finger, letting go selects the row nearest the middle. handleInput 0xdc68 / 0x3d4ec.
    struct RetList {
        float scroll = 0; int dragY = 0; bool dragging = false;
        static bool inside(int px, int py) { return px >= 38 && px <= 460 && py >= 126 && py <= 382; }
        void press(int py) { dragY = py; dragging = true; }
        void drag(int py, int rows, float pitch) { if (!dragging) return; scroll = std::clamp(scroll + (float)(py - dragY), -(float)(rows - 1) * pitch, 0.0f); dragY = py; }
        int release(float pitch) { dragging = false; const int s = (int)scroll, p = (int)pitch; int at = std::abs(s / p); if ((float)std::abs(s % p) >= pitch / 2) ++at; return at; }
        void show(int row, float pitch) { scroll = (float)(int)(-(float)row * pitch); }
    };
    template <class Row, class Mark> void drawRetList(const RetList& list, int rows, float pitch, float markX, float markY, Row&& row, Mark&& mark) {   // row(i, y) prints one line, mark(i) = cleared
        retFill(38, 126, 422, 256, {255, 255, 255, 255});
        const SDL_Rect clip{38, 126, 422, 256}; if (!uiLog) SDL_RenderSetClipRect(ren, &clip);
        const float first = 254 - pitch / 2 + list.scroll;
        for (int i = 0; i < rows; ++i) { const float y = first + pitch * (float)i; if (!uiLog && (y < 126 - 70 || y > 382 + 10)) continue; if (mark(i)) retQuad(0x27, 4, markX, y + markY); row(i, y); }
        if (!uiLog) SDL_RenderSetClipRect(ren, nullptr);
        retShade(38, 126, 422, 128 - pitch / 2, 0x80, 0); retShade(38, 254 + pitch / 2, 422, 128 - pitch / 2, 0, 0x80);
    }
    // ---- Android phone layout (480 x 320 at 2x, centred; values traced from Android 1.15 with tools/oracle/android_challenge_panel_calls.py)
    static constexpr int kPhX = 0, kPhY = 0, kPhW = 960, kPhH = 640;   // the phone play screens have a canvas of their own (playCanvas), so 480x320 fills the display instead of sitting inside the tablet's 1024x768
    // Android 1.15 Core::settingsInit (0x2bd08), AR_ArrowDraw2D (0x289e4).
    static constexpr FieldLayout phoneField{kPhX + 2 * 61.0f, kPhY + 2 * 4.0f, 2 * 35.0f, 1.0f, {kPhW / 2.0f, kPhH / 2.0f}};
    static void playCanvas(SDL_Renderer* ren, const FieldLayout& field) { const bool phone = field.cell == phoneField.cell; SDL_RenderSetLogicalSize(ren, phone ? kPhW : GW, phone ? kPhH : GH); }
    void phImg(int id, int frame, float x, float y, float scale = 1.0f, int alpha = 255) {
        Sheet* sh = phoneImg(id); if (!sh || !sh->tex) return;
        SDL_SetTextureAlphaMod(sh->tex, (Uint8)alpha); blitJoined(*sh, frame, kPhX + 2.0f * x, kPhY + 2.0f * y, 2.0f * scale); SDL_SetTextureAlphaMod(sh->tex, 255);
    }
    std::vector<uint8_t> phFontW[2]; bool phFontLoaded = false;
    void phLoadFonts() {
        if (!phFontLoaded) { phFontLoaded = true; for (int k = 0; k < 2; k++) if (FILE* f = fopen((retDir + "phone_img/font" + (k ? "2" : "0") + "_widths.bin").c_str(), "rb")) { phFontW[k].resize(256); phFontW[k].resize(fread(phFontW[k].data(), 1, 256, f)); fclose(f); } }
    }
    void phText(const std::string& t, float x, float y, int r, int g, int b, int al, float scale, int fontNo = -1) {   // Render::printString, align 0 (centred), vcenter 1: font -1 = AppData +0x6c6c (slot 0, widths key 0x121), font 2 = +0x548 (slot 2, key 0x123)
        if (!phoneJa.empty() && t.size() == 1 && t[0] >= 32 && size_t(t[0] - 32) < phoneJaWidths.size() &&
            phJapanese({uint16_t(t[0])}, x, y, r, g, b, al, scale)) return;
        phLoadFonts();
        const int k = fontNo == 2 ? 1 : 0; Sheet* sh = phoneImg(k ? 2 : 0); if (!sh) return;
        printWith(*sh, phFontW[k], t, kPhX + 2.0f * x, kPhY + 2.0f * y, r, g, b, al, 2.0f * scale, 0, true);
    }
    // Android 1.15 BHLib_CreateFont (0x25490), GetStringPixelWidth (0x24440)
    // and PrintString (0x244e0). Truncate in phone pixels before scaling to the viewport.
    struct PhoneLine { size_t end; int width, advance; };
    PhoneLine phJapaneseLine(const std::vector<uint16_t>& codes, size_t start, float s) const {
        int sum = 0, advance = 0;
        while (start < codes.size() && codes[start] != 10) {
            int w = phoneJaWidths[codes[start++] - 32];
            sum += w;
            advance += int(w * s);
        }
        return {start, int(sum * s), advance};
    }
    bool phJapanese(const std::vector<uint16_t>& codes, float x, float y, int r, int g, int b, int al, float scale) {
        Sheet* sh = phoneImg(1);
        if (!sh || sh->box.size() <= 91) return false;
        for (auto c : codes) if (c != 10 && size_t(c - 32) >= sh->fr.size()) return false;
        const float s = scale * 0.55f, height = int(sh->box[91].y * 0.55f) * scale;
        int cy = int(int(y) - height);
        SDL_SetTextureColorMod(sh->tex, r, g, b);
        SDL_SetTextureAlphaMod(sh->tex, al);
        for (size_t start = 0; start < codes.size();) {
            const auto [end, width, advance] = phJapaneseLine(codes, start, s);
            int cx = int(x - (start ? width * 0.5f : float(width / 2)));
            for (size_t i = start; i < end; ++i) {
                const int frame = codes[i] - 32;
                if (frame) {
                    const auto off = sh->off[frame], sz = sh->sz[frame];
                    const int left = int(cx + off.x * s), top = int(cy + off.y * s);
                    const int right = int(cx + (off.x + sz.x) * s), bottom = int(cy + (off.y + sz.y) * s);
                    SDL_Rect dst{kPhX + 2 * left, kPhY + 2 * top, 2 * (right - left), 2 * (bottom - top)};
                    SDL_RenderCopy(ren, sh->tex, &sh->fr[frame], &dst);
                }
                cx = int(cx + phoneJaWidths[frame] * s);
            }
            cy = int(cy + height);
            start = end + 1;
        }
        SDL_SetTextureColorMod(sh->tex, 255, 255, 255);
        SDL_SetTextureAlphaMod(sh->tex, 255);
        return true;
    }
    void phRec(int rec, float x, float y, int r, int g, int b, int al, float scale, int fontNo = -1) {
        auto it = phoneJa.find(rec - 576);
        if (it != phoneJa.end() && phJapanese(it->second, x, y, r, g, b, al, scale)) return;
        phText(str(rec - 576), x, y, r, g, b, al, scale, fontNo);
    }
    void phFrame(int id, int x, int y, int w, int h, int alpha) {   // Render::drawFrame (Android 0x29520): the iPad routine with the image table at 0x63704 = 0x7f..0x84, 0x7f
        static const int img[7] = {0x7f, 0x80, 0x81, 0x82, 0x83, 0x84, 0x7f};
        if (id < 0 || id > 6) return;
        Sheet* sh = phoneImg(img[id]); if (!sh || sh->box.empty()) return;
        const int t = sh->box[0].x - 2; if (t <= 0) return;
        if (id == 0 || id == 6) {
            const int cols = w / t, rows = h / t, px0 = x - ((t * cols) / 2 - t / 2); int py = y - ((t * rows) / 2 - t / 2);
            for (int r = 0; r < rows; r++, py += t) {
                const int l = r == 0 ? 7 : r == rows - 1 ? 5 : 6, m = r == 0 ? 0 : r == rows - 1 ? 4 : 8, rt = r == 0 ? 1 : r == rows - 1 ? 3 : 2;
                int px = px0;
                for (int c = 0; c < cols; c++, px += t) phImg(img[id], (c == cols - 2 && id == 6 && r == rows - 1) ? 9 : c == 0 ? l : c == cols - 1 ? rt : m, (float)px, (float)py, 1.0f, alpha);
            }
        } else {
            const int n = w / t; int px = x - ((t * n) / 2 - t / 2);
            for (int c = 0; c < n; c++, px += t) phImg(img[id], c == 0 ? 0 : c == n - 1 ? 2 : 1, (float)px, (float)y, 1.0f, alpha);
        }
    }
    void phButton(float x, float y, int rec, bool hi, int sparkle) {   // Render::drawButton (0x2a678): image 0xab (1 = selected), sparkle 0xac 140 px left when selected, label white at 0.8
        phImg(0xab, hi ? 1 : 0, x, y);
        if (hi) phImg(0xac, sparkle, x - 140.0f, y);
        phRec(rec, x, phoneJa.empty() ? y : y + 9, 255, 255, 255, 255, 0.8f);
    }
    void phPauseBanner(bool conf) {   // Render::drawPauseBanner at (240, 200) on the phone (shared by Puzzle and Challenge)
        auto art = [&](Sheet& sheet, int frame, int x, int y, bool mirror = false) { blitFlip(sheet, frame, kPhX + 2 * x, kPhY + 2 * y, 2.0f, mirror); };
        art(phonePauseTitle, 0, 240, 200);
        art(phonePausePanel, 0, 235, 199, conf);
        art(phonePausePanel, conf ? 2 : 1, 129, 183);
        art(phonePausePanel, conf ? 1 : 2, 341, 183, true);
        const int height = 28;
        for (int i = 0; i < 2; ++i) {
            const std::string& t = str(217 + i);
            const int x = kPhX + 2 * (i == 0 ? 114 : 359);
            text(t, x - textWidth(t, height) / 2, kPhY + 2 * 183 - height / 2, height);
        }
    }
    void phShade() { fillRect(0, 0, GW, GH, 0, 0, 0, 0xc0); }   // BHLib_RenderFilledRect(0, 0, 480, 320, black, getAlphaRect() = 0xc0)
    void phBanner(int stage, float y, bool success) {   // banner helper 0x1fb88: strip 0x8d, badges 0x8e (left) and 0x8f clear / 0x90 failed (right), stage label 0x91 (letter 10 + stage % 5, number 1 + stage / 5; 15 alone for the last stage)
        phImg(0x8d, 0, 240, y); phImg(0x8e, 0, 96, y); phImg(success ? 0x8f : 0x90, 0, 384, y);
        if (stage == 24) phImg(0x91, 15, 240, y); else { phImg(0x91, 10 + stage % 5, 221, y); phImg(0x91, 1 + stage / 5, 259, y); }
    }
    void phStartChallenge(int stage) {   // intro node 0x1f49c (stage from the mode block +0x24)
        phFrame(0, 270, 140, 360, 240, 255); phFrame(4, 270, 60, 300, 0, 255);
        const bool ja = !phoneJa.empty();
        const float stageY = ja ? 99 : 90;
        phRec(767, 270, ja ? 69 : 60, 55, 55, 255, 255, 0.7f);
        // The Japanese pack repeats the full title here. Reserve one scaled space
        // before the stage code when the original anchors would overlap.
        int labelX = 230;
        auto label = phoneJa.find(768 - 576);
        if (label != phoneJa.end() && phoneJaWidths.size() > 'E' - 32) {
            const float s = 0.7f * 0.55f;
            const auto line = phJapaneseLine(label->second, 0, s);
            int stageLeft = 300 - int(phoneJaWidths['A' + stage % 5 - 32] * 0.55f) / 2;
            if (stage == 24) {
                auto end = phoneJa.find(749 - 576);
                if (end != phoneJa.end()) stageLeft = 315 - phJapaneseLine(end->second, 0, 0.55f).width / 2;
            }
            labelX = std::min(labelX, stageLeft - int(phoneJaWidths[0] * s) - line.advance + line.width / 2);
        }
        phRec(768, float(labelX), ja ? 97 : 90, 255, 55, 55, 255, 0.7f);
        if (stage != 24) {
            phText(std::string(1, (char)('A' + stage % 5)), 300, stageY, 55, 55, 255, 255, 1.0f);
            phText(std::string(1, (char)('1' + stage / 5)), 330, stageY, 55, 55, 255, 255, 1.0f);
        } else phRec(749, 315, stageY, 55, 55, 255, 255, 1.0f);
        const int t = stage == 24 ? 5 : stage % 5;
        static const int first[6] = {769, 772, 775, 777, 780, 783}, lines[6] = {2, 2, 1, 2, 2, 3};
        phRec(first[t], 270, 135, 0, 0, 0, 255, 0.75f, ja ? -1 : 2);
        static const float y1[1] = {195.8f}, y2[2] = {188, 227}, y3[3] = {175, 201, 227};
        const float* ys = lines[t] == 1 ? y1 : lines[t] == 2 ? y2 : y3;
        for (int k = 0; k < lines[t]; k++) phRec(first[t] + 1 + k, 270, ys[k], 255, 55, 55, 255, 1.1f);
    }
    void phTimeText(int sec, float x, float y) {   // MM:SS one character at a time, 14 apart, white at 0.8
        const int m = sec / 60, s = sec % 60; const char c[5] = {(char)('0' + std::min(9, m / 10)), (char)('0' + m % 10), ':', (char)('0' + s / 10), (char)('0' + s % 10)};
        for (int i = 0; i < 5; i++) phText(std::string(1, c[i]), x + 14.0f * i, y, 255, 255, 255, 255, 0.8f);
    }
    void phChallengeClear(int stage, int clearSec, int prevTotal, int sel, int sparkle) {   // clear panel (0x1fd44)
        phShade(); phBanner(stage, 50, true);
        const float ys[3] = {110, 148, 186}; const int vals[3] = {prevTotal, clearSec, prevTotal + clearSec};
        for (int r = 0; r < 3; r++) {
            if (r < 2) phFrame(2, 240, (int)ys[r], 360, 0, 255); else phFrame(3, 304, (int)ys[r], 250, 0, 255);
            phFrame(1, 360, (int)ys[r], 80, 0, 255);
            const float textY = ys[r] + (phoneJa.empty() ? 0 : 10);
            phRec(787 + r, r < 2 ? 200.0f : (phoneJa.empty() ? 270.0f : 261.0f), textY, 255, 255, 255, 255, 0.8f);
            phTimeText(vals[r], 332, textY);
        }
        phButton(240, 246, 792, sel == 0, sparkle);   // Next
        phButton(240, 291, 791, sel == 1, sparkle);   // Stage Select
    }
    // Puzzle's stage card (0x269fc) and clear screen (0x242cc), recorded with tools/oracle/android_puzzle_screens.py
    void phName(int rec, const std::string* other, int y, int width, float scale) {
        phFrame(5, 240, y, width, 0, 255);
        if (other) drawTitle(*other, kPhX + 480.0f, kPhY + 2.0f * (float)y, 2.0f * (float)width - 60, 2 * scale, 0, 0, {0, 0, 0, 255}); else phRec(rec, 240, (float)y + (phoneJa.empty() ? 0.0f : 9.0f), 0, 0, 0, 255, scale);
    }
    void phStageNumber(int number, float x, float y, float scale) {
        const Sheet* sh = phoneImg(0x91); if (!sh || sh->box.size() < 10) return; const float half = (float)sh->box[(size_t)(number / 10)].x * scale * 0.5f;
        phImg(0x91, number / 10, x - half, y, scale); phImg(0x91, number % 10, x + half, y, scale);
    }
    void phPuzzleCard(int level, const std::string* group, int number, int name, const std::string* title) {
        phShade(); phName(level, group, 50, 200, 0.82f); phImg(0x92, 0, 160, 120, 1.5f); phStageNumber(number, 320, 120, 1.5f); phName(name, title, 200, 360, 0.82f);
    }
    void phPuzzleResult(int level, const std::string* group, int number, bool spare, bool lesson, bool last, int choice, int sparkle) {
        phShade(); phName(level, group, 50, 320, 0.8f);
        phImg(0x8d, 0, 240, 120); phImg(0x92, 0, 96, 120); phImg(0x8f, 0, 384, 120); phStageNumber(number, 240, 120, 1);
        if (spare && !lesson) phImg(0x93, 0, 240, 180);
        if (!last) { phButton(240, 240, 792, choice == 0, sparkle); phButton(240, 285, lesson ? 802 : 791, choice == 1, sparkle); return; }
        phFrame(0, 240, 210, 400, 100, 255);
        phLines(823, 240, 210, 330, 0.8f);
        phButton(240, 285, 802, true, sparkle);
    }
    void phLines(int rec, float x, float middle, float width, float scale, int ink = 0) {   // black (or ink-grey) lines wrapped to a width, centred about a middle height
        if (auto it = phoneJa.find(rec - 576); it != phoneJa.end() && phoneImg(1) && phoneImg(1)->box.size() > 91) {
            const float s = scale * 0.55f, high = (float)int((float)phoneImg(1)->box[91].y * 0.55f) * scale; std::vector<std::vector<uint16_t>> lines(1); float at = 0;
            for (uint16_t c : it->second) { if (c == 10) { lines.emplace_back(); at = 0; continue; } const float w = c >= 32 && size_t(c - 32) < phoneJaWidths.size() ? phoneJaWidths[c - 32] * s : 0; if (at + w > width) { lines.emplace_back(); at = 0; } lines.back().push_back(c); at += w; }
            float y = middle - 0.5f * high * (float)lines.size() + high; for (const auto& line : lines) { phJapanese(line, x, y, ink, ink, ink, 255, scale); y += high; }
            return;
        }
        phLoadFonts(); const std::string& words = str(rec - 576); if (phFontW[0].size() < 256) return; std::vector<uint16_t> out; const int lines = wrapText(phFontW[0], words, out, 0x100, (int)width, scale);
        for (int k = 0; k < lines; ++k) { std::string line = words.substr(std::min(words.size(), (size_t)out[k]), (size_t)std::max(0, out[k + 1] - out[k] - 1)); phText(line, x, middle + 22.5f * scale * ((float)k - 0.5f * (float)(lines - 1)), ink, ink, ink, 255, scale); }
    }
    bool phTutorialReady() { for (int id : {0x84, 0xa9, 0xaa, 0xab, 0xac, 0}) if (!phoneImg(id)) return false; return !str(239).empty() && !str(253).empty(); }
    void phTutorial(int text, bool pressed, int sparkle) { phFrame(6, 270, 80, 400, 140, 200); phImg(0xa9, 8, 444, 182, 0.8f); phLines(576 + 239 + text - 0x1be, 280, 80, 340, 0.8f); phButton(270, 170, 801, pressed, sparkle); }   // PuzzleGameScreen::drawTutorialDialog 0x5f110 with the phone's layout numbers
    void phChallengeFailed(int stage, int sel, int sparkle) {   // failure node 0x20294
        phShade(); phBanner(stage, 100, false);
        phButton(240, 200, 790, sel == 0, sparkle);   // Try again
        phButton(240, 245, 791, sel == 1, sparkle);   // Stage Select
    }
    void drawIpadPauseBanner(bool conf) {   // Render::drawPauseBanner (0x1b63c) at (512, 400): Puzzle and Challenge (layout +0x65c / +0x660 = 512, 400)
        const float bx = 512.0f, by = 400.0f, sc = 2.0f;   // layout +0x520 = 400, +0x568 = 2.0
        blitFlip(hdPause, 0, bx, by, sc, false); blitFlip(hdPause, 1, bx - 10.0f, by - 2.0f, sc, conf);
        if (conf) { blitFlip(hdPause, 3, bx - 226.0f, by - 32.0f, sc, false); blitFlip(hdPause, 2, bx + 206.0f, by - 32.0f, sc, true); }
        else { blitFlip(hdPause, 2, bx - 226.0f, by - 32.0f, sc, false); blitFlip(hdPause, 3, bx + 206.0f, by - 32.0f, sc, true); }
        const std::string* t1 = hdString(0x1a9); const std::string* t2 = hdString(0x1aa);   // 'Resume', 'Quit'; y offset +10 because the device class is > 10 (CoreSettingsInit sets the global 0x172c10 = 1)
        if (t1) printString(*t1, bx - 252.0f, by - 40.0f + 10.0f, 255, 255, 255, 255, 1.6f, 0, true);
        if (t2) printString(*t2, bx + 238.0f, by - 40.0f + 10.0f, 255, 255, 255, 255, 1.6f, 0, true);
    }
    void hdChallengeFailed(int stage, int sel, int sparkle) {   // drawChallengeFailed (0x36f10): Try again / Stage Select
        hdShade(); hdChallengeBanner(stage, layF(0x6c8), false);
        hdDrawButton(layF(0x6cc), layF(0x6d0), hdString(0x1a6), sel == 0, sparkle);
        hdDrawButton(layF(0x6d4), layF(0x6d8), hdString(0x1a7), sel == 1, sparkle);
    }
    // Render::drawFrame ids 0 and 6 (HD 1.0 0x1a60c): nine-slice of image 0x73 (hd_115, 66 px cells, pitch 66 - 2), centred on (x, y); w and h are cut to whole tiles. Tiles: top row 7 0 1, middle 6 8 2, bottom 5 4 3; id 6 draws tile 9 (the speech tail) in the second-to-last bottom column. The sixth argument is unused by the original.
    void drawFrame6(int x, int y, int w, int h, bool tail = true) {
        const int t = 64; const int cols = w / t, rows = h / t; if (cols < 1 || rows < 1 || hdFrame73.fr.size() < 10) return;
        int py = y - (t * rows / 2 - t / 2);
        for (int r = 0; r < rows; r++, py += t) {
            const int l = r == 0 ? 7 : r == rows - 1 ? 5 : 6, rt = r == 0 ? 1 : r == rows - 1 ? 3 : 2, m = r == 0 ? 0 : r == rows - 1 ? 4 : 8;
            int px = x - (t * cols / 2 - t / 2);
            for (int c = 0; c < cols; c++, px += t) {
                const int f = (tail && r == rows - 1 && c == cols - 2) ? 9 : c == 0 ? l : c == cols - 1 ? rt : m;
                blit(hdFrame73, f, (float)px, (float)py); } } }
    void drawFrame5(int x, int y, int width) { const int t = 56; int n = width / t; int px = x - (t * n / 2 - t / 2); for (int i = 0; i < n; i++, px += t) blit(hdFrame78, i == 0 ? 0 : i == n - 1 ? 2 : 1, (float)px, (float)y); }
    bool useDcCursors() {
        return dcCursors.tex && dcCursors.fr.size() == 4 && (!cur.tex || dcLook);
    }
    void dcCursorAt(Sheet& sheet, float x, float y, int player, float size) {
        const SDL_FRect dst{x - size / 2, y - size / 2, size, size};
        SDL_RenderCopyF(ren, sheet.tex, &sheet.fr[player], &dst);
    }
    void drawDcBattlePadCursor(float x, float y, int player, int ticks) {
        if (!useDcCursors()) {
            cursorAt(x, y, player, ticks, false, dcBattleField.scale());
            return;
        }
        const float phase = dcBattleCursorAngle(player, ticks) * (6.283185307f / 65536.0f);
        const float half = 32.0f * (1.0f + 0.1f * std::sin(phase));
        dcCursorAt(dcCursors, x + half, y + half, player, 2 * half);
    }
    bool bracketStill = false;
    void cursorAt(float x, float y, int player, int ticks, bool bracket = false, float fieldScale = 1.0f) {
        int ang = dcBattleCursorAngle(player, ticks);
        float phase = (bracket ? 2.0f : 1.0f) * ang * 6.283185307f / 65536.0f;
        const float scale = fieldScale * (1.0f + (bracket ? (bracketStill ? 0.0f : 0.075f) : 0.1f) * std::sin(phase));   // 0x8c01480c: the bracket's njScale pulse is skipped when the cell word has any of 0xF00 (the dimmed bracket)
        if (!bracket && useDcCursors()) {
            // newk1..4 point from the texture's top-left corner. MouseAim's
            // coordinates are the active point used to select the board cell.
            const float size = CELL * scale;
            dcCursorAt(dcCursors, x + size / 2, y + size / 2, player, size);
        }
        else if (bracket && useDcCursors() && dcCursorBracket.tex)
            dcCursorAt(dcCursorBracket, x, y, 0, CELL * scale);
        else blit(cur, bracket ? 4 : player & 3, x, y, scale);
    }
    // Corner brackets are drawn by board() between the floor and the walls: in Flycast (Challenge frame 2500) the walls hide parts of the bracket.
    struct QueuedBracket { int cx, cy, player, ticks; bool dim; int dimTicks; };
    std::vector<QueuedBracket> queuedBrackets;
    void queueBracket(int cx, int cy, int player, int ticks, bool dim = false, int dimOffset = 0) { queuedBrackets.push_back({cx, cy, player, ticks, dim, ticks + dimOffset}); }   // dimOffset: the grey pulse's own phase (Puzzle), the size pulse keeps ticks
    // Battle cursor draw 0x8c0146e6: on a cell whose word has any of 0xF00 (rocket, generator, hole, arrow) the bracket's vertex colour is alpha 0xc0 and grey
    // 0x80 + trunc(16 * sin((task+32) >> 2)), task+32 = (player << 14) + 0x1000 per pass (update 0x8c0145ee); otherwise opaque white. Flycast 3100: 0x80/0x86/0x8b/0x8e for players 0-3.
    void flushBrackets(FieldLayout field) {
        auto q = std::move(queuedBrackets); queuedBrackets.clear();
        if (!q.empty()) models3d.flushBatch(ren);
        for (const auto& b : q) {
            SDL_Texture* t = useDcCursors() && dcCursorBracket.tex ? dcCursorBracket.tex : nullptr;
            if (b.dim && t) {
                const int ang = (b.player << 14) + 0x1000 * b.dimTicks;
                const int grey = 0x80 + (int)(16.0f * std::sin(((ang >> 2) & 0xffff) * (6.283185307f / 65536.0f)));
                SDL_SetTextureColorMod(t, (Uint8)grey, (Uint8)grey, (Uint8)grey); SDL_SetTextureAlphaMod(t, 0xc0);
            }
            bracketStill = b.dim && t; cursor(b.cx, b.cy, b.player, b.ticks, true, field); bracketStill = false;
            if (b.dim && t) { SDL_SetTextureColorMod(t, 255, 255, 255); SDL_SetTextureAlphaMod(t, 255); }
        }
    }
    void cursor(int cx, int cy, int player, int ticks, bool bracket = false, FieldLayout field = {}) {
        cursorAt(field.x(cx + 0.5f), field.y(cy + 0.5f), player, ticks, bracket, field.scale());
    }
    void mouseCursorAt(float x, float y, int player, int ticks, float fieldScale) {
        if (useDcCursors()) { cursorAt(x, y, player, ticks, false, fieldScale); return; }
        const int frame = player & 3;
        if (frame >= (int)cur.fr.size()) return;
        const float phase = ((player << 14) + 0x1000 * ticks) * 6.283185307f / 65536.0f;
        float scale = fieldScale * (1.0f + 0.1f * std::sin(phase));
        if (frame < (int)cur.fit.size()) scale *= cur.fit[frame];
        // The mobile frame table centers the graphic (-33,-33). For mouse
        // input its top-left arrow tip must follow MouseAim, as the DC art does.
        blit(cur, frame, x - cur.off[frame].x * scale, y - cur.off[frame].y * scale,
             fieldScale * (1.0f + 0.1f * std::sin(phase)));
    }
    void cursorGhost(float x, float y, int player, Uint8 opacity, float cell) {
        SDL_SetTextureAlphaMod(dcCursorTrail.tex, opacity);
        dcCursorAt(dcCursorTrail, x, y, player, cell);
        SDL_SetTextureAlphaMod(dcCursorTrail.tex, 255);
    }
    // Turn animation exactly as the original (Core::adjustAngle/diffAngle, entity fields +0x20 current angle, +0x24 target = heading << 14, +0x28 step = int(speed * 32768 / 12)):
    // the sprite sheets are 32-angle turntables, frame = angle >> 11. Called once per simulation tick.
    std::vector<int> angs, fallPose; std::vector<int8_t> customFace; std::vector<float> cphase, cphasePrev; uint32_t cphaseSampleTime = UINT32_MAX; int gtime = 0;   // cat walk phase (+0.45 per tick, wraps at 20.0: FUN_00028ffc), global tick for the mouse walk frame (TI_GetGlobalTime mod 11: FUN_000353e0)
    // Per-entity draw state is indexed by Sim::ents and must start empty with every new board; a stale entry gives a new entity the previous
    // occupant's facing (it then turns toward its real heading while already moving) or walk phase / held pose.
    void resetEntityAnim() { angs.clear(); fallPose.clear(); customFace.clear(); cphase.clear(); cphasePrev.clear(); cphaseSampleTime = UINT32_MAX; }
    void stepCatWalk(const Sim& sim) {
        while (cphase.size() < sim.ents.size()) {
            cphase.push_back(0.0f);   // CatControl's +0x30 starts at zero; CatWalkExe 0x8c0113f0 advances it on the first eligible task pass
            cphasePrev.push_back(cphase.back());
        }
        if (cphaseSampleTime != globalTime) {
            for (size_t i = 0; i < cphase.size(); ++i) cphasePrev[i] = std::max(0.0f, cphase[i]);
            cphaseSampleTime = globalTime;   // snapshot once per display task pass, even if Dash runs two simulation passes
        }
        for (size_t i = 0; i < sim.ents.size(); i++) {
            const Entity& e = sim.ents[i];
            if ((e.mouse && e.type != MouseKitten) || !e.alive || e.catRespawned) continue;
            const bool dcCat = useModels3d();
            // CatWalkExe still reaches its +0x30 phase update at 0x8c01170c when movement/collision registration is absent.
            // Keep the old registration hold for the mobile fallback, whose scale/phase mapping is separate.
            if (!dcCat && e.catWalkScale >= 0.0f && !e.reg) continue;
            // Rocket entry swaps callbacks at 0x8c011552; hole entry does the same at 0x8c0115c0.
            // Both Dreamcast callbacks bypass the +0x30 phase increment; hole-fallen cats are already excluded above.
            if (dcCat && e.rocketIn) continue;
            cphase[i] += dcCat ? 0.25f : 0.45f;
            if (cphase[i] >= (dcCat ? 24.0f : 20.0f)) cphase[i] -= dcCat ? 24.0f : 20.0f;
        }
    }
    // The walk phase to draw: between the last two task passes. While the cat task is frozen (roulette spin, round end) no pass ran on the latest tick, so the
    // held pose is drawn as it is; interpolating it would swing the cat between its last two poses on every displayed frame.
    float drawnCatPhase(size_t i, float alpha) const {
        const float current = i < cphase.size() ? std::max(0.0f, cphase[i]) : 0.0f;
        const bool stepped = globalTime - cphaseSampleTime <= 1u;   // globalTime advances after each tick
        if (!stepped || i >= cphasePrev.size()) return std::fmod(current, 24.0f);
        return interpolateLoopPhase(std::max(0.0f, cphasePrev[i]), current, alpha, 24.0f);
    }
    void stepAngles(const Sim& sim, bool effectsOnly = false) {
        if (!effectsOnly) {
            gtime++; stepCatWalk(sim);
        }
        while (angs.size() < sim.ents.size()) angs.push_back(sim.ents[angs.size()].heading << 14);
        for (size_t i = 0; i < sim.ents.size(); i++) {
            const Entity& e = sim.ents[i];
            if (e.fallingInHole()) {
                if (e.drawsHoleFall() && sim.now > e.catHoleFallTick) angs[i] = (angs[i] + 0x1000) & 0xffff;
            } else if (e.rocketIn) {
                const float entryScale = e.catWalkScale < 0.0f ? 1.0f : e.catWalkScale;
                if (e.rocketCounter > 0.0f && e.rocketCounter < entryScale) angs[i] += 0x1000;
            } else if (!effectsOnly) {
                if (e.catRespawned) angs[i] = ((e.heading << 14) + 0x1000) & 0xffff;
                else angs[i] = stepAngle(angs[i], e.heading, e.mouse && e.type != MouseGolden3 ? sim.mouseSpeed : sim.catSpeed);
            }
        }
    }
    struct FieldObject {
        int depth;
        float x, z;
        size_t index;
        bool rocket;
        bool ghost = false, flying = false;
        int lift = 0;   // Mobile looks: 1 the rocket climbing out of an open dome, 2 one of its smoke puffs (index: its height when it was born)
    };
    std::vector<FieldObject> fieldObjects;
    struct PendingMarker { const Model3D* model; SDL_FPoint centre; float size; };
    std::vector<PendingMarker> pendingMarkers;
    struct FieldMarker { float x, y; int frame; }; std::vector<FieldMarker> fieldMarkers;   // the same signs as pictures, over the mobile games' characters
    void flushMarkers(const FieldLayout& field) {
        for (const auto& m : fieldMarkers) fieldImage(110, m.frame, m.x, m.y, 0, fieldImageScale(field));
        fieldMarkers.clear();
        for (const auto& m : pendingMarkers) models3d.drawMarkerQuad(ren, *m.model, m.centre, m.size, 6.75f); pendingMarkers.clear(); }
    // Dreamcast 3D characters (docs/dreamcast_models.md): the basic mouse plays its eight keyframes by the low three bits of the shared clock (0x8c019b0c writes them, 0x8c019e26 draws the frame
    // directly); the cat advances its 24-frame morph by 0.25 per task pass and wraps at 24 (0x8c01170c..1730). Matched original-loop cat-pose parity remains open. Orientation: heading << 14 turns the model about Y.
    bool draw3dCharacter(const Entity& en, size_t i, int ang, float x, float z,
                         int mouseFrame, float cell, float fallScale = 1.0f, float height = 0.0f, float poseAlpha = 1.0f) {   // fallScale: the hole-fall draw 0x8c01946c passes the task's +44 to the mouse draw as its scale
        // Mouse dispatcher 0x8c019e26: normal kind 1/2 use motions 0x8c09661c/0x8c0963d0 (kind 2 also remaps MOUSE_TEX slots 1->4 and 2->3); Chao style uses dedicated gold/roulette trees and motions, while Pian style selects pian0..7 for types 0..2. Gameplay supplies frames 0..7.
        static const int kind2Remap[10] = {0, 4, 3, 3, 4, 5, 6, 7, 8, 9};
        const int costume = en.mouse && en.type >= 0 && en.type <= 2 ? dcCharacterStyle() : 0;
        const Model3D* m = en.mouse ? models3d.find(dcMouseModelName(en.type, mouseFrame, costume)) : models3d.find("cat");
        if (en.mouse && costume && !m) m = models3d.find(dcMouseModelName(en.type, mouseFrame));
        const bool specialMouse = en.mouse && (en.type == 1 || en.type == 2);
        if (!m) return false;
        // Exact transform, light and scale read from the real PowerVR vertices (docs/dreamcast_models.md, 2026-11-17): scale 1.0 model unit per world unit, yaw -angle, tilt -45 about X,
        // translate z 3.0 (mouse) or 2.5 (cat), perspective 218 / (218 - height). Cat cadence/wrap and adjacent-frame blend are source-derived; matched original-loop pose parity remains open.
        const float turn = (float)(ang & 0xffff) * (360.0f / 65536.0f);
        static const float mouseLight[3] = {0.00913053f, 0.79143601f, 0.11638579f}, catLight[3] = {0.0f, 0.5f, -0.25f};   // cat parts use the shared Dreamcast light; the cat strip intensities in local/hd5/p_02390.state confirm 0.3 + max(0, 0.5*ny - 0.25*nz)
        float phase = 0.0f; int frame = -1;
        if (!en.mouse) {
            phase = drawnCatPhase(i, poseAlpha);
            frame = static_cast<int>(phase) % 24; phase -= std::floor(phase);
        }
        else if (en.type == 1 || en.type == 2) frame = mouseFrame & 7;
        const bool costumed = en.mouse && costume && m == models3d.find(dcMouseModelName(en.type, mouseFrame, costume));   // dispatcher 0x8c019e26 styles 1 and 2: njScale(1.3, 1.3, 1.3) (vector 0x8c0b4c18) before the selected costume model
        if (!hideCharacters) models3d.drawDcCharacter(ren, *m, {x, z}, {GW / 2.0f, GH / 2.0f}, cell / 15.0f, -turn, en.mouse ? 3.0f : 2.5f, en.mouse ? mouseLight : catLight, frame, phase, en.mouse ? 1 : 0, costumed ? (costume == 1 ? 0x30u : 0x51u) : (en.mouse ? 1u : 2u),   /* costume materials whose textures carry alpha are blended: Chao c_chao03/c_chao08 (slots 4, 5), Pian chu_p01/p05/p07 (0, 4, 6); Flycast puzzle01_chao/pian 2.35/3.17 -> 2.08/2.48 */ en.type == 2 && !costumed ? kind2Remap : nullptr, (en.mouse && !specialMouse) ? 178.0f / 255.0f : 1.0f, height, (costumed ? 1.3f : 1.0f) * fallScale);   // (njScale after the lift: only the model is scaled) second list in the real stream: the mouse's eyes (material 0, c_mouse01) and the cat's arms and body (material 1, tex 16385); drawn after everything opaque

        // FUN_8c056e1e -> FUN_8c056d00: type 1 (golden) and type 2 (roulette) mice carry a 13.5-unit marker quad (texture 46 + 3 * kind of the CHALLENGECLEAR list: plus50, hatena) at
        // (x, height 9.5, z - 10), RotateY(0x8000); perspective 218 / (218 - 9.5) as for the crown.
        if (en.mouse && (en.type == 1 || en.type == 2))
            if (const Model3D* marker = models3d.find(en.type == 2 ? "marker_hatena" : "marker_plus50")) {
                constexpr float persp = 218.0f / (218.0f - 9.5f);
                const float ppu = cell / 15.0f, cx = GW / 2.0f, cy = GH / 2.0f;
                const SDL_FPoint centre{cx + (x - cx) * persp, cy + ((z - 10.0f * ppu) - cy) * persp};
                pendingMarkers.push_back({marker, centre, 13.5f * ppu * persp});   // submitted after the cursor trails and before the cursor arrows (Flycast frame 3550)
            }
        return true;
    }
    // The session's random stream for battles. Dreamcast: the Title set-up 0x8c0264d2 calls srand(day + hour * 0x10 + minute * 0x100 + second * 0x1000); mobile: BHLib_SeedRNG(CFAbsoluteTimeGetCurrent())
    // at launch. Neither seeds again for a match or a round. Not live in headless runs and with a seed on the command line: those stay repeatable.
    struct BattleRandom {
        bool live = false; ccr::Rng dreamcast, mobile;
        void title() {
            const time_t now = time(nullptr); const tm* t = localtime(&now);
            if (t) dreamcast.seedDreamcast((uint32_t)(t->tm_mday + t->tm_hour * 0x10 + t->tm_min * 0x100 + t->tm_sec * 0x1000));
            if (!live) mobile.seedWith((uint32_t)(now - 978307200));   // CFAbsoluteTime counts from 2001-01-01
            live = true;
        }
    } battleRandom;
    int mousePoseOverride = -1;   // a mode's own pose clock (Puzzle: 0x8c019b0c stores global clock & 7, reset by 0x8c016cc0 at stage setup, frozen while paused)
    void drawFieldObjects(const Sim& sim, std::vector<std::pair<float, float>>& prev,
                          float alpha, const float* puku = nullptr, FieldLayout field = {},
                          bool dcProjection = false, int soloRocket = 0,
                          const std::array<DcRocketLid, kCols * kRows>* launchLids = nullptr, int launchAge = -1,
                          const int* partnerLid = nullptr, float soloPulse = 1.0f) {   // soloPulse: the dome scale when puku is null (Puzzle: rocket pulse slot 0)   // partnerLid[i]: the lid whose colour fills the dome's other half (Team Battle and Challenge domes are two lids in two colours: docs/layers.md)
        // The Dreamcast resets the clock on stage load and samples it before advancing the task loop.
        static const int mouseFrameOverride = getenv("CCR_MOUSE_FRAME") ? atoi(getenv("CCR_MOUSE_FRAME")) : -1;   // headless comparison: force the keyframe the real frame showed
        const int mouseFrame = mouseFrameOverride >= 0 ? mouseFrameOverride & 7 : dcMouseFrameForDraw(dcProjection, mousePoseOverride, globalTime, sim.now);
        fieldObjects.clear();
        pendingMarkers.clear(); fieldMarkers.clear();
        auto rocket = [&](int x, int y, int player) {
            float z = (y + 0.5f) * kCell;
            fieldObjects.push_back({static_cast<int>(z), (x + 0.5f) * kCell, z,
                                    static_cast<size_t>(player), true});
            const DcRocketLid* lid = launchLids && !dcProjection ? &(*launchLids)[y * kCols + x] : nullptr;
            if (!lid || lid->parked || lid->age < 1) return;   // RO_GoGoRocketExec and CreateRocetSmokeGame (iPad 0x1765c, 0x16d28): one unit up a tick to 200, a puff every eighth tick of the game's clock
            const float px = (x + 0.5f) * kCell;
            if (lid->age <= 200) fieldObjects.push_back({std::max(-64, (int)(z + (float)lid->age)), px, z, static_cast<size_t>(player), false, false, false, 1});
            for (int born : lid->puffs) if (lid->age > born) fieldObjects.push_back({std::max(-64, (int)(z + (float)(born - 1) - 1.0f)), px, z, static_cast<size_t>(born), false, false, false, 2});
        };
        if (puku) {
            for (int p = 0; p < 4; ++p) { const int x = sim.rocketPos[p][0], y = sim.rocketPos[p][1]; if ((sim.coll[y][x] & kRocket) && sim.rocketOwner[y][x] == p) rocket(x, y, p); }   // some Challenge boards have fewer than four
        } else {
            for (int y = 0; y < kRows; ++y)
                for (int x = 0; x < kCols; ++x)
                    if (sim.coll[y][x] & kRocket) rocket(x, y, dcProjection ? soloRocket : 0);   // Dreamcast domes: Puzzle's single rocket is the blue lid, Challenge A1 uses the same blue lid (Flycast frames 2390/2500)
        }

        while (prev.size() < sim.ents.size()) prev.push_back({sim.ents[prev.size()].x, sim.ents[prev.size()].z});
        size_t ghostIndex = 0;
        for (size_t i = 0; i <= sim.ents.size(); ++i) {
            while (ghostIndex < sim.effects.size() && sim.effects[ghostIndex].submission == i) {
                const auto& ghost = sim.effects[ghostIndex];
                if (ghost.age > 0)
                    fieldObjects.push_back({std::max(-64, static_cast<int>(ghost.z)), ghost.x, ghost.z,
                                            ghostIndex, false, true});
                ++ghostIndex;
            }
            if (i == sim.ents.size()) break;
            const Entity& en = sim.ents[i];
            if (en.drawsHoleFall() || en.drawsRocketEntry()) {
                fieldObjects.push_back({std::max(-64, static_cast<int>(en.z)), en.x, en.z, i, false});
                continue;
            }
            if (!en.alive || en.done || en.rocketIn) continue;
            float x = prev[i].first + (en.x - prev[i].first) * alpha;
            float z = prev[i].second + (en.z - prev[i].second) * alpha;
            if (en.catRespawned || std::fabs(en.x - prev[i].first) > 100 || std::fabs(en.z - prev[i].second) > 100) { x = en.x; z = en.z; }
            fieldObjects.push_back({static_cast<int>(en.z), x, z, i, false});
        }

        for (size_t i = 0; i < sim.signs.size(); ++i) if (sim.signs[i].kind == FieldSign::FlyingCat && sim.signs[i].started())
            fieldObjects.push_back({std::max(-64, static_cast<int>(sim.signs[i].z)), sim.signs[i].x, sim.signs[i].z, i, false, false, true});

        // HD 1.0 adds these sprites to the same render list using truncated
        // world Z. Equal-depth sprites keep their submission order.
        std::stable_sort(fieldObjects.begin(), fieldObjects.end(),
                         [](const FieldObject& a, const FieldObject& b) { return a.depth < b.depth; });
        for (const FieldObject& object : fieldObjects) {
            const float x = field.x(object.x / kCell), z = field.y(object.z / kCell);
            size_t i = object.index;
            if (hideCharacters && object.ghost) continue;
            if (object.lift) {   // the pictures of RO_GoGoRocket and RocketSmoke (core of rocket_launch.hpp, compared with the iPad's by tools/rocket_launch_diff.py)
                const DcRocketLid& lid = (*launchLids)[(size_t)((int)(object.z / kCell) * kCols + (int)(object.x / kCell))]; const float unit = fieldImageScale(field);
                RocketSmoke puff; puff.height = (float)i - 1.0f; puff.tickCount = lid.age - (int)i - 1;
                const RocketLaunchImage im = object.lift == 1 ? rocketLaunchImage((int)i, partnerLid && partnerLid[i] >= 0, 0, 0, (float)lid.age, 1, 0, 0) : rocketSmokeImage(0, 0, puff, 1, 0, 0);
                models3d.flushBatch(ren); fieldImage(im.image, im.frame, x + im.x * unit, z + im.y * unit, 0, im.scale * unit, im.alpha);
                continue;
            }
            if (object.flying) {   // Cat Attack: the cat spins on its way to the rocket, always in its first pose
                const FieldSign& cat = sim.signs[i];
                if (const Model3D* model = useModels3d() ? models3d.find("cat") : nullptr) {
                    static const float light[3] = {0.0f, 0.5f, -0.25f};
                    models3d.drawDcCharacter(ren, *model, {x, z}, {GW / 2.0f, GH / 2.0f}, field.cell / 15.0f, -(float)(cat.angle & 0xffff) * (360.0f / 65536.0f), 2.5f, light, 0, 0.0f, 0, 2u, nullptr, 1.0f, dcProjection ? cat.height : 0.0f);
                    continue;
                }
                models3d.flushBatch(ren);   // CA_CatDrawSTPriorityFrame0 does not wrap the angle: after a full turn the cat keeps facing front
                const int image = cat.angle > 0x6000 && cat.angle <= 0xa000 ? 41 : cat.angle > 0x2000 && cat.angle <= 0xe000 ? 40 : 42;
                fieldImage(image, 0, x, z, image == 40 && cat.angle <= 0x6000 ? 2 : 0, fieldImageScale(field));
                continue;
            }
            if (object.ghost) {
                const auto& ghost = sim.effects[i];
                if (headless && getenv("CCR_ENT_TRACE"))
                    printf("ghost %zu age %d world %.2f %.2f angle %04x image %d flags %d scale %.3f\n", i, ghost.age, ghost.x / kCell * 15.0f, ghost.z / kCell * 15.0f, ghost.angle & 0xffff, ghost.image(), ghost.flags(), ghost.scale());
                if (dcProjection && useModels3d()) if (const Model3D* ghostModel = models3d.find("ghost")) {
                    // Dreamcast ghost task (draw 0x8c0192e0, update 0x8c0191d4): the animated model 0x8c097e44 with motion 0x8c0988a0 at frame age & 7, height age * 0.17675, scale 1 until
                    // age / 48 exceeds 0.8 and then (1 - age / 48) * 5, yaw -angle, the usual character tilt.
                    static const float ghostLight[3] = {0.00913053f, 0.79143601f, 0.11638579f};
                    const float lifeFraction = ghost.age / 48.0f;
                    const float ghostScale = lifeFraction > 0.8f ? (1.0f - lifeFraction) * 5.0f : 1.0f;
                    static const float ghostYawFit = getenv("CCR_GHOST_YAW") ? static_cast<float>(atof(getenv("CCR_GHOST_YAW"))) : 0.0f;   // headless comparison only
                    static const float ghostSign = getenv("CCR_GHOST_SIGN") ? static_cast<float>(atof(getenv("CCR_GHOST_SIGN"))) : 1.0f;
                    const float ghostTurn = ghostSign * static_cast<float>(ghost.angle & 0xffff) * (360.0f / 65536.0f) + ghostYawFit;
                    models3d.drawDcCharacter(ren, *ghostModel, {x, z}, {GW / 2.0f, GH / 2.0f}, field.cell / 15.0f, -ghostTurn, 3.0f, ghostLight, (getenv("CCR_GHOST_FRAME") ? atoi(getenv("CCR_GHOST_FRAME")) : ghost.age) & 7, 0.0f, 1, 0u, nullptr, 1.0f,
                                             ghost.age * 0.17675f, ghostScale);
                    continue;
                }
                models3d.flushBatch(ren);
                fieldImage(ghost.image(), ghost.age & 7, x, z, ghost.flags(), ghost.scale() * fieldImageScale(field));
                if (headless && getenv("CCR_MOUSE_GHOST_LIVE_TRACE"))
                    printf("mouse ghost %d %.3f %.3f\n", ghost.age, x, z);
                continue;
            }
            if (object.rocket) {
                if (dcProjection && (glowFlags & 0x10)) { models3d.flushBatch(ren); glow(0x10, 1, x, z, field.scale()); }   // the lessons in the Dreamcast look
                if (dcProjection) {
                    static constexpr const char* lids[] = {"lid1", "lid2", "lid3", "lid4"};
                    if (const auto* lid = models3d.find(lids[i])) {
                        const int cell = (int)(object.z / kCell) * kCols + (int)(object.x / kCell);
                        const DcRocketLid* own = launchLids && !(*launchLids)[cell].parked ? &(*launchLids)[cell] : nullptr;
                        const bool launched = launchAge >= 0 && (own || !launchLids);
                        const float opening = own ? own->opening : 0.0f;
                        const int lidLaunchAge = own ? own->age : launchLids ? -1 : launchAge;
                        static constexpr const char* bodies[] = {"launch_blue", "launch_orange", "launch_red", "launch_green"};
                        const Model3D* teamBody = partnerLid && partnerLid[i] >= 0 ? models3d.find(puku && (i & 1) ? "launch_team_b" : "launch_team_a") : nullptr;
                        if (launchLids && !DcRocketLid::visibleAtLaunchAge(launchAge)) continue;
                        models3d.drawDcRocketDome(ren, *lid, {x, z}, {GW / 2.0f, GH / 2.0f},
                                                 field.cell / kCell, puku ? puku[i] : soloPulse, 218.0f, partnerLid && partnerLid[i] >= 0 ? models3d.find(lids[partnerLid[i]]) : nullptr,
                                                 opening, !launched ? nullptr : teamBody ? teamBody : models3d.find(puku ? bodies[i & 3] : "launch_blue"), lidLaunchAge,   // 0x8c01b77c: in modes 1 and 2 (Team Battle, Challenge; 0x8c1ae8b8) the body is table entry 4 + (param & 1), the two-tone launch_team_a; Puzzle and Battle use the player-colour entry
                                                 launched ? models3d.find("launch_base") : nullptr, models3d.find("fire"), own ? &own->smokeBirths : nullptr,
                                                 own ? DcRocketLid::launchScaleAtAge(launchAge) : 1.0f);
                        continue;
                    }
                }
                models3d.flushBatch(ren);
                glow(0x10, 1, x, z, 0.8f * fieldImageScale(field));
                const int cx = (int)(object.x / kCell), cy = (int)(object.z / kCell); const DcRocketLid* lid = launchLids && !(*launchLids)[(size_t)(cy * kCols + cx)].parked ? &(*launchLids)[(size_t)(cy * kCols + cx)] : nullptr;
                // RO_DrawRocketFuta2D (iPad 0x17878): nine views by the part of the board, the two-colour domes in Team Battle and Challenge, no swelling once the lid opens
                const RocketLidImage im = rocketLidImage((int)i, partnerLid && partnerLid[i] >= 0, cx, cy, lid ? lid->opening : 0.0f, 0, 0, 1, 0, 0);
                const float unit = fieldImageScale(field), size = 0.8f * (lid ? 1.0f : puku ? puku[i] : soloPulse);
                if (fieldSheet(im.image)) fieldImage(im.image, im.frame, x + im.x * unit, z + im.y * unit, im.flags, size * unit);
                else blit(rk[i], 0, x, z, size * field.scale());
                continue;
            }
            Entity drawn = sim.ents[i];
            const bool kitten = drawn.mouse && drawn.type == MouseKitten;   // the original cat, smaller
            if (kitten) drawn.mouse = false;
            if (drawn.type == MouseGolden3) drawn.type = 1;                 // looks like any golden mouse
            const Entity& en = drawn; constexpr float kKittenScale = 0.6f, kBigCatScale = 256.0f / 170.0f;   // GBA big cat: the 32x32 cat cell drawn through affine set 12, ObjAffineSet source 0x08082518 (sx = sy = 170)
            const float bodyScale = kitten ? kKittenScale : (!en.mouse && en.gbaEaten >= 50 ? kBigCatScale : 1.0f);
            const int entityMouseFrame = dcMouseFrameForEntity(dcProjection, mousePoseOverride >= 0, en.mouse, en.walkFrameHeld, en.walkFrame, mouseFrame, mouseFrameOverride);
            int ang = (i < angs.size() ? angs[i] : en.heading << 14);
            if (headless && getenv("CCR_ENT_TRACE")) printf("ent %zu %s type %d world %.2f %.2f ang %04x frame %d phase %.3f\n", i, en.mouse ? "mouse" : "cat", en.type, object.x / kCell * 15.0f, object.z / kCell * 15.0f, ang & 0xffff, entityMouseFrame, i < cphase.size() ? cphase[i] : -1.0f);
            if (fallPose.size() < sim.ents.size()) fallPose.resize(sim.ents.size(), -1);
            const bool holeFall = en.drawsHoleFall();
            const bool rocketEntry = en.drawsRocketEntry();
            if (!holeFall && !rocketEntry) fallPose[i] = -1;
            else if (fallPose[i] < 0) {
                fallPose[i] = holeFall ? entityMouseFrame : dcMouseEntryPoseFromWalkPose(entityMouseFrame);
                if (holeFall && headless && getenv("CCR_FALL_TRACE"))
                    printf("fall ent %zu passes %d live %d pose %d scale %.4f ang %x\n", i, sim.now - en.catHoleFallTick, entityMouseFrame, fallPose[i], en.rocketCounter, ang);
            }
            if ((glowFlags & 8) && !en.mouse && !holeFall && !rocketEntry && !hideCharacters) { models3d.flushBatch(ren); glow(8, 2, x, z, fieldImageScale(field)); }
            const float drawHeight = sim.dreamcastMouseHop && en.mouse
                ? en.previousHeight + (en.height - en.previousHeight) * alpha : 0.0f;
            if (customFace.size() < sim.ents.size()) customFace.resize(sim.ents.size(), -1);
            if (en.heading == 0) customFace[i] = 1; else if (en.heading == 2) customFace[i] = 0; else if (customFace[i] < 0) customFace[i] = en.heading == 1;   // a drawn character has one side view: going up or down it keeps the last one; the first one on the GBA is right for down, left for up
            const bool hasGbaCustom = !hideCharacters && (!en.mouse || en.type == 0) && ensureGbaCharTexture() && (en.mouse ? gbaCharTex : gbaCatTex);   // without a drawing the mouse or cat keeps its usual look (the GBA then draws nothing);   // golden and "?" mice keep their own look, which the GBA shows with a small sign on the drawn character
            const bool hasDlcSkin = !hasGbaCustom && !hideCharacters && ensureDlcSkinTextures();
            if (!hasGbaCustom && !hasDlcSkin && useModels3d() && (holeFall || rocketEntry) &&
                draw3dCharacter(en, i, ang, x, z, fallPose[i], field.cell, en.rocketCounter, drawHeight)) continue;   // Mouse entry draw 0x8c01946c and cat draw 0x8c011200 pass held pose +52 and shrink scale +44; task position +0x14 includes the vertical hop at +0x18.
            if (!hasGbaCustom && !hasDlcSkin && useModels3d() && !holeFall && !en.rocketIn && en.catWalkScale < 0.0f &&
                draw3dCharacter(en, i, ang, x, z, entityMouseFrame, field.cell, bodyScale, drawHeight, alpha)) continue;
            if (hideCharacters) continue;
            models3d.flushBatch(ren);   // everything below is a 2D sprite
            if (hasGbaCustom) {
                const float gbaScale = (holeFall || rocketEntry) ? en.rocketCounter : (en.rocketIn ? en.rocketCounter : (en.catWalkScale < 0.0f ? (kitten ? kKittenScale : 1.0f) : en.catWalkScale));
                if (gbaScale <= 0.0f) continue;
                if (SDL_Texture* tex = en.mouse ? gbaCharTex.get() : gbaCatTex.get()) {
                    constexpr int k = ccr::GbaCharSlot::kSize; const SDL_Rect src{gtime / (en.mouse ? 3 : 5) % ccr::GbaCharSlot::kFrames * k, 0, k, k};   // GBA: the four boxes, 3 ticks each for mice and 5 for cats, all in step
                    // GBA sizes in cells: a mouse 1 x 1 with its middle 2/16 above the cell's; a cat 24/16 x 21.33/16, one that ate 50 mice 2 x 2 (sprites at -23 and -32 of 32), standing 1/16 above the middle
                    const bool big = !en.mouse && !kitten && en.gbaEaten >= 50; const float wide = en.mouse ? 1.0f : big ? 2.0f : 1.5f, high = en.mouse ? 1.0f : big ? 2.0f : 4.0f / 3.0f;
                    const int size = std::max(1, (int)std::lround(gbaScale * wide * field.cell)), tall = std::max(1, (int)std::lround(gbaScale * high * field.cell));
                    const float foot = en.mouse ? 0.125f * field.cell - 0.5f * (float)tall : field.cell / 16.0f;
                    const SDL_Rect dst{(int)std::lround(x - (float)size * 0.5f), (int)std::lround(z - drawHeight * (field.cell / 15.0f) - (foot + (float)tall)), size, tall};
                    SDL_RenderCopyEx(ren, tex, &src, &dst, 0.0, nullptr, customFace[i] ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
                    continue;
                }
            }
            if (hasDlcSkin) {
                const float dlcScale = (holeFall || rocketEntry) ? en.rocketCounter : (en.rocketIn ? en.rocketCounter : (en.catWalkScale < 0.0f ? bodyScale : en.catWalkScale * (kitten ? 1.0f : bodyScale)));
                if (dlcScale <= 0.0f) continue;
                const int texIdx = (en.mouse ? 0 : 4) + ((entityMouseFrame >= 0 ? entityMouseFrame : (gtime >> 2)) & 3);
                if (SDL_Texture* tex = dlcSkinTex[texIdx].get()) {
                    const float sc = dlcScale * field.cell * 0.95f / 32.0f;
                    const int dw = std::max(1, (int)std::lround(32.0f * sc)), dh = std::max(1, (int)std::lround(32.0f * sc));
                    const unsigned a = (unsigned)ang & 0xffff;
                    const bool flip = a > 0x2000 && a < 0x8000;
                    if (en.mouse && en.type == 1) SDL_SetTextureColorMod(tex, 255, 220, 80);
                    else SDL_SetTextureColorMod(tex, 255, 255, 255);
                    SDL_Rect dst{(int)std::lround(x) - dw / 2, (int)std::lround(z - drawHeight * (field.cell / 15.0f)) - dh * 2 / 3, dw, dh};
                    SDL_RenderCopyEx(ren, tex, nullptr, &dst, 0.0, nullptr, flip ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
                    continue;
                }
            }
            // iPad table 0xe6da8 (iPhone: 11 further on): the three views of the plain, gold and "?" mouse as itself, as Chao and as Pian; the falling picture follows each three
            static constexpr int kMouseImage[3][3] = {{0x33, 0x2f, 0x37}, {0x3f, 0x3b, 0x43}, {0x4b, 0x47, 0x4f}};
            const int mouseImage = en.mouse ? kMouseImage[dcCharacterStyle() % 3][en.type >= 0 && en.type <= 2 ? en.type : 0] : 0; const float imageScale = fieldImageScale(field);
            if (en.mouse && (en.type == 1 || en.type == 2) && !en.rocketIn && en.alive && fieldSheet(110)) fieldMarkers.push_back({x, z - 10.0f / kCell * field.cell, en.type - 1});   // MousePaternDraw: "50" and "?"
            if (en.drawsHoleFall()) {
                fieldImage(en.mouse ? mouseImage + 3 : 0x2b, (ang & 0xffff) >> 11, x, z, 0, en.rocketCounter * imageScale);
                if (headless && getenv("CCR_CAT_HOLE_TRACE"))
                    printf("cat hole %d %.3f %.3f %.6f\n", (ang & 0xffff) >> 11, x, z, en.rocketCounter);
                continue;
            }
            const float walkScale = en.rocketIn ? en.rocketCounter : (en.catWalkScale < 0.0f ? bodyScale : en.catWalkScale * (kitten ? 1.0f : bodyScale));
            if (en.mouse && fieldSheet(mouseImage)) {
                const unsigned a = (unsigned)ang & 0xffff; const int view = a >= 0x6001 && a <= 0xa000 ? 1 : a >= 0x2001 && a <= 0xe000 ? 0 : 2;
                if (walkScale > 0.0f) fieldImage(mouseImage + view, gtime % 11, x, z - drawHeight * (field.cell / 15.0f), view == 0 && a < 0x8000 ? 2 : 0, walkScale * imageScale);
                continue;
            }
            if (!en.mouse && (en.rocketIn || en.catWalkScale >= 0.0f)) {
                const unsigned angle = static_cast<unsigned>(ang);
                const int image = angle >= 0x6001 && angle <= 0xa000 ? 41 :
                                  angle >= 0x2001 && angle <= 0xe000 ? 40 : 42;
                if (fieldSheet(image)) {
                    const int frame = i < cphase.size() ? static_cast<int>(cphase[i]) : 0;
                    const int flags = image == 40 && angle < 0x8000 ? 2 : 0;
                    if (walkScale > 0.0f) fieldImage(image, frame, x, z, flags, walkScale * imageScale);
                    if (headless && getenv("CCR_CAT_HOLE_TRACE") && (en.rocketIn || walkScale < 1.0f))
                        printf("cat %s %d %d %.3f %.3f %.6f\n", en.rocketIn ? "rocket" : "return", image, frame, x, z, walkScale);
                    continue;
                }
            }
            if (walkScale == 0.0f) continue;
            if (walkOk) {   // original view choice (CA_CatDrawSTPriority / FUN_0003582c, literals from the code): back view for angles in [0x6001, 0xA000], front outside [0x2001, 0xE000], side otherwise
                unsigned a = (unsigned)ang & 0xffff; int view = (a >= 0x6001 && a <= 0xA000) ? 1 : ((a < 0x2001 || a > 0xE000) ? 2 : 0);
                Sheet& sh = !en.mouse ? catV[view] : (en.type == 1 ? goldV[view] : mouseV[view]);
                if (sh.fr.empty() || !sh.tex) continue;   // a Dreamcast-only install has no mobile sprite sheets (CCR_GOLDEN_P=1 crashed here)
                int frame = !en.mouse ? (i < cphase.size() ? (int)cphase[i] : 0) : gtime % 11; frame = std::min(frame, (int)sh.fr.size() - 1);
                const SDL_Rect& fr = sh.fr[frame]; const SDL_Point& of = sh.off[frame]; float sc = walkScale * imageScale; if (frame < (int)sh.fit.size()) sc *= sh.fit[frame];   // drawn at the original iPad (HD 1.0) frame size
                SDL_Rect dst{(int)std::lround(x + of.x * sc), (int)std::lround(z + of.y * sc), (int)std::lround(fr.w * sc), (int)std::lround(fr.h * sc)};
                bool flip = view == 0 && a > 0x2000 && a < 0x8000;   // the side art faces east; west-facing is mirrored (unverified: the flag the original passes to drawImage is not in the decompile)
                SDL_RenderCopyEx(ren, sh.tex, &fr, &dst, 0.0, nullptr, flip ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE); continue;
            }
            Sheet& sh = !en.mouse ? cat : (en.type == 1 ? gold : mouse);
            if (sh.fr.size() < 32 || !sh.tex) continue;   // no mobile sprite sheet (Dreamcast-only install): nothing to draw rather than an out-of-range frame
            const SDL_Rect& fr = sh.fr[(ang >> 11) & 31]; float sc = walkScale * field.cell * 0.95f / fr.w; int dw = (int)(fr.w * sc), dh = (int)(fr.h * sc);
            SDL_Rect dst{(int)(x) - dw / 2, (int)(z) - dh * 2 / 3, dw, dh}; SDL_RenderCopy(ren, sh.tex, &fr, &dst);
        }
    }
};

void StarBackground::draw(App& a) const {
    if (a.dcLook || !a.imgSheet(154)) return;   // mobile star sprites (image 154); the Dreamcast look draws its own field background
    for (const auto& star : stars) a.drawImage(154, star.frame, star.x, star.y, 0, 1.0f, 128);
    for (const auto& star : twinkles)
        if (star.remaining * 2 < star.period) a.drawImage(154, 11, star.x, star.y, 0, 1.0f, 128);
}

static App* gApp = nullptr;   // for sound hooks
struct Screen { virtual ~Screen() {} virtual void event(App&, const SDL_Event&) {} virtual bool onBackButton(App&) { return false; } virtual void tick(App&) {} virtual void draw(App&, float) {} virtual int music() { return -1; } virtual const char* next() { return nullptr; } };
// Keyboard and controller input for the Mobile menus (port addition: the original has touch only). page: -1 / +1 from Page Up / Page Down or the shoulder buttons.
struct MenuPress {
    int dx = 0, dy = 0, page = 0; bool ok = false, cancel = false;
    explicit MenuPress(const SDL_Event& e) {
        if (e.type == SDL_KEYDOWN && !e.key.repeat) switch (e.key.keysym.sym) {
            case SDLK_LEFT: dx = -1; break; case SDLK_RIGHT: dx = 1; break; case SDLK_UP: dy = -1; break; case SDLK_DOWN: dy = 1; break;
            case SDLK_PAGEUP: page = -1; break; case SDLK_PAGEDOWN: page = 1; break;
            case SDLK_RETURN: case SDLK_SPACE: ok = true; break; case SDLK_ESCAPE: case SDLK_BACKSPACE: cancel = true; break; default: break;
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: dx = -1; break; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: dx = 1; break;
            case SDL_CONTROLLER_BUTTON_DPAD_UP: dy = -1; break; case SDL_CONTROLLER_BUTTON_DPAD_DOWN: dy = 1; break;
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: page = -1; break; case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: page = 1; break;
            case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: ok = true; break; case SDL_CONTROLLER_BUTTON_B: cancel = true; break; default: break;
        }
    }
};
// A white 640 x 480 Dreamcast screen: only the picture is white, the areas beside it on a wide display stay black.
static void clearDcWhite(SDL_Renderer* ren) {
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren);
    const SDL_Rect picture{0, 0, 640, 480}; SDL_SetRenderDrawColor(ren, 255, 255, 255, 255); SDL_RenderFillRect(ren, &picture);
}

// Keep controllers open across screens so SDL delivers controller events at
// startup and menus as well as in the gameplay modes that own their own pads.
struct OpenControllers {
    std::vector<SDL_GameController*> devices;
    ~OpenControllers() { closeAll(); }
    SDL_GameController* find(SDL_JoystickID id) const {
        for (auto* device : devices)
            if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(device)) == id) return device;
        return nullptr;
    }
    void add(int deviceIndex) {
        if (deviceIndex < 0 || deviceIndex >= SDL_NumJoysticks() || !SDL_IsGameController(deviceIndex)) return;
        const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(deviceIndex);
        if (id < 0 || find(id)) return;
        if (auto* device = SDL_GameControllerOpen(deviceIndex)) devices.push_back(device);
    }
    void openExisting() { for (int i = 0; i < SDL_NumJoysticks(); ++i) add(i); }
    void remove(SDL_JoystickID id) {
        for (auto it = devices.begin(); it != devices.end(); ++it) {
            if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(*it)) == id) {
                SDL_GameControllerClose(*it);
                devices.erase(it);
                return;
            }
        }
    }
    void closeAll() {
        for (auto* device : devices) SDL_GameControllerClose(device);
        devices.clear();
    }
};
// One 300 ms full rumble per tick that had a vibration event (Android java_vibrate(300), libccrjni.so.c line 67941).
inline void App::flushVibration() { if (!vibrationPending) return; vibrationPending = false; if (pads) for (auto* d : pads->devices) SDL_GameControllerRumble(d, 0x8000, 0x8000, 300); }
inline bool App::padHasRumble() const { if (pads) for (auto* d : pads->devices) if (SDL_GameControllerHasRumble(d)) return true; return false; }

// Developer/preview screen: the Dreamcast 3D character models drawn live (cat, and the basic mouse's eight walk keyframes played as an animation). Start with: ccr <assets> models
struct ModelViewerMode : Screen {
    ModelPack pack; bool loaded = false; int tickCount = 0; bool leave = false;
    bool load(App& a) { loaded = pack.load(a.ren, a.root + "/dreamcast/models.bin"); return loaded; }
    void event(App&, const SDL_Event& e) override { if ((e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)) leave = true; }
    void tick(App&) override { tickCount++; }
    const char* next() override { if (!leave) return nullptr; leave = false; return "MENU"; }
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, GW, GH); SDL_SetRenderDrawColor(a.ren, 70, 80, 110, 255); SDL_RenderClear(a.ren);
        const float yaw = (float)(tickCount % 360);
        if (const Model3D* cat = pack.find("cat")) pack.draw(a.ren, *cat, 280.0f, 560.0f, 12.0f, yaw, 10.0f, 1.0f, (tickCount / 3) % 24);   // the head morphs through its 24 frames
        const int frame = (tickCount / 3) % 8;   // the walk cycle: eight keyframe meshes
        if (const Model3D* mouse = pack.find("mouse" + std::to_string(frame))) pack.draw(a.ren, *mouse, 740.0f, 520.0f, 20.0f, yaw, 10.0f);
        if (getenv("CCR_CANDS")) { int n = 0; for (int i = 0; i < 64; i++) { char nm[16]; snprintf(nm, sizeof nm, "h_%x", 0); (void)nm; } static const unsigned offs[21] = {0xaa370, 0xaa46c, 0xaa760, 0xaaa54, 0xab03c, 0xab180, 0xab290, 0xab674, 0xabe04, 0xac3e4, 0xade98, 0xb0c7c, 0xb0db4, 0xb0eec, 0xb1024, 0xb1178, 0xb1274, 0xb1370, 0xb146c, 0xb15c0, 0xb16bc}; for (unsigned o : offs) { char nm[24]; snprintf(nm, sizeof nm, "h_%x", o); if (const Model3D* m = pack.find(nm)) { float mx = 1.0f; for (const auto& t : m->tris) for (int k = 0; k < 3; k++) mx = std::max(mx, std::max(std::fabs(t.v[k].x), std::max(std::fabs(t.v[k].y), std::fabs(t.v[k].z)))); const float sc = 60.0f / mx; const float cx = 90.0f + 170.0f * (n % 6), cy = 120.0f + 150.0f * (n / 6); pack.draw(a.ren, *m, cx, cy, sc, 0.0f, 90.0f); a.text(nm + 2, 18, (int)cx - 30, (int)cy + 62); n++; } } return; }
        if (getenv("CCR_CAMFIT")) {   // pitch comparison against the Dreamcast frame: cat and mouse at pitches 30..80 (columns), cat yaw 180 and mouse yaw 0 (their fronts)
            const Model3D* cat = pack.find("cat"); const Model3D* mo = pack.find("mouse0");
            for (int i = 0; i < 6; i++) { const float pitch = 20.0f + 10.0f * i; if (cat) { pack.draw(a.ren, *cat, 90.0f + 160.0f * i, 130.0f, 5.2f, 180.0f, pitch, 1.0f, 17); pack.draw(a.ren, *cat, 90.0f + 160.0f * i, 330.0f, 5.2f, 0.0f, pitch, 1.0f, 17); } if (mo) { pack.draw(a.ren, *mo, 90.0f + 160.0f * i, 500.0f, 7.0f, 180.0f, pitch); } }
            a.text("PITCH 30 40 50 60 70 80", 24, 14, 24); return; }
        if (getenv("CCR_LIGHTFIT")) { if (const Model3D* cat = pack.find("cat")) for (int i = 0; i < 4; i++) pack.draw(a.ren, *cat, 130.0f + 250.0f * i, 400.0f, 18.0f, 180.0f - 90.0f * i, 10.0f, 1.0f, 17); return; }
        if (getenv("CCR_MOUSEFIT")) { if (const Model3D* mo = pack.find("mouse0")) for (int i = 0; i < 4; i++) pack.draw(a.ren, *mo, 140.0f + 240.0f * i, 330.0f, 22.0f, 90.0f * i, 12.0f, 1.0f); a.text("MOUSE YAW 0 90 180 270", 24, 14, 24); return; }
        if (getenv("CCR_PITCHFIT")) { if (const Model3D* cat = pack.find("cat")) for (int i = 0; i < 4; i++) { pack.draw(a.ren, *cat, 140.0f + 240.0f * i, 330.0f, 9.0f, 180.0f, 10.0f + 10.0f * i, 1.0f, 0); pack.draw(a.ren, *cat, 140.0f + 240.0f * i, 640.0f, 9.0f, 0.0f, 10.0f + 10.0f * i, 1.0f, 0); } a.text("PITCH 10 20 30 40  FRONT / BACK", 24, 14, 24); return; }
        static const char* rk[4] = {"rocket_blue", "rocket_orange", "rocket_red", "rocket_green"};
        for (int i = 0; i < 4; i++) if (const Model3D* m = pack.find(rk[i])) pack.draw(a.ren, *m, 120.0f + 230.0f * i, 690.0f, 7.0f, yaw * 0.5f + 40.0f * i, 25.0f);
        if (const Model3D* m = pack.find("lid1")) pack.draw(a.ren, *m, 120.0f, 250.0f, 12.0f, yaw, 25.0f);
        if (const Model3D* m = pack.find("wall")) pack.draw(a.ren, *m, 940.0f, 250.0f, 6.0f, yaw, 25.0f);
        a.text("DREAMCAST MODELS  CAT (24 FRAME HEAD MORPH)  MOUSE (8 FRAME WALK)  ESC BACK", 24, 14, 24);
    }
};

// Dreamcast startup (SH-4 tasks 0x8c02356a SEGA, 0x8c0236c0 Sonic Team, then Title; tools/oracle/dc_startup.py). Layout and timing from headless Flycast frames (docs/HANDOFF.md):
// SEGA canvas 768 x 512 at (-64, 0), Sonic Team bubble 256 x 256 at (193, 160) on (118, 200, 253), Title tiles, logo at (16, 64), prompt at (176, 360).
// Every fade is 11 linear steps of 1/11 (corner pixel 254 -> 231 -> ... -> 0). SEGA: fade steps k = t - 132 for t = 133..143, then Sonic Team at t = 144. Sonic Team (tick s): black until s = 4, steps k = s - 4 up to 11 (full at s = 15);
// the exit request is at s = 365 or a press and its first dimmed frame is 5 ticks later (k = s - request - 4, black from k = 11); Title starts 13 ticks after the request (u = 0): black until u = 9, brightness (u - 8) / 11 for u = 10..19;
// TA captures show the prompt quad (texture 0x140b1bf8) at age 83, hidden on ages 104..111, then blinking every 32 ticks. Rocket callback `0x8c0263e0` calls `0x8c026290`, which supplies x = 261 + 152 sin(-age*182.044449), y = 173 + 152 cos(-age*182.044449), z = -3.5, draw index 11, and angle (270+age)*182.044449. Its table row at 0x8c0b87f8 and generic renderer `0x8c0e4bec` produce the ported local quad bounds; remaining shadow-strip and color/raster differences are open. Controller Start uses the first-entry age gate and preserves its source latch across Title re-entry; keyboard/pointer skips are port shortcuts.
struct DcStartupMode : Screen {
    int phase = 0, t = 0, request = -1; bool leave = false, attract = false;
    int music() override { return -2; }   // Dreamcast CD queue requests are issued explicitly at their traced task ticks.
    static bool available(App& a) { return a.dcStartup.tex && a.dcStartup.fr.size() >= 7; }
    void event(App& app, const SDL_Event& e) override {
        const bool portShortcut = (e.type == SDL_KEYDOWN && !e.key.repeat) || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_FINGERDOWN;
        const bool dreamcastStart = e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_START;
        if (!portShortcut && !dreamcastStart) return;
        if (phase == 1 && request < 0) request = t + 1;   // Event arrives before the next tick; source callback 0x8c0236c0 tests Start after incrementing age.
        else if (phase == 2) {
            const int sourceAge = t + 1; // Callback 0x8c0263e0 increments age before reading the pad.
            if (dreamcastStart && sourceAge < 588 && (app.dcTitleInputGateOpened || sourceAge >= 72)) {
                if (sourceAge >= 72) app.dcTitleInputGateOpened = true;
                leave = true;
            } else if (portShortcut && t >= 20) leave = true; // Keyboard/pointer skips are port-only.
        }
    }
    void tick(App& app) override {
        ++t;
        if (phase == 2 && t >= 72) app.dcTitleInputGateOpened = true;
        if (phase == 2 && t >= 600) attract = true;
        if (phase == 0 && t >= 144) { phase = 1; t = 0; }
        else if (phase == 1) {
            if (t == 13) app.playSong(14);   // 1ST_READ FUN_8c0236c0 / tools/oracle/dc_startup.py: CD track 18
            if (request < 0 && t >= 365) request = t;
            if (request >= 0 && t >= request + 13) { phase = 2; t = 0; app.playSong(0); }   // title init FUN_8c0264d2 queues CD track 4
        }
    }
    const char* next() override { if (std::exchange(leave, false)) return "DC_VMU_SELECT"; return std::exchange(attract, false) ? "DC_DEMO" : nullptr; }
    static float step(int k) { return std::clamp(k, 0, 11) / 11.0f; }   // fade progress for step k
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        const Sheet& sh = a.dcStartup;
        auto copy = [&](int frame, int x, int y) { const SDL_Rect& r = sh.fr[frame]; const SDL_Rect d{x, y, r.w, r.h}; SDL_RenderCopy(a.ren, sh.tex, &r, &d); };
        float black = 0.0f;   // overlay opacity
        auto back = [&](SDL_Color c) {   // the logo's colour also fills the sides of a wide screen, which the fade below does not cover: clear them already faded
            const float k = 1.0f - black; auto dim = [&](Uint8 v) { return (Uint8)std::lround(v * k); };
            SDL_SetRenderDrawColor(a.ren, dim(c.r), dim(c.g), dim(c.b), 255); SDL_RenderClear(a.ren); const SDL_Rect all{0, 0, 640, 480}; SDL_SetRenderDrawColor(a.ren, c.r, c.g, c.b, 255); SDL_RenderFillRect(a.ren, &all);
        };
        if (phase == 0) { black = step(t - 132); back({255, 255, 255, 255}); copy(0, -64, 0); }
        else if (phase == 1) {
            black = request < 0 || t < request + 5 ? 1.0f - step(t - 4) : step(t - request - 4);
            if (request >= 0 && t < request + 5) black = 0.0f;
            back({118, 200, 253, 255}); copy(1, 193, 160);
        } else {
            SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren); copy(2, 0, 0);
            // FUN_8c026290 supplies the orbit anchor and angle. Draw index 11 selects row 0x8c0b87f8 (128 x 256, local bounds [-70,58] x [-64,192]); PVR UVs end at 255/256.
            if (t >= 8 && t < 608) {
                constexpr float kAngleScale = 182.044449f, kFscaRadians = 6.2831853071795864769f / 65536.0f;
                const uint16_t orbitUnits = static_cast<uint16_t>(static_cast<int>(-static_cast<float>(t) * kAngleScale));
                const uint16_t rotationUnits = static_cast<uint16_t>(static_cast<int>(static_cast<float>(270 + t) * kAngleScale));
                const float orbit = static_cast<float>(orbitUnits) * kFscaRadians;
                const float rotation = static_cast<float>(rotationUnits) * kFscaRadians;
                const float anchorX = 261.0f + 152.0f * sinf(orbit), anchorY = 173.0f + 152.0f * cosf(orbit);
                const float c = cosf(rotation), s = sinf(rotation);
                auto corner = [&](float x, float y) { return SDL_FPoint{anchorX + x * c - y * s, anchorY + x * s + y * c}; };
                const SDL_FPoint pa = corner(-70.0f, -64.0f), pb = corner(-70.0f, 192.0f), pc = corner(58.0f, -64.0f), pd = corner(58.0f, 192.0f);
                const SDL_Rect& r = sh.fr[5]; const float u0 = (float)r.x / sh.w, v0 = (float)r.y / sh.h, u1 = (float)(r.x + r.w - 1) / sh.w, v1 = (float)(r.y + r.h - 1) / sh.h;
                const SDL_Color white{255, 255, 255, 255};
                SDL_Vertex v[4] = {{pa, white, {u0, v0}}, {pb, white, {u0, v1}}, {pc, white, {u1, v0}}, {pd, white, {u1, v1}}};
                const int idx[6] = {0, 1, 2, 2, 1, 3};
                SDL_RenderGeometry(a.ren, sh.tex, v, 4, idx, 6);
            }
            copy(3, 16, 64); copy(6, 528, 152);   // newtitle1: the 8 x 32 logo-edge strip, quad read from the Flycast frame-1200 list
            if (sh.fr.size() > 8) copy(8, 340, 320);   // newtittle2: the 32 x 32 logo-tail shadow at the captured TA quad
            // Source TA texture 0x140b1bf8 blinks for 8 of every 32 title ticks, first at age 104.
            const bool hidden = t >= 104 && (t - 104) % 32 < 8;
            if (t >= 83 && !hidden) copy(4, 176, 360);
            black = std::max(t < 10 ? 1.0f : 1.0f - step(t - 8), step(t - 588));
        }
        if (black > 0.0f) { SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, (Uint8)std::lround(black * 255.0f)); SDL_RenderFillRect(a.ren, nullptr); }
    }
};

// Dreamcast Title's next screen is the single-controller / VMU picker (mode 3, init 0x8c0265da).
// The no-save Flycast path exposes the default A1 slot; this build maps that slot to local saves.
struct DcVmuSelectMode : Screen {
    enum SheetFrame { Background, Pad, Vmu, FrameCount };
    const char* destination = nullptr;

    static bool available(const App& a) {
        return a.dcVmuSelect.tex && a.dcVmuSelect.fr.size() == FrameCount;
    }
    int music() override { return -2; }   // mode 3 does not replace Title's CD track 4
    void accept(App& a) { if (!destination) { a.playSfx(2); destination = "MENU"; } }   // 0x8c026aea: A / Start
    void cancel(App& a) { if (!destination) { a.playSfx(3); destination = "DC_TITLE"; } }   // 0x8c026aea: B
    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_SPACE) accept(a);
            else if (e.key.keysym.sym == SDLK_ESCAPE) cancel(a);
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A || e.cbutton.button == SDL_CONTROLLER_BUTTON_START) accept(a);
            else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B) cancel(a);
        } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            SDL_RenderSetLogicalSize(a.ren, 640, 480);
            float lx = 0, ly = 0; ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
            if (lx >= 404 && lx <= 564 && ly >= 386 && ly <= 472) cancel(a);
            else accept(a);
        }
    }
    const char* next() override {
        const char* result = destination;
        destination = nullptr;
        return result;
    }
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255);
        SDL_RenderClear(a.ren);
        const Sheet& sh = a.dcVmuSelect;
        auto copy = [&](int frame, int x, int y) {
            const SDL_Rect& src = sh.fr[frame];
            const SDL_Rect dst{x, y, src.w, src.h};
            SDL_RenderCopy(a.ren, sh.tex, &src, &dst);
        };
        copy(Background, 0, 0);   // TITLE_vmback01..05 compose the original 640 x 512 screen
        copy(Pad, 88, 176);       // FUN_8c027020: first Dreamcast pad at (88,176)
        constexpr float kAngleScale = 182.044449f, kFscaRadians = 6.2831853071795864769f / 65536.0f;
        const uint16_t pulseUnits = static_cast<uint16_t>(static_cast<int>(static_cast<float>(a.globalTime) * 6.0f * kAngleScale));
        const float scale = 1.0f + 0.25f * sinf(static_cast<float>(pulseUnits) * kFscaRadians);   // FUN_8c027060
        const SDL_Rect& vm = sh.fr[Vmu];
        const float extent = ceilf(64.0f * scale);   // Source frame 1512's PVR quad 0x19bd8fb covers x=104..184 / y=264..344; SDL's half-open copy needs the covered extent.
        const SDL_FRect dst{104.0f, 264.0f, extent, extent};   // A1 in FUN_8c027060
        SDL_RenderCopyF(a.ren, sh.tex, &vm, &dst);
    }
};

struct StartupMode : Screen {
    Startup splash;
    static bool available(App& app) {
        for (int i = 3; i <= 5; ++i) {
            const auto* sheet = app.imgSheet(i);
            if (!sheet || sheet->fr.empty()) return false;
        }
        return true;
    }
    void tick(App& app) override {
        if (splash.tick(1000000.0f / 60.0f)) app.playSong(14);
    }
    void event(App&, const SDL_Event& event) override {
        if ((event.type == SDL_KEYDOWN && !event.key.repeat) || event.type == SDL_MOUSEBUTTONDOWN ||
            event.type == SDL_FINGERDOWN || event.type == SDL_CONTROLLERBUTTONDOWN) splash.press();
    }
    const char* next() override { return splash.phase == Startup::Title ? "TITLE" : nullptr; }
    void draw(App& app, float) override {
        SDL_RenderSetLogicalSize(app.ren, GW, GH);
        const bool sonic = splash.image() == 5;
        SDL_SetRenderDrawColor(app.ren, sonic ? 112 : 255, sonic ? 192 : 255, sonic ? 240 : 255, 255);
        SDL_RenderClear(app.ren);
        const auto* sheet = app.imgSheet(splash.image());
        const auto& frame = sheet->fr[0];
        const int w = sheet->sz[0].x, h = sheet->sz[0].y;   // size shorts after SetTextureAnchor; the frame rect is already inset by one texel
        const int trimTop = sonic ? 0 : 1;
        const SDL_Rect source{frame.x, frame.y + trimTop, frame.w, frame.h - trimTop};
        const SDL_Rect destination{(GW - w) / 2, (GH - h) / 2 + trimTop, w, h - trimTop};
        SDL_SetTextureAlphaMod(sheet->tex, static_cast<Uint8>(splash.opacity()));
        SDL_RenderCopy(app.ren, sheet->tex, &source, &destination);
        SDL_SetTextureAlphaMod(sheet->tex, 255);
        if (const int alpha = splash.blackout()) {
            SDL_SetRenderDrawBlendMode(app.ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(app.ren, 0, 0, 0, static_cast<Uint8>(alpha));
            SDL_RenderFillRect(app.ren, nullptr);
        }
    }
};

// ---------------------------------------------------------------- title (Android TitleScreen, phone layout 480x320)
// State machine and constants read from the original (docs/ui_art.md): state 0xB fade-in 0.5 s (black rectangle, alpha = timer / 500000 * 255), 0xC wait (song 0 plays, the rocket orbits
// centre (196,110) radius 130 at +1 degree per 60 Hz frame and turns with it, "TAP THE SCREEN!" at (132,251) is visible while the blink timer, +16384 us per frame and wrapping at 500000, is <= 333333),
// 0xD fade-out 0.5 s after a tap, then the menu. The logo is frame 0 of the logo atlas, placed at (12,28); the background is drawn whole at (0,0).
struct TitleMode : Screen {
    int state = 0xB; double timer = 500000.0, blink = 0.0, angle = 0.0; bool leave = false;
    int music() override { return state == 0xB ? -1 : 0; }
    void event(App&, const SDL_Event& e) override {
        if (state == 0xC && (e.type == SDL_KEYDOWN || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_FINGERDOWN)) { state = 0xD; timer = 0; }
    }
    void tick(App&) override {
        const double dt = 1000000.0 / 60.0;
        if (state == 0xB) { timer -= dt; if (timer <= 0) { timer = 0; state = 0xC; blink = 0; } }
        else if (state == 0xC) { angle += 1.0; blink += 16384.0; if (blink >= 500000.0) blink -= 500000.0; }
        else if (state == 0xD) { timer += dt; if (timer >= 500000.0) { timer = 500000.0; leave = true; } }
    }
    const char* next() override { if (leave) { leave = false; return "MENU"; } return nullptr; }
    void draw(App& a, float alpha) override {
        // Two layouts of the original (docs/ui_art.md): the iPad-class layout (1024x768: tile-map background, orbit centre (453,316) radius 174, logo (208,208), prompt (368,504)) with the largest art, or the phone layout (480x320).
        if (a.retTitleReady()) { a.retTitle(angle + (state == 0xC ? alpha : 0.0), state == 0xC && blink <= 333333.0); if (state != 0xC) a.retFade(timer); SDL_RenderSetLogicalSize(a.ren, W, H); return; }
        const bool pad = a.titlePad(); const int LW = pad ? 1024 : 480, LH = pad ? 768 : 320; const double ocx = pad ? 453 : 196, ocy = pad ? 316 : 110, orad = pad ? 174 : 130; const int px = pad ? 368 : 132, py = pad ? 504 : 251;
        SDL_RenderSetLogicalSize(a.ren, LW, LH); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        Sheet& bg = pad ? a.pbg : a.tbg; SDL_Rect bs{0, 0, LW, LH}; SDL_RenderCopy(a.ren, bg.tex, nullptr, &bs);
        double ang = (angle + (state == 0xC ? alpha : 0.0)); const double rad = 0.0174533; Sheet& rk = pad ? a.procket : a.trocket; const SDL_Rect& rf = rk.fr[0];
        SDL_Rect rd{(int)std::lround(ocx + std::cos(ang * rad) * orad - rf.w / 2.0), (int)std::lround(ocy + std::sin(ang * rad) * orad - rf.h / 2.0), rf.w, rf.h};
        SDL_RenderCopyEx(a.ren, rk.tex, &rf, &rd, ang + 180.0, nullptr, SDL_FLIP_NONE);
        // The mobile title shows the mobile logo and prompt only: the Dreamcast logo and "PRESS START BUTTON!" belong to the Dreamcast look (look separation 2026-11-24;
        // tools/look_leak.py --look mobile: with the disc installed they changed this screen by 30,786 px).
        if (pad) {
            if (const Sheet* logo = a.imgSheet(7)) {
                const SDL_Rect& frame = logo->fr[0];
                SDL_Rect dst{208, 208, frame.w, frame.h};
                SDL_RenderCopy(a.ren, logo->tex, &frame, &dst);
            }
        } else { const SDL_Rect& lf = a.tlogo.fr[0]; SDL_Rect ld{12, 28, lf.w, lf.h}; SDL_RenderCopy(a.ren, a.tlogo.tex, &lf, &ld); }
        if (state == 0xC && blink <= 333333.0) { Sheet& pr = pad ? a.pprompt : a.tprompt; const SDL_Rect& pf = pr.fr[0];
#if defined(__ANDROID__)
            const bool dcPrompt = false;   // phones keep "TAP THE SCREEN!"
#else
            const bool dcPrompt = false;   // the mobile look keeps the mobile prompt (see the logo above)
#endif
            if (dcPrompt) { SDL_Rect pd{px + pf.w / 2 - a.dpress.w / 2, py + pf.h / 2 - a.dpress.h / 2, a.dpress.w, a.dpress.h}; SDL_RenderCopy(a.ren, a.dpress.tex, nullptr, &pd); }
            else { SDL_Rect pd{px, py, pf.w, pf.h}; SDL_RenderCopy(a.ren, pr.tex, &pf, &pd); } }
        if (state != 0xC) { SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, (Uint8)std::max(0.0, std::min(255.0, timer / 500000.0 * 255.0))); SDL_Rect all{0, 0, LW, LH}; SDL_RenderFillRect(a.ren, &all); }
        SDL_RenderSetLogicalSize(a.ren, W, H);
    }
};

// ---------------------------------------------------------------- Dreamcast Puzzle Edit (mode 8: init 0x8c02dc50); first slice: the Functions screen
// Layout from the Flycast stream (local/modecap/pe/m_02290.state, 45 polygons): board floor quad x 120.5..619.3, y 25.2..399.4 (cell 41.57); left panel two quads
// (EDITOR1_pzedit02, windows u 0.0664..0.4414 above y 247.2 and 0.5664..0.9414 below, v 0..1 over 226 px); bottom strips (EDITOR1_pzedit01a) x 113.2..372.5 and
// 372.5..631.9, y 401.5..466.5. Cursor, tools, Play and local file dialogs are implemented; VMU/title parity remains partial. Wall plane scale: 218/215.
struct DcEditMode : Screen {
    Stage st{}; Sim sim; std::vector<std::array<int, 3>> arrows; std::vector<VmsPuzzle> savedPuzzles; std::vector<std::string> puzzlePaths; std::vector<int> puzzleSlots; std::vector<std::pair<float, float>> prev; bool leave = false, scripted = false, scripting = false, playing = false, dialog = false, saved = false, ff = false, paused = false, pauseQuit = false, fileConfirm = false; int ticks = 0, playTicks = 0, endAge = -1, failureAge = -1, fileScreen = 0, savingAge = 0, fileIndex = 0, emptyFileAction = 1; std::array<DcRocketLid, kCols * kRows> lids{};
    // Puzzle Edit's own files (one VMU file per slot, CHU_CHU__E01..E25; the port keeps each as <save>/puzzle_edit/CCREnn.VMS + .VMI). The save list's cursor
    // 0x8c240d79 and top 0x8c23f912 reset only on editor entry and Create (0x8c03291c, 0x8c0330de); 0x8c22f0c2 is the current file's slot (0xff none) and
    // 0x8c22f0c3 its 20-character comment, which the keyboard starts from (copy at 0x8c02fc9c).
    std::array<VmsPuzzle, vms::kEditSlots> slotPuzzle{}; std::array<bool, vms::kEditSlots> slotUsed{}; int slotCursor = 0, slotTop = 0, currentSlot = -1, saveSlot = -1; std::string currentComment;
    std::vector<int> listRows; int listCursor = 0, listTop = 0; bool filesHooked = false;   // Load / Delete: the slots that hold a file (0..24; Load also lists port extras as 100 + savedPuzzles index)
    int cx = 0, cy = 0, titleKey = 16, titleCursor = 0, titlePage = 0; std::string titleInput; bool titleEntry = false, titleConfirmed = false; int titleMax = 20, titleX = 200, titleWide = 241; bool titleDone = false; std::function<void(App&)> titleHeader;   // the comment keyboard: key = row * 16 + column (opens on '`', row 1), the field's cursor, the L/R page; comments are capped at 20 bytes
    int tool = getenv("CCR_EDIT_TOOL") ? atoi(getenv("CCR_EDIT_TOOL")) & 7 : 0;   // 0 File, 1 Play, 2 Walls, 3 Mice, 4 Cats, 5 Solution, 6 Rockets, 7 Holes (the order of the list; R steps it, Flycast local/modecap/pr)
    PuzzleAudioRequests puzzleAudioRequests; std::function<void(int)> sfx;
    static constexpr FieldLayout field{120.5f * 1.6f, 25.2f * 1.6f, (498.8f / 12) * 1.6f, 218.0f / 215.0f};
    // The original English comment keyboard (Save > slot, Flycast local/kbcap, 2026-12-17): 1ST_READ 0x8c0cc0a4 holds 6 pages of 6 rows (row 0 blank: the
    // phrase/arrow/Back Space strip is the moji0 label art); pages 0-1 are the Shift-JIS glyphs shown, pages 3-4 the bytes typed; L/R toggle pages 0 and 1.
    // Keys 14-15 of rows 0, 1, 4, 5 are one wide key (Back Space, Delete, Space, Enter). The phrase keys type the strings at 0x8c0cc134.
    static constexpr uint16_t kKbShown[2][5][16] = {
        {{0x814d, 0x8250, 0x8251, 0x8252, 0x8253, 0x8254, 0x8255, 0x8256, 0x8257, 0x8258, 0x824f, 0x817c, 0x8181, 0x815f, 0x8140, 0x8140},
         {0x8260, 0x8261, 0x8262, 0x8263, 0x8264, 0x8265, 0x8266, 0x8267, 0x8268, 0x8269, 0x826a, 0x826b, 0x826c, 0x826d, 0x816d, 0x816e},
         {0x826e, 0x826f, 0x8270, 0x8271, 0x8272, 0x8273, 0x8274, 0x8275, 0x8276, 0x8277, 0x8278, 0x8279, 0x8147, 0x8166, 0x815e, 0x8148},
         {0x8281, 0x8282, 0x8283, 0x8284, 0x8285, 0x8286, 0x8287, 0x8288, 0x8289, 0x828a, 0x828b, 0x828c, 0x828d, 0x828e, 0x8140, 0x8140},
         {0x828f, 0x8290, 0x8291, 0x8292, 0x8293, 0x8294, 0x8295, 0x8296, 0x8297, 0x8298, 0x8299, 0x829a, 0x8143, 0x8144, 0x8140, 0x8140}},
        {{0x8160, 0x8149, 0x8197, 0x8194, 0x8190, 0x8193, 0x814f, 0x8195, 0x8196, 0x8169, 0x816a, 0x8151, 0x817b, 0x8162, 0x8140, 0x8140},
         {0x8260, 0x8261, 0x8262, 0x8263, 0x8264, 0x8265, 0x8266, 0x8267, 0x8268, 0x8269, 0x826a, 0x826b, 0x826c, 0x826d, 0x816f, 0x8170},
         {0x826e, 0x826f, 0x8270, 0x8271, 0x8272, 0x8273, 0x8274, 0x8275, 0x8276, 0x8277, 0x8278, 0x8279, 0x8146, 0x8168, 0x815e, 0x8148},
         {0x8281, 0x8282, 0x8283, 0x8284, 0x8285, 0x8286, 0x8287, 0x8288, 0x8289, 0x828a, 0x828b, 0x828c, 0x828d, 0x828e, 0x8140, 0x8140},
         {0x828f, 0x8290, 0x8291, 0x8292, 0x8293, 0x8294, 0x8295, 0x8296, 0x8297, 0x8298, 0x8299, 0x829a, 0x8183, 0x8184, 0x8140, 0x8140}}};
    static constexpr const char* kKbTyped[2][5] = {{"`1234567890-=\\", "ABCDEFGHIJKLMN[]", "OPQRSTUVWXYZ;'/?", "abcdefghijklmn", "opqrstuvwxyz,."},
                                                   {"~!@#$%^&*()_+|", "ABCDEFGHIJKLMN{}", "OPQRSTUVWXYZ:\"/?", "abcdefghijklmn", "opqrstuvwxyz<>"}};
    static constexpr const char* kKbTypedLang[4][3][5] = {
        // en (0x8c0cbeb4)
        {{"`1234567890-=\\  ", "ABCDEFGHIJKLMN[]", "OPQRSTUVWXYZ;'/?", "abcdefghijklmn  ", "opqrstuvwxyz,.  "},
         {"~!@#$%^&*()_+|  ", "ABCDEFGHIJKLMN{}", "OPQRSTUVWXYZ:\"/?", "abcdefghijklmn  ", "opqrstuvwxyz<>  "},
         {"1234567890+-\\$  ", "ABCDEFGHIJKLMN%#", "OPQRSTUVWXYZ@_\\/", "abcdefghijklmn  ", "opqrstuvwxyz;,  "}},
        // fr (0x8c0cc438)
        {{"\xb2&\xe9\"'(-\xe8_\xe7\xe0)=<  ", "ABCDEFGHIJKLMN^$", "OPQRSTUVWXYZ\xfa*:!", "abcdefghijklmn  ", "opqrstuvwxyz,;  "},
         {"\xb2" "1234567890\xb0+>  ", "ABCDEFGHIJKLMN\xa8\xa3", "OPQRSTUVWXYZ%\xb5/\xa7", "abcdefghijklmn  ", "opqrstuvwxyz?.  "},
         {"\xb2&~#{[|`\\^@]}<  ", "ABCDEFGHIJKLMN^\xa4", "OPQRSTUVWXYZ\xfa*:!", "abcdefghijklmn  ", "opqrstuvwxyz,;  "}},
        // de (0x8c0cc9ac)
        {{"^1234567890\xdf\xb4#  ", "ABCDEFGHIJKLMN\xdc+", "OPQRSTUVWXYZ\xd6\xc4<-", "abcdefghijklmn  ", "opqrstuvwxyz,.  "},
         {"\xb0!\"\xa7$%&/()=?`'  ", "ABCDEFGHIJKLMN\xfc*", "OPQRSTUVWXYZ\xf6\xe4>_", "abcdefghijklmn  ", "opqrstuvwxyz;:  "},
         {"1234567890\xb2\xb3\\~  ", "ABCDEFGHIJKLMN@\xa2", "OPQRSTUVWXYZ{[]}", "abcdefghijklmn  ", "opqrstuvwxyz|\xb5  "}},
        // es (0x8c0ccf38)
        {{"\xba" "1234567890'\xa1\xc7  ", "ABCDEFGHIJKLMN`+", "OPQRSTUVWXYZ\xd1\xb4<-", "abcdefghijklmn  ", "opqrstuvwxyz,.  "},
         {"\xaa!\"\xb7$%&/()=?\xbf\xe7  ", "ABCDEFGHIJKLMN^*", "OPQRSTUVWXYZ\xf1\xa8>_", "abcdefghijklmn  ", "opqrstuvwxyz;:  "},
         {"\\1234567890|@#  ", "ABCDEFGHIJKLMN[]", "OPQRSTUVWXYZ\xd1\xac{}", "abcdefghijklmn  ", "opqrstuvwxyz,.  "}}
    };
    static int kbLangIndex(int lang) { return lang == 1 ? 1 : lang == 3 ? 2 : lang == 4 ? 3 : 0; }
    static constexpr uint16_t kKbJaKana[2][5][16] = {
        // Page 0: Hiragana (1ST_READ.BIN 0x8c0c8510)
        {{0x82a0, 0x82a9, 0x82b3, 0x82bd, 0x82c8, 0x82cd, 0x82dc, 0x82e2, 0x82e7, 0x82ed, 0x829f, 0x82e1, 0x8160, 0x8195, 0x8140, 0x8140},
         {0x82a2, 0x82ab, 0x82b5, 0x82bf, 0x82c9, 0x82d0, 0x82dd, 0x814a, 0x82e8, 0x82f0, 0x82a1, 0x82c1, 0x816f, 0x8170, 0x8169, 0x816a},
         {0x82a4, 0x82ad, 0x82b7, 0x82c2, 0x82ca, 0x82d3, 0x82de, 0x82e4, 0x82e9, 0x82f1, 0x82a3, 0x82e3, 0x8163, 0x8145, 0x8147, 0x8143},
         {0x82a6, 0x82af, 0x82b9, 0x82c4, 0x82cb, 0x82d6, 0x82df, 0x814b, 0x82ea, 0x8142, 0x82a5, 0x82ec, 0x8149, 0x8148, 0x8140, 0x8140},
         {0x82a8, 0x82b1, 0x82bb, 0x82c6, 0x82cc, 0x82d9, 0x82e0, 0x82e6, 0x82eb, 0x8141, 0x82a7, 0x82e5, 0x8175, 0x8176, 0x8140, 0x8140}},
        // Page 1: Katakana (1ST_READ.BIN 0x8c0c85b5)
        {{0x8341, 0x834a, 0x8354, 0x835e, 0x8369, 0x836e, 0x837d, 0x8384, 0x8389, 0x838f, 0x8340, 0x8383, 0x817c, 0x8181, 0x8140, 0x8140},
         {0x8343, 0x834c, 0x8356, 0x8360, 0x836a, 0x8371, 0x837e, 0x814a, 0x838a, 0x8392, 0x8342, 0x8362, 0x8196, 0x8168, 0x8183, 0x8184},
         {0x8345, 0x834e, 0x8358, 0x8363, 0x836b, 0x8374, 0x8380, 0x8386, 0x838b, 0x8393, 0x8344, 0x8385, 0x8165, 0x8166, 0x8162, 0x814f},
         {0x8347, 0x8350, 0x835a, 0x8365, 0x836c, 0x8377, 0x8381, 0x814b, 0x838c, 0x8142, 0x8346, 0x838e, 0x8149, 0x8148, 0x8140, 0x8140},
         {0x8349, 0x8352, 0x835c, 0x8367, 0x836d, 0x837a, 0x8382, 0x8388, 0x838d, 0x8141, 0x8348, 0x8387, 0x816d, 0x816e, 0x8140, 0x8140}}
    };
    static int kbPageCount(int lang) { return lang == 0 ? 2 : 3; }
    static uint16_t kbSjisKey(int lang, int page, int row, int col) {
        if (lang != 5 || page < 0 || page > 1 || row < 0 || row > 4 || col < 0 || col > 15) return 0;
        const uint16_t code = kKbJaKana[page][row][col];
        return code == 0x8140 ? 0 : code;
    }
    static const char* kbTypedRow(int lang, int page, int row) {
        if (lang == 5) return kKbTypedLang[0][2][std::clamp(row, 0, 4)];   // Japanese page 2 is ASCII/symbols (0x8c0c865a)
        const int li = kbLangIndex(lang);
        const int p = std::clamp(page, 0, kbPageCount(lang) - 1);
        return kKbTypedLang[li][p][std::clamp(row, 0, 4)];
    }
    static constexpr const char* kKbPhrases[12] = {"OK!", "Hello!", "Nice to meet you!", "Let's play a game!", "I'll create a team.", "May I join?", "Let's start!",
                                                   "Congrats! You're good!", "Play again?", "I need to go.", "How about one more game?", "See you later!"};
    static bool kbWideRow(int row) { return row == 0 || row == 1 || row == 4 || row == 5; }
    void kbMove(int dx, int dy) {   // the highlight wraps both ways; a wide key is one stop (Flycast: Left from '`' lands on Delete, Up from row 0 on row 5)
        int row = titleKey / 16, col = titleKey % 16;
        if (dx) { const int span = kbWideRow(row) ? 15 : 16; col = (std::min(col, span - 1) + dx + span) % span; }
        if (dy) { row = (row + dy + 6) % 6; if (kbWideRow(row)) col = std::min(col, 14); }
        titleKey = row * 16 + col;
    }
    static bool isSjisLead(unsigned char c) { return (c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc); }
    static int sjisCharLenAt(const std::string& s, int pos) {
        if (pos < 0 || pos >= (int)s.size()) return 0;
        return (isSjisLead((unsigned char)s[pos]) && pos + 1 < (int)s.size()) ? 2 : 1;
    }
    static int sjisPrevStep(const std::string& s, int pos) {
        if (pos <= 0) return 0;
        return (pos >= 2 && isSjisLead((unsigned char)s[pos - 2])) ? 2 : 1;
    }
    void kbPut(char c) {   // the field overwrites at its cursor (Flycast: "``", Left x2, '=', then OK! leaves "=OK!")
        if (titleCursor >= titleMax) return;
        const int oldLen = sjisCharLenAt(titleInput, titleCursor);
        if (oldLen > 0) titleInput.replace((size_t)titleCursor, (size_t)oldLen, 1, c);
        else titleInput.push_back(c);
        ++titleCursor;
    }
    void kbPutSjis(uint16_t code) {
        if (!code || titleCursor + 2 > titleMax) return;
        const char buf[2] = {(char)(code >> 8), (char)(code & 0xff)};
        const int oldLen = sjisCharLenAt(titleInput, titleCursor);
        if (oldLen == 1 && (int)titleInput.size() >= titleMax) return;
        if (oldLen > 0) titleInput.replace((size_t)titleCursor, (size_t)oldLen, buf, 2);
        else titleInput.append(buf, 2);
        titleCursor += 2;
    }
    void kbBackspace() {
        const int step = sjisPrevStep(titleInput, titleCursor);
        if (step > 0) { titleInput.erase((size_t)(titleCursor - step), (size_t)step); titleCursor -= step; }
    }
    void kbDelete() {
        const int step = sjisCharLenAt(titleInput, titleCursor);
        if (step > 0) titleInput.erase((size_t)titleCursor, (size_t)step);
    }
    void confirmTitle() { titleConfirmed = true; titleEntry = false; SDL_StopTextInput(); if (!titleDone) savePuzzle(); }   // titleDone: the online screens use the keyboard and take the text themselves
    void acceptTitleKey() {   // A on the highlighted key
        const int row = titleKey / 16, col = titleKey % 16;
        if (row == 0) {
            if (col < 12) { for (const char* p = kKbPhrases[col]; *p; ++p) kbPut(*p); }
            else if (col == 12) { if (titleCursor > 0) --titleCursor; }
            else if (col == 13) { if (titleCursor < (int)titleInput.size()) ++titleCursor; }
            else kbBackspace();
            return;
        }
        if (col >= 14 && row == 1) { kbDelete(); return; }
        if (col >= 14 && row == 4) { kbPut(' '); return; }
        if (col >= 14 && row == 5) { confirmTitle(); return; }
        const int lang = gApp ? gApp->lang : 0;
        if (const uint16_t code = kbSjisKey(lang, titlePage, row - 1, col)) {
            if (!(kbWideRow(row) && col >= 14)) kbPutSjis(code);
            return;
        }
        const char* typed = kbTypedRow(lang, titlePage, row - 1);
        if (col < (int)strlen(typed) && !(kbWideRow(row) && col >= 14)) kbPut(typed[col]);
    }
    int music() override { return 11; }   // Puzzle Edit init 0x8c02dcc6 queues CD track 15 (song index = track - 4)
    bool onBackButton(App& a) override {
        if (titleEntry) { titleEntry = false; SDL_StopTextInput(); fileScreen = 7; a.playSfx(3); return true; }
        if (fileScreen) { fileKey(a, false, false, true, false); return true; }
        if (dialog) { edit(1); return true; }
        if (paused) { paused = false; pauseQuit = false; a.playSfx(2); return true; }
        paused = true; pauseQuit = false; a.playSfx(4); return true;
    }
    void event(App& a, const SDL_Event& e) override {
        if (titleEntry) {   // Flycast: X backspaces, Y leaves the comment alone, Start saves.
            const int oldKey = titleKey, oldCursor = titleCursor, oldPage = titlePage;
            const bool key = e.type == SDL_KEYDOWN && !e.key.repeat, pad = e.type == SDL_CONTROLLERBUTTONDOWN;
            if (e.type == SDL_TEXTINPUT) { for (const unsigned char* p = (const unsigned char*)e.text.text; *p; ++p) if (*p >= 0x20 && *p <= 0x7e) kbPut((char)*p); }   // port: a PC keyboard types directly
            else if (key) {
                const SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_RETURN) confirmTitle();
                else if (k == SDLK_ESCAPE) { titleEntry = false; SDL_StopTextInput(); fileScreen = 7; }   // B 'Previous': back to the slot list
                else if (k == SDLK_BACKSPACE) kbBackspace();
                else if (k == SDLK_DELETE) kbDelete();
                else if (k == SDLK_LEFT) { titleCursor -= sjisPrevStep(titleInput, titleCursor); }
                else if (k == SDLK_RIGHT) { titleCursor += sjisCharLenAt(titleInput, titleCursor); }
                else if (k == SDLK_PAGEUP || k == SDLK_PAGEDOWN) titlePage = (titlePage + 1) % kbPageCount(a.lang);
            } else if (pad) {
                switch (e.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: kbMove(-1, 0); break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: kbMove(1, 0); break;
                case SDL_CONTROLLER_BUTTON_DPAD_UP: kbMove(0, -1); break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: kbMove(0, 1); break;
                case SDL_CONTROLLER_BUTTON_A: acceptTitleKey(); break;
                case SDL_CONTROLLER_BUTTON_X: kbBackspace(); break;
                case SDL_CONTROLLER_BUTTON_B: titleEntry = false; SDL_StopTextInput(); fileScreen = 7; break;   // "Previous": back to the slot list
                case SDL_CONTROLLER_BUTTON_START: confirmTitle(); break;
                case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: titlePage = (titlePage + 1) % kbPageCount(a.lang); break;
                default: break;
                }
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {   // port: click a key (key r, c at (32 + 28c, 286 + 28r))
                float lx = (float)e.button.x, ly = (float)e.button.y;
                if (!a.headless) { SDL_RenderSetLogicalSize(a.ren, 640, 480); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly); }
                const int dx = (int)lx - 32, dy = (int)ly - 286;
                if (dx >= 0 && dy >= 0 && dx < 448 && dy < 168) {
                    const int row = dy / 28, col = std::min(dx / 28, kbWideRow(dy / 28) ? 14 : 15);
                    titleKey = row * 16 + col; acceptTitleKey();
                } else if (lx >= 488 && lx < 626 && ly >= 316 && ly < 464) {
                    if (ly < 364) titlePage = (titlePage + 1) % kbPageCount(a.lang);
                    else if (ly < 412) confirmTitle();
                    else { titleEntry = false; SDL_StopTextInput(); fileScreen = 7; }
                }
            }
            // FUN_8c01203a stores each cue at slot +36 in the ring at 0x8c1869ec.
            if (!titleEntry) {
                if (!titleConfirmed) a.playSfx(3); // Previous. Saving supplies its own cue.
            } else if (pad && titleKey != oldKey) a.playSfx(0);
            else if (titleCursor != oldCursor || titlePage != oldPage ||
                     (pad && e.cbutton.button == SDL_CONTROLLER_BUTTON_A && titleKey == 30) ||
                     (key && e.key.keysym.sym == SDLK_DELETE)) a.playSfx(1);
            return;
        }
        const bool start = (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_p) || (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_START);
        if (paused) {   // the Puzzle pause overlay (RESUME / QUIT; Left / Right move, A confirms, Start resumes), Flycast local/modecap/pe frames 2500 / 2560
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                float lx = 0, ly = 0; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
                if (lx >= 200 && lx < 470 && ly >= 305 && ly < 435) { paused = false; pauseQuit = false; a.playSfx(2); }
                else if (lx >= 555 && lx < 830 && ly >= 305 && ly < 435) { a.playSfx(2); paused = false; pauseQuit = false; leave = true; }
                return;
            }
            const bool l = (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_LEFT) || (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT);
            const bool r = (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_RIGHT) || (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
            const bool ok = (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_z)) || (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_A);
            if (l || r) { pauseQuit = r; a.playSfx(0); }
            else if (start) { paused = false; pauseQuit = false; a.playSfx(2); }
            else if (ok) { a.playSfx(2); if (pauseQuit) leave = true; else paused = false; pauseQuit = false; }
            return; }
        if (fileScreen) {
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                float lx = 0, ly = 0; SDL_RenderSetLogicalSize(a.ren, 640, 480); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
                if (fileScreen == 3 || fileScreen == 4 || fileScreen == 5 || fileScreen == 6) {
                    fileKey(a, false, false, false, true);
                } else if (fileConfirm) {
                    if (lx >= 360 && lx < 515 && ly >= 258 && ly < 335) fileKey(a, false, false, ly >= 297, ly < 297);
                } else if (slotListActive()) {
                    const bool save = fileScreen == 7;
                    int& cur = save ? slotCursor : listCursor;
                    int& top = save ? slotTop : listTop;
                    const int rows = save ? vms::kEditSlots : (int)listRows.size();
                    if (lx >= 24 && lx < 208 && ly >= 80 && ly < 113) { if (top > 0) { --top; cur = std::min(cur, top + 11); a.playSfx(0); } }
                    else if (lx >= 24 && lx < 208 && ly >= 425 && ly < 464) { if (top + 12 < rows) { ++top; cur = std::max(cur, top); a.playSfx(0); } }
                    else if (lx >= 24 && lx < 208 && ly >= 113 && ly < 425) {
                        const int idx = top + (int)((ly - 113) / 26);
                        if (idx >= 0 && idx < rows) {
                            if (cur == idx || ccrIsTouchMouse(e)) { cur = idx; fileKey(a, false, false, false, true); }
                            else { cur = idx; a.playSfx(0); }
                        }
                    } else {
                        const SDL_FRect leg = legendQuad();
                        if (lx >= leg.x - 8 && lx < leg.x + leg.w + 8 && ly >= leg.y - 8 && ly < leg.y + leg.h + 8)
                            fileKey(a, false, false, ly >= leg.y + leg.h * 0.55f, ly < leg.y + leg.h * 0.55f);
                    }
                }
                return;
            }
            if (slotListActive()) {
                if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                    if (e.key.keysym.sym == SDLK_LEFT) legendLeft = true;
                    if (e.key.keysym.sym == SDLK_RIGHT) legendLeft = false;
                } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                    if (e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT) legendLeft = true;
                    if (e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) legendLeft = false;
                }
            }
            const bool up = (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_UP) || (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_UP);
            const bool down = (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_DOWN) || (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN);
            const bool cancel = (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_ESCAPE || e.key.keysym.sym == SDLK_BACKSPACE || e.key.keysym.sym == SDLK_x)) || (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_B);
            const bool ok = (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_z)) || (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_A);
            fileKey(a, up, down, cancel, ok);
            return; }
        if (start) { paused = true; a.playSfx(4); return; }
        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) { ff = false; return; }
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            float lx6 = 0, ly6 = 0; SDL_RenderSetLogicalSize(a.ren, 640, 480); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx6, &ly6);
            if (dialog) {
                if (lx6 >= 336 && lx6 < 512 && ly6 >= 274 && ly6 < 372) edit(ly6 < 323 ? 0 : 1);
                return;
            }
            if (lx6 >= 20 && lx6 < 116 && ly6 >= 20 && ly6 < 176) { paused = true; pauseQuit = false; a.playSfx(4); return; }
            if (lx6 >= 24 && lx6 < 116 && ly6 >= 180 && ly6 < 420) {
                const int t = std::clamp((int)((ly6 - 180) / 30), 0, 7);
                if (tool != t) { tool = t; stepCue(); }
                else if (tool <= 1) edit(0);
                return;
            }
            if (lx6 >= 110 && lx6 < 636 && ly6 >= 398 && ly6 < 476) {
                const int btn = std::clamp((int)((lx6 - 113.2f) / ((631.9f - 113.2f) * 0.25f)), 0, 3);
                edit(btn);
                return;
            }
            float lxg = 0, lyg = 0; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lxg, &lyg);
            const int gx = (int)std::floor((lxg - field.left) / field.cell), gy = (int)std::floor((lyg - field.top) / field.cell);
            if (gx >= 0 && gx < kCols && gy >= 0 && gy < kRows && !playing) {
                cx = gx; cy = gy;
                if (tool >= 2) edit(0);
                return;
            }
        }
        if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_ESCAPE) leave = true;
        else if (e.type == SDL_KEYUP && e.key.keysym.sym == SDLK_c) ff = false;
        else if (e.type == SDL_CONTROLLERBUTTONUP && e.cbutton.button == SDL_CONTROLLER_BUTTON_X) ff = false;
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_z)) edit(0);
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_BACKSPACE || e.key.keysym.sym == SDLK_x)) edit(1);
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_c) edit(2);
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_v) edit(3);
        else if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_A) edit(0);
        else if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_B) edit(1);
        else if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_X) edit(2);
        else if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_Y) edit(3);
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_LEFT || e.key.keysym.sym == SDLK_RIGHT || e.key.keysym.sym == SDLK_UP || e.key.keysym.sym == SDLK_DOWN)) move(e.key.keysym.sym == SDLK_RIGHT ? 1 : e.key.keysym.sym == SDLK_LEFT ? -1 : 0, e.key.keysym.sym == SDLK_DOWN ? 1 : e.key.keysym.sym == SDLK_UP ? -1 : 0);
        else if (e.type == SDL_CONTROLLERBUTTONDOWN && (e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT || e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_UP || e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN)) move(e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? 1 : e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? -1 : 0, e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN ? 1 : e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_UP ? -1 : 0);
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_e || e.key.keysym.sym == SDLK_PAGEDOWN)) tool = (tool + 1) & 7, stepCue();
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_q || e.key.keysym.sym == SDLK_PAGEUP)) tool = (tool + 7) & 7, stepCue();
        else if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) tool = (tool + 1) & 7, stepCue();
        else if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) tool = (tool + 7) & 7, stepCue(); }
    void tick(App& a) override { runScript(); ++ticks; if (getenv("CCR_EDIT_PAUSE")) { paused = true; pauseQuit = atoi(getenv("CCR_EDIT_PAUSE")) == 2; } if (paused) return; if (const char* f = getenv("CCR_EDIT_FF")) ff = ticks >= atoi(f);   // headless: F.F. held from this tick
        if (slotListActive()) {
            const float target = legendLeft ? 26.f : 140.f; // 0x8c0304f8, position at 0x8c22f084
            legendX = std::abs(target - legendX) <= 1.f ? target : (target + legendX) * .5f;
        }
        if (fileScreen == 8 && savingAge > 0 && --savingAge == 0) fileScreen = 0;   // a headless CCR_EDIT_FILES screen 8 (age 0) stays up
        puzzleAudioRequests.beginFrame();   // share the original five mouse-entry requests across both F.F. simulation passes
        for (int pass = 0; pass < (ff && playing ? 2 : 1); ++pass) tickPass(a); }
    void tickPass(App& a) { if (playing && endAge < 0 && failureAge < 0) { ++playTicks; sim.events.clear(); sim.tick(); a.stepAngles(sim);
            puzzleAudioRequests.afterSimulationPass(sim.events, [&](int cue) { if (sfx) sfx(cue); else a.playSfx(cue); });   // original mouse/cat task calls at 0x8c019678 / 0x8c011532
            int alive = 0, mice = 0; for (auto& e : sim.ents) if (e.mouse) { ++mice; if (e.alive && !e.done) ++alive; }
            if (mice && alive == 0 && sim.saved == mice && sim.killed == 0) { endAge = 0; saved = true; a.playSfx(21); if (a.headless && getenv("CCR_EDIT_TRACE")) printf("edit clear at play tick %d\n", playTicks); }   // all mice home: the Puzzle launch runs (0x8c01b8a0 / 0x8c01b9a0), then the editor restarts
            else if (sim.killed > 0 || sim.catsInRocket > 0) { failureAge = 0; a.playSfx(27); if (a.headless && getenv("CCR_EDIT_TRACE")) printf("edit failure at play tick %d\n", playTicks); }   // mode-8 failure branch 0x8c02df40: a lost mouse (0x8c019d8e) or a cat in a rocket (0x8c011998) creates the focus ring (0x8c02c600), cue 27. A cat in a hole is not a failure (see PuzzleMode::tick)
        } else if (failureAge >= 0) {
            sim.events.clear();
            ++sim.now;
            sim.tickEffects();   // the original task server keeps the death/entry animation alive while Puzzle Edit holds the failure phase
            puzzleAudioRequests.afterSimulationPass(sim.events, [&](int cue) { if (sfx) sfx(cue); else a.playSfx(cue); });
            a.stepAngles(sim, true);   // death spin/held pose continues without advancing gameplay or the global character clock
            if (++failureAge >= kFailureEndAge()) stopPlay();
        }
        else if (endAge >= 0) { ++endAge; a.stepAngles(sim, true); for (int c = 0; c < kCols * kRows; ++c) if (st.tiles[c] == T_Rocket) lids[c].tick(a.globalTime, c); if (endAge >= kEndAge()) stopPlay(); }
        else if (!fileScreen) a.stepAngles(sim);
        else if (fileScreen == 1 || fileScreen == 2 || fileScreen == 7) {
            const bool save = fileScreen == 7;
            if (const VmsPuzzle* p = save ? (slotUsed[slotCursor] ? &slotPuzzle[slotCursor] : nullptr) : rowPuzzle(listCursor)) {
                Sim pieces; pieces.load(puzzleStage(*p)); a.stepAngles(pieces);
            }
        }
    }
    int failureFocusTarget() const {
        if (sim.lastKilledMouse >= 0) return sim.lastKilledMouse;
        return sim.lastCatInRocket;
    }
    static int kFailureEndAge() { static const int v = getenv("CCR_EDIT_FAILURE_END") ? atoi(getenv("CCR_EDIT_FAILURE_END")) : 120; return v; }
    // restart age after the clear: between Flycast frames 3203 and 3207 (local/modecap/play2), i.e. 123-126; the code that ends it is unread
    static int kEndAge() { static const int v = getenv("CCR_EDIT_END") ? atoi(getenv("CCR_EDIT_END")) : 125; return v; }
    // Buttons 0..3 = Dreamcast A, B, X, Y. Rockets (tool 6) and Holes (7): A sets the tile on the cursor cell, B deletes it (Flycast local/modecap/ed3). Walls (2): the four
    // Facing buttons toggle the south, east, west and north wall edge of the cursor cell (local/modecap/wl: RAM lattice words flip 0 <-> 1, a repeat A clears the south wall).
    // Mice (3) and Cats (4): Facing places a start tile in that direction; Solution (5) places an arrow. Repeating the same facing removes it. Original object caps are enforced (FUN_8c031f0a; error strings 0x8c0bff52..ffc9).
    // The three lists (save 0x8c02fa60, load 0x8c030c00, delete 0x8c02ffc0): Up / Down move one row without wrapping (cue 0), scrolling a 12-row window;
    // B leaves (cue 3); A on Load / Delete asks 'Are you sure?' and on Save picks the slot, asking first when it would overwrite another file (cue 4).
    // In a question A is Yes (cue 2) and B is No (cue 3), back to the list.
    void fileKey(App& a, bool up, bool down, bool cancel, bool ok) {
        const bool save = fileScreen == 7, lists = save || fileScreen == 1 || fileScreen == 2;
        if (fileScreen == 8) return;   // the saving message takes no input
        if (!lists) { if (ok || cancel) { if (fileScreen == 4) a.playSfx(3); fileScreen = 0; } return; }
        if (fileConfirm) {
            if (cancel) { fileConfirm = false; a.playSfx(3); }
            else if (ok) { if (save) { a.playSfx(2); openKeyboard(); } else if (fileScreen == 1) loadSelected(); else deleteSelected(); }
            return; }
        if (up || down) {
            int& cur = save ? slotCursor : listCursor; int& top = save ? slotTop : listTop; const int n = save ? vms::kEditSlots : (int)listRows.size();
            const int next = cur + (down ? 1 : -1); if (next < 0 || next >= n) return;
            cur = next; if (cur < top) top = cur; if (cur >= top + 12) top = cur - 11;
            a.playSfx(0);
            a.playSfx(0); // two ring entries on the same frame for all three lists
            return; }
        if (cancel) { fileScreen = 0; a.playSfx(3); return; }
        if (!ok) return;
        if (!save) { fileConfirm = true; a.playSfx(4); return; }
        if (slotUsed[slotCursor] && slotCursor != currentSlot) { fileConfirm = true; a.playSfx(4); return; }   // 'Puzzle data exists. ... Are you sure?'
        a.playSfx(2); openKeyboard();
    }
    void startPlay() { if (!editorHasMouse(st.tiles)) { fileScreen = 6; if (gApp) gApp->playSfx(4); if (gApp && gApp->headless && getenv("CCR_EDIT_TRACE")) puts("edit play rejected: no mouse"); return; } sim.load(st); if (gApp) gApp->resetEntityAnim(); for (auto& ar : arrows) sim.placeArrow(ar[0], ar[1], ar[2]); prev.clear(); playing = true; playTicks = 0; }   // tool 1, Dreamcast A: original Puzzle Edit rejects Play with no mouse (text 0x8c0bff0c; edit handler FUN_8c031f0a)
    void stopPlay() { playing = false; endAge = failureAge = -1; lids = {}; sim.load(st); for (auto& ar : arrows) sim.placeArrow(ar[0], ar[1], ar[2]); prev.clear(); }   // Dreamcast B; clear and failure phases also restore the editor
    void refreshPuzzleFiles(bool includeImports = false) {
        savedPuzzles.clear(); puzzlePaths.clear(); puzzleSlots.clear(); if (!gApp) return;
        const std::string dir = gApp->saveDir + "/puzzle_edit"; std::error_code ec; if (!gApp->testRun) std::filesystem::create_directories(dir, ec);
        std::vector<std::string> paths;
        auto collectPacks = [&](const std::string& folder) { std::error_code scanError; if (std::filesystem::is_directory(folder, scanError)) for (const auto& e : std::filesystem::directory_iterator(folder, scanError)) { std::string ext = e.path().extension().string(); for (char& c : ext) c = (char)tolower((unsigned char)c); if (ext == ".vms") paths.push_back(e.path().string()); } };
        collectPacks(dir); if (includeImports) collectPacks(gApp->saveDir + "/imports");
        std::sort(paths.begin(), paths.end()); paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
        for (const auto& path : paths) { FILE* f = fopen(path.c_str(), "rb"); if (!f) continue; std::vector<uint8_t> bytes; uint8_t buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + n); fclose(f); std::vector<VmsPuzzle> pack; if (vms::readPack(bytes, pack) > 0) for (size_t slot = 0; slot < pack.size(); ++slot) { puzzlePaths.push_back(path); puzzleSlots.push_back((int)slot); savedPuzzles.push_back(pack[slot]); } }
        fileIndex = savedPuzzles.empty() ? 0 : std::min(fileIndex, (int)savedPuzzles.size() - 1);
        slotUsed.fill(false);
        for (int s = 0; s < vms::kEditSlots; ++s) { std::vector<uint8_t> bytes; if (readWholeFile(slotPath(s), bytes)) { VmsPuzzle q; if (vms::readEditFile(bytes, q) == s + 1) { slotPuzzle[s] = q; slotUsed[s] = true; } } }
        listRows.clear(); for (int s = 0; s < vms::kEditSlots; ++s) if (slotUsed[s]) listRows.push_back(s);
        for (int k = 0; k < (int)savedPuzzles.size(); ++k) if (includeImports || puzzlePaths[k].find("imports") == std::string::npos) listRows.push_back(100 + k);   // port extras: the old single pack, and imported packs for Load
        listCursor = listRows.empty() ? 0 : std::min(listCursor, (int)listRows.size() - 1); listTop = std::max(0, std::min(listTop, listCursor));
        if (listCursor >= listTop + 12) listTop = listCursor - 11;
    }
    std::string slotPath(int s) const { char n[32]; snprintf(n, sizeof n, "/puzzle_edit/CCRE%02d", s + 1); return gApp ? gApp->saveDir + n + ".VMS" : std::string(); }
    static bool readWholeFile(const std::string& path, std::vector<uint8_t>& bytes) { bytes.clear(); if (path.empty()) return false; FILE* f = fopen(path.c_str(), "rb"); if (!f) return false; uint8_t buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + n); fclose(f); return true; }
    const VmsPuzzle* rowPuzzle(int row) const { if (row < 0 || row >= (int)listRows.size()) return nullptr; const int r = listRows[row]; return r < 100 ? &slotPuzzle[r] : r - 100 < (int)savedPuzzles.size() ? &savedPuzzles[r - 100] : nullptr; }
    std::string rowName(int row) const { const int r = listRows[row]; if (r < 100) return vms::editFileName(r + 1);
        const std::string& path = puzzlePaths[r - 100]; std::string stem = std::filesystem::path(path).stem().string(); char n[24]; snprintf(n, sizeof n, "%.8s#%02d", stem.c_str(), puzzleSlots[r - 100] + 1); return n; }   // port-only label for pack entries
    void openFiles(int action) { refreshPuzzleFiles(action == 1); fileConfirm = false; emptyFileAction = action; fileScreen = listRows.empty() ? 4 : action; if (gApp) gApp->playSfx(listRows.empty() ? 0 : 2); }   // Load 0x8c030c00 / Delete 0x8c02ffc0 list only the files that exist (0x8c04d4e0)   // imported VMS packs are load sources, never Delete targets
    const char* noDataPrompt() const { return emptyFileAction == 2 ? "Select a file to delete." : "Select a file to load."; }
    static Stage puzzleStage(const VmsPuzzle& p) {
        Stage st{};
        memcpy(st.tiles, p.tiles, sizeof st.tiles);
        for (int r = 0; r < 10; ++r) for (int c = 0; c < kCols; ++c) st.hw[r * kCols + c] = p.walls[25 * r + c];
        for (int r = 0; r < kRows; ++r) for (int c = 0; c < 13; ++c) st.vw[r * 13 + c] = p.walls[25 * r + 12 + c];
        return st;
    }
    void applyPuzzle(const VmsPuzzle& p) {
        st = puzzleStage(p);
        arrows.clear();
        for (const auto& ar : p.arrows) if (ar.x < kCols && ar.y < kRows) arrows.push_back({ar.x, ar.y, ar.dir});
        saved = false; playing = false; endAge = -1; sim.load(st); for (auto& ar : arrows) sim.placeArrow(ar[0], ar[1], ar[2]); prev.clear(); fileScreen = 0;
    }
    void loadSelected() { const VmsPuzzle* p = rowPuzzle(listCursor); if (!p) return; const int r = listRows[listCursor]; const VmsPuzzle q = *p; applyPuzzle(q);
        if (r < 100) { currentSlot = r; currentComment = q.title; } fileConfirm = false; if (gApp) gApp->playSfx(2); }
    void deleteSelected() {
        if (listCursor < 0 || listCursor >= (int)listRows.size()) return;
        if (listRows[listCursor] < 100) {   // a slot file: remove it (and its VMI); the list stays, or 'No puzzle data!' when it was the last (Flycast delyes)
            const int s = listRows[listCursor]; std::error_code ec; const std::string path = slotPath(s); std::filesystem::remove(path, ec); std::filesystem::remove(path.substr(0, path.size() - 4) + ".VMI", ec);
            if (s == currentSlot) currentSlot = -1;
            fileConfirm = false; refreshPuzzleFiles(); fileScreen = listRows.empty() ? 4 : 2; if (gApp) gApp->playSfx(2); return; }
        fileIndex = listRows[listCursor] - 100;
        if (fileIndex < 0 || fileIndex >= (int)puzzlePaths.size()) return;
        const std::string path = puzzlePaths[fileIndex]; const int slot = puzzleSlots[fileIndex]; std::vector<uint8_t> bytes; FILE* f = fopen(path.c_str(), "rb"); if (!f) { fileScreen = 5; return; } uint8_t buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + n); fclose(f);
        std::vector<VmsPuzzle> pack; if (vms::readPack(bytes, pack) <= 0 || slot >= (int)pack.size()) { fileScreen = 5; return; } pack.erase(pack.begin() + slot);
        std::error_code ec; if (pack.empty()) { std::filesystem::remove(path, ec); const std::string vmi = path.substr(0, path.size() - 4) + ".VMI"; std::filesystem::remove(vmi, ec); }
        else { const std::vector<uint8_t> replacement = vms::writePack(pack, bytes.data()); if (!writeFileAtomic(path, replacement)) { fileScreen = 5; return; } }
        fileConfirm = false; refreshPuzzleFiles(); fileScreen = listRows.empty() ? 4 : 2; if (gApp) gApp->playSfx(2);
    }
    void drawPuzzleTitle(App& a, const std::string& source, int index, int y, int shade) const {
        const bool hasAnsi = a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() == 95;
        const std::string title = hasAnsi && !source.empty() && a.dcTitleGlyphsAvailable(source)
            ? source : puzzleTitleForAsciiUi(source, index);
        const std::string label = std::to_string(index + 1) + ".  " + title;
        if (!hasAnsi) {
            a.text(label, (640 - a.textWidth(label, 20)) / 2, y, 20, shade);
            return;
        }
        int width = 0;
        for (size_t i = 0; i < label.size(); ++i) {
            const unsigned char c = (unsigned char)label[i];
            if (((c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xef)) && i + 1 < label.size()) { ++i; width += 24; }
            else width += 12;
        }
        int x = (640 - width) / 2;
        SDL_SetTextureColorMod(a.dcBiosAnsi.tex, (Uint8)shade, (Uint8)shade, (Uint8)shade);
        if (a.dcBiosSjis.tex) SDL_SetTextureColorMod(a.dcBiosSjis.tex, (Uint8)shade, (Uint8)shade, (Uint8)shade);
        for (size_t i = 0; i < label.size(); ++i) {
            const unsigned char c = (unsigned char)label[i];
            if (((c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xef)) && i + 1 < label.size()) {
                const uint16_t code = (uint16_t)(c << 8 | (unsigned char)label[++i]);
                const auto it = std::lower_bound(a.dcSjisCodes.begin(), a.dcSjisCodes.end(), code);
                if (a.dcBiosSjis.tex && it != a.dcSjisCodes.end() && *it == code && (size_t)(it - a.dcSjisCodes.begin()) < a.dcBiosSjis.fr.size()) {
                    const SDL_Rect dst{x, y, 24, 24}; SDL_RenderCopy(a.ren, a.dcBiosSjis.tex, &a.dcBiosSjis.fr[it - a.dcSjisCodes.begin()], &dst);
                }
                x += 24;
            } else {
                if (c > 0x20 && c <= 0x7e) { const SDL_Rect dst{x, y, 12, 24}; SDL_RenderCopy(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[c - 0x20], &dst); }
                x += 12;
            }
        }
        SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 255, 255, 255);
        if (a.dcBiosSjis.tex) SDL_SetTextureColorMod(a.dcBiosSjis.tex, 255, 255, 255);
    }
    bool puzzleCanSave() const {
        int mice = 0; for (int t : st.tiles) if (t >= T_MouseS && t < T_MouseS + 4) ++mice;
        Sim check; check.load(st); for (const auto& ar : arrows) check.placeArrow(ar[0], ar[1], ar[2]);
        for (int i = 0; i < 3600 && mice && check.saved < mice && check.killed == 0; ++i) check.tick();
        return mice && check.saved == mice && !check.killed && !check.catsInRocket && arrows.size() <= 12;
    }
    void beginTitleEntry() {
        refreshPuzzleFiles();
        if (!puzzleCanSave()) { fileScreen = 3; if (gApp) gApp->playSfx(4); return; }
        if (!gApp || gApp->testRun) { fileScreen = 5; return; }
        fileConfirm = false; fileScreen = 7;   // 'Select a location to save data.' (0x8c02fa60)
        gApp->playSfx(2);
    }
    void openKeyboard() {   // A on a free slot, the current file's slot, or Yes to overwrite: the keyboard starts from the current puzzle's comment (0x8c02fc9c)
        saveSlot = slotCursor; fileScreen = 0; fileConfirm = false;
        titleInput = currentComment; while (!titleInput.empty() && titleInput.back() == ' ') titleInput.pop_back();
        titleKey = 16; titleCursor = 0; titlePage = 0; titleConfirmed = false; titleEntry = true; SDL_StartTextInput();
    }
    VmsPuzzle currentPuzzle(int titleNumber) const {
        VmsPuzzle p; memcpy(p.tiles, st.tiles, sizeof p.tiles);
        for (int r = 0; r < 10; ++r) for (int c = 0; c < kCols; ++c) p.walls[25 * r + c] = st.hw[r * kCols + c];
        for (int r = 0; r < kRows; ++r) for (int c = 0; c < 13; ++c) p.walls[25 * r + 12 + c] = st.vw[r * 13 + c];
        for (const auto& ar : arrows) if (ar[0] >= 0 && ar[0] < kCols && ar[1] >= 0 && ar[1] < kRows && ar[2] >= 0 && ar[2] < 4) p.arrows.push_back({(uint8_t)ar[0], (uint8_t)ar[1], (uint8_t)ar[2]});
        if (titleConfirmed) p.title = titleInput; else { char title[21]; snprintf(title, sizeof title, "Puzzle %02d", titleNumber); p.title = title; } return p;
    }
    bool exportVmsPair(const std::string& dir, int slot1Based) const {
        if (slot1Based < 1 || slot1Based > vms::kEditSlots) return false;
        std::error_code ec; std::filesystem::create_directories(dir, ec);
        const std::vector<uint8_t> vmsBytes = vms::writeEditFile(currentPuzzle(slot1Based), slot1Based);
        if (vmsBytes.empty()) return false;
        char base[16]; snprintf(base, sizeof base, "CCRE%02d", slot1Based);
        const std::string prefix = dir + "/" + base;
        return writeFileAtomic(prefix + ".VMS", vmsBytes) &&
               writeFileAtomic(prefix + ".VMI", vms::writeVmi(vmsBytes.size(), base, vms::editFileName(slot1Based)));
    }
    void savePuzzle() {   // the keyboard's Done: write CHU_CHU__Enn ('Now saving puzzle data!!'), then back to the editor with Save OK
        if (!puzzleCanSave()) { fileScreen = 3; if (gApp) gApp->playSfx(4); return; }
        if (!gApp || gApp->testRun || saveSlot < 0 || saveSlot >= vms::kEditSlots) { fileScreen = 5; return; }
        std::error_code ec; std::filesystem::create_directories(gApp->saveDir + "/puzzle_edit", ec);
        std::vector<uint8_t> boot; readWholeFile(gApp->root + "/dreamcast/files/1ST_READ.BIN", boot);   // the VMU icon and palette come from the user's own disc (0x8c0b4dda / 0x8c0b501a)
        const bool icon = boot.size() > 0xa501a + 512;
        const std::vector<uint8_t> file = vms::writeEditFile(currentPuzzle(saveSlot + 1), saveSlot + 1, icon ? boot.data() + 0xa4dda : nullptr, icon ? boot.data() + 0xa501a : nullptr);
        const std::string path = slotPath(saveSlot);
        if (file.empty() || !writeFileAtomic(path, file)) { fileScreen = 5; return; }
        char res[8]; snprintf(res, sizeof res, "CCRE%02d", saveSlot + 1);
        writeFileAtomic(path.substr(0, path.size() - 4) + ".VMI", vms::writeVmi(file.size(), res, vms::editFileName(saveSlot + 1)));   // for VMU transfer tools; the VMS alone is the save
        currentSlot = saveSlot; currentComment = currentPuzzle(saveSlot + 1).title; currentComment.resize(20, ' ');
        saved = true; refreshPuzzleFiles(); fileScreen = 8; savingAge = 30; if (gApp) gApp->playSfx(2);   // FUN_8c041240: 'Now saving puzzle data!!' for 30 frames (0x8c240848 = 0x1e; Flycast local/kbcap/out/sv_t 832..860, editor by 870)
    }
    static int editCue(int selectedTool, bool limitError) {
        if (limitError && (selectedTool == 3 || selectedTool == 4 || selectedTool == 5 || selectedTool == 6)) return 4;   // original object/arrow limit branches report cue 4.
        static constexpr int cueOf[8] = {-1, -1, 1, 6, 27, 1, 11, 11};
        return cueOf[selectedTool];
    }
    void edit(int button) {
        if (dialog) {   // File > Create: 'The current puzzle will be lost. Are you sure?' A = Yes clears the board, B = No
            if (button == 0) { st = Stage{}; arrows.clear(); saved = false; sim.load(st); prev.clear(); dialog = false; slotCursor = slotTop = 0; if (gApp && !scripting) gApp->playSfx(2); } else if (button == 1) { dialog = false; if (gApp && !scripting) gApp->playSfx(3); }   // Yes 2, No 3 (Flycast local/modecap/snd2)
            return; }
        if (tool == 0) {
            if (button == 0) { dialog = true; if (gApp && !scripting) gApp->playSfx(4); }
            else if (button == 1) openFiles(2);   // Delete: browse the editor's saved VMU-style puzzle slots
            else if (button == 2) openFiles(1);   // Load: select a saved slot
            else if (button == 3) beginTitleEntry();   // Save: validate, then enter a title before writing the VMS slot
            return; }
        if (tool == 1) { if (button == 0) startPlay(); else if (button == 1) stopPlay(); else if (button == 2) ff = true; return; }   // X = F.F.: two simulation passes per frame while held (Flycast local/modecap/ff)
        if (playing) return;
        uint8_t& t = st.tiles[cy * kCols + cx];
        bool limitError = false;
        if (tool == 6) { if (button == 0) { if (t == T_Rocket) t = T_Floor; else if (editorCanPlaceTile(st.tiles, (size_t)cy * kCols + cx, T_Rocket)) t = T_Rocket; else limitError = true; } else if (button == 1 && t == T_Rocket) t = T_Floor; }   // FUN_8c031f0a: Set on an existing rocket clears it; the 30-rocket check applies only to additions.
        else if (tool == 7) { if (button == 0) t = t == T_Hole ? T_Floor : T_Hole; else if (button == 1 && t == T_Hole) t = T_Floor; }   // the Hole Set handler toggles tile 7 / floor 9.
        else if (tool == 3 || tool == 4) {   // Mice / Cats: the Facing button sets the start direction (RAM cell word 0x3d..0x40 mice, 0x47..0x4a cats = down, left, up, right; stage tile 9 / 13 + offset: 0 down, 1 left, 2 up, 3 right)
            static const int heading[4] = {0, 3, 1, 2};   // tile offset per button, from the Flycast mc frames: Dreamcast A down (tile 9 faces the camera), B right (+3), X left (+1), Y up (+2)
            const uint8_t nt = (uint8_t)((tool == 3 ? T_MouseS : T_CatS) + heading[button]);
            if (t == nt) t = T_Floor;
            else if (editorCanPlaceTile(st.tiles, (size_t)cy * kCols + cx, nt)) t = nt;
            else limitError = true; }   // same facing removes; original caps 100 mice / 20 cats and uses cue 4 on rejected adds (FUN_8c031f0a).
        else if (tool == 5) {   // Solution: FUN_8c02eca0 removes a same-direction arrow, replaces in place, or appends up to 12; a new arrow clears a rocket/hole on its cell.
            static const int dir[4] = {0, 3, 1, 2};
            size_t at = 0;
            while (at < arrows.size() && (arrows[at][0] != cx || arrows[at][1] != cy)) ++at;
            if (at < arrows.size()) {
                if (arrows[at][2] == dir[button]) arrows.erase(arrows.begin() + at);
                else arrows[at][2] = dir[button];
            } else if (editorCanAddArrow(arrows.size())) {
                if (t == T_Rocket || t == T_Hole) t = T_Floor;
                arrows.push_back({cx, cy, dir[button]});
            } else limitError = true; }   // cap branch requests cue 4 (0x8c02eca0); success requests cue 1.
        else if (tool == 2) {
            uint8_t& w = button == 0 ? st.hw[(cy + 1) * kCols + cx] : button == 1 ? st.vw[cy * 13 + cx + 1] : button == 2 ? st.vw[cy * 13 + cx] : st.hw[cy * kCols + cx];
            w ^= 1; }
        if (gApp && !scripting) { const int cue = editCue(tool, limitError); if (cue >= 0) gApp->playSfx(cue); }   // accepted edits: Walls 1, Mice 6, Cats 27, Solution 1, Rockets / Holes 11 (Flycast SE ring local/modecap/snd). Solution cap: cue 4 (FUN_8c02eca0).
        sim.load(st); for (auto& ar : arrows) sim.placeArrow(ar[0], ar[1], ar[2]); prev.clear();
    }
    void runScript() {   // headless: CCR_EDIT_SCRIPT="tool,x,y,A|B|X|Y;..."
        if (scripted) return; scripted = true;
        const char* c = getenv("CCR_EDIT_SCRIPT"); if (!c) return;
        scripting = true; struct Done { bool& f; ~Done() { f = false; } } done{scripting};
        std::string str = c; size_t i = 0;
        while (i < str.size()) { size_t j = str.find(';', i); if (j == std::string::npos) j = str.size(); int tl = 0, x = 0, y = 0; char b = 'A';
            if (sscanf(str.substr(i, j - i).c_str(), "%d,%d,%d,%c", &tl, &x, &y, &b) == 4) { tool = tl & 7; cx = x; cy = y; edit(b == 'A' ? 0 : b == 'B' ? 1 : b == 'X' ? 2 : 3); } i = j + 1; }
    }
    void drawNoPuzzleData(App& a) {
        const Sheet& files = a.dcEditorFiles;
        if (files.tex && files.fr.size() >= 2) {
            SDL_RenderCopy(a.ren, files.tex, &files.fr[0], nullptr);
            auto text = [&](const char* value, int x, int y) {
                // No BIOS does not mean no text: dc_bios_ansi normally holds the generated Roboto Mono fallback, then font57mixed covers a missing atlas.
                const bool hasFont = a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() == 95 &&
                    ((a.dcBiosAnsi.fr[0].w == 12 && a.dcBiosAnsi.fr[0].h == 24) || (a.dcBiosAnsi.fr[0].w == 24 && a.dcBiosAnsi.fr[0].h == 48));   // the cell size, not the sheet size: padded sheets are re-packed
                if (hasFont) {
                    SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 0, 0, 0);
                    for (const unsigned char* c = (const unsigned char*)value; *c; ++c, x += 12)
                        if (*c > 0x20 && *c <= 0x7e) { const SDL_Rect d{x, y, 12, 24}; SDL_RenderCopy(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[*c - 0x20], &d); }
                    SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 255, 255, 255);
                } else {
                    SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255);
                    for (const unsigned char* c = (const unsigned char*)value; *c; ++c, x += 12)
                        if (const uint8_t* glyph = font57mixed(*c)) for (int row = 0; row < 7; ++row) for (int col = 0; col < 5; ++col) if (glyph[row] >> (4 - col) & 1) { SDL_Rect d{x + col * 2, y + row * 3, 2, 3}; SDL_RenderFillRect(a.ren, &d); }
                }
            };
            text(noDataPrompt(), 188, 50);
            text("No puzzle data!", 228, 202);
            SDL_SetTextureColorMod(files.tex, 203, 203, 203);
            const SDL_Rect badge{444, 321, 76, 32};
            SDL_RenderCopy(a.ren, files.tex, &files.fr[1], &badge);
            SDL_SetTextureColorMod(files.tex, 255, 255, 255);
            return;
        }
        SDL_SetRenderDrawColor(a.ren, 30, 34, 48, 255); SDL_RenderClear(a.ren);
        auto centered = [&](const std::string& s, int y, int h, int gray) { a.text(s, (640 - a.textWidth(s, h)) / 2, y, h, gray); };
        centered("Select a file to load.", 118, 24, 255);
        centered("No puzzle data!", 202, 24, 255);
        centered("ENTER / A: OK", 350, 18, 190);
    }
    // The original window: 8 x 8 cyan pieces around (x, y, w, h), 0x8c04e594 (texanim 9-16 = files frames 3-10): corners at x-6 / x+w-2 and y-6 / y+h-2,
    // edges stretched w / 8 and h / 8.
    void drawWindowFrame(App& a, float x, float y, float w, float h) const {
        const Sheet& f = a.dcEditorFiles; if (!f.tex || f.fr.size() < 11) return;
        auto piece = [&](int k, float px, float py, float sx, float sy) { const SDL_FRect d{px, py, 8 * sx, 8 * sy}; SDL_RenderCopyF(a.ren, f.tex, &f.fr[k], &d); };
        piece(7, x - 6, y - 6, 1, 1); piece(3, x, y - 6, w / 8, 1); piece(8, x + w - 2, y - 6, 1, 1); piece(6, x + w - 2, y, 1, h / 8);
        piece(9, x + w - 2, y + h - 2, 1, 1); piece(4, x, y + h - 2, w / 8, 1); piece(10, x - 6, y + h - 2, 1, 1); piece(5, x - 6, y, 1, h / 8);
    }
    void biosText(App& a, const std::string& s, int x, int y, Uint8 r, Uint8 g, Uint8 b, bool thin = false, float dy = 0.0f) const {   // the BIOS 12 x 24 ANSI font (generated look-alike without a BIOS)
        const Sheet& f = thin && a.dcBiosAnsiThin.tex && a.dcBiosAnsiThin.fr.size() == 95 ? a.dcBiosAnsiThin : a.dcBiosAnsi;
        if (!f.tex || f.fr.size() != 95) { SDL_SetRenderDrawColor(a.ren, r, g, b, 255); drawBitmapFallbackText(a.ren, s.c_str(), x, y); return; }
        SDL_SetTextureColorMod(f.tex, r, g, b); if (dy != 0.0f) SDL_SetTextureScaleMode(f.tex, SDL_ScaleModeLinear);
        for (unsigned char c : s) { if (c > 0x20 && c <= 0x7e) { const SDL_FRect d{(float)x, y + dy, 12, 24}; SDL_RenderCopyF(a.ren, f.tex, &f.fr[c - 0x20], &d); } x += 12; }
        SDL_SetTextureColorMod(f.tex, 255, 255, 255); if (dy != 0.0f) SDL_SetTextureScaleMode(f.tex, SDL_ScaleModeNearest);
    }
    // Save / Load / Delete lists (Flycast local/kbcap/out save2, loadf, delf, scroll): the netbackgray screen, prompt at packed (y << 9 | x) 0x6492 / 0x64bc / 0x64b0,
    // the list window (32, 88, 168, 368) filled (8, 8, 128), the green (8, 128, 8) row y = (row - top) * 26 + 113, 28 high, names at (44, 115 + 26 i) in (230, 230, 230)
    // (0x8c04d354 / 0x8c04d4e0), the save list's red arrows (0x8c0c0754: up while top > 0, down while top < 13), then for a file its comment window
    // (224, 88, 241, 25) and its board, or 'No puzzle data!' at 0x1912c.
    void drawSlotScreen(App& a) {
        const Sheet& files = a.dcEditorFiles; const bool save = fileScreen == 7;
        SDL_RenderCopy(a.ren, files.tex, &files.fr[0], nullptr);
        biosText(a, save ? "Select a location to save data." : fileScreen == 1 ? "Select a file to load." : "Select a file to delete.", save ? 146 : fileScreen == 1 ? 188 : 176, 50, 0, 0, 0);
        drawWindowFrame(a, 32, 88, 168, 368);
        SDL_SetRenderDrawColor(a.ren, 8, 8, 128, 255); const SDL_FRect panel{32, 88, 168, 368}; SDL_RenderFillRectF(a.ren, &panel);
        const int cur = save ? slotCursor : listCursor, top = save ? slotTop : listTop, rows = save ? vms::kEditSlots : (int)listRows.size();
        SDL_SetRenderDrawColor(a.ren, 8, 128, 8, 255); const SDL_FRect hl{32, (float)((cur - top) * 26 + 113), 168, 28}; SDL_RenderFillRectF(a.ren, &hl);
        for (int i = 0; i < 12 && top + i < rows; ++i) { const std::string name = save ? vms::editFileName(top + i + 1) : rowName(top + i);
            biosText(a, name, 44, (save ? 116 : 115) + 26 * i, 230, 230, 230, save); }   // the save list's text plane (0x8c0c1208) lands 1 px lower than the load list's (Flycast rows 117 vs 116; scan +1 best: list 17.1 -> 10.2)
        if (save) {
            const SDL_Color red{255, 0, 0, 255};
            auto tri = [&](float y0, float y1) { const SDL_Vertex v[3] = {{{92, y0}, red, {0, 0}}, {{116, y1}, red, {0, 0}}, {{140, y0}, red, {0, 0}}}; SDL_RenderGeometry(a.ren, nullptr, v, 3, nullptr, 0); };
            if (top > 0) tri(112, 88);
            if (top < vms::kEditSlots - 12) tri(432, 456);
        }
        const VmsPuzzle* p = save ? (slotUsed[slotCursor] ? &slotPuzzle[slotCursor] : nullptr) : rowPuzzle(listCursor);
        if (p) {
            drawPreviewBoard(a, *p);
            drawWindowFrame(a, 224, 88, 241, 25);
            SDL_SetRenderDrawColor(a.ren, 8, 8, 128, 255); const SDL_FRect box{224, 88, 241, 25}; SDL_RenderFillRectF(a.ren, &box);
            biosText(a, p->title.substr(0, 20), 224, 88, 230, 230, 230);
        } else biosText(a, "No puzzle data!", 300, 200, 0, 0, 0);
        if (files.fr.size() > 2) {
            SDL_SetTextureColorMod(files.tex, 203, 203, 203);
            const SDL_Rect src{files.fr[2].x, files.fr[2].y, 128, 91};
            const auto dst = legendQuad();
            SDL_RenderCopyF(a.ren, files.tex, &src, &dst);
            SDL_SetTextureColorMod(files.tex, 255, 255, 255);
        }
        if (fileConfirm) drawQuestion(a, save ? std::vector<std::string>{" Puzzle data exists. If you", " continue, the data will be", "overwritten and the old data", " will be lost. Are you sure?"}
                                               : fileScreen == 1 ? std::vector<std::string>{"The current puzzle", "will be lost.", "Are you sure?"} : std::vector<std::string>{"The selected puzzle", "will be deleted.", "Are you sure?"}, save);
    }
    // Measured against the Flycast frames (local/kbcap/out save2_01380, save3/loadf/delf_01460): the legend is pzinfo01 rows 0-90 over 112 x 89 at (512, 365)
    // (crop mean 5.7), the Yes / No box pzinfo02 (112 x 63 texels) over 111 x 61 at (381, 266) on Save and (388, 266) on Load / Delete (5.2-5.4); both shaded 0.8.
    bool legendLeft = false;
    float legendX = 140.f;
    bool slotListActive() const { return !fileConfirm && (fileScreen == 1 || fileScreen == 2 || fileScreen == 7); }
    SDL_FRect legendQuad() const { return {212.f + (legendX - 26.f) * (300.f / 114.f), 365, 112, 89}; }

    void drawQuestion(App& a, const std::vector<std::string>& lines, bool save) const {   // white box (154, 160, 344, 96) = 0x1409a / 0x158; text (8, 8, 132)
        SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255); const SDL_Rect box{154, 160, 344, 96}; SDL_RenderFillRect(a.ren, &box);
        static constexpr SDL_Point load[3] = {{218, 170}, {248, 194}, {248, 221}}, del[3] = {{212, 170}, {230, 194}, {248, 221}};   // 0x154da 0x184f8 0x1baf8 / 0x154d4 0x184e6 0x1baf8
        for (size_t i = 0; i < lines.size(); ++i) {
            const SDL_Point o = save ? SDL_Point{154, 160 + 24 * (int)i} : fileScreen == 1 ? load[i % 3] : del[i % 3];   // Save prints one string from 0x1409a, 24 px a line
            biosText(a, lines[i], o.x, o.y, 8, 8, 132); }
        const Sheet& sh = a.dcEditor;
        if (sh.tex && sh.fr.size() > 5) { SDL_SetTextureColorMod(sh.tex, 203, 203, 203); const SDL_Rect src{sh.fr[5].x, sh.fr[5].y, 112, 63}; const SDL_FRect d{save ? 381.0f : 388.0f, 266, 111, 61}; SDL_RenderCopyF(a.ren, sh.tex, &src, &d); SDL_SetTextureColorMod(sh.tex, 255, 255, 255); }
    }
    // The selected file's board (0x8c02fec0 loads it; floor quad 222..606 x 126..414 in the Flycast stream, 32 px cells).
    void drawPreviewBoard(App& a, const VmsPuzzle& p) {
        static constexpr FieldLayout preview{222.0f * 1.6f, 126.0f * 1.6f, 32.0f * 1.6f, 218.0f / 215.0f};
        const Stage s = puzzleStage(p);
        Sim pieces;
        pieces.load(s);
        std::vector<std::pair<float, float>> positions;
        SDL_RenderSetLogicalSize(a.ren, GW, GH);
        a.board(s, 2, 2, preview);
        a.drawFieldObjects(pieces, positions, 1.f, nullptr, preview, true);
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
    }
    void drawFileOverlay(App& a) {
        if (fileScreen == 4) { drawNoPuzzleData(a); return; }
        if (fileScreen == 8) {   // packed position 0x168b0 = (176, 180), BIOS font, colour 0x18 (black); the string's blank middle line puts 'Do not remove' 48 px lower
            if (a.dcEditorFiles.tex && !a.dcEditorFiles.fr.empty()) SDL_RenderCopy(a.ren, a.dcEditorFiles.tex, &a.dcEditorFiles.fr[0], nullptr);
            else { SDL_SetRenderDrawColor(a.ren, 214, 214, 214, 255); SDL_RenderFillRect(a.ren, nullptr); }
            biosText(a, "Now saving puzzle data!!", 176, 180, 0, 0, 0); biosText(a, " Do not remove the VMU.", 176, 228, 0, 0, 0); return; }
        if ((fileScreen == 1 || fileScreen == 2 || fileScreen == 7) && a.dcEditorFiles.tex && a.dcEditorFiles.fr.size() >= 11) { drawSlotScreen(a); return; }
        SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 210); SDL_Rect shade{0, 0, 640, 480}; SDL_RenderFillRect(a.ren, &shade);
        SDL_SetRenderDrawColor(a.ren, 30, 34, 48, 255); SDL_Rect panel{90, 52, 460, 376}; SDL_RenderFillRect(a.ren, &panel);
        SDL_SetRenderDrawColor(a.ren, 238, 202, 72, 255); SDL_Rect edge{90, 52, 460, 4}; SDL_RenderFillRect(a.ren, &edge); SDL_SetRenderDrawColor(a.ren, 225, 225, 230, 255); SDL_Rect outline{90, 52, 460, 376}; SDL_RenderDrawRect(a.ren, &outline);
        auto centered = [&](const std::string& s, int y, int h, int gray) { a.text(s, (640 - a.textWidth(s, h)) / 2, y, h, gray); };
        if (fileScreen == 1 || fileScreen == 2 || fileScreen == 7) {   // without the disc art: a plain list with the same rows and keys
            const bool save = fileScreen == 7; const int cur = save ? slotCursor : listCursor, top = save ? slotTop : listTop, rows = save ? vms::kEditSlots : (int)listRows.size();
            centered(save ? "Select a location to save data." : fileScreen == 1 ? "Select a file to load." : "Select a file to delete.", 76, 24, 255);
            for (int i = 0; i < 12 && top + i < rows; ++i) { const int y = 110 + i * 24; if (top + i == cur) { SDL_SetRenderDrawColor(a.ren, 70, 86, 120, 255); SDL_Rect row{124, y - 2, 392, 24}; SDL_RenderFillRect(a.ren, &row); }
                const std::string name = save ? vms::editFileName(top + i + 1) + (slotUsed[top + i] ? "  " + slotPuzzle[top + i].title : std::string()) : rowName(top + i) + "  " + (rowPuzzle(top + i) ? rowPuzzle(top + i)->title : std::string());
                a.text(name, 140, y, 18, top + i == cur ? 255 : 205); }
            centered(fileConfirm ? "A YES     B NO" : "UP/DOWN SELECT     A ENTER     B CANCEL", 404, 16, 190);
        } else if (fileScreen == 3) {
            centered("PUZZLE CANNOT BE SAVED", 126, 26, 255);
            centered("Before you save, play the puzzle", 200, 18, 230); centered("and make sure all mice can get to a goal.", 228, 18, 230);
            centered("ENTER / A: OK", 350, 18, 190);
        } else if (fileScreen == 4) {
            centered("NO PUZZLE DATA!", 180, 28, 255); centered("ENTER / A: OK", 350, 18, 190);
        } else if (fileScreen == 6) {
            centered("You cannot play the puzzle", 170, 20, 230); centered("unless at least 1 mouse is set.", 202, 20, 230); centered("ENTER / A: OK", 350, 18, 190);
        } else {
            centered("PUZZLE FILE SAVE FAILED", 170, 26, 255); centered("Check writable storage and free slots.", 220, 18, 220); centered("ENTER / A: OK", 350, 18, 190);
        }
        if (fileScreen >= 1 && fileScreen <= 5) centered("PORT STORAGE", 404, 12, 145);
        SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_NONE);
    }
    void drawTitleEntry(App& a) const {   // the original comment screen (Flycast local/kbcap/w_00710): file background, prompt, field, key bed, legend, phrase balloon
        if (!titleEntry) return;
        const Sheet& kb = a.dcEditorKeyboard; const Sheet& files = a.dcEditorFiles;
        const bool art = kb.tex && kb.fr.size() >= 8 && files.tex && !files.fr.empty() && a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() == 95;
        if (!art) {   // without the disc art: a plain fallback with the same keys
            SDL_SetRenderDrawColor(a.ren, 30, 34, 48, 255); SDL_Rect panel{0, 0, 640, 480}; SDL_RenderFillRect(a.ren, &panel);
            a.text("Enter a comment before saving.", 120, 100, 20, 255); a.text(titleInput, 200, 190, 20, 255);
            for (int r = 0; r < 5; ++r) a.text(kbTypedRow(a.lang, titlePage, r), 32, 316 + 28 * r, 20, (titleKey / 16 == r + 1) ? 255 : 160);
            return;
        }
        SDL_RenderCopy(a.ren, files.tex, &files.fr[0], nullptr);
        auto ansi = [&](unsigned char c, float x, float y, float scale) {
            if (c > 0x20 && c <= 0x7e) { const SDL_FRect d{x, y, 12 * scale, 24 * scale}; SDL_RenderCopyF(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[c - 0x20], &d); } };
        auto sjis = [&](uint16_t code, int x, int y) {
            const auto it = std::lower_bound(a.dcSjisCodes.begin(), a.dcSjisCodes.end(), code);
            if (!a.dcBiosSjis.tex || it == a.dcSjisCodes.end() || *it != code || (size_t)(it - a.dcSjisCodes.begin()) >= a.dcBiosSjis.fr.size()) return false;
            SDL_SetTextureScaleMode(a.dcBiosSjis.tex, SDL_ScaleModeLinear);
            // the key text layer is shown 458 / 456 of its size from the bed's corner and filtered, like the bed (offset -0.3, +1.5 measured: key-area MAE 16.5 -> 7.0)
            constexpr float k = 458.0f / 456.0f; const SDL_FRect d{28 + (x - 28) * k - 0.3f, 282 + (y - 282) * k + 1.5f, 24 * k, 24 * k}; SDL_RenderCopyF(a.ren, a.dcBiosSjis.tex, &a.dcBiosSjis.fr[it - a.dcSjisCodes.begin()], &d);
            SDL_SetTextureScaleMode(a.dcBiosSjis.tex, SDL_ScaleModeNearest); return true; };
        auto line = [&](const char* text, int x, int y) { for (int i = 0; text[i]; ++i) ansi((unsigned char)text[i], (float)x + 12.0f * i, (float)y, 1.0f); };
        SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 0, 0, 0);
        if (titleHeader) titleHeader(a); else { line("Enter a comment", 228, 101); line("before saving.", 240, 131); }   // message table 0x8c0c0140 / 0x8c0c013c, placed as in the Flycast frame
        const float pulse = 0.625f + 0.375f * (1.0f - std::fabs((float)((ticks + 32) % 64) - 32.0f) / 32.0f);   // the green blocks' alpha: 0.625..1 and back over 64 frames (Flycast)
        SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(a.ren, 8, 8, 128, 255); SDL_Rect field{titleX, 190, titleWide, 25}; SDL_RenderFillRect(a.ren, &field);
        if (titleCursor < titleMax) { SDL_SetRenderDrawColor(a.ren, 32, 128, 32, (Uint8)(255 * pulse)); SDL_Rect cur{titleX + 12 * titleCursor, 190, 12, 24}; SDL_RenderFillRect(a.ren, &cur); }
        SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 230, 230, 230);
        if (a.dcBiosSjis.tex) SDL_SetTextureColorMod(a.dcBiosSjis.tex, 230, 230, 230);
        for (size_t i = 0; i < titleInput.size();) {
            if (isSjisLead((unsigned char)titleInput[i]) && i + 1 < titleInput.size()) {
                const uint16_t code = (uint16_t)(((unsigned char)titleInput[i] << 8) | (unsigned char)titleInput[i + 1]);
                const auto it = std::lower_bound(a.dcSjisCodes.begin(), a.dcSjisCodes.end(), code);
                if (a.dcBiosSjis.tex && it != a.dcSjisCodes.end() && *it == code &&
                    (size_t)(it - a.dcSjisCodes.begin()) < a.dcBiosSjis.fr.size()) {
                    const SDL_FRect d{(float)titleX + 12.0f * (float)i, 190.0f, 24.0f, 24.0f};
                    SDL_RenderCopyF(a.ren, a.dcBiosSjis.tex, &a.dcBiosSjis.fr[it - a.dcSjisCodes.begin()], &d);
                }
                i += 2;
            } else {
                ansi((unsigned char)titleInput[i], (float)titleX + 12.0f * (float)i, 190.0f, 1.0f);
                ++i;
            }
        }
        const SDL_FRect bed{28, 282, 512 * 458.0f / 456.0f, 256 * 458.0f / 456.0f}; SDL_RenderCopyF(a.ren, kb.tex, &kb.fr[0], &bed);   // the bed is drawn 458 / 456 of its size both ways (separators measured)
        { const int row = titleKey / 16, col = titleKey % 16; const bool wide = kbWideRow(row) && col >= 14;
          SDL_SetRenderDrawColor(a.ren, 32, 128, 32, 255); SDL_Rect hl{32 + 28 * col, 286 + 28 * row, wide ? 56 : 28, 28}; SDL_RenderFillRect(a.ren, &hl); }
        { const SDL_FRect d{28, 282, 458, 32}; SDL_Rect src = kb.fr[1]; src.w = std::min(src.w, 456); SDL_RenderCopyF(a.ren, kb.tex, &src, &d); }   // row 0 labels (moji0)
        { const SDL_Rect d{431, 316, kb.fr[2].w, kb.fr[2].h}; SDL_RenderCopy(a.ren, kb.tex, &kb.fr[2], &d); }   // Delete (matched in the frame)
        { SDL_Rect top = kb.fr[3]; top.h = 32; SDL_Rect bottom = top; bottom.y += 32;   // Space and Enter (moji2 transposed)
          const SDL_Rect d1{430, 406, top.w, 32}, d2{430, 438, top.w, 32}; SDL_RenderCopy(a.ren, kb.tex, &top, &d1); SDL_RenderCopy(a.ren, kb.tex, &bottom, &d2); }
        if (a.dcBiosSjis.tex) SDL_SetTextureColorMod(a.dcBiosSjis.tex, 8, 8, 128);
        SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 8, 8, 128);
        const bool isEn = kbLangIndex(a.lang) == 0 && a.lang != 5;
        for (int r = 0; r < 5; ++r) for (int c = 0; c < 16; ++c) {
            if (const uint16_t jaCode = kbSjisKey(a.lang, titlePage, r, c)) {
                sjis(jaCode, 32 + 28 * c, 316 + 28 * r);
                continue;
            }
            const char ch = kbTypedRow(a.lang, titlePage, r)[c];
            if (isEn && kKbShown[titlePage][r][c] != 0x8140 && sjis(kKbShown[titlePage][r][c], 32 + 28 * c, 316 + 28 * r)) continue;   // FUN_8c04ce76: row r from (32, 316 + 28r), 28 px a key; glyph cells measured 1 left, 2 down
            if (ch != ' ') ansi((unsigned char)ch, 37.0f + 28 * c, 318.0f + 28 * r, 1.0f);   // no BIOS glyph: the typed character, half width
        }
        if (a.dcBiosSjis.tex) SDL_SetTextureColorMod(a.dcBiosSjis.tex, 255, 255, 255);
        SDL_SetTextureColorMod(kb.tex, 216, 216, 216); { const SDL_FRect d{494, 324, 122, 131}; SDL_RenderCopyF(a.ren, kb.tex, &kb.fr[4], &d); } SDL_SetTextureColorMod(kb.tex, 255, 255, 255);   // legend (pzinfo03, shaded, measured box)
        if (titleKey < 12) {   // a highlighted phrase key shows its phrase in a balloon above it (Flycast edit_01080..01300: left 27 + 28k, width 9n + 13)
            const char* phrase = kKbPhrases[titleKey]; const int n = (int)strlen(phrase); const float left = 27.0f + 28 * titleKey, width = 9.0f * n + 13;
            const SDL_Rect cap = kb.fr[5], body = kb.fr[6], tail = kb.fr[7];
            const SDL_FRect l{left, 256, 8, 32}, r{left + width - 8, 256, 8, 32}, m{left + 8, 256, width - 16, 32}, t{left + 14, 256, 8, 32};   // top border at 256 (Flycast)
            SDL_RenderCopyF(a.ren, kb.tex, &body, &m); SDL_RenderCopyF(a.ren, kb.tex, &cap, &l); SDL_RenderCopyExF(a.ren, kb.tex, &cap, &r, 0, nullptr, SDL_FLIP_HORIZONTAL); SDL_RenderCopyF(a.ren, kb.tex, &tail, &t);
            SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 0, 0, 0);
            for (int i = 0; i < n; ++i) ansi((unsigned char)phrase[i], left + 5 + 9.0f * i, 260, 0.75f);
        }
        SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 255, 255, 255);
        SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_NONE);
    }
    void stepCue() { if (gApp) gApp->playSfx(0); }   // a tool step files cue 0 (Flycast SE ring)
    void move(int dx, int dy) { cx = (cx + dx + 12) % 12; cy = (cy + dy + 9) % 9; }
    const char* next() override { if (!leave) return nullptr; leave = false; return "MENU"; }
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, GW, GH);
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        if (const char* c = getenv("CCR_EDIT_CELL")) { int x = 0, y = 0; if (sscanf(c, "%d,%d", &x, &y) == 2) { cx = (x % 12 + 12) % 12; cy = (y % 9 + 9) % 9; } }
        runScript();
        if (getenv("CCR_EDIT_DIALOG")) dialog = true;   // headless: show the Create dialog
        if (const char* fs = getenv("CCR_EDIT_FILES")) if (!filesHooked) { filesHooked = true; int scr = 7, cur = 0, ask = 0; sscanf(fs, "%d,%d,%d", &scr, &cur, &ask);   // headless: "screen,cursor,question" (7 save, 1 load, 2 delete)
            refreshPuzzleFiles(scr == 1); fileScreen = scr == 7 || !listRows.empty() ? scr : 4; emptyFileAction = scr;
            int& c = scr == 7 ? slotCursor : listCursor; int& tp = scr == 7 ? slotTop : listTop; c = std::max(0, std::min(cur, scr == 7 ? vms::kEditSlots - 1 : std::max(0, (int)listRows.size() - 1))); tp = std::max(0, c - 11); fileConfirm = ask != 0; }
        if (const char* k = getenv("CCR_EDIT_KEYBOARD")) if (!titleEntry && !titleConfirmed && titleInput.empty()) {   // headless: open the comment keyboard as "key,page,text" (cursor after the text)
            int key = 16, page = 0, used = 0; sscanf(k, "%d,%d,%n", &key, &page, &used);
            titleEntry = true; titleKey = key & 127; titlePage = page & 1; titleInput = std::string(k + used).substr(0, 20); titleCursor = (int)titleInput.size(); }
        a.board(st, 2, 2, field);
        { static const float cp = getenv("CCR_EDIT_CATPHASE") ? (float)atof(getenv("CCR_EDIT_CATPHASE")) : -1.0f; if (cp >= 0.0f) { a.cphase.assign(sim.ents.size(), cp); a.cphasePrev = a.cphase; } else if (!playing && endAge < 0) { a.cphase.assign(sim.ents.size(), 0.0f); a.cphasePrev = a.cphase; } }   // the editor's cats stand still
        for (auto& ar : sim.arrows) if (ar.live) a.arrow(ar.x, ar.y, ar.dir, 0, ar.hits, -1, field);   // solution arrows (Puzzle draws them before the objects)
        a.drawFieldObjects(sim, prev, 1.0f, nullptr, field, true, 0, endAge >= 0 ? &lids : nullptr, endAge >= 0 ? endAge : -1, nullptr, 1.0f);   // rocket domes from the edited stage; the launch after a clear
        a.drawFieldSigns(sim, field, true);
        if (failureAge >= 0 && failureAge < kFailureEndAge()) {
            const int target = failureFocusTarget();
            if (target >= 0 && target < (int)sim.ents.size()) {
                const Entity& entity = sim.ents[target];
                if (a.dcLook && a.useModels3d()) if (const Model3D* ring = a.models3d.find("focus_ring")) {
                    const float scale = failureAge < 30 ? 16.0f - 0.5f * (float)failureAge : 1.0f;
                    static const float colour[3] = {0.8f, 0.24f, 0.24f}, noLight[3] = {0.0f, 0.0f, 0.0f};
                    a.models3d.drawDcCharacter(a.ren, *ring, {field.x(entity.x / kCell), field.y(entity.z / kCell)}, {GW / 2.0f, GH / 2.0f}, field.cell / 15.0f, 0.0f, 0.0f, noLight, -1, 0.0f, 0, 0u, nullptr, 1.0f, 8.0f, scale, colour, 0.0f);
                }
            }
        }
        if (!playing && !dialog && a.dcCursorBracket.tex) a.dcCursorAt(a.dcCursorBracket, (137.3f + cx * 42.4f) * 1.6f, (42.0f + cy * 42.4f) * 1.6f, 0, 42.4f * 1.6f);   // pitch 42.4 px per step, measured (the floor cells are 41.57 px)   // grid cursor over the frame: centre (137.3, 42.0) and size 42.4 measured from the white pixels of Flycast frame 2290 (best of a scale scan, bbox exact; its cursor task is unread, the pulse phase is open)
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        const Sheet& sh = a.dcEditor; if (!sh.tex || sh.fr.size() < 5) { if (fileScreen) drawFileOverlay(a); drawTitleEntry(a); return; }
        SDL_SetTextureColorMod(sh.tex, 203, 203, 203);   // the HUD quads carry vertex intensity 0.8 = 203/255 in the PowerVR rule (stream base 0.800)
        auto quad = [&](int sheet, float u0, float v0, float u1, float v1, float x0, float y0, float x1, float y1) {
            const SDL_Rect src{sh.fr[sheet].x + (int)(u0 * 256.0f + 0.5f), sh.fr[sheet].y + (int)(v0 * 256.0f + 0.5f), (int)((u1 - u0) * 256.0f + 0.5f), (int)((v1 - v0) * 256.0f + 0.5f)};
            const SDL_FRect d{x0, y0, x1 - x0, y1 - y0}; SDL_RenderCopyF(a.ren, sh.tex, &src, &d); };
        quad(4, 0.0664f, 0.0f, 0.4414f, 0.9961f, 29.3f, 21.2f, 114.2f, 247.2f);      // left panel, top half
        quad(4, 0.5664f, 0.0039f, 0.9414f, 0.9961f, 29.3f, 247.2f, 114.2f, 473.3f);  // left panel, bottom half
        const int strip = tool == 0 ? 0 : tool == 1 ? 1 : tool <= 5 ? 2 : 3;   // pzedit01a / b / d / e: the same two quads, one sheet per tool class (Flycast pr frames)
        quad(strip, 0.0195f, 0.1211f, 1.0f, 0.3711f, 113.2f, 401.5f, 372.5f, 466.5f);    // A Create / B Delete, A Play / B Stop, A / B Facing, A Set / B Delete
        quad(strip, 0.0f, 0.6211f, 0.9883f, 0.8711f, 372.5f, 401.5f, 631.9f, 466.5f);    // X Load / Y Save, X F.F., X / Y Facing, (empty)
        SDL_SetTextureColorMod(sh.tex, 255, 255, 255);
        if (saved && sh.fr.size() > 6) { SDL_SetTextureColorMod(sh.tex, 203, 203, 203); const SDL_Rect src{sh.fr[6].x, sh.fr[6].y, 64, 64}; const SDL_FRect d{32.8f, 404.8f, 76.8f, 76.8f}; SDL_RenderCopyF(a.ren, sh.tex, &src, &d); SDL_SetTextureColorMod(sh.tex, 255, 255, 255); }   // 'Save OK' from the first clear on (Flycast play2: scale 1.2 fitted, mean 8.3)
        if (paused || (ticks % 40) < 20) {   // the current tool's row is boxed in red (255, 16, 16), 2 px, x 35..106, y 181 + 30 per tool (two points: File, Play), about 30 px high; solid while paused, otherwise blinking with a period of about 40 frames, 20 on / 20 off (90 Flycast frames 2200-2467, local/modecap/blink; the phase against the editor's entry is not derived, the port starts 'on' at its first tick)
            const int y0 = 181 + 30 * tool;   // two measured boxes only: File rows 181..210, Play rows 211..239 (the pitch of the rest is extrapolated)
            SDL_SetRenderDrawColor(a.ren, 255, 16, 16, 255);
            const SDL_Rect top{35, y0, 72, 2}, bot{35, y0 + 27, 72, 2}, lef{35, y0, 2, 30}, rig{105, y0, 2, 30};
            SDL_RenderFillRect(a.ren, &top); SDL_RenderFillRect(a.ren, &bot); SDL_RenderFillRect(a.ren, &lef); SDL_RenderFillRect(a.ren, &rig); }
        if (paused && a.dcPause.tex) { SDL_RenderSetLogicalSize(a.ren, GW, GH); a.drawDcPause(1.1f, -1.0f, pauseQuit);   /* Puzzle draws it at 0; the editor frames fit 1.1 (scan, overlay error 7.2: edge-level, x offset 0 best) */ SDL_RenderSetLogicalSize(a.ren, 640, 480); }   // over the whole screen, after the dialog's place
        if (dialog) {
            SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255); const SDL_Rect box{154, 160, 344, 96}; SDL_RenderFillRect(a.ren, &box);
            // 0x8c0321d0..2206: packed (y << 9) | x coordinates. The
            // text canvas colour 0x8430 is ARGB1555 (8,8,132).
            static const char* lines[3] = {"The current puzzle", "will be lost.", "Are you sure?"};
            static constexpr SDL_Point origins[3] = {{218, 170}, {248, 194}, {248, 221}};
            if (a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() == 95) {
                // This atlas is normally generated Roboto Mono on no-BIOS setups.
                SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 8, 8, 132);
                for (int l = 0; l < 3; ++l) {
                    int x = origins[l].x;
                    for (const unsigned char* c = (const unsigned char*)lines[l]; *c; ++c, x += 12)
                        if (*c > 0x20) { const SDL_Rect d{x, origins[l].y, 12, 24}; SDL_RenderCopy(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[*c - 0x20], &d); }
                }
                SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 255, 255, 255);
            } else {
                SDL_SetRenderDrawColor(a.ren, 8, 8, 132, 255);
                for (int l = 0; l < 3; ++l) drawBitmapFallbackText(a.ren, lines[l], origins[l].x, origins[l].y);
            }
            if (sh.fr.size() > 5) {
                // Complete original TA at dialog frame 3250: two triangles,
                // including the half-texel skew on the lower-left UV.
                const SDL_Color colour{203, 203, 203, 255};
                auto vertex = [&](float x, float y, float u, float v) {
                    return SDL_Vertex{{x, y}, colour, {(sh.fr[5].x + u * 128.0f) / sh.w, (sh.fr[5].y + v * 128.0f) / sh.h}};
                };
                const SDL_Vertex tl = vertex(345.86722f, 280.57455f, 1.0f / 256, 0),
                                 bl = vertex(345.86722f, 365.71460f, 0, 126.0f / 256),
                                 br = vertex(501.07043f, 365.71460f, 225.0f / 256, 126.0f / 256),
                                 tr = vertex(501.07043f, 280.57455f, 225.0f / 256, 0);
                const SDL_Vertex vertices[] = {tl, bl, br, tl, br, tr};
                SDL_RenderGeometry(a.ren, sh.tex, vertices, 6, nullptr, 0);
            }
        }
        if (fileScreen) drawFileOverlay(a);   // port-only local-storage browser; original VMU stream quads have not been decoded
        drawTitleEntry(a);
    }
};

// ---------------------------------------------------------------- the mobile games' unlock screen (EndScreen: iPad 0x3c468..0x3c71c, iPhone 0x4154c, Android 0x49a10)
// Leaving the clear screen of a group's last open puzzle, or of Challenge 25 on its first clear, opens it (AppData::setEndingMode): white words about a quarter
// of the way down, wrapped to half the screen, and the "Thank you!" mouse with its corner in the middle. Half a second of fading in, song 0x10 until a press, half a second out.
struct MobileUnlockMode : Screen {
    static constexpr int kImage = 0x93; int kind = 0, phase = 0; double time = 0; bool leave = false;   // kind: 0 to 3 the puzzle group just completed, 4 Challenge
    explicit MobileUnlockMode(int k) : kind(k) {}
    static int layout(App& a) {   // 1 iPhone, 2 iPad, 3 Android, 0 none
        if (a.dcLook) return 0;
        if (a.retReady() && a.ret(kImage + 13)) return 1;
        if (a.hdFont1.tex && a.hdFont1.box.size() > 91 && a.hdFontW1.size() >= 256 && a.hdString(0x1d3) && a.imgSheet(kImage)) return 2;
        return a.phoneImg(0) && a.phoneImg(kImage + 13) && !a.str(264).empty() ? 3 : 0;
    }
    int music() override { return phase == 1 ? 12 : -1; }
    void event(App&, const SDL_Event& e) override { const MenuPress press(e); if (phase == 1 && ((e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) || press.ok || press.cancel)) { phase = 2; time = 0; } }
    bool onBackButton(App&) override { if (phase == 1) { phase = 2; time = 0; } return true; }
    void tick(App&) override { if (phase == 1) return; time += 16384.0; if (time >= 500000.0) { if (phase == 0) { phase = 1; time = 0; } else leave = true; } }
    const char* next() override { if (!leave) return nullptr; leave = false; return kind < 4 ? "STAGES" : "CHALLENGE_SELECT"; }
    void draw(App& a, float) override {
        const int form = layout(a), key = 0x1d7 - kind; const Uint8 alpha = phase == 0 ? (Uint8)(time / 500000.0 * 255.0) : 255; if (!form) return;
        if (form == 1) {
            a.retBegin(); if (phase == 2) return; const bool ja = a.lang == 5; const int font = ja ? 0 : 2; const float scale = ja ? 1.0f : 0.7f;
            const auto lines = a.retWrap(a.retText(key + 0x43), font, App::kPhW / 2, scale); const float high = (float)(int)((float)a.ret(ja ? 1 : 2)->box[91].y * a.retTextScale(font)) * scale; float y = 160.0f - 0.5f * high * (float)lines.size() + 0.5f * high;
            for (const auto& line : lines) { a.retPrint(font, line, 480, y, {255, 255, 255, 255}, scale, 0, 0, true); y += high; }
            App::RetStyle style; style.c.a = alpha; a.retQuad(kImage + 13, 0, 480, 320, style); return;
        }
        const bool pad = form == 2; if (pad) SDL_RenderSetLogicalSize(a.ren, GW, GH); else a.retBegin();
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren); if (!pad && phase == 2) return;
        if (pad) {
            const std::string& words = *a.hdString(key); std::vector<uint16_t> out; const int lines = App::wrapText(a.hdFontW1, words, out, 0x100, GW / 2, 0.7f); const float high = (float)a.hdFont1.box[91].y * 0.7f;
            for (int k = 0; k < lines; ++k) a.printString(words.substr(std::min(words.size(), (size_t)out[k]), (size_t)std::max(0, out[k + 1] - out[k] - 1)), 512, (float)(int)(192.0f + high * ((float)k - 0.5f * (float)(lines - 1))), 255, 255, 255, 255, 0.7f, 0, true, 1);
        } else a.phLines(576 + 264 - kind, 240, 80, 240, 0.8f, 255);
        const Sheet& sh = pad ? *a.imgSheet(kImage) : *a.phoneImg(kImage + 13); const float size = pad ? 1.0f : 2.0f;
        const SDL_FRect at{pad ? 512.0f : 480.0f, pad ? 384.0f : 320.0f, (float)sh.sz[0].x * size, (float)sh.sz[0].y * size};
        SDL_SetTextureAlphaMod(sh.tex, alpha); SDL_RenderCopyF(a.ren, sh.tex, &sh.fr[0], &at); SDL_SetTextureAlphaMod(sh.tex, 255);
        if (phase == 2) { SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, (Uint8)std::min(255.0, time / 500000.0 * 255.0)); const SDL_Rect all{0, 0, GW, GH}; SDL_RenderFillRect(a.ren, &all); }
    }
};

// ---------------------------------------------------------------- Dreamcast staff roll (mode 17: init 0x8c0507ea, update 0x8c050b80, exit 0x8c050ada)
// Strip task 0x8c050dc0 / draw 0x8c050de8: offset +2 per pass; strip i (sr01-sr22, 256x256 at njScale 1.5) at (0, 384 * i - offset + 480), drawn while inside the
// 864-px window; the task retires at offset 8928 (22 x 384 + 480) and sets the done state 0x8c2415ec. The end card
// (chu_end), end cues, exit timing, mouse, cat and flock are implemented; full pose/costume parity remains partial (see docs/audit.md).
struct DcStaffRollMode : Screen {
    int offset = 0, after = 0; bool leave = false, ended = false;
    DcStaffMouse mouse;
    DcStaffCat cat;
    std::vector<DcStaffFlockMouse> flock;
    std::vector<std::string> lines;   // the unlock lines (init 0x8c0509c0, printer 0x8c022600): the highest completed group's text, as the original tests groups 3, 2, 1, 0 in order
    explicit DcStaffRollMode(App& a, bool chaoUnlock = false, bool showUnlockText = true) {
        mouse.load((a.root + "/dreamcast/files/1ST_READ.BIN").c_str());
        cat.load((a.root + "/dreamcast/files/1ST_READ.BIN").c_str());
        // 0x8c0509da..09e0: pending -1 skips every unlock-text branch.
        if (!showUnlockText) return;
        auto done = [&](int g) { for (int k = 0; k < 25; ++k) if (!a.isCleared(g * 25 + k)) return false; return true; };
        if (chaoUnlock) lines = {"You can now select Chao", "in the Options Menu!"};
        else if (done(3)) lines = {"You can now select Pians", "in the Options Menu!"};
        else if (done(2)) lines = {"You can now select", " \"Mania\"", "on the Stage Select Screen", "in Puzzle Mode."};
        else if (done(1)) lines = {"You can now select", " \"Special\"", "on the Stage Select Screen", "in Puzzle Mode."};
        else if (done(0)) lines = {"You can now select", " \"Hard\"", "on the Stage Select Screen", "in Puzzle Mode."};
    }
    void drawUnlockText(App& a, const std::string& text, int x, int y) const {
        if (a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() == 95) {
            for (unsigned char c : text) {
                if (c > 0x20 && c <= 0x7e) { const SDL_Rect d{x, y, 12, 24}; SDL_RenderCopy(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[c - 0x20], &d); }
                x += 12;
            }
            return;
        }
        SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255);
        drawBitmapFallbackText(a.ren, text.c_str(), x, y);
    }
    int music() override { return 12; }   // init 0x8c050abc queues CD track 16 through 0x8c012350; song index = track - 4
    void event(App&, const SDL_Event& e) override {   // 0x8c050c70: any of A / B / C / X / Y (pad pressed mask 0x60e) leaves, whether or not the roll has finished
        if (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_SPACE || e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_ESCAPE)) leave = true;
        else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) leave = true;
        else if (e.type == SDL_CONTROLLERBUTTONDOWN && (e.cbutton.button == SDL_CONTROLLER_BUTTON_A || e.cbutton.button == SDL_CONTROLLER_BUTTON_B || e.cbutton.button == SDL_CONTROLLER_BUTTON_X || e.cbutton.button == SDL_CONTROLLER_BUTTON_Y || e.cbutton.button == SDL_CONTROLLER_BUTTON_START)) leave = true; }
    void tick(App& a) override {
        // New tasks are first updated on the following scheduler pass.
        for (auto& m : flock) m.tick();
        if (cat.tick()) for (int slot = 0; slot < 6; ++slot) flock.push_back({slot, 0, cat.age});
        if (mouse.tick()) cat.start();
        if (a.headless && getenv("CCR_STAFF_TRACE"))
            printf("staffmouse %d %d %.9g %.9g %.9g %d %d %.9g %d\n", mouse.age, mouse.row,
                   mouse.pos[0], mouse.pos[1], mouse.pos[2], mouse.angle, mouse.walk, mouse.scale, mouse.alive ? 1 : 0);
        if (a.headless && getenv("CCR_STAFF_TRACE") && cat.age) {
            printf("staffcat %d %d %.9g %.9g %.9g %d %d %d %d %.9g %d\n", cat.age, cat.row,
                   cat.pos[0], cat.pos[1], cat.pos[2], cat.angle, cat.roll, cat.wait, cat.walk, cat.scale, cat.alive ? 1 : 0);
            for (const auto& m : flock) if (m.alive)
                printf("staffflock %d %d %d %d %.9g %.9g\n", cat.age, m.born, m.slot, m.age, m.x(), m.z());
        }
        if (offset < 8928) { offset += 2; return; }
        if (!ended) { ended = true; a.playSfx(6); a.playSfx(6); a.playSfx(6); a.playSfx(8); }   // 0x8c050bd0: cues 6, 6, 6, 8 on the first pass after the strips retire
        if (++after >= 3600) leave = true;   // 0x8c050c96: 0xe10 passes
    }
    const char* next() override { if (!leave) return nullptr; leave = false; return "DC_TITLE"; }   // setter 0x8c019088(2) = the title
    void drawMouse(App& a, float x, float z, float height, int pose, int yaw, float scale) const {
        const int costume = a.dcCharacterStyle();
        const Model3D* m = a.models3d.find(dcMouseModelName(0, pose, costume));
        if (!m) m = a.models3d.find(dcMouseModelName(0, pose));
        if (!m) return;
        const bool costumed = costume && m == a.models3d.find(dcMouseModelName(0, pose, costume));
        const float k = dcBattleField.cell / 15.0f;
        static const float light[3] = {0.00913053f, 0.79143601f, 0.11638579f};
        // 0x8c05072a camera = (112,218,85.5); task position is native XYZ.
        a.models3d.drawDcCharacter(a.ren, *m,
            {GW / 2.0f + (x - 112.0f) * k, GH / 2.0f + (z - 85.5f) * k},
            {GW / 2.0f, GH / 2.0f}, k, -yaw * (360.0f / 65536.0f), 3.0f,
            light, -1, 0.0f, 1, costumed ? (costume == 1 ? 0x30u : 0x51u) : 1u,
            nullptr, costumed ? 1.0f : 178.0f / 255.0f, height, scale * (costumed ? 1.3f : 1.0f));
    }
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        const Sheet& sh = a.dcStaffRoll; if (!sh.tex) return;
        for (int i = 0; i < 22 && i < (int)sh.fr.size(); ++i) {
            const float y = 384.0f * i - (float)offset + 480.0f;
            if (y > 480.0f || y + 384.0f < 0.0f) continue;
            const SDL_FRect d{-0.01f, y, 384.0f, 384.0f}; SDL_RenderCopyF(a.ren, sh.tex, &sh.fr[i], &d); }   // x = fr13 = -1.01 (0x8c050f58) plus 1 px measured against Flycast (sprite routine 0x8c0e4268 not read)
        if (a.useModels3d()) {
            SDL_RenderSetLogicalSize(a.ren, GW, GH);
            a.models3d.beginDepthScene(a.ren);
            if (mouse.alive) drawMouse(a, mouse.pos[0], mouse.pos[2], mouse.pos[1], mouse.pose(), mouse.yaw(), mouse.scale);
            if (cat.alive) if (const Model3D* m = a.models3d.find("cat")) {
                // The animated cat path uses Ninja's screen projection, not
                // the fast chunk path used by mice: RAM 0x8c2c8294/+4 = 500,
                // centre +8/+12 = (320,240). Confirmed by the real TA vertices.
                const float k = (500.0f / 218.0f) * 1.6f, phase = cat.phase();
                static const float light[3] = {0.0f, 0.5f, -0.25f};
                a.models3d.drawDcCharacter(a.ren, *m,
                    {GW / 2.0f + (cat.pos[0] - 112.0f) * k, GH / 2.0f + (cat.pos[2] - 85.5f) * k},
                    {GW / 2.0f, GH / 2.0f}, k, -cat.yaw() * (360.0f / 65536.0f), 2.5f,
                    light, (int)phase, phase - std::floor(phase), 1, 2u, nullptr, 1.0f, cat.pos[1], cat.scale,
                    nullptr, -45.0f, -cat.rollUnits() * (360.0f / 65536.0f), true); // original staff cat ISP 0xc8800000: ZWriteDis=0
            }
            for (const auto& m : flock) if (m.alive) drawMouse(a, m.x(), m.z(), 100.0f, m.pose(), 0, 0.6f);
            a.models3d.endDepthScene();
            SDL_RenderSetLogicalSize(a.ren, 640, 480);
        }
        if (ended)   // BIOS 12x24 font; the built-in bitmap font keeps unlock text visible without an optional Dreamcast BIOS.
            for (size_t l = 0; l < lines.size(); ++l) drawUnlockText(a, lines[l], 100, 100 + 24 * (int)l);
        if (ended && sh.fr.size() > 22) { const SDL_FRect d{192.0f, 196.0f, 256.0f, 256.0f}; SDL_RenderCopyF(a.ren, sh.tex, &sh.fr[22], &d); }   // the "Thank you!" card: scale and origin measured from Flycast frame 5500 (its code is unread)
    }
};

// ---------------------------------------------------------------- Credits (HD 1.0 CreditsScreen: parse 0x40748, process 0x40c50, render 0x40d68, handleInput 0x40d34)
struct CreditsMode : Screen {
    struct E { float h, y; int type; std::string text; };
    std::vector<E> ents; int phase = 0x17; double a14 = 0, a18 = 0, total = 0; bool leave = false;
    static constexpr float S0 = 1.25f, S2 = 0.9f;   // pad scales (+0xa34 / +0xa38 set in init for the device class > 10)
    static bool ok(App& a) { return a.retReady() || a.hdFont1.tex && a.hdFont1.box.size() > 91 && a.hdString(0x17c); }
    bool phone = false; int rows = GH;   // the phone (iOS 1.1.2 CreditsScreen, class 7): the same list and scales, 640 rows, its own font
    CreditsMode(App& a) {   // parse(): text key 0x17c; "$s" = orange heading, "$i" + 2 chars = image (not drawn), "$x" skipped, blank line = one font line
        phone = a.retReady(); std::string own; if (phone) { rows = App::kPhH; for (const uint16_t c : a.retText(0x1bd)) own += (char)c; }
        const std::string& s = phone ? own : *a.hdString(0x17c); const float lh = phone ? 64.0f : (float)a.hdFont1.box[91].y; float tot = phone ? (float)rows : 0.0f; int i = 0, len = (int)s.size();
        while (i < len) { int style = 0;
            for (;;) { if (i >= len) break; char c = s[i];
                if (c == 10) { ents.push_back({lh, tot, 1, ""}); i++; tot += lh + 4.0f; break; }
                if (c != '$') { int j = i; while (j < len && s[j] != 10) j++; float sc = style == 0 ? S0 : S2; ents.push_back({lh * sc, tot, style, s.substr(i, j - i)}); i = j + 1; tot += lh * sc + 4.0f; break; }
                char n = i + 1 < len ? s[i + 1] : 0;
                if (n == 'i') { ents.push_back({0.0f, tot, 3, ""}); i += 4; break; } else if (n == 's') { style = 2; i += 2; } else if (n == 'x') i += 2; else i += 1; } }
        total = tot; }
    int music() override { return -1; }
    void event(App& a, const SDL_Event& e) override {
        const MenuPress press(e);
        if (phase == 0x18 && ((e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) || press.ok || press.cancel)) {
            a.playSfx(2); a14 = 0; phase = 0x19;
        }
    }
    void tick(App& a) override {
        if (phase == 0x17) { a14 += 16384.0; if (a14 >= 500000.0) { a14 = 0; phase = 0x18; } }
        else if (phase == 0x18) { a14 += 16384.0; a18 += 16384.0 * 8e-5f; if (a18 > total) { a14 = 0; a18 = 0; phase = 0x19; } }   // scroll speed 8e-5 per microsecond
        else if (phase == 0x19) { a14 += 16384.0; if (a14 >= 1000000.0) { a14 = 1000000.0; leave = true; } } }
    const char* next() override { if (!leave) return nullptr; leave = false; return "OPTIONS"; }
    void draw(App& a, float) override {
        if (phone) {
            a.retBegin(); for (const auto& e : ents) if ((e.type == 0 || e.type == 2) && e.y < (float)(a18 + rows) && (float)a18 < e.y + e.h) a.retPrint(2, App::wide(e.text), 480, e.y - (float)a18, e.type ? SDL_Color{0xe0, 0x90, 0x10, 255} : SDL_Color{255, 255, 255, 255}, e.type ? S2 : S0, 0);
            if (phase != 0x18) a.retFill(0, 0, App::kPhW, App::kPhH, {0, 0, 0, (Uint8)std::clamp(phase == 0x17 ? 255.0 - a14 / 500000.0 * 255.0 : a14 / 1000000.0 * 255.0, 0.0, 255.0)});
            return;
        }
        SDL_RenderSetLogicalSize(a.ren, GW, GH); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        for (auto& e : ents) { if (e.type != 0 && e.type != 2) continue; if (!(e.y < (float)a18 + 768.0f && (float)a18 < e.y + e.h)) continue;
            if (e.type == 0) a.printString(e.text, 512.0f, (float)(int)(e.y - (float)a18), 255, 255, 255, 255, S0, 0, false, 1); else a.printString(e.text, 512.0f, (float)(int)(e.y - (float)a18), 0xe0, 0x90, 0x10, 255, S2, 0, false, 1); }
        if (phase == 0x17 || phase == 0x19) { float f = phase == 0x17 ? (float)(a14 / 500000.0 * -255.0 + 255.0) : (float)(a14 / 1000000.0 * 255.0); SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, (Uint8)(int)std::max(0.0f, std::min(255.0f, f))); SDL_Rect all{0, 0, GW, GH}; SDL_RenderFillRect(a.ren, &all); }
    }
};

// ---------------------------------------------------------------- Options > How to Play (HD 1.0 HelpScreen: init 0x26218, process 0x24f00, handleInput 0x250c8, render 0x25314; draw calls checked with tools/oracle/hd_help_probe.py)
// The six bars of the phone's Options and Help screens. A tap lights a bar, and 15 frames later it opens; a tap on the lit bar opens at once (+0xa28 / +0xa20). Nothing is lit until then,
// so the first press of a key or controller button only lights the first bar.
struct RetStair {
    int wait = 0; bool lit = false;
    static int x(int i) { return 70 + 80 * i; }
    static int y(int i, int rows = 6) { return 90 + (rows > 6 ? 78 : 90) * i; }   // a seventh row, for something the game did not have, needs them closer
    static int hit(int px, int py, int rows) { for (int i = 0; i < rows; ++i) if (px >= x(i) && px <= x(i) + 335 && py >= y(i, rows) && py <= y(i, rows) + 60) return i; return -1; }
    bool tap(App& a, int row, int& sel) { const bool again = lit && sel == row; sel = row; lit = true; if (!again) { a.playSfx(2); wait = 15; } return again; }
    bool tick() { return wait && --wait == 0; }
    bool wake() { return !std::exchange(lit, true); }
};
#include "gba_help_mode.hpp"
static constexpr const char* kGbaHomePage = "GBA Home Page";
struct HelpMode : Screen {
    int phase = 0x14, a34 = -1, topic = -1, page = 0, sel = 0, mascot = 0, leaveTo = 0; bool a31 = false, a32 = false, leave = false; double a20 = 500000.0, t = 0;
    static constexpr int N = 6; static constexpr int key[N] = {0x169, 0x16a, 0x16b, 0x16c, 0x16d, 0x16e}; static constexpr int pagesN[N] = {6, 2, 2, 1, 1, 1}, firstKey[N] = {367, 373, 375, 377, 378, 379};   // DAT 0xe78ac: (page count, first text key)
    static constexpr int px[N + 1] = {145, 225, 305, 385, 465, 545, 625}, py[N + 1] = {173, 263, 353, 433, 523, 613, 703};
    static int rows(App& a) { return GbaHelpMode::available(a) ? N + 1 : N; }   // the game's six, then the GBA's home page when its ROM is installed
    static constexpr int kBack = 99;
    void open(App& a, int row) { if (row == N) { sel = N; phase = 0x16; a20 = 0; leaveTo = 2; } else { topic = row; a20 = 0; a31 = true; a32 = false; a34 = 2; page = 0; } }
    static bool ok(App& a) { return a.retReady() || a.opBg.tex && a.hlHdr.tex && a.hlTab.tex && a.hlFrm.tex && a.hlDia.tex && a.ssTab.tex && a.mnBars.tex && a.ssArrows.tex && a.hdFont.tex; }
    int music() override { return phase == 0x14 ? -1 : 5; }
    // sizes below are the anchored frame sizes (BHLib_SetTextureAnchor: size shorts - 2), as init (0x26218) and render (0x25314) read them
    static SDL_Point asz(const Sheet& sh, int f) { return {sh.sz[f].x - 2, sh.sz[f].y - 2}; }
    int hit(App& a, float lx, float ly) { for (int i = 0; i < rows(a); i++) { int w = asz(a.mnBars, 0).x, h = asz(a.mnBars, 0).y; if (px[i] <= lx && lx <= px[i] + w && py[i] <= ly && ly <= py[i] + h) return i; } int bw = (a.ssArrows.sz[0].x - 2), bh = (a.ssArrows.sz[0].y - 2); if (0 <= lx && lx <= bw && 768 - bh <= ly && ly <= 768) return kBack; return -1; }
    void event(App& a, const SDL_Event& e) override {
        if (const MenuPress press(e); phase == 0x15 && (press.cancel || press.ok || press.dx || press.dy || press.page)) {
            if (a34 < 0) {
                if (stair.wait) return;
                if (a.retReady() && !press.cancel && stair.wake()) { a.playSfx(0); return; }
                if (press.cancel) { a.playSfx(3); phase = 0x16; a20 = 0; leaveTo = 1; }
                else if (press.ok) { a.playSfx(2); open(a, sel); }
                else if (press.dy && sel + press.dy >= 0 && sel + press.dy < rows(a)) { sel += press.dy; a.playSfx(0); }
            } else if (a34 == 1) {
                const int to = page + (press.dx ? press.dx : press.page);
                if (press.cancel) { a20 = 0; a32 = true; a34 = 2; a.playSfx(3); }
                else if (to != page && to >= 0 && to < pagesN[topic]) { page = to; a.playSfx(2); }
            }
            return;
        }
        if (phase != 0x15 || e.type != SDL_MOUSEBUTTONDOWN || e.button.button != SDL_BUTTON_LEFT) return;
        if (a.retReady()) { phoneTap(a, e); return; }
        float lx, ly; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly); int x = (int)lx, y = (int)ly;
        if (a34 < 0) {   // topic list
            int h = hit(a, lx, ly); if (h < 0) return; int before = sel; if (h != kBack) sel = h;
            if (before == h || h == kBack || ccrIsTouchMouse(e)) { a.playSfx(2); if (h == kBack) { phase = 0x16; a20 = 0; leaveTo = 1; return; } open(a, h); }
            else a.playSfx(0); return; }
        if (a34 != 1) return;   // page view: left / right half = previous / next page, the bar's arrows, the back area
        const int cnt = pagesN[topic]; auto prev = [&] { if (page == 0) return; page--; a.playSfx(2); }; auto next = [&] { if (page >= cnt - 1) return; page++; a.playSfx(2); };
        if (x <= 120 && y >= 680) { a20 = 0; a32 = true; a34 = 2; a.playSfx(3); }
        else if (!(512 < x || y >= 718)) prev(); else if (!(x <= 512 || y >= 718)) next();
        else if (340 <= x && x <= 420 && 700 <= y && y <= 768) prev(); else if (600 <= x && x <= 680 && 700 <= y && y <= 768) next(); }
    // ---- the phone layout (iOS 1.1.2 HelpScreen, device class 7: handleInput 0x256a8, render 0x2596c, init 0x26b2c)
    RetStair stair;
    void phoneTap(App& a, const SDL_Event& e) {
        int x, y; if (!a.retPoint(e, x, y)) return;
        if (a34 < 0) {
            if (stair.wait) return;
            if (x <= 84 && y >= 556) { a.playSfx(3); phase = 0x16; a20 = 0; leaveTo = 1; return; }
            if (const int h = RetStair::hit(x, y, rows(a)); h >= 0 && stair.tap(a, h, sel)) open(a, h);
            return;
        }
        if (a34 != 1) return;
        const int last = pagesN[topic] - 1; auto turn = [&](int d) { if (page + d < 0 || page + d > last) return; page += d; a.playSfx(2); };
        if (y < 556) turn(x <= 480 ? -1 : 1);
        else if (x >= 258 && x <= 308 && y >= 584 && y <= 632) turn(-1); else if (x >= 646 && x <= 696 && y >= 584 && y <= 632) turn(1);
        else if (x < 84 && y > 556) { a20 = 0; a32 = true; a34 = 2; stair.lit = false; a.playSfx(3); }
    }
    void phoneDraw(App& a) {
        const bool ja = a.lang == 5; const int font = ja ? 0 : 2; const SDL_Color ink{16, 16, 112, 255}; a.retBegin(); a.retTiles(0x1a, 8, 0, 0);
        if (a31 || a34 < 0) { a.retQuad(0x20, 0, 22, 6); for (int i = 0; i < rows(a); ++i) a.retBar(RetStair::x(i), RetStair::y(i, rows(a)), i < N ? a.retText(0x1aa + i) : App::Wide(kGbaHomePage, kGbaHomePage + strlen(kGbaHomePage)), stair.lit && i == sel, mascot, 255, i == N); }
        else {
            a.retFill(25, 83, 900, 442, {255, 255, 255, 255}); a.retQuad(0x22, 0, 22, 80); a.retQuad(0x22, 2, 928, 80);
            for (int i = 0; i <= 74; ++i) { const float x = i < 74 ? 32.0f + 12.0f * (float)i : 916.0f; a.retQuad(0x22, 1, x, 80); a.retQuad(0x22, 3, x, 520); }
            a.retQuad(0x21, 0, 22, 6); a.retPrint(font, a.retText(0x1aa + topic), 62, ja ? 20.15f : 20.67f, ink, ja ? 1.9f : 0.6667f, 1);
            float y = 92; for (const auto& line : a.retWrap(a.retText(0x1b0 + firstKey[topic] - firstKey[0] + page), font, 888, ja ? 2.21f : 0.6667f)) { a.retPrint(font, line, 32, y, ink, ja ? 2.21f : 0.6667f, 1); y += ja ? 50.83f : 42.67f; }
            if (topic == 0 && page == 1) a.retQuad(0x23, 0, 122, 198); else if (topic == 0 && page == 2) a.retQuad(0x23, 1, 77, 242); else if (topic == 1 && page == 1) a.retQuad(0x23, 2, 77, 326);
            a.retQuad(0x29, 0, 255, 582); a.retPrint(font, a.retNumbers(0x1c0, page + 1, pagesN[topic]), 480, ja ? 591.95f : 590.17f, ink, ja ? 1.7f : 0.6667f, 0);
        }
        a.retQuad(0x18, 0, 0, 556); if (!(phase == 0x15 && a34 == 1)) a.retFade(a20);
    }
    void tick(App& a) override {
        if (stair.tick() && phase == 0x15 && a34 < 0) open(a, sel);
        if (phase == 0x14) { a20 -= 16384.0; if (a20 <= 0) { a20 = 0; phase = 0x15; } }
        else if (phase == 0x16) { a20 += 16384.0; if (a20 >= 500000.0) { a20 = 500000.0; leave = true; } }
        else if (phase == 0x15) {
            if (a34 == 2) { a20 += 16384.0; if (a20 >= 500000.0) { a20 = 500000.0; if (!a32) a34 = 0; else { a32 = false; topic = -1; a34 = -1; phase = 0x14; } a31 = false; } }
            else if (a34 == 0) { a20 -= 16384.0; if (a20 <= 0) { a20 = 0; a34 = 1; } }
            else if (a34 != 1) { t += 16384.0; if (t >= 166666.671875) { t -= 166666.671875; mascot = (mascot + 1) % 12; } } } }
    const char* next() override { if (!leave) return nullptr; leave = false; return leaveTo == 2 ? "GBA_HELP" : "OPTIONS"; }
    // the frame of a page: filled panel, side edges and a top / bottom row of 8 px tiles (offsets of the pad layout)
    void panel(App& a) {   // render 0x25314: edges at (208, 87) and (W - 208 - right width); (W - 2 * (208 + left width)) / tile width tiles, then one more ending at the right edge
        if (a.hlFrm.sz.size() < 4) return;
        const int px = 208, py = 87; const SDL_Point s0 = asz(a.hlFrm, 0), s1 = asz(a.hlFrm, 1), s2 = asz(a.hlFrm, 2), s3 = asz(a.hlFrm, 3);
        a.fillRect(px + 3, py + 3, GW - 2 * (px + s0.x) + 4, s0.y - 6, 255, 255, 255, 255);
        a.rtex(a.hlFrm, 0, px, py, s0.x, s0.y); a.rtex(a.hlFrm, 2, (float)(GW - px - s2.x), py, s2.x, s2.y);
        const int n = (int)((float)(GW - 2 * (px + s0.x)) / (float)s1.x); int x = px + s0.x;
        for (int i = 0; i < n; i++, x += s1.x) { a.rtex(a.hlFrm, 1, (float)x, py, s1.x, s1.y); a.rtex(a.hlFrm, 3, (float)x, (float)(py + s0.y - s3.y), s3.x, s3.y); }
        x = GW - px - s0.x - s1.x; a.rtex(a.hlFrm, 1, (float)x, py, s1.x, s1.y); a.rtex(a.hlFrm, 3, (float)x, (float)(py + s0.y - s3.y), s3.x, s3.y); }
    void draw(App& a, float) override {
        if (a.retReady()) { phoneDraw(a); return; }
        SDL_RenderSetLogicalSize(a.ren, GW, GH); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        static const int tm[48] = {0,1,2,3,3,3,4,5,6,7,8,3,9,10,11,12,13,14,15,16,17,18,19,3,3,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,3,35,36,37,38,39,3,3};
        for (int r = 0; r < 6; r++) for (int c = 0; c < 8; c++) a.rtex(a.opBg, tm[r * 8 + c], (float)(c * 128), (float)(r * 128), 128, 128);
        if (a31 || a34 < 0) {
            { const SDL_Point h = asz(a.hlHdr, 0); a.rtex(a.hlHdr, 0, 208, 50, h.x, h.y); }
            const SDL_Point bar = asz(a.mnBars, 0);   // the menu items' size (init: the bar frame's size shorts)
            for (int i = 0; i < rows(a); i++) { const SDL_Point b = asz(a.mnBars, i == sel ? 1 : 0); a.rtex(a.mnBars, i == sel ? 1 : 0, (float)px[i], (float)py[i], b.x, b.y);
                static const std::string home = kGbaHomePage; if (const std::string* s = i < N ? a.hdString(key[i]) : &home) { const float sc = 0.6667f; const float lh = (float)a.hdFont1.box[91].y * sc; a.printString(*s, (float)(px[i] + bar.x / 2), (float)py[i] + ((float)bar.y - lh) * 0.5f, 255, 255, 255, 255, sc, 0, false, 1); }
                if (i == sel) { const SDL_Point m = asz(a.mnMasc, mascot); a.rtex(a.mnMasc, mascot, (float)(px[i] + 36 - m.x), (float)(py[i] + (bar.y - m.y) / 2), m.x, m.y); } } }
        else {
            panel(a); { const SDL_Point t = asz(a.hlTab, 0); a.rtex(a.hlTab, 0, 208, 50, t.x, t.y); }
            if (const std::string* s = a.hdString(key[topic])) a.printString(*s, 228, 55, 16, 16, 112, 255, 0.4f, 1, false, 1);
            if (const std::string* s = a.hdString(firstKey[topic] + page)) a.printString(*s, (float)(208 + asz(a.hlFrm, 0).x), (float)(87 + asz(a.hlFrm, 1).x), 16, 16, 112, 255, 0.4f, 1, false, 1);   // the panel's corner + the edge frame's width, + the tile frame's width
            { const int f = topic == 0 && page == 1 ? 0 : topic == 0 && page == 2 ? 1 : topic == 1 && page == 1 ? 2 : -1;   // diagram: centred, its bottom on the panel's bottom tile row
              if (f >= 0 && f < (int)a.hlDia.sz.size() && a.hlFrm.sz.size() >= 4) { const SDL_Point d = asz(a.hlDia, f); const int bottom = 87 + asz(a.hlFrm, 0).y - asz(a.hlFrm, 3).y; a.rtex(a.hlDia, f, (float)((GW - d.x) / 2), (float)(bottom - d.y), d.x, d.y); } }
            { const SDL_Point t = asz(a.ssTab, 0); a.rtex(a.ssTab, 0, (float)((GW - t.x) / 2), (float)(GH - t.y), t.x, t.y); }
            if (const std::string* f = a.hdString(0x17f)) { char tx[128]; snprintf(tx, sizeof tx, f->c_str(), page + 1, pagesN[topic]); a.printString(tx, 512, (float)(GH - asz(a.ssTab, 0).y + 8), 16, 16, 112, 255, 0.4f, 0, false, 1); } }   // the bar's top + 4, + 4 more on the iPad
        a.rtex(a.ssArrows, 0, 0, (float)(768 - (a.ssArrows.sz[0].y - 2)), (a.ssArrows.sz[0].x - 2), (a.ssArrows.sz[0].y - 2));
        if (!(phase == 0x15 && a34 == 1)) a.fillRect(0, 0, GW, GH, 0, 0, 0, (int)(a20 / 500000.0 * 255.0));
    }
};

// ---------------------------------------------------------------- battle setup, players pane (HD 1.0 PlayerSelectScreen::renderPlayersPane 0x33514). Verified draw calls: panels, slot labels, player and CPU level texts.
// Not ported yet (listed in docs/roadmap.md): the two bottom sheets, the Host / Join network buttons, the back button and the second corner button.
// PlayerSelectScreen::process state 0x23 (HD 1.0 0x34e16).
struct PlayersTextureLoad {
    struct Clock {
        float elapsed = 0;
        unsigned frame = 0, frameCount = 0;

        void step(float dt) {
            elapsed += dt;
            const float period = 1000000.0f / elapsed;
            if (elapsed >= period) {
                elapsed -= period;
                if (++frame == frameCount) frame = 0;
            }
        }
    };

    Clock preview, character;
    float pulse = 0, pulseRate = 0;
    std::vector<int> textures;
    size_t loaded = 0;

    // Returns true when the next screen state is 0x24. The original retires
    // the list on the tick after the last upload.
    template <class Put, class Release>
    bool step(float dt, int screenWidth, Put put, Release release) {
        if (loaded >= textures.size()) {
            for (auto it = textures.rbegin(); it != textures.rend(); ++it) release(*it);
            textures.clear();
            return true;
        }

        put(textures[loaded], 1);
        ++loaded;
        character.step(dt);
        pulseRate += 5.0f;
        pulse += 5.0f;
        if (pulse >= static_cast<float>(screenWidth) * 1.1f) {
            const float negativeWidth = -static_cast<float>(screenWidth);
            pulse = negativeWidth * 0.15f;
            pulseRate = negativeWidth * 0.05f;
        }
        preview.step(dt);
        return false;
    }
};

// PlayerSelectScreen::process, states 0x26 / 0x27 (HD 1.0 0x34de4; ground truth tools/oracle/players_state_probe.py, read in docs/roadmap.md 2026-11-14).
// 0x26: the fade timer +0xa38 grows by dt; at >= 500000 it clamps and, when +0xa3c is set, requests Menu (4).
// 0x27: acts only when (state timer & 7) > 4. Network flag: precalc(a40 == 1, 7) and screen 0x11.
// Local: split flag +0xa7d gives remove(0x63) / put(0x64, 1); a40 == 1 -> screen 0x13 (split 0x14), else 0xf (split 0x10); precalc(a40 == 1, 7).
// PlayerSelectScreen::handleInput routing in state 0x25 (HD 1.0 0x34fb8): +0xa44 == 0 -> processPlayersPane, == 1 -> processSettingsPane, else nothing.
static std::string playersRouteOps(int a44) { return a44 == 0 ? "ppane" : a44 == 1 ? "spane" : ""; }
static int playersFlowStep(int st, int tim, int a3c, int a40, int net, int split, float dt, float& fade, std::string& ops) {
    ops.clear(); char b[64];
    auto add = [&](const char* t) { if (!ops.empty()) ops += ';'; ops += t; };
    if (st == 0x26) { fade = fade + dt; if (!(fade >= 500000.0f)) return 0; fade = 500000.0f; return a3c == 0 ? 0 : 4; }
    if (st == 0x24) { fade = fade - dt; if (fade > 0.0f) return 0; fade = 0.0f; add("change(37)"); add("song(5)"); return 0; }   // fade-in ends: changeGameState(0x25) then playSong(5)
    if (st != 0x27 || (tim & 7) <= 4) return 0;
    snprintf(b, sizeof b, "precalc(%d,7)", a40 == 1 ? 1 : 0);
    if (net) { add(b); return 0x11; }
    if (split) { add("remove(99,0)"); add("put(100,1)"); }
    add(b);
    if (a40 == 1) return split ? 0x14 : 0x13;
    return split ? 0x10 : 0xf;
}
// iPad PlayerSelectScreen::render (HD 1.0 0x35154).
struct PlayersFrame {
    int state = 0x23, pane = 0, team = 0, costume = 0;
    int loaded = 0, textureCount = 0, catFrame = 0, mouseFrame = 0;
    float fade = 500000.0f, catX = -GW * 0.15f, mouseX = -GW * 0.05f;

    void draw(App& app, const std::function<void(int)>& drawPane) const {
        const auto texture = [&](int id, int frame, float x, float y, bool tile) {
            Sheet* sheet = app.imgSheet(id);
            if (!sheet || frame < 0 || frame >= static_cast<int>(sheet->fr.size())) return;
            if (!tile && state == 0x23) {
                x += sheet->off[frame].x;
                y += sheet->off[frame].y;
            }
            const int w = tile ? 128 : sheet->sz[frame].x;   // the anchored size shorts (imgSheet)
            const int h = tile ? 128 : sheet->sz[frame].y;
            if (app.uiLog) {
                char line[128];
                snprintf(line, sizeof line, "RT %d %d %.4f %.4f %d %d", id, frame, x, y, w, h);
                app.uiLog->push_back(line);
            } else {
                const SDL_Rect src = tile ? SDL_Rect{sheet->fr[frame].x, sheet->fr[frame].y, std::min(128, sheet->fr[frame].w), std::min(128, sheet->fr[frame].h)} : sheet->fr[frame];   // the inset rect (SetTextureAnchor)
                const SDL_FRect dst{x, y, static_cast<float>(w), static_cast<float>(h)};
                SDL_RenderCopyF(app.ren, sheet->tex, &src, &dst);
            }
        };
        const auto overlay = [&](int alpha) {
            if (app.uiLog) app.uiLog->push_back("black " + std::to_string(alpha));
            else app.fillRect(0, 0, GW, GH, 0, 0, 0, alpha);
        };
        const auto message = [&](const std::string& text) {
            if (app.hdFont.box.size() <= 91) return;
            const float y = GH * 0.5f - app.hdFont.box[91].y;
            app.printString(text, GW * 0.5f, y, 255, 255, 255, 255, 1.0f, 0, false);
        };

        if (state == 0x23) {
            overlay(255);
            if (const auto* format = app.hdString(0x17d)) {
                char text[128];
                snprintf(text, sizeof text, format->c_str(), loaded, textureCount);
                message(text);
            }
            texture(40, catFrame, catX, GH * 0.75f, false);
            texture(costume == 1 ? 75 : costume == 2 ? 63 : 51, mouseFrame, mouseX, GH * 0.75f, false);
            return;
        }

        // The iPad tile map, resource key 0x126 (record 880).
        static constexpr int tiles[6][8] = {
            {0, 1, 2, 3, 4, 4, 4, 4}, {5, 6, 7, 8, 9, 10, 4, 4},
            {11, 12, 4, 4, 13, 14, 4, 15}, {16, 17, 18, 19, 20, 21, 22, 23},
            {24, 25, 26, 27, 28, 29, 30, 31}, {32, 4, 4, 4, 33, 34, 35, 36},
        };
        for (int row = 0; row < 6; ++row)
            for (int col = 0; col < 8; ++col)
                texture(28, tiles[row][col], 128.0f * col, 128.0f * row, true);
        texture(34, team == 1 ? 3 : 2, 208, 50, false);
        if (pane == 0 || pane == 1) drawPane(pane);
        if (state == 0x24 || state == 0x26) {
            overlay(static_cast<int>((fade / 500000.0f) * 255.0f));
        } else if (state == 0x27) {
            overlay(192);
            if (const auto* text = app.hdString(0x182)) message(*text);
        }
    }
};

struct PlayersPane {
    // HD 1.0 renderPlayersPane, iPad branch, local setup.
    static void drawPad(App& a, const int human[4], const int level[4], int slider, int pressed,
                        std::vector<std::string>* trace) {
        Sheet* labels = a.imgSheet(36);
        if (!labels || a.hdFont.box.size() <= 91 || a.hdFontW.empty()) return;
        const float lineHeight = static_cast<float>(a.hdFont.box[91].y);
        const auto texture = [&](int image, int frame, int x, int y) {
            Sheet* sheet = a.imgSheet(image);
            if (!sheet || frame >= static_cast<int>(sheet->sz.size())) return;
            const int w = sheet->sz[frame].x, h = sheet->sz[frame].y;   // anchored sizes (entry +0x14/+0x16)
            if (trace) {
                char line[128];
                snprintf(line, sizeof line, "RT %d %d %d %d %d %d", image, frame, x, y, w, h);
                trace->push_back(line);
            } else a.imgQuad(*sheet, frame, x, y, w, h);
        };
        const auto label = [&](int key, int x, int y, int width, int height,
                               float scale, int color, bool shrink) {
            const auto* text = a.hdString(key);
            if (!text) return;
            const int center = x + width / 2;
            const float top = y + (height - lineHeight * scale) * 0.5f;
            if (shrink) {
                int textWidth;
                do {
                    textWidth = a.hdTextWidth(*text, 0, scale);
                    scale -= 0.05f;
                } while (textWidth > 103);
            }
            if (trace) {
                char line[256];
                snprintf(line, sizeof line, "PS %s %d %.1f %.3f %d", text->c_str(), center, top, scale, color);
                trace->push_back(line);
            } else a.printString(*text, static_cast<float>(center), top, color, color, color, 255, scale, 0, false);
        };

        if (Sheet* panes = a.imgSheet(35)) {   // x starts at 213 and steps by each pane's anchored width + 5
            int x = 213;
            for (int p = 0; p < 4 && p < static_cast<int>(panes->sz.size()); ++p) { texture(35, p, x, 178); x += panes->sz[p].x + 5; }
        }
        for (int p = 0; p < 4; ++p) {
            texture(36, human[p] ? 3 : 2, 234 + 151 * p, 219);
            texture(36, human[p] ? 2 : 3, 234 + 151 * p, 278);
        }
        texture(12, pressed == 8 ? 3 : 2, 84, 560);
        texture(12, pressed == 9 ? 3 : 2, 634, 560);
        for (int p = 0; p < 4; ++p) {
            label(0x1df, 234 + 151 * p, 219, 103, 31, 0.55f, 0, true);
            label(0x1e0, 234 + 151 * p, 278, 103, 31, 0.55f, 0, true);
        }
        label(0x1db, 84, 560, 306, 60, 1.0f, 255, true);
        label(0x1dc, 634, 560, 306, 60, 1.0f, 255, true);

        for (int p = 0; p < 4; ++p) {
            const int x = 244 + p * 151, y = 314;
            if (p != 0 && slider == p) {
                texture(36, 0, x, y);
                for (int row = 0; row < 6; ++row)
                    label(0x1e1 + row, x, y + 28 * row, 104, 28, 0.5f, 0, false);
                if (labels->off.size() > 4) {
                    const auto& offset = labels->off[4];
                    texture(36, 4, x + 52 + offset.x, y + 28 * level[p] + 14 + offset.y);
                }
            } else {
                texture(36, 1, x, y);
                label(0x1e1 + (p == 0 ? 0 : level[p]), x, y, 104, 29, 0.5f, 0, false);
            }
        }
        texture(17, 0, 0, 711);
        texture(17, 1, 967, 711);
    }

    // human[p] 1 = human, 0 = CPU; level[p] = CPU level index (0 Weak .. 3 Strong), shown as 'Weak' text in the level tag
    static void draw(App& a, const int human[4], const int level[4], std::vector<std::string>* log) {
        auto rt = [&](Sheet& sh, int sx, int sy, int sw, int sh_, float x, float y, int w, int h) {
            if (log) { char t[120]; snprintf(t, sizeof t, "RT %.1f %.1f %d %d %d %d %d %d", x, y, w, h, sx, sy, sw, sh_); log->push_back(t); return; }
            if (!sh.tex) return; SDL_Rect s{sx, sy, sw, sh_}; SDL_Rect d{(int)x, (int)y, w, h}; SDL_RenderCopy(a.ren, sh.tex, &s, &d); };
        auto txt = [&](const std::string& s, float x, float y, float sc) {
            if (log) { char t[200]; snprintf(t, sizeof t, "PS %s %.1f %.1f %.3f 0", s.c_str(), x, y, sc); log->push_back(t); return; }
            a.printString(s, x, y, 255, 255, 255, 255, sc, 0, false, 0); };
        // sizes are the anchored frame sizes (BHLib_SetTextureAnchor: raw - 2) and the sources their pixel rects inset one texel; panes step by width + 5
        for (int p = 0; p < 4; p++) rt(a.plPanels, 148 * p + 1, 1, 146, 309, 15.0f + 151.0f * p, 50.0f, 146, 309);   // panels: sheet 35 frame strip
        for (int p = 0; p < 4; p++) { float sx = 31.0f + 151.0f * p;   // slot labels (sheet 36): 'Human' row at y 81 (lit when human), 'Computer' row at y 125
            rt(a.plLabels, 108, human[p] ? 34 : 1, 103, 31, sx, 81.0f, 103, 31); rt(a.plLabels, 108, human[p] ? 1 : 34, 103, 31, sx, 125.0f, 103, 31); }
        rt(a.plBottom, 1, 129, 306, 60, 84.0f, 287.0f, 306, 60); rt(a.plBottom, 1, 129, 306, 60, 262.0f, 287.0f, 306, 60);   // bottom sheets: image 12 frame 2
        for (int p = 0; p < 4; p++) { float sx = 31.0f + 151.0f * p; txt("Human", sx + 51.0f, 87.7f, 0.5f); txt("Computer", sx + 51.0f, 131.7f, 0.5f); }
        for (int p = 0; p < 4; p++) {   // level tags: 104 x 29 at y 151 (lit state not traced: drawn at the default frame)
            float sx = 37.0f + 151.0f * p; rt(a.plLabels, 108, 67, 104, 29, sx, 151.0f, 104, 29);
            if (const std::string* s = a.hdString(0x1e1 + (p == 0 ? 0 : level[p]))) txt(*s, sx + 52.0f, 157.5f, 0.5f); }   // player 0 uses the constant key 0x1e1; players 1..3 read their field (+0xd4c, +0xd50, +0xd54); text = key 0x1e1 + the CPU type (0 Weak, 1 Hates Cats, 2 Loves Mice, 3 Tough, 4 Random, 5 None)
        rt(a.ssArrows, 1, 1, 57, 57, 0.0f, 711.0f, 57, 57); rt(a.ssArrows, 61, 1, 57, 57, 967.0f, 711.0f, 57, 57);   // back button (image 17 frame 0) and the corner button (frame 1), both 57 x 57
    }
};

// ---------------------------------------------------------------- battle setup, players pane input helpers (HD 1.0 PlayerSelectScreen::mutexPlayer 0x2f438, repositionSliderPanelItems 0x2f474); checked with tools/oracle/hd_players_helpers_probe.py
struct PlayersInputHelpers {
    // rows: 0..7 of the pane (stride 0x28 at +0x2e holds one byte per row: 1 = lit). mutexPlayer(a, b, v): v != 0 -> a cleared, b set; v == 0 -> a set, b cleared
    static void mutexPlayer(uint8_t lit[], int a, int b, int v) { lit[a] = v ? 0 : 1; lit[b] = v ? 1 : 0; }
    // repositionSliderPanelItems(x, y): the pane's origin is (x, y); the five further rows stack below it, each at the previous row's y + its height
    struct Row { int x, y, h; };
    static void reposition(int x, int y, Row rows[6]) { int yy = y; for (int i = 0; i < 6; i++) { rows[i].x = x; rows[i].y = yy; yy += rows[i].h; } }
};

// ---------------------------------------------------------------- players pane input, cases 0..13 (HD 1.0 PlayerSelectScreen::handlePlayersPaneInput 0x31d24); the field names are the screen offsets (+0xd3c etc.)
// checked with tools/players_input_diff.py against the original under Unicorn (tools/oracle/hd_players_input_probe.py), in the same item sequence
struct PlayersInputLogic {
    int d58 = -1, d3c = 0, d40 = 0, d44 = 0, a40 = 0, a3c = 0, a38 = 0, d20 = 0, a7c = 0, d18 = 0, g170 = 0; std::vector<int> sfx; bool gameState38 = false;
    bool networkReady = false, d34 = false;
    bool openSettings = false, settingsSyncRequested = false;
    void play(int id) { sfx.push_back(id); }
    void mutex(int a, int b, int v) { (void)a; (void)b; (void)v; }   // the lit flags of the two buttons (not in this dump)
    // one press on item it (press = 0); returns after the switch's own sound and state effects
    void press(int it) {
        a3c = 0;
        if (it == 8 || it == 9) { if (d18 == 0) return; }   // the early return of the pane (clears the item's flag, nothing else)
        switch (it) {
        case 0: case 1: play(3); return;
        case 2: if (d20 == 0 && a7c != 0) { play(2); d3c = 0; mutex(2, 3, 0); d58 = -1; return; } play(3); return;
        case 3: if (d20 == 0 || (g170 != 0)) { play(1); d3c = 1; mutex(2, 3, 1); if (d58 == 1) { d58 = -1; return; } d58 = 1; return; } play(3); return;   // the slider re-layout is in PlayersInputHelpers
        case 4: if (d20 == 0 && a7c != 0) { play(2); d40 = 0; d58 = -1; return; } play(3); return;
        case 5: if (d20 == 0 || (g170 != 0)) { play(1); d40 = 1; mutex(4, 5, 1); if (d58 == 2) { d58 = -1; return; } d58 = 2; return; } play(3); return;
        case 6: if (d20 == 0 && a7c != 0) { play(2); d44 = 0; d58 = -1; return; } play(3); return;
        case 7: if (d20 == 0 || (g170 != 0)) { play(1); d44 = 1; mutex(6, 7, 1); if (d58 == 3) { d58 = -1; return; } d58 = 3; return; } play(3); return;
        case 10: case 11: play(2); return;
        case 12: if (d20 == 0 || g170 != 0) { play(2); a40 = (a40 == 0) ? 1 : 0; return; } play(3); return;
        case 13: if (d20 == 0) { play(3); a3c = 1; a38 = 0; gameState38 = true; return; } return;
        case 14:
            if (d20 != 0) {
                if (g170 == 0 || !networkReady) { play(3); return; }
                play(2);
                if (d34) settingsSyncRequested = true;
            }
            play(2);
            openSettings = true;
            return;
        default: return;
        }
    }
};

// ---------------------------------------------------------------- battle setup, settings pane: menu item rectangles (HD 1.0 PlayerSelectScreen::initSettingsPaneMenuItems 0x31690, phone-style branch: +0xa7c = 0)
// items: 0 back (0, 711, 57 x 57), 1 corner (967, 711, 57 x 57), 2..9 buttons 30 x 30. Values read from the original under Unicorn (tools/players_settings_diff.py).
struct SettingsPaneItems {
    struct PaneRect { int x, y, w, h; };
    static int hit(const PaneRect* rects, int count, int x, int y) {
        for (int i = 0; i < count; ++i) {
            const auto& r = rects[i];
            if (r.x <= x && x <= r.x + r.w && r.y <= y && y <= r.y + r.h) return i;
        }
        return -1;
    }
    // updateMenuItemFromTouchEvent (press, 0): the first item (in order 0..9) whose rect contains the point, edges inclusive; -1 if none
    static int hit(int x, int y) { PaneRect r[10]; layout(r); return hit(r, 10, x, y); }
    static void layout(PaneRect out[10]) {
        out[0] = {0, 711, 57, 57}; out[1] = {967, 711, 57, 57};
        static const int bx[8] = {12, 207, 12, 207, 248, 443, 248, 443}, by[8] = {205, 205, 240, 240, 52, 52, 91, 91};
        for (int i = 0; i < 8; i++) out[2 + i] = {bx[i], by[i], 30, 30};
    }

    // HD initSettingsPaneMenuItems, iPad branch. Network mode omits both
    // launch buttons from the active menu items.
    static int layoutPad(PaneRect (&out)[37], bool network) {
        for (int i = 0; i < 25; ++i)
            out[i] = {228 + (i % 5) * 54, 258 + (i / 5) * 34, 46, 30};
        out[25] = {0, 711, 57, 57};
        out[26] = {967, 711, 57, 57};
        out[27] = {208, 444, 40, 40};
        out[28] = {468, 444, 40, 40};
        out[29] = {208, 500, 40, 40};
        out[30] = {468, 500, 40, 40};
        out[31] = {533, 250, 40, 40};
        out[32] = {793, 250, 40, 40};
        out[33] = {533, 312, 40, 40};
        out[34] = {793, 312, 40, 40};
        if (network) return 35;
        out[35] = {364, 610, 118, 93};
        out[36] = {542, 610, 118, 93};
        return 37;
    }

    static void drawPadTexture(App& app, std::vector<std::string>* trace, int image, int frame, int x, int y) {
        Sheet* sheet = app.imgSheet(image);
        if (!sheet || frame >= static_cast<int>(sheet->sz.size())) return;
        const int w = sheet->sz[frame].x, h = sheet->sz[frame].y;   // anchored sizes (entry +0x14/+0x16)
        if (trace) {
            char line[96];
            snprintf(line, sizeof line, "RT %d %d %d %d %d %d", image, frame, x, y, w, h);
            trace->push_back(line);
        } else app.imgQuad(*sheet, frame, x, y, w, h);
    }

    // HD 1.0 renderSettingsPane: the three backgrounds and the 25 stage cells.
    static void drawPadStageGrid(App& app, int selected, std::vector<std::string>* trace) {
        drawPadTexture(app, trace, 38, 0, 208, 247);
        drawPadTexture(app, trace, 38, 1, 548, 361);
        drawPadTexture(app, trace, 38, 2, 508, 351);

        PaneRect items[37];
        layoutPad(items, false);
        for (int i = 0; i < 25; ++i) {
            const auto& cell = items[i];
            drawPadTexture(app, trace, 31, i == selected ? 1 : 0, cell.x, cell.y);
            const std::string text = i == 24 ? "?" : std::to_string(i + 1);
            const int x = cell.x + cell.w / 2, y = cell.y + 4;
            if (trace) {
                char line[96];
                snprintf(line, sizeof line, "PS %s %d %d", text.c_str(), x, y);
                trace->push_back(line);
            } else app.printString(text, x, y, 255, 255, 255, 255, 0.75f, 0, false);
        }
    }

    struct PadRules {
        int pointIndex, speedIndex, timeIndex;
        bool highMice, split;
    };

    // PlayerSelectScreen::handleSettingsPaneInput (HD 1.0, 0x32d24).
    struct LocalPadInput {
        enum class Action { None, Preview, Players, Launch };
        struct Result { Action action = Action::None; int sound = -1; };

        PadRules rules{2, 2, 2, false, false};
        int stage = 0;
        bool launching = false;

        Result touch(int x, int y, int phase) {
            if (launching || phase != 0) return {};
            PaneRect items[37];
            const int count = layoutPad(items, false);
            return act(hit(items, count, x, y), x >= 564 && x <= 798 && y >= 367 && y <= 555);
        }
        Result act(int item, bool onPreview) {
            if (launching) return {};
            if (item >= 0 && item < 25) {
                stage = item;
                return {Action::Preview, 0};
            }
            if (item == 25) return {Action::Players, 2};
            if (item == 26 || (item == -1 && onPreview)) {
                launching = true;
                return {Action::Launch, 2};
            }
            if (item >= 27 && item <= 34) {
                const int delta = (item & 1) ? -1 : 1;
                if (item <= 28) rules.pointIndex = std::clamp(rules.pointIndex + delta, 0, 4);
                else if (item <= 30) rules.speedIndex = std::clamp(rules.speedIndex + delta, 0, 4);
                else if (item <= 32) rules.timeIndex = std::clamp(rules.timeIndex + delta, 0, 2);
                else rules.highMice = std::clamp(static_cast<int>(rules.highMice) + delta, 0, 1) != 0;
                return {Action::None, 1};
            }
            if (item == 35 || item == 36) {
                rules.split = item == 36;
                return {Action::None, 0};
            }
            return {};
        }
    };

    // Local iPad path following the stage grid. The preview texture is generated
    // separately and drawn at this point, before the two corner buttons.
    static void drawPadRules(App& app, const PadRules& rules, const std::function<void(const SDL_Rect&)>& preview,
                             std::vector<std::string>* trace) {
        const auto label = [&](int x, int y, int key, auto... values) {
            const auto* format = app.hdString(key);
            if (!format) return;
            char text[128];
            snprintf(text, sizeof text, format->c_str(), values...);
            if (trace) {
                char line[180];
                snprintf(line, sizeof line, "PS %s %d %d", text, x, y);
                trace->push_back(line);
            } else app.printString(text, x, y, 0, 0, 0, 255, 0.55f, 0, false);
        };
        static constexpr int speeds[] = {0x185, 0x186, 0x1ab, 0x187, 0x188};
        const auto text = [&](int key) {
            const auto* value = app.hdString(key);
            return value ? value->c_str() : "";
        };
        drawPadTexture(app, trace, 33, 0, 208, 443);
        label(356, 455, 0x183, rules.pointIndex + 1);
        drawPadTexture(app, trace, 33, 0, 208, 500);
        label(356, 512, 0x184, text(speeds[rules.speedIndex]));
        drawPadTexture(app, trace, 33, 0, 532, 251);
        label(680, 263, 0x189, rules.timeIndex + 1, text(rules.timeIndex == 0 ? 0x18a : 0x18b));
        drawPadTexture(app, trace, 33, 0, 532, 313);
        label(680, 325, 0x18c, text(rules.highMice ? 0x18d : 0x1ab));

        PaneRect items[37];
        layoutPad(items, false);
        for (int i = 0; i < 2; ++i) {
            const auto& button = items[35 + i];
            drawPadTexture(app, trace, 39, i, button.x, button.y);
            if (i == static_cast<int>(rules.split)) {
                const PaneRect border[] = {
                    {button.x - 9, button.y - 10, button.w + 18, 3},
                    {button.x + button.w + 7, button.y - 9, 3, button.h + 18},
                    {button.x - 9, button.y + button.h + 7, button.w + 18, 3},
                    {button.x - 10, button.y - 9, 3, button.h + 18},
                };
                for (const auto& r : border) {
                    if (trace) {
                        char line[100];
                        snprintf(line, sizeof line, "FR %d %d %d %d 192 35 35 255", r.x, r.y, r.w, r.h);
                        trace->push_back(line);
                    } else app.fillRect(r.x, r.y, r.w, r.h, 192, 35, 35, 255);
                }
            }
        }
        if (preview) preview({564, 367, 234, 188});
        for (int i = 0; i < 2; ++i)
            drawPadTexture(app, trace, 17, i, items[25 + i].x, items[25 + i].y);
    }
};

// ---------------------------------------------------------------- settings pane: CPU level list rows (HD 1.0 renderSettingsPane 0x2fa70, default scroll 0 = pane +0xab0): 'Level 1'..'Level 24' then 'Random'; text x 61, scale 0.75, y = 115 + 24 k (+ the scroll offset); 'Random' at y 691
struct LocalPlayersPaneInput {
    PlayersInputLogic controls;
    std::array<int, 4> levels{};

    LocalPlayersPaneInput() {
        controls.a7c = 1;
        controls.d3c = controls.d40 = controls.d44 = 1;
    }

    void touch(int x, int y, int phase) {
        controls.sfx.clear();
        controls.openSettings = false;
        controls.gameState38 = false;
        if (phase != 0) return;
        controls.a3c = 0;
        using Rect = SettingsPaneItems::PaneRect;
        if (controls.d58 != -1) {
            Rect rows[6];
            for (int row = 0; row < 6; ++row)
                rows[row] = {244 + 151 * controls.d58, 314 + 28 * row, 104, 28};
            int row = SettingsPaneItems::hit(rows, 6, x, y);
            if (row >= 0) {
                levels[controls.d58] = row;
                controls.d58 = -1;
                controls.play(1);
                return;
            }
        }
        // HD 1.0 initPlayersPaneMenuItems. The two connection overlays
        // (items 10 and 11) are disabled in the local pane.
        constexpr Rect items[] = {
            {234, 219, 103, 31}, {234, 278, 103, 31}, {385, 219, 103, 31}, {385, 278, 103, 31},
            {536, 219, 103, 31}, {536, 278, 103, 31}, {687, 219, 103, 31}, {687, 278, 103, 31},
            {84, 560, 306, 60}, {634, 560, 306, 60}, {0, 0, -1, -1}, {0, 0, -1, -1},
            {208, 50, 608, 56}, {0, 711, 57, 57}, {967, 711, 57, 57},
        };
        controls.press(SettingsPaneItems::hit(items, 15, x, y));
    }
};

struct BattleSetupMode : Screen {
    PlayersFrame frame;
    LocalPlayersPaneInput players;
    SettingsPaneItems::LocalPadInput settings;
    int stateTicks = 0;
    const char* destination = nullptr;

    static constexpr int kHcapX = 234, kHcapY = 400, kHcapW = 103, kHcapH = 31;   // port row in the empty lower part of each player pane: the Human / Computer plate, 151 per player
    static constexpr SDL_Rect kHostRect{84, 560, 306, 60}, kJoinRect{634, 560, 306, 60};   // the original Host / Join buttons (items 8 and 9)
    void goOnline(App& a, bool host) {                  // with the rules chosen here
        if (a.online.stage() == net::Online::Closed) { MatchRules& r = a.online.rules; r = a.onlineRules(frame.team != 0, settings.stage, settings.rules.pointIndex + 1); r.speed = (uint8_t)settings.rules.speedIndex; r.minutes = (uint8_t)(settings.rules.timeIndex + 1); r.highMice = settings.rules.highMice; r.clamp(); a.online.rulesSet = true; }
        a.playSfx(2); destination = host ? "NET_HOST" : "NET_JOIN";
    }
    BattleSetupMode() { frame.state = 0x24; }  // SDL loads the required sheets before the fade.

    // ---- the phone layout (iOS 1.1.2 PlayerSelectScreen, device class 7: initPlayersPaneMenuItems 0x349ac, initSettingsPaneMenuItems 0x33fa0, their inputs 0x362c0 / 0x3586c, renderPlayersPane, renderSettingsPane)
    App::RetList list;
    static constexpr int kPhoneHcapY = 430, kSplitX[2] = {150, 290}, kSplitY = 555, kSplitW = 88, kSplitH = 70;   // ours: the original phone screen has no handicap row and no split buttons
    static float phonePitch(App& a) { return a.lang == 5 ? 51.5f : 48.0f; }
    void phoneStage(App& a, int row) { row = std::clamp(row, 0, 24); if (row != settings.stage) { settings.act(row, false); a.playSfx(0); } list.show(settings.stage, phonePitch(a)); }
    void phoneSettings(App& a, int item, bool onPreview = false) { list.dragging = false; settingsResult(a, settings.act(item, onPreview)); }
    void phoneEvent(App& a, const SDL_Event& e) {
        const MenuPress press(e); const bool rules = frame.pane == 1; const float pitch = phonePitch(a);
        if (press.cancel) { onBackButton(a); return; }
        if (press.ok || press.dx || press.dy || press.page) {
            if (rules) { if (press.ok) phoneSettings(a, 26); else phoneStage(a, settings.stage + press.dy + 5 * (press.dx ? press.dx : press.page)); }
            else if (players.controls.d58 == -1) { if (press.ok) phonePlayers(a, 14); else if (press.dx) phonePlayers(a, 12); }
            return;
        }
        if (rules && e.type == SDL_MOUSEWHEEL && e.wheel.y) { phoneStage(a, settings.stage - (e.wheel.y > 0 ? 1 : -1)); return; }
        int px, py; if (!a.retPoint(e, px, py)) return;
        if (e.type == SDL_MOUSEMOTION) { list.drag(py, 25, pitch); return; }
        if (e.type == SDL_MOUSEBUTTONUP) { if (list.dragging) { list.drag(py, 25, pitch); settings.act(std::min(list.release(pitch), 24), false); list.show(settings.stage, pitch); } return; }
        auto in = [&](int x, int y, int w, int h) { return px >= x && px <= x + w && py >= y && py <= y + h; };
        if (rules) {
            static constexpr int kAt[8][2] = {{24, 410}, {414, 410}, {24, 480}, {414, 480}, {496, 104}, {886, 104}, {496, 182}, {886, 182}};
            if (in(0, 556, 84, 84)) { phoneSettings(a, 25); return; }
            if (in(876, 556, 84, 84)) { phoneSettings(a, 26); return; }
            for (int i = 0; i < 8; ++i) if (in(kAt[i][0], kAt[i][1], 60, 60)) { phoneSettings(a, 27 + i); return; }
            for (int i = 0; i < 2; ++i) if (in(kSplitX[i] - 10, kSplitY - 10, kSplitW + 20, kSplitH + 20)) { phoneSettings(a, 35 + i); return; }
            if (in(546, 278, 372, 286)) phoneSettings(a, -1, true); else if (App::RetList::inside(px, py)) list.press(py);
            return;
        }
        auto& c = players.controls;
        if (c.d58 != -1) for (int row = 0; row < 6; ++row) if (in(74 + 222 * c.d58, 302 + 43 * row, 156, 43)) { players.levels[(size_t)c.d58] = row; c.d58 = -1; a.playSfx(1); return; }
        if (in(0, 556, 84, 84)) { phonePlayers(a, 13); return; }
        if (in(876, 556, 84, 84)) { phonePlayers(a, 14); return; }
        if (in(84, 574, 306, 60)) { goOnline(a, true); return; }
        if (in(560, 574, 306, 60)) { goOnline(a, false); return; }
        if (in(24, 8, 914, 86)) { phonePlayers(a, 12); return; }
        for (int p = 0; p < 4; ++p) {
            const int x = 62 + 222 * p; if (in(x, 162, 154, 46)) { phonePlayers(a, 2 * p); return; } if (in(x, 250, 154, 46)) { phonePlayers(a, 2 * p + 1); return; }
            if (c.d58 == -1 && in(x, kPhoneHcapY, 154, 46)) { int& h = a.settings.handicap[p]; h = (h + 1) % 6; a.saveSettings(); a.playSfx(1); return; }
        }
    }
    void phonePlayers(App& a, int item) { auto& c = players.controls; c.sfx.clear(); c.openSettings = c.gameState38 = false; c.a3c = 0; c.press(item); playersResult(a); if (frame.pane == 1) list.show(settings.stage, phonePitch(a)); }
    void phoneHandicap(App& a, int p) {   // the purple frame of the Human button, cut out of the player's own pane along its outline, with the button's white plate on it
        const float dy = (float)(kPhoneHcapY - 162);
        if (Sheet* panes = a.uiLog ? nullptr : a.ret(0x2c); panes && (int)panes->sz.size() > p) {
            static constexpr float edge[12][2] = {{17, 55}, {191, 55}, {197, 58}, {200, 66}, {206, 107}, {205, 111}, {201, 115}, {26, 115}, {20, 112}, {18, 104}, {11, 63}, {13, 57}};
            const SDL_Rect& fr = panes->fr[(size_t)p]; SDL_Vertex v[12]; int fan[30];
            for (int i = 0; i < 12; ++i) { v[i].position = {30.0f + 222.0f * (float)p + edge[i][0], 100 + dy + edge[i][1]}; v[i].color = {255, 255, 255, 255}; v[i].tex_coord = {((float)fr.x + edge[i][0]) / (float)panes->w, ((float)fr.y + edge[i][1]) / (float)panes->h}; }
            for (int i = 0; i < 10; ++i) { fan[3 * i] = 0; fan[3 * i + 1] = i + 1; fan[3 * i + 2] = i + 2; }
            SDL_RenderGeometry(a.ren, panes->tex, v, 12, fan, 30);
        }
        a.retQuad(0x2d, 2, 62.0f + 222.0f * (float)p, (float)kPhoneHcapY); const bool ja = a.lang == 5;
        a.retPrint(ja ? 2 : 0, App::wide("Handicap " + std::to_string(a.settings.handicap[p])), 139.0f + 222.0f * (float)p, (float)kPhoneHcapY + 5.4f, {0, 0, 0, 255}, ja ? 0.55f : 1.1f, 0, 146);
    }
    void phonePlayersPane(App& a) {
        const bool ja = a.lang == 5; const SDL_Color ink{0, 0, 0, 255}, white{255, 255, 255, 255}; const auto& c = players.controls; const int cpu[4] = {0, c.d3c, c.d40, c.d44};
        for (int p = 0; p < 4; ++p) a.retQuad(0x2c, p, 30.0f + 222.0f * (float)p, 100);
        for (int p = 0; p < 4; ++p) for (int k = 0; k < 2; ++k) a.retQuad(0x2d, (cpu[p] != 0) == (k == 1) ? 3 : 2, 62.0f + 222.0f * (float)p, k ? 250.0f : 162.0f);
        a.retQuad(0x13, 2, 84, 574); a.retQuad(0x13, 2, 560, 574);
        for (int p = 0; p < 4; ++p) for (int k = 0; k < 2; ++k) a.retPrint(0, a.retText(0x222 + k), 139.0f + 222.0f * (float)p, (k ? 250.0f : 162.0f) + (ja ? 10.35f : 5.4f), ink, 1.1f, 0, 152);
        for (int k = 0; k < 2; ++k) a.retPrint(0, a.retText(0x21e + k), k ? 713.0f : 237.0f, ja ? 586.5f : 582.0f, white, 1.5f, 0, 240);
        for (int p = 0; p < 4; ++p) {
            const float x = 74.0f + 222.0f * (float)p;
            if (c.d58 != p || p == 0) { phoneHandicap(a, p); a.retQuad(0x2d, 1, x, 302); a.retPrint(0, a.retText(0x224 + (p ? players.levels[(size_t)p] : 0)), x + 78, ja ? 311.5f : 307.0f, ink, 1, 0, 146); continue; }
            a.retQuad(0x2d, 0, x, 302);
            for (int k = 0; k < 6; ++k) a.retPrint(0, a.retText(0x224 + k), x + 78, (ja ? 312.0f : 307.5f) + 43.0f * (float)k, ink, 1, 0, 146);
            a.retQuad(0x2d, 4, x - 5, 302.0f + 43.0f * (float)players.levels[(size_t)p]);
        }
    }
    void phoneSettingsPane(App& a) {
        const bool ja = a.lang == 5; const SDL_Color ink{0, 0, 0, 255}; const float pitch = phonePitch(a); const auto& r = settings.rules; if (!list.dragging) list.show(settings.stage, pitch);
        a.retTiles(0x2f, 0, 24, 104); a.retTiles(0x30, 1, 534, 274); a.retQuad(0x2e, 0, 474, 270);
        a.drawRetList(list, 25, pitch, 0, 0, [&](int i, float y) { a.retPrint(0, i == 24 ? a.retText(0x228) : a.retFormat(0x1d0, i + 1), 96, y, ink, 1.5f, 1); }, [](int) { return false; });
        static constexpr int kSpeed[5] = {0x1c6, 0x1c7, 0x1ed, 0x1c8, 0x1c9}; const float dy = ja ? 14.0f : 10.0f;
        auto row = [&](float x, float y, const App::Wide& text) { a.retQuad(0x29, 0, x, y); a.retPrint(0, text, x + 224, y + dy, ink, 1, 0, 270); };
        row(24, 410, a.retFormat(0x1c4, r.pointIndex + 1)); row(24, 480, a.retFormat(0x1c5, 0, a.retText(kSpeed[r.speedIndex])));
        row(496, 104, a.retFormat(0x1ca, r.timeIndex + 1, a.retText(r.timeIndex == 0 ? 0x1cb : 0x1cc))); row(496, 182, a.retFormat(0x1cd, 0, a.retText(r.highMice ? 0x1cf : 0x1ce)));
        if (a.uiLog) a.uiLog->push_back("quad 0xa1 0 546 278 908 698 255 255 255 255 0.0 0.41 0.41"); else a.drawBattlePreview(settings.stage, frame.team != 0, {546, 278, 372, 286});
        if (settings.stage == 24) a.retQuad(0x28, 1, 615, 353);
        App::RetStyle small; small.scale = (float)kSplitW / 118.0f;
        for (int i = 0; i < 2; ++i) {
            const float x = (float)kSplitX[i], y = (float)kSplitY; a.retQuad(0x32, i, x, y, small); if (i != (int)r.split) continue;
            const SDL_Color red{192, 35, 35, 255}; a.retFill(x - 9, y - 9, kSplitW + 18, 3, red); a.retFill(x - 9, y + kSplitH + 6, kSplitW + 18, 3, red); a.retFill(x - 9, y - 6, 3, kSplitH + 12, red); a.retFill(x + kSplitW + 6, y - 6, 3, kSplitH + 12, red);
        }
    }
    void phoneDraw(App& a) {
        a.retBegin(); a.retTiles(0x24, 9, 0, 0); a.retQuad(0x2b, frame.team ? 1 : 0, 24, 8);
        if (frame.pane == 0) phonePlayersPane(a); else phoneSettingsPane(a);
        a.retQuad(0x19, 0, 0, 556); a.retQuad(0x19, 1, 876, 556);
        if (frame.state == 0x24 || frame.state == 0x26) a.retFade(frame.fade);
        else if (frame.state == 0x27) { a.retFill(0, 0, App::kPhW, App::kPhH, {0, 0, 0, 192}); a.retPrint(0, a.retText(0x1c3), 480, 288, {255, 255, 255, 255}, 1, 0); }
    }

    static bool available(App& app) {
        if (app.retReady() && app.loadBattlePreview()) return true;
        for (int image : {12, 17, 28, 31, 33, 34, 35, 36, 38, 39})
            if (!app.imgSheet(image)) return false;
        return app.hdFont.tex && app.loadBattlePreview();
    }

    void event(App& app, const SDL_Event& event) override {
        if (frame.state != 0x25) return;
        if (app.retReady()) { phoneEvent(app, event); return; }
        if (const MenuPress press(event); press.ok || press.cancel || press.dx || press.dy) {
            if (press.cancel) onBackButton(app);
            else if (frame.pane == 1 && press.ok) tap(app, 995, 739);   // the forward arrow: starts the match
            else if (frame.pane == 1) {
                const int to = settings.stage + press.dx + 5 * press.dy;
                if (to < 0 || to >= 25) return;
                SettingsPaneItems::PaneRect items[37]; SettingsPaneItems::layoutPad(items, false);
                tap(app, items[to].x + items[to].w / 2.0f, items[to].y + items[to].h / 2.0f);
            } else if (players.controls.d58 == -1) {
                if (press.ok) tap(app, 995, 739);   // to the stage and rules
                else if (press.dx) tap(app, 512, 78);   // the 4P / Team tab
            }
            return;
        }
        if (event.type != SDL_MOUSEBUTTONDOWN || event.button.button != SDL_BUTTON_LEFT) return;
        SDL_RenderSetLogicalSize(app.ren, GW, GH);
        float x, y;
        ccrWindowToLogical(app.ren, event.button.x, event.button.y, &x, &y);
        tap(app, x, y);
    }
    void tap(App& app, float x, float y) {
        if (x < 0 || x > GW || y < 0 || y > GH) return;
        if (frame.pane == 0) {
            // The original buttons open the phone's wireless session (d18, never set here); here they lead to the online screens.
            const SDL_Point at{static_cast<int>(x), static_cast<int>(y)};
            if (SDL_PointInRect(&at, &kHostRect)) { goOnline(app, true); return; }
            if (SDL_PointInRect(&at, &kJoinRect)) { goOnline(app, false); return; }
            if (players.controls.d58 == -1) {
                for (int p = 0; p < 4; ++p) {   // port row: the GBA handicap (0x08003466), humans only; tap cycles 0-5
                    const int hx = kHcapX + 151 * p;
                    if (x >= hx && x < hx + kHcapW && y >= kHcapY && y < kHcapY + kHcapH) { int& h = app.settings.handicap[p]; h = (h + 1) % 6; app.saveSettings(); app.playSfx(1); return; }
                }
            }
            players.touch(static_cast<int>(x), static_cast<int>(y), 0);
            playersResult(app);
            return;
        }
        settingsResult(app, settings.touch(static_cast<int>(x), static_cast<int>(y), 0));
    }
    void playersResult(App& app) {
            const auto& input = players.controls;
            for (int sound : input.sfx) app.playSfx(sound);
            frame.team = input.a40;
            if (input.openSettings) frame.pane = 1;
            if (input.gameState38) {
                frame.state = 0x26;
                frame.fade = 0.0f;
            }
    }
    void settingsResult(App& app, const SettingsPaneItems::LocalPadInput::Result& result) {
        using Action = SettingsPaneItems::LocalPadInput::Action;
        if (result.action == Action::Launch) {
            frame.state = 0x27;
            stateTicks = 0;
        } else if (result.action == Action::Players) {
            frame.pane = 0;
            players.controls.d58 = -1;
        }
        if (result.sound >= 0) app.playSfx(result.sound);
    }

    void tick(App&) override {
        if (frame.state == 0x25 || destination) return;
        std::string ops;
        int request = playersFlowStep(frame.state, ++stateTicks, players.controls.a3c,
                                      frame.team, 0, settings.rules.split, 16384.0f, frame.fade, ops);
        if (frame.state == 0x24 && frame.fade == 0.0f) frame.state = 0x25;
        if (request == 4) destination = "MENU";
        if (request == 0xf || request == 0x10 || request == 0x13 || request == 0x14) destination = "BATTLE_MATCH";
    }

    int music() override { return frame.state == 0x24 ? -1 : 5; }
    const char* next() override { return std::exchange(destination, nullptr); }

    bool onBackButton(App& app) override {
        if (frame.state != 0x25) return true;
        if (frame.pane == 1) { frame.pane = 0; players.controls.d58 = -1; app.playSfx(3); return true; }
        if (players.controls.d58 != -1) { players.controls.d58 = -1; app.playSfx(3); return true; }
        players.controls.a3c = 1; frame.state = 0x26; frame.fade = 0.0f; app.playSfx(3); return true;   // +0xa3c: the fade ends at the Menu, as after the back arrow (item 13)
    }

    // One handicap button: the purple Human frame, cut out of the player's own pane (image 35) along its outline, with the white plate (image 36 frame 2) on it.
    void drawHandicap(App& app, int q) {
        Sheet* panes = app.imgSheet(35); Sheet* labels = app.imgSheet(36);
        if (!panes || !labels || static_cast<int>(panes->sz.size()) <= q || labels->sz.size() < 3 || app.hdFont.box.size() <= 91) return;
        int paneX = 213; for (int i = 0; i < q; ++i) paneX += panes->sz[i].x + 5;
        static constexpr float outline[8][2] = {{224, 214}, {343, 214}, {346, 217}, {351, 250}, {348, 254}, {227, 254}, {225, 250}, {221, 218}};   // screen pixels of player 1's frame
        const float sag = q == 3 ? 1.0f : 0.0f;   // player 4's art sits one pixel lower
        const SDL_Rect& fr = panes->fr[q]; const SDL_Point& size = panes->sz[q];
        SDL_Vertex v[8];
        for (int i = 0; i < 8; ++i) {
            const float px = outline[i][0] + 151.0f * q, py = outline[i][1] + sag;
            v[i].position = {px, py + (kHcapY - 219)};
            v[i].color = {255, 255, 255, 255};
            v[i].tex_coord = {(fr.x + (px - paneX) * fr.w / size.x) / panes->w, (fr.y + (py - 178) * fr.h / size.y) / panes->h};
        }
        static constexpr int fan[18] = {0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5, 0, 5, 6, 0, 6, 7};
        SDL_RenderGeometry(app.ren, panes->tex, v, 8, fan, 18);
        const int x = kHcapX + 151 * q;
        app.imgQuad(*labels, 2, x, kHcapY, labels->sz[2].x, labels->sz[2].y);
        app.printString("Handicap " + std::to_string(app.settings.handicap[q]), x + kHcapW / 2, kHcapY + (kHcapH - app.hdFont.box[91].y * 0.55f) * 0.5f, 0, 0, 0, 255, 0.55f, 0, false);
    }

    void draw(App& app, float) override {
        if (app.retReady()) { phoneDraw(app); return; }
        SDL_RenderSetLogicalSize(app.ren, GW, GH);
        frame.draw(app, [&](int pane) {
            if (pane == 0) {
                const auto& p = players.controls;
                const int human[] = {1, !p.d3c, !p.d40, !p.d44};
                PlayersPane::drawPad(app, human, players.levels.data(), p.d58, -1, nullptr);
                for (int q = 0; q < 4; ++q)   // hidden under an open level list
                    if (q == 0 || p.d58 != q) drawHandicap(app, q);
            } else {
                SettingsPaneItems::drawPadStageGrid(app, settings.stage, nullptr);
                SettingsPaneItems::drawPadRules(app, settings.rules, [&](const SDL_Rect& rect) {
                    app.drawBattlePreview(settings.stage, frame.team != 0, rect);
                }, nullptr);
            }
        });
    }
};

struct SettingsLevelList {
    struct Row { std::string text; float x, y, scale; };
    static void rows(float scroll, std::vector<Row>& out) {
        out.clear(); for (int k = 0; k < 24; k++) out.push_back({"Level " + std::to_string(k + 1), 61.0f, 115.0f + 24.0f * k + scroll, 0.75f});
        out.push_back({"Random", 61.0f, 691.0f + scroll, 0.75f});
    }
};

// ---------------------------------------------------------------- settings pane: list panels (HD 1.0 renderSettingsPane; sub-rects of image 28 in its 1024 x 1024 texture, drawn 1:1; measured with the oracle probe, see docs/roadmap.md)
struct SettingsListScroll {   // handleSettingsPaneInput (0x32d24): drag moves the offset by the pointer's change and clamps it to [-(rows-1) * row, 0]; release snaps to a whole row (index = trunc with the threshold) and stores it; checked with tools/scroll_diff.py
    float offset = 0, row = 40, threshold = 0.5f; int rows = 10, selected = 0, lastY = -1; bool dragging = false;
    void press(int y) { dragging = false; lastY = -1; (void)y; }   // (the hit test of the items is separate)
    void move(int y) { if (lastY == -1 && !dragging) { lastY = y; dragging = true; } float dy = (float)(y - lastY); offset += dy; float lo = -((float)rows - 1.0f) * row; if (offset < lo) offset = lo; else if (offset > 0.0f) offset = 0.0f; lastY = y; }
    void release() {
        if (!dragging) return; dragging = false;
        int off = (int)offset, r = (int)row; int q = off / r, rem = off % r; if (rem < 0) rem = -rem; int idx = q < 0 ? -q : q;
        selected = ((float)rem < threshold) ? idx : idx + 1; offset = (float)(-selected * r);
    }
};

struct SettingsListFill {   // renderSettingsPane's _BHLib_RenderFilledRect(19, 63, 211, 128, 255, 255, 255, 255): an opaque white box behind the level list (checked in tools/fill_diff.py)
    static constexpr int x = 19, y = 63, w = 211, h = 128;
    static constexpr int r = 255, g = 255, bl = 255, a = 255;
};
struct SettingsListPanels {
    struct Draw { int sx, sy, sw, sh, x, y, w, h; };
    static void draws(Draw out[4]) {
        // source rects in the 1024 x 1024 texture of image 28 (uv x 1024), drawn 1:1 at the destination
        out[0] = {1, 1, 300, 186, 12, 57, 300, 186};      // A
        out[1] = {303, 1, 268, 201, 267, 137, 268, 201};  // B
        out[2] = {573, 1, 40, 108, 237, 135, 40, 108};    // C
        out[3] = {1, 1, 301, 39, 12, 205, 301, 39};       // D
    }
};

// ---------------------------------------------------------------- Help & Options, main list (HD 1.0 HelpOptionsScreen: initMainMenuItems 0x23c1c, render 0x24bdc / renderGenericMenuItems 0x229a8, handleInput 0x246c8, process 0x245b4)
struct OptionsMode : Screen {
    int phase = 0x11, sel = 0, chosen = -1, mascot = 0, sub = 0; double fade = 500000.0, t = 0; bool leave = false, charEdit = false;   // sub: 0 main list, 2 language list (a28)
    static constexpr int N = 7; static constexpr int key[N] = {0x15c, 0x15d, 0x15e, 0x15f, 0x160, 0x161, 0x1d8};   // How to Play, Sounds, Language, iPod Music, Costumes, Credits, Game Center
    static constexpr int px[N] = {145, 225, 305, 385, 465, 545, 625}, py[N] = {173, 263, 353, 433, 523, 613, 630};   // table at 0xe786c (initLanguageMenuItems uses its first six rows)
    static bool ok(App& a) { return a.opBg.tex && a.opHdr.tex && a.mnBars.tex && a.mnMasc.tex && a.ssArrows.tex && a.hdFont1.tex; }
    // Some Options screen can open: this one or, while its iOS art is missing, the Dreamcast one. On Android with neither, the item opens setup, the only way to add the missing files on a home screen without icon menus.
    static bool any(App& a) { return ok(a) || (a.dcOptions.tex && a.dcOptions.fr.size() >= 3); }
    static bool setupInstead(App& a) {
#ifdef __ANDROID__
        if (!any(a)) { a.playSfx(2); App::openAndroidSetup(); return true; }
#endif
        (void)a; return false;
    }
    bool shown(int i, int dlcCount = 0) const { return sub == 4 ? i < 4 + dlcCount : sub == 2 ? i < 6 : i != 6; }   // slot 3 (iPod Music, iOS-only) carries this port's own settings page   // iPod Music is iOS-only and Game Center is absent (AppData[5] == 0): not shown
    int capture = -1;   // sub 3: -1 list, 0..3 waiting for the controller button of arrow dir 0..3
    std::array<int, 4> pendingArrowButtons{};
    int back(int dlcCount = 0) const { return sub == 4 ? 4 + dlcCount : sub == 2 ? 6 : sub == 1 ? 2 : 7; }
    // Costumes: Default, Chao, Pian, the add-on costumes and GBA character that are installed, then Character Edit. Up to six keep the original stair; more go in the settings page's two columns.
    int rows(int dlcCount) const { return sub == 4 ? 4 + dlcCount : N; }
    int barX(int i, int dlcCount) const { return sub == 4 && rows(dlcCount) > 6 ? (i < (rows(dlcCount) + 1) / 2 ? 120 : 567) : px[i]; }
    int barY(int i, int dlcCount) const { const int c = (rows(dlcCount) + 1) / 2; return sub == 4 && rows(dlcCount) > 6 ? 200 + 90 * (i < c ? i : i - c) : py[i]; }
    static int equippedCostume(App& a) { const auto skins = a.costumeSkins(); const auto it = std::find(skins.begin(), skins.end(), a.settings.dlcSkin); return it != skins.end() ? 3 + (int)(it - skins.begin()) : a.dcCharacterStyle(); }
    static constexpr int PR = App::PortRowCount, PSPLIT = App::PortLayout, PY0 = 173, PPITCH = 66;   // port settings rows (App::portSettingLabel order) on two pages, each in two columns: page 0 the game choices, page 1 the layout, controller, display and system
    int page = 0;
    static int pageOf(int i) { return i < PSPLIT ? 0 : 1; }
    static int pageFirst(int pg) { return pg == 0 ? 0 : PSPLIT; }
    static int pageEnd(int pg) { return pg == 0 ? PSPLIT : PR; }
    static int pageCol(int pg) { return (pageEnd(pg) - pageFirst(pg) + 1) / 2; }   // rows in the left column
    static int portX(int i) { const int pg = pageOf(i); return i - pageFirst(pg) < pageCol(pg) ? 120 : 567; }
    static int portY(int i) { const int pg = pageOf(i), k = i - pageFirst(pg), c = pageCol(pg); return PY0 + PPITCH * (k < c ? k : k - c); }
    void setPage(App& a, int pg) { if (pg == page || pg < 0 || pg > 1) return; const int k = sel - pageFirst(page), c = pageCol(page), row = k < c ? k : k - c; page = pg; sel = pageFirst(pg) + std::min(row, pageCol(pg) - 1); a.playSfx(0); }
    void portBack(App& a) { a.playSfx(2); if (page == 1) { page = 0; sel = 0; } else { sub = 0; sel = 3; } }
    static const char* dirName(int d) { static const char* n[4] = {"down", "left", "up", "right"}; return n[d]; }
    std::string portLabel(App& a, int i) {
        if (i == App::PortRemap && capture >= 0) { char b[96]; snprintf(b, sizeof b, "Press pad button for arrow %s", dirName(capture)); return b; }
        return a.portSettingLabel(i); }
    int portHit(float lx, float ly, App& a) { { const int bw = a.ssArrows.sz[0].x - 2, bh = a.ssArrows.sz[0].y - 2; if (page == 0 && GW - bw <= lx && lx <= GW && 768 - bh <= ly && ly <= 768) return 98; } for (int i = pageFirst(page); i < pageEnd(page); i++) { int w = a.mnBars.box[0].x, h = a.mnBars.box[0].y; if (portX(i) <= lx && lx <= portX(i) + w && portY(i) <= ly && ly <= portY(i) + h) return i; } int bw = (a.ssArrows.sz[0].x - 2), bh = (a.ssArrows.sz[0].y - 2); if (0 <= lx && lx <= bw && 768 - bh <= ly && ly <= 768) return 99; return -1; }
    // Two-column grid per page: Up/Down move within the column (wrapping), Left/Right jump to the same row of the other column, and past the edge to the other page; Enter/A changes the value.
    void portMove(App& a, int dCol, int dRow) {
        const int f = pageFirst(page), c = pageCol(page), n = pageEnd(page) - f; int col = sel - f < c ? 0 : 1, row = sel - f < c ? sel - f : sel - f - c;
        if (dCol > 0 && col == 1 && page == 0) { setPage(a, 1); return; }
        if (dCol < 0 && col == 0 && page == 1) { setPage(a, 0); sel = pageFirst(0) + pageCol(0) + std::min(row, pageEnd(0) - pageFirst(0) - pageCol(0) - 1); return; }
        if (dCol) col ^= 1; const int rows = col == 0 ? c : n - c; row = std::min(row, rows - 1); row = (row + dRow + rows) % rows; sel = f + col * c + row; a.playSfx(0); }
    void portAct(App& a, int i, int dir = 1) { if (i == App::PortCharEdit) { charEdit = a.enterCharacterEdit(-1); return; } if (i == App::PortRemap) { capture = 0; return; } a.portSettingChange(i, dir); }   // sound list: 0 music, 1 sfx, 2 back (the vibration row exists only when AppData[0x685] is set)
    int drag = -1; static constexpr int SX = 303, SY0 = 245, SPITCH = 45, SW = 234, DW = 232;   // SW: the hit and drag width (+0xa3c = the slider frame's box, 234); DW: the drawn width (its anchored size, 232)
    int sliderX(App& a) { int w = 0; for (int i = 0; i < 2; i++) if (const std::string* s = a.hdString(0x164 + i)) w = std::max(w, a.hdTextWidth(*s, 0, 1.0f)); return SX + w; }   // initSoundMenuItems: item x = 303 + the widest label
    int music() override { return phase == 0x11 ? -1 : 5; }
    int hitTest(App& a, float lx, float ly) { if (sub == 1) { int sx = sliderX(a); for (int i = 0; i < 2; i++) if (sx <= lx && lx <= sx + SW && SY0 + SPITCH * i <= ly && ly <= SY0 + SPITCH * i + 40) return i; int bw = (a.ssArrows.sz[0].x - 2), bh = (a.ssArrows.sz[0].y - 2); if (0 <= lx && lx <= bw && 768 - bh <= ly && ly <= 768) return 2; return -1; }
        const int dlc = sub == 4 ? (int)a.costumeSkins().size() : 0;
        for (int i = 0; i < rows(dlc); i++) if (shown(i, dlc)) { int w = a.mnBars.box[0].x, h = a.mnBars.box[0].y; if (barX(i, dlc) <= lx && lx <= barX(i, dlc) + w && barY(i, dlc) <= ly && ly <= barY(i, dlc) + h) return i; }
        int bw = (a.ssArrows.sz[0].x - 2), bh = (a.ssArrows.sz[0].y - 2); if (0 <= lx && lx <= bw && 768 - bh <= ly && ly <= 768) return back(dlc); return -1; }
    void setVol(App& a, int which, float lx) { int v = (int)((lx - (float)sliderX(a)) * (255.0f / (float)SW)); v = std::max(0, std::min(255, v)); if (which == 0) a.musicVol = v; else a.sfxVol = v; }
    void event(App& a, const SDL_Event& e) override {
        if (phase == 0x12 && sub == 3) {
            if (capture >= 0 && e.type == SDL_CONTROLLERBUTTONDOWN) {
                const int button = e.cbutton.button;
                if (button < SDL_CONTROLLER_BUTTON_DPAD_UP) {
                    pendingArrowButtons[capture++] = button;
                    a.playSfx(2);
                    if (capture == static_cast<int>(pendingArrowButtons.size())) {
                        std::copy(pendingArrowButtons.begin(), pendingArrowButtons.end(), a.padMap.arrow);
                        capture = -1;
                        a.savePadMap();
                        a.log.write(1, "controller arrow buttons remapped");
                    }
                }
                return;
            }
            if (capture >= 0 && e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) { capture = -1; return; }
            if (e.type == SDL_KEYDOWN) { SDL_Keycode k = e.key.keysym.sym; if (k == SDLK_ESCAPE) portBack(a); else if (capture < 0 && (k == SDLK_PAGEDOWN || k == SDLK_PAGEUP)) setPage(a, k == SDLK_PAGEDOWN ? 1 : 0); else if (capture < 0 && (k == SDLK_DOWN || k == SDLK_UP)) portMove(a, 0, k == SDLK_DOWN ? 1 : -1); else if (capture < 0 && (k == SDLK_LEFT || k == SDLK_RIGHT)) portMove(a, k == SDLK_RIGHT ? 1 : -1, 0); else if ((k == SDLK_RETURN || k == SDLK_SPACE) && capture < 0) { a.playSfx(2); portAct(a, sel); } return; }
            if (e.type == SDL_CONTROLLERBUTTONDOWN && capture < 0) { int b = e.cbutton.button; if (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN || b == SDL_CONTROLLER_BUTTON_DPAD_UP) portMove(a, 0, b == SDL_CONTROLLER_BUTTON_DPAD_DOWN ? 1 : -1); else if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT || b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) portMove(a, b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? 1 : -1, 0); else if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER || b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) setPage(a, b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER ? 1 : 0); else if (b == SDL_CONTROLLER_BUTTON_A) { a.playSfx(2); portAct(a, sel); } else if (b == SDL_CONTROLLER_BUTTON_B) portBack(a); return; }
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && capture < 0) { float lx, ly; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly); int h = portHit(lx, ly, a); if (h == 99) portBack(a); else if (h == 98) setPage(a, 1); else if (h >= 0) { if (sel != h && !ccrIsTouchMouse(e)) { sel = h; a.playSfx(0); } else { sel = h; a.playSfx(2); portAct(a, h); } } }
            return; }
        if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEMOTION) slider = -1;
        if (const MenuPress press(e); phase == 0x12 && (press.cancel || press.ok || press.dx || press.dy)) {   // keyboard and controller: like taps on the rows
            if (press.cancel) {
                if (sub != 0) { a.playSfx(3); sel = sub == 4 ? 4 : 0; sub = 0; drag = slider = -1; }
                else { a.playSfx(3); chosen = 7; fade = 0; phase = 0x13; }
            } else if (sub == 1) {   // the slider that Left and Right move shows its percentage
                if (press.dy || slider < 0) slider = press.dy > 0 && slider >= 0 ? 1 : 0;
                else if (press.dx) { int& v = slider == 0 ? a.musicVol : a.sfxVol; v = std::clamp(v + 13 * press.dx, 0, 255); a.saveOptions(); }
                if (press.dy || slider == 1) a.playSfx(slider == 1 && press.dx ? 1 : 0);
            } else if (press.dy) {
                const int dlc = sub == 4 ? (int)a.costumeSkins().size() : 0; int to = sel;
                const int count = rows(dlc);
                for (int i = 0; i < count; ++i) { to = (to + press.dy + count) % count; if (shown(to, dlc) && to != back(dlc)) break; }
                if (to != sel) { sel = to; a.playSfx(0); }
            } else if (press.dx && sub == 4 && rows((int)a.costumeSkins().size()) > 6) {
                const int count = rows((int)a.costumeSkins().size()), c = (count + 1) / 2; sel = sel < c ? std::min(sel + c, count - 1) : sel - c; a.playSfx(0);
            } else if (press.ok) choose(a, sel, true);
            return;
        }
        if (phase == 0x12 && sub == 1 && (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONUP) && drag >= 0) {   // handleInput param_3 == 1 (move) and 2 (release)
            float lx, ly; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x, e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y, &lx, &ly);
            if (e.type == SDL_MOUSEMOTION) setVol(a, drag, lx); else { if (drag == 1 && hitTest(a, lx, ly) == 1) a.playSfx(1); a.saveOptions(); drag = -1; } return; }
        if (phase != 0x12 || e.type != SDL_MOUSEBUTTONDOWN || e.button.button != SDL_BUTTON_LEFT) return;
        if (sub == 1) {   // handleInput, state 1 (sounds)
            float lx, ly; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly); int hit = hitTest(a, lx, ly);
            if (hit < 0 && lx >= 260 && lx <= 760) {
                if (ly >= SY0 - 16 && ly <= SY0 + 52) hit = 0;
                else if (ly >= SY0 + SPITCH - 16 && ly <= SY0 + SPITCH + 52) hit = 1;
            }
            if (hit == 0 || hit == 1) { drag = hit; setVol(a, hit, lx); a.saveOptions(); } else if (hit == 2 || (lx <= 120 && ly >= 680)) { a.playSfx(2); sub = 0; sel = 0; } return; }
        float lx, ly; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly); int hit = hitTest(a, lx, ly); if (hit < 0) return;
        choose(a, hit, ccrIsTouchMouse(e)); }
    int slider = -1;   // Sounds: the slider that the keyboard or a controller moves
    void choose(App& a, int hit, bool direct) {
        const int dlc = sub == 4 ? (int)a.costumeSkins().size() : 0;
        int before = sel; if (hit != back(dlc)) sel = hit;
        if (before != hit && hit != back(dlc) && !direct) { a.playSfx(0); return; }
        if (sub == 2) {   // HelpOptionsScreen::handleLanguageMenuItemSelection 0x2437c: items 0..5 -> AppData::setLocale + reload the language textures, 6 = back to the main list
            a.playSfx(2); if (hit == back(dlc)) { sub = 0; sel = 0; return; }
            if (a.langAvailable(hit)) a.setLanguage(hit); else a.playSfx(0x13);   // selected locale files missing (including Japanese with the HD 1.0 assets)
            return; }
        if (sub == 4) {
            a.playSfx(2); if (hit == back(dlc)) { sub = 0; sel = 4; return; }
            if (hit == 3 + dlc) { charEdit = a.enterCharacterEdit(-1); return; }
            if (hit < 3) {
                if (a.dcCostumeUnlocked(hit)) { a.settings.characterStyle = hit; a.settings.dlcSkin.clear(); a.saveSettings(); } else a.playSfx(0x13);
            } else {
                const auto skins = a.costumeSkins();
                if (hit - 3 < (int)skins.size()) { a.settings.characterStyle = 0; a.settings.dlcSkin = skins[hit - 3]; a.saveSettings(); } else a.playSfx(0x13);
            }
            return; }
        if (hit == back(dlc)) { a.playSfx(2); chosen = 7; fade = 0; phase = 0x13; return; }
        if (hit == 0 && HelpMode::ok(a)) { a.playSfx(2); chosen = 0; fade = 0; phase = 0x13; return; }   // How to Play
        if (hit == 5 && CreditsMode::ok(a)) { a.playSfx(2); chosen = 5; fade = 0; phase = 0x13; return; }   // Credits
        if (hit == 1) { a.playSfx(2); sub = 1; drag = slider = -1; return; }   // Sounds
        if (hit == 2) { a.playSfx(2); sub = 2; sel = a.lang; return; }   // Language
        if (hit == 3) { a.playSfx(2); sub = 3; sel = 0; capture = -1; return; }   // this port's settings
        if (hit == 4) { a.playSfx(2); sub = 4; sel = equippedCostume(a); return; }   // Costumes
        a.playSfx(0x13); }   // How to Play and Credits land here if their required assets are unavailable.
    // renderSoundMenuItems 0x22dcc (checked against the original with tools/oracle/hd_options_probe.py, tools/options_diff.py); log != nullptr records the calls instead of drawing
    void drawSounds(App& a, int music, int sfx, int dragState, std::vector<std::string>* log) {
        auto rt = [&](Sheet& sh, int fr, float x, float y, int w, int h, int srcw) { if (log) { char t[120]; snprintf(t, sizeof t, "RT %.1f %.1f %d %d %.1f", x, y, w, h, fr == 1 && &sh == &a.opSld ? 0.5f : 0.0f); log->push_back(t); return; }
            SDL_Rect s = sh.fr[fr]; s.x += 1; s.y += 1; s.w = srcw >= 0 ? srcw : w; s.h = h; SDL_Rect d{(int)x, (int)y, w, h}; SDL_RenderCopy(a.ren, sh.tex, &s, &d); };   // source: the pixel rect inset one texel (BHLib_SetTextureAnchor)
        const int sx = sliderX(a); int vol[2] = {music, sfx};
        for (int i = 0; i < 2; i++) rt(a.opSnd, 0, 283, (float)(SY0 + SPITCH * i), 458, 36, -1);   // anchored size (460 x 38 - 2)
        for (int i = 0; i < 2; i++) if (const std::string* s = a.hdString(0x164 + i)) { float y = (float)(SY0 + SPITCH * i) + ((float)40 - (float)a.hdFont.box[91].y) * 0.5f;
            if (log) { char t[200]; snprintf(t, sizeof t, "PS %s %.1f %.1f %.1f %d", s->c_str(), (float)sx, y, 1.0f, 2); log->push_back(t); } else a.printString(*s, (float)sx, y, 255, 255, 255, 255, 1.0f, 2, false); }
        for (int i = 0; i < 2; i++) { float y = (float)(SY0 + SPITCH * i + 7); int fw = (int)((float)vol[i] / 255.0f * (float)DW); rt(a.opSld, 0, (float)sx, y, DW, 21, -1); rt(a.opSld, 1, (float)sx, y, fw, 21, fw);
            if (dragState == i) { char tx[16]; snprintf(tx, sizeof tx, "%d%%", (int)((float)vol[i] / 255.0f * 100.0f)); int tw = a.hdTextWidth(tx, 0, 0.5f); float kx = (float)(sx + fw); float rx = kx - (float)tw * 0.5f;
                if (log) { char t[200]; snprintf(t, sizeof t, "FR %.1f %.1f %.1f %d", rx, y - 16, (float)tw + 2, 16); log->push_back(t); snprintf(t, sizeof t, "PS %s %.1f %.1f %.1f %d", tx, kx + 1, y - 16, 0.5f, 0); log->push_back(t); }
                else { SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 192); SDL_Rect r{(int)rx, (int)(y - 16), tw + 2, 16}; SDL_RenderFillRect(a.ren, &r); a.printString(tx, kx + 1, y - 16, 255, 255, 255, 255, 0.5f, 0, false); } } }
        rt(a.ssArrows, 0, 0, (float)(768 - (a.ssArrows.sz[0].y - 2)), (a.ssArrows.sz[0].x - 2), (a.ssArrows.sz[0].y - 2), -1); }
    void tick(App& a) override {
        if (const char* os = getenv("CCR_OPTIONS_SUB")) if (sub == 0 && chosen < 0 && phase == 0x12) { int pg = 0, row = 0; sscanf(os, "%d,%d", &pg, &row); sub = pg; sel = row; page = pg == 3 ? pageOf(row) : 0; }   // headless captures: open a sub page (3 = this port's settings) with a row selected
        if (phase == 0x11) { fade -= 16384.0; if (fade <= 0) { fade = 0; phase = 0x12; } }
        else if (phase == 0x12) { t += 16384.0; if (t >= 166666.671875) { t -= 166666.671875; mascot = (mascot + 1) % 12; } }
        else if (phase == 0x13) { fade += 16384.0; if (fade >= 500000.0) { fade = 500000.0; leave = true; } } }
    const char* next() override { if (std::exchange(charEdit, false)) return "GBA_CHAR_EDIT"; if (!leave) return nullptr; leave = false; return chosen == 5 ? "CREDITS" : chosen == 0 ? "HELP" : "MENU"; }
    static void background(App& a) {
        static const int tm[48] = {0,1,2,3,3,3,4,5,6,7,8,3,9,10,11,12,13,14,15,16,17,18,19,3,3,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,3,35,36,37,38,39,3,3};   // tilemap resource 0x125 (HD ccrpad rec 879)
        for (int r = 0; r < 6; r++) for (int c = 0; c < 8; c++) a.rtex(a.opBg, tm[r * 8 + c], (float)(c * 128), (float)(r * 128), 128, 128);
    }
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, GW, GH); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        background(a);
        a.rtex(a.opHdr, 0, 208, 50, a.opHdr.fr[0].w, a.opHdr.fr[0].h);
        if (sub == 3) {
            float sc = 0.6667f;   // one size for every label: the largest at which all of them fit inside their bars
            auto fits = [&](int i) { const float room = (float)a.mnBars.box[0].x - 50.0f, wide = (float)a.hdTextWidth(portLabel(a, i), 0, 0.6667f, 1); return wide > room ? 0.6667f * room / wide : 0.6667f; };
            for (int i = 0; i < PR; i++) if (i != App::PortLayout) sc = std::min(sc, fits(i));   // the longest label, "Mobile Layout: Auto (Tablet)", takes a size of its own
            for (int i = pageFirst(page); i < pageEnd(page); i++) { int w = a.mnBars.box[0].x, h = a.mnBars.box[0].y; a.rtex(a.mnBars, i == sel ? 1 : 0, (float)portX(i), (float)portY(i), w, h);
                const std::string label = portLabel(a, i);
                const float size = i == App::PortLayout ? std::min(sc, fits(i)) : sc, lh = (float)a.hdFont1.box[91].y * size; a.printString(label, (float)(portX(i) + w / 2), (float)portY(i) + ((float)h - lh) * 0.5f, 255, 255, 255, 255, size, 0, false, 1);
                if (i == sel) { const SDL_Rect& m = a.mnMasc.fr[mascot]; a.rtex(a.mnMasc, mascot, (float)(portX(i) + 36 - m.w), (float)(portY(i) + (h - m.h) / 2), m.w, m.h); } }
            const int bw = a.ssArrows.sz[0].x - 2, bh = a.ssArrows.sz[0].y - 2;
            a.rtex(a.ssArrows, 0, 0, (float)(768 - bh), bw, bh);
            if (page == 0) a.rtex(a.ssArrows, 1, (float)(GW - bw), (float)(768 - bh), bw, bh);   // to the second page (the sheet's right arrow)
            {   // what the selected row changes, in up to two centred lines between the arrows
                const float hs = 0.5f, room = (float)(GW - 2 * bw - 40), lh = (float)a.hdFont1.box[91].y * hs;
                std::vector<std::string> lines; std::string line, word; const std::string help = sel == App::PortRemap && capture >= 0 ? "Press the controller button for each arrow in turn." : a.portSettingHelp(sel);
                auto flush = [&]() { if (!word.empty()) { const std::string t = line.empty() ? word : line + " " + word; if (!line.empty() && a.hdTextWidth(t, 0, hs, 1) > room) { lines.push_back(line); line = word; } else line = t; word.clear(); } };
                for (char ch : help) { if (ch == ' ') flush(); else word += ch; } flush(); if (!line.empty()) lines.push_back(line);
                const float y0 = page == 0 ? 648.0f : 526.0f;
                for (size_t k = 0; k < lines.size(); ++k) a.printString(lines[k], (float)(GW / 2), y0 + (lh + 6.0f) * (float)k, 40, 24, 110, 255, hs, 0, false, 1);
                char pg[16]; snprintf(pg, sizeof pg, "%d / 2", page + 1); a.printString(pg, (float)(GW / 2), 130.0f, 40, 24, 110, 255, hs, 0, false, 1);
            }
            return; }
        if (sub == 1) { drawSounds(a, a.musicVol, a.sfxVol, drag >= 0 ? drag : slider, nullptr); if (phase != 0x12) { SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, (Uint8)(int)(fade / 500000.0 * 255.0)); SDL_Rect all{0, 0, GW, GH}; SDL_RenderFillRect(a.ren, &all); } return; }
        const auto dlcSkins = sub == 4 ? a.costumeSkins() : std::vector<std::string>{};
        const int dlc = (int)dlcSkins.size();
        for (int i = 0; i < rows(dlc); i++) { if (!shown(i, dlc)) continue; const int bx = barX(i, dlc), by = barY(i, dlc); int w = a.mnBars.box[0].x, h = a.mnBars.box[0].y; a.rtex(a.mnBars, i == sel ? 1 : 0, (float)bx, (float)by, w, h);
            if (sub == 4) { static const char* nm[3] = {"Default", "Chao", "Pian"}; const std::string lbl = i < 3 ? (i == 0 || a.dcCostumeUnlocked(i) ? nm[i] : std::string(nm[i]) + " (Locked)") : i == 3 + dlc ? a.characterEditLabel() : a.costumeSkinName(dlcSkins[i - 3]); float full = 0; for (const char c : lbl) full += (float)a.hdFontW1[(uint8_t)c]; const float sc = std::min(0.6667f, (float)(w - 36) / std::max(1.0f, full)), lh = (float)a.hdFont1.box[91].y * sc; a.printString(lbl, (float)(bx + w / 2), (float)by + ((float)h - lh) * 0.5f, 255, 255, 255, 255, sc, 0, false, 1); }
            else if (sub == 2 && i == 5 && a.langJa.tex) { const SDL_Rect& f = a.langJa.fr[0]; const SDL_Point& o = a.langJa.off[0]; a.rtex(a.langJa, 0, (float)(bx + w / 2 + o.x), (float)(by + h / 2 + o.y), f.w, f.h); }   // the Japanese label is an image
            else if (sub == 0 && i == 3) { const float sc = 0.6667f; const float lh = (float)a.hdFont1.box[91].y * sc; a.printString("Settings", (float)(bx + a.mnBars.box[0].x / 2), (float)by + ((float)a.mnBars.box[0].y - lh) * 0.5f, 255, 255, 255, 255, sc, 0, false, 1); }
            else if (const std::string* s = a.hdString(sub == 2 ? 0x1cd + i : key[i])) { const float sc = 0.6667f; const float lh = (float)a.hdFont1.box[91].y * sc; a.printString(*s, (float)(bx + a.mnBars.box[0].x / 2), (float)by + ((float)a.mnBars.box[0].y - lh) * 0.5f, 255, 255, 255, 255, sc, 0, false, 1); }
            if (i == sel) { const SDL_Rect& m = a.mnMasc.fr[mascot]; a.rtex(a.mnMasc, mascot, (float)(bx + 36 - m.w), (float)(by + (a.mnBars.box[0].y - m.h) / 2), m.w, m.h); } }
        a.rtex(a.ssArrows, 0, 0, (float)(768 - (a.ssArrows.sz[0].y - 2)), (a.ssArrows.sz[0].x - 2), (a.ssArrows.sz[0].y - 2));
        if (phase != 0x12) { SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, (Uint8)(int)(fade / 500000.0 * 255.0)); SDL_Rect all{0, 0, GW, GH}; SDL_RenderFillRect(a.ren, &all); }
    }
};

// ---------------------------------------------------------------- main menu, iPad layout (HD 1.0 MenuScreen: init 0xfcb0, handleInput 0xf584, process 0xf410, render 0xf640)
static bool hdChallengeSelectOk(App& a);   // HdChallengeSelectMode::ok, defined after it
struct HdMenuMode : Screen {
    int phase = 0xe, sel = 0, chosen = -1; double fade = 500000.0, t1 = 0, t2 = 0; int bubbleFrame = 0, mascot = 0, descKey = -1; bool leave = false;
    static constexpr int N = 6;   // the iPad menu's five, then Puzzle Edit (the Dreamcast's, in the next step of the same stair) when its art is installed
    static constexpr int CharEdit = N;   // ours too: the GBA game's Character Edit, last, while the GBA game's files are installed. With all seven rows the stair keeps its length and its steps are shorter
    static int count(App& a) { return N - 1 + (a.dcEditor.tex ? 1 : 0) + (a.gbaRomInstalled() ? 1 : 0); }
    static int item(App& a, int row) { return row < N - 1 || (row == N - 1 && a.dcEditor.tex) ? row : CharEdit; }
    static int barX(App& a, int row) { return count(a) > N ? px[0] + (px[N - 1] - px[0]) * row / N : px[row]; }
    static int barY(App& a, int row) { return count(a) > N ? 151 + 77 * row : py[row]; }
    static constexpr int lab[N] = {0x14d, 0x14e, 0x14f, 0x150, 0x151, -1}, desc[N] = {0x152, 0x153, 0x154, 0x155, 0x156, -1};   // label / description text keys (hdTextMap)
    static constexpr int px[N] = {184, 264, 344, 424, 504, 584}, py[N] = {173, 263, 353, 433, 523, 613};                                                       // table at 0xe6cb4
    static bool ok(App& a) { return a.mnBg.tex && a.mnBars.tex && a.mnMasc.tex && a.mnDeco.tex && a.hdBub9.tex && a.hdFont1.tex && a.hdFont.tex; }
    int music() override { return phase == 0xe ? -1 : 0; }
    static bool basicsAvailable(App& a) {
        static std::map<std::string, bool> known; auto [at, fresh] = known.try_emplace(a.root, false); if (fresh || !at->second) at->second = std::filesystem::exists(tutorialFile(a.root)); if (!at->second) return false;
        return (a.hdFrame73.tex && a.hdButton.tex && a.hdFont.tex && a.hdFont.box.size() >= 92 &&
                !a.hdFontW.empty() && a.hdString(0x1be)) || a.phTutorialReady();
    }
    static bool locked(App& a, int i) {
        // Android 0x51814 and HD 0xf584. Partial packs must have a playable route to unlock.
        return ((i >= 1 && i <= 3) || i == 5) && basicsAvailable(a) && !a.isTutorialCleared();
    }
    static SDL_Keycode menuKey(const SDL_Event& e) {
        if (e.type == SDL_KEYDOWN) return e.key.keysym.sym;
        if (e.type == SDL_CONTROLLERBUTTONDOWN) switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP: return SDLK_UP;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return SDLK_DOWN;
            case SDL_CONTROLLER_BUTTON_A:
            case SDL_CONTROLLER_BUTTON_START: return SDLK_RETURN;
            case SDL_CONTROLLER_BUTTON_B: return SDLK_ESCAPE;
        }
        return SDLK_UNKNOWN;
    }
    void event(App& a, const SDL_Event& e) override {
        if (phase != 0xf) return; int hit = -1;
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            float lx, ly; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
            for (int i = 0; i < count(a) && hit < 0; i++) { int w = a.mnBars.box[0].x, h = a.mnBars.box[0].y; if (barX(a, i) <= lx && lx <= barX(a, i) + w && barY(a, i) <= ly && ly <= barY(a, i) + h) hit = i; }   // inclusive rects, first match
            if (hit < 0) return; int before = sel; sel = hit;
            if (before == hit || ccrIsTouchMouse(e)) act(a, hit); else a.playSfx(0); }
        else if (SDL_Keycode k = menuKey(e)) { if (k == SDLK_DOWN) { sel = (sel + 1) % count(a); a.playSfx(0); } else if (k == SDLK_UP) { sel = (sel + count(a) - 1) % count(a); a.playSfx(0); } else if (k == SDLK_RETURN || k == SDLK_SPACE) act(a, sel); } }
    void act(App& a, int row) {
        const int i = item(a, row); if (locked(a, i)) { a.playSfx(3); return; }
        if ((i == 0 && !basicsAvailable(a)) || (i == 2 && !challengeBoardsAvailable(a.root)) || (i == 4 && !OptionsMode::any(a))) { if (i != 4 || !OptionsMode::setupInstead(a)) a.playSfx(0x13); return; }
        a.playSfx(2); chosen = i; fade = 0; phase = 0x10; }
    void tick(App& a) override {
        if (phase == 0xe) { fade -= 16384.0; if (fade <= 0) { fade = 0; phase = 0xf; } }
        else if (phase == 0xf) { t1 += 16384.0; if (t1 >= 500000.0) { t1 -= 500000.0; bubbleFrame = (bubbleFrame + 1) & 1; } t2 += 16384.0; if (t2 >= 166666.671875) { t2 -= 166666.671875; mascot = (mascot + 1) % 12; } }
        else if (phase == 0x10) { fade += 16384.0; if (fade >= 500000.0) { fade = 500000.0; leave = true; } } }
    const char* next() override { if (!leave) return nullptr; leave = false; static const char* to[N + 1] = {"BASICS", "STAGES", "CHALLENGE", "BATTLE", "OPTIONS", "DC_EDIT", "MENU_CHAR_EDIT"}; return chosen == 2 && gApp && hdChallengeSelectOk(*gApp) ? "CHALLENGE_SELECT" : to[chosen]; }   // MenuScreen::process: item 2 opens screen 0xb, ChallengeSelectScreen
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, GW, GH); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        static const int tm[48] = {0,1,2,3,0,0,0,4,5,6,7,8,9,10,11,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,28,28,29,30,31,32,33,34,35,34,34,36,37,38,39};   // tilemap resource 0x124 (HD ccrpad rec 878)
        for (int r = 0; r < 6; r++) for (int c = 0; c < 8; c++) a.rtex(a.mnBg, tm[r * 8 + c], (float)(c * 128), (float)(r * 128), 128, 128);
        const int chosenItem = item(a, sel); descKey = chosenItem < N ? desc[chosenItem] : -1;
        a.rtex(a.mnDeco, 0, 208, 50, a.mnDeco.fr[0].w, a.mnDeco.fr[0].h);
        if (chosenItem >= 5) a.drawBubble(792, 367, 350, chosenItem == 5 ? "Create your own puzzles!" : "Create your own characters!", 1, bubbleFrame, 255);
        else if (descKey >= 0) if (const std::string* d = a.hdString(descKey)) a.drawBubble(792, 367, 350, *d, 1, bubbleFrame, 255);
        if (const std::string* d = a.hdString(0x15b)) a.drawBubble(156, 714, 240, *d, 4, 0, 255);   // "Enjoy ChuChu Rocket!"
        for (int i = 0; i < count(a); i++) { int w = a.mnBars.box[0].x, h = a.mnBars.box[0].y; const int it = item(a, i), bx = barX(a, i), by = barY(a, i); int alpha = locked(a, it) ? 0x80 : 0xff;
            SDL_SetTextureAlphaMod(a.mnBars.tex, (Uint8)alpha); a.rtex(a.mnBars, i == sel ? 1 : 0, (float)bx, (float)by, w, h); SDL_SetTextureAlphaMod(a.mnBars.tex, 255);
            static const std::string editLabel = "Puzzle Edit", charLabel = "Character Edit"; if (const std::string* t = it == CharEdit ? &charLabel : it == 5 ? &editLabel : a.hdString(lab[it])) { const float sc = 0.6667f; const float lh = (float)a.hdFont1.box[91].y * sc; a.printString(*t, (float)(bx + a.mnBars.box[0].x / 2), (float)by + ((float)a.mnBars.box[0].y - lh) * 0.5f, 255, 255, 255, alpha, sc, 0, false, 1); }
            if (i == sel) { const SDL_Rect& m = a.mnMasc.fr[mascot]; a.rtex(a.mnMasc, mascot, (float)(bx + 36 - m.w), (float)(by + (a.mnBars.box[0].y - m.h) / 2), m.w, m.h); } }
        if (phase == 0xe || phase == 0x10) { SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, (Uint8)(int)(fade / 500000.0 * 255.0)); SDL_Rect all{0, 0, GW, GH}; SDL_RenderFillRect(a.ren, &all); }
    }
};
// ---- the phone layout's Menu (iOS 1.1.2 MenuScreen, device class 7: process 0xc9d0, handleInput 0xcb58, render 0xccc8). Puzzle Edit has no phone original: with it the six bars stand where the phone's six Options bars do.
struct RetMenuMode : Screen {
    static constexpr int N = 6; int phase = 0xe, sel = 0, wait = 0, chosen = -1, tailFrame = 0, mascot = 0; bool lit = false, leave = false, back = false; double fade = 500000.0, t1 = 0, t2 = 0;
    static int count(App& a) { return HdMenuMode::count(a); }
    static App::Wide ownLabel(App& a, int it) {   // the two rows of ours; in Japanese with the letters of the phone's Japanese font (glyph + 32), as the disc writes "Puzzle Edit"
        if (a.lang != 5) return App::wide(it == 5 ? "Puzzle Edit" : "Character Edit");
        return it == 5 ? App::Wide{130, 131, 129, 193, 169, 170, 192, 126} : App::Wide{289, 135, 290, 165, 163, 125, 193, 169, 170, 192, 126};
    }
    static int item(App& a, int row) { return HdMenuMode::item(a, row); }
    static int barX(App& a, int i) { return count(a) > N ? RetStair::x(0) + 400 * i / N : RetStair::x(i); }
    static int barY(App& a, int i) { return count(a) > N ? 76 + 79 * i : count(a) == N ? RetStair::y(i) : 100 + 100 * i; }
    int music() override { return phase == 0xe ? -1 : 0; }
    void act(App& a, int i) {
        if (HdMenuMode::locked(a, item(a, i))) { a.playSfx(3); return; }
        chosen = item(a, i); fade = 0; phase = 0x10;
    }
    void tap(App& a, int i) {
        if (lit && sel == i) { a.playSfx(2); act(a, i); return; }
        if (HdMenuMode::locked(a, item(a, i)) || (i == 0 && !HdMenuMode::basicsAvailable(a)) || (i == 2 && !challengeBoardsAvailable(a.root))) { lit = false; a.playSfx(0x13); return; }
        sel = i; lit = true; wait = 15; a.playSfx(2);
    }
    void event(App& a, const SDL_Event& e) override {
        if (phase != 0xf || wait) return;
        if (const MenuPress press(e); press.dy || press.ok || press.cancel) {
            if (press.cancel) { back = true; return; }
            if (!std::exchange(lit, true)) { a.playSfx(0); return; }
            if (press.dy) { sel = (sel + press.dy + count(a)) % count(a); a.playSfx(0); return; }
            if ((sel == 0 && !HdMenuMode::basicsAvailable(a)) || (sel == 2 && !challengeBoardsAvailable(a.root))) { a.playSfx(0x13); return; }
            if (!HdMenuMode::locked(a, item(a, sel))) a.playSfx(2);
            act(a, sel); return;
        }
        int px, py; if (e.type != SDL_MOUSEBUTTONDOWN || !a.retPoint(e, px, py)) return;
        for (int i = 0; i < count(a); ++i) if (px >= barX(a, i) && px <= barX(a, i) + 335 && py >= barY(a, i) && py <= barY(a, i) + 60) { tap(a, i); return; }
    }
    void tick(App& a) override {
        t2 += 16384.0; if (t2 >= 166666.671875) { t2 -= 166666.671875; mascot = (mascot + 1) % 12; }
        if (phase == 0xe) { fade -= 16384.0; if (fade <= 0) { fade = 0; phase = 0xf; } }
        else if (phase == 0xf) { if (wait && --wait == 0) act(a, sel); t1 += 16384.0; if (t1 >= 500000.0) { t1 -= 500000.0; tailFrame ^= 1; } }
        else { fade += 16384.0; if (fade >= 500000.0) { fade = 500000.0; leave = true; } }
    }
    const char* next() override {
        if (std::exchange(back, false)) return "TITLE";
        if (!std::exchange(leave, false)) return nullptr;
        static const char* const to[N + 1] = {"BASICS", "STAGES", "CHALLENGE", "BATTLE", "OPTIONS", "DC_EDIT", "MENU_CHAR_EDIT"}; return chosen == 2 && gApp && hdChallengeSelectOk(*gApp) ? "CHALLENGE_SELECT" : to[chosen];
    }
    void draw(App& a, float) override {
        a.retBegin(); a.retTiles(0x10, 7, 0, -80); a.retQuad(0x16, 0, 22, 6);
        a.retBubble(720, 292, 416, a.retText(a.isTutorialCleared() ? 0x19c : 0x199), 1, tailFrame); a.retBubble(148, 608, 280, a.retText(a.lang == 5 ? 0x194 : 0x19c), 6, 0);
        for (int i = 0; i < count(a); ++i) { const int it = item(a, i); a.retBar(barX(a, i), barY(a, i), it >= 5 ? ownLabel(a, it) : a.retText(0x18e + it), lit && i == sel, mascot, HdMenuMode::locked(a, it) ? 0x80 : 0xff, it >= 5 && a.lang != 5); }
        if (phase != 0xf) a.retFade(fade);
    }
};
// ---- the phone layout's Options (iOS 1.1.2 HelpOptionsScreen, device class 7: handleInput 0x24bf0, render 0x2541c, renderSoundMenuItems 0x22cb8, renderCostumeMenuItems 0x21b1c).
// Ours: the bar of the iPod Music page opens Re-Nyastered's own settings, and add-on costumes and Character Edit follow the original three costumes. Both use the Costumes page's list, plate and box.
struct RetOptionsMode : Screen {
    enum Page { Main, Sounds, Language, Settings, Costumes };
    int phase = 0x11, sub = Main, sel = 0, chosen = 7, mascot = 0, drag = -1, slider = -1, capture = -1; double fade = 500000.0, t = 0, anim = 0; bool leave = false, charEdit = false; int pose = 0; RetStair stair; App::RetList list; std::array<int, 4> arrows{};
    static constexpr float kPitch = 48; std::vector<std::string> skins;
    int music() override { return phase == 0x11 ? -1 : 5; }
    float pitch(App& a) const { return sub == Costumes && a.lang == 5 ? 50.5f : kPitch; }
    int listRows() const { return sub == Settings ? (int)App::PortRowCount : 4 + (int)skins.size(); }
    static int style(int row) { static constexpr int of[3] = {0, 2, 1}; return of[row]; }   // the phone lists Normal, Pian, Chao; settings count Default, Chao, Pian
    bool costumeOpen(App& a, int row) const { return row > 2 || a.dcCostumeUnlocked(style(row)); }
    int equipped(App& a) const { const auto it = std::find(skins.begin(), skins.end(), a.settings.dlcSkin); return it != skins.end() ? 3 + (int)(it - skins.begin()) : style(a.dcCharacterStyle()); }
    void open(App& a, int page) {
        sub = page; drag = slider = capture = -1; pose = 0; anim = 0; list = {};
        if (page == Language) { sel = a.lang; stair.lit = true; }
        else if (page == Costumes) { skins = a.costumeSkins(); sel = equipped(a); }
        else sel = 0;
        if (page == Costumes || page == Settings) list.show(sel, pitch(a));
    }
    void toMain(App& a) { const int from = sub; a.playSfx(3); sub = Main; sel = from; stair.lit = false; drag = slider = capture = -1; }
    void go(int where) { chosen = where; fade = 0; phase = 0x13; }
    void act(App& a, int row) {   // handleMainMenuItemSelection 0x24828, handleLanguageMenuItemSelection 0x246c8
        if (sub == Language) { if (a.langAvailable(row)) a.setLanguage(row); else a.playSfx(0x13); return; }
        if (row == 0 || row == 5) go(row); else open(a, row);
    }
    void wear(App& a, int row) {   // a costume goes on as soon as it is the middle row
        if (row < 3) { a.settings.characterStyle = style(row); a.settings.dlcSkin.clear(); }
        else if (row < 3 + (int)skins.size()) { a.settings.characterStyle = 0; a.settings.dlcSkin = skins[(size_t)row - 3]; }
        else return;
        a.saveSettings();
    }
    void select(App& a, int row, int sound) {
        const int before = sel; row = std::clamp(row, 0, listRows() - 1);
        if (sub == Costumes && !costumeOpen(a, row)) { const int step = row > before && sound == 0 ? 1 : -1; while (row >= 0 && row < listRows() && !costumeOpen(a, row)) row += step; row = std::clamp(row, 0, listRows() - 1); if (sound) sound = 0x13; }
        else if (row == before) sound = -1;
        sel = row; list.show(sel, pitch(a)); if (sound >= 0) a.playSfx(sound);
        if (sel != before) { capture = -1; if (sub == Costumes) wear(a, sel); }
    }
    void change(App& a, int dir) {   // the plate, the box and the right arrow: change the selected setting, or open its page
        if (sub == Costumes) { if (sel == listRows() - 1) charEdit = a.enterCharacterEdit(2); return; }
        if (sel == App::PortCharEdit) charEdit = a.enterCharacterEdit(2);
        else if (sel == App::PortRemap) { a.playSfx(2); capture = capture < 0 ? 0 : -1; }
        else { a.playSfx(1); a.portSettingChange(sel, dir); }
    }
    int soundX(App& a) const { int w = 0; for (int k = 0; k < 3; ++k) w = std::max(w, a.retTextWidth(a.retText(0x1a5 + k), 0, 2 * a.retTextScale(0), 0)); return 60 + w; }
    void setVolume(App& a, int which, int px) { (which ? a.sfxVol : a.musicVol) = std::clamp((int)((float)(px - soundX(a)) * (255.0f / 466.0f)), 0, 255); }
    void setVibration(App& a) { a.playSfx(1); a.portSettingChange(App::PortVibration, 1); }
    void event(App& a, const SDL_Event& e) override {
        if (phase != 0x12) return;
        if (capture >= 0) {
            if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                if (e.cbutton.button >= SDL_CONTROLLER_BUTTON_DPAD_UP) return;
                arrows[(size_t)capture++] = e.cbutton.button; a.playSfx(2);
                if (capture == 4) { std::copy(arrows.begin(), arrows.end(), a.padMap.arrow); capture = -1; a.savePadMap(); a.log.write(1, "controller arrow buttons remapped"); }
                return;
            }
            if (e.type == SDL_KEYDOWN) { if (e.key.keysym.sym == SDLK_ESCAPE) { capture = -1; a.playSfx(3); } return; }
        }
        const MenuPress press(e); const bool listed = sub == Settings || sub == Costumes;
        if (press.cancel) { if (stair.wait) return; if (sub != Main) toMain(a); else { a.playSfx(3); go(7); } return; }
        if (press.ok || press.dx || press.dy || press.page) {
            if (listed) { if (press.dy) select(a, sel + press.dy, 0); else if (press.page) select(a, sel + 5 * press.page, 0); else if (press.ok || sub == Settings) change(a, press.dx ? press.dx : 1); }
            else if (sub == Sounds) {
                if (press.dy || slider < 0) { slider = slider < 0 ? 0 : (slider + press.dy + 3) % 3; a.playSfx(0); }
                else if (slider == 2) setVibration(a);
                else if (press.dx) { int& v = slider ? a.sfxVol : a.musicVol; v = std::clamp(v + 13 * press.dx, 0, 255); a.saveOptions(); if (slider) a.playSfx(1); }
            } else if (!stair.wait) {
                if (stair.wake()) a.playSfx(0); else if (press.dy) { sel = (sel + press.dy + 6) % 6; a.playSfx(0); } else if (press.ok) { a.playSfx(2); act(a, sel); }
            }
            return;
        }
        if (listed && e.type == SDL_MOUSEWHEEL && e.wheel.y) { select(a, sel - (e.wheel.y > 0 ? 1 : -1), 0); return; }
        int px, py; if (!a.retPoint(e, px, py)) return;
        auto in = [&](int x, int y, int w, int h) { return px >= x && px <= x + w && py >= y && py <= y + h; };
        if (e.type == SDL_MOUSEMOTION) { if (listed) list.drag(py, listRows(), pitch(a)); else if (drag >= 0) setVolume(a, drag, px); return; }
        if (e.type == SDL_MOUSEBUTTONUP) {
            if (list.dragging) { list.drag(py, listRows(), pitch(a)); select(a, list.release(pitch(a)), 2); }
            if (drag >= 0) { if (drag == 1 && in(soundX(a), 180, 466, 80)) a.playSfx(1); drag = -1; a.saveOptions(); }
            return;
        }
        if (in(0, 556, 84, 84)) { if (stair.wait) return; if (sub != Main) toMain(a); else { a.playSfx(3); go(7); } return; }
        if (listed) {
            if (App::RetList::inside(px, py)) list.press(py);
            else if ((sub == Settings || sel == listRows() - 1) && (in(876, 556, 84, 84) || in(534, 178, 402, 94) || in(534, 274, 400, 300))) change(a, 1);
        } else if (sub == Sounds) {
            const int x = soundX(a); slider = -1;
            if (in(x, 90, 466, 80)) drag = 0; else if (in(x, 180, 466, 80)) { drag = 1; a.playSfx(1); } else if (in(x, 270, 466, 80)) setVibration(a);
            if (drag >= 0) { setVolume(a, drag, px); a.saveOptions(); }
        } else if (!stair.wait) { if (const int h = RetStair::hit(px, py, 6); h >= 0 && stair.tap(a, h, sel)) act(a, h); }
    }
    void tick(App& a) override {
        if (const char* os = getenv("CCR_OPTIONS_SUB")) if (sub == Main && phase == 0x12) { int pg = 0, row = -1; sscanf(os, "%d,%d", &pg, &row); open(a, pg); if (row >= 0) { if (pg == Settings || pg == Costumes) select(a, row, -1); else sel = row; } }   // headless captures
        t += 16384.0; if (t >= 166666.671875) { t -= 166666.671875; mascot = (mascot + 1) % 12; }
        if (sub == Costumes) { anim += 16384.0; if (anim >= 1000000.0 / 22.0) { anim -= 1000000.0 / 22.0; pose = (pose + 1) % 11; } }   // updateAmbientAnim 0x21630
        if (phase == 0x11) { fade -= 16384.0; if (fade <= 0) { fade = 0; phase = 0x12; } }
        else if (phase == 0x12) { if (stair.tick()) act(a, sel); }
        else { fade += 16384.0; if (fade >= 500000.0) { fade = 500000.0; leave = true; } }
    }
    const char* next() override { if (std::exchange(charEdit, false)) return "GBA_CHAR_EDIT"; if (!std::exchange(leave, false)) return nullptr; return chosen == 5 ? "CREDITS" : chosen == 0 ? "HELP" : "MENU"; }
    void drawSounds(App& a) {
        const bool ja = a.lang == 5; const SDL_Color white{255, 255, 255, 255}; const float x = (float)soundX(a), dy = ja ? 17.0f : 8.0f;
        for (int k = 0; k < 3; ++k) a.retQuad(0x14, 0, 20, 90.0f + 90.0f * (float)k);
        for (int k = 0; k < 3; ++k) a.retPrint(0, a.retText(0x1a5 + k), x, 90.0f + 90.0f * (float)k + dy, white, 2, 2);
        a.retPrint(0, a.retText(a.settings.vibration ? 0x1a9 : 0x1a8), x, 270 + dy, slider == 2 ? SDL_Color{255, 224, 64, 255} : white, 2, 1);
        for (int k = 0; k < 2; ++k) {
            const float y = 105.0f + 90.0f * (float)k; const int full = (int)((float)(k ? a.sfxVol : a.musicVol) / 255.0f * 464.0f); a.retQuad(0x1f, 0, x, y); a.retPart(0x1f, 1, x, y, full);
            if ((drag >= 0 ? drag : slider) != k) continue;
            const App::Wide pct = App::wide(std::to_string((int)((float)(k ? a.sfxVol : a.musicVol) / 255.0f * 100.0f)) + "%"); const float w = (float)a.retTextWidth(pct, 0, a.retTextScale(0), 0), knob = x + (float)full;
            a.retFill(knob - w * 0.5f, y - 32, w + 2, 32, {0, 0, 0, 192}); a.retPrint(0, pct, knob + 1, y - 32, white, 1, 0);
        }
    }
    void drawListed(App& a) {
        const bool ja = a.lang == 5; const SDL_Color ink{0, 0, 0, 255}; if (!list.dragging) list.show(sel, pitch(a));
        a.retTiles(0x2f, 0, 24, 104); a.retTiles(0x30, 1, 534, 274); a.retQuad(0x2e, 0, 474, 270);
        static constexpr int kText[3] = {0x1ed, 0x1a3, 0x1a4}; const float size = ja ? 1.5f : 0.75f; const int font = ja ? 0 : 2;
        auto split = [&](int row) { const std::string s = a.portSettingLabel(row); const size_t at = s.find(": "); return at == std::string::npos ? std::pair<std::string, std::string>{s, ""} : std::pair<std::string, std::string>{s.substr(0, at), s.substr(at + 2)}; };
        auto costume = [&](int row) { return row < 3 + (int)skins.size() ? a.costumeSkinName(skins[(size_t)row - 3]) : a.characterEditLabel(); };
        a.drawRetList(list, listRows(), pitch(a), 0, 0, [&](int i, float y) {
            if (sub == Settings) a.retPrint(2, App::wide(split(i).first), 60, y, ink, 0.75f, 1, 390);
            else if (i < 3) a.retPrint(font, a.retText(kText[i]), 96, y, {0, 0, 0, (Uint8)(costumeOpen(a, i) ? 255 : 100)}, size, 1);
            else a.retPrint(2, App::wide(costume(i)), 96, y, ink, 0.75f, 1, 356);
        }, [](int) { return false; });
        a.retQuad(0x26, 0, 534, 178);
        if (sub == Costumes) {
            if (sel < 3) a.retPrint(font, a.retText(kText[sel]), 556, ja ? 196.0f : 188.0f, ink, size, 1); else a.retPrint(2, App::wide(costume(sel)), 556, 188, ink, 0.75f, 1, 360);
            if (sel < 3) { static constexpr int kArt[3] = {0x40, 0x58, 0x4c}; App::RetStyle twice; twice.scale = 2; a.retAnchored(kArt[sel], pose, 734, 464, twice); }
            else if (sel < listRows() - 1 && !a.uiLog) a.drawSkinPortrait({664, 354, 140, 140}, pose);
        } else {
            static constexpr const char* const kDir[4] = {"down", "left", "up", "right"}; const auto [name, value] = split(sel); const bool open = sel == App::PortCharEdit;
            a.retPrint(2, App::wide(capture >= 0 ? std::string("Press for ") + kDir[capture] : open ? std::string(a.gbaRomInstalled() ? "Open" : "No ROM") : value), 556, 188, ink, 0.75f, 1, 360);
            float y = 306; for (const auto& line : a.retWrap(App::wide(capture >= 0 ? "Press the controller button for each arrow in turn." : a.portSettingHelp(sel)), 2, 330, 0.5f)) { a.retPrint(2, line, 566, y, {255, 255, 255, 255}, 0.5f, 1); y += 36; }
        }
        if (sub == Settings || sel == listRows() - 1) a.retQuad(0x18, 1, 876, 556);
    }
    void draw(App& a, float) override {
        a.retBegin(); a.retTiles(0x1a, 8, 0, 0); a.retQuad(0x1b, 0, 22, 6);
        if (sub == Sounds) drawSounds(a); else if (sub == Settings || sub == Costumes) drawListed(a);
        else for (int i = 0; i < 6; ++i) {
            const bool on = stair.lit && i == sel; const int x = RetStair::x(i), y = RetStair::y(i);
            if (sub == Language && i == 5 && a.lang != 5) { a.retBar(x, y, {}, on, mascot); App::RetStyle st; st.scale = 0.75f; a.retAnchored(0x1e, 0, (float)(x + 335 / 2), (float)(y + 30), st); }   // the word "Japanese" in Japanese is a picture
            else if (sub == Main && i == 3) a.retBar(x, y, App::wide("Settings"), on, mascot, 255, true);
            else a.retBar(x, y, a.retText((sub == Language ? 0x210 : 0x19d) + i), on, mascot);
        }
        a.retQuad(0x18, 0, 0, 556); if (phase != 0x12) a.retFade(fade);
    }
};

// Dreamcast Mode Select. Positions and layering from the PowerVR
// draw list in Flycast frame 2750 (state offsets 0x19bd543 through 0x19be623).
// Dreamcast Help Menu (Flycast frame 2000, mode 6): title bar, prompt, nine entries and the controls strip from disc art; the red arrow is a triangle at the selected entry.

struct DcHelpMode : Screen {
    bool onBackButton(App& a) override {
        act(a, 2);
        return true;
    }
    struct Quad { int frame; float x, y, w, h; };
    int sel = 0, page = -1, first = 0, last = 0; bool leave = false, tutorial = false, home = false;
    // the disc's nine, then the mobile versions' playable Tutorial and the GBA's home page when their files are installed
    static int tutorialRow(App& a) { return HdMenuMode::basicsAvailable(a) ? 9 : -1; }
    static int homeRow(App& a) { return GbaHelpMode::available(a) ? (tutorialRow(a) < 0 ? 9 : 10) : -1; }
    static int rows(App& a) { return 9 + (tutorialRow(a) >= 0) + (homeRow(a) >= 0); }
    std::vector<std::vector<Quad>> pages; std::vector<int> pageEntry;   // pages of every Help entry (dc_help_pages.bin, layouts read from Flycast frames)
    static bool available(App& a) { return a.dcHelp.tex && a.dcHelp.fr.size() == 4; }
    void loadPages(App& a) {
        if (!pages.empty() || !a.dcHelpPages.tex) return;
        FILE* f = fopen((a.root + "/ret_all/dc_help_pages.bin").c_str(), "rb"); if (!f) return;
        uint32_t n = 0; if (fread(&n, 4, 1, f) == 1) for (uint32_t i = 0; i < n; ++i) {
            uint32_t hdr[2] = {0, 0}; if (fread(hdr, 4, 2, f) != 2) break; const uint32_t c = hdr[1]; std::vector<Quad> q; pageEntry.push_back((int)hdr[0]);
            for (uint32_t k = 0; k < c; ++k) { float v[5]; if (fread(v, 4, 5, f) != 5) break; q.push_back({(int)v[0], v[1], v[2], v[3], v[4]}); }
            pages.push_back(q); }
        fclose(f);
    }
    void act(App& a, int what) {   // 0 A/Enter, 2 B/Esc, 3 X (Help Menu)
        if (page >= 0) {
            if (what == 0) { a.playSfx(1); if (++page > last) page = -1; }
            else if (what == 2) { a.playSfx(1); if (--page < first) page = -1; }
            else if (what == 3) { a.playSfx(1); page = -1; }
            return; }
        if (what == 0 && sel >= 9) { a.playSfx(1); (sel == homeRow(a) ? home : tutorial) = true; return; }
        if (what == 0) { loadPages(a); first = last = -1; for (int i = 0; i < (int)pages.size(); ++i) if (pageEntry[i] == sel) { if (first < 0) first = i; last = i; } if (first >= 0) { a.playSfx(1); page = first; return; } }
        if (what == 0) a.playSfx(1);
        if (what == 0 || what == 2) leave = true;   // the pages of the other entries are not built yet: back to Mode Select
    }
    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            switch (e.key.keysym.sym) {
            case SDLK_UP: case SDLK_w: if (page < 0) { sel = (sel + rows(a) - 1) % rows(a); a.playSfx(0); } break;
            case SDLK_DOWN: case SDLK_s: if (page < 0) { sel = (sel + 1) % rows(a); a.playSfx(0); } break;
            case SDLK_RETURN: case SDLK_SPACE: act(a, 0); break;
            case SDLK_ESCAPE: act(a, 2); break; case SDLK_x: act(a, 3); break; default: break; }
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP: if (page < 0) { sel = (sel + rows(a) - 1) % rows(a); a.playSfx(0); } break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (page < 0) { sel = (sel + 1) % rows(a); a.playSfx(0); } break;
            case SDL_CONTROLLER_BUTTON_A: act(a, 0); break; case SDL_CONTROLLER_BUTTON_B: act(a, 2); break; case SDL_CONTROLLER_BUTTON_X: act(a, 3); break; default: break; }
        } else if (e.type == SDL_MOUSEMOTION && page < 0 && !ccrIsTouchMouse(e)) {
            float lx = 0, ly = 0; SDL_RenderSetLogicalSize(a.ren, 640, 480); ccrWindowToLogical(a.ren, e.motion.x, e.motion.y, &lx, &ly);
            if (lx >= 220 && lx < 580 && ly >= 156 && ly < 156 + rows(a) * 29) {
                const int row = std::clamp((int)((ly - 156) / 29), 0, rows(a) - 1);
                if (row != sel) { sel = row; a.playSfx(0); }
            }
        } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            float lx = 0, ly = 0; SDL_RenderSetLogicalSize(a.ren, 640, 480); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
            if (page < 0) {
                if (lx >= 220 && lx < 590 && ly >= 154 && ly < 154 + rows(a) * 29) {
                    sel = std::clamp((int)((ly - 154) / 29), 0, rows(a) - 1);
                    act(a, 0);
                } else if (lx >= 0 && lx < 176 && ly >= 352 && ly < 404) act(a, 0);
                else if (lx >= 0 && lx < 176 && ly >= 404 && ly < 476) act(a, 2);
            } else {
                if (ly >= 390 && ly <= 472 && lx >= 64 && lx <= 624) {
                    if (lx < 235) act(a, 0);
                    else if (lx < 395) act(a, 2);
                    else act(a, 3);
                } else if (lx >= 320) act(a, 0);
                else act(a, 2);
            }
        }
    }
    const char* next() override { if (std::exchange(tutorial, false)) return "BASICS"; if (std::exchange(home, false)) return "GBA_HELP"; return std::exchange(leave, false) ? "MENU" : nullptr; }
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        clearDcWhite(a.ren);
        if (page >= 0 && page < (int)pages.size()) {
            const Sheet& pg = a.dcHelpPages; SDL_Rect clip{0, 0, 640, 480}; SDL_RenderSetClipRect(a.ren, &clip);
            for (const Quad& q : pages[page]) { if (q.frame < 0 || q.frame >= (int)pg.fr.size()) continue; const SDL_Rect& r = pg.fr[q.frame]; const SDL_FRect d{q.x, q.y, q.w, q.h}; const bool stretched = q.w > 4.0f * r.w || q.h > 4.0f * r.h; if (stretched) { SDL_RenderFlush(a.ren); SDL_SetTextureScaleMode(pg.tex, SDL_ScaleModeNearest); } SDL_RenderCopyF(a.ren, pg.tex, &r, &d); if (stretched) { SDL_RenderFlush(a.ren); SDL_SetTextureScaleMode(pg.tex, SDL_ScaleModeLinear); } }   // SDL reads the filter when the queue runs, so flush around the switch   // the quad's own size: the 8 x 8 border strips are stretched over 576 x 8
            return; }
        const Sheet& sh = a.dcHelp;
        auto put = [&](int f, int x, int y) { const SDL_Rect& r = sh.fr[f]; const SDL_Rect d{x, y, r.w, r.h}; SDL_RenderCopy(a.ren, sh.tex, &r, &d); };
        put(0, 16, 48); put(1, 104, 88); put(2, 280, 160); put(3, 16, 320);
        for (int i = 9; i < rows(a); ++i) { const char* name = i == homeRow(a) ? kGbaHomePage : "Tutorial"; const float mid = 160.0f + (float)i * 29 + 12.0f; const SDL_Color navy{33, 32, 110, 255}; if (a.hdFont1.box.size() > 91) a.drawTitle(name, 282.0f, mid, 300.0f, 33.0f / (float)a.hdFont1.box[91].y, 1, 1, navy); else a.drawTitle(name, 282.0f, mid, 300.0f, 24.0f, 2, 1, navy); }
        const int y = 160 + sel * 29;   // entry pitch measured from the frame: nine entries in the 256-high list
        SDL_SetRenderDrawColor(a.ren, 255, 0, 0, 255);
        for (int i = 0; i < 22; ++i) { const SDL_Rect d{240, y + i, 30 - std::abs(i - 11) * 30 / 11, 1}; SDL_RenderFillRect(a.ren, &d); }
    }
};

// Dreamcast Options menu (mode 11, Flycast frame 2300): background, Menu button, six entries in the BIOS font (12 px per character, white) and the red arrow. The settings pages behind
// each entry are not built yet: Enter returns to Mode Select.
struct DcOptionsMode : Screen {
    bool onBackButton(App& a) override {
        back(a);
        return true;
    }
    int sel = 0; bool leave = false, charEdit = false;
    int page = -1, langRow = 1;   // page: -1 = the menu, 0 = General Settings, 2 = Records, 3 = Language (Flycast Options frames 2250, 2450, 3050); 1 and 4 are not built yet
    // General Settings state (Flycast frame 2450): Character, Sound output, Jump Pack, Music test, SE test, Return to Initial Settings. The SE test selects one of the original dispatcher cues 0..127.
    int genRow = 0, genSound = 1, genJump = 0, genMusic = 0, genSe = 0;
    // Settings for 4P Battle and Team Battle (Flycast frame 2750): play time 1-3 minutes, game speed 1-5, '% of ? mice' Normal/High, arrow reset Off/On. Untraced and unwired like General Settings.
    int bRow = 0, bTime = 3, bSpeed = 3, bMice = 0, bArrow = 0;
    bool recordLeft = false, recordRight = false;   // Records page: L and R held on controller recordPad
    SDL_JoystickID recordPad = -1;
    // Dreamcast language list order (Japanese, English, Deutsch, Francais, Espanol) and the port's language numbers (en, fr, it, de, es, ja).
    static constexpr int kLangOf[5] = {5, 0, 3, 1, 4};
    static bool available(App& a) { return a.dcOptions.tex && a.dcOptions.fr.size() >= 3; }
    // One line of an original Shift-JIS string (Options strings at 0x8c083060): ASCII at a 12 px advance, full-width codes at 24 px from the BIOS ROM font.
    bool drawSjisLine(App& a, const std::string& s, int x, int y) const {
        static const uint16_t wide[] = {0x8140, 0x8148, 0x815E, 0x824F, 0x8250, 0x8251, 0x8252, 0x8253, 0x8254, 0x8255, 0x8256, 0x8257, 0x8258};
        if (!a.dcBiosAnsi.tex || a.dcBiosAnsi.fr.size() != 95 || !a.dcBiosWide.tex || a.dcBiosWide.fr.size() != 13) return false;
        for (size_t i = 0; i < s.size(); ++i) {
            const unsigned char c = (unsigned char)s[i];
            if (c >= 0x81 && c <= 0x9f && i + 1 < s.size()) {
                const uint16_t code = (uint16_t)(c << 8 | (unsigned char)s[++i]);
                for (int k = 0; k < 13; ++k) if (wide[k] == code) { const SDL_Rect d{x, y, 24, 24}; SDL_RenderCopy(a.ren, a.dcBiosWide.tex, &a.dcBiosWide.fr[k], &d); }
                x += 24;
            } else { if (c > 0x20 && c <= 0x7e) { const SDL_Rect d{x, y, 12, 24}; SDL_RenderCopy(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[c - 0x20], &d); } x += 12; }
        }
        return true;
    }
    void drawText(App& a, const std::string& s, int x, int y) const {
        if (a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() == 95) {
            for (unsigned char c : s) { if (c > 0x20 && c <= 0x7e) { const SDL_Rect d{x, y, 12, 24}; SDL_RenderCopy(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[c - 0x20], &d); } x += 12; }
            return;
        }
        SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255);
        int pen = x;
        for (unsigned char c : s) {
            if (const uint8_t* glyph = font57(c)) for (int row = 0; row < 7; ++row) for (int col = 0; col < 5; ++col)
                if ((glyph[row] >> (4 - col)) & 1) { const SDL_Rect d{pen + col * 2, y + 5 + row * 2, 2, 2}; SDL_RenderFillRect(a.ren, &d); }
            pen += 12;
        }
    }
    int music() override { return -2; }   // Dreamcast CD requests from Music Test are explicit; don't stop them on the next screen pump.
    bool hasLanguagePage(App& a) const { return a.dcOptions.fr.size() >= 10; }
    int genCharacter = 0;
    void openRow(App& a) {
        if (sel == 0 && hasLanguagePage(a)) { page = 0; genRow = 0; genCharacter = a.dcCharacterStyle(); genSound = a.settings.soundOutput; genJump = a.settings.jumpPack; genMusic = std::clamp(a.settings.musicTest, 0, a.gbaSound ? 17 : 14); genSe = std::clamp(a.settings.seTest, 0, a.gbaSound ? 43 : 127); a.playSfx(1); }
        else if (sel == 1 && hasLanguagePage(a)) { page = 1; bRow = 0; bTime = a.settings.battleTime; bSpeed = a.settings.battleSpeed; bMice = a.settings.battleMice; bArrow = a.settings.battleArrow; a.playSfx(1); }
        else if (sel == 2 && hasLanguagePage(a)) { page = 2; a.playSfx(1); }
        else if (sel == 3 && hasLanguagePage(a)) {
            page = 3; for (int i = 0; i < 5; ++i) if (kLangOf[i] == a.lang) langRow = i; a.playSfx(1);
        } else if (sel == kPortMenuRow) { page = kPortPage; portRow = 0; portCapture = -1; a.playSfx(1); }
        else { a.playSfx(1); leave = true; }
    }
    // The six original rows plus this port's own "Re-Nyastered Settings" row in the empty slot above Return (not on the Dreamcast disc: it carries the presentation, sound source and
    // other port settings so a Dreamcast-look player can reach every option; the mobile Options page shows the same rows).
    static constexpr int kRows[7] = {172, 204, 236, 268, 300, 332, 364};   // the original leaves y 332 empty; the port row uses it so nothing overlaps the controls strip at y 407
    static constexpr int kMenuRows = 7, kPortMenuRow = 5, kPortPage = 5;
    int portRow = 0, portCapture = -1; std::array<int, 4> portPending{};
    static constexpr int kPortTop = 150, kPortPitch = 24, kPortVisible = 7, kPortHelpY = 326;   // below the 64 px title plate at y 88; 7 rows of the 24 px BIOS font, the rest scroll with the cursor; three help lines (y 326-398) above the controls strip at y 407
    int portFirst() const { return std::max(0, std::min(portRow - kPortVisible + 1, App::PortRowCount - kPortVisible)); }
    void move(App& a, int d) { if (page == kPortPage) { if (portCapture >= 0) return; portRow = (portRow + App::PortRowCount + d) % App::PortRowCount; } else if (page == 3) langRow = (langRow + 5 + d) % 5; else if (page == 0) genRow = (genRow + 6 + d) % 6; else if (page == 1) bRow = (bRow + 5 + d) % 5; else sel = (sel + kMenuRows + d) % kMenuRows; a.playSfx(0); }
    void portChange(App& a, int d) {
        if (portCapture >= 0) return;
        if (portRow == App::PortCharEdit) { if (d > 0) charEdit = a.enterCharacterEdit(1); return; }
        if (portRow == App::PortRemap) { if (d > 0) { portCapture = 0; a.playSfx(1); } return; }
        a.portSettingChange(portRow, d); a.playSfx(0);
    }
    // Remap arrow buttons on this page: the next four controller face/shoulder buttons become the down, left, up and right arrows (as on the mobile page).
    bool portCaptureButton(App& a, int button) {
        if (portCapture < 0 || button >= SDL_CONTROLLER_BUTTON_DPAD_UP) return false;
        portPending[portCapture++] = button; a.playSfx(0);
        if (portCapture == 4) { std::copy(portPending.begin(), portPending.end(), a.padMap.arrow); portCapture = -1; a.savePadMap(); a.log.write(1, "setting changed: arrow buttons remapped"); a.playSfx(1); }
        return true;
    }
    void adjust(App& a, int d) {   // Left/Right on the General Settings values
        if (page == kPortPage) { portChange(a, d); return; }
        if (page == 1) {
            switch (bRow) {
            case 0: bTime = 1 + (bTime - 1 + 3 + d) % 3; break;
            case 1: bSpeed = 1 + (bSpeed - 1 + 5 + d) % 5; break;
            case 2: bMice = !bMice; break;
            case 3: bArrow = !bArrow; break;
            default: return; }
            a.settings.battleTime = bTime; a.settings.battleSpeed = bSpeed; a.settings.battleMice = bMice; a.settings.battleArrow = bArrow; a.saveSettings();
            a.playSfx(0); return;
        }
        if (page != 0) return;
        switch (genRow) {
        case 0: {
            // Normal and the unlocked styles, then "Download": the add-on costumes and the GBA character, one after the other.
            const std::vector<int> styles = a.dcAvailableCharacterStyles(); const std::vector<std::string> skins = a.costumeSkins();
            const int own = static_cast<int>(styles.size()), all = own + static_cast<int>(skins.size());
            const auto style = std::find(styles.begin(), styles.end(), genCharacter); int at = style == styles.end() ? 0 : static_cast<int>(style - styles.begin());
            const auto skin = std::find(skins.begin(), skins.end(), a.settings.dlcSkin); if (!a.settings.dlcSkin.empty() && skin != skins.end()) at = own + static_cast<int>(skin - skins.begin());
            at = (at + (d > 0 ? 1 : all - 1)) % all;
            genCharacter = at < own ? styles[at] : 0; a.settings.characterStyle = genCharacter; a.settings.dlcSkin = at < own ? std::string() : skins[at - own]; a.saveSettings(); a.playSfx(0); return;
        }
        case 1: genSound = !genSound; break;
        case 2: genJump = !genJump; break;
        case 3: { const int n = a.gbaSound ? 18 : 15; genMusic = (genMusic + n + d) % n; break; }   // Options > Music test wraps 0 <-> 14 on the real screen (15 songs = CD tracks 4..18)
        case 4: { const int n = a.gbaSound ? 44 : 128; genSe = (genSe + n + d) % n; break; }
        default: return; }
        a.settings.soundOutput = genSound; a.settings.jumpPack = genJump; a.settings.musicTest = genMusic; a.settings.seTest = genSe; a.setSoundOutput(genSound); a.saveSettings();
        a.playSfx(0);
    }
    void accept(App& a) {
        if (page == kPortPage) { portChange(a, 1); return; }
        if (page == 3) { a.lang = kLangOf[langRow]; a.saveOptions(); a.playSfx(1); }
        else if (page == 1) { if (bRow == 4) { bTime = 3; bSpeed = 3; bMice = 0; bArrow = 0; a.settings.battleTime = bTime; a.settings.battleSpeed = bSpeed; a.settings.battleMice = bMice; a.settings.battleArrow = bArrow; a.saveSettings(); a.playSfx(1); } else adjust(a, 1); }
        else if (page == 0) { if (genRow == 5) { genCharacter = 0; genSound = 1; genJump = 0; genMusic = 0; genSe = 0; a.settings.characterStyle = genCharacter; a.settings.dlcSkin.clear(); a.settings.soundOutput = genSound; a.settings.jumpPack = genJump; a.settings.musicTest = genMusic; a.settings.seTest = genSe; a.setSoundOutput(genSound); a.saveSettings(); a.playSfx(1); } else if (genRow == 0 || genRow == 1 || genRow == 2) adjust(a, 1); else if (genRow == 4) { if (a.gbaSound) a.playGba(gbasound::kSoundTest[std::clamp(genSe, 0, 43)]); else a.playSfx(genSe); } else if (genRow == 3) a.playSong(a.gbaSound ? App::kGbaSong + gbasound::kTuneTest[std::clamp(genMusic, 0, 17)] : std::min(genMusic, 14)); /* FUN_8c05368a: A/Start plays the selected value + 4 as a CD track */ }
        else if (page == 2) back(a); // The Dreamcast Records footer says A/B Previous.
        else openRow(a);
    }
    bool deleteChallengeRecords(App& a) {
        const std::vector<uint8_t> empty(sizeof(uint32_t) * 26, 0); // challenge.bin: cleared-stage mask and 25 best times
        if (a.testRun) { a.challengeMask = 0; a.challengeMaskLoaded = true; return true; }
        if (!writeFileAtomic(a.saveDir + "/challenge.bin", empty)) return false;
        a.challengeMaskLoaded = false; return true;   // re-read: with the GBA Challenge set the cached mask is challenge_gba.bin, which this Dreamcast page leaves alone
    }
    // Records page task 0x8c05455c, state 1 (0x8c054600). Delete: while pad A's held word (PDS_PERIPHERAL +8 at 0x8c1aee88) has TR 0x10000, TL 0x20000 and Start 8
    // (or, on the Arcade Stick, Z 0x100, C 1 and Start 8) it clears the Stage Challenge mask and 25 times (0x8c02b620), redraws zeros (0x8c0546f6, 0x8c0547f0), and if
    // the gameplay style (0x8c016bd4) is 1 (Chao, which needs every Challenge clear) writes General Character option 0 and style 0 (Normal) through 0x8c0521b0 and
    // 0x8c016c06; style 2 (Pian) keeps its style and sets option 0 to 1 (Pian becomes the first unlocked slot); then saves (0x8c05212c). Leave: any newly pressed
    // A, B or Start (0x8c1aefd8 & 0xe, cue 3). The footer art reads "A/B/(Start) Previous, L+R+(Start) Delete all" - the triangle is the Start button.
    // The port: L/R come from one controller's shoulder buttons or triggers; SDL has no C/Z, so only the L+R+Start chord exists. The port stores the style itself, so
    // only Chao needs the reset.
    void recordsDeleteAll(App& a) {
        if (!deleteChallengeRecords(a)) { a.log.write(1, "could not delete Stage Challenge records"); return; }
        if (a.settings.characterStyle == 1) { a.settings.characterStyle = 0; a.saveSettings(); }
        a.log.write(1, "Stage Challenge records deleted");
    }
    void recordHold(SDL_JoystickID pad, int control, bool down) {
        if (down && recordPad != pad) { recordPad = pad; recordLeft = recordRight = false; }
        if (recordPad != pad) return;
        if (control == 0) recordLeft = down; else recordRight = down;
    }
    void back(App& a) {
        if (page == kPortPage && portCapture >= 0) { portCapture = -1; a.playSfx(0); return; }
        if (page >= 0) {
            if (page == 2) a.playSfx(3); else a.playSfx(0);   // Records leaves with cue 3 (0x8c054672)
            page = -1; recordPad = -1; recordLeft = recordRight = false;
        } else leave = true;
    }
    bool portDragging = false, portDragged = false;
    float portDragY = 0.0f;
    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            switch (e.key.keysym.sym) {
            case SDLK_UP: case SDLK_w: move(a, -1); break; case SDLK_DOWN: case SDLK_s: move(a, 1); break;
            case SDLK_LEFT: case SDLK_a: adjust(a, -1); break; case SDLK_RIGHT: case SDLK_d: adjust(a, 1); break;
            case SDLK_RETURN: case SDLK_SPACE: accept(a); break;
            case SDLK_ESCAPE: back(a); break; default: break; }
        } else if (page == 2 && (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP)) {
            const bool down = e.type == SDL_CONTROLLERBUTTONDOWN;
            const int b = e.cbutton.button;
            if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER || b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) recordHold(e.cbutton.which, b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER ? 0 : 1, down);
            else if (down && (b == SDL_CONTROLLER_BUTTON_A || b == SDL_CONTROLLER_BUTTON_B || b == SDL_CONTROLLER_BUTTON_START)) {
                if (b == SDL_CONTROLLER_BUTTON_START && recordPad == e.cbutton.which && recordLeft && recordRight) recordsDeleteAll(a);   // delete is checked before the leave test
                back(a);
            }
        } else if (page == 2 && e.type == SDL_CONTROLLERAXISMOTION &&
                   (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) {
            recordHold(e.caxis.which, e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? 0 : 1, e.caxis.value > SDL_JOYSTICK_AXIS_MAX / 2);
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            if (page == kPortPage && portCaptureButton(a, e.cbutton.button)) return;
            switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP: move(a, -1); break; case SDL_CONTROLLER_BUTTON_DPAD_DOWN: move(a, 1); break;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: adjust(a, -1); break; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: adjust(a, 1); break;
            case SDL_CONTROLLER_BUTTON_A: accept(a); break; case SDL_CONTROLLER_BUTTON_B: back(a); break; default: break; }
        } else if (page == kPortPage && portDragging && (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONUP)) {
            float lx = 0, ly = 0; SDL_RenderSetLogicalSize(a.ren, 640, 480);
            ccrWindowToLogical(a.ren, e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x,
                                      e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y, &lx, &ly);
            if (e.type == SDL_MOUSEMOTION) {
                const float dy = ly - portDragY;
                if (std::fabs(dy) >= (float)kPortPitch) {
                    const int steps = (int)(dy / kPortPitch);
                    portRow = std::clamp(portRow - steps, 0, App::PortRowCount - 1);
                    portDragY += steps * kPortPitch;
                    portDragged = true;
                    a.playSfx(0);
                }
            } else if (e.button.button == SDL_BUTTON_LEFT) {
                portDragging = false;
                if (!portDragged && portCapture < 0 && lx >= 24 && lx < 616 && ly >= kPortTop && ly < kPortTop + kPortVisible * kPortPitch) {
                    const int idx = portFirst() + (int)((ly - kPortTop) / kPortPitch);
                    if (idx >= 0 && idx < App::PortRowCount) {
                        portRow = idx;
                        portChange(a, 1);
                    }
                }
                portDragged = false;
            }
        } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            float lx = 0, ly = 0; SDL_RenderSetLogicalSize(a.ren, 640, 480); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
            if (page == 2) {
                if (ly >= 365 && ly < 420 && lx >= 4 && lx < 270) back(a);
                else if (ly < 365) back(a);
                return;
            }
            if (ly >= 396 && ly <= 474 && lx >= 140 && lx <= 448) {
                if (lx < 284) accept(a);
                else back(a);
                return;
            }
            if (page == -1) {
                for (int i = 0; i < kMenuRows; ++i) {
                    if (lx >= 24 && lx < 616 && ly >= kRows[i] - 16 && ly < kRows[i] + 16) {
                        sel = i;
                        openRow(a);
                        return;
                    }
                }
            } else if (page == 0) {
                if (lx >= 24 && lx < 616 && ly >= 332 && ly < 376) { genRow = 5; accept(a); return; }
                for (int r = 0; r < 5; ++r) {
                    if (lx >= 24 && lx < 624 && ly >= 143 + 32 * r && ly < 175 + 32 * r) {
                        genRow = r;
                        if (r >= 3) {
                            if (lx >= 230 && lx < 274) adjust(a, -1);
                            else if (lx >= 325 && lx < 420) adjust(a, 1);
                            else accept(a);
                        } else {
                            adjust(a, (lx >= 230 && lx < 274) ? -1 : 1);
                        }
                        return;
                    }
                }
            } else if (page == 1) {
                if (lx >= 24 && lx < 616 && ly >= 300 && ly < 344) { bRow = 4; accept(a); return; }
                for (int r = 0; r < 4; ++r) {
                    if (lx >= 24 && lx < 624 && ly >= 143 + 32 * r && ly < 175 + 32 * r) {
                        bRow = r;
                        adjust(a, (lx >= 236 && lx < 284) ? -1 : 1);
                        return;
                    }
                }
            } else if (page == 3) {
                for (int i = 0; i < 5; ++i) {
                    if (lx >= 24 && lx < 360 && ly >= 145 + 32 * i && ly < 177 + 32 * i) {
                        langRow = i;
                        accept(a);
                        return;
                    }
                }
            } else if (page == kPortPage) {
                if (portCapture >= 0) { portCapture = -1; a.playSfx(0); return; }
                if (lx >= 556 && lx < 636 && ly >= 140 && ly < 190) { portRow = std::max(0, portRow - kPortVisible); a.playSfx(0); return; }
                if (lx >= 556 && lx < 636 && ly >= 280 && ly < 330) { portRow = std::min((int)App::PortRowCount - 1, portRow + kPortVisible); a.playSfx(0); return; }
                if (lx >= 24 && lx < 556 && ly >= kPortTop && ly < kPortTop + kPortVisible * kPortPitch) {
                    portDragging = true;
                    portDragged = false;
                    portDragY = ly;
                }
            }
        }
    }
    const char* next() override { if (std::exchange(charEdit, false)) return "GBA_CHAR_EDIT"; return std::exchange(leave, false) ? "MENU" : nullptr; }
    void draw(App& a, float) override {
        if (const char* os = getenv("CCR_OPTIONS_SUB")) if (page == -1) { int pg = 0, row = 0; sscanf(os, "%d,%d", &pg, &row); if (pg == 3) { page = kPortPage; portRow = row; } }   // headless captures: 3 = this port's settings page, row selected (as on the mobile page)
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        const Sheet& sh = a.dcOptions;
        { const SDL_Rect& r = sh.fr[0]; const SDL_Rect src{r.x, r.y, 640, 480}, dst{0, 0, 640, 480}; SDL_RenderCopy(a.ren, sh.tex, &src, &dst); }
        auto put = [&](int f, int x, int y) { const SDL_Rect& r = sh.fr[f]; const SDL_Rect d{x, y, r.w, r.h}; SDL_RenderCopy(a.ren, sh.tex, &r, &d); };
        put(page == 3 ? 3 : page == 2 ? 6 : page == 0 ? 4 : page == 1 ? 5 : 1, 16, 88); if (page == 2) put(8, 16, 379); else put(2, 16, 407);
        if (page == 1) {   // Settings for 4P Battle and Team Battle (Flycast frame 2750): labels at x 81, '<' at x 260, boxes behind the chosen values, Return at y 309
            auto text = [&](const char* t, int x, int y) { drawText(a, t, x, y); };
            auto box = [&](int x, int y, int w) { SDL_SetRenderDrawColor(a.ren, 238, 156, 17, 255); const SDL_Rect r{x, y, w, 32}; SDL_RenderFillRect(a.ren, &r); };
            static const char* const labels[4] = {"Play time", "Game speed", "% of ? mice", "Arrow reset"};
            static const int top[4] = {149, 181, 213, 245};
            box(284 + 36 * (bTime - 1), 144, 24); box(356 + 36 * (bSpeed - 1), 177, 24); box(bMice ? 429 : 284, 210, bMice ? 48 : 72); box(bArrow ? 392 : 284, 243, bArrow ? 24 : 48);
            const bool sjis = drawSjisLine(a, "Play time      < \x82P.\x82Q.\x82R > minutes", 80, 149);   // the original lines (0x8c0832dc), drawn whole from x 80
            if (sjis) {
                drawSjisLine(a, "Game speed\x81@   < Slow  \x82P.\x82Q.\x82R.\x82S.\x82T  Fast >", 80, 181);
                drawSjisLine(a, "% of ? mice    < Normal  .   High   >", 80, 213);
                drawSjisLine(a, "Arrow reset    < Off  \x81^  On  >", 80, 245);
                drawSjisLine(a, "\x81@ Return to Initial Settings", 80, 309);
            } else {
                for (int i = 0; i < 4; ++i) { text(labels[i], 81, top[i]); text("<", 260, top[i]); }
                for (int i = 0; i < 5; ++i) { const char c[2] = {"1.2.3"[i], 0}; text(c, 290 + 18 * i, 149); } text(">", 393, 149); text("minutes", 417, 149);   // digits and dots on an 18 px pitch (Flycast frame 2750)
                text("Slow", 285, 181); for (int i = 0; i < 9; ++i) { const char c[2] = {"1.2.3.4.5"[i], 0}; text(c, 365 + 18 * i, 181); } text("Fast", 549, 181); text(">", 609, 181);
                text("Normal", 284, 213); text(".", 380, 213); text("High", 429, 213); text(">", 513, 213);
                text("Off", 290, 245); text("/", 350, 245); text("On", 392, 245); text(">", 441, 245);
                text("Return to Initial Settings", 117, 309);
            }
            const int cy = (bRow == 4 ? 309 : top[bRow]) + 12;
            SDL_SetRenderDrawColor(a.ren, 255, 0, 0, 255);
            for (int i = 0; i < 18; ++i) { const SDL_Rect d{32, cy + i - 8, 30 - std::abs(i - 9) * 30 / 9, 1}; SDL_RenderFillRect(a.ren, &d); }
            return;
        }
        if (page == 0) {   // General Settings (Flycast frame 2450): labels at x 80, values from x 248, the chosen value on an orange box, cell tops 149 + 32 per row, Return at 341
            auto text = [&](const char* t, int x, int y) { drawText(a, t, x, y); };
            auto box = [&](int x, int row, int w) { SDL_SetRenderDrawColor(a.ren, 238, 156, 17, 255); const SDL_Rect r{x, 143 + 32 * row, w, 32}; SDL_RenderFillRect(a.ren, &r); };
            auto digits = [&](int value, int n, int x, int y) {
                if (!a.dcSelectClock.tex || a.dcSelectClock.fr.size() != 11) { char fallback[16]; snprintf(fallback, sizeof fallback, "%0*d", n, value); drawText(a, fallback, x, y); return; }
                for (int i = 0; i < n; ++i) { int p = 1; for (int k = i + 1; k < n; ++k) p *= 10; const SDL_Rect d{x + 20 * i, y, 24, 24}; SDL_RenderCopy(a.ren, a.dcSelectClock.tex, &a.dcSelectClock.fr[(value / p) % 10], &d); }
            };
            static const char* const labels[5] = {"Character", "Sound output", "Jump Pack", "Music test", "SE test"};
            for (int i = 0; i < 5; ++i) text(labels[i], 80, 149 + 32 * i);
            const std::vector<int> styles = a.dcAvailableCharacterStyles();
            const auto selectedStyle = std::find(styles.begin(), styles.end(), genCharacter);
            const int styleSlot = selectedStyle == styles.end() ? 0 : static_cast<int>(selectedStyle - styles.begin());
            const std::vector<std::string> skins = a.costumeSkins(); const bool download = std::find(skins.begin(), skins.end(), a.settings.dlcSkin) != skins.end();
            if (download) { box(458, 0, 108); text(a.costumeSkinName(a.settings.dlcSkin).c_str(), 272, 309); }   // the original page has the word but no list: the chosen one is named on the free line
            else if (styleSlot == 0) box(260, 0, 96); else box(362 + (styleSlot - 1) * 24, 0, 24);
            box(genSound ? 416 : 0, 1, genSound ? 96 : 0); box(genJump ? 0 : 272, 2, genJump ? 0 : 48); if (genJump) box(374, 2, 36);
            auto fullDigits = [](int value, int n) { std::string r; for (int k = 0; k < n; ++k) { int p = 1; for (int m = k + 1; m < n; ++m) p *= 10; r += (char)0x82; r += (char)(0x4F + (value / p) % 10); } return r; };
            if (drawSjisLine(a, "Character\x81@   < Normal .\x81H.\x81H.  Download  >", 80, 149)) {   // the original lines, drawn whole from x 80
                drawSjisLine(a, "Sound output  < Monaural \x81^  Stereo  >", 80, 181);
                drawSjisLine(a, "Jump Pack     < Off  \x81^  On  >", 80, 213);
                drawSjisLine(a, "< " + fullDigits(genMusic, 2) + " >", 248, 245);
                drawSjisLine(a, "< " + fullDigits(genSe, 3) + " >", 248, 277);
                drawSjisLine(a, "\x81@ Return to Initial Settings", 80, 341);
            } else {
            for (int i = 0; i < 5; ++i) text("<", 248, 149 + 32 * i);
                text("Normal", 272, 149);
                text(".?.?.", 362, 149);
                text("Download", 465, 149); text(">", 584, 149);
                text("Monaural", 272, 181); text("/", 384, 181); text("Stereo", 428, 181); text(">", 524, 181);
                text("Off", 278, 213); text("/", 337, 213); text("On", 380, 213); text(">", 428, 213);
                digits(genMusic, 2, 274, 245); text(">", 332, 245);
                digits(genSe, 3, 274, 277); text(">", 356, 277);
                text("Return to Initial Settings", 117, 341);
            }
            const int cy = (genRow == 5 ? 341 : 149 + 32 * genRow) + 12;
            SDL_SetRenderDrawColor(a.ren, 255, 0, 0, 255);
            for (int i = 0; i < 18; ++i) { const SDL_Rect d{32, cy + i - 8, 30 - std::abs(i - 9) * 30 / 9, 1}; SDL_RenderFillRect(a.ren, &d); }
            return;
        }
        if (page == 2) {   // Records (Flycast Options sub-page): Stage Challenge total of the best times and the number of cleared stages, from the port's challenge.bin (mask + 25 best times)
            uint32_t mask = 0, best[25] = {}; if (FILE* f = fopen((a.saveDir + "/challenge.bin").c_str(), "rb")) { if (fread(&mask, 4, 1, f) != 1 || fread(best, 4, 25, f) != 25) { mask = 0; memset(best, 0, sizeof best); } fclose(f); }
            uint32_t total = 0; int cleared = 0; for (int i = 0; i < 25; ++i) { total += best[i]; if (mask >> i & 1) ++cleared; }
            auto text = [&](const std::string& t, int x, int y) { drawText(a, t, x, y); };
            text("Stage Challenge", 113, 192);
            SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255); const SDL_Rect dot{139, 233, 3, 3}; SDL_RenderFillRect(a.ren, &dot);
            text("Total time", 147, 224);
            const int m = std::min<uint32_t>(99, total / 60), sec = total % 60;
            if (a.dcSelectClock.tex && a.dcSelectClock.fr.size() == 11) {
                const int g[5] = {m / 10, m % 10, 10, sec / 10, sec % 10};
                for (int i = 0; i < 5; ++i) { const SDL_Rect d{287 + 24 * i, 224, 24, 24}; SDL_RenderCopy(a.ren, a.dcSelectClock.tex, &a.dcSelectClock.fr[g[i]], &d); }
            } else { char fallback[16]; snprintf(fallback, sizeof fallback, "%02d:%02d", m, sec); drawText(a, fallback, 287, 224); }
            text(std::to_string(cleared) + " stages cleared", 181, 256);
            return;
        }
        if (page == 3) {   // Language page (Flycast frame 3050): the list of five, the current language on an orange box, the red cursor arrow
            auto text = [&](const char* t, int x, int y) { drawText(a, t, x, y); };
            static const char* const names[5] = {nullptr, "English", "Deutsch", "Francais", "Espanol"};
            int cur = 1; for (int i = 0; i < 5; ++i) if (kLangOf[i] == a.lang) cur = i;
            SDL_SetRenderDrawColor(a.ren, 246, 180, 0, 255); const SDL_Rect box{75, 149 + 32 * cur - 3, 106, 32}; SDL_RenderFillRect(a.ren, &box);
            for (int i = 0; i < 5; ++i) {
                const int y = 149 + 32 * i;
                if (i == 0) { const SDL_Rect& r = sh.fr[9]; const SDL_Rect d{82, y, r.w, r.h}; SDL_RenderCopy(a.ren, sh.tex, &r, &d); } else text(names[i], 80, y);
            }
            const int cy = 149 + 32 * langRow + 12;
            SDL_SetRenderDrawColor(a.ren, 255, 0, 0, 255);
            for (int i = 0; i < 18; ++i) { const SDL_Rect d{32, cy + i - 8, 30 - std::abs(i - 9) * 30 / 9, 1}; SDL_RenderFillRect(a.ren, &d); }
            return;
        }
        if (page == kPortPage) {   // this port's settings (not a Dreamcast page): the same rows as the mobile Options page, in the Options page's text and cursor style
            const int first = portFirst();
            for (int i = first; i < App::PortRowCount && i < first + kPortVisible; ++i) {
                std::string label = a.portSettingLabel(i);
                if (i == App::PortRemap && portCapture >= 0) { static const char* const dirs[4] = {"down", "left", "up", "right"}; label = std::string("Press pad button for arrow ") + dirs[portCapture]; }
                drawText(a, label, 80, kPortTop + kPortPitch * (i - first));
            }
            if (first > 0) drawText(a, "<UP", 580, kPortTop);
            if (first + kPortVisible < App::PortRowCount) drawText(a, "DN>", 580, kPortTop + kPortPitch * (kPortVisible - 1));
            const int cy = kPortTop + kPortPitch * (portRow - first) + 12;
            SDL_SetRenderDrawColor(a.ren, 255, 0, 0, 255);
            for (int i = 0; i < 18; ++i) { const SDL_Rect d{32, cy + i - 8, 30 - std::abs(i - 9) * 30 / 9, 1}; SDL_RenderFillRect(a.ren, &d); }
            {   // what the selected row changes: up to three lines of 48 BIOS characters
                const std::string help = (portRow == App::PortRemap || portRow == App::PortControlMethod) ? std::string(a.portSettingHelp(portRow)) + " " + padArrowPrompt(a.padMap, a.settings.controlMethod) + "." : a.portSettingHelp(portRow); std::string line, word; int n = 0;
                auto put = [&](const std::string& t) { if (n < 3) drawText(a, t, 32, kPortHelpY + 24 * n); ++n; };
                for (size_t k = 0; k <= help.size(); ++k) { if (k == help.size() || help[k] == ' ') { const std::string t = line.empty() ? word : line + " " + word; if (t.size() > 48 && !line.empty()) { put(line); line = word; } else line = t; word.clear(); } else word += help[k]; }
                if (!line.empty()) put(line);
            }
            return;
        }
        static const char* const labels[kMenuRows] = {"General Settings", "Settings for 4P Battle and Team Battle", "Records", "Language", "Keyboard F-key Settings", "Re-Nyastered Settings", "Return to Initial Settings"};
        for (int i = 0; i < kMenuRows; ++i) {
            int x = 100; const int y = kRows[i] - 12;
            drawText(a, labels[i], x, y);
        }
        SDL_SetRenderDrawColor(a.ren, 255, 0, 0, 255);
        for (int i = 0; i < 18; ++i) { const SDL_Rect d{32, kRows[sel] + i - 8, 30 - std::abs(i - 9) * 30 / 9, 1}; SDL_RenderFillRect(a.ren, &d); }
    }
};

struct DcModeSelect : Screen {
    static constexpr int kCount = 9;
    enum SheetFrame { Background, BlueRocket, YellowRocket, Bubble, Controls,
                      Cat, Label = Cat + 2, Description = Label + kCount,
                      Cursor = Description + kCount, FrameCount = Cursor + 12 };
    static constexpr int x[kCount] = {104, 168, 184, 200, 216, 232, 248, 264, 328};
    static constexpr int y[kCount] = {84, 126, 166, 206, 246, 286, 326, 366, 408};
    static constexpr int labelX[kCount] = {160, 192, 192, 192, 256, 256, 256, 304, 353};
    static constexpr int labelY[kCount] = {84, 128, 168, 208, 248, 288, 328, 368, 417};
    // Mode Select's sprites have two tables: 0x8c0b6870 (above) and 0x8c0b6730 for Japanese, which differ only in where these labels stand.
    static constexpr int labelXJa[kCount] = {128, 160, 192, 208, 256, 240, 256, 288, 368};
    static constexpr int labelYJa[kCount] = {88, 128, 168, 208, 248, 288, 328, 368, 412};
    static constexpr int descriptions[kCount] = {0, 1, 2, 3, 4, 5, 6, 8, 7};
    static constexpr int catFrame(unsigned counter) { return Cat + ((counter % 40) >= 20 ? 1 : 0); } // 0x8c0233e0: counter % 40 selects draw frame 27/28 at 20.
    static constexpr int cursorFrame(unsigned counter) { return (counter / 4) % 12; } // 0x8c023460 shifts the counter right twice, then takes % 12.
    static int nextCursorFrame(App& a) { return cursorFrame(++a.dcModeSelectCursorDraws); }
    static constexpr const char* destinations[kCount] = {
        "HELP", "BATTLE", "TEAM_BATTLE", "CHALLENGE_SELECT", "STAGES", "DC_EDIT", "DC_NET_LOBBY", nullptr, "OPTIONS"
    };
    // Ours: no Homepage (item 7: it opened the Dreamcast's web browser and leads nowhere here; the user's choice, 2026-12-23), and Character Edit (item 9, the GBA game's) after Puzzle Edit
    // while the GBA game's files are installed. The disc's items keep their numbers; the rows share the room Homepage leaves, 44 apart (46 without Character Edit) where the disc has 40.
    static constexpr int kHomepage = 7, kCharEdit = kCount;
    static bool charRow(const App& a) { return a.dcCharEdit.tex && a.dcCharEdit.fr.size() >= 4 && a.gbaRomInstalled(); }
    static int rowCount(const App& a) { return kCount - 1 + (charRow(a) ? 1 : 0); }
    static int itemAt(const App& a, int row) { if (charRow(a)) { if (row == 6) return kCharEdit; if (row > 6) --row; } return row < kHomepage ? row : row + 1; }
    static int rowOf(const App& a, int item) { for (int row = 0; row < rowCount(a); ++row) if (itemAt(a, row) == item) return row; return 0; }
    static SDL_Point rocketAt(const App& a, int item) {   // the disc's stair: 16 to the right per row, Options 64 further
        const int row = rowOf(a, item); const bool edit = charRow(a);
        return {item == 0 ? x[0] : item == 8 ? (edit ? 328 : 312) : x[1] + 16 * (row - 1), edit ? 76 + 44 * row : 84 + 46 * row};
    }
    static SDL_Point labelAt(const App& a, int item) {
        const SDL_Point p = rocketAt(a, item);
        if (item == kCharEdit) return a.dcJapanese ? SDL_Point{p.x, p.y + 2} : SDL_Point{p.x + 18, p.y + 3};
        return {p.x + (a.dcJapanese ? labelXJa : labelX)[item] - x[item], p.y + (a.dcJapanese ? labelYJa : labelY)[item] - y[item]};
    }
    void step(App& a, int by) { const int n = rowCount(a); select(a, itemAt(a, (rowOf(a, selected) + by + n) % n), true); }
    int selected = 1;
    unsigned idleTicks = 0;
    const char* destination = nullptr;

    static bool available(const App& a) {
        return a.dcLook && a.dcModeSelect.tex && a.dcModeSelect.fr.size() == FrameCount;
    }

    int music() override { return 0; }
    void tick(App&) override {
        if (++idleTicks > 1800) destination = "DC_TITLE"; // 0x8c022e76 returns to mode 2 after counter 0x8c0b69c8 exceeds 0x708.
    }

    void select(App& a, int item, bool resetIdle = false) {
        if (selected == item) return;
        selected = item;
        if (resetIdle) idleTicks = 0; // 0x8c022fbc restarts the inactivity counter on D-pad movement.
        a.playSfx(0);
    }

    void confirm(App& a) {
        a.playSfx(2); // Mode Select update 0x8c022fbc requests cue 2 for every A/Start press before dispatching its table row.
        if (selected == kCharEdit) { destination = "MENU_CHAR_EDIT"; return; }
        if (!destinations[selected] ||
            (selected == 0 && !HelpMode::ok(a) && !DcHelpMode::available(a)) ||
            (selected == 3 && !challengeBoardsAvailable(a.root)) ||
            (selected == 5 && !a.dcEditor.tex) ||   // Puzzle Edit (mode 8, row 5 of 0x8c07f2b4): first slice only, needs the dc_editor sheet
            (selected == 8 && !OptionsMode::ok(a) && !DcOptionsMode::available(a))) return;
        destination = destinations[selected];
    }

    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            switch (e.key.keysym.sym) {
            case SDLK_UP: step(a, -1); break;
            case SDLK_DOWN: step(a, 1); break;
            case SDLK_RETURN: case SDLK_SPACE: confirm(a); break;
            case SDLK_ESCAPE: destination = "DC_TITLE"; break;   // port-only keyboard exit to the Dreamcast title (the original Mode Select has no back input)
            }
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            // Update 0x8c022fbc: Down 0x20 / Up 0x10 move with wrap (cue 0), A|Start (0xc) confirm (cue 2, table 0x8c07f2b4).
            // Draw 0x8c022e76: B (0x2) returns to mode 2 (Title); the idle counter also returns to mode 2 after 1800 ticks.
            switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP: step(a, -1); break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN: step(a, 1); break;
            case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: confirm(a); break;
            case SDL_CONTROLLER_BUTTON_B: destination = "DC_TITLE"; break;
            }
        } else if (e.type == SDL_MOUSEMOTION ||
                   (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)) {
            SDL_RenderSetLogicalSize(a.ren, 640, 480);
            float px, py;
            ccrWindowToLogical(a.ren, e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x,
                                      e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y, &px, &py);
            bool hitRow = false;
            for (int row = 0; row < rowCount(a); ++row) {
                const int i = itemAt(a, row); const SDL_Point p = rocketAt(a, i), l = labelAt(a, i);
                const int lx0 = std::min(p.x, l.x) - 12;
                const int lx1 = std::max(p.x + 220, l.x + 220);
                if (px >= lx0 && px < lx1 && py >= p.y - 2 && py < p.y + 38) {
                    if (e.type != SDL_MOUSEMOTION || !ccrIsTouchMouse(e)) select(a, i, true);
                    if (e.type == SDL_MOUSEBUTTONDOWN) confirm(a);
                    hitRow = true;
                    break;
                }
            }
            if (!hitRow && e.type == SDL_MOUSEBUTTONDOWN && px >= 4 && px < 184 && py >= 404 && py < 466) {
                confirm(a);
            }
        }
    }

    const char* next() override {
        const char* result = destination;
        destination = nullptr;
        return result;
    }

    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255);
        SDL_RenderClear(a.ren);
        auto draw = [&](int index, int left, int top) {
            const SDL_Rect& src = a.dcModeSelect.fr[index];
            const SDL_Rect dst{left, top, src.w, src.h};
            SDL_RenderCopy(a.ren, a.dcModeSelect.tex, &src, &dst);
        };
        draw(Background, 0, 0);
        draw(Bubble, 398, 118);
        draw(Controls, 16, 382);
        auto own = [&](int index, int left, int top) { const SDL_Rect& src = a.dcCharEdit.fr[(size_t)index]; const SDL_Rect dst{left, top, src.w, src.h}; SDL_RenderCopy(a.ren, a.dcCharEdit.tex, &src, &dst); };
        for (int row = 0; row < rowCount(a); ++row) { const int i = itemAt(a, row); const SDL_Point p = rocketAt(a, i); draw(i == selected ? YellowRocket : BlueRocket, p.x, p.y); }
        for (int row = 0; row < rowCount(a); ++row) { const int i = itemAt(a, row); const SDL_Point l = labelAt(a, i); if (i == kCharEdit) own(2, l.x, l.y); else draw(Label + i, l.x, l.y); }
        if (selected == kCharEdit) own(3, 419, 125); else draw(Description + descriptions[selected], 419, 125);
        draw(catFrame(++a.dcModeSelectCatDraws), 518, 172);
        const SDL_Point at = rocketAt(a, selected); draw(Cursor + nextCursorFrame(a), at.x - 90, at.y - 16);
    }
};

// ---------------------------------------------------------------- menu
struct MenuMode : Screen {
    // Original main menu (docs/ui_art.md). iPad class (1024x768; art = iPad HD pack: yellow tile-map background 879, 340-wide bars, cat decoration at (208,50)): items at (184,173) (264,263) (344,353) (424,443) (504,533);
    // phone class (480x320): 200x38 bars at (35,50) (75,100) (115,150) (155,200) (195,250). Bars are frames 0 (purple) / 1 (orange = selected); labels are the localized strings 0152 The Basics, 0153 Puzzle,
    // 0154 Stage Challenge, 0155 Battle, 0157 Options, centred in the bar and shrunk to fit.
    int sel = 1; const char* chosen = nullptr; bool back = false; static constexpr int N = 5; static constexpr int sid[N] = {152, 153, 154, 155, 157};
    static constexpr int pbx[N] = {35, 75, 115, 155, 195}, pby[N] = {50, 100, 150, 200, 250}, ibx[N] = {184, 264, 344, 424, 504}, iby[N] = {173, 263, 353, 443, 533};
    int music() override { return 0; }
    bool bare(const App& a) const { return !a.menuOk && !a.padOk; }
    void geom(App& a, int i, int& x, int& y, int& w, int& h) { if (a.menuPad()) { const SDL_Rect& f = a.pbtn.fr[0]; x = ibx[i]; y = iby[i]; w = f.w; h = f.h; } else { const SDL_Rect& f = a.mbtn.fr[0]; x = pbx[i]; y = pby[i]; w = f.w; h = f.h; } }
    void event(App& a, const SDL_Event& e) override {
        if (bare(a)) {
            if (e.type == SDL_KEYDOWN) {
                const auto key = e.key.keysym.sym;
                if (key == SDLK_DOWN || key == SDLK_UP) sel = sel == 1 ? 3 : 1;
                else if (key == SDLK_RETURN || key == SDLK_SPACE) choose(a);
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                SDL_RenderSetLogicalSize(a.ren, GW, GH);
                float x, y;
                ccrWindowToLogical(a.ren, e.button.x, e.button.y, &x, &y);
                if (x >= 340 && x < 684 && y >= 290 && y < 450) {
                    sel = y < 370 ? 1 : 3;
                    choose(a);
                }
            }
            return;
        }
        if (SDL_Keycode k = HdMenuMode::menuKey(e)) {
            if (k == SDLK_DOWN) sel = (sel + 1) % N; else if (k == SDLK_UP) sel = (sel + N - 1) % N; else if (k == SDLK_RETURN || k == SDLK_SPACE) choose(a); else if (k == SDLK_ESCAPE) back = true; }
        else if (e.type == SDL_MOUSEMOTION || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)) {
            int mx = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x, my = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
            SDL_RenderSetLogicalSize(a.ren, a.menuPad() ? 1024 : 480, a.menuPad() ? 768 : 320); float lx, ly; ccrWindowToLogical(a.ren, mx, my, &lx, &ly); SDL_RenderSetLogicalSize(a.ren, W, H);
            for (int i = 0; i < N; i++) { int x, y, w, h; geom(a, i, x, y, w, h); if (lx >= x && lx < x + w && ly >= y && ly < y + h) { sel = i; if (e.type == SDL_MOUSEBUTTONDOWN) choose(a); } } }
    }
    void choose(App& a) {
        if (!bare(a) && HdMenuMode::locked(a, sel)) { a.playSfx(3); return; }
        if (sel == 0 && HdMenuMode::basicsAvailable(a)) chosen = "BASICS";
        else if (sel == 1) chosen = "STAGES";
        else if (sel == 2 && challengeBoardsAvailable(a.root)) chosen = "CHALLENGE";
        else if (sel == 3) chosen = "BATTLE";
        else if (sel == 4 && OptionsMode::any(a)) chosen = "OPTIONS";
        else if (sel != 4 || !OptionsMode::setupInstead(a)) a.playSfx(0x13);
    }
    const char* next() override { if (back) { back = false; return "TITLE"; } const char* c = chosen; chosen = nullptr; return c; }
    void draw(App& a, float) override {
        if (bare(a)) {
            SDL_RenderSetLogicalSize(a.ren, GW, GH);
            SDL_SetRenderDrawColor(a.ren, 24, 24, 60, 255);
            SDL_RenderClear(a.ren);
            SDL_SetRenderDrawColor(a.ren, 66, 58, 130, 255);
            SDL_Rect selection{340, sel == 1 ? 290 : 370, 344, 80};
            SDL_RenderFillRect(a.ren, &selection);
            a.text("PUZZLE", 370, 310, 36);
            a.text("BATTLE", 370, 390, 36);
            return;
        }
        const bool pad = a.menuPad(); const int LW = pad ? 1024 : 480, LH = pad ? 768 : 320;
        SDL_RenderSetLogicalSize(a.ren, LW, LH); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        SDL_Rect bs{0, 0, LW, LH}; SDL_RenderCopy(a.ren, (pad ? a.pmbg : a.mbg).tex, nullptr, &bs);
        { Sheet& dc = pad ? a.pdeco : a.mdeco; SDL_Rect dd{pad ? 208 : 11, pad ? 50 : 3, dc.w, dc.h}; SDL_RenderCopy(a.ren, dc.tex, nullptr, &dd); }   // two-cat decoration
        Sheet& bt = pad ? a.pbtn : a.mbtn;
        for (int i = 0; i < N; i++) { int x, y, w, h; geom(a, i, x, y, w, h); const SDL_Rect& f = bt.fr[i == sel ? 1 : 0]; SDL_Rect d{x, y, f.w, f.h}; SDL_RenderCopy(a.ren, bt.tex, &f, &d);
            const std::string& t = a.str(sid[i]); int th = pad ? 38 : 22; int tw = a.textWidth(t, th); const int room = f.w - (pad ? 70 : 40); if (tw > room) { th = th * room / tw; tw = a.textWidth(t, th); } a.text(t, x + (f.w - tw) / 2, y + (f.h - th) / 2 - 1, th); }
        SDL_RenderSetLogicalSize(a.ren, W, H);
    }
};

// Touch/mouse arrow gesture of the mobile versions (Android Input::setArrowOrigin / getArrowType, read 2026-11-13/14): press on a cell sets the origin, release decides the arrow from the drag vector:
// if the squared drag distance (touch pixels) exceeds 0.25 x the float at screen-struct +0x28 (a view scale, whose value was not read; >= 1 on any device, so the threshold is about one pixel),
// |dx| > |dy| -> east (release right of the origin) or west, otherwise south (release below) or north; no movement = no arrow (puzzle: the tap deletes an arrow already on the cell).
// The port measures the distance in window pixels and uses the scale 1.0 (unverified).
struct DragGesture {
    bool on = false, touch = false; int cx = -1, cy = -1; float x0 = 0, y0 = 0; int wx0 = 0, wy0 = 0;
    bool begin(App& a, const SDL_Event& e, FieldLayout field = {}, bool phone = false) {
        phone_ = phone; canvas(a);
        ccrWindowToLogical(a.ren, e.button.x, e.button.y, &x0, &y0);
        cx = static_cast<int>(std::floor((x0 - field.left) / field.cell));
        cy = static_cast<int>(std::floor((y0 - field.top) / field.cell));
        on = cx >= 0 && cx < kCols && cy >= 0 && cy < kRows;
        touch = ccrIsTouchMouse(e);
        wx0 = e.button.x; wy0 = e.button.y; x1 = x0; y1 = y0;
        return on;
    }
    // The threshold of the original (Input::getArrowType 0x3bb.. and drawArrowInfo 0x3bdb0): 18 units, 9 from a cell at the board's edge.
    float limit() const { return cx == 0 || cx == kCols - 1 || cy == 0 || cy == kRows - 1 ? 81.0f : 324.0f; }
    float x1 = 0, y1 = 0;
    void move(App& a, const SDL_Event& e) { if (!on || e.type != SDL_MOUSEMOTION) return; canvas(a); ccrWindowToLogical(a.ren, e.motion.x, e.motion.y, &x1, &y1); }
    static int direction(float dx, float dy) { return std::fabs(dy) < std::fabs(dx) ? dx > 0 ? 3 : 1 : dy > 0 ? 0 : 2; }
    // Input::drawArrowInfo: while a finger drags, the arrows it can place lie 80 units about the cell and the one it would place is in the player's colour. mask: bit 0 down, 1 left, 2 up, 3 right.
    void draw(App& a, const FieldLayout& field, int mask, int player) const {
        const float dx = x1 - x0, dy = y1 - y0, away = dx * dx + dy * dy, least = limit(); if (!on || !mask || away <= least) return;
        const int alpha = away > least * 32 ? 255 : std::min(255, (int)((away - least) / (least * 31) * 128 + 127)), chosen = direction(dx, dy);
        Sheet* sh = a.fieldSheet(App::kSwipeImage); if (!sh || sh->fr.size() < 9) return;
        const float scale = field.cell / (a.phoneBattle || phone_ ? 70.0f : 64.0f) , art = scale * (a.androidGlow(App::kSwipeImage) ? 2.0f : 1.0f), x = field.x((float)cx + 0.5f), y = field.y((float)cy + 0.5f);
        static constexpr int sx[4] = {0, -1, 0, 1}, sy[4] = {1, 0, -1, 0}; static constexpr double turn[4] = {180, 270, 0, 90};
        SDL_SetTextureAlphaMod(sh->tex, (Uint8)alpha);
        for (int d : {2, 0, 1, 3}) if (mask >> d & 1) {
            const size_t frame = d == chosen ? (size_t)player : 4; const float w = (float)sh->sz[frame].x * art, h = (float)sh->sz[frame].y * art; const SDL_FRect dst{x + 80.0f * scale * (float)sx[d] - w / 2, y + 80.0f * scale * (float)sy[d] - h / 2, w, h};
            SDL_RenderCopyExF(a.ren, sh->tex, &sh->fr[frame], &dst, turn[d], nullptr, SDL_FLIP_NONE);
        }
        SDL_SetTextureAlphaMod(sh->tex, 255); a.fieldImage(App::kSwipeImage, 5 + player, x, y, 0, art, alpha);
    }
    bool phone_ = false;
    void canvas(App& a) const { SDL_RenderSetLogicalSize(a.ren, phone_ ? App::kPhW : GW, phone_ ? App::kPhH : GH); }
    // returns the direction (0 south, 1 west, 2 north, 3 east) or -1 for a tap
    int end(App& a, const SDL_Event& e) {
        on = false;
        float lx, ly; canvas(a);
        ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
        const float dx = lx - x0, dy = ly - y0;
        if (touch) {
            if (dx * dx + dy * dy <= limit()) return -1;
        } else {
            const float wdx = (float)(e.button.x - wx0), wdy = (float)(e.button.y - wy0);
            if (wdx * wdx + wdy * wdy <= 0.25f) return -1;
        }
        return direction(dx, dy);
    }
};

static int arrowKey(SDL_Keycode key) {
    switch (key) {
    case SDLK_s: case SDLK_DOWN: return 0;
    case SDLK_a: case SDLK_LEFT: return 1;
    case SDLK_w: case SDLK_UP: return 2;
    case SDLK_d: case SDLK_RIGHT: return 3;
    default: return -1;
    }
}

struct MouseAim {
    float x = 0, y = 0;
    bool inside = false;
    FieldLayout field;
    void update(App& app, int windowX, int windowY, FieldLayout layout = {}) {
        field = layout;
        App::playCanvas(app.ren, field);
        ccrWindowToLogical(app.ren, windowX, windowY, &x, &y);
        inside = x >= field.left && y >= field.top && x < field.x(kCols) && y < field.y(kRows);
    }
    void updateFromMouseState(App& app, FieldLayout layout = {}) {
        int wx = 0, wy = 0;
        if (!app.headless) SDL_GetMouseState(&wx, &wy);
        update(app, wx, wy, layout);
    }
    int cellX() const { return static_cast<int>((x - field.left) / field.cell); }
    int cellY() const { return static_cast<int>((y - field.top) / field.cell); }
};

struct CursorTrail {
    static constexpr int lifetime = 24;
    // 0x8c01406a passes (24-age)/24 to 0x8c013f7e, which multiplies it by
    // 64 and truncates to the trail quad's alpha; the quad itself stays fixed-size.
    static constexpr Uint8 opacityAtAge(int age) {
        if (age < 0) age = 0;
        if (age >= lifetime) return 0;
        return static_cast<Uint8>(((lifetime - age) * 64) / lifetime);
    }
    struct Sample {
        float x = 0, y = 0;
        bool visible = false;
        bool mouse = false;
    };
    std::array<Sample, lifetime> history{};
    Sample previous;
    int next = 0;

    // One ghost at the old position per moving tick (Dreamcast 0x8c0145ee).
    void tick(float x, float y, bool visible, bool mouse) {
        history[next] = previous;
        history[next].visible = previous.visible && visible && mouse == previous.mouse &&
                                (x != previous.x || y != previous.y);
        next = (next + 1) % lifetime;
        previous = {x, y, visible, mouse};
    }

    struct ProjectedPadQuad { float centerX, centerY, size; };
    static ProjectedPadQuad projectPadQuad(float x, float y, float cell) {
        constexpr float scale = 218.0f / 212.0f;   // original board floor depth 218 to cursor-trail plane depth 212
        const float size = cell * scale;
        x = GW / 2.0f + (x - GW / 2.0f) * scale;
        y = GH / 2.0f + (y - GH / 2.0f) * scale;
        return {x + size / 2.0f, y + size / 2.0f, size};
    }
    void draw(App& app, int player, float cell = CELL, bool dcProjection = false) const {
        if (!app.dcCursorTrail.tex || app.dcCursorTrail.fr.size() != 4 || !app.useDcCursors()) return;
        // The original submits the oldest task first and truncates the fade to a byte.
        for (int i = 0; i < lifetime; ++i) {
            const auto& sample = history[(next + i) % lifetime];
            if (!sample.visible) continue;
            const Uint8 opacity = opacityAtAge(lifetime - 1 - i);
            if (dcProjection && !sample.mouse) {
                const auto quad = projectPadQuad(sample.x, sample.y, cell);
                app.cursorGhost(quad.centerX, quad.centerY, player, opacity, quad.size);
            } else {
                const float half = sample.mouse ? cell / 2 : 0.0f;
                app.cursorGhost(sample.x + half, sample.y + half, player, opacity, cell);
            }
        }
    }
};

// Keyboard stand-in for the Dreamcast D-pad: the four arrow keys set the same held bits the pad words carry, so the cursor moves cell by cell exactly as
// it does for the pad (DcCursor). Without this a keyboard-only player could not move the cursor at all in the Dreamcast look (user playtest 2026-12-01).
struct KeyCursor {
    uint32_t held = 0;
    static uint32_t bit(SDL_Keycode k) { return k == SDLK_UP ? 0x10u : k == SDLK_DOWN ? 0x20u : k == SDLK_LEFT ? 0x40u : k == SDLK_RIGHT ? 0x80u : 0u; }
    // `enabled` false (the mouse is steering) leaves the keys free to place arrows at the pointer, as before.
    void event(const SDL_Event& e, bool enabled) {
        if (e.type == SDL_KEYDOWN && !e.key.repeat && enabled) held |= bit(e.key.keysym.sym);
        else if (e.type == SDL_KEYUP) held &= ~bit(e.key.keysym.sym);
        else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) held = 0;
    }
};

struct PadAim : DcCursor {
    float previousX, previousY;
    PadAim(float px = 0, float py = 0) : DcCursor{px, py}, previousX(px), previousY(py) {}
    float logicalX(float fraction = 1.0f, FieldLayout field = {}) const {
        return field.x((previousX + (x - previousX) * fraction) / kCell);
    }
    float logicalY(float fraction = 1.0f, FieldLayout field = {}) const {
        return field.y((previousY + (y - previousY) * fraction) / kCell);
    }

    // Dreamcast 1ST_READ.BIN at 0x8c014220.
    // `pad` may be null (keyboard only); `keyHeld` carries the keyboard arrows as the same D-pad bits the pad words use (0x10 up, 0x20 down, 0x40 left, 0x80 right).
    void tick(SDL_GameController* pad, uint32_t keyHeld = 0) {
        previousX = x;
        previousY = y;
        uint32_t held = keyHeld;
        int stickX = 0, stickY = 0;
        if (pad) {
            if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) held |= 0x80;
            if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) held |= 0x40;
            if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) held |= 0x20;
            if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP)) held |= 0x10;
            stickX = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) >> 8;
            stickY = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) >> 8;
        }
        DcCursor::tick(held, stickX, stickY);
    }

    void draw(App& app, int player, int ticks, float alpha, FieldLayout field = {}) const {
        app.cursorAt(logicalX(alpha, field), logicalY(alpha, field), player, ticks, false, field.scale());
    }
};

// ---------------------------------------------------------------- puzzle
struct PuzzleMode : Screen {
    static constexpr int kFailureHoldFrames = 120;
    MouseAim aim;
    CursorTrail cursorTrail;
    bool mouseCursor = false, touchInput = false;
    int failureFrames = 0;
    int clearFrames = 0;
    bool clearSaved = false;
    ccr::Tutorial tut; int tutTicks = 0, tutPrevState = 0; bool basics = false;   // The Basics (HD 1.0 PuzzleGameScreen tutorial; core/tutorial.hpp)
    void tutGo() { if (tut.enabled && tut.mode == 2) tut.trigger(true, false); }   // handleInput 0x13050-0x1316a: the Go press sets flag 1 and, in a wait-for-Go step (mode 2), starts the next step
    bool tutIntro() const { return tut.enabled && tutTicks <= 0x77; }   // `puzzlestage_endflag` (0x105154) is 0 until the stage intro ends: handleInput (0x1305a) ignores input and render (0x13590) skips the dialog until then; PuzzleStageControll ends it at counter > 0x77 (the tap shortcut, flag 4, is not wired)
    // Dreamcast stage intro (task 0x8c02c9e0, created by 0x8c02cb36): for the first 120 passes after a stage load the game shows the big "Stage NN" banner with the group plate above and the stage-name plate below (Flycast, Normal 02 after Next: shots 2423-2541, 119 frames; static quads). Go is ignored meanwhile.
    int introAge = 66;   // passes since the stage load; the headless captures start at tick 0 = pass 66 (see skyPasses)
    bool dcIntroTimerActive() const { static const bool off = getenv("CCR_NO_INTRO") != nullptr; return !off && introAge < 120 && gApp && gApp->dcLook; }
    bool skipDcIntro() { if (!dcIntroTimerActive() || introAge < 5) return false; introAge = 120; return true; }
    bool dcIntroActive() const { return dcIntroTimerActive() && gApp->dcPuzzleStart.tex && gApp->dcPuzzleCancel.tex && gApp->dcPuzzleResult.tex && gApp->dcPuzzleResult.fr.size() == 20 && gApp->dcPuzzleIntro.tex && gApp->dcPuzzleIntro.fr.size() == 11; }
    bool goBlocked() const { return dcIntroTimerActive() || (tut.enabled && ((tut.mask & 1) != 0 || tutIntro())); }   // Dreamcast phase gate is timer-based even when intro art is unavailable
    bool startRun() { if (state != 0 || goBlocked()) return false; state = 1; running = true; tutGo(); return true; }
    bool launchSoundStarted = false;
    ccr::PuzzleAudioRequests puzzleAudioRequests;
    std::array<DcRocketLid, kCols * kRows> launchLids{};
    // Original Puzzle phase 4 (0x8c02bf00): 210 ticks, or 105 with Dash.
    bool resultReady() const { return state == 2 && clearFrames > (dash ? 105 : 210); }
    int saveCompletedAge() const {
        const int framesAfterResult = clearFrames - (dash ? 105 : 210);
        return framesAfterResult * (dash ? 2 : 1);   // task 0x8c02ccc0 ages once per task pass; Puzzle Dash runs two passes per display frame
    }
    bool willClearNextFrame() const {
        if (!running || sim.saved != totalMice - 1 || sim.killed || sim.catsInRocket) return false;
        Sim preview = sim;
        preview.trace = false;
        for (int pass = 0; pass < (dash ? 2 : 1); ++pass) preview.tick();
        int alive = 0;
        for (const auto& e : preview.ents) if (e.mouse && e.alive && !e.done) ++alive;
        return preview.killed == 0 && preview.catsInRocket == 0 &&
               alive == 0 && preview.saved == totalMice;
    }
    bool arrowsLeft() const { int left = -arrowCount(); for (int n : stock) left += n; return left > 0; }   // RemainCurrsor (iPad 0x13bb8, Dreamcast 0x8c010eb6)
    void recordClear(App& a) {
        if (a.stageSet != 0) { clearSaved = a.setExtraCleared(stageKey(stages.list[cur])); return; }
        const int stage = cur % 25;
        auto lastUncleared = [&](int group) {
            if (group < 0 || group >= 4 || a.isCleared(group * 25 + stage)) return false;
            int left = 0;
            for (int k = 0; k < 25; ++k) left += !a.isCleared(group * 25 + k);
            return left == 1;
        };
        // 0x8c02bd84..bda8 tests BOTH Special and Mania before the
        // current-group check at 0x8c02bdae..bdd8. That path sets -1,
        // suppressing the otherwise pending-0 unlock roll on A/B/Start.
        const bool silent = lastUncleared(3) && lastUncleared(2);
        const bool completesGroup = lastUncleared(cur / 25);
        clearSaved = a.setCleared(cur, arrowsLeft());
        staffRoll = clearSaved && dreamcastPuzzleControls(a) && a.dcStaffRoll.tex && !silent && completesGroup;
        mobileUnlock = !basics && completesGroup && MobileUnlockMode::layout(a) ? cur / 25 : -1;   // VMU::isLastPuzzleStage of this group alone (iPad 0x18470)
    }
    bool dcCompletedReplayGroup() const {
        if (!gApp || basics || gApp->stageSet != 0 || !dreamcastPuzzleControls(*gApp)) return false;
        gApp->loadProgress();
        // 0x8c02c93e: count completed groups 0..2, then test the group at
        // that count (the ordinary sequential save reaches this with all four).
        int count = 0;
        for (int group = 0; group < 3; ++group)
            count += (gApp->clr[group] & 0x1ffffff) == 0x1ffffff;
        return (gApp->clr[count] & 0x1ffffff) == 0x1ffffff;
    }
    int mobileUnlock = -1;   // the group whose unlock screen follows the result, by either button
    void nextPuzzle() {
        if (mobileUnlock >= 0) { back = true; return; }
        if (basics && cur % 25 == 2) { if (gApp) gApp->setTutorialCleared(); back = true; return; }   // PuzzleLoop 0x1854c: the tutorial ends on stage index 2 (setTutorialCleared)
        // 0x8c02c318..c326: a completed replay group ends in mode 17 on
        // A/Start at index 24; negative pending values have no unlock text.
        if (cur % 25 == 24 && dcCompletedReplayGroup()) { rollPlain = true; rollNext = true; return; }
        if ((cur + 1) % 25 == 0 || cur + 1 >= (int)stages.list.size()) { back = true; return; }
        ++cur; reset(); if (basics) { tut.reset(-1); tutTicks = 0; tutPrevState = 0; }   // next lesson = step (lesson << 8); the lesson source on stage change is inferred, see roadmap
    }
    PadAim padAim{97.5f, 67.5f}; KeyCursor kb;   // Flycast Normal Puzzle 01 and 02: the pad cursor starts on cell (6, 4), its pointer at the cell centre
    Stages stages; int cur = 0; Sim sim; std::vector<std::pair<float, float>> prev; bool running = false; int state = 0;   // 0 planning, 1 running, 2 clear, 3 miss
    int stock[4] = {0, 0, 0, 0}; int totalMice = 0; bool back = false; DragGesture drag; int curX = 6, curY = 4; SDL_GameController* pad = nullptr;
    // Preserve the mobile input behavior; Dreamcast's FUN_8c0109b0 has distinct occupied-cell semantics and cues.
    bool putAt(int cx, int cy, int d) {
        if (dcIntroTimerActive()) return false;   // Original input gate follows the 120-pass task timer, independently of available intro art
        if (tut.enabled && ((tut.mask & 4) || tutIntro())) return false;   // handleInput: no arrow input while step flag 4 is set
        sim.removeArrow(cx, cy); bool ok = false; if (d >= 0 && used(d) < stock[d]) ok = sim.placeArrow(cx, cy, d);
        else if (d >= 0 && gApp) gApp->playSfx(19);   // 0x8c010582: no stock of that direction (or already 12 arrows) requests cue 0x13
        if (tut.enabled) { tut.f74 = true; if (ok && tut.mode == 1) { tut.t4c = -1; tut.trigger(true, false); } }
        return ok; }   // AR_PutArrowPzSp: an arrow already there is deleted first; a direction without stock places nothing
    // Dreamcast Puzzle arrow records are compacted on delete (0x8c0106a0); Battle keeps its separate indexed slots.
    void removePuzzleArrow(int cx, int cy) {
        sim.removeArrow(cx, cy);
        auto& arrows = sim.arrows;
        arrows.erase(std::remove_if(arrows.begin(), arrows.end(), [](const Arrow& arrow) { return !arrow.live; }), arrows.end());
    }
    // Dreamcast callback 0x8c0109b0: delete the arrow at the cell, and replace it only if its direction changed.
    bool putAtDreamcast(App& a, int cx, int cy, int d) {
        if (dcIntroTimerActive()) return false;
        if (tut.enabled && ((tut.mask & 4) || tutIntro())) return false;
        int oldDir = -1;
        for (const auto& arrow : sim.arrows)
            if (arrow.live && arrow.x == cx && arrow.y == cy) { oldDir = arrow.dir; break; }
        if (oldDir >= 0) {
            removePuzzleArrow(cx, cy); if (!a.gbaSound) a.playSfx(3);   // FUN_8c0106a0 shifts the later arrow records down
            if (d < 0 || oldDir == d) return true;
        }
        if (d < 0) return false;
        if (sim.coll[cy][cx] & 0xF00u) {
            a.playSfx(0);   // FUN_8c010582 checks collision mask 0xF00 before stock and requests cue 0 for blocked cells.
            return false;
        }
        bool ok = false;
        if (used(d) < stock[d] && arrowCount() < 12) ok = sim.placeArrow(cx, cy, d);
        else a.playSfx(19);   // FUN_8c010582: a valid cell with no stock (or 12 arrows) requests cue 0x13
        if (ok) {
            if (!a.gbaSound) a.playSfx(1);   // FUN_8c010582: accepted arrow (the GBA places and removes arrows without a sound)
            if (tut.enabled) { tut.f74 = true; if (tut.mode == 1) { tut.t4c = -1; tut.trigger(true, false); } }
        }
        return ok;
    }
    bool putArrowAt(App& a, int cx, int cy, int d) {
        if (dreamcastPuzzleControls(a)) return putAtDreamcast(a, cx, cy, d);
        const bool placed = putAt(cx, cy, d);
        if (placed && !a.gbaSound) a.playSfx(1);   // Preserve mobile placement cue behavior.
        return placed;
    }
    // Dreamcast Cancel (L trigger or button 0x1, handler 0x8c02bce0 -> 0x8c010b38 while the placing phase is on): removes only the newest placed arrow and requests cue 3; with none left it does nothing.
    bool undoLastArrow(App& a) {
        if (state != 0 || paused || dcIntroTimerActive()) return false;
        for (int i = (int)sim.arrows.size() - 1; i >= 0; --i) if (sim.arrows[i].live) { removePuzzleArrow(sim.arrows[i].x, sim.arrows[i].y); a.playSfx(3); return true; }
        return false; }
    // The mobile Cancel button (HUD rect 4, Android PuzzleLoop 0x33bbc flag 2): placing removes every arrow (AR_DeleteArrowPz); running restarts the stage with the arrows kept (sound 3, AR_RestartArrowPzManager).
    void mobileCancel(App& a) {
        if (paused) return;
        if (state == 0) { std::vector<std::pair<int, int>> cells; for (auto& ar : sim.arrows) if (ar.live) cells.push_back({ar.x, ar.y}); for (auto& c : cells) sim.removeArrow(c.first, c.second); }
        else if (running) { a.playSfx(3); restartRun(); }
    }
    // Both originals pause on the press and skip the game loop from that frame: Dreamcast pause controller 0x8c01a174 (cue 4 through 0x8c01203a), Android and HD 1.0
    // PA_PauseController (0x36238, 0x1f45c), whose result gates PuzzleLoop. Start never starts the run.
    void openPause(App& a) {
        drag.on = false; pauseState.pressNow(); paused = true; dcPauseAge = 0; pconf = false; pauseQuit = false; a.playSfx(4);
    }
    bool lTrigDown = false, rTrigDown = false;
    int music() override { return 9; }   // PuzzleInit: BGM_Play(0xd) = song 9
    bool load(const std::string& root, int stage) { if (basics ? !loadStages(tutorialFile(root).c_str(), stages, kMobilePuzzleSource) || stages.list.size() != 3 : !loadStageSet(root, gApp ? gApp->stageSet : 0, stages, gApp && gApp->gbaPuzzleMain())) return false; for (int i = 0; i < SDL_NumJoysticks(); ++i) if (!pad && SDL_IsGameController(i)) pad = SDL_GameControllerOpen(i); phoneArt = gApp && gApp->retPuzzleReady(); cardArt = gApp ? findCardArt(*gApp) : 0; cur = stage % (int)stages.list.size(); reset(); return true; }
    bool dcPanelDrawn = false;   // the Dreamcast bottom panel replaces the iPad arrow strip
    bool dash = false; bool paused = false, pconf = false; bool pauseQuit = false; float domePulse = 1.0f, domePulsePrev = 1.0f;   // pauseQuit: the Dreamcast pause dialog's QUIT is highlighted (RIGHT moves there, A takes it: Flycast local/quit, Stage Select 10 frames later)   // PA_IsPaused and PuzzleGameScreen[0xa21] (the pause dialog's second state)
    ccr::PuzzlePauseState pauseState;
    void restartRun() { std::vector<Arrow> keep; for (auto& ar : sim.arrows) if (ar.live) keep.push_back(ar); reset(false); for (auto& ar : keep) sim.placeArrow(ar.x, ar.y, ar.dir); }
    void reset(bool newStage = true) {
        cursorTrail = {}; staffRoll = rollNext = rollPlain = false; mobileUnlock = -1;
        launchLids = {}; clearSaved = false; launchSoundStarted = false;
        if (newStage) { introAge = (gApp && gApp->headless) ? 66 : 0; skyPasses = introAge; cursorTaskPasses = 0; }   // the sky, intro and cursor tasks are recreated with the stage; a run restart keeps them
        sim.load(stages.list[cur].st); prev.clear(); dash = false; failureFrames = 0; clearFrames = 0; if (gApp) gApp->resetEntityAnim(); running = false; state = 0; totalMice = 0;
        paused = false; pconf = false; pauseQuit = false; domePulse = domePulsePrev = 1.0f; pauseState.resume(); mousePose = 0;
        for (auto& e : sim.ents) if (e.mouse) totalMice++;
        for (int d = 0; d < 4; d++) stock[d] = stages.list[cur].stock[d];
    }
    // Dreamcast Puzzle uses the same measured floor plane as Battle (Flycast Normal Puzzle 01/02: floor quad x 136.929-594.606, y 22.604-365.861 of 640 x 480).
    FieldLayout pf(const App& a) const {
        if (dreamcastPuzzleControls(a)) return dcBattleField;
        return phonePuzzleHudAvailable(a) ? App::phoneField : FieldLayout{};
    }
    int used(int d) const { int n = 0; for (auto& a : sim.arrows) if (a.live && a.dir == d) n++; return n; }
    int arrowCount() const { int n = 0; for (const auto& arrow : sim.arrows) n += arrow.live; return n; }
    ~PuzzleMode() override { if (pad) SDL_GameControllerClose(pad); if (gApp) gApp->stopSong(); }
    bool onBackButton(App& a) override {
        if (state == 2) {
            if (!resultReady()) return true;
            if (staffRoll) { staffRoll = false; rollNext = true; }
            else back = true;
            return true;
        }
        if (state == 3) return true;
        if (paused) {
            if (dreamcastPuzzleControls(a)) a.playSfx(2);
            paused = false; pconf = false; pauseQuit = false; pauseState.resume();
            return true;
        }
        openPause(a);
        return true;
    }
    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_KEYDOWN && !e.key.repeat) touchInput = false;
        kb.event(e, !(mouseCursor && aim.inside));
        if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            drag.on = false;
            aim.inside = false;
            mouseCursor = false;
            return;
        }
        if (phoneIntro() && state == 0 && !paused) {
            int x = 0, y = 0; const bool key = e.type == SDL_KEYDOWN, button = e.type == SDL_CONTROLLERBUTTONDOWN, tap = e.type == SDL_MOUSEBUTTONDOWN && phoneArt && a.retPoint(e, x, y);
            if (float tx = 0, ty = 0; cardArt && e.type == SDL_MOUSEBUTTONDOWN && cardPoint(a, e, tx, ty) && !(cardArt == 2 ? tx < 120 && ty >= 590 : tx >= 10 && tx < 173 && ty >= 669 && ty < 711)) { skipPhoneIntro(); return; }   // anywhere but on Pause
            if ((key && e.key.keysym.sym != SDLK_p && e.key.keysym.sym != SDLK_ESCAPE) || (button && e.cbutton.button != a.padMap.pause && e.cbutton.button != SDL_CONTROLLER_BUTTON_B) || (tap && !(x < 100 && y >= 580))) { skipPhoneIntro(); return; }
        }
        if (state == 2) {
            if (!resultReady()) return;
            if (phoneArt || cardArt) { phoneResultEvent(a, e); return; }
            if (staffRoll) { const bool accept = (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.sym == SDLK_SPACE || e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_ESCAPE)) || (e.type == SDL_CONTROLLERBUTTONDOWN && (e.cbutton.button == SDL_CONTROLLER_BUTTON_A || e.cbutton.button == SDL_CONTROLLER_BUTTON_B || e.cbutton.button == SDL_CONTROLLER_BUTTON_START)) || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT); if (accept) { staffRoll = false; rollNext = true; } return; }   // pressed mask 0x0e (A, B, Start) at 0x8c02c15e queues mode 17
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                if (e.key.keysym.sym == SDLK_SPACE || e.key.keysym.sym == SDLK_RETURN) nextPuzzle();
                else if (e.key.keysym.sym == SDLK_ESCAPE) back = true;
            } else if (e.type == SDL_CONTROLLERBUTTONDOWN &&
                       (dreamcastPuzzleControls(a) || (pad &&
                        SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == e.cbutton.which))) {
                if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A ||
                    (dreamcastPuzzleControls(a) ? e.cbutton.button == SDL_CONTROLLER_BUTTON_START
                                                : e.cbutton.button == SDL_CONTROLLER_BUTTON_Y)) nextPuzzle(); // DC result handler 0x8c02c306: Start/A next, B back; Y is ignored
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B) back = true;
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                if (!a.dcPuzzleResult.tex || a.dcPuzzleResult.fr.size() < 20) { nextPuzzle(); return; }
                float x, y; SDL_RenderSetLogicalSize(a.ren, 640, 480);
                ccrWindowToLogical(a.ren, e.button.x, e.button.y, &x, &y);
                App::playCanvas(a.ren, pf(a));
                if (x >= 8 && x < 288 && y >= 366 && y < 415) nextPuzzle();
                else if (x >= 8 && x < 288 && y >= 415 && y < 470) back = true;
                else if (y >= 64 && y < 260) nextPuzzle();
            }
            return;
        }
        if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
            if (paused && dreamcastPuzzleControls(a)) {
                drag.on = false;
                if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) hudButton(a, e);
                return;   // 0x8c018546 freezes the Dreamcast task pass; only pause-menu clicks are handled
            }
            kb.held = 0;
            padAim.targetX = padAim.targetY = -1;
            aim.update(a, e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x,
                          e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y, pf(a));
            if (ccrIsTouchMouse(e)) {
                touchInput = true;
                mouseCursor = false;
                if (e.type == SDL_MOUSEBUTTONUP) aim.inside = false;
            } else {
                touchInput = false;
                mouseCursor = true;
            }
        } else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_LEAVE) aim.inside = false;
        if (e.type == SDL_KEYDOWN) { SDL_Keycode k = e.key.keysym.sym;
            if (dreamcastPuzzleControls(a) && e.key.repeat && (k == SDLK_p || k == SDLK_SPACE || paused)) return;   // Dreamcast Start/Go/Dash and pause handlers consume newly pressed bits
            if (paused) {
                if ((phoneArt || dreamcastPuzzleControls(a)) && (k == SDLK_LEFT || k == SDLK_RIGHT)) { pauseQuit = !pauseQuit; a.playSfx(0); return; }   // 0x8c01a316: Left (+1) and Right (-1) both wrap over the two items and request cue 0 on every press
                if ((k == SDLK_RETURN || k == SDLK_SPACE) && pauseQuit && (phoneArt || dreamcastPuzzleControls(a))) { a.playSfx(2); back = true; return; }   // A / Start: cue 2
                if (k == SDLK_p || k == SDLK_RETURN || k == SDLK_SPACE) { if (phoneArt || dreamcastPuzzleControls(a)) a.playSfx(2); paused = false; pconf = false; pauseQuit = false; pauseState.resume(); }   // Dreamcast: A / Start on RESUME request cue 2 (0x8c01a36a)
                else if (!dreamcastPuzzleControls(a) && (k == SDLK_ESCAPE || k == SDLK_b)) back = true; // DC 0x8c01a35e accepts only A/Start
                return;
            }
            if (k == SDLK_RETURN && !tutIntro() && tut.pressNext()) { a.playSfx(2); return; }
            if (!a.headless && arrowKey(k) >= 0) aim.updateFromMouseState(a, pf(a));
            if (!e.key.repeat && (k == SDLK_q || k == SDLK_BACKSPACE)) { if (dreamcastPuzzleControls(a)) undoLastArrow(a); else mobileCancel(a); return; }
            if (k == SDLK_SPACE) { if (state == 0) { if (startRun() && dreamcastPuzzleControls(a)) a.playSfx(2); } else if (running && !dash) { dash = true; a.playSfx(0xc); } else if (state == 2) { cur = (cur + 1) % (int)stages.list.size(); reset(); } }   /* DC Go cue 2 at 0x8c02bd04; a cleared stage leads to the next one */
            else if (k == SDLK_p) {
                if (state == 3) return;   // failure transition disables pause (Dreamcast 0x8c02be0a / mobile FUN_0002fb54)
                openPause(a);
            }
            else if (k == SDLK_r) reset(); else if (k == SDLK_ESCAPE) back = true;
            else if (k == SDLK_RIGHTBRACKET) { cur = (cur + 1) % (int)stages.list.size(); reset(); } else if (k == SDLK_LEFTBRACKET) { cur = (cur + (int)stages.list.size() - 1) % (int)stages.list.size(); reset(); }
            else if (state == 0 && !paused && !e.key.repeat && arrowKey(k) >= 0) {
                // Mouse steering: every arrow/WASD key places at the pointer, as before. Otherwise the arrow keys move the keyboard cursor (KeyCursor) and WASD place on its cell.
                if (mouseCursor && aim.inside) putArrowAt(a, aim.cellX(), aim.cellY(), arrowKey(k));
                else if (k == SDLK_w || k == SDLK_a || k == SDLK_s || k == SDLK_d) { mouseCursor = false; putArrowAt(a, curX, curY, arrowKey(k)); }
            } }
        else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && tutorialNextHit(a, e)) {}   // handleInput 0x13050: Input rect 12
        else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && hudButton(a, e)) {}   // HD 1.0 PuzzleGameScreen::handleInput: rect 3 Start (flag 1), rect 4 Cancel (flag 2)
        else if (e.type == SDL_MOUSEBUTTONDOWN && state == 0 && e.button.button == SDL_BUTTON_LEFT && !paused && skipDcIntro()) {}
        else if (e.type == SDL_MOUSEBUTTONDOWN && state == 0 && e.button.button == SDL_BUTTON_LEFT) drag.begin(a, e, pf(a));
        else if (e.type == SDL_MOUSEMOTION && drag.on) drag.move(a, e);
        else if (e.type == SDL_MOUSEBUTTONUP && state == 0 && e.button.button == SDL_BUTTON_LEFT && drag.on) { int cx = drag.cx, cy = drag.cy; int d = drag.end(a, e); putArrowAt(a, cx, cy, d); }   // a tap (d = -1) deletes the arrow on the cell
        else if (e.type == SDL_CONTROLLERDEVICEADDED && !pad) pad = SDL_GameControllerOpen(e.cdevice.which);
        else if (e.type == SDL_CONTROLLERDEVICEREMOVED && pad &&
                 SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == e.cdevice.which) {
            SDL_GameControllerClose(pad);
            pad = nullptr;
            lTrigDown = rTrigDown = false;
        }
        else if (e.type == SDL_CONTROLLERBUTTONDOWN && pad &&
                 SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == e.cbutton.which) { int b = e.cbutton.button;
            if (!paused && b == SDL_CONTROLLER_BUTTON_A && !tutIntro() && tut.pressNext()) { a.playSfx(2); return; }
            if (!paused && state == 0 && (b == SDL_CONTROLLER_BUTTON_A || b == SDL_CONTROLLER_BUTTON_START) && skipDcIntro()) {
                mouseCursor = false;
                if (b == SDL_CONTROLLER_BUTTON_A) return; // 0x8c02c9f4..ca1c: A ends the banner; Start also continues to its pause handler
            }
            if (paused) {
                if ((phoneArt || dreamcastPuzzleControls(a)) && (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT || b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) { pauseQuit = !pauseQuit; a.playSfx(0); return; }   // 0x8c01a316 (see the key path)
                if ((b == SDL_CONTROLLER_BUTTON_A || b == (gApp ? gApp->padMap.pause : 6)) && pauseQuit && (phoneArt || dreamcastPuzzleControls(a))) { a.playSfx(2); back = true; return; }
                if (b == (gApp ? gApp->padMap.pause : 6) || b == SDL_CONTROLLER_BUTTON_A) { if (phoneArt || dreamcastPuzzleControls(a)) a.playSfx(2); paused = false; pconf = false; pauseQuit = false; pauseState.resume(); }
                else if (b == SDL_CONTROLLER_BUTTON_B && !dreamcastPuzzleControls(a)) back = true; // DC pause ignores B (mask 0x0c at 0x8c01a364)
                return;
            }
            touchInput = false;
            mouseCursor = false;
            { const PadMap& pm = gApp->padMap; int d = -1; for (int k = 0; k < 4; k++) if (b == pm.arrow[k]) d = k; if (d >= 0) { if (state == 0) putArrowAt(a, curX, curY, d); }
            else if (b == pm.pause) {
                if (state == 3) return;   // failure transition disables pause (Dreamcast 0x8c02be0a / mobile FUN_0002fb54)
                openPause(a);
            } else if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) { if (dreamcastPuzzleControls(a)) undoLastArrow(a); else mobileCancel(a);
            } else if (b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) {
                if (state == 0) { if (!startRun()) return; dash = false; a.playSfx(2); }
                else if (running && !dash) { dash = true; a.playSfx(0xc); }
            } }
        }
        else if (e.type == SDL_CONTROLLERAXISMOTION && pad && e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT &&
                 SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == e.caxis.which) {
            const bool down = e.caxis.value > 16000; if (down && !lTrigDown) { if (dreamcastPuzzleControls(a)) undoLastArrow(a); else mobileCancel(a); } lTrigDown = down;
        }
        else if (e.type == SDL_CONTROLLERAXISMOTION && pad && e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT &&
                 SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == e.caxis.which) {
            const bool down = e.caxis.value > 16000, pressed = down && !rTrigDown;
            rTrigDown = down;
            if (!pressed || paused) return;
            if (state == 0) { if (!startRun()) return; dash = false; a.playSfx(2); }
            else if (running && !dash) { dash = true; a.playSfx(0xc); }
        }
    }
    // Touch rects of the puzzle screen (HD 1.0 PuzzleGameScreen::process 0x12994 -> Input::addRect(i, x0, y0, x1, y1) from layout +0x4d0 + 16 i): rect 3 (18, 88)-(160, 190) Start/Dash, rect 4 (21, 229)-(159, 275) Cancel.
    // In the placing mode, rect 3 sets input flag 1 (start) and rect 4 flag 2 (Cancel). Effects read from Android PuzzleLoop (0x33bbc): placing: flag 1 = start, flag 2 = delete all arrows; running: flag 1 = Dash, flag 2 = restart with the arrows kept.
    bool ipadPauseAvailable(const App& a) const {
        return a.hdHud68.fr.size() > 5 && a.hdPause.fr.size() > 3 && a.hdFont.tex;
    }
    bool phonePauseAvailable(App& a) const {
        return (a.phoneLayout() || !ipadPauseAvailable(a)) && a.phonePauseButton.fr.size() > 5 &&
               !a.phonePauseTitle.fr.empty() && a.phonePausePanel.fr.size() > 2 &&
               !a.str(217).empty() && !a.str(218).empty();
    }
    bool phoneArt = false;   // the iPhone Retina screens (set with the stage list); otherwise the phone layout uses Android's pictures
    int cardArt = 0;   // the stage card and clear screen of the tablet layout (1) or of Android's phone layout (2)
    int findCardArt(App& a) const {
        if (phoneArt || a.dcLook || dreamcastPuzzleControls(a)) return 0;
        const bool hand = phonePuzzleHudAvailable(a); for (int id : {0x80, 0x82, 0x84, 0x85, 0x86, 0x9e, 0x9f, 0x78}) if (!hand && !a.imgSheet(id)) return 0;
        for (int id : {0x84, 0x8d, 0x8f, 0x91, 0x92, 0x93, 0xab, 0xac}) if (hand && !a.phoneImg(id)) return 0;
        return hand ? 2 : a.hdFont.tex && a.hdString(0x1a8) ? 1 : 0;
    }
    bool cardPoint(App& a, const SDL_Event& e, float& x, float& y) const { App::playCanvas(a.ren, pf(a)); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &x, &y); return e.button.button == SDL_BUTTON_LEFT; }
    void drawCards(App& a) {
        if (!cardArt || (!phoneIntro() && !resultReady())) return;
        const bool other = a.stageSet != 0 && !basics, original = !other && cur < 100, hand = cardArt == 2; const int number = cur % 25 + 1, off = hand ? 368 : 0;   // Android's level names lie in the iPad's order, its puzzle names from record 863
        const std::string group = other ? stageGroupName(a.stageSet, cur / 25) : std::string(), title = original || basics ? std::string() : stageTitle(stages.list[(size_t)cur]);
        const int level = off + (basics ? 0x1af : 0x1ab + std::min(3, cur / 25)), name = basics ? level : hand ? 863 + cur : 0x1e8 + cur;
        const std::string* groupAt = other ? &group : nullptr; const std::string* titleAt = title.empty() ? nullptr : &title;
        const bool last = basics && cur % 25 == 2;
        if (phoneIntro()) { if (state == 0) { if (hand) a.phPuzzleCard(level, groupAt, number, name, titleAt); else a.hdPuzzleCard(level, groupAt, number, name, titleAt); } }
        else if (hand) a.phPuzzleResult(level, groupAt, number, spareArrows, basics, last, resultChoice, sparkle()); else a.hdPuzzleResult(level, groupAt, number, spareArrows, basics, last, resultChoice, sparkle());
    }
    bool phoneIntro() const { static const bool off = [] { const char* v = getenv("CCR_NO_INTRO"); return v && *v != '0'; }(); return (phoneArt || cardArt) && !off && (tut.enabled ? tutIntro() : introAge < 120); }   // PuzzleStageControll: the stage's card stays for 119 passes, or until a press after the fourth
    bool skipPhoneIntro() { if (!phoneIntro()) return false; if (tut.enabled) { if (tutTicks > 4) tutTicks = 0x77; } else if (introAge > 4) introAge = 120; return true; }
    int sparkle() const { return (cticks / 10) % 12; }
    int resultChoice = 0; bool spareArrows = false;   // the phone's result: Next or Stage Select; arrows left over at the clear ("Excellent!!")
    void chooseResult(App& a, int choice) { resultChoice = choice; a.playSfx(2); if (choice == 0) nextPuzzle(); else back = true; }
    void phoneResultEvent(App& a, const SDL_Event& e) {
        const bool last = basics && cur % 25 == 2; auto move = [&](int to) { if (!last && to != resultChoice) { resultChoice = to; a.playSfx(0); } };
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            const SDL_Keycode k = e.key.keysym.sym; touchInput = false;
            if (k == SDLK_UP) move(0); else if (k == SDLK_DOWN) move(1); else if (k == SDLK_RETURN || k == SDLK_SPACE) chooseResult(a, last ? 0 : resultChoice); else if (k == SDLK_ESCAPE) back = true;
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            const int b = e.cbutton.button; touchInput = false;
            if (b == SDL_CONTROLLER_BUTTON_DPAD_UP) move(0); else if (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN) move(1); else if (b == SDL_CONTROLLER_BUTTON_A || b == SDL_CONTROLLER_BUTTON_START) chooseResult(a, last ? 0 : resultChoice); else if (b == SDL_CONTROLLER_BUTTON_B) back = true;
        } else if (float tx = 0, ty = 0; cardArt && e.type == SDL_MOUSEBUTTONDOWN) {   // HD 1.0 handleInput: buttons of 200 x 40 (iPad: times 1.7) about their middles; a mouse click selects, a second one confirms, as in Stage Challenge
            if (!cardPoint(a, e, tx, ty)) return; const bool hand = cardArt == 2, direct = ccrIsTouchMouse(e); const float cx = hand ? 480.0f : 512.0f, hw = hand ? 200.0f : 170.0f, hh = hand ? 40.0f : 34.0f;
            auto on = [&](float cy) { return tx >= cx - hw && tx < cx + hw && ty >= cy - hh && ty < cy + hh; }; auto pick = [&](int to) { if (to != resultChoice && !direct) move(to); else chooseResult(a, to); };
            if (last) { if (on(hand ? 570.0f : 565.0f)) chooseResult(a, 0); } else if (on(hand ? 480.0f : 440.0f)) pick(0); else if (on(hand ? 570.0f : 540.0f)) pick(1);
        } else if (int x = 0, y = 0; e.type == SDL_MOUSEBUTTONDOWN && a.retPoint(e, x, y)) {   // Input::addButtonRect 10, 11 and 13: (480, 460), (480, 560) and, after the last lesson, (480, 565)
            touchInput = ccrIsTouchMouse(e); auto on = [&](int cy) { return x >= 312 && x < 648 && y >= cy - 31 && y < cy + 31; };
            if (last) { if (on(565)) chooseResult(a, 0); } else if (on(460)) chooseResult(a, 0); else if (on(560)) chooseResult(a, 1);
        }
    }
    void drawPhoneScreens(App& a) {   // everything over the board on the iPhone Retina screen
        const bool other = a.stageSet != 0 && !basics, original = !other && cur < 100; const int number = cur % 25 + 1;
        const std::string group = other ? stageGroupName(a.stageSet, cur / 25) : std::string(), title = original || basics ? std::string() : stageTitle(stages.list[(size_t)cur]);
        const App::Wide& level = a.retText(basics ? 0x1f1 : 0x1ed + std::min(3, cur / 25)); static const App::Wide none; const App::Wide& name = basics ? level : original ? a.retText(0x231 + cur) : none;   // FI_getPuzzleStageName 0x13e34: every lesson is called Tutorial (0x1f1)
        const std::string* groupAt = other ? &group : nullptr; const std::string* titleAt = title.empty() ? nullptr : &title;
        int left[4]; for (int d = 0; d < 4; ++d) left[d] = stock[d] - used(d);
        a.retPuzzleHud(left, number, !phoneIntro());
        if (phoneIntro()) a.retPuzzleIntro(level, groupAt, number, name, titleAt);
        if (resultReady()) a.retPuzzleResult(level, groupAt, number, spareArrows, basics && cur % 25 == 2, basics, touchInput ? -1 : basics && cur % 25 == 2 ? 1 : resultChoice, sparkle());
        drawFailureFocus(a);
        if (tut.enabled && tut.text >= 0 && !tutIntro() && !resultReady()) a.retTutorial(a.retText(tut.text + 0x43), tut.a70 > 0, sparkle());   // HD 1.0's lesson texts 0x1be.. are 1.1.2's 0x201..
        if (paused) { a.retFill(0, 0, App::kPhW, App::kPhH, {0, 0, 0, 0xc0}); a.retPauseBanner(359, !pauseQuit); a.retName(name, titleAt, 50, 320, 0.8f); }
        ccrResetLogicalViewport(a.ren);
    }
    bool phonePuzzleHudAvailable(const App& a) const {
        if (phoneArt) return true;
        return !a.dcLook && (a.phoneLayout() || a.hdPhud.fr.empty()) && !a.phonePuzzleHud.fr.empty();
    }
    // Fit the 480 × 320 handset UI at integer scale on the shared gameplay canvas.
    static constexpr int phoneX = App::kPhX, phoneY = App::kPhY;
    // Real draw list (Flycast frame 2390, 640 x 480): R/L panels use 128 x 128 quads at (5, 32) and (5, 160); Cancel art occupies only the top 73 texture rows.
    static constexpr SDL_Rect dcStartRect{8, 51, 202, 206};   // one extra row overlaps the L panel: the sheet's last row is half transparent and the bilinear edge left a navy hairline between the panels
    static constexpr SDL_Rect dcCancelRect{8, 256, 202, 117};
    bool dreamcastPuzzleControls(const App& a) const {
        return a.dcLook && a.dcPuzzleStart.tex && a.dcPuzzleCancel.tex;
    }
    void drawPhonePause(App& a) const { a.phPauseBanner(pconf); }
    bool hudButton(App& a, const SDL_Event& e) {
        float lx, ly; App::playCanvas(a.ren, pf(a)); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
        auto in = [&](float x0, float y0, float x1, float y1) { return lx >= x0 && lx < x1 && ly >= y0 && ly < y1; };
        const bool phone = phonePauseAvailable(a);
        auto handset = [&](int x0, int y0, int x1, int y1) {
            const float x = (lx - phoneX) / 2, y = (ly - phoneY) / 2;
            return x >= x0 && x <= x1 && y >= y0 && y <= y1;
        };
        if (phoneArt) {   // the original's Input rects 0..4 (0x12994's Retina values), with the drawn pause buttons whole
            if (paused) {
                const bool resume = in(98, 273, 408, 374), quit = in(533, 273, 882, 374);
                if (resume || quit) { a.playSfx(2); paused = false; pauseQuit = false; if (quit) back = true; else pauseState.resume(); }
                return true;
            }
            if (state == 3) return true;
            if (in(0, 580, 100, 640)) { drag.on = false; paused = true; pauseState.freeze = true; pauseQuit = false; a.playSfx(4); return true; }
            if (in(0, 0, 100, 80)) { if (state == 0) { if (startRun()) { dash = false; a.playSfx(2); } } else if (running && !dash) { dash = true; a.playSfx(0xc); } return true; }
            if (in(0, 100, 100, 160)) { mobileCancel(a); return true; }
            return false;
        }
        if (paused) {
            if (dreamcastPuzzleControls(a)) {
                if (lx >= 195.0f && lx < 475.0f && ly >= 305.0f && ly < 435.0f) {
                    paused = false; pconf = false; pauseQuit = false; pauseState.resume(); a.playSfx(2); }
                else if (lx >= 550.0f && lx < 855.0f && ly >= 305.0f && ly < 435.0f) {
                    a.playSfx(2); paused = false; pauseQuit = false; back = true; }
                return true;
            }
            const bool directTap = ccrIsTouchMouse(e);
            if (phone ? handset(33, 148, 204, 215) : in(128, 313, 403, 413)) { if (!pconf && !directTap) { pconf = true; a.playSfx(0); } else { a.playSfx(2); paused = false; pconf = false; pauseState.resume(); } }
            if (phone ? handset(265, 148, 440, 215) : in(590, 314, 881, 414)) { if (!pconf || directTap) { a.playSfx(2); paused = false; back = true; } else { pconf = false; a.playSfx(0); } }
            return true; }
        if (state == 3) return true;   // Failure ignores HUD actions; controller Start pause is handled by the event path.
        const bool dcControls = dreamcastPuzzleControls(a);
        if (dcControls && in(0, 440, 212, 768)) {
            openPause(a);
            return true;
        }
        if (phone ? handset(0, 295, 60, 320) : (!dcControls && ipadPauseAvailable(a) && in(10, 669, 173, 711))) {
            paused = true;
            pauseState.freeze = true;
            drag.on = false;
            if (phone) pconf = false;
            a.playSfx(4);
            return true;
        }
        const bool phoneHud = phonePuzzleHudAvailable(a);
        auto inRect = [&](const SDL_Rect& r) { return in(r.x, r.y, r.x + r.w, r.y + r.h); };
        if (dcControls ? inRect(dcStartRect) : phoneHud ? handset(0, 0, 56, 40) : in(18, 88, 160, 190)) { if (state == 0) { if (!startRun()) return true; dash = false; a.playSfx(2); } else if (running && !dash) { dash = true; a.playSfx(0xc); } return true; }   // PuzzleLoop: placing -> start (sound 2); running -> Dash (sound 0xc, two simulation steps per frame)
        if (dcControls ? inRect(dcCancelRect) : phoneHud ? handset(0, 39, 56, 84) : in(21, 229, 159, 275)) { if (state == 0 && dcControls) undoLastArrow(a); else mobileCancel(a); return true; }
        return false;
    }
    int cticks = 0, cursorTaskPasses = 0, skyPasses = 66;   // cursor angle advances per permitted task-server pass (0x8c0145ee); skyPasses starts 66 before headless tick 0
    int mousePose = 0;   // 0x8c019b0c stores global clock (0x8c1ae8d8) & 7 on each unpaused task pass; the Puzzle RAM dumps show the clock is not reset at stage start (2390: 1826, 2500: 1936)
    // Dreamcast pause overlay timing, from Flycast (local/pause-entry-20261201, Start held in the placing phase): the paused byte 0x8c1af155 sets on the first pass after
    // the press, the pause-menu state 0x8c01a308 starts one pass later with its counter at 0x8c1af168 stepping 2 per pass (2, 4, 6, ...), and the overlay first shows when
    // that counter reaches 6, so no overlay is drawn on the first three passes after the press. dcPauseAge counts the passes since the press.
    int dcPauseAge = 0;
    static constexpr int kDcPauseOverlayAge = 4;
    bool dcPauseOverlayVisible() const { return paused && dcPauseAge >= kDcPauseOverlayAge; }
    void tick(App& a) override {
        if (paused) ++dcPauseAge; else dcPauseAge = 0;
        static const int pauseAt = getenv("CCR_PAUSE_TICK") ? atoi(getenv("CCR_PAUSE_TICK")) : -1;
        if (pauseAt >= 0 && cticks == pauseAt) paused = true;
        if (paused && pauseState.freeze) return;   // The pause controller skips task passes (`0x8c018546`); keep even the presentation background frozen.
        puzzleAudioRequests.beginFrame();   // the original SH-4 loop resets its shared arrival counter once per outer game-loop pass, including result holds.
        a.stars.tick(false);
        cticks++;
        { static const int forceClear = getenv("CCR_FORCE_CLEAR_TICK") ? atoi(getenv("CCR_FORCE_CLEAR_TICK")) : -1; if (cticks == forceClear) { state = 2; running = false; clearFrames = 0; } }   // headless test hook, as in Stage Challenge
        cursorTaskPasses = dcPuzzleCursorNextPasses(cursorTaskPasses, dash);   // Puzzle repeats task-server passes while its Dash flag is set, including clear/failure holds (`0x8c02c376`)
        if (introAge < 120) ++introAge;
        skyPasses += dash ? 2 : 1;   // PuzzleLoop's Dash flag repeats the task server in clear/failure holds too (`0x8c02c376`)
        if (tut.enabled) { ++tutTicks; if (static const char* step = getenv("CCR_TUT_STEP"); step && tutTicks == 0x90) tut.setStep((int)strtol(step, nullptr, 0), -1);   // headless pictures of one step
            tut.process(tutTicks == 0x78, state == 1 && tutPrevState == 0); tutPrevState = state; if (tut.deleteArrows) { tut.deleteArrows = false; std::vector<std::pair<int, int>> at; for (auto& ar : sim.arrows) if (ar.live) at.push_back({ar.x, ar.y}); for (auto& c : at) sim.removeArrow(c.first, c.second); } }   // step 4 calls AR_DeleteArrowsPuzzle (0x3d03c); PuzzleStageControll 0x3c108 sets the tap flag when its counter passes 0x77 (the tap shortcut, flag 4, is not wired); RO_GoGoRocketPz 0x16f58 sets the skip flag at launch
        mousePose = (int)((a.globalTime - 1) & 7);   // the previous pass's clock: fits Flycast Puzzle 2390/2500 (RAM clock 1826/1936) and the launch frames
        if (state == 0) {
            const bool introHold = dcIntroTimerActive();   // Flycast: LEFT pressed during the intro changes nothing in RAM at frame 2560 (no cursor move)
            padAim.tick(introHold ? nullptr : pad, introHold ? 0u : kb.held);
            if (padAim.x != padAim.previousX || padAim.y != padAim.previousY) { mouseCursor = false; touchInput = false; }
            curX = padAim.cellX();
            curY = padAim.cellY();
        }
        // PuzzleLoop 0x8c02c376 repeats its task-server cycle under Dash; trail task 0x8c014054 ages once per pass.
        for (int pass = 0; pass < (dash ? 2 : 1); ++pass)
            cursorTrail.tick(mouseCursor ? aim.x : padAim.logicalX(1.0f, pf(a)), mouseCursor ? aim.y : padAim.logicalY(1.0f, pf(a)),
                             state == 0 && !touchInput && (!mouseCursor || aim.inside), mouseCursor);
        for (size_t i = 0; i < sim.ents.size() && i < prev.size(); i++) prev[i] = {sim.ents[i].x, sim.ents[i].z};
        if (state == 3) {
            if (failureFrames > kFailureHoldFrames) {
                restartRun();
                return;
            }
            if (failureFrames++ == kFailureHoldFrames) return;   // clear the task pass before rebuilding
        }
        if (state == 2 || state == 3) {
            if (state == 2) {
                if (++clearFrames == 1) { resultChoice = 0; spareArrows = arrowsLeft(); }
                if (!launchSoundStarted) {
                    launchSoundStarted = true;
                    for (int cell = 0; cell < kCols * kRows; ++cell)
                        if (stages.list[cur].st.tiles[cell] == T_Rocket) { a.playSfx(21); a.requestVibration(); }   // FUN_0003b8f0: the 1P rocket departure
                }
                for (int pass = 0; pass < (dash ? 2 : 1); ++pass)
                    for (int cell = 0; cell < kCols * kRows; ++cell)
                        if (stages.list[cur].st.tiles[cell] == T_Rocket) launchLids[cell].tick(a.globalTime, cell);
                if (a.headless && getenv("CCR_PUZZLE_CLEAR_TRACE") && resultReady() && clearFrames == (dash ? 106 : 211))
                    printf("puzzle result stage %d tick %d clear-age %d\n", cur, cticks, clearFrames);
            }
            // Keep character effects and task-finalizer audio ticking while the result holds the board.
            auto tickEffectsPass = [&] {
                sim.events.clear();
                ++sim.now;
                sim.tickEffects();
                puzzleAudioRequests.afterSimulationPass(sim.events, [&](int cue) { a.playSfx(cue); });
                a.stepCatWalk(sim);   // Dreamcast CatWalkExe advances its 24-frame phase every task pass (0x8c01170c..1730), including the clear/result hold as well as failure.
                a.stepAngles(sim, true);
            };
            tickEffectsPass();
            if (dash) tickEffectsPass();
            for (int pass = 0; pass < (dash ? 2 : 1); ++pass) domePulse = std::max(1.0f, domePulse - 0.05f);
            return;
        }
        if (!running) { if (!paused && (cticks > 31 || a.dcLook)) a.stepAngles(sim, false); return; }   // Puzzle setup phases 0x8c02baf2/0x8c02bba0 create cats via 0x8c011920; CatWalkExe advances +0.25 at 0x8c01170c with no 32-pass gate
        auto tickPuzzleSimulation = [&] {
            sim.events.clear();
            sim.tick();
            for (auto& entity : sim.ents) if (entity.mouse && !entity.walkFrameHeld) entity.walkFrame = mousePose;
            a.stepAngles(sim);
            for (const auto& ev : sim.events) if (ev.kind == Event::PuzzleRocket) domePulse = std::min(1.5f, domePulse + 0.2f);   // 0x8c01cbc8: +0.2, cap 1.5, on the rocket owner's slot; Puzzle's domes are all player 0's, so they swell together (Flycast local/dome2 232, 262)
            domePulse = std::max(1.0f, domePulse - 0.05f);   // rocket task 0x8c01c380: every pulse slot at 0x8c1af1e4+20 loses 0.05 per pass, floor 1; it runs after the mouse tasks in the pass (launch ages -9..-7 in local/star-trace/lau match only in this order)
            puzzleAudioRequests.afterSimulationPass(sim.events, [&](int cue) { a.playSfx(cue); });
        };
        domePulsePrev = domePulse;   // the draw interpolates the pulse between ticks like the entities, so it does not step on displays faster than 60 Hz
        tickPuzzleSimulation();
        if (dash) tickPuzzleSimulation();   // Dash: PuzzleLoop runs SmpColLoopInit/SmpTskExeServer/SmpColAnalyze twice per frame
        int alive = 0; for (auto& e : sim.ents) if (e.mouse && e.alive && !e.done) alive++;
        // Run phase 0x8c02bd28: all mice home is tested first (0x8c019d88), then a lost mouse (0x8c019d8e) or a cat in a rocket (0x8c011998). The cat task 0x8c0113f0 keeps its rocket
        // and hole flags apart (0x8c1864e0 +0 and +4) and only Challenge reads the hole one (0x8c0119e0, table 0x8c02aa10): the disc's own solutions to stages 79, 89, 93 and 96 drop cats in holes.
        const bool allHome = alive == 0 && sim.saved == totalMice;
        if (!allHome && (sim.killed > 0 || sim.catsInRocket > 0)) { a.playSfx(27); state = 3; running = false; paused = false; pconf = false; pauseState.resume(); } else if (allHome) { state = 2; running = false; paused = false; pconf = false; pauseState.resume(); clearFrames = 0; a.playSfx(21); a.playSfx(28); recordClear(a);
            if (a.headless && getenv("CCR_PUZZLE_CLEAR_TRACE")) printf("puzzle clear stage %d tick %d saved %d\n", cur, cticks, sim.saved);
        }
    }
    bool staffRoll = false, rollNext = false, rollPlain = false;   // Dreamcast: a clear that completed its group queues the staff roll
    const char* next() override { if (rollNext) { rollNext = false; if (gApp) gApp->nextStage = cur; return rollPlain ? "DC_STAFFROLL_PLAIN" : "DC_STAFFROLL"; } if (back) { back = false; if (basics) return "MENU"; if (gApp) gApp->nextStage = cur; static const char* const kUnlock[] = {"UNLOCK_0", "UNLOCK_1", "UNLOCK_2", "UNLOCK_3"}; return mobileUnlock >= 0 && mobileUnlock < 4 ? kUnlock[mobileUnlock] : "STAGES"; } return nullptr; }
    void drawClearResult(App& a) const {
        // 0x8c02bf00 advances phase 4 to 5; 0x8c02bf60 first draws on
        // the following task pass (live phase-5 counter 2, not 1).
        if (!resultReady() || !a.dcPuzzleResult.tex || a.dcPuzzleResult.fr.size() < 20) return;
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        auto part = [&](int frame, float x, float y) {
            const SDL_Rect& src = a.dcPuzzleResult.fr[frame];
            const SDL_FRect dst{x, y, (float)src.w, (float)src.h};
            SDL_RenderCopyF(a.ren, a.dcPuzzleResult.tex, &src, &dst);
        };
        // Original live draw packets, Normal 01 clear s00320.state:
        // 0x19bd53b banner, 0x19bd5db/67b line, 0x19bd71b controls,
        // 0x19bd7bb/85b digits, 0x19bd8fb/99b difficulty and its plate.
        part(1, 0, 125); part(2, 512, 125); part(0, 96, 142);
        const int number = cur % 25 + 1;
        part(4 + number / 10, 288, 150); part(4 + number % 10, 331, 150);
        part(19, 185, 70.5f); part(14 + std::min(3, cur / 25), 250, 75);
        if (spareArrows && a.dcPuzzleResult.fr.size() > 20) part(20, 96, 232);   // "Excellent!!" (sprite 0x8c0bd9b8)
        part(3, 32, 382);
        // 0x8c02ccf6 creates this only after a successful save. Its task
        // lasts 300 passes and draws for 40 of each 60 (0x8c02ccc0/ccd8).
        const int saveAge = saveCompletedAge();
        if (clearSaved && saveAge < 300 && saveAge % 60 < 40 && a.dcPuzzleSaved.tex && !a.dcPuzzleSaved.fr.empty()) {
            const SDL_Rect& src = a.dcPuzzleSaved.fr[0];
            const SDL_FRect dst{200, 30, (float)src.w, (float)src.h};
            SDL_RenderCopyF(a.ren, a.dcPuzzleSaved.tex, &src, &dst);
        }
        App::playCanvas(a.ren, pf(a));
    }
    int failureFocusTarget() const {
        if (sim.lastKilledMouse >= 0) return sim.lastKilledMouse;
        return sim.lastCatInRocket;
    }
    void drawFailureFocus(App& a, bool boardPass = false) const {   // boardPass: the Dreamcast ring is a board-scene model drawn under the HUD (Flycast Hard 05 2780: the HUD panels cover it)
        if (!dcFailureFocusVisible(failureFrames, dash, kFailureHoldFrames)) return;
        const int age = dcFailureFocusAge(failureFrames, dash);
        const int passes = dash ? 2 : 1;
        if (a.headless && getenv("CCR_FALL_TRACE") && boardPass) printf("ring age %d (failureFrames %d) sim.now %d\n", age, failureFrames, sim.now);
        const int target = failureFocusTarget();
        if (target < 0) return;
        const auto& entity = sim.ents[target];
        if (a.dcLook && a.useModels3d() && a.models3d.find("focus_ring")) {
            if (!boardPass) return;
            // Dreamcast focus task 0x8c02c600 (update 0x8c02c4e0: age + 1 per pass, retired at 180; draw 0x8c02c4f8): object 0x8c0bdeb0 at the killed mouse
            // (0x8c019d8e) or the cat in the rocket (0x8c011998), height 8.0, njScale(16 - 0.5 * age, 1, same) below age 30, colour (1, 0.3, 0.3) from table
            // 0x8c080528. Flycast Hard 05 stream (local/sweep3): one untextured 34-vertex strip, base intensity 0.8, outer radius 901 -> 72 px over 23 passes.
            if (const Model3D* ring = a.models3d.find("focus_ring")) {
                const float s = dcFailureFocusScale(age);
                static const float kRingRGB[3] = {0.8f, 0.24f, 0.24f};
                static const float kNoLight[3] = {0.0f, 0.0f, 0.0f};
                const FieldLayout field = pf(a);
                a.models3d.drawDcCharacter(a.ren, *ring, {field.x(entity.x / kCell), field.y(entity.z / kCell)}, {GW / 2.0f, GH / 2.0f}, field.cell / 15.0f, 0.0f, 0.0f,
                                           kNoLight, -1, 0.0f, 0, 0u, nullptr, 1.0f, 8.0f, s, kRingRGB, 0.0f);   // no character tilt: the draw routine translates and scales only
                return;
            }
        }
        a.models3d.flushBatch(a.ren);
        const FieldLayout field = pf(a);
        const float x = field.x(entity.x / kCell), y = field.y(entity.z / kCell);
        const int opacity[] = {200, 120, 60};
        float previous = 0.0f;
        for (int age = 0; age < 3 && age < failureFrames; ++age) {
            const int updates = dcFailureFocusAge(failureFrames - age, dash);
            const float scale = updates < 30 ? dcFailureFocusScale(updates) * 0.8f * 0.8f : 0.8f;
            if (scale == previous) continue;
            a.drawImage(149, 0, x, y, 0, scale, opacity[age]);
            if (a.headless && getenv("CCR_PUZZLE_FOCUS_TRACE"))
                printf("puzzle focus %a %a %a %d\n", x, y, scale, opacity[age]);
            previous = scale;
        }
    }
    // Input rect 12 (0x12c36: addButtonRect(12, AppData[0] * 0.5 = 512, layout +0x498 = 460), size = layout +8 / +0xc (200 x 40) x layout +0x10 (1.7)): (342, 426)-(682, 494); a press on it calls Tutorial::pressNext (sound 2 on accept).
    bool tutorialNextHit(App& a, const SDL_Event& e) {
        if (!tut.enabled || paused) return false;   // the pause screen covers the lesson: its buttons take the press
        if (tutIntro() && tutTicks > 8) { tutTicks = 0x77; return true; }
        float lx, ly; App::playCanvas(a.ren, pf(a)); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
        if (!phoneArt && tut.text >= 0 && handsetDialog(a)) {   // the button (270, 170) and, for a finger, the dialog with it
            const float x = (lx - phoneX) / 2, y = (ly - phoneY) / 2; const bool button = x >= 170 && x <= 370 && y >= 146 && y <= 194;
            if (!button && !(ccrIsTouchMouse(e) && tut.mode == 0 && x >= 70 && x <= 470 && y >= 10 && y <= 194)) return false;
            if (tut.pressNext()) a.playSfx(2);
            return true;
        }
        const bool inBtn = lx >= 336.0f && lx <= 740.0f && ly >= 412.0f && ly <= 516.0f;
        const bool inBox = ccrIsTouchMouse(e) && tut.text >= 0 && tut.mode == 0 && lx >= 210.0f && lx <= 875.0f && ly >= 40.0f && ly <= 516.0f;
        if (!inBtn && !inBox) return false;
        if (tut.pressNext()) a.playSfx(2); return true; }
    // PuzzleGameScreen::drawTutorialDialog (0x3d6ec): drawFrame(6, 542, 180, 650, 280), the tail image 0x9c frame 8 at (840, 390), then the wrapped text (width 620, scale 1.0) centred on y = 180 in black.
    // Unverified: the tail's scale/alpha/flags (the decompile hides the register arguments), the "Next" button (text 0x1b0, drawButton) is not drawn, and the original's gate `*DAT_000137ac != 0` is not traced.
    bool handsetDialog(App& a) const { return (phonePuzzleHudAvailable(a) || !a.hdString(tut.text)) && a.phTutorialReady(); }   // Android's own dialog with its own picture sizes
    void drawTutorialDialog(App& a) const {
        if (handsetDialog(a)) { a.phTutorial(tut.text, tut.a70 > 0, sparkle()); return; }
        const std::string* str = a.hdString(tut.text); if (!str || a.hdFontW.empty() || a.hdFont.box.size() < 92) return;
        a.drawFrame6(542, 180, 650, 280); a.imgDraw(0x9c, 8, 840.0f, 390.0f, 0, 1.0f, 255);
        std::vector<uint16_t> out; const int lines = App::wrapText(a.hdFontW, *str, out, 0x100, 620, 1.0f);
        const float lh = (float)a.hdFont.box[91].y; float ty = 180.0f - 0.5f * (float)lines * lh + 0.5f * lh;
        for (int k = 0; k < lines; k++, ty += lh) { const int a0 = out[k], len = (int)out[k + 1] - a0; std::string ln = (*str + std::string(1, (char)0)).substr(a0, std::max(0, len)); if (!ln.empty()) ln.pop_back();
            if (!ln.empty()) a.printString(ln, 542.0f, ty, 0, 0, 0, 255, 1.0f, 0, true, -1); }
        a.hdDrawButton(542.0f, 460.0f, a.hdString(0x1b0), tut.a70 > 0, sparkle()); }
    void draw(App& a, float alpha) override {
        dcPanelDrawn = false;
        const bool hasBoardTasks = failureFrames <= kFailureHoldFrames;
        App::playCanvas(a.ren, pf(a));
        // iPad clear colour is blue 0.1 (26); the Dreamcast frame's untextured background plane is (0,0,8) in every captured Puzzle result frame.
        const bool dcBackdrop = dreamcastPuzzleControls(a) && a.useModels3d();
        SDL_SetRenderDrawColor(a.ren, 0, 0, dcBackdrop ? 8 : 26, 255);
        SDL_RenderClear(a.ren);
        a.stars.draw(a);
        if (dcBackdrop) if (const Model3D* sky = a.models3d.find("sky")) {   // background sky task 0x8c01f272 / 0x8c01f2a0 (audit.md Puzzle task inventory): angles +8 / +16 / +8 per pass since the task's creation, which the Puzzle table's phases 0/1 (0x8c02baf2 / 0x8c02bba0) do when the stage loads; the Hard 05 run reads 266 passes at the frame matching tick 200, so the stage load is 66 passes before the port's tick 0
            static const int skyOff = getenv("CCR_SKY_OFFSET") ? atoi(getenv("CCR_SKY_OFFSET")) : 0; const int n = skyPasses + skyOff; const int ang[3] = {8 * n, 16 * n, 8 * n};
            const FieldLayout field = pf(a);
            a.models3d.drawDcSky(a.ren, *sky, {field.x(90.0f / 15.0f), field.y(67.5f / 15.0f)}, {GW / 2.0f, GH / 2.0f}, field.cell / 15.0f, ang, 5.0f, ModelPack::fastSky());
        }
        // The real opaque TA list shares depth across floor, walls and
        // rockets. Keep it across their separate software draw calls.
        const bool prelaunch = state == 1 && dreamcastPuzzleControls(a) && willClearNextFrame();
        const bool fieldDepth = dreamcastPuzzleControls(a) && a.useModels3d();
        if (fieldDepth) a.models3d.beginDepthScene(a.ren);
        std::optional<ModelPack::Batch> batch(std::in_place, a.models3d, a.ren);
        const int aimX = mouseCursor ? aim.cellX() : curX, aimY = mouseCursor ? aim.cellY() : curY;
        const int cursorTicks = dreamcastPuzzleControls(a) ? cursorTaskPasses : cticks;
        const bool showCursor = state == 0 && !touchInput && (!mouseCursor || aim.inside) && !dcIntroTimerActive() && !phoneIntro() && !(a.dcLook && tut.enabled && (tut.mask & 4));   // the Dreamcast pad cursor would lie over the lesson's dialog
        if (hasBoardTasks) {
            if (showCursor && ((dreamcastPuzzleControls(a) && !mouseCursor) || (sim.coll[aimY][aimX] & 0xF00))) a.queueBracket(aimX, aimY, 0, cursorTicks, dreamcastPuzzleControls(a) && (sim.coll[aimY][aimX] & 0xF00), -53);   /* pulse origin: two flyhost runs with the moves 40 frames apart give the same phase (270 deg at RAM clock 1919 = port tick 293), i.e. the counter starts 53 ticks into the stage (mod 64), not on a move */   // Flycast Puzzle 01 and 02: the pad cursor's corner bracket; on a rocket it is dimmed like Battle's (flyhost frame 2485 on the column-5 rocket: vertex colour c0717171)
            const int set = gApp ? gApp->stageSet : 0;
            a.board(stages.list[cur].st, set == 1 ? 1 : a.useModels3d() ? 2 : (cur & 3) + 2, set == 1 ? 1 : 2, pf(a));   /* Dreamcast: every group keeps the tan and pink floor (flyhost Hard/Special/Mania 01, 2026-11-24) */   // Dreamcast 3D board: the real Normal 01 and 02 both show yuka03 (tan and pink), so the floor follows the group of 25, not the stage number (other groups unverified)
            for (auto& ar : sim.arrows) if (ar.live) a.arrow(ar.x, ar.y, ar.dir, 0, ar.hits, -1, pf(a));
        }
        a.setGlow(tut.enabled && !tutIntro() && !resultReady() ? tut.a38 : 0, cticks); if (a.glowFlags & 4) { a.models3d.flushBatch(a.ren); a.glowPlate(4, 3, 7, pf(a).x(0.5f), pf(a).y(5.5f), a.fieldImageScale(pf(a))); }   // renderPuzzleHole: the lesson's hole, first column, sixth row
        if (hasBoardTasks) a.mousePoseOverride = mousePose;
        if (hasBoardTasks) a.drawFieldObjects(sim, prev, state != 2 && !paused ? alpha : 1.0f, nullptr, pf(a), dreamcastPuzzleControls(a), 0,
                                            state == 2 || prelaunch ? &launchLids : nullptr,
                                            state == 2 ? clearFrames * (dash ? 2 : 1) : -1, nullptr, state == 2 || prelaunch ? 1.0f : domePulsePrev + (domePulse - domePulsePrev) * (running ? alpha : 1.0f));   // after the clear the launch tasks (0x8c01b8a0 / 0x8c01b9a0) draw the domes without the pulse (launch ages 1-3 lose 0.4-1.3 with it)
        a.mousePoseOverride = -1;
        drawFailureFocus(a, true);   // inside the depth scene: the ring (height 8) hides the lower part of a dome and the dome's top shows through it (Flycast Normal 08 frame 2440, local/hole)
        batch.reset();
        if (fieldDepth) a.models3d.endDepthScene();
        a.flushMarkers(pf(a)); a.drawFieldSigns(sim, pf(a), dreamcastPuzzleControls(a));
        if (showCursor) {
            cursorTrail.draw(a, 0, pf(a).cell, dreamcastPuzzleControls(a));
            if (mouseCursor) a.mouseCursorAt(aim.x, aim.y, 0, cticks, pf(a).scale());
            else if (dreamcastPuzzleControls(a)) { const float fraction = paused ? 1.0f : alpha; a.drawDcBattlePadCursor(padAim.logicalX(fraction, pf(a)), padAim.logicalY(fraction, pf(a)), 0, cursorTicks); }   // same corner-anchored pad cursor as Battle; source cursor task advances on each Puzzle task pass
            else padAim.draw(a, 0, cticks, paused ? 1.0f : alpha, pf(a));
        }
        if (!a.dcLook && drag.on && state == 0 && !paused && !(tut.enabled && ((tut.mask & 4) || tutIntro())) && !(sim.coll[drag.cy][drag.cx] & 0x700)) { int mask = 0; for (int d = 0; d < 4; ++d) if (stock[d] > used(d)) mask |= 1 << d; drag.draw(a, pf(a), mask, 0); }
        if (phoneArt) { drawPhoneScreens(a); return; }
        ccrResetLogicalViewport(a.ren);   // puzzle HUD (HD 1.0 renderPuzzleHudiPad 0x137c4): image 0x5c frame 2 at (origin + 40, 690), frame 3 ten times every 64, frame 4;
        const bool dcLeft = dreamcastPuzzleControls(a) && a.dcPuzzleStage.tex;   // real draw list: the 128 x 64 "stage" quad at (5, 325) of 640 x 480, drawn here at 1.6 times that
        const bool intro = dcLeft && dcIntroActive();
        if (dcLeft && !intro) { const SDL_FRect dst{5.0f * 1.6f, 325.0f * 1.6f, 128.0f * 1.6f, 64.0f * 1.6f}; a.copyTexels(a.dcPuzzleStage.tex, a.dcPuzzleStage.w, a.dcPuzzleStage.h, 0.0f, 0.0f, a.dcPuzzleStage.w * 255.0f / 256.0f, a.dcPuzzleStage.h * 255.0f / 256.0f, dst); int n = cur % 25 + 1;
            if (a.dcPuzzleDigits.tex) {   // real draw list: 51 x 51 quads at x 38.2 and 68.2, y 375.2 of 640 x 480 (the glyphs are PUZZLECLEAR_new0..9)
                const float g = 64.0f * 255.0f / 256.0f, x0 = (n / 10) * 64.0f, x1 = (n % 10) * 64.0f; const SDL_FRect dst0f{38.2f * 1.6f, 375.2f * 1.6f, 51.2f * 1.6f, 51.2f * 1.6f}, dst1f{68.2f * 1.6f, 375.2f * 1.6f, 51.2f * 1.6f, 51.2f * 1.6f};
                a.copyTexels(a.dcPuzzleDigits.tex, a.dcPuzzleDigits.w, a.dcPuzzleDigits.h, x0, 0.0f, x0 + g, g, dst0f); a.copyTexels(a.dcPuzzleDigits.tex, a.dcPuzzleDigits.w, a.dcPuzzleDigits.h, x1, 0.0f, x1 + g, g, dst1f);
            } else { a.blit(a.hdStageNum, n / 10, 102.0f, 641.0f, 1.3f); a.blit(a.hdStageNum, n % 10, 150.0f, 641.0f, 1.3f); } }
        else if (!dcLeft && !phonePuzzleHudAvailable(a))
        { int n = cur % 25 + 1; a.blit(a.hdPhud, 1, 90.0f, 520.0f, 1.3f); a.blit(a.hdStageNum, n / 10, 70.0f, 584.0f, 1.3f); a.blit(a.hdStageNum, n % 10, 120.0f, 584.0f, 1.3f); }   // renderPuzzleHudiPad: "stage" label (0x5c frame 1) at (90, 520) and the number (image 0x84, (stage mod 25) + 1, tens at (70, 584), ones at (120, 584)), all at scale 1.3; the stage-name frame and text are not drawn yet
        if (phonePuzzleHudAvailable(a)) {
            // Android renderPuzzleHudLeft subtracts the caller's 4px inset from (30, 40).
            a.blit(a.phonePuzzleHud, 0, phoneX + 2 * 26, phoneY + 2 * 40, 2.0f); a.glowPlate(2, 4, 5, phoneX + 2 * 27, phoneY + 2 * 22); a.glowPlate(0x20, 0, 6, phoneX + 2 * 28, phoneY + 2 * 65);
            // renderPuzzleHudiPhone (Android 0x5f95c): arrow slot panel frames 2, 3 (three times, 32 apart) and 4 at x 29 from y 101, then each
            // remaining arrow direction in AR_GetArrowdataPuzzle order down, left, up, right: image 0x5f frame 0 at (24, y) scale 0.8 turned by the flags
            // 4/12/0/8 sixteenths, count text at (48, y) scale 0.6, y from 112 in steps of 36. tools/oracle/android_puzzle_hud_calls.py records these calls.
            // The plate at the panel's foot is 0x73 frame 5 at (29, 308); the "stage" label (0x67 frame 1 at 30, 257) and number (0x91 at 20 and 44, 285, scale 0.7) show while puzzlestage_endflag is 1.
            a.phImg(0x73, 5, 29, 308);
            auto phoneHudAt = [&](int frame, float y) { a.blitJoined(a.phonePuzzleHud, frame, phoneX + 2 * 29.0f, phoneY + 2 * y, 2.0f); };
            phoneHudAt(2, 101.0f);
            for (int k = 0; k < 3; k++) phoneHudAt(3, 133.0f + 32.0f * k);
            phoneHudAt(4, 229.0f);
            if (!tutIntro()) { const int n = cur % 25 + 1; a.blit(a.phonePuzzleHud, 1, phoneX + 2 * 30.0f, phoneY + 2 * 257.0f, 2.0f); a.phImg(0x91, n / 10, 20, 285, 0.7f); a.phImg(0x91, n % 10, 44, 285, 0.7f); }
            { static const int ord[4] = {0, 1, 2, 3}; float y = 112.0f;
              for (int k = 0; k < 4; k++) { const int d = ord[k], left = stock[d] - used(d); if (left <= 0) continue;
                  a.glow(1, 3, phoneX + 2 * 24.0f, phoneY + 2 * y, 0.8f); a.arrowIcon(phoneX + 2 * 24.0f, phoneY + 2 * y, d, 0, 0.8f);
                  a.phText(std::to_string(left), 48, y, 0, 0, 0, 255, 0.6f); y += 36.0f; } }
        } else if (dreamcastPuzzleControls(a)) {
            // Flycast frame 2390 draws both panels as full 128 x 128 quads at (5, 32) and (5, 160) of 640 x 480; this view is 1.6 times that.
            const SDL_FRect startQuad{8.0f, 51.2f, 204.8f, 204.8f};
            // Older exports alpha-cropped Cancel to 126 x 73; keep the original 1.6x texel scale instead of stretching it square.
            const SDL_FRect cancelQuad{8.0f, 256.0f, a.dcPuzzleCancel.w * 1.6f, a.dcPuzzleCancel.h * 1.6f};
            a.copyTexels(a.dcPuzzleStart.tex, a.dcPuzzleStart.w, a.dcPuzzleStart.h, 0.0f, 0.0f, a.dcPuzzleStart.w * 255.0f / 256.0f, a.dcPuzzleStart.h * 255.0f / 256.0f, startQuad);
            a.copyTexels(a.dcPuzzleCancel.tex, a.dcPuzzleCancel.w, a.dcPuzzleCancel.h, 0.0f, 0.0f, a.dcPuzzleCancel.w * 255.0f / 256.0f, a.dcPuzzleCancel.h * 255.0f / 256.0f, cancelQuad); a.glowPlate(2, 4, 5, 114.0f, 172.0f, 1.12f); a.glowPlate(0x20, 0, 6, 115.0f, 331.0f, 1.15f);
            // The real Puzzle screen (Flycast frame 2390, docs/dreamcast_models.md) draws the bottom panel as two 256 x 96 quads of one texture at x 130 and 386, y 372 on a 640 x 480 screen; this view is 1.6 times that.
            if (a.dcPuzzlePanel.tex) {
                
                // The two halves meet at logical x = 618, which is not a whole output pixel at most window sizes; with integer rects the software renderer
                // left a one-pixel gap there (tools/seam_check.py, user report of seams 2026-12-01). The left half runs one logical pixel under the right half.
                // Exact Flycast quads (640 x 480: x 130 and 386, y 372, 256 x 96, UV 255/256 and 95/96 of the texture), so the label and the stock icons are not stretched or blurred;
                // the overlap that hides the seam is the left half carried one logical pixel further with the same texel scale (its last column repeats).
                const SDL_FRect dst0{208.0f, 595.2f, 410.6f, 153.6f}, dst1{617.6f, 595.2f, 409.6f, 153.6f};
                a.copyTexels(a.dcPuzzlePanel.tex, a.dcPuzzlePanel.w, a.dcPuzzlePanel.h, 0.0f, 0.0f, 255.0f + 255.0f / 409.6f, 95.0f, dst0);
                a.copyTexels(a.dcPuzzlePanel.tex, a.dcPuzzlePanel.w, a.dcPuzzlePanel.h, 0.0f, 96.0f, 255.0f, 191.0f, dst1);
                dcPanelDrawn = true;
            }
        } else {
            a.blit(a.hdPhud, 0, 85.0f, 190.0f); a.glowPlate(2, 4, 5, 89.0f, 144.0f); a.glowPlate(0x20, 0, 6, 91.0f, 255.0f);
        }
        if (!phonePuzzleHudAvailable(a)) {
        if (!dcPanelDrawn) { float x = (float)OX + 40.0f; a.blit(a.hdPhud, 2, x, 690.0f); for (int k = 0; k < 10; k++) { x += 64.0f; a.blit(a.hdPhud, 3, x, 690.0f); } x += 64.0f; a.blit(a.hdPhud, 4, x, 690.0f); }
        // then the remaining arrows: AR_GetArrowdataPuzzle order down, left, up, right (drawImage flags 4 = upside down, 12, 0, 8 = quarter turns), image 0x54 frame 0 at scale 0.6, x from origin + 64 in steps of 60, y 706
        { static const int ord[4] = {0, 1, 2, 3};   // the Dreamcast direction-code order S, W, N, E: Normal 25 shows up before right, Hard 01 down before right, Mania 01 left before right, Normal 13 down, left, up (flyhost)
          float x = dcPanelDrawn ? 253.0f : (float)OX + 64.0f; const float iy = dcPanelDrawn ? 667.0f : 706.0f; const float isc = dcPanelDrawn ? 0.8f : 0.6f;   // Dreamcast: first icon quad x 142-174, y 401-433 of 640 x 480 (x1.6); the slot pitch for further arrows is not measured yet
          for (int k = 0; k < 4; k++) { int d = ord[k]; for (int n = 0; n < stock[d] - used(d); n++) { a.glow(1, 3, x, iy, dcPanelDrawn ? 0.8f : 1.0f); a.arrowIcon(x, iy, d, 0, isc); x += dcPanelDrawn ? 54.4f : 60.0f; } } }   // Dreamcast: icons 34 px apart on the 640 x 480 screen (x 142-174 and 176-208)
        }
        const std::string* levelName = !(gApp && gApp->stageSet != 0) && cur < 100 ? a.hdString(0x1ab + (cur / 25 <= 3 ? cur / 25 : 0)) : nullptr;
        // Disc-only installs have no iPad text: the Dreamcast stage record carries the title (PZSTAGE100 record +1131) and the 25-stage group order is Normal, Hard, Special, Mania (label rows 0, 1, 4, 2 of dc_puzzle_labels).
        const bool discNames = !levelName && !(gApp && gApp->stageSet != 0) && cur < 100 && cur < (int)stages.list.size() && stages.list[cur].src == 4;
        const std::string* lessonName = a.hdString(0x1af); const bool lessonPlates = basics && dcLeft, otherSet = (gApp && gApp->stageSet != 0) || lessonPlates; const std::string groupName = lessonPlates ? lessonName ? *lessonName : a.str(223) : otherSet ? stageGroupName(gApp->stageSet, cur / 25) : std::string();
        // The Dreamcast plates with another set's group name, in the BIOS font like the hint (x, y: text start in 640 x 480).
        auto dcPlateText = [&](const std::string& t, float x, float y, float px, SDL_Color c) {
            if (!a.dcBiosAnsi.tex || a.dcBiosAnsi.fr.size() != 95) { a.printString(t, x * 1.6f, y * 1.6f, c.r, c.g, c.b, 255, px / 24.0f, 0, false); return; }
            SDL_SetTextureColorMod(a.dcBiosAnsi.tex, c.r, c.g, c.b);
            for (size_t k = 0; k < t.size(); ++k) if (t[k] > 0x20 && t[k] < 0x7f) { const SDL_FRect d{(x + px / 2 * k) * 1.6f, y * 1.6f, px / 2 * 1.6f, px * 1.6f}; SDL_RenderCopyF(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[t[k] - 0x20], &d); }
            SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 255, 255, 255);
        };
        int labelRow = -1;
        if (dcLeft && otherSet && !intro && a.dcPuzzlePlate.tex) {
            const SDL_FRect plateDst{3.05f * 1.6f, 278.3f * 1.6f, 230.4f * 1.6f, 30.8f * 1.6f};
            a.copyTexels(a.dcPuzzlePlate.tex, a.dcPuzzlePlate.w, a.dcPuzzlePlate.h, 0.0f, 0.0f, 512.0f * 255.0f / 256.0f, 44.0f * 255.0f / 256.0f, plateDst);
            dcPlateText(groupName, 66.0f - 5.0f * (float)groupName.size(), 283.0f, 20.0f, {32, 32, 64, 255});
            labelRow = 0;
        }
        if (dcLeft && !otherSet && (levelName || discNames) && a.dcPuzzlePlate.tex && a.dcPuzzleLabels.tex) {   // the real list: the 512 x 64 plate texture squeezed into 230 x 45 at (3.1, 278.3) and the 256 x 32 label into 179 x 22 at (15.4, 283.5) of 640 x 480; shown at 1.6 times that
            static const char* const kinds[] = {"normal", "hard", "mania", "original", "special"};
            if (levelName) {
                std::string lower = *levelName; for (char& c : lower) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
                for (int k = 0; k < 5; ++k) if (lower.find(kinds[k]) != std::string::npos) labelRow = k;
            } else { static const int groupRow[4] = {0, 1, 4, 2}; labelRow = groupRow[cur / 25]; }
            if (labelRow >= 0 && !intro) {
                // Flycast frame 2390 (0x1a08f63, 0x1a09003): plate quad (3.05, 278.3)-(233.45, 323.1) of 640 x 480 for the 512 x 64 texture (the 44 exported rows are 44 x 0.7 = 30.8 tall), label quad (15.4, 283.5)-(194.6, 305.9).
                const SDL_FRect plateDst{3.05f * 1.6f, 278.3f * 1.6f, 230.4f * 1.6f, 30.8f * 1.6f}, labelDst{15.4f * 1.6f, 283.5f * 1.6f, 179.2f * 1.6f, 22.4f * 1.6f}; const SDL_Rect labelSrc{0, labelRow * 32, 256, 32};
                a.copyTexels(a.dcPuzzlePlate.tex, a.dcPuzzlePlate.w, a.dcPuzzlePlate.h, 0.0f, 0.0f, 512.0f * 255.0f / 256.0f, 44.0f * 255.0f / 256.0f, plateDst); a.copyTexels(a.dcPuzzleLabels.tex, a.dcPuzzleLabels.w, a.dcPuzzleLabels.h, (float)labelSrc.x, (float)labelSrc.y, labelSrc.x + 256.0f * 255.0f / 256.0f, labelSrc.y + 32.0f * 255.0f / 256.0f, labelDst);
            }
        }
        const bool plates = !phonePuzzleHudAvailable(a);   // the phone layout names the stage on its pause screen only
        if (labelRow < 0 && plates) a.drawFrame5(90, 410, 180);
        const bool dcBubble = dcLeft && a.dcPuzzlePlate.tex;   // the hint bubble reuses the plate texture at x 316-828, y 365.2-416.4 of 640 x 480 (the full 512 x 64 texture, so rows 0-43 span 35 px); the text is a separate 512 x 256 sprite at (336, 370)
        const float bubbleX = intro ? 249.0f : 336.0f, bubbleY = intro ? 338.0f : 370.0f;   // intro: plate at (229, 329) 512 x 64 1:1, text at (249, 338)
        if (dcBubble && intro) { const SDL_FRect bubble{229.0f * 1.6f, 329.0f * 1.6f, 512.0f * 1.6f, 44.0f * 1.6f}; a.copyTexels(a.dcPuzzlePlate.tex, a.dcPuzzlePlate.w, a.dcPuzzlePlate.h, 0.0f, 0.0f, 512.0f * 255.0f / 256.0f, 44.0f * 255.0f / 256.0f, bubble); }
        else if (dcBubble) { const SDL_FRect bubble{316.0f * 1.6f, 365.2f * 1.6f, 512.0f * 1.6f, 35.2f * 1.6f}; a.copyTexels(a.dcPuzzlePlate.tex, a.dcPuzzlePlate.w, a.dcPuzzlePlate.h, 0.0f, 0.0f, 512.0f * 255.0f / 256.0f, 44.0f * 255.0f / 256.0f, bubble); }   // Flycast frame 2390: the 512 x 64 plate is a 512 x 51.2 quad at (316, 365.2) of 640 x 480; the exported sheet keeps its 44 visible rows, 44 x 0.8 = 35.2
        else if (plates) a.drawFrame5(720, 650, 440);   // name frames (renderPuzzleHudiPad: drawFrame(5, 90, 410, 180) for the level name, drawFrame(5, 720, 650, 440) for the stage name); the text itself (printString, original font) is not drawn yet
        if (otherSet && plates) {
            if (labelRow < 0) a.printString(groupName, 90.0f, 410.0f, 0, 0, 0, 255, 0.8f, 0, true);
            const std::string title = lessonPlates ? groupName : stageTitle(stages.list[cur]);
            if (dcBubble) a.drawTitle(title, bubbleX * 1.6f, (bubbleY + 12.0f) * 1.6f, (intro ? 380.0f : 296.0f) * 1.6f, 24.0f * 1.6f, 2, 1, {32, 32, 64, 255}); else a.drawTitle(title, 720.0f, 650.0f, 410.0f, 1.0f, 0, 0, {0, 0, 0, 255});
        }
        if (plates && !otherSet && cur < 100) {   // printString(level name, 90, 410, black, scale 0.8, centred, v-centred) and printString(stage comment, 720, 650, scale 1.0); the y offset +10 applies only when AppData+0x664 == 5 (UTF-16 language branch). Texts T[0x1ab + (stage/25 <= 3 ? stage/25 : 0)] (getPuzzleType) and T[0x1e8 + stage] (FI_GetCommentStrP)
            const std::string* lv = a.hdString(basics ? 0x1af : 0x1ab + (cur / 25 <= 3 ? cur / 25 : 0)); if (lv && labelRow < 0) a.printString(*lv, 90.0f, 410.0f, 0, 0, 0, 255, 0.8f, 0, true);
            std::string hint; if (discNames) { hint = a.dcTitles.size() == 100 && dcBubble ? a.dcTitles[cur] : stages.list[cur].title; while (!hint.empty() && (hint.back() == ' ' || hint.back() == '\0')) hint.pop_back(); if (dcBubble) { std::string ascii = stages.list[cur].title; while (!ascii.empty() && (ascii.back() == ' ' || ascii.back() == '\0')) ascii.pop_back(); hint = a.dcTitleForUi(hint, ascii); } } else if (const std::string* hs = a.hdString(0x1e8 + cur)) hint = *hs;
            const bool biosHint = dcBubble && a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() == 95 && !hint.empty();
            if (biosHint) {   // the game draws the hint with the BIOS ANSI font, left-aligned in a 1:1 texture glyphs at (336, 370) of 640 x 480 (texture at y 368, text row 2), 12 px per character, colour (32, 32, 64); the port's layout is 1.6 times that
                SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 32, 32, 64);
                if (a.dcBiosSjis.tex) SDL_SetTextureColorMod(a.dcBiosSjis.tex, 32, 32, 64);
                int col = 0;   // 12 px columns: a full-width Shift-JIS character (Japanese titles) takes two, from the dc_bios_sjis sheet
                for (size_t k = 0; k < hint.size() && col < 59; ++k) { const unsigned char c = hint[k];
                    if ((c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xef)) {
                        if (k + 1 >= hint.size()) break;
                        const uint16_t code = (uint16_t)(c << 8 | (unsigned char)hint[++k]);
                        const auto it = std::lower_bound(a.dcSjisCodes.begin(), a.dcSjisCodes.end(), code);
                        if (a.dcBiosSjis.tex && it != a.dcSjisCodes.end() && *it == code && (size_t)(it - a.dcSjisCodes.begin()) < a.dcBiosSjis.fr.size()) {
                            const SDL_FRect d{(bubbleX + 12 * col) * 1.6f, bubbleY * 1.6f, 24 * 1.6f, 24 * 1.6f}; SDL_RenderCopyF(a.ren, a.dcBiosSjis.tex, &a.dcBiosSjis.fr[it - a.dcSjisCodes.begin()], &d); }
                        col += 2; continue; }
                    const int kcol = col++; if (c <= 0x20 || c > 0x7e) continue; const bool exactCell = a.dcBiosAnsi.fr[0].h == 24;   // the BIOS ROM atlas has 12 x 24 cells, drawn 1:1 by the game; the 2x look-alike atlas keeps its tuned rectangle
                    const SDL_FRect d = exactCell ? SDL_FRect{(bubbleX + 12 * kcol) * 1.6f, bubbleY * 1.6f, 12 * 1.6f, 24 * 1.6f} : SDL_FRect{(float)std::lround((bubbleX + 12 * kcol) * 1.6), (float)std::lround(bubbleY * 1.6), 20.0f, 39.0f};
                    SDL_RenderCopyF(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[c - 0x20], &d); }
                SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 255, 255, 255); if (a.dcBiosSjis.tex) SDL_SetTextureColorMod(a.dcBiosSjis.tex, 255, 255, 255);
            } else if (discNames) {   // no BIOS font: mixed-case 5 x 7 glyphs, left-aligned where the original draws its text, navy, heavier strokes, 18 px advance (the original's 12 px x 1.6 is 19)
                SDL_SetRenderDrawColor(a.ren, 32, 32, 64, 255);
                for (size_t k = 0; k < hint.size() && k < 59; ++k) if (const uint8_t* g = font57mixed((unsigned char)hint[k]))
                    for (int row = 0; row < 7; ++row) for (int col = 0; col < 5; ++col) if (g[row] >> (4 - col) & 1) { const SDL_Rect d{(int)std::lround(bubbleX * 1.6) + (int)k * 18 + col * 3, (int)std::lround(bubbleY * 1.6) + 4 + row * 5, 4, 5}; SDL_RenderFillRect(a.ren, &d); }
            }
            const std::string* nm = (biosHint || discNames) ? nullptr : a.hdString(basics ? 0x1af : 0x1e8 + cur); if (nm) a.printString(*nm, dcBubble ? 727.0f : 720.0f, dcBubble ? 613.0f : 650.0f, 0, 0, 0, 255, 1.0f, 0, true); }   // Dreamcast: centred in the bubble with the port's font (the original renders the string left-aligned in its own bitmap font)
        if (intro) {   // Flycast Normal 02 after Next, shots 2423-2541 (raw TA capture): plate (255.3, 69) 358.4 x 64, group label (282, 75) 256 x 32, "Stage" = left 254 texels of the 512 x 64 banner sheet at 1.5 x (161, 155.5) 384 x 96, digits 96 x 96 at x 443.5 and 503.5, y 161.5
            const SDL_Rect* fr = a.dcPuzzleResult.fr.data(); const Sheet& rs = a.dcPuzzleResult; const int number = cur % 25 + 1;
            auto quad = [&](int frame, float u0, float v0, float u1, float v1, float x, float y, float w, float h) { a.copyTexels(rs.tex, rs.w, rs.h, fr[frame].x + u0, fr[frame].y + v0, fr[frame].x + u1, fr[frame].y + v1, SDL_FRect{x * 1.6f, y * 1.6f, w * 1.6f, h * 1.6f}); };
            quad(19, 0, 0, 512.0f * 255 / 256, 64.0f * 255 / 256, 255.3f, 69.0f, 358.4f, 64.0f);
            if (otherSet) dcPlateText(groupName, 410.0f - 6.0f * (float)groupName.size(), 79.0f, 24.0f, {0, 0, 0, 255});
            else quad(14 + std::min(3, cur / 25), 0, 0, 256.0f * 255 / 256, 32.0f * 255 / 256, 282.0f, 75.0f, 256.0f, 32.0f);
            const Sheet& is = a.dcPuzzleIntro; const SDL_Rect* ifr = is.fr.data();   // raw tiles, sampled over UV 0..255/256 (banner 0..0.4961) like the PowerVR
            auto iquad = [&](int frame, float u1, float v1, float x, float y, float w, float h) { a.copyTexels(is.tex, is.w, is.h, (float)ifr[frame].x, (float)ifr[frame].y, ifr[frame].x + u1, ifr[frame].y + v1, SDL_FRect{x * 1.6f, y * 1.6f, w * 1.6f, h * 1.6f}); };
            iquad(0, 512.0f * 0.4961f, 64.0f * 255 / 256, 161.0f, 155.5f, 384.0f, 96.0f);
            iquad(1 + number / 10, 64.0f * 255 / 256, 64.0f * 255 / 256, 443.5f, 161.5f, 96.0f, 96.0f);
            iquad(1 + number % 10, 64.0f * 255 / 256, 64.0f * 255 / 256, 503.5f, 161.5f, 96.0f, 96.0f);
        }
        const bool phonePause = phonePauseAvailable(a);
        if (phonePause) a.blit(a.phonePauseButton, 5, phoneX + 58, phoneY + 616, 2.0f);
        else if (ipadPauseAvailable(a) && !dcPanelDrawn) a.blit(a.hdHud68, 5, 92.0f, 690.0f);   // the real Dreamcast Puzzle screen has no Pause plate
        if (cardArt) drawCards(a); else drawClearResult(a);
        drawFailureFocus(a);
        if (paused && dreamcastPuzzleControls(a) && a.dcPause.tex) {   // Flycast Puzzle pause frame (docs/dreamcast_models.md)
            if (dcPauseOverlayVisible()) a.drawDcPause(0.0f, -1.0f, pauseQuit);
            return;
        }
        if (tut.enabled && tut.text >= 0 && !tutIntro() && !resultReady()) drawTutorialDialog(a);
        if (paused) {   // PuzzleGameScreen::render pause branch (0x13620): black rect alpha getAlphaRect() = 0xc0, drawPauseBanner(512, 400, [0xa21]) (0x1b63c), name frame drawFrame(5, 512, 50, 320), name text at (512, 50) scale 0.8
            SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 0xc0); SDL_Rect all{0, 0, GW, GH}; SDL_RenderFillRect(a.ren, &all);
            if (phonePause) {
                drawPhonePause(a);
                a.phFrame(5, 240, 50, 320, 0, 255);   // PuzzleGameScreen::render 0x4d3ec: the stage's name, black at 0.82 (0x4d978)
                const std::string* nm = !otherSet && cur < 100 ? a.hdString(0x1e8 + cur) : nullptr; const std::string name = nm ? *nm : stageTitle(stages.list[cur]);
                if (nm) a.printString(name, 480.0f, 100.0f, 0, 0, 0, 255, 1.0f, 0, true);
                else a.drawTitle(name, 480.0f, 100.0f, 580.0f, 1.0f, 0, 0, {0, 0, 0, 255});
                return;
            }
            a.drawIpadPauseBanner(pconf);
            a.drawFrame5(512, 50, 320);
            if (otherSet) a.drawTitle(stageTitle(stages.list[cur]), 512.0f, 50.0f, 290.0f, 0.8f, 0, 0, {0, 0, 0, 255});
            if (!(gApp && gApp->stageSet != 0) && cur < 100) { const std::string* nm = a.hdString(0x1e8 + cur); if (nm) a.printString(*nm, 512.0f, 50.0f, 0, 0, 0, 255, 0.8f, 0, true); }
        }
        ccrResetLogicalViewport(a.ren);
    }
};

// The board once a battle or a Challenge stage is decided. The game flag is off, but the task server goes on (iPad FourBattleLoop 0x1c2b8, ChallengeLoop 0x362d8; Dreamcast 0x8c0196d2, 0x8c01148a): mice, cats
// and arrows keep moving, and nothing counts, pulses or sounds any more. RO_Rocket4Exe (iPad 0x176b4, Dreamcast 0x8c01bb6a) opens the domes of whoever is alone in front; the others stay shut.
// They run in a copy with its own random numbers, so the match, its random stream and an online game never notice.
struct BoardAfter {
    bool on = false; Sim sim; std::vector<std::pair<float, float>> prev; float puku[4] = {1, 1, 1, 1}; uint32_t lcg = 1;
    std::array<DcRocketLid, kCols * kRows> lids{};
    void startFrom(const Sim& from, const std::vector<std::pair<float, float>>& before, const float* pulses, uint32_t seed) {
        on = true; sim = from; sim.trace = false; sim.events.clear(); prev = before; if (pulses) std::copy(pulses, pulses + 4, puku); lcg = seed; for (auto& lid : lids) lid.parked = true;
    }
    bool launch(const Sim& from, int winner, bool sides) {   // the winner's dome, or both domes of the winning side
        if (winner < 0) return false; bool any = false;
        for (int p = 0; p < 4; ++p) if ((sides ? (p & 1) : p) == winner && (from.coll[from.rocketPos[p][1]][from.rocketPos[p][0]] & kRocket)) { lids[(size_t)(from.rocketPos[p][1] * kCols + from.rocketPos[p][0])].parked = false; any = true; }
        return any;
    }
    void tickBoard(App& a) {
        uint32_t& n = lcg; if (sim.rnd) sim.rnd = [&n] { n = n * 1103515245u + 12345u; return (float)((n >> 16) & 0x7fff) / 32768.0f; };
        prev.resize(sim.ents.size()); for (size_t i = 0; i < sim.ents.size(); ++i) prev[i] = {sim.ents[i].x, sim.ents[i].z};
        for (float& q : puku) q = std::max(1.0f, q - 0.05f);
        for (auto& ar : sim.arrows) if (ar.live && ar.ttl > 0 && --ar.ttl == 0) { ar.live = false; sim.refreshCell(ar.x, ar.y); }
        sim.tickSigns(); sim.events.clear(); sim.tick(); sim.freedMice.clear(); a.stepAngles(sim);
        for (int c = 0; c < kCols * kRows; ++c) if (!lids[(size_t)c].parked) lids[(size_t)c].tick(a.globalTime, c);
    }
};

// ---------------------------------------------------------------- Stage Challenge (puzzle-based types 0 to 2; core/challenge.hpp, verified against the original's ChallengeLoop)
struct ChallengeMode : Screen {
    std::array<DcRocketLid, kCols * kRows> launchLids{}; int launchAge_ = -1;   // clear sequence of the solo puzzle types: the rocket launches during Success (210 frames) like Puzzle's 211-frame clear
    PuzzleAudioRequests challengeAudio; float domePulse = 1.0f, domePulsePrev = 1.0f;   // solo Challenge shares Puzzle's rocket task 0x8c01c380 (dome pulse) and its mouse/cat arrival cues 6 and 7
    Stages stages; int cur = 0; ChallengeGame game; ChallengeBattleGame bgame; bool battle = false; MouseAim aim; DragGesture drag; bool mouseCursor = false, touchInput = false, pauseQuit = false, back = false, nextStageRequested = false, finalChallengeComplete = false, chaoRollQueued = false, mobileUnlock = false, rollNext = false; int lastDir = 0, cticks = 0, musicTicks_ = 0; bool challengeMusicStarted_ = false, introCuePending_ = false, saved_ = false, newBest = false; int bestSeconds = 0;
    std::vector<std::pair<float, float>> prev; BoardAfter after;
    SDL_GameController* controller = nullptr;
    std::function<void(int)> sfx;
    PadAim padAim{5.5f * kCell, 3.5f * kCell}; KeyCursor kb;

    ~ChallengeMode() override {
        if (controller) SDL_GameControllerClose(controller);
        if (gApp) gApp->stopSong();
    }
    void openController(int device) {
        if (!controller && SDL_IsGameController(device)) controller = SDL_GameControllerOpen(device);
    }
    // Dreamcast layout (Flycast Challenge A1): the same measured floor plane as Battle and Puzzle, and the Battle task's left column (strip, clock, nine-rocket time gauge).
    bool paused = false;   // P key (the original's START) or CCR_PAUSE_TICK in headless tests
    bool fromStageSelect = false;
    int ipadHold = 0;   // ChallengeGameScreen state 0x39 (process 0x38364): after the texture load (0x38; skipped here as SDL has the sheets, as on the Players screen) the screen draws nothing while +0xa1c falls from 500000 by the frame time; the game is set up on entering 0x3a (CoreInit, ChallengeInit, LevelSelect)
    // iPad (HD 1.0) presentation of the Mobile look: ChallengeGameScreen::render / handleInput (0x38794 / 0x384d4) and the ChallengeLoop render nodes (App::hdStartChallenge ...)
    int resultChoice = 0; bool pconf = false;   // getData(0) on the clear and failure panels; ChallengeGameScreen +0xa20 (the pause banner's confirm state)
    bool ipad(App& a) const { return !(a.phoneLayout() && phone(a)) && !a.dcLook && !dcLayout(a) && a.imgSheet(0x68) && a.imgSheet(0x9e) && a.imgSheet(0x80) && a.hdPause.tex && a.hdFont.tex; }
    // Android phone layout (480 x 320 drawn at 2x, centred like the Puzzle phone HUD): render node 0x2fe58 and DrawTimeWatch's node 0x1c934, traced with tools/oracle/android_challenge_hud_calls.py
    static constexpr int kPhoneX = App::kPhX, kPhoneY = App::kPhY;
    bool phone(App& a) const { return phoneRet(a) || (!a.dcLook && !dcLayout(a) && a.phoneImg(0x73) && a.phoneImg(0x7e) && a.phoneImg(0x6a) && a.phoneImg(0x74)); }
    bool phoneRet(App& a) const { return !dcLayout(a) && a.retChallengeReady(); }
    void drawPhone(App& a) {
        if (phoneRet(a)) {
            const int type = hudType(), ph = phase(), pick = touchInput ? -1 : 0;
            a.retChallengeHud(type, type == 3 ? (battle ? bgame.playerScore() : 0) : type == 5 ? bgame.finalScore(0) : type == 4 ? bgame.ownTeam() : 0, type == 5 ? bgame.finalScore(1) : type == 4 ? bgame.enemyTeam() : 0, (remainingTicks() + 59) / 60);
            if (ph == ChallengeGame::Intro) a.retChallengeStart(cur);
            else if (ph == ChallengeGame::Result) a.retChallengeClear(cur, battle ? bgame.clearSeconds() : game.clearSeconds(), (int)resultTotal - bestSeconds, pick < 0 ? pick : resultChoice, sparkle());
            else if (ph == ChallengeGame::Failure && failurePanelShown()) a.retChallengeFailed(cur, pick < 0 ? pick : failureChoice, sparkle());
            if (paused) { a.retChallengePause(cur, !pauseQuit); }
            return;
        }
        auto img = [&](int id, int frame, float x, float y, float scale = 1.0f) { if (Sheet* sh = a.phoneImg(id)) a.blitJoined(*sh, frame, kPhoneX + 2.0f * x, kPhoneY + 2.0f * y, 2.0f * scale); };
        img(0x73, 1, 30, 8);
        for (int k = 0; k < 9; ++k) img(0x73, 2, 30, 24.0f + 32.0f * k);
        img(0x73, 3, 30, 304); img(0x73, 0, 25, 34); img(0x73, 5, 29, 296);
        auto digits = [&](int v, float y) { v = std::clamp(v, 0, 999); img(0x6a, v / 100, 13, y); img(0x6a, v / 10 % 10, 30, y); img(0x6a, v % 10, 47, y); };
        const int type = hudType();
        if (type == 3) { img(0x7e, 1, 30, 100); digits(battle ? bgame.playerScore() : 0, 94); }
        else if (type == 4 || type == 5) {
            const int s0 = type == 5 ? bgame.finalScore(0) : bgame.ownTeam(), s1 = type == 5 ? bgame.finalScore(1) : bgame.enemyTeam();
            img(0x7e, 2, 30, 90); digits(s0, 96); img(0x7e, 0, 30, 146); digits(s1, 154);
        }
        // clock: TI_GetGameBCDTime (rounded up to the second) as minute, tens, ones of image 0x74 at layout (+0xf4, +0xf8) = (21, 32), step +0xfc = 8, colon (frame 10) after the minute, scale 0.8; the phone (device type 0) draws no gauge
        const int sec = (remainingTicks() + 59) / 60;
        img(0x74, std::min(9, sec / 60), 21, 32, 0.8f); img(0x74, 10, 29, 32, 0.8f); img(0x74, sec % 60 / 10, 33, 32, 0.8f); img(0x74, sec % 10, 41, 32, 0.8f);
        const int ph = phase();   // ChallengeLoop's panel nodes 0x1f49c (intro) and 0x20294 (failure), and the clear panel 0x1fd44
        if (ph == ChallengeGame::Intro) a.phStartChallenge(cur);
        else if (ph == ChallengeGame::Result) a.phChallengeClear(cur, battle ? bgame.clearSeconds() : game.clearSeconds(), (int)resultTotal - bestSeconds, resultChoice, sparkle());
        else if (ph == ChallengeGame::Failure && failurePanelShown()) a.phChallengeFailed(cur, failureChoice, sparkle());
        if (paused) {   // ChallengeGameScreen::render (0x2f95c), paused: shade, pause banner, name plate drawFrame(5, 240, 50, 320) and the stage type's title, black at 0.8
            static const int title[6] = {769, 772, 775, 777, 780, 783};
            a.phShade(); a.phPauseBanner(pconf); a.phFrame(5, 240, 50, 320, 0, 255);
            a.phRec(title[cur == 24 ? 5 : cur % 5], 240, 50, 0, 0, 0, 255, 0.8f);
        }
    }
    int hudType() const { return battle ? bgame.type : game.type; }   // GetChallengeType: stage % 5, 5 for the last stage
    int remainingTicks() const { return std::max(0, !battle ? ChallengeGame::kLimitTicks - game.playTick : bgame.type == 5 ? bgame.limitTicks() - bgame.game.clock : ChallengeBattleGame::kLimitTicks - bgame.playTick); }
    int phaseCounter() const { return battle ? bgame.phaseFrame : game.phaseFrame; }
    // ChallengeLoop phase 6 (0x36252): a solo stage (types 0-2) that fails with time left shows the panel only after 0x77 frames; input is read once the counter passes 0x3c
    bool failurePanelShown() const { return battle || remainingTicks() == 0 || phaseCounter() > 0x77; }
    bool failureInputOpen() const { return failurePanelShown() && phaseCounter() > 0x3c; }
    int sparkle() const { return (cticks / 10) % 12; }   // Render::process: the 0x9f frame steps every 166,666.67 microseconds (10 frames at 60 Hz) through 12
    static bool inButton(App& a, float lx, float ly, float cx, float cy) { const float hw = a.layF(8) * a.layF(0x10) * 0.5f, hh = a.layF(0xc) * a.layF(0x10) * 0.5f; return lx >= cx - hw && lx < cx + hw && ly >= cy - hh && ly < cy + hh; }   // Input::addButtonRect: layout +8 x +0xc scaled by +0x10, centred
    void pickResult(App& a, int idx, bool direct = false) {   // handleInput phase 5: a tap selects (sound 0); a tap on the selected button confirms (sound 2): Next (flag 4) or Stage Select (flag 2)
        if (idx != resultChoice && !direct) { resultChoice = idx; a.playSfx(0); return; }
        resultChoice = idx;
        a.playSfx(2);
        if (idx == 0) nextStageRequested = true; else { a.nextStage = cur; fromStageSelect = true; back = true; }
    }
    void pickFailure(App& a, int idx, bool direct = false) {   // handleInput phase 6: Try again (flag 8) or Stage Select (flag 2)
        if (idx != failureChoice && !direct) { failureChoice = idx; a.playSfx(0); return; }
        failureChoice = idx;
        finishFailure(a);
    }
    bool ipadEvent(App& a, const SDL_Event& e) {
        const int ph = phase();
        float lx = 0, ly = 0; const bool click = e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT;
        const bool direct = click && ccrIsTouchMouse(e);
        if (click) { App::playCanvas(a.ren, pf(a)); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly); }
        const bool key = e.type == SDL_KEYDOWN && !e.key.repeat; const SDL_Keycode k = key ? e.key.keysym.sym : 0;
        const bool move = key && (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT), ok = key && (k == SDLK_RETURN || k == SDLK_SPACE);
        if (ph == ChallengeGame::Result) {
            if (click) { if (inButton(a, lx, ly, a.layF(0x718), a.layF(0x71c))) pickResult(a, 0, direct); else if (inButton(a, lx, ly, a.layF(0x720), a.layF(0x724))) pickResult(a, 1, direct); }
            else if (move) pickResult(a, resultChoice ^ 1);
            else if (ok) { resultChoice = std::clamp(resultChoice, 0, 1); pickResult(a, resultChoice); }
            else if (key && k == SDLK_ESCAPE) { a.playSfx(2); a.nextStage = cur; fromStageSelect = true; back = true; }
            return click || key;
        }
        if (ph == ChallengeGame::Failure) {
            if (!failureInputOpen()) return click || key;
            if (click) { if (inButton(a, lx, ly, a.layF(0x6cc), a.layF(0x6d0))) pickFailure(a, 0, direct); else if (inButton(a, lx, ly, a.layF(0x6d4), a.layF(0x6d8))) pickFailure(a, 1, direct); }
            else if (move) pickFailure(a, failureChoice ^ 1);
            else if (ok) { failureChoice = std::clamp(failureChoice, 0, 1); finishFailure(a); }
            else if (key && k == SDLK_ESCAPE) { failureChoice = 1; finishFailure(a); }
            return click || key;
        }
        if (paused && (click || key)) {   // pause rects 1 (124, 314)-(392, 412) and 2 (614, 320)-(878, 414) (layout +0x63c..+0x658), as Puzzle's
            auto in = [&](int o) { return lx >= a.layF(o) && lx < a.layF(o + 8) && ly >= a.layF(o + 4) && ly < a.layF(o + 12); };
            const bool first = (click && in(0x63c)) || (key && (k == SDLK_p || k == SDLK_RETURN || k == SDLK_SPACE)), second = (click && in(0x64c)) || (key && k == SDLK_ESCAPE);
            if (first) { if (!pconf && !direct) { pconf = true; a.playSfx(0); } else { a.playSfx(2); paused = false; pconf = false; } }
            else if (second) { if (!pconf || direct) { a.playSfx(2); paused = false; if (fromStageSelect) a.nextStage = cur; back = true; } else { pconf = false; a.playSfx(0); } }
            return true;
        }
        if (click && ph == ChallengeGame::Play && lx >= a.layF(0x62c) && lx < a.layF(0x634) && ly >= a.layF(0x630) && ly < a.layF(0x638)) {   // rect 0: the pause button (image 0x68 frame 5); setData(0xb) and sound 4
            drag.on = false; paused = true; pconf = false; a.playSfx(4); return true; }
        return false;
    }
    bool phoneEvent(App& a, const SDL_Event& e) {   // ChallengeGameScreen::handleInput (Android 0x2f5cc) with the rects process 0x302e8 registers from dataPhone (inclusive): 0 pause (0,275)-(60,320), 1 Resume (33,148)-(204,215), 2 Quit (265,148)-(440,215); buttons 200 x 40 centred: 0xe/0xf failure (240,200)/(240,245), 0x10/0x11 clear (240,246)/(240,291)
        const int ph = phase(); const bool art = phoneRet(a);   // the iPhone Retina screens have areas of their own (960 x 640, here halved)
        if (e.type == SDL_KEYDOWN) touchInput = false; else if (e.type == SDL_MOUSEBUTTONDOWN && art) touchInput = ccrIsTouchMouse(e);
        float x = -1, y = -1; const bool click = e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT;
        const bool direct = click && (art || ccrIsTouchMouse(e));
        if (click) { float lx, ly; App::playCanvas(a.ren, pf(a)); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly); x = (lx - kPhoneX) / 2; y = (ly - kPhoneY) / 2; }
        const bool key = e.type == SDL_KEYDOWN && !e.key.repeat; const SDL_Keycode k = key ? e.key.keysym.sym : 0;
        const bool move = key && (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT), ok = key && (k == SDLK_RETURN || k == SDLK_SPACE);
        auto rect = [&](float x0, float y0, float x1, float y1) { return click && x >= x0 && x <= x1 && y >= y0 && y <= y1; };
        auto button = [&](float cx, float cy) { return (art ? rect(cx - 84, cy - 15.5f, cx + 84, cy + 15.5f) : rect(cx - 100, cy - 20, cx + 100, cy + 20)); };
        if (ph == ChallengeGame::Result) {
            if (button(240, art ? 235.0f : 246.0f)) pickResult(a, 0, direct); else if (button(240, art ? 282.5f : 291.0f)) pickResult(a, 1, direct);
            else if (move) pickResult(a, resultChoice ^ 1);
            else if (ok) { resultChoice = std::clamp(resultChoice, 0, 1); pickResult(a, resultChoice); }
            else if (key && k == SDLK_ESCAPE) { a.playSfx(2); a.nextStage = cur; fromStageSelect = true; back = true; }
            return click || key;
        }
        if (ph == ChallengeGame::Failure) {
            if (!failureInputOpen()) return click || key;
            if (button(240, 200)) pickFailure(a, 0, direct); else if (button(240, art ? 260.0f : 245.0f)) pickFailure(a, 1, direct);
            else if (move) pickFailure(a, failureChoice ^ 1);
            else if (ok) { failureChoice = std::clamp(failureChoice, 0, 1); finishFailure(a); }
            else if (key && k == SDLK_ESCAPE) { failureChoice = 1; finishFailure(a); }
            return click || key;
        }
        if (paused && art && (click || key)) {
            if (key && (k == SDLK_LEFT || k == SDLK_RIGHT)) { pauseQuit = !pauseQuit; a.playSfx(0); return true; }
            const bool resume = rect(33, 148, 204, 215) || (key && k == SDLK_p) || (ok && !pauseQuit), quit = rect(265, 148, 440, 215) || (key && k == SDLK_ESCAPE) || (ok && pauseQuit);
            if (resume || quit) { a.playSfx(2); paused = pauseQuit = false; if (quit) { if (fromStageSelect) a.nextStage = cur; back = true; } }
            return true;
        }
        if (paused && (click || key)) {
            const bool first = rect(33, 148, 204, 215) || (key && (k == SDLK_p || k == SDLK_RETURN || k == SDLK_SPACE)), second = rect(265, 148, 440, 215) || (key && k == SDLK_ESCAPE);
            if (first) { if (!pconf && !direct) { pconf = true; a.playSfx(0); } else { a.playSfx(2); paused = false; pconf = false; } }
            else if (second) { if (!pconf || direct) { a.playSfx(2); paused = false; if (fromStageSelect) a.nextStage = cur; back = true; } else { pconf = false; a.playSfx(0); } }
            return true;
        }
        if (ph == ChallengeGame::Play && rect(0, 275, 60, 320)) { drag.on = false; paused = true; pconf = pauseQuit = false; a.playSfx(4); return true; }   // setData(0xb), sound 4
        return false;
    }
    int failureChoice = 0, failureFocusAge = 0, mousePose = 0;
    uint64_t previousTotal = 0, resultTotal = 0;
    bool dcLayout(App& a) const { return a.useModels3d() && a.useDcBattleHud(); }
    FieldLayout pf(App& a) const {
        if (dcLayout(a)) return dcBattleField;
        return !ipad(a) && phone(a) ? App::phoneField : FieldLayout{};
    }
    static const int* rocketPartnerLids(bool teamBattle) {
        static constexpr int solo[4] = {2, -1, -1, -1};
        static constexpr int team[4] = {2, 3, 0, 1};
        return teamBattle ? team : solo;
    }
    // progress file: u32 cleared mask (Data +8), then 25 u32 best times in seconds (0 = none), like Data::clearChallenge
    struct Save { uint32_t mask = 0, best[25] = {}; };
    static Save loadSave(const std::string& path) { Save s; if (FILE* f = fopen(path.c_str(), "rb")) { if (fread(&s, sizeof s, 1, f) != 1) s = Save(); fclose(f); } return s; }
    void logResult(App& a) { char b[160]; snprintf(b, sizeof b, "challenge stage %d: cleared in %d s", cur + 1, battle ? bgame.clearSeconds() : game.clearSeconds()); a.log.write(1, b); }
    void saveResult(App& a) { logResult(a);   // Data::clearChallenge: mark the stage cleared, keep the smaller non-zero time
        Save s = (a.testRun && a.challengeMaskLoaded) ? Save{a.challengeMask} : loadSave(a.challengeSavePath()); previousTotal = 0; for (uint32_t seconds : s.best) previousTotal += seconds; const int t = battle ? bgame.clearSeconds() : game.clearSeconds(); newBest = s.best[cur] == 0 || (uint32_t)t < s.best[cur];
        const bool wasComplete = (s.mask & 0x1ffffff) == 0x1ffffff;
        const bool firstTime = !(s.mask >> cur & 1);
        s.mask |= 1u << cur; if (newBest) s.best[cur] = (uint32_t)t; bestSeconds = (int)s.best[cur]; resultTotal = 0; for (uint32_t seconds : s.best) resultTotal += seconds;
        finalChallengeComplete = cur == 24 && (s.mask & 0x1ffffff) == 0x1ffffff;
        chaoRollQueued = a.dcLook && a.dcStaffRoll.tex && cur == 24 && !wasComplete; // 0x8c02aa7a..aa8c tests the pre-save mask: 1 for first clear, -1 for repeat
        mobileUnlock = cur == 24 && firstTime && MobileUnlockMode::layout(a);   // Data::clearChallenge returns "first clear"; ChallengeLoop raises the flag on stage index 0x18 (iPad 0x3614a)
        if (a.testRun) { a.challengeMask = s.mask; a.challengeMaskLoaded = true; }
        else {
            std::vector<uint8_t> data(sizeof s); memcpy(data.data(), &s, sizeof s);
            if (writeFileAtomic(a.challengeSavePath(), data)) { a.challengeMask = s.mask; a.challengeMaskLoaded = true; }
            else a.log.write(1, "could not save Stage Challenge records");
        }
    }
    static bool available(const std::string& root) { return challengeBoardsAvailable(root); }
    bool load(const std::string& root, int stage) { if (!loadChallengeBoards(root, stages) || stages.list.empty()) return false;
        for (int i = 0; i < SDL_NumJoysticks(); ++i) openController(i);
        begin(stage); return true; }
    void begin(int stage) { if (gApp) gApp->resetEntityAnim(); domePulse = domePulsePrev = 1.0f; launchLids = {}; launchAge_ = -1; after = {}; paused = false; pconf = false; resultChoice = 0; introCuePending_ = false; finalChallengeComplete = false; chaoRollQueued = mobileUnlock = false; rollNext = false; padAim = PadAim{5.5f * kCell, 3.5f * kCell}; { float hx, hy; if (const char* pc = getenv("CCR_PAD_AIM"); pc && sscanf(pc, "%f,%f", &hx, &hy) == 2) padAim = PadAim{hx, hy}; }   /* headless test hook (port-only): start the pad cursor on a cell, e.g. to match a Flycast frame taken after pad moves */ mouseCursor = false; failureChoice = failureFocusAge = 0; saved_ = false; cur = ((stage % (int)stages.list.size()) + (int)stages.list.size()) % (int)stages.list.size(); battle = ChallengeBattleGame::supports(cur);
        bgame.gba = game.gba = gChallengeGba;
        if (battle) bgame.start(stages.list[cur].st, cur, (uint32_t)SDL_GetTicks() * 2654435761u + (uint32_t)cur); else game.start(stages.list[cur].st, cur);   // types 3 and 4 run on the battle engine (core/challenge_battle.hpp)
        if (gApp && gApp->dcLook) { if (sfx) sfx(22); else gApp->playSfx(22); } else if (gApp && !sfx) gApp->playGba(0x3b);   // Challenge intro setup (SH-4 0x8c02a640..a6c0, missed by the decompile) requests cue 22 once, then sets phase 1; its callback 0x8c02a6c2 requests cue 16 when the intro ends
        prev.clear(); }
    int phase() const { return battle ? bgame.phase : game.phase; }
    bool supportedNow() const { return battle || game.supported(); }
    Sim& simRef() { return battle ? bgame.game.sim : game.sim; }
    void skipIntro(App& a) {
        if (phase() != ChallengeGame::Intro) return;
        if (battle) bgame.skipIntro(); else game.skipIntro();
        introCuePending_ = true;
    }
    void playCue(App& a, int cue) { if (sfx) sfx(cue); else a.playSfx(cue); }
    int music() override { return challengeMusicStarted_ ? 8 : -2; }   // ChallengeLoop calls BGM_Play(0xc) after 0x78 (120) loop ticks
    void placeCell(App& a, int cx, int cy, int dir) {
        if (paused || phase() != ChallengeGame::Play || cx < 0 || cx >= kCols || cy < 0 || cy >= kRows || dir < 0) return;
        lastDir = dir;
        if (battle) bgame.placeArrow(cx, cy, dir);
        else playCue(a, game.placeArrow(cx, cy, dir) ? 1 : 0x13);
    }
    void place(App& a, int dir) {
        if (paused || phase() != ChallengeGame::Play || !aim.inside) return;
        placeCell(a, aim.cellX(), aim.cellY(), dir);
    }
    void confirmResult(App& a) {
        if (a.dcLook && finalChallengeComplete) rollNext = true;
        else if (a.dcLook && cur == 24) { a.nextStage = cur; fromStageSelect = true; back = true; }
        else nextStageRequested = true;
    }
    bool onBackButton(App& a) override {
        if (ipadHold > 0) return true;
        if (!supportedNow()) { back = true; return true; }
        const int ph = phase();
        if (ph == ChallengeGame::Result) {
            a.playSfx(2);
            if (chaoRollQueued) rollNext = true;
            else { a.nextStage = cur; fromStageSelect = true; back = true; }
            return true;
        }
        if (ph == ChallengeGame::Failure) {
            if (!failureInputOpen()) return true;
            failureChoice = 1;
            finishFailure(a);
            return true;
        }
        if (paused) {
            paused = false; pconf = false; pauseQuit = false;
            if (a.dcLook) playCue(a, 2); else a.playSfx(2);
            return true;
        }
        if (ph == ChallengeGame::Play) {
            drag.on = false; paused = true; pconf = false; pauseQuit = false;
            if (a.dcLook) playCue(a, 4); else a.playSfx(4);
            return true;
        }
        if (ph == ChallengeGame::Intro) { skipIntro(a); return true; }
        return true;
    }
    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_CONTROLLERDEVICEADDED) { openController(e.cdevice.which); return; }
        if (e.type == SDL_CONTROLLERDEVICEREMOVED && controller &&
            SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller)) == e.cdevice.which) {
            SDL_GameControllerClose(controller);
            controller = nullptr;
            return;
        }
        if (e.type == SDL_CONTROLLERAXISMOTION) mouseCursor = false;
        if (ipadHold > 0) return;   // handleInput acts only in state 0x3a
        if (e.type == SDL_CONTROLLERBUTTONDOWN && supportedNow() && !a.dcLook && (phoneRet(a) || (ipad(a) && !a.dcChallengeResult.tex)) && (phase() == ChallengeGame::Result || phase() == ChallengeGame::Failure || (paused && phoneRet(a)))) {   // the panels by controller: the keys' own path
            const int b = e.cbutton.button; SDL_Event as{}; as.type = SDL_KEYDOWN; SDL_Keycode& k = as.key.keysym.sym; touchInput = false;
            k = b == SDL_CONTROLLER_BUTTON_DPAD_UP ? SDLK_UP : b == SDL_CONTROLLER_BUTTON_DPAD_DOWN ? SDLK_DOWN : b == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? SDLK_LEFT : b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? SDLK_RIGHT : b == SDL_CONTROLLER_BUTTON_A ? SDLK_RETURN : b == a.padMap.pause ? (paused ? SDLK_p : SDLK_RETURN) : b == SDL_CONTROLLER_BUTTON_B ? SDLK_ESCAPE : 0;
            if (k) { if (ipad(a)) ipadEvent(a, as); else phoneEvent(a, as); } return;
        }
        if (supportedNow() && ipad(a) && ipadEvent(a, e)) return;
        if (supportedNow() && !ipad(a) && phone(a) && phoneEvent(a, e)) return;
        if (phase() == ChallengeGame::Result && a.dcChallengeResult.tex) {
            if (e.type == SDL_KEYDOWN) {
                if (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_SPACE) {
                    confirmResult(a);
                } else if (e.key.keysym.sym == SDLK_ESCAPE) {
                    if (chaoRollQueued) rollNext = true;
                    else { a.nextStage = cur; fromStageSelect = true; back = true; }
                }
            } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                const int button = e.cbutton.button;
                if (button == SDL_CONTROLLER_BUTTON_A || button == SDL_CONTROLLER_BUTTON_START) {
                    confirmResult(a);
                } else if (button == SDL_CONTROLLER_BUTTON_B) {
                    if (chaoRollQueued) rollNext = true;
                    else { a.nextStage = cur; fromStageSelect = true; back = true; }
                }
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                SDL_RenderSetLogicalSize(a.ren, 640, 480);
                float x, y;
                ccrWindowToLogical(a.ren, e.button.x, e.button.y, &x, &y);
                if (x >= 8 && x < 260 && y >= 368 && y < 415) confirmResult(a);
                else if (x >= 8 && x < 260 && y >= 415 && y < 472) {
                    if (chaoRollQueued) rollNext = true;
                    else { a.nextStage = cur; fromStageSelect = true; back = true; }
                } else if (x >= 50 && x < 590 && y >= 115 && y < 375) confirmResult(a);
            }
            return;
        }
        if (phase() == ChallengeGame::Failure && a.dcChallengeFailure.tex) {
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                const auto key = e.key.keysym.sym;
                if (key == SDLK_UP || key == SDLK_DOWN) { failureChoice ^= 1; a.playSfx(0); }
                else if (key == SDLK_RETURN || key == SDLK_SPACE) finishFailure(a);
                else if (key == SDLK_ESCAPE) { a.nextStage = cur; back = true; }
            } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                const int button = e.cbutton.button;
                if (button == SDL_CONTROLLER_BUTTON_DPAD_UP || button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) {
                    failureChoice ^= 1; a.playSfx(0);
                } else if (button == SDL_CONTROLLER_BUTTON_A || button == SDL_CONTROLLER_BUTTON_START) finishFailure(a);
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                SDL_RenderSetLogicalSize(a.ren, 640, 480);
                float x, y;
                ccrWindowToLogical(a.ren, e.button.x, e.button.y, &x, &y);
                if (x >= 200 && x < 496 && y >= 246 && y < 350) {
                    failureChoice = y >= 298 ? 1 : 0;
                    finishFailure(a);
                } else if (x >= 4 && x < 220 && y >= 372 && y < 464) {
                    if (y < 414) { failureChoice ^= 1; a.playSfx(0); }
                    else finishFailure(a);
                }
            }
            return;
        }
        if (paused && dcLayout(a)) {
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                float lx = 0, ly = 0; App::playCanvas(a.ren, pf(a)); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
                if (lx >= 195.0f && lx < 475.0f && ly >= 355.0f && ly < 485.0f) {
                    paused = false; pauseQuit = false; playCue(a, 2);
                } else if (lx >= 550.0f && lx < 855.0f && ly >= 355.0f && ly < 485.0f) {
                    playCue(a, 2); paused = false; pauseQuit = false; if (fromStageSelect) a.nextStage = cur; back = true;
                }
                return;
            }
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                const SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_LEFT || k == SDLK_RIGHT) { pauseQuit = !pauseQuit; a.playSfx(0); return; }
                if (k == SDLK_RETURN || k == SDLK_SPACE || k == SDLK_p) {
                    playCue(a, 2); paused = false;
                    if (pauseQuit && k != SDLK_p) { if (fromStageSelect) a.nextStage = cur; back = true; }
                    pauseQuit = false; return;
                }
            }
            if (e.type == SDL_CONTROLLERBUTTONDOWN && controller &&
                SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller)) == e.cbutton.which) {
                const int b = e.cbutton.button;
                if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT || b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) { pauseQuit = !pauseQuit; a.playSfx(0); return; }
                if (b == SDL_CONTROLLER_BUTTON_A || b == a.padMap.pause) {
                    playCue(a, 2); paused = false;
                    if (pauseQuit && b == SDL_CONTROLLER_BUTTON_A) { if (fromStageSelect) a.nextStage = cur; back = true; }
                    pauseQuit = false; return;
                }
            }
            return;
        }
        if (e.type == SDL_CONTROLLERBUTTONDOWN && controller &&
            SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller)) == e.cbutton.which) {
            touchInput = false;
            mouseCursor = false;
            const int button = e.cbutton.button;
            if (button == a.padMap.pause && phase() == ChallengeGame::Play) { drag.on = false; paused = !paused; pauseQuit = false; if (a.dcLook) playCue(a, paused ? 4 : 2); return; }   // the shared pause helper 0x8c01a174 requests cue 4 on the press (Puzzle-verified); resume requests cue 2
            if (paused) return;
            if (phase() == ChallengeGame::Intro &&
                (button == SDL_CONTROLLER_BUTTON_A || button == a.padMap.pause)) { skipIntro(a); return; }
            if (phase() == ChallengeGame::Play) {
                aim.x = padAim.logicalX(1.0f, pf(a));
                aim.y = padAim.logicalY(1.0f, pf(a));
                aim.field = pf(a);
                aim.inside = true;
                const bool aOrBHeld = SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_A) || SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_B);
                int ownDir = -1;
                for (const auto& ar : game.sim.arrows) if (ar.live && ar.x == aim.cellX() && ar.y == aim.cellY() && ar.owner == 0) { ownDir = ar.dir; break; }
                const int direction = gbaControlPlaceDir(a.settings.controlMethod, a.padMap, button, aOrBHeld, ownDir);
                if (direction >= 0) place(a, direction);
            }
            return;
        }
        if (e.type == SDL_KEYDOWN && !e.key.repeat) touchInput = false;
        kb.event(e, !(mouseCursor && aim.inside));
        if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
            aim.update(a, e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x, e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y, pf(a));
            if (ccrIsTouchMouse(e)) { touchInput = true; mouseCursor = false; if (e.type == SDL_MOUSEBUTTONUP) aim.inside = false; }
            else { touchInput = false; mouseCursor = true; }
        }
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            if (phase() == ChallengeGame::Intro) skipIntro(a);                                 // flag 1: a tap skips the intro
            else if (phase() == ChallengeGame::Failure) { begin(cur); a.playSfx(2); }                   // flag 8: restart the stage
            else if (phase() == ChallengeGame::Result) nextStageRequested = true;
            else if (!supportedNow()) back = true;
            else if (phase() == ChallengeGame::Play) {
                if (dcLayout(a) && aim.x >= 0 && aim.x < 185 && aim.y >= 60 && aim.y < 235) {
                    drag.on = false; paused = true; pauseQuit = false; playCue(a, 4);
                } else {
                    drag.begin(a, e, pf(a));
                }
            }
        } else if (e.type == SDL_MOUSEMOTION && drag.on) { drag.move(a, e);
        } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && drag.on) {
            const int cx = drag.cx, cy = drag.cy, d = drag.end(a, e);
            if (d >= 0) placeCell(a, cx, cy, d);
            else if (!ccrIsTouchMouse(e)) placeCell(a, cx, cy, lastDir);
        }
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            const SDL_Keycode k = e.key.keysym.sym;
            if (k == SDLK_p && supportedNow() && phase() == ChallengeGame::Play) { paused = !paused; pauseQuit = false; if (a.dcLook) playCue(a, paused ? 4 : 2); return; }
            if (paused) return;
            if (k == SDLK_ESCAPE) { if (fromStageSelect) a.nextStage = cur; back = true; return; }      // flag 2: quit
            if (phase() == ChallengeGame::Intro && (k == SDLK_RETURN || k == SDLK_SPACE)) skipIntro(a);
            else if (phase() == ChallengeGame::Failure && (k == SDLK_RETURN || k == SDLK_r)) { begin(cur); a.playSfx(2); }
            else if (phase() == ChallengeGame::Result && (k == SDLK_RETURN || k == SDLK_SPACE)) nextStageRequested = true;
            else if (arrowKey(k) >= 0) {
                if (!a.headless) aim.updateFromMouseState(a, pf(a));
                if (mouseCursor && aim.inside) place(a, arrowKey(k));   // mouse steering: every key places at the pointer, as before
                else if ((k == SDLK_w || k == SDLK_a || k == SDLK_s || k == SDLK_d) && phase() == ChallengeGame::Play) {   // keyboard cursor: arrows move it (KeyCursor), WASD place on its cell
                    mouseCursor = false;
                    aim.x = padAim.logicalX(1.0f, pf(a)); aim.y = padAim.logicalY(1.0f, pf(a)); aim.field = pf(a); aim.inside = true;
                    place(a, arrowKey(k));
                }
            }
        }
    }
    void tick(App& a) override {
        if (ipadHold > 0) { --ipadHold; return; }
        if (nextStageRequested && mobileUnlock) { nextStageRequested = false; a.nextStage = cur; fromStageSelect = true; back = true; }
        if (nextStageRequested) {
            nextStageRequested = false;
            int stage = cur + 1;
            // 0x8c02ace0..acf2: stage 25 requires all first 24 clear bits
            // (predicate 0x8c02b508); otherwise Next wraps to stage 1.
            if (stage == 24 && !a.settings.unlockAll && !getenv("CCR_CLEAR_ALL") && (a.challengeClearedMask() & 0xffffff) != 0xffffff) stage = 0;   // HD 1.0 ChallengeLoop 0x361da: VMU::isChallengeFinalAvailable, the same test
            begin(stage); return;
        }
        if (!supportedNow()) return;
        static const int pauseAt = getenv("CCR_PAUSE_TICK") ? atoi(getenv("CCR_PAUSE_TICK")) : -1;
        if (pauseAt >= 0 && cticks == pauseAt) paused = true;
        if (paused) return;
        if (!challengeMusicStarted_ && ++musicTicks_ >= 120) challengeMusicStarted_ = true;
        ++cticks;
        if (phase() == ChallengeGame::Play) { padAim.tick(controller, kb.held); if (padAim.x != padAim.previousX || padAim.y != padAim.previousY) { mouseCursor = false; touchInput = false; } }
        Sim& sm = simRef();
        prev.resize(sm.ents.size());
        for (size_t i = 0; i < sm.ents.size(); i++) prev[i] = {sm.ents[i].x, sm.ents[i].z};
        const int before = phase();
        const int beforeSimNow = sm.now;
        const int beforeFrame = battle ? bgame.phaseFrame : game.phaseFrame;
        const bool battleClock = battle && bgame.type == 5;
        const int beforePlayClock = battle ? (battleClock ? bgame.game.clock : bgame.playTick) : game.playTick;
        if (introCuePending_) { introCuePending_ = false; playCue(a, 16); }
        if (before == ChallengeGame::Countdown) {
            const int countdownFrame = beforeFrame + 1;
            if (countdownFrame == 36) playCue(a, 17);
            else if (countdownFrame == 72) playCue(a, 18);
            else if (countdownFrame == 108 && (sfx || !a.playGba(0x38))) playCue(a, 19);
        }
        if (battle) {
            bgame.game.vibrate = [&a] { a.requestVibration(); };
            bgame.game.gbaSfx = [this, &a](int sound) { return !sfx && a.playGba(sound); };
            bgame.game.sfx = [this, &a](int cue) {
                if (sfx) sfx(cue);
                else a.playBattleSfx(cue);
            };
            bgame.tick();
        } else {
            { static const int forceClear = getenv("CCR_FORCE_CLEAR_TICK") ? atoi(getenv("CCR_FORCE_CLEAR_TICK")) : -1; if (forceClear >= 0 && before == ChallengeGame::Play && game.playTick == forceClear) game.sim.saved = game.target; }   // headless test hook (port-only): clear the stage at that play tick so the Success launch can be compared with a Flycast clear
            challengeAudio.beginFrame(); domePulsePrev = domePulse; game.sim.events.clear();
            game.tick();
            if (game.sim.now != beforeSimNow && (before == ChallengeGame::Countdown || before == ChallengeGame::Play)) {
                for (const auto& ev : game.sim.events) if (ev.kind == Event::PuzzleRocket) domePulse = std::min(1.5f, domePulse + 0.2f);   // 0x8c01cbc8: +0.2, cap 1.5 per mouse arrival
                domePulse = std::max(1.0f, domePulse - 0.05f);   // 0x8c01c380: -0.05 per pass, floor 1
                challengeAudio.afterSimulationPass(game.sim.events, [&](int cue) { playCue(a, cue); });
            }
            if (!battle && (phase() == ChallengeGame::Success || (phase() == ChallengeGame::Result && launchAge_ >= 0))) {
                if (launchAge_ < 0) a.requestVibration();   // FUN_0003b8f0: the 1P rocket departure, once per solo clear
                launchAge_ = (phase() == ChallengeGame::Success ? 0 : ChallengeGame::kSuccessFrames) + game.phaseFrame;
                for (int cell = 0; cell < kCols * kRows; ++cell) if (stages.list[cur].st.tiles[cell] == T_Rocket) launchLids[cell].tick(a.globalTime, cell);
            }
            if (before == ChallengeGame::Failure && failureFocusAge > 0 && failureFocusAge < 180) {
                ++failureFocusAge;
                ++game.sim.now;
                game.sim.tickEffects();
                a.stepAngles(game.sim, true);
            }
        }
        if (!after.on && phase() != before && phase() >= ChallengeGame::Success && (phase() != ChallengeGame::Failure || failureFocusTarget() < 0)) startAfter(a);   // a mouse or cat lost stops everything instead (GA_SetCharaSpeed(0), iPad 0x35d92)
        if (after.on) { after.tickBoard(a); domePulsePrev = domePulse = std::max(1.0f, domePulse - 0.05f); }
        else if (before != ChallengeGame::Failure) a.stepAngles(sm, sm.now == beforeSimNow);   // the entity tasks' turn and cat walk phase advance once per simulation pass (Battle's verified rule, line ~5887); Challenge never called it, so the cat stayed in its first pose
        mousePose = dcMousePoseClock(after.on || sm.now != beforeSimNow, a.globalTime, mousePose);
        if (before == ChallengeGame::Intro && phase() == ChallengeGame::Countdown) playCue(a, 16);
        if (before == ChallengeGame::Play && !battleClock) {
            const int playClock = battle ? bgame.playTick : game.playTick;
            const int limit = ChallengeGame::kLimitTicks;
            if (playClock > beforePlayClock && playClock <= limit && playClock % 60 == 0) {
                const int secondsLeft = (limit - playClock) / 60;
                if (secondsLeft <= 5) playCue(a, 0x13 - secondsLeft);
            }
        }
        if (phase() == ChallengeGame::Result && !saved_) { saved_ = true; saveResult(a); }
        if (phase() != before) {
            if (phase() == ChallengeGame::Success) { playCue(a, 21); playCue(a, 28); }
            else if (phase() == ChallengeGame::Result) { playCue(a, 27); playCue(a, 28); }   // type-2 eaten-mouse clear enters result directly via 0x8c02a8a0
            else if (phase() == ChallengeGame::Failure) {
                failureFocusAge = failureFocusTarget() >= 0 ? 1 : 0;
                playCue(a, 27);
                char lb[200]; snprintf(lb, sizeof lb, "challenge stage %d: failed (%s)", cur + 1, (battle ? bgame.failReason : game.failReason) ? (battle ? bgame.failReason : game.failReason) : ""); a.log.write(1, lb);
            }
        }
    }
    const char* next() override { if (rollNext) { rollNext = false; return chaoRollQueued ? "DC_STAFFROLL_CHAO" : "DC_STAFFROLL_PLAIN"; } if (!back) return nullptr; back = false; if (mobileUnlock) return "UNLOCK_4"; return fromStageSelect ? "CHALLENGE_SELECT" : "MENU"; }
    void startAfter(App& a) {
        after = {}; after.startFrom(simRef(), prev, battle ? bgame.game.puku : nullptr, (uint32_t)cticks * 2654435761u + (uint32_t)cur + 1u); if (!battle) return;
        // RO_Rocket4Exe: the last stage by the sides' scores (score words 10 and 11 are their ranks), the others by the two cat counters (words 12 and 13), won or lost; it leaves the sound to CH_EG_GoRocketScene
        const auto& score = bgame.game.score; const int last[2] = {bgame.finalScore(0), bgame.finalScore(1)}; const int* n = bgame.type == 5 ? last : score.catCounter;
        if (after.launch(after.sim, n[0] == n[1] ? -1 : n[0] > n[1] ? 0 : 1, true)) a.requestVibration();
    }
    int failureFocusTarget() const {
        if (battle) return -1;
        const Sim& sim = game.sim;
        if (game.type == 2) {
            for (size_t i = 0; i < sim.ents.size(); ++i)
                if (!sim.ents[i].mouse && sim.ents[i].catHoleFallTick >= 0) return (int)i;  // 0x8c02a98a checks cat-hole before mouse-hole
            if (sim.lastKilledMouse >= 0 && sim.lastKilledMouse < (int)sim.ents.size() &&
                sim.ents[sim.lastKilledMouse].catHoleFallTick >= 0) return sim.lastKilledMouse;
            return -1;
        }
        if (sim.lastKilledMouse >= 0) return sim.lastKilledMouse;
        if (sim.lastCatInRocket >= 0) return sim.lastCatInRocket;
        return -1;
    }
    void drawDcFailureFocus(App& a) const {
        if (failureFocusAge <= 0 || failureFocusAge >= 180 || !dcLayout(a)) return;
        const int target = failureFocusTarget();
        if (target < 0) return;
        if (const Model3D* ring = a.models3d.find("focus_ring")) {
            const Entity& entity = game.sim.ents[target];
            static const float noLight[3] = {0.0f, 0.0f, 0.0f}, ringRGB[3] = {0.8f, 0.24f, 0.24f};
            const FieldLayout field = pf(a);
            a.models3d.drawDcCharacter(a.ren, *ring,
                {field.x(entity.x / kCell), field.y(entity.z / kCell)}, {GW / 2.0f, GH / 2.0f},
                field.cell / 15.0f, 0.0f, 0.0f, noLight, -1, 0.0f, 0, 0u, nullptr,
                1.0f, 8.0f, failureFocusAge < 30 ? 16.0f - 0.5f * failureFocusAge : 1.0f, ringRGB, 0.0f);
        }
    }
    void drawIpad(App& a) {   // ChallengeDraw (clock, DrawTimeWatch 30 or 60 s), renderChallengeHud, then the phase's panel; pause as ChallengeGameScreen::render
        auto bcd = [](int s) { return (s / 60) << 16 | (s % 60 / 10) << 12 | (s % 10) << 8; };
        const int rem = remainingTicks(), type = hudType();
        const int s0 = type == 5 ? bgame.finalScore(0) : battle ? bgame.ownTeam() : 0, s1 = type == 5 ? bgame.finalScore(1) : battle ? bgame.enemyTeam() : 0;
        a.hdChallengeHud(type, battle ? bgame.playerScore() : 0, s0, s1);
        a.hdChallengeClock(bcd((rem + 59) / 60), bcd(rem / 60), type == 5 ? 60 : 30);   // TI_GetGameBCDTime rounds up to the next second, TI_GetBCDTime does not; render nodes in priority order: the HUD (-788) under the clock (-786)
        const int ph = phase();
        if (ph == ChallengeGame::Intro) a.hdStartChallenge(cur);
        else if (ph == ChallengeGame::Result) a.hdChallengeClear(cur, battle ? bgame.clearSeconds() : game.clearSeconds(), (int)resultTotal - bestSeconds, resultChoice, sparkle());
        else if (ph == ChallengeGame::Failure && failurePanelShown()) a.hdChallengeFailed(cur, failureChoice, sparkle());
        if (paused) {   // render 0x38adc: shade, pause banner, name frame drawFrame(5, +0x65c, +0x664, +0x668) and the stage type's title (table 0xe7a50), black, scale +0x66c
            a.hdShade(); a.drawIpadPauseBanner(pconf);
            a.hdFrame(5, (int)a.layF(0x65c), (int)a.layF(0x664), (int)a.layF(0x668), 0, 255);
            static const int title[6] = {0x191, 0x194, 0x197, 0x199, 0x19c, 0x19f};
            a.hdPrint(a.hdString(title[std::clamp(cur == 24 ? 5 : cur % 5, 0, 5)]), a.layF(0x65c), 0.0f + a.layF(0x664), 0, 0, 0, 0xff, a.layF(0x66c), -1);
        }
    }
    void finishFailure(App& a) {
        a.playSfx(2);
        if (failureChoice == 0) begin(cur);
        else { a.nextStage = cur; fromStageSelect = true; back = true; }
    }
    void drawDcFailure(App& a) const {
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        const Sheet& sheet = a.dcChallengeFailure;
        auto draw = [&](int frame, int x, int y) {
            const SDL_Rect& src = sheet.fr[frame];
            const SDL_Rect dst{x, y, src.w, src.h};
            SDL_RenderCopy(a.ren, sheet.tex, &src, &dst);
        };
        // Flycast failure frame 4250, packets 0x19ffb83..0x1a001c3.
        draw(6, 0, 125); draw(7, 512, 125);
        draw(2, 51, 141);
        if (cur == 24) draw(18, 288, 150);
        else {
            draw(8 + cur % 5, 288, 150);
            draw(13 + cur / 5, 331, 150);
        }
        draw(failureChoice == 0 ? 0 : 1, 256, 256);
        draw(failureChoice == 1 ? 0 : 1, 256, 300);
        draw(3, 285, 263); draw(4, 267, 306); draw(5, 16, 382);
        if (a.dcModeSelect.fr.size() == DcModeSelect::FrameCount) {
            const SDL_Rect& src = a.dcModeSelect.fr[DcModeSelect::Cursor +
                DcModeSelect::nextCursorFrame(a)];
            const SDL_Rect dst{166, failureChoice == 0 ? 240 : 284, src.w, src.h};
            SDL_RenderCopy(a.ren, a.dcModeSelect.tex, &src, &dst);
        }
    }
    void drawDcResult(App& a) const {
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        auto draw = [&](const Sheet& sheet, int frame, int x, int y) {
            const SDL_Rect& src = sheet.fr[frame];
            const SDL_Rect dst{x, y, src.w, src.h};
            SDL_RenderCopy(a.ren, sheet.tex, &src, &dst);
        };
        const Sheet& result = a.dcChallengeResult;
        const Sheet& failure = a.dcChallengeFailure;
        draw(failure, 6, 0, 125); draw(failure, 7, 512, 125);
        draw(result, 0, 51, 142); draw(result, 1, 563, 142);
        if (cur == 24) draw(failure, 18, 288, 150);
        else { draw(failure, 8 + cur % 5, 288, 150); draw(failure, 13 + cur / 5, 331, 150); }
        draw(result, 2, 104, 240); draw(result, 3, 208, 340); draw(result, 4, 104, 286);
        draw(result, 5, 32, 382);
        // Result time boxes are runtime textures in Flycast. Reuse the disc
        // clock glyphs also used by the selector until their font is traced.
        const uint64_t times[] = {previousTotal, static_cast<uint64_t>(battle ? bgame.clearSeconds() : game.clearSeconds()), resultTotal};
        const int ys[] = {253, 299, 353};
        for (int row = 0; row < 3; ++row) {
            const int minutes = static_cast<int>(std::min<uint64_t>(times[row] / 60, 99));
            const int seconds = static_cast<int>(times[row] % 60);
            const int digits[] = {minutes / 10, minutes % 10, seconds / 10, seconds % 10};
            const int xs[] = {393, 417, 465, 489};
            SDL_SetTextureColorMod(a.dcChallengeSelect.tex, 165, 165, 165);
            for (int i = 0; i < 4; ++i) draw(a.dcChallengeSelect, 14 + digits[i], xs[i], ys[row]);
            SDL_SetTextureColorMod(a.dcChallengeSelect.tex, 255, 255, 255);
            SDL_SetRenderDrawColor(a.ren, 165, 165, 165, 255);
            const SDL_Rect dots[] = {{448, ys[row] + 4, 2, 4}, {448, ys[row] + 14, 2, 4}};
            SDL_RenderFillRects(a.ren, dots, 2);
        }
    }
    void drawDcIntro(App& a) const {
        const Sheet& intro = a.dcChallengeIntro;
        if (!intro.tex || intro.fr.size() != 11) return;
        // Flycast A1 frame 2390, packets 0x19ff983 and 0x19ffa23.
        auto draw = [&](int frame, float x, float y) {
            constexpr float scale = GW / 640.0f;
            const SDL_Rect& src = intro.fr[frame];
            const SDL_FRect dst{x * scale, y * scale, src.w * scale, src.h * scale};
            SDL_RenderCopyF(a.ren, intro.tex, &src, &dst);
        };
        if (cur == 24) {
            draw(5, 180, 150);
        } else {
            draw(cur % 5, 180, 150);
            draw(6 + cur / 5, 442, 188);
        }
    }
    void draw(App& a, float alpha) override {
        App::playCanvas(a.ren, pf(a));
        if (ipadHold > 0) { SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren); return; }
        const bool dc = dcLayout(a); const FieldLayout field = pf(a);
        SDL_SetRenderDrawColor(a.ren, 0, 0, dc ? 8 : 26, 255); SDL_RenderClear(a.ren);   // the Dreamcast background plane is (0, 0, 8) in the Challenge frames too (iPad clear colour: blue 26)
        a.stars.draw(a);
        { const bool fc = supportedNow() && !touchInput && phase() <= ChallengeGame::Play; if (fc && !(mouseCursor && aim.inside) && dc) { const int bx = std::clamp(padAim.cellX(), 0, kCols - 1), by = std::clamp(padAim.cellY(), 0, kRows - 1); a.queueBracket(bx, by, 0, cticks, (simRef().coll[by][bx] & 0xF00) != 0, 18); } }   /* on a rocket the bracket dims and pulses as in Battle and Puzzle (flyhost Challenge A1, cursor on the rocket, frames 2580-2589: c0717171 ... c07f7f7f); grey phase origin: 90 shots 2560-2649 of the cursor on the rocket, a sine of period 64 frames fits the corner pixel with its minimum at frame 2584 = tick 286 (frame 2500 = tick 202), i.e. n = tick + 18 (mod 64) */   // the corner bracket follows the controller tip's cell
        const bool fieldDepth = dc && a.useModels3d() && failureFocusAge > 0 && failureFocusAge < 180 && a.models3d.find("focus_ring");
        if (fieldDepth) a.models3d.beginDepthScene(a.ren);
        std::optional<ModelPack::Batch> batch(std::in_place, a.models3d, a.ren);
        a.board(stages.list[cur].st, 1, 1, field);                                                   // Challenge: floor 1, wall 1 (Render::createPlayfieldPreview)
        for (auto& ar : (after.on ? after.sim : simRef()).arrows) if (ar.live) a.arrow(ar.x, ar.y, ar.dir, 0, ar.hits, -1, field);
        a.mousePoseOverride = dc ? mousePose : -1;
        {   // Challenge is game type 2: its domes and rockets are two-coloured in every stage. Solo Challenge A1 pairs its blue goal dome with red; the versus stages pair both players of a side (docs/layers.md)
            const int* partners = rocketPartnerLids(battle); const bool launching = !battle && launchAge_ >= 0; const float moving = !paused && (after.on || phase() == ChallengeGame::Play) ? alpha : 1.0f;
            a.drawFieldObjects(after.on ? after.sim : simRef(), after.on ? after.prev : prev, moving, !battle ? nullptr : after.on ? after.puku : bgame.game.puku, field, dc, 0,
                               launching ? &launchLids : battle && after.on ? &after.lids : nullptr, launching ? launchAge_ : battle && after.on ? 1 : -1, partners, launching ? 1.0f : domePulsePrev + (domePulse - domePulsePrev) * moving);
        }
        a.mousePoseOverride = -1;
        drawDcFailureFocus(a);
        batch.reset();
        if (fieldDepth) a.models3d.endDepthScene();
        a.flushMarkers(field); a.drawFieldSigns(after.on ? after.sim : simRef(), field, dc);
        if (!a.dcLook && drag.on && !paused && phase() == ChallengeGame::Play && !(simRef().coll[drag.cy][drag.cx] & 0xF00)) drag.draw(a, field, 15, 0);
        const bool fieldCursor = supportedNow() && !touchInput && phase() <= ChallengeGame::Play;
        if (fieldCursor && mouseCursor && aim.inside)
            a.mouseCursorAt(aim.x, aim.y, 0, cticks, field.scale());
        else if (fieldCursor && dc) {
            const float x = padAim.logicalX(1.0f, field), y = padAim.logicalY(1.0f, field);
            a.drawDcBattlePadCursor(x, y, 0, cticks + 2);   // Flycast A1 shots 2570-2593 (local/chbr): the pointer area has period 16, minimum at frame 2580 = tick 282, while the port's minimum is at tick 284
            // (the bracket was queued before the board is drawn)
        }
        ccrResetLogicalViewport(a.ren);
        std::string line;
        const int ph = phase(), pf = battle ? bgame.phaseFrame : game.phaseFrame, pt = battle ? bgame.playTick : game.playTick;
        const char* why = battle ? bgame.failReason : game.failReason;
        const int clearSec = battle ? bgame.clearSeconds() : game.clearSeconds();
        if (dc && supportedNow()) {
            const bool longRound = battle && bgame.type == 5;
            const int total = longRound ? bgame.limitTicks() : 1800;
            const int remaining = !battle ? ChallengeGame::kLimitTicks - game.playTick : longRound ? bgame.limitTicks() - bgame.game.clock : ChallengeBattleGame::kLimitTicks - bgame.playTick;
            a.drawDcTimerColumn(std::max(0, remaining), total);
            if (ph == ChallengeGame::Intro) drawDcIntro(a);
        }
        if (dc && ph == ChallengeGame::Result && a.dcChallengeResult.fr.size() == 6 &&
            a.dcChallengeFailure.fr.size() == 19 && a.dcChallengeSelect.fr.size() == 24) {
            drawDcResult(a);
            return;
        }
        if (dc && ph == ChallengeGame::Failure && a.dcChallengeFailure.fr.size() == 19) {
            drawDcFailure(a);
            return;
        }
        if (supportedNow() && ipad(a)) { drawIpad(a); return; }
        if (supportedNow() && phone(a)) { drawPhone(a); return; }
        if (!supportedNow()) line = "THIS CHALLENGE STAGE IS NOT PORTED YET  ESC BACK";
        else if (ph == ChallengeGame::Intro) line = "STAGE CHALLENGE " + std::to_string(cur + 1) + "  CLICK TO START";
        else if (ph == ChallengeGame::Countdown) line = std::to_string(1 + (ChallengeGame::kCountdownFrames - pf) / 36) + "...";
        else if (ph == ChallengeGame::Play) {
            const std::string time = "   TIME " + std::to_string(std::max(0, battle ? bgame.secondsLeft() + 1 : (ChallengeGame::kLimitTicks - pt) / 60 + 1));
            if (!battle) line = std::string(game.type == 2 ? "EATEN " : "SAVED ") + std::to_string(game.counter()) + " OF " + std::to_string(game.target) + time;
            else if (bgame.type == 3) line = "SCORE " + std::to_string(bgame.playerScore()) + " OF 100" + time;
            else if (bgame.type == 5) line = (bgame.gba ? "PLAYER " : "YOUR TEAM ") + std::to_string(bgame.finalScore(0)) + (bgame.gba ? "  CPU " : "  OTHERS ") + std::to_string(bgame.finalScore(1)) + time;
            else line = "YOUR TEAM " + std::to_string(bgame.ownTeam()) + "  OTHERS " + std::to_string(bgame.enemyTeam()) + time;
        }
        else if (ph == ChallengeGame::Success || ph == ChallengeGame::Result) line = ph == ChallengeGame::Result ? "CLEAR!  " + std::to_string(clearSec) + " SEC  BEST " + std::to_string(bestSeconds) + (newBest ? " NEW" : "") + "  CLICK FOR NEXT" : "CLEAR!";
        else line = std::string("MISS: ") + (why ? why : "") + "   CLICK RETRY  ESC QUIT";
        if (paused && dc && a.dcPause.tex) {   // Flycast Challenge A1 pause frame: the Puzzle overlay 32 pixels lower, a "Player 1" plate at y 400 and the stage type's title on the plate sheet at (184, 104)
            a.drawDcPause(32.0f, 400.0f, pauseQuit);
            static const int titleOfType[6] = {1, 2, 0, 3, 4, 5};   // type 0 Get mice (verified on A1); the rest follow the rules: 2 cats eat mice = Lunch time, 3 = 100 mice, 4 = Cat soccer, 5 = Final battle, 1 = Run away (by elimination)
            const int title = titleOfType[std::clamp(battle ? bgame.type : game.type, 0, 5)];
            if (title >= 0 && a.dcPuzzlePlate.tex) {
                const SDL_Rect plateDst{294, 166, 819, 70}, textSrc{256, 320 + 32 * title, 256, 32}, textDst{328, 173, 410, 51};
                a.copyTexels(a.dcPuzzlePlate.tex, a.dcPuzzlePlate.w, a.dcPuzzlePlate.h, 0.0f, 0.0f, 512.0f * 255.0f / 256.0f, 44.0f * 255.0f / 256.0f, SDL_FRect{(float)plateDst.x, (float)plateDst.y, (float)plateDst.w, (float)plateDst.h}); SDL_RenderCopy(a.ren, a.dcPause.tex, &textSrc, &textDst);
            }
            return;
        }
        const bool originalPlay = dc && ph == ChallengeGame::Play && !battle;
        if (!originalPlay && (!dc || (ph != ChallengeGame::Intro && ph != ChallengeGame::Countdown && ph != ChallengeGame::Success))) a.text(line, dc ? 210 : 24, dc ? 660 : 14, 30);   // the real Dreamcast Challenge screen shows no text line; the port keeps one for score and results
    }
};

struct ChallengeSelectMode : Screen {
    enum SheetFrame { Background, Header, TimePanel, Bubble, Labels, Capsule, SelectedCapsule,
                      Check, Description, Digit = Description + 6, FrameCount = Digit + 10 };
    static constexpr int kStages = 25;
    static constexpr int kFinal = 24;
    static constexpr uint32_t kRegularClearMask = (1u << kFinal) - 1u;
    static constexpr float kPreviewCell = (612.695923f - 369.345978f) / 12.0f;
    // Floor packet 0x253e10 in Challenge Select frame 2100 and Puzzle
    // Select frame 2050. Raised wall packet 0x253eb0 retains the global
    // projection centre (320,240); deriving a centre from the translated
    // floor corner misprojects heights by up to 1.081233 pixels.
    static constexpr FieldLayout preview{369.345978f, 248.111664f, kPreviewCell, 1.0f,
        {320.0f, 240.0f}, 410.0f};
    Stages stages;
    ChallengeMode::Save progress;
    int selected = 0;
    const char* destination = nullptr;

    static bool available(App& a) {
        return a.dcLook && a.dcChallengeSelect.tex && a.dcChallengeSelect.fr.size() == FrameCount && a.useModels3d();
    }
    bool finalUnlocked() const { return (gApp && gApp->settings.unlockAll) || getenv("CCR_CLEAR_ALL") || (progress.mask & kRegularClearMask) == kRegularClearMask; }
    bool load(App& a, int stage) {
        if (!loadChallengeBoards(a.root, stages) || stages.list.size() < kStages)
            return false;
        progress = ChallengeMode::loadSave(a.challengeSavePath());
        selected = std::clamp(stage, 0, finalUnlocked() ? kFinal : kFinal - 1);
        return true;
    }
    void choose(App& a, int stage) {
        if (selected != stage) a.playSfx(0);
        selected = stage;
    }
    void move(App& a, int delta) {
        const int count = finalUnlocked() ? kStages : kFinal;
        const int target = (selected + delta + kStages) % kStages;
        choose(a, target >= count ? (delta > 0 ? 0 : count - 1) : target);
    }
    void confirm(App& a) {
        a.nextStage = selected;
        destination = "CHALLENGE_FROM_SELECT";
        a.playSfx(2);
    }
    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_KEYDOWN) {
            switch (e.key.keysym.sym) {
            case SDLK_LEFT: move(a, -1); break;
            case SDLK_RIGHT: move(a, 1); break;
            case SDLK_UP: move(a, -5); break;
            case SDLK_DOWN: move(a, 5); break;
            case SDLK_RETURN: case SDLK_SPACE: confirm(a); break;
            case SDLK_ESCAPE: destination = "MENU_CHALLENGE"; break;
            }
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: move(a, -1); break;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: move(a, 1); break;
            case SDL_CONTROLLER_BUTTON_DPAD_UP: move(a, -5); break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN: move(a, 5); break;
            case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: confirm(a); break;
            case SDL_CONTROLLER_BUTTON_B: destination = "MENU_CHALLENGE"; break;
            }
        } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            SDL_RenderSetLogicalSize(a.ren, 640, 480);
            float x, y;
            ccrWindowToLogical(a.ren, e.button.x, e.button.y, &x, &y);
            if (y >= 396 && y < 464 && x >= 128 && x < 360) {
                if (x >= 236) { a.playSfx(3); destination = "MENU_CHALLENGE"; }
                else confirm(a);
                return;
            }
            if (x >= 356 && x < 624 && y >= 236 && y < 438) { confirm(a); return; }
            for (int i = 0; i < kStages; ++i) {
                if (x < capsuleX(i) - 4 || x >= capsuleX(i) + 48 || y < capsuleY(i) - 3 || y >= capsuleY(i) + 31) continue;
                if (i == kFinal && !finalUnlocked()) { a.playSfx(0x13); break; }
                if (selected == i) confirm(a);
                else choose(a, i);
                break;
            }
        }
    }
    const char* next() override { return std::exchange(destination, nullptr); }
    static int capsuleX(int i) { return 36 + (i % 5) * 54; }
    static int capsuleY(int i) { return 115 + (i / 5) * 34; }
    void image(App& a, int id, int x, int y) const {
        const SDL_Rect& src = a.dcChallengeSelect.fr[id];
        const SDL_Rect dst{x, y, src.w, src.h};
        SDL_RenderCopy(a.ren, a.dcChallengeSelect.tex, &src, &dst);
    }
    void clock(App& a, uint64_t seconds, int y) const {
        const int minutes = static_cast<int>(std::min<uint64_t>(seconds / 60, 99));
        const int remainder = static_cast<int>(seconds % 60);
        const int digits[] = {minutes / 10, minutes % 10, remainder / 10, remainder % 10};
        static constexpr int x[] = {197, 221, 269, 293};
        if (a.dcSelectClock.tex && a.dcSelectClock.fr.size() == 11) {
            // BIOS ROM font glyphs (tools/export_dc_bios_font.py, user-supplied BIOS): the game's "00:00" is five 24 x 24 cells at x 193 + 24k, colour 165 grey, rows from y - 1.
            SDL_SetTextureColorMod(a.dcSelectClock.tex, 165, 165, 165);
            const int cellX[] = {193, 217, 265, 289}, cellIndex[] = {digits[0], digits[1], digits[2], digits[3]};
            for (int i = 0; i < 4; ++i) { const SDL_Rect& s = a.dcSelectClock.fr[cellIndex[i]]; const SDL_Rect d{cellX[i], y - 1, 24, 24}; SDL_RenderCopy(a.ren, a.dcSelectClock.tex, &s, &d); }
            { const SDL_Rect& s = a.dcSelectClock.fr[10]; const SDL_Rect d{241, y - 1, 24, 24}; SDL_RenderCopy(a.ren, a.dcSelectClock.tex, &s, &d); }
            SDL_SetTextureColorMod(a.dcSelectClock.tex, 255, 255, 255);
            return;
        }
        // Flycast frame 2100: the game draws "00:00" into a 512 x 256 ARGB1555 texture (word 040c8d00, one colour 0xd294 = 165 grey, 1-bit alpha) mapped 1:1 at (193,308); the zero below is that bitmap (16 x 20).
        // Digits 1..9 are not yet captured, so they keep the provisional FOURADV art.
        static const char* const zero[20] = {"....########....", "..############..", "..###......###..", ".###........###.", ".##..........##.", "###..........###", "##............##", "##............##", "##............##", "##............##",
                                             "##............##", "##............##", "##............##", "##............##", "###..........###", ".##..........##.", ".###........###.", "..###......###..", "..############..", "....########...."};
        SDL_SetRenderDrawColor(a.ren, 165, 165, 165, 255);
        for (int i = 0; i < 4; ++i) {
            if (digits[i] == 0) {
                for (int row = 0; row < 20; ++row)
                    for (int col = 0; col < 16;) {
                        if (zero[row][col] != '#') { ++col; continue; }
                        int end = col;
                        while (end < 16 && zero[row][end] == '#') ++end;
                        const SDL_Rect run{x[i] + col, y + row, end - col, 1};
                        SDL_RenderFillRect(a.ren, &run);
                        col = end;
                    }
                continue;
            }
            SDL_SetTextureColorMod(a.dcChallengeSelect.tex, 165, 165, 165);
            image(a, Digit + digits[i], x[i], y);
            SDL_SetTextureColorMod(a.dcChallengeSelect.tex, 255, 255, 255);
        }
        SDL_SetRenderDrawColor(a.ren, 165, 165, 165, 255);
        const SDL_Rect dots[] = {{252, y + 4, 2, 4}, {252, y + 14, 2, 4}};
        SDL_RenderFillRects(a.ren, dots, 2);
    }
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        clearDcWhite(a.ren);
        image(a, Background, 0, 0);
        image(a, Header, 16, 32);
        image(a, TimePanel, 16, 300);
        image(a, Bubble, 356, 168);
        static constexpr int titleOfType[] = {1, 2, 0, 3, 4};
        image(a, Description + (selected == kFinal ? 5 : titleOfType[selected % 5]), 374, 174);
        for (int i = 0; i < kStages; ++i)
            image(a, i == selected ? SelectedCapsule : Capsule, capsuleX(i), capsuleY(i));
        // Flycast sorts these translucent quads by depth: capsules and clear marks sit at 1/w 0.4, the labels at 0.667, so the white stage names draw over the marks. The C1 mark quad is 32 x 32 at (151,112), the capsule at (144,115).
        for (int i = 0; i < kStages; ++i)
            if (progress.mask & (1u << i)) image(a, Check, capsuleX(i) + 7, capsuleY(i) - 3);
        image(a, Labels, 32, 112);
        uint64_t total = 0;
        for (uint32_t seconds : progress.best) total += seconds;
        clock(a, progress.best[selected], 309);
        clock(a, total, 357);
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255);
        const SDL_Rect aperture{364, 243, 252, 189};   // rows 243..431 are black in the Flycast frame and the walls stop there
        SDL_RenderFillRect(a.ren, &aperture); SDL_RenderSetClipRect(a.ren, &aperture);
        const Stage& stage = stages.list[selected].st;
        a.board(stage, 1, 1, preview);
        const Model3D* lids[] = {a.models3d.find("lid1"), a.models3d.find("lid2"),
                                 a.models3d.find("lid3"), a.models3d.find("lid4")};
        for (int row = 0; row < kRows; ++row) for (int col = 0; col < kCols; ++col) {
            const int tile = stage.tiles[row * kCols + col];
            if (tile < 1 || tile > 4 || !lids[tile - 1]) continue;
            const bool team = selected == kFinal || selected % 5 == 4;
            const Model3D* other = !ChallengeBattleGame::supports(selected) ? lids[2] :
                                   team ? lids[(tile - 1) ^ 2] : nullptr;
            a.models3d.drawDcRocketDome(a.ren, *lids[tile - 1], {preview.x(col + 0.5f), preview.y(row + 0.5f)},
                                       preview.camera, preview.cell / 15.0f, 1.0f, preview.cameraDistance, other);
        }
        SDL_RenderSetClipRect(a.ren, nullptr);
    }
};

// Dreamcast 4P Battle setup: "Select Players" then "Stage Select" (Flycast frames 1900 and 2300; every packet matched to a disc texture with 0 differing values, layout and depth order in docs/HANDOFF.md).
// Players: P1 Human, P2-P4 Computer, CPU type Weak / Hates cats / Loves mice / Tough (levels 0-3, docs/cpu_ai.md), Random (4), None (no player). The original's type pop-up list is not captured yet: Enter cycles the types.
// HD 1.0 ChallengeSelectScreen, iPad branch (flag +0xa18: device code > 10, iPad1,1 / iPad2,1): constructor 0x3aadc, init 0x39090, process 0x38ff0,
// handleInput 0x38cc0, render 0x393a8. Image slots by AppData offset: 0x43c bg tiles (28), 0x454 header (34, frame +0xa1c = 1), 0x464 panels (38),
// 0x448 stage cells (31: 0 normal, 1 selected, 4 clear mark), 0x440 time panel (29, frame 1), 0x444 title bubble (30), 0x61c preview (0x94), 0x410 back (17).
// tools/oracle/hd_cs_probe.py runs the original; tools/challenge_select_diff.py compares its draw calls with CCR_CSTEST.
struct HdChallengeSelectMode : Screen {
    static constexpr int kStages = 25, kFinal = 24;
    Stages stages; ChallengeMode::Save progress;
    int phase = 0x28, sel = 0, lastItem = 0, chosen = 0, prevKey = -1; double timer = 500000.0; bool leave = false, leaveBack = false;
    static bool ok(App& a) {
        if (!a.dcLook && a.retReady()) return true;
        if (a.dcLook || !a.hdFont1.tex || a.hdFontW1.empty()) return false;
        for (int id : {17, 28, 29, 30, 31, 34, 38}) if (!a.imgSheet(id)) return false;
        return a.imgSheet(31)->box.size() > 4 && a.imgSheet(34)->box.size() > 1 && a.imgSheet(38)->box.size() > 2 && a.imgSheet(29)->box.size() > 1;
    }
    bool load(App& a) {
        if (!loadChallengeBoards(a.root, stages) || (int)stages.list.size() < kStages) return false;
        progress = ChallengeMode::loadSave(a.challengeSavePath());   // the constructor reads VMU::getChallengeTime for every stage once
        return true;
    }
    bool finalAvailable() const { return (gApp && gApp->settings.unlockAll) || getenv("CCR_CLEAR_ALL") || (progress.mask & 0xffffff) == 0xffffff; }   // VMU::isChallengeFinalAvailable (0x370f0)
    static int total(const ChallengeMode::Save& s) { int t = 0; for (uint32_t v : s.best) t += (int)v; return t; }
    struct Item { int x, y, w, h; };
    static Item item(App& a, int i) {   // init: stage items 46 x 30 from (228, 259), 54 / 34 apart; item 0x19 the back arrow at the bottom left (slot 0x410 frame 0 size)
        if (i < kStages) return {228 + 54 * (i % 5), 259 + 34 * (i / 5), 46, 30};
        const Sheet* b = a.imgSheet(17); const int w = b ? b->sz[0].x : 0, h = b ? b->sz[0].y : 0; return {0, GH - h, w, h};
    }
    void rt(App& a, int id, int frame, float x, float y, int w, int h, int al = 255) {
        if (a.uiLog) { char t[100]; snprintf(t, sizeof t, "RT %.1f %.1f %d %d %d", x, y, w, h, al); a.uiLog->push_back(t); return; }
        Sheet* sh = a.imgSheet(id); if (!sh || frame < 0 || frame >= (int)sh->fr.size()) return;
        SDL_Rect d{(int)x, (int)y, w, h}; SDL_SetTextureAlphaMod(sh->tex, (Uint8)al); SDL_RenderCopy(a.ren, sh->tex, &sh->fr[frame], &d); SDL_SetTextureAlphaMod(sh->tex, 255);
    }
    void box(App& a, int id, int frame, float x, float y) { const Sheet* sh = a.imgSheet(id); if (sh && frame < (int)sh->box.size()) rt(a, id, frame, x, y, sh->box[frame].x - 2, sh->box[frame].y - 2); }
    void size(App& a, int id, int frame, float x, float y) { const Sheet* sh = a.imgSheet(id); if (sh && frame < (int)sh->sz.size()) rt(a, id, frame, x, y, sh->sz[frame].x, sh->sz[frame].y); }   // the size shorts as loaded (SetTextureAnchor -2)
    void text(App& a, const std::string& s, float x, float y, int r, int g, int b, int al, int align) {
        const bool ja = a.lang == 5; const float sc = ja ? 1.0f : 0.45f;   // render: scale 1.0 in Japanese, else 0.45 (0x3949c); the screen's font is AppData +0x64c in Japanese, +0x384 otherwise
        if (a.uiLog) { char t[300]; snprintf(t, sizeof t, "PS %s %.1f %.1f %d %d %d %d %.3f %d", s.c_str(), x, y, r, g, b, al, sc, align); a.uiLog->push_back(t); return; }
        a.printString(s, x, y, r, g, b, al, sc, align, false, ja ? 0 : 1);
    }
    static int titleKey(int stage) { static const int k[5] = {0x191, 0x194, 0x197, 0x199, 0x19c}; return stage == kFinal ? 0x19f : k[stage % 5]; }   // constructor: per stage type, 0x19f for the last
    void preview(App& a) {   // Render::createPlayfieldPreview(2, stage, 0x94): Challenge colours, floor 1 and wall 1, at (32, 32) in the 832 x 640 preview texture
        if (sel == prevKey && a.ssPrev) return; prevKey = sel; a.ssPrevKey = -1;
        if (!a.ssPrev) { a.ssPrev = SDL_CreateTexture(a.ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, 832, 640); SDL_SetTextureBlendMode(a.ssPrev, SDL_BLENDMODE_BLEND); }
        SDL_SetRenderTarget(a.ren, a.ssPrev); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 0); SDL_RenderClear(a.ren);
        a.board(stages.list[sel].st, 1, 1, {32, 32}); SDL_RenderSetViewport(a.ren, nullptr); SDL_SetRenderTarget(a.ren, nullptr);
    }
    void render(App& a) {
        static const int tm[48] = {0,1,2,3,4,4,4,4,5,6,7,8,9,10,4,4,11,12,4,4,13,14,4,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,4,4,4,33,34,35,36};   // tile map resource 0x126: 8 x 6 tiles of 128 px
        for (int r = 0; r < 6; r++) for (int c = 0; c < 8; c++) rt(a, 28, tm[r * 8 + c], (float)(c * 128), (float)(r * 128), 128, 128);
        box(a, 34, 1, 208, 50);   // header frame +0xa1c = 1 ("Stage Challenge")
        size(a, 38, 0, 208, 247); size(a, 38, 1, 548, 361); size(a, 38, 2, 508, 351);
        const Sheet* cells = a.imgSheet(31); const int cw = cells->box[0].x, chh = cells->box[0].y - 2, mw = cells->box[4].x - 2, mh = cells->box[4].y - 2;
        const bool ja = a.lang == 5;
        for (int i = 0; i < kStages; i++) {
            const Item t = item(a, i); box(a, 31, i == sel ? 1 : 0, (float)t.x, (float)t.y);
            std::string label; int al = 255;
            if (i == kFinal) { if (const std::string* s = a.hdString(0x17e)) label = *s; al = finalAvailable() ? 255 : 100; }
            else { char b[8]; snprintf(b, sizeof b, "%c%d", 'A' + i % 5, i / 5 + 1); label = b; }
            text(a, label, (float)(t.x + cw / 2), (float)(t.y + (ja ? 4 : 1)), 255, 255, 255, al, 0);
            if ((progress.mask >> i) & 1) box(a, 31, 4, (float)(t.x + (cw - 2) / 2 - mw / 2), (float)(t.y + chh / 2 - mh / 2));   // VMU::isChallengeCleared
        }
        box(a, 29, 1, 208, 453);
        auto clock = [&](int s, float y) {   // ':' centred, minutes right-aligned ("%02d "), seconds left-aligned (" %02d"), all at x 446
            char m[16], sc[16]; snprintf(m, sizeof m, "%02d ", s / 60); snprintf(sc, sizeof sc, " %02d", s % 60);
            text(a, ":", 446, y, 255, 255, 255, 255, 0); text(a, m, 446, y, 255, 255, 255, 255, 2); text(a, sc, 446, y, 255, 255, 255, 255, 1); };
        clock((int)progress.best[sel], 458); clock(total(progress), 505);
        box(a, 30, 0, 548, 292);
        if (const std::string* s = a.hdString(titleKey(sel))) text(a, *s, 682, (float)(299 + (ja ? 3 : 0)), 0, 0, 0, 255, 0);
        if (a.uiLog) { char t[100]; snprintf(t, sizeof t, "RT %.1f %.1f %d %d %d", 564.0, 367.0, 234, 188, 255); a.uiLog->push_back(t); }
        else if (a.ssPrev) { SDL_Rect d{564, 367, 234, 188}; SDL_RenderCopy(a.ren, a.ssPrev, nullptr, &d); }
        { const Item b = item(a, 25); size(a, 17, 0, (float)b.x, (float)b.y); }
        if (phase == 0x28 || phase == 0x2a) {   // fade: alpha = timer / 500000 * 255
            const int al = (int)(timer / 500000.0 * 255.0);
            if (a.uiLog) { char t[100]; snprintf(t, sizeof t, "FR 0 0 %d %d %d", GW, GH, al); a.uiLog->push_back(t); } else a.fillRect(0, 0, GW, GH, 0, 0, 0, al);
        }
    }
    // ---- the phone layout (iOS 1.1.2 ChallengeSelectScreen, device class 7: handleInput 0x3d4ec, init 0x3d910, render 0x3df0c)
    App::RetList list;
    float pitch(App& a) const { return a.lang == 5 ? 51.5f : 48.0f; }
    App::Wide phoneName(App& a, int stage, bool label) {
        static constexpr int key[6] = {0x1d3, 0x1d6, 0x1d9, 0x1db, 0x1de, 0x1e1}; App::Wide t;
        if (label) { if (stage == kFinal) t = a.retText(0x1bf); else t = {(uint16_t)('A' + stage % 5), (uint16_t)('1' + stage / 5)}; t.push_back(':'); t.push_back(' '); }
        const App::Wide& name = a.retText(key[stage == kFinal ? 5 : stage % 5]); t.insert(t.end(), name.begin(), name.end()); return t;
    }
    int lastOpen() const { return finalAvailable() ? kFinal : kFinal - 1; }
    void phoneSelect(App& a, int row) { row = std::clamp(row, 0, lastOpen()); if (row != sel) { sel = row; a.playSfx(0); } list.show(sel, pitch(a)); }
    void phoneLeave(App& a, bool toMenu) { a.playSfx(toMenu ? 3 : 2); chosen = sel; leaveBack = toMenu; timer = 0; phase = 0x2a; list.dragging = false; }
    void phoneEvent(App& a, const SDL_Event& e) {
        const MenuPress press(e);
        if (press.cancel) { phoneLeave(a, true); return; }
        if (press.ok) { phoneLeave(a, false); return; }
        if (press.dy || press.dx || press.page) { phoneSelect(a, sel + press.dy + 5 * (press.dx ? press.dx : press.page)); return; }
        if (e.type == SDL_MOUSEWHEEL && e.wheel.y) { phoneSelect(a, sel - (e.wheel.y > 0 ? 1 : -1)); return; }
        int px, py; if (!a.retPoint(e, px, py)) return;
        if (e.type == SDL_MOUSEMOTION) { list.drag(py, kStages, pitch(a)); return; }
        if (e.type == SDL_MOUSEBUTTONUP) { if (list.dragging) { list.drag(py, kStages, pitch(a)); sel = std::min(list.release(pitch(a)), lastOpen()); list.show(sel, pitch(a)); } return; }
        auto in = [&](int x, int y, int w, int h) { return px >= x && px <= x + w && py >= y && py <= y + h; };
        if (in(0, 556, 84, 84)) phoneLeave(a, true); else if (in(876, 556, 84, 84) || in(546, 278, 360, 270)) phoneLeave(a, false);
        else if (App::RetList::inside(px, py)) list.press(py);
    }
    void phoneDraw(App& a) {
        const bool ja = a.lang == 5; const int font = ja ? 0 : 2; const float size = ja ? 1.5f : 0.7f; const SDL_Color black{0, 0, 0, 255}, white{255, 255, 255, 255}; if (!list.dragging) list.show(sel, pitch(a));
        a.retBegin(); a.retTiles(0x24, 9, 0, 0); a.retQuad(0x2a, 1, 24, 8);
        a.retTiles(0x2f, 0, 24, 104); a.retTiles(0x30, 1, 534, 274); a.retQuad(0x2e, 0, 474, 270);
        a.drawRetList(list, kStages, pitch(a), ja ? 38.0f : 43.0f, ja ? -10.0f : 0.0f, [&](int i, float y) { a.retPrint(font, phoneName(a, i, true), ja ? 86.0f : 96.0f, y, {0, 0, 0, (Uint8)(i == kFinal && !finalAvailable() ? 100 : 255)}, ja ? 1.5f : 0.75f, 1); },
                      [&](int i) { return (progress.mask >> i) & 1; });
        a.retQuad(0x25, 1, 24, 420);
        auto clock = [&](int s, float y) { char m[16], sc[16]; snprintf(m, sizeof m, "%02d ", s / 60); snprintf(sc, sizeof sc, " %02d", s % 60);
            a.retPrint(font, App::wide(":"), 380, y, white, size, 0); a.retPrint(font, App::wide(m), 380, y, white, size, 2); a.retPrint(font, App::wide(sc), 380, y, white, size, 1); };
        clock((int)progress.best[sel], ja ? 432.0f : 428.0f); clock(total(progress), ja ? 500.0f : 496.0f);
        a.retQuad(0x26, 0, 534, 178); a.retPrint(font, phoneName(a, sel, false), 556, ja ? 196.0f : 188.0f, black, size, 1);
        a.drawRetPreview(stages.list[sel].st, 1, 1);
        a.retQuad(0x18, 0, 0, 556); a.retQuad(0x18, 1, 876, 556); a.retFade(timer);
    }
    void draw(App& a, float) override {
        if (a.retReady()) { phoneDraw(a); return; }
        preview(a); SDL_RenderSetLogicalSize(a.ren, GW, GH);
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren); render(a);
    }
    void start(App& a, int stage) { a.playSfx(2); chosen = stage; leaveBack = false; timer = 0; phase = 0x2a; }
    void tap(App& a, int hit) {   // handleInput, iPad branch, state 0x29
        const int before = lastItem; if (hit >= 0) lastItem = hit;   // AppScreen::updateMenuItemFromTouchEvent moves the current item first
        if (hit == 25) { a.playSfx(3); leaveBack = true; timer = 0; phase = 0x2a; return; }
        if (hit == kFinal && !finalAvailable()) return;
        if (before != hit) { a.playSfx(0); sel = hit; preview(a); } else start(a, hit);
    }
    void event(App& a, const SDL_Event& e) override {
        if (phase != 0x29) return;
        if (a.retReady()) { phoneEvent(a, e); return; }
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            float lx, ly; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly); const int px = (int)lx, py = (int)ly;
            int hit = -1; for (int i = 0; i <= 25 && hit < 0; i++) { const Item t = item(a, i); if (t.x <= px && px <= t.x + t.w && t.y <= py && py <= t.y + t.h) hit = i; }   // inclusive rects, first match
            if (hit >= 0) { tap(a, hit); return; }
            if (px >= 0x234 && px <= 0x31e && py >= 0x16f && py <= 0x22b && !(sel == kFinal && !finalAvailable())) start(a, sel);   // the preview (+0x1438..+0x1444) starts the selected stage
            return;
        }
        // Port additions (keys and pads): move the selection like a tap on another stage, confirm like a second tap, back like the arrow.
        int dir = 0; bool ok = false, cancel = false;
        if (e.type == SDL_KEYDOWN && !e.key.repeat) { const SDL_Keycode k = e.key.keysym.sym; dir = k == SDLK_LEFT ? -1 : k == SDLK_RIGHT ? 1 : k == SDLK_UP ? -5 : k == SDLK_DOWN ? 5 : 0; ok = k == SDLK_RETURN || k == SDLK_SPACE; cancel = k == SDLK_ESCAPE || k == SDLK_BACKSPACE; }
        else if (e.type == SDL_CONTROLLERBUTTONDOWN) { const int b = e.cbutton.button; dir = b == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? -1 : b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? 1 : b == SDL_CONTROLLER_BUTTON_DPAD_UP ? -5 : b == SDL_CONTROLLER_BUTTON_DPAD_DOWN ? 5 : 0; ok = b == SDL_CONTROLLER_BUTTON_A || b == SDL_CONTROLLER_BUTTON_START; cancel = b == SDL_CONTROLLER_BUTTON_B; }
        if (cancel) tap(a, 25);
        else if (ok) { lastItem = sel; tap(a, sel); }
        else if (dir) { int t = sel + dir; if (t < 0 || t >= kStages) return; if (t == kFinal && !finalAvailable()) return; lastItem = sel; tap(a, t); }
    }
    void tick(App& a) override {   // process: fade in 0.5 s, then song 5; fade out 0.5 s, then the game (0x12) or the menu (4)
        if (phase == 0x28) { timer -= 16384.0; if (timer <= 0) { timer = 0; phase = 0x29; } }
        else if (phase == 0x2a) { timer += 16384.0; if (timer >= 500000.0) { timer = 500000.0; leave = true; } }
        (void)a;
    }
    int music() override { return phase == 0x28 ? -1 : 5; }
    const char* next() override { if (!leave) return nullptr; leave = false; if (leaveBack) return "MENU"; if (gApp) gApp->nextStage = chosen; return "CHALLENGE_FROM_SELECT"; }
};

static bool hdChallengeSelectOk(App& a) { return HdChallengeSelectMode::ok(a); }

struct DcBattleSetupMode : Screen {
    int phase = 0, col = 0, row = 0, stage = 0, points = 3, ticks = 0; bool team = false; bool human[4] = {true, false, false, false}; int type[4] = {0, 0, 0, 0};
    bool cpuPopup = false; int cpuPopupCursor = 0;
    Stages stages; const char* destination = nullptr; bool leave = false;
    static bool available(App& a) { return a.dcLook && a.dcBattleSetup.tex && a.dcBattleSetup.fr.size() >= 30 && a.useModels3d(); }
    bool load(App& a) { return loadBattleBoards(a.root, stages, a.gbaBattleBoards()) && stages.list.size() >= 24; }   // boards 0..23 and Random (chosenStage)
    void resume(const App::BattleReturn& r) { phase = 1; team = r.team; stage = r.stage; points = r.points; for (int i = 0; i < 4; ++i) { human[i] = r.human[i]; type[i] = r.type[i]; } }
    int level(int p) const { return human[p] ? -1 : (type[p] == 5 ? -2 : type[p]); }   // -1 human, -2 none
    bool canStart() const { for (int p = 0; p < 4; ++p) if (human[p]) return true; return false; }
    void act(App& a, int what) {   // 0 activate, 1 start game, 2 back, 3 points -1, 4 points +1
        if (phase == 0) {
            if (cpuPopup) {
                if (what == 0) { human[col] = false; type[col] = cpuPopupCursor; cpuPopup = false; a.playSfx(1); }
                else if (what == 2) { cpuPopup = false; a.playSfx(3); }
                else if (what == 1) { cpuPopup = false; if (canStart()) { a.playSfx(2); phase = 1; } else a.playSfx(0x13); }
                return;
            }
            if (what == 2) { leave = true; return; }
            if (what == 1) { if (canStart()) { a.playSfx(2); phase = 1; } else a.playSfx(0x13); return; }
            if (what != 0) return;
            if (row == 0) { human[col] = true; a.playSfx(1); }
            else if (row == 1) { human[col] = false; a.playSfx(1); }
            else if (row == 2) { human[col] = false; cpuPopup = true; cpuPopupCursor = type[col]; a.playSfx(1); }
            else { int& h = a.settings.handicap[col]; h = (h + 1) % 6; a.saveSettings(); a.playSfx(1); }   // port row: the GBA handicap (0x08003466), humans only
        } else {
            if (what == 2) { phase = 0; return; }
            if (what == 3) points = std::max(1, points - 1);
            else if (what == 4) points = std::min(5, points + 1);
            else if (what == 0 || what == 1) { a.playSfx(2); destination = "DC_BATTLE_MATCH"; }
        }
    }
    void event(App& a, const SDL_Event& e) override {
        int d = -1;   // 0 up 1 down 2 left 3 right
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            switch (e.key.keysym.sym) {
            case SDLK_UP: case SDLK_w: d = 0; break; case SDLK_DOWN: case SDLK_s: d = 1; break;
            case SDLK_LEFT: case SDLK_a: d = 2; break; case SDLK_RIGHT: case SDLK_d: d = 3; break;
            case SDLK_RETURN: case SDLK_SPACE: act(a, 0); return;
            case SDLK_TAB: act(a, 1); return;
            case SDLK_ESCAPE: act(a, 2); return;
            case SDLK_LEFTBRACKET: act(a, 3); return; case SDLK_RIGHTBRACKET: act(a, 4); return;
            default: return; }
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP: d = 0; break; case SDL_CONTROLLER_BUTTON_DPAD_DOWN: d = 1; break;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: d = 2; break; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: d = 3; break;
            case SDL_CONTROLLER_BUTTON_A: act(a, 0); return; case SDL_CONTROLLER_BUTTON_Y: act(a, 1); return;
            case SDL_CONTROLLER_BUTTON_B: act(a, 2); return;
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: act(a, 3); return; case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: act(a, 4); return;
            default: return; }
        } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            float lx, ly; SDL_RenderSetLogicalSize(a.ren, 640, 480); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
            if (phase == 0) {
                static const int x0[4] = {42, 194, 346, 495}, plate[4] = {52, 204, 356, 505};
                if (cpuPopup) {
                    static const int py[6] = {230, 254, 278, 302, 334, 366};
                    bool hit = false;
                    if (lx >= plate[col] - 8 && lx < plate[col] + 118) {
                        for (int i = 0; i < 6; ++i) if (ly >= py[i] - 2 && ly < py[i] + 26) { cpuPopupCursor = i; act(a, 0); hit = true; break; }
                    }
                    if (!hit) { cpuPopup = false; a.playSfx(3); }
                    return;
                }
                if (ly >= 394 && ly <= 470) {
                    if (lx >= 180 && lx < 298) act(a, 0);
                    else if (lx >= 298 && lx < 472) act(a, 1);
                    else if (lx >= 472 && lx <= 636) act(a, 2);
                    return;
                }
                if (lx >= 340 && lx < 620 && ly >= 36 && ly < 88) { act(a, 1); return; }
                for (int c = 0; c < 4; ++c) {
                    if (lx < x0[c] - 6 || lx >= x0[c] + 134) continue;
                    const int r = ly >= 128 && ly < 182 ? 0 : ly >= 188 && ly < 231 ? 1 : ly >= 231 && ly < 274 ? 2 : ly >= kHcapY - 4 && ly < kHcapY + 40 ? 3 : -1;
                    if (r >= 0) { col = c; row = r; act(a, 0); }
                }
            } else {
                if (ly >= 402 && ly <= 470 && lx >= 128 && lx <= 360) {
                    if (lx >= 238) { a.playSfx(3); act(a, 2); }
                    else act(a, 1);
                    return;
                }
                if (ly >= 294 && ly < 350 && lx >= 8 && lx < 336) {
                    if (lx < 110) { act(a, 3); a.playSfx(0); }
                    else { act(a, 4); a.playSfx(0); }
                    return;
                }
                if (ly >= 366 && ly < 402 && lx >= 8 && lx < 350) {
                    act(a, lx < 180 ? 3 : 4); a.playSfx(0);
                    return;
                }
                if (lx >= 356 && lx < 624 && ly >= 236 && ly < 438) { act(a, 1); return; }
                for (int i = 0; i < 25; ++i) {
                    const int x = 36 + 54 * (i % 5), y = 115 + 34 * (i / 5);
                    if (lx >= x - 4 && lx < x + 48 && ly >= y - 2 && ly < y + 32) {
                        if (stage == i) act(a, 0); else { stage = i; a.playSfx(1); }
                        break;
                    }
                }
            }
            return;
        } else return;
        if (phase == 0) {
            if (cpuPopup) {
                if (d == 0) { cpuPopupCursor = (cpuPopupCursor + 5) % 6; a.playSfx(0); }
                else if (d == 1) { cpuPopupCursor = (cpuPopupCursor + 1) % 6; a.playSfx(0); }
                return;
            }
            if (d == 2) col = (col + 3) % 4; else if (d == 3) col = (col + 1) % 4; else if (d == 0) row = (row + 3) % 4; else row = (row + 1) % 4;
        } else {
            stage = (stage + (d == 2 ? 24 : d == 3 ? 1 : d == 0 ? 20 : 5)) % 25;   // Left and Right run on through the numbers, 1 to 25 and round (RAM 0x1ae8bc in Flycast)
        }
        a.playSfx(0);
    }
    void tick(App&) override { ++ticks; }
    const char* next() override { if (leave) { leave = false; return "MENU"; } return std::exchange(destination, nullptr); }
    int chosenStage(uint32_t seed) const { return stage == 24 ? (int)(seed % 24u) : stage; }
    static constexpr int kHcapY = 280;   // port row under the CPU type: the handicap (the Human/Computer button plate, which has a full border; BIOS font)
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        const Sheet& sh = a.dcBattleSetup;
        auto put = [&](int f, int x, int y) { const SDL_Rect& r = sh.fr[f]; const SDL_Rect d{x, y, r.w, r.h}; SDL_RenderCopy(a.ren, sh.tex, &r, &d); };
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        if (phase == 0) {
            { const SDL_Rect& r = sh.fr[0]; const SDL_Rect src{r.x, r.y, 640, 480}, dst{0, 0, 640, 480}; SDL_RenderCopy(a.ren, sh.tex, &src, &dst); }
            put(team ? 4 : 2, 16, 32); put(team ? 5 : 3, 528, 32);
            static const int x0[4] = {42, 194, 346, 495}, plate[4] = {52, 204, 356, 505}, text[4] = {60, 212, 364, 513}, hx[4] = {57, 209, 361, 510}, cx[4] = {48, 200, 352, 501};
            for (int c = 0; c < 4; ++c) { put(human[c] ? 11 : 10, x0[c], 136); put(human[c] ? 10 : 11, x0[c], 195); }
            put(6, 348, 48);
            for (int c = 0; c < 4; ++c) { put(9, plate[c], 231); put(12 + type[c], text[c], 231); put(7, hx[c], 142); put(8, cx[c], 202); }
            static const int kFrameX[4] = {29, 180, 331, 482};
            for (int c = 0; c < 4; ++c) {   // handicap 0-5 (applies to human players)
                // A complete button: the background art holds the purple frame around each column's Human plate, so that area is drawn again here with the plate on top.
                // The level tab (9) hangs from the Computer plate and has no top edge of its own.
                const SDL_Rect& page = sh.fr[0]; const SDL_Rect src{page.x + kFrameX[c], page.y + 130, 131, 44}, dst{kFrameX[c], 130 + kHcapY - 136, 131, 44};
                SDL_RenderCopy(a.ren, sh.tex, &src, &dst); put(10, x0[c], kHcapY);
                if (a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() == 95) { char s[16]; snprintf(s, sizeof s, "Handicap %d", a.settings.handicap[c]); int x = x0[c] + 11;
                    SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 0, 0, 0);
                    for (const char* q = s; *q; ++q) { const unsigned char ch = (unsigned char)*q; if (ch > 0x20 && ch <= 0x7e) { const SDL_Rect d{x, kHcapY + 7, 8, 18}; SDL_RenderCopy(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[ch - 0x20], &d); } x += 8; }
                    SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 255, 255, 255); }
            }
            if (cpuPopup) {   // Flycast 4P Battle Select Players (local/night21/dc_cpu_popup2/run/p__01900.bmp): 6-entry list with 2 dashed dividers
                static const int py[6] = {230, 254, 278, 302, 334, 366};
                const int bx = plate[col] - 2, by = 226, bw = 112, bh = 170;
                SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255);
                const SDL_Rect bg{bx, by, bw, bh}; SDL_RenderFillRect(a.ren, &bg);
                SDL_SetRenderDrawColor(a.ren, 40, 40, 108, 255);
                SDL_RenderDrawRect(a.ren, &bg);
                for (int dy : {328, 360}) for (int x = bx + 6; x < bx + bw - 8; x += 6) SDL_RenderDrawLine(a.ren, x, dy, x + 3, dy);
                for (int i = 0; i < 6; ++i) put(12 + i, text[col], py[i]);
                SDL_SetRenderDrawColor(a.ren, 255, 200, 0, 255);
                const SDL_Rect hi{bx - 1, py[cpuPopupCursor] + 1, bw + 2, 24}; SDL_RenderDrawRect(a.ren, &hi);
                const SDL_Rect hi2{bx, py[cpuPopupCursor] + 2, bw, 22}; SDL_RenderDrawRect(a.ren, &hi2);
            }
            if (a.dcCursors.tex && !a.dcCursors.fr.empty()) {   // the blue pointer at the focused button
                static const int fy[4] = {160, 219, 255, kHcapY + 24};
                const SDL_Rect& r = a.dcCursors.fr[0]; const SDL_Rect d{x0[col] + 100, fy[cpuPopup ? 1 : row], 32, 32}; SDL_RenderCopy(a.ren, a.dcCursors.tex, &r, &d);
            }
        } else {
            { const SDL_Rect& r = sh.fr[1]; SDL_RenderCopy(a.ren, sh.tex, &r, nullptr); }
            put(team ? 4 : 2, 16, 32); put(team ? 5 : 3, 528, 32);
            for (int i = 0; i < 25; ++i) put(i == stage ? 18 : 19, 36 + 54 * (i % 5), 115 + 34 * (i / 5));
            if (a.dcCursors.tex && !a.dcCursors.fr.empty()) {
                const SDL_Rect& cr = a.dcCursors.fr[0];
                const SDL_Rect cd{36 + 54 * (stage % 5) + 34, 115 + 34 * (stage / 5) + 18, 32, 32};
                SDL_RenderCopy(a.ren, a.dcCursors.tex, &cr, &cd);
            }
            put(20, 32, 112); put(21, 16, 300); put(22, 16, 372); put(23 + points - 1, 88, 304);
            const SDL_Rect aperture{364, 244, 252, 187}; SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderFillRect(a.ren, &aperture);
            const Stage& st = stages.list[(size_t)stage < stages.list.size() ? stage : 0].st;   // "?" has a board of its own, the 25th
            a.board(st, 0, 0, ChallengeSelectMode::preview);   // Battle boards: floor yuka01 (purple and tan), wall colour 0
            const Model3D* lids[] = {a.models3d.find("lid1"), a.models3d.find("lid2"), a.models3d.find("lid3"), a.models3d.find("lid4")};
            for (int r = 0; r < kRows; ++r) for (int c = 0; c < kCols; ++c) {
                const int tile = st.tiles[r * kCols + c];
                if (tile < 1 || tile > 4 || !lids[tile - 1]) continue;
                const int half = team ? (tile - 1) & 1 : tile - 1;   // Team Battle: both rockets of a team show blue over red or orange over green (Flycast, local/setup_speed/bq/t)
                a.models3d.drawDcRocketDome(a.ren, *lids[half], {ChallengeSelectMode::preview.x(c + 0.5f), ChallengeSelectMode::preview.y(r + 0.5f)}, ChallengeSelectMode::preview.camera, ChallengeSelectMode::preview.cell / 15.0f, 1.0f, ChallengeSelectMode::preview.cameraDistance, team ? lids[half + 2] : nullptr);
            }
            if (stage == 24 && sh.fr.size() > 30) { SDL_RenderSetClipRect(a.ren, &aperture); put(30, 372, 264); SDL_RenderSetClipRect(a.ren, nullptr); }   // BATTLE_textr, quad from the Flycast draw list (local/setup_speed/bq/q)
            else if (stage == 24) {   // a setup made before 2026-12-24 has no picture: Flycast Team Battle Stage Select '?' preview (local/night22/dc_setup_cap/team4__02230.bmp)
                auto centered = [&](const char* s, int y, int h) {
                    const int x = aperture.x + (aperture.w - a.textWidth(s, h)) / 2;
                    a.text(s, x + 2, y + 2, h, 24);
                    a.text(s, x, y, h, 255);
                };
                centered("?", 266, 92);
                centered("Random", 316, 44);
            }
        }
    }
};

static void stageJigsaw(App& a) {   // Stage Select's jigsaw: tilemap resource 0x126 (HD ccrpad rec 880), 8 x 6 tiles of 128 px
    static const int tm[48] = {0,1,2,3,4,4,4,4,5,6,7,8,9,10,4,4,11,12,4,4,13,14,4,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,4,4,4,33,34,35,36};
    for (int r = 0; r < 6; r++) for (int c = 0; c < 8; c++) a.rtex(a.ssBg, tm[r * 8 + c], (float)(c * 128), (float)(r * 128), 128, 128);
}
#include "gba_char_edit_mode.hpp"
#include "online_text.hpp"
#include "net_pages.hpp"
#include "dc_net_mode.hpp"
#include "mobile_net_mode.hpp"

struct StageSelectMode : Screen {
    Stages stages; int cur = 0, page = 0; bool go = false, back = false; static constexpr int COLS = 5, ROWS = 4, PER = COLS * ROWS;
    bool onBackButton(App& a) override {
        if (!dc() && (phone() || orig())) {
            if (phase == 0x21) { a.playSfx(3); chosen = 27; leaveBack = true; timer = 0; phase = 0x22; }
            return true;
        }
        back = true;
        a.playSfx(3);
        return true;
    }
    bool dc() const { return gApp && gApp->dcLook && gApp->dcPuzzleSelect.tex && !stages.list.empty(); }
    static bool mainSet() { return !gApp || gApp->stageSet == 0; }
    int groups() const { return ((int)stages.list.size() + 24) / 25; }
    // Neither original has other sets on this screen. They use its own groups of 25, all open, and a button in the menu's own bar art goes to the next installed set.
    std::vector<int> sets;
    void findSets() { sets.clear(); for (const int set : kStageSetOrder) { Stages s; if (set == (gApp ? gApp->stageSet : 0) || loadStageSet(rootDir, set, s, gApp && gApp->gbaPuzzleMain())) sets.push_back(set); } }
    std::string setLabel() const { return stageSetName(gApp ? gApp->stageSet : 0); }
    void cycleSet(App& a) {
        if (!gApp || sets.size() < 2 || (!dc() && (phone() || orig()) && phase != 0x21)) return;
        const size_t at = (size_t)(std::find(sets.begin(), sets.end(), gApp->stageSet) - sets.begin());
        for (size_t k = 1; k < sets.size(); ++k) {
            const int set = sets[(at + k) % sets.size()]; Stages candidate;
            if (!loadStageSet(rootDir, set, candidate, gApp->gbaPuzzleMain())) continue;
            gApp->stageSet = set; stages = std::move(candidate);
            page = cur = sel = selPage = lastItem = 0; prevKey = -1; phase = 0x21; timer = 0;
            a.playSfx(1); return;
        }
    }
    void dcGroup(App& a, int delta) {
        int group = cur / 25 + delta;
        if (!mainSet() && groups() > 1) group = (group + groups()) % groups();
        if (group < 0 || group > (mainSet() ? a.maxStage() : groups() - 1)) { a.playSfx(0x13); return; }
        cur = std::min(group * 25 + cur % 25, (int)stages.list.size() - 1); a.playSfx(1);
    }
    void dcEvent(App& a, const SDL_Event& e) {
        // Live original selector: Up or Left from 01 wraps to 25, rather
        // than carrying a column through modulo arithmetic (up00049.state).
        const int here = std::min(25, (int)stages.list.size() - cur / 25 * 25);   // boards in this group (an imported or DLC pack can end early)
        auto move = [&](int delta) { int selected = cur % 25 + delta; selected = selected < 0 ? here - 1 : selected >= here ? 0 : selected; cur = cur / 25 * 25 + selected; a.playSfx(0); };
        if (e.type == SDL_KEYDOWN) {
            switch (e.key.keysym.sym) {
            case SDLK_LEFT: move(-1); break; case SDLK_RIGHT: move(1); break;
            case SDLK_UP: move(-5); break; case SDLK_DOWN: move(5); break;
            case SDLK_PAGEUP: dcGroup(a, -1); break; case SDLK_PAGEDOWN: dcGroup(a, 1); break; case SDLK_TAB: cycleSet(a); break;
            case SDLK_RETURN: case SDLK_SPACE: go = true; break; case SDLK_ESCAPE: back = true; break;
            }
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: move(-1); break; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: move(1); break;
            case SDL_CONTROLLER_BUTTON_DPAD_UP: move(-5); break; case SDL_CONTROLLER_BUTTON_DPAD_DOWN: move(5); break;
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: dcGroup(a, -1); break;
            case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: dcGroup(a, 1); break; case SDL_CONTROLLER_BUTTON_X: cycleSet(a); break;
            case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_Y: case SDL_CONTROLLER_BUTTON_START: go = true; break;
            case SDL_CONTROLLER_BUTTON_B: back = true; break;
            }
        } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            SDL_RenderSetLogicalSize(a.ren, 640, 480); float x, y;
            ccrWindowToLogical(a.ren, e.button.x, e.button.y, &x, &y);
            if (y >= 292 && y < 348) { if (x >= 4 && x < 96) { dcGroup(a, -1); return; } else if (x >= 240 && x < 344) { dcGroup(a, 1); return; } }
            if (sets.size() > 1 && x >= 372 && x < 624 && y >= 440) { cycleSet(a); return; }
            for (int i = 0; i < here; ++i) {
                const int cx = 36 + 54 * (i % 5), cy = 115 + 34 * (i / 5);
                if (x >= cx - 4 && x < cx + 48 && y >= cy - 3 && y < cy + 31) {
                    if (cur % 25 == i) go = true; else { cur = cur / 25 * 25 + i; a.playSfx(0); }
                    return;
                }
            }
            if (x >= 356 && x < 624 && y >= 168 && y < 438) { go = true; return; }
            if (x >= 16 && x < 364 && y >= 394 && y < 466) {
                if (x >= 238) back = true; else if (x >= 120) go = true;
            }
        }
    }
    void dcDraw(App& a) {
        SDL_RenderSetLogicalSize(a.ren, 640, 480);
        clearDcWhite(a.ren);
        const Sheet& sh = a.dcPuzzleSelect;
        auto part = [&](int frame, int x, int y) {
            const SDL_Rect& src = sh.fr[frame]; const SDL_Rect dst{x, y, src.w, src.h};
            SDL_RenderCopy(a.ren, sh.tex, &src, &dst);
        };
        // Real selector packets a00249.state, 0x19bd59b..0x19bee9b.
        part(0, 0, 0); part(1, 16, 32); part(2, 528, 32);
        part(3, 16, 372); part(4, 16, 300); part(5, 356, 168);
        const int first = cur / 25 * 25, here = std::min(25, (int)stages.list.size() - first);
        for (int i = 0; i < here; ++i) part(i == cur % 25 ? 8 : 7, 36 + 54 * (i % 5), 115 + 34 * (i / 5));
        for (int i = 0; i < here; ++i) if (a.isCleared(stages, first + i)) part(a.stageSet == 0 && sh.fr.size() > 14 && a.isExcellent(first + i) ? 14 : 9, 43 + 54 * (i % 5), 112 + 34 * (i / 5));   // 0x8c0240f4: a star where panels were left over, else a check
        if (here == 25) part(6, 32, 112);
        else {   // the sheet of printed numbers only has 25: show the rows and cells that exist
            const SDL_Rect& src = sh.fr[6];
            for (int i = 0; i < here; ++i) { const SDL_Rect cell{src.x + 4 + 54 * (i % 5), src.y + 3 + 34 * (i / 5), i % 5 == 4 ? src.w - 220 : 54, 34}, dst{36 + 54 * (i % 5), 115 + 34 * (i / 5), cell.w, 34}; SDL_RenderCopy(a.ren, sh.tex, &cell, &dst); }
        }
        auto bios = [&](const std::string& t, int x, int y, SDL_Color c) {
            if (a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() >= 95) {
                SDL_SetTextureColorMod(a.dcBiosAnsi.tex, c.r, c.g, c.b);
                for (size_t k = 0; k < t.size(); ++k) if (t[k] > 0x20 && t[k] < 0x7f) { const SDL_Rect d{x + 12 * (int)k, y, 12, 24}; SDL_RenderCopy(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[t[k] - 0x20], &d); }
                SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 255, 255, 255);
            } else { SDL_SetRenderDrawColor(a.ren, c.r, c.g, c.b, 255); drawBitmapFallbackText(a.ren, t.c_str(), x, y); }
        };
        if (mainSet()) part(10 + cur / 25, 95, 304);
        else {   // the plate has the Japanese "Normal" drawn in; the game's own labels cover it
            const SDL_Rect label{84, 305, 168, 26}; SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255); SDL_RenderFillRect(a.ren, &label);
            const std::string g = stageGroupName(a.stageSet, cur / 25); bios(g, 188 - 6 * (int)g.size(), 307, {0, 0, 0, 255}); }
        if (sets.size() > 1 && DcModeSelect::available(a)) {
            const SDL_Rect& bar = a.dcModeSelect.fr[DcModeSelect::BlueRocket]; const SDL_Rect dst{376, 440, bar.w, bar.h}; SDL_RenderCopy(a.ren, a.dcModeSelect.tex, &bar, &dst);
            const std::string t = "X:" + setLabel(); bios(t, 376 + 104 - 6 * (int)t.size(), 445, {255, 255, 255, 255});
        }
        // Original hint uses BIOS glyphs. Keep a readable ASCII fallback for disc-only installs without a BIOS.
        if (!mainSet()) a.drawTitle(stageTitle(stages.list[cur]), 374.0f, 191.0f, 238.0f, 24.0f, 2, 1, {32, 32, 64, 255});
        std::string hint = !mainSet() ? std::string() : a.dcTitles.size() == 100 && cur < 100 ? a.dcTitles[cur] : stages.list[cur].title;
        while (!hint.empty() && (hint.back() == ' ' || hint.back() == '\0')) hint.pop_back();
        bool asciiHint = true; for (unsigned char c : hint) if (c < 0x20 || c > 0x7e) asciiHint = false;
        bool sjisHintReady = a.dcBiosSjis.tex && !a.dcSjisCodes.empty();
        for (size_t i = 0; sjisHintReady && i < hint.size(); ++i) {
            const unsigned char c = hint[i];
            if ((c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xef)) {
                if (i + 1 >= hint.size()) { sjisHintReady = false; break; }
                const uint16_t code = (uint16_t)(c << 8 | (unsigned char)hint[++i]);
                const auto it = std::lower_bound(a.dcSjisCodes.begin(), a.dcSjisCodes.end(), code);
                if (it == a.dcSjisCodes.end() || *it != code || (size_t)(it - a.dcSjisCodes.begin()) >= a.dcBiosSjis.fr.size()) sjisHintReady = false;
            } else if (c >= 0x80) sjisHintReady = false;
        }
        if (!asciiHint && (!a.dcBiosAnsi.tex || !sjisHintReady)) { hint = stages.list[cur].title; while (!hint.empty() && (hint.back() == ' ' || hint.back() == '\0')) hint.pop_back(); asciiHint = true; }
        if (a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() >= 95) {
            SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 32, 32, 64);
            if (a.dcBiosSjis.tex) SDL_SetTextureColorMod(a.dcBiosSjis.tex, 32, 32, 64);
            int col = 0;
            for (size_t i = 0; i < hint.size() && col < 20; ++i) {
                const unsigned char c = hint[i];
                if ((c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xef)) {
                    if (i + 1 >= hint.size()) break;
                    const uint16_t code = (uint16_t)(c << 8 | (unsigned char)hint[++i]);
                    const auto it = std::lower_bound(a.dcSjisCodes.begin(), a.dcSjisCodes.end(), code);
                    if (a.dcBiosSjis.tex && it != a.dcSjisCodes.end() && *it == code && (size_t)(it - a.dcSjisCodes.begin()) < a.dcBiosSjis.fr.size()) {
                        const SDL_Rect dst{374 + 12 * col, 179, 24, 24}; SDL_RenderCopy(a.ren, a.dcBiosSjis.tex, &a.dcBiosSjis.fr[it - a.dcSjisCodes.begin()], &dst);
                    }
                    col += 2; continue;
                }
                const int at = col++;
                if (c > 32 && c <= 126) { const SDL_Rect dst{374 + 12 * at, 179, 12, 24}; SDL_RenderCopy(a.ren, a.dcBiosAnsi.tex, &a.dcBiosAnsi.fr[c - 32], &dst); }
            }
            SDL_SetTextureColorMod(a.dcBiosAnsi.tex, 255, 255, 255); if (a.dcBiosSjis.tex) SDL_SetTextureColorMod(a.dcBiosSjis.tex, 255, 255, 255);
        } else if (asciiHint) {
            SDL_SetRenderDrawColor(a.ren, 32, 32, 64, 255);
            for (size_t i = 0; i < hint.size() && i < 20; ++i) if (const uint8_t* glyph = font57mixed((unsigned char)hint[i]))
                for (int row = 0; row < 7; ++row) for (int bit = 0; bit < 5; ++bit) if (glyph[row] >> (4 - bit) & 1) {
                    const SDL_Rect dot{375 + (int)i * 12 + bit * 2, 183 + row * 2, 2, 2}; SDL_RenderFillRect(a.ren, &dot);
                }
        }
        const SDL_Rect aperture{364, 243, 252, 189};   // rows 243..431 are black in the Flycast frame and the walls stop there
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderFillRect(a.ren, &aperture); SDL_RenderSetClipRect(a.ren, &aperture);
        const auto& field = ChallengeSelectMode::preview; const Stage& stage = stages.list[cur].st;
        a.board(stage, 2, 2, field);   // the Dreamcast select preview keeps the tan and pink floor for every group (flyhost Hard select, 2026-11-24)
        if (const Model3D* lid = a.models3d.find("lid1"))
            for (int r = 0; r < kRows; ++r) for (int c = 0; c < kCols; ++c)
                if (stage.tiles[r * kCols + c] == T_Rocket)
                    a.models3d.drawDcPuzzlePreviewDome(a.ren, *lid, {field.x(c + 0.5f), field.y(r + 0.5f)}, field.camera, field.cell / 15.0f, field.cameraDistance);
        SDL_RenderSetClipRect(a.ren, nullptr);
    }
    // ---- the phone layout (iOS 1.1.2 StageSelectScreen, device class 7: handleInput 0xdc68, init 0xe378, render 0xf992): one group as a scrolling list, the group on a plate below it, the board beside it.
    // The set plate is ours: the group plate's own picture once more, under it.
    App::RetList list; static constexpr int kPhoneSetY = 478;
    bool phone() const { return gApp && !gApp->dcLook && !stages.list.empty() && gApp->retReady(); }
    float pitch(App& a) const { return a.lang == 5 ? 50.5f : 48.0f; }   // line height x 0.75; Japanese 23 x 1.5 + 16
    void phoneSelect(App& a, int row) { row = std::clamp(row, 0, here() - 1); if (row != sel) { sel = row; a.playSfx(0); } list.show(sel, pitch(a)); }
    void phoneGroup(App& a, int delta) {
        const int last = mainSet() ? std::min(groups() - 1, a.maxStage()) : groups() - 1; int to = selPage + delta;
        if (!mainSet() && groups() > 1) to = (to + groups()) % groups();
        if (to < 0 || to > last || groups() < 2) { a.playSfx(0x13); return; }
        selPage = to; sel = std::min(sel, here() - 1); list.show(sel, pitch(a)); a.playSfx(1);
    }
    void phoneLeave(App& a, bool toMenu) { a.playSfx(toMenu ? 3 : 2); chosen = toMenu ? 27 : sel; leaveBack = toMenu; timer = 0; phase = 0x22; list.dragging = false; }
    void phoneSet(App& a) { cycleSet(a); list.show(sel, pitch(a)); }
    void phoneEvent(App& a, const SDL_Event& e) {
        if (phase != 0x21) return;
        const MenuPress press(e);
        if (press.cancel) { phoneLeave(a, true); return; }
        if (press.ok) { phoneLeave(a, false); return; }
        if (press.page || press.dx) { phoneGroup(a, press.page ? press.page : press.dx); return; }
        if (press.dy) { phoneSelect(a, sel + press.dy); return; }
        if ((e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_TAB) || (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_X)) { phoneSet(a); return; }
        if (e.type == SDL_MOUSEWHEEL && e.wheel.y) { phoneSelect(a, sel - (e.wheel.y > 0 ? 1 : -1)); return; }
        int px, py; if (!a.retPoint(e, px, py)) return;
        if (e.type == SDL_MOUSEMOTION) { list.drag(py, here(), pitch(a)); return; }
        if (e.type == SDL_MOUSEBUTTONUP) { if (list.dragging) { list.drag(py, here(), pitch(a)); sel = std::min(list.release(pitch(a)), here() - 1); list.show(sel, pitch(a)); } return; }
        auto in = [&](int x, int y, int w, int h) { return px >= x && px <= x + w && py >= y && py <= y + h; };
        if (in(24, 410, 60, 60)) phoneGroup(a, -1); else if (in(414, 410, 60, 60)) phoneGroup(a, 1);
        else if (in(0, 556, 84, 84)) phoneLeave(a, true); else if (in(876, 556, 84, 84) || in(546, 278, 360, 270)) phoneLeave(a, false);
        else if (sets.size() > 1 && in(24, kPhoneSetY, 450, 58)) phoneSet(a);
        else if (App::RetList::inside(px, py)) list.press(py);
    }
    void phoneDraw(App& a) {
        const bool ja = a.lang == 5; const SDL_Color black{0, 0, 0, 255}; sel = std::clamp(sel, 0, here() - 1); if (!list.dragging) list.show(sel, pitch(a));
        a.retBegin(); a.retTiles(0x24, 9, 0, 0); a.retQuad(0x2a, 0, 24, 8);
        a.retTiles(0x2f, 0, 24, 104); a.retTiles(0x30, 1, 534, 274); a.retQuad(0x2e, 0, 474, 270);   // AppData::drawLevelBoxes
        auto name = [&](int row) { return mainSet() ? a.retText(0x231 + selPage * 25 + row) : App::wide(stageTitle(stages.list[selPage * 25 + row])); };
        a.drawRetList(list, here(), pitch(a), ja ? 48.0f : 43.0f, ja ? -10.0f : 0.0f, [&](int i, float y) {
            if (mainSet()) a.retPrint(ja ? 0 : 2, name(i), ja ? 106.0f : 96.0f, y, black, ja ? 1.5f : 0.75f, 1);
            else a.drawTitle(stageTitle(stages.list[selPage * 25 + i]), 96, y + 24, 356, 0.75f, 4, 1, black);
        }, [&](int i) { return a.isCleared(stages, selPage * 25 + i); });
        a.retQuad(0x29, 0, 24, 410);
        if (mainSet()) a.retPrint(ja ? 0 : 2, a.retText(0x1ed + selPage), 249, ja ? 422.95f : 416.6f, black, ja ? 1.5f : 0.7f, 0);
        else a.retPrint(2, App::wide(stageGroupName(a.stageSet, selPage)), 249, 416.6f, black, 0.7f, 0, 260);
        if (sets.size() > 1) { a.retQuad(0x29, 0, 24, (float)kPhoneSetY); a.retPrint(2, App::wide(setLabel()), 249, (float)kPhoneSetY + 6.6f, black, 0.7f, 0, 260); }
        a.retQuad(0x26, 0, 534, 178);
        if (mainSet()) a.retPrint(ja ? 0 : 2, name(sel), 734, ja ? 196.0f : 188.0f, black, ja ? 1.5f : 0.7f, 0);
        else a.drawTitle(stageTitle(stages.list[selPage * 25 + sel]), 734, 188 + 22.4f, 370, 0.7f, 4, 0, black);
        a.drawRetPreview(stages.list[selPage * 25 + sel].st, (selPage & 3) + 2, 2);
        a.retQuad(0x18, 0, 0, 556); a.retQuad(0x18, 1, 876, 556);
        a.retFade(timer);
    }
    int music() override { return dc() ? 5 : phone() || orig() ? (phase == 0x20 ? -1 : 5) : 0; }
    std::string rootDir; bool load(const std::string& root, int start) { rootDir = root; if (!loadStageSet(root, gApp ? gApp->stageSet : 0, stages, gApp && gApp->gbaPuzzleMain())) return false; findSets(); cur = start % (int)stages.list.size(); page = cur / PER; selPage = cur / 25; sel = cur % 25; lastItem = sel; return true; }
    // ---- the original iPad layout (HD 1.0 StageSelectScreen 0x10b54 grid branch, device class > 10), used for the 100 original puzzles; other stage sets keep the plain list below
    int phase = 0x20, selPage = 0, sel = 0, lastItem = 0, chosen = 0, prevKey = -1; double timer = 500000.0; bool leave = false, leaveBack = false;
    bool orig() { return gApp && gApp->ssBg.tex && gApp->ssCells.tex && gApp->hdFont1.tex && gApp->ssArrows.tex && gApp->ssPanel.tex && gApp->ssTab.tex && gApp->ssHdr.tex && gApp->ssBubble.tex && !stages.list.empty(); }
    static constexpr int kSetX = 343, kSetY = 590;   // the set button: a menu bar, centred under the panels
    int here() const { return std::min(25, (int)stages.list.size() - selPage * 25); }
    struct Item { int x, y, w, h; };
    Item item(App& a, int i) { if (i < 25) return {228 + 54 * (i % 5), 259 + 34 * (i / 5), 46, 30}; if (i == 25) return {208, 444, 40, 40}; if (i == 26) return {468, 444, 40, 40}; return {0, 768 - (a.ssArrows.sz[0].y - 2), (a.ssArrows.sz[0].x - 2), (a.ssArrows.sz[0].y - 2)}; }   // MenuItems 0..0x1b from StageSelectScreen::init
    void preview(App& a) {   // Render::createPlayfieldPreview(3, stage, 0x94): the field (floor colour (stage / 25 & 3) + 2, wall colour 2) at (32, 32) in an 832 x 640 texture
        sel = std::min(sel, here() - 1); int s = selPage * 25 + sel; if (s == prevKey && a.ssPrev) return; prevKey = s;
        if (!a.ssPrev) { a.ssPrev = SDL_CreateTexture(a.ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, 832, 640); SDL_SetTextureBlendMode(a.ssPrev, SDL_BLENDMODE_BLEND); }
        SDL_SetRenderTarget(a.ren, a.ssPrev); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 0); SDL_RenderClear(a.ren);
        a.board(stages.list[s].st, ((s / 25) & 3) + 2, 2, {32, 32}); SDL_RenderSetViewport(a.ren, nullptr); SDL_SetRenderTarget(a.ren, nullptr);
    }
    void origEvent(App& a, const SDL_Event& e) {
        if (phase != 0x21) return;   // handleInput works only in state 0x21
        const MenuPress press(e);   // like a tap on another stage, on the page arrows, a second tap, and the back arrow
        if (press.cancel) { origTap(a, 27); return; }
        if (press.page) { origTap(a, press.page < 0 ? 25 : 26); return; }
        if ((e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_TAB) || (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_X)) { cycleSet(a); return; }
        if (press.ok) { lastItem = sel; origTap(a, sel); return; }
        if (press.dx || press.dy) { const int to = sel + press.dx + 5 * press.dy; if (to >= 0 && to < here()) { lastItem = sel; origTap(a, to); } return; }
        if (e.type != SDL_MOUSEBUTTONDOWN || e.button.button != SDL_BUTTON_LEFT) return;
        float lx, ly; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly); int px = (int)lx, py = (int)ly;
        if (sets.size() > 1 && a.mnBars.tex && px >= kSetX && px <= kSetX + a.mnBars.box[0].x && py >= kSetY && py <= kSetY + a.mnBars.box[0].y) { cycleSet(a); return; }
        int hit = -1; for (int i = 0; i < 28 && hit < 0; i++) { if (i < 25 && i >= here()) continue; Item t = item(a, i); if (t.x <= px && px <= t.x + t.w && t.y <= py && py <= t.y + t.h) hit = i; }   // AppScreen::updateMenuItemFromTouchEvent: inclusive rects, first match
        origTap(a, hit, px >= 564 && px <= 798 && py >= 367 && py <= 555);   // the preview rect (this+0xa7c..0xa88)
    }
    void origTap(App& a, int hit, bool onPreview = false) {
        int before = lastItem; if (hit >= 0) lastItem = hit;
        auto startStage = [&](int it) { a.playSfx(2); chosen = it; timer = 0; phase = 0x22; leaveBack = false; };
        if (hit < 0) { if (onPreview) startStage(before); return; }
        if (!mainSet() && (hit == 25 || hit == 26)) { if (groups() < 2) { a.playSfx(0x13); return; } selPage = (selPage + groups() + (hit == 25 ? -1 : 1)) % groups(); lastItem = -1; preview(a); a.playSfx(1); return; }
        if (hit == 25) { selPage--; if (selPage < 0) { selPage = 0; a.playSfx(0x13); } else a.playSfx(1); preview(a); return; }
        if (hit == 26) { if (selPage < 3 && selPage + 1 <= a.maxStage()) { selPage++; preview(a); a.playSfx(1); } else a.playSfx(0x13); return; }
        if (hit == 27) { a.playSfx(3); chosen = 27; leaveBack = true; timer = 0; phase = 0x22; return; }
        if (before != hit) { a.playSfx(0); sel = hit; preview(a); } else startStage(hit);
    }
    void origTick(App& a) {
        if (phase == 0x20) { timer -= 16384.0; if (timer <= 0) { timer = 0; phase = 0x21; } }   // StageSelectScreen::process: fade in 0.5 s (the song 5 starts here)
        else if (phase == 0x22) { timer += 16384.0; if (timer >= 500000.0) { timer = 500000.0; leave = true; } }
    }
    void origDraw(App& a) {
        if (!a.uiLog) preview(a);
        SDL_RenderSetLogicalSize(a.ren, GW, GH);
        SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        stageJigsaw(a);
        a.rtexBox(a.ssHdr, 0, 208, 50);   // slot 0x454 frame a20 (0 = Puzzle)
        for (int k = 0; k < 3; k++) { static const int px[3] = {208, 548, 508}, py[3] = {247, 361, 351}; a.rtexScaled(a.ssPanel, k, (float)px[k], (float)py[k], a.ssPanel.sz[k].x - 2, a.ssPanel.sz[k].y - 2); }   // render 0x10b54 reads each frame's size shorts (+0x14, +0x38, +0x5c), which SetTextureAnchor reduced by 2; frame 2's box is 15 px taller than its size
        for (int i = 0; i < here(); i++) { Item t = item(a, i); a.rtexBox(a.ssCells, i == sel ? 1 : 0, (float)t.x, (float)t.y);
            char nb[16]; snprintf(nb, sizeof nb, "%d", i + 1); a.printString(nb, (float)(t.x + (a.ssCells.box[0].x) / 2), (float)t.y + 1.0f, 255, 255, 255, 255, 0.45f, 0, false, 1);
            if (a.isCleared(stages, selPage * 25 + i)) a.rtexBox(a.ssCells, 4, (float)(t.x + (a.ssCells.box[0].x - 2) / 2 - (a.ssCells.box[4].x - 2) / 2), (float)(t.y + (a.ssCells.box[0].y - 2) / 2 - (a.ssCells.box[4].y - 2) / 2)); }
        a.rtexBox(a.ssTab, 0, 208, 443);
        if (!mainSet()) a.printString(stageGroupName(a.stageSet, selPage), (float)(208 + (a.ssTab.box[0].x - 2) / 2), (float)(443 + (a.ssTab.box[0].y - 2) / 2) - (float)a.hdFont1.box[91].y * 0.275f, 0, 0, 0, 255, 0.55f, 0, false, 1);
        else { int l = selPage + 1; a.rtexBox(a.ssTab, l, (float)(208 + (a.ssTab.box[0].x - 2) / 2 - (a.ssTab.box[l].x - 2) / 2), (float)(443 + (a.ssTab.box[0].y - 2) / 2 - (a.ssTab.box[l].y - 2) / 2)); }
        a.rtexBox(a.ssBubble, 0, 548, 292);
        const std::string* nm = mainSet() ? a.hdString(0x1e8 + sel + selPage * 25) : nullptr; const std::string title = mainSet() ? std::string() : stageTitle(stages.list[selPage * 25 + sel]);
        if (nm) a.printString(*nm, 682.0f, 299.0f, 0, 0, 0, 255, 0.45f, 0, false, 1);
        else if (!mainSet() && a.hdFont1.box.size() > 91) a.drawTitle(title, 682.0f, 299.0f + (float)a.hdFont1.box[91].y * 0.225f, 238.0f, 0.45f, 1, 0, {0, 0, 0, 255});
        if (sets.size() > 1 && a.mnBars.tex) {
            const int w = a.mnBars.box[0].x, h = a.mnBars.box[0].y; const float lh = (float)a.hdFont1.box[91].y * 0.6667f; a.rtex(a.mnBars, 0, (float)kSetX, (float)kSetY, w, h);
            a.printString(setLabel(), (float)(kSetX + w / 2), (float)kSetY + ((float)h - lh) * 0.5f, 255, 255, 255, 255, 0.6667f, 0, false, 1);
        }
        if (a.uiLog) a.logRT(564, 367, 234, 188); else if (a.ssPrev) { SDL_Rect d{564, 367, 234, 188}; SDL_RenderCopy(a.ren, a.ssPrev, nullptr, &d); }
        a.rtex(a.ssArrows, 0, 0, (float)(768 - (a.ssArrows.sz[0].y - 2)), (a.ssArrows.sz[0].x - 2), (a.ssArrows.sz[0].y - 2));
        if (timer > 0) a.fillRect(0, 0, GW, GH, 0, 0, 0, (int)(timer / 500000.0 * 255.0));
    }
    void event(App& a, const SDL_Event& e) override {
        if (dc()) { dcEvent(a, e); return; }
        if (phone()) { phoneEvent(a, e); return; }
        if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_TAB && gApp) {
            cycleSet(a);
            return;
        }
        if (orig()) { origEvent(a, e); return; }
        int n = (int)stages.list.size();
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && n > 0) {
            SDL_RenderSetLogicalSize(a.ren, W, H);
            float lx = 0, ly = 0;
            ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
            const int cw = 140, ch = 78, x0 = (W - COLS * cw) / 2, y0 = 80;
            if (ly < 72.0f) {
                if (lx < W * 0.65f) cycleSet(a);
                else { cur = (cur + PER < n) ? cur + PER : 0; page = cur / PER; }
                return;
            }
            for (int i = 0; i < PER; ++i) {
                const int idx = page * PER + i;
                if (idx >= n) break;
                const int rx = x0 + (i % COLS) * cw, ry = y0 + (i / COLS) * ch;
                if (lx >= rx && lx < rx + cw && ly >= ry && ly < ry + ch) {
                    if (cur == idx) go = true;
                    else { cur = idx; a.playSfx(0); }
                    return;
                }
            }
            if (ly >= H - 68.0f) {
                if (lx < W / 3.0f) { cur = std::max(0, cur - PER); page = cur / PER; }
                else if (lx < W * 2.0f / 3.0f) cycleSet(a);
                else back = true;
            }
            return;
        }
        if (e.type != SDL_KEYDOWN) return; SDL_Keycode k = e.key.keysym.sym;
        if (k == SDLK_RIGHT) cur = (cur + 1) % n; else if (k == SDLK_LEFT) cur = (cur + n - 1) % n;
        else if (k == SDLK_DOWN) cur = std::min(n - 1, cur + COLS); else if (k == SDLK_UP) cur = std::max(0, cur - COLS);
        else if (k == SDLK_PAGEDOWN) cur = std::min(n - 1, cur + PER); else if (k == SDLK_PAGEUP) cur = std::max(0, cur - PER);
        else if (k == SDLK_RETURN || k == SDLK_SPACE) go = true; else if (k == SDLK_ESCAPE) back = true;
        page = cur / PER;
    }
    void tick(App& a) override { if (!dc() && (phone() || orig())) origTick(a); }
    const char* next() override { if (!dc() && (phone() || orig())) { if (!leave) return nullptr; leave = false; if (leaveBack) return "MENU"; int s = std::max(0, std::min((int)stages.list.size() - 1, chosen + selPage * 25)); if (gApp) gApp->nextStage = s; return "PUZZLE"; } if (back) { back = false; return "MENU"; } if (go) { go = false; if (gApp) gApp->nextStage = cur; return "PUZZLE"; } return nullptr; }
    void draw(App& a, float) override {
        if (dc()) { dcDraw(a); return; }
        if (phone()) { phoneDraw(a); return; }
        if (orig()) { origDraw(a); return; }
        SDL_RenderSetLogicalSize(a.ren, W, H);
        SDL_SetRenderDrawColor(a.ren, 24, 24, 40, 255); SDL_RenderClear(a.ren);
        a.text(gApp && gApp->stageSet ? "PUZZLE  " + setLabel() : std::string("PUZZLE  STAGE SELECT"), 24, 14, 34);
        const int cw = 140, ch = 78, x0 = (W - COLS * cw) / 2, y0 = 80;
        for (int i = 0; i < PER; i++) { int idx = page * PER + i; if (idx >= (int)stages.list.size()) break;
            SDL_Rect r{x0 + (i % COLS) * cw + 4, y0 + (i / COLS) * ch + 4, cw - 8, ch - 8}; bool sel = idx == cur;
            SDL_SetRenderDrawColor(a.ren, sel ? 250 : 40, sel ? 160 : 40, sel ? 30 : 90, 255); SDL_RenderFillRect(a.ren, &r);
            a.number(idx + 1, r.x + 14, r.y + 14, 40); }
        const auto& e = stages.list[cur]; std::string t = e.title; a.text(t, 24, y0 + ROWS * ch + 20, 30);
        std::string hint = "ARROWS CHOOSE  ENTER PLAY  TAB SET  ESC BACK"; a.text(hint, 24, H - 50, 22);
        std::string pg = std::to_string(page + 1) + "/" + std::to_string(((int)stages.list.size() + PER - 1) / PER); a.text(pg, W - a.textWidth(pg, 26) - 24, 14, 26);
    }
};

// ---------------------------------------------------------------- battle
struct BattleMode : Screen {
    MouseAim aim;
    bool mouseCursor = false, touchInput = false;
    bool onBackButton(App& a) override {
        if (mode >= 4) { tapped = true; return true; }
        if (mode == 2) { togglePause(a); return true; }
        if (online) return true;
        back = true;
        return true;
    }
    PadAim padAim[4]{{37.5f, 37.5f}, {142.5f, 37.5f}, {37.5f, 97.5f}, {142.5f, 97.5f}}; KeyCursor kb;
    std::array<CursorTrail, 4> cursorTrails;
    std::array<SDL_FPoint, 4> playerTagStart;
    FieldLayout field;
    bool dcProjection = false;
    bool phoneArt = false;   // the phone layout's battle (960 x 640)
    int pausedBy = 0;
    int cw() const { return phoneArt ? App::kPhW : GW; }
    int ch() const { return phoneArt ? App::kPhH : GH; }
    struct PhoneScope { App& a; bool was; PhoneScope(App& app, bool on) : a(app), was(app.phoneBattle) { a.phoneBattle = on; } ~PhoneScope() { a.phoneBattle = was; } };
    bool splitScreen = false;
    // Online: the match runs in the controller's rollback session. `game` is then a copy of the predicted battle, `me` the first player at this device (player 1 offline), who has the mouse, the keyboard and the touch screen.
    net::Online* online = nullptr; int me = 0, netSerial = 0, netRollbacks = 0, netShown = 0, netStep = 0, clockSeen = 0, viewRound = 0; bool netOk = false, pointerSeen[4] = {}; SDL_Point lastTouch{-1, -1};
    struct NetCue { int tick, id; }; std::vector<NetCue> netNew, netPlayed; std::deque<PadInput> netQueue[4]; std::vector<SDL_FPoint> slip;
    const net::Client* line() const { return online && online->client() ? online->client() : nullptr; }
    bool mine(int p) const { return lv[p] < 0 && (!online || (line() && line()->session.local[p])); }   // a person at this device
    bool still() const { return paused && !online; }   // an online match goes on behind the Pause window
    Stages stages; int cur = 0; uint32_t seed = 1; int lv[4] = {-1, 3, 3, 3}; BattleGame game; std::vector<std::pair<float, float>> prev; bool paused = false, back = false, pauseQuit = false, quitToStages = false;
    // Mouse and keyboard control player 1. Controller face buttons place arrows.
    // FourBattleLoop (HD 1.0 0x1c2b8) mode 1: a 120-tick intro (the round panel from tick 1 for 75 ticks, the Round START banner at tick 90 for 45 ticks), then play starts
    // FourBattleLoop modes 3..5 (0x1c3c2..): 3 round end (60 ticks), 4 between rounds (result screen, next round after 240 ticks and a touch), 5 match over
    int mode = 2, modeTick = 0, wins[4] = {0, 0, 0, 0}, winPoint = 2, roundWinner = 0, drawFlag = 0, gTime = 0, rank[4] = {0, 0, 0, 0}; bool tapped = false, matchOver = false, congra = false; int sub5 = 0, cnt5 = 0;   // winPoint: GetWinPoint (initial data value 2)
    // ResultRocket tasks (0x1fe24 Cons, 0x1ff58 Exec, 0x1fcf8 Draw; smoke 0x1fe10 / flash 0x1fdc8): the win icon rises from y = 620 (2 per tick) to 361, pulses (scale 1 -> 4 -> 1) and settles
    struct Rocket { int player, state; float x, y, tx, scale, dscale; }; std::vector<Rocket> rockets_; struct Smoke { float x, y; int n; }; std::vector<Smoke> smokes_; struct Flash { float x, y, scale, delta; }; std::vector<Flash> flashes_;
    bool randomNextBoard = false; uint32_t boardLcg = 1; int intro = 0, roundNo = 1, skyPasses = 0, mousePose = 0, cursorTaskPasses = 0; struct Banner { int kind, mode, tick, life; }; std::vector<Banner> banners;
    DragGesture drag; int dragPlayer = 0; int curX[4] = {2, 9, 2, 9}, curY[4] = {2, 2, 6, 6}; SDL_GameController* pads[4] = {nullptr, nullptr, nullptr, nullptr};
    bool tauntTriggerHeld[4][2]{};   // [p][0] L, [p][1] R (SDL has no C/Z, which the original reads with them)
    // Dreamcast phrase task: round init 0x8c027b14 creates one (0x8c056a64) per human player (0x8c025592 == -1); update 0x8c0565e0. Counters +48 (R) and +50 (L)
    // count held frames and wrap at 330; phrase = counter / 30 (11 per trigger, L adds 11). Float +12 counts passes from 0. While held, 0x8c056800 draws
    // the phrase at scale 1.3 and stores its corner; on release (PDS +20) with +12 > 40 it resets +12, requests cue 29 + phrase + 22 x player and spawns
    // balloon task 0x8c056ba4 (0x8c056b6a). 0x8c05a360 only records the phrase for online play (read by the mode-16 tasks).
    struct Phrase { int countR = 0, countL = 0, held = -1; float age = 0.0f, x = 0.0f, y = 0.0f; bool prev[2]{}; };
    Phrase phrases[4];
    // Balloon task 0x8c056ba4 (created with the new-task bit, so its first pass is the next frame): t += 1, then draws at (x - 2t, y + 1.4t), scale 1.3 + (t - 1) / 30,
    // constant alpha (255 - 6t) / 255; deleted after the pass where t > 40.
    struct PhraseBalloon { float x, y; int index, t; };
    std::vector<PhraseBalloon> phraseBalloons;
    int tauntHookTick = 0;
    void phraseTick(App& a) {
        phraseBalloons.erase(std::remove_if(phraseBalloons.begin(), phraseBalloons.end(), [](const PhraseBalloon& b) { return b.t > 40; }), phraseBalloons.end());
        for (auto& b : phraseBalloons) b.t++;
        const bool running = !game.over;   // 0x8c1ae8c0: set by the round init (0x8c016ad4), cleared when the clock reaches 0 (0x8c027ea8)
        for (int p = 0; p < 4; ++p) {
            Phrase& ph = phrases[p]; ph.held = -1;
            const bool l = tauntTriggerHeld[p][0], r = tauntTriggerHeld[p][1], lUp = ph.prev[0] && !l, rUp = ph.prev[1] && !r;
            ph.prev[0] = l; ph.prev[1] = r;
            if (lv[p] >= 0) continue;
            const int indexR = ph.countR / 30, indexL = ph.countL / 30 + 11;   // 0x8c0606b4, read before this pass's increment
            if (r || l) {   // R (0x10000 / Z 0x100) is tested first
                if (r) ++ph.countR; else ++ph.countL;
                ph.held = r ? indexR : indexL;
                static const float kRow[4][2] = {{60, 300}, {220, 300}, {360, 300}, {520, 300}}, kTeam[4][2] = {{60, 300}, {520, 300}, {60, 400}, {520, 400}};   // 0x8c083444 / 0x8c083474
                if (running) { ph.x = game.teamMode ? 139.0f + 360.0f * (p & 1) : 142.0f + 120.0f * p; ph.y = game.teamMode ? 354.0f + 40.0f * (p / 2) : 354.0f; }   // byte +0 = game type (0x8c016aa8)
                else { ph.x = (game.teamMode ? kTeam : kRow)[p][0]; ph.y = (game.teamMode ? kTeam : kRow)[p][1]; }
            }
            if (ph.countR >= 0x14a) ph.countR = 0;
            if (ph.countL >= 0x14a) ph.countL = 0;
            ph.age += 1.0f;
            const int fired = rUp ? indexR : lUp ? indexL : -1;
            if (fired >= 0 && ph.age > 40.0f) {
                ph.age = 0.0f;
                const int cue = 29 + fired + 22 * p;
                if (game.dreamcastRng && game.sfx) game.sfx(cue); else a.playSfx(cue);
                phraseBalloons.push_back({ph.x, ph.y, fired, 0});
            }
        }
    }
    std::vector<SDL_GameController*> unassignedPads;
    ~BattleMode() override {
        if (online) unhookMatch(); else if (started && !fixedSeed && game.gen && gApp && gApp->battleRandom.live) sessionStream() = game.gen->rng();
        if (gApp) gApp->stopSong();
        for (auto* pad : pads) if (pad) SDL_GameControllerClose(pad);
        for (auto* pad : unassignedPads) SDL_GameControllerClose(pad);
    }
    static bool padMatches(SDL_GameController* pad, SDL_JoystickID id) {
        return pad && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == id;
    }
    auto findUnassignedPad(SDL_JoystickID id) {
        return std::find_if(unassignedPads.begin(), unassignedPads.end(),
                            [id](SDL_GameController* pad) { return padMatches(pad, id); });
    }
    void adoptConnectedPads() {
        for (int i = 0; i < SDL_NumJoysticks(); ++i) {
            if (!SDL_IsGameController(i)) continue;
            const auto id = SDL_JoystickGetDeviceInstanceID(i);
            if (id < 0 || findUnassignedPad(id) != unassignedPads.end()) continue;
            if (std::any_of(std::begin(pads), std::end(pads),
                            [id](SDL_GameController* pad) { return padMatches(pad, id); })) continue;
            if (auto* pad = SDL_GameControllerOpen(i)) unassignedPads.push_back(pad);
        }
    }
    void place(int p, int cx, int cy, int d) {
        if (p < 0 || p >= 4 || paused || !mine(p) || intro < 120) return;
        if (!dcBattleAcceptsArrow(dcProjection, game.activeTaskMask(), game.rollPending())) return;   /* Core::isRouletteActive -> Input::invalidateArrow: human arrow input is dropped while the wheel spins (Android 0x2bcc0, 0x4a9a8); the simulation keeps running */
        if (d < 0) { d = 0; for (auto& ar : game.sim.arrows) if (ar.live && ar.x == cx && ar.y == cy && ar.owner == p) d = (ar.dir + 1) & 3; }
        if (online) { if (cx >= 0 && cx < 12 && cy >= 0 && cy < 9 && netQueue[p].size() < 4) { PadInput in; in.setArrow(cx, cy, d); netQueue[p].push_back(in); } return; }
        game.placeArrow(p, cx, cy, d);
    }
    void togglePause(App& a) {
        if (mode != 2) return;
        if (paused) {
            paused = false;
            pauseQuit = false;
            a.playSfx(2);
        } else {
            paused = true; pausedBy = 0;
            pauseQuit = false;
            a.playSfx(4);   // Dreamcast 0x8c01a174; mobile PA_PauseController (HD 1.0 0x1f45c)
        }
    }
    void acceptPause(App& a) {
        if (!paused) return;
        a.playSfx(2);
        paused = false;
        if (pauseQuit) (dcProjection ? quitToStages : back) = true;
        pauseQuit = false;
    }
    std::pair<int, int> cursorCell(int p) const {
        if (lv[p] < 0) return {curX[p], curY[p]};
        if (game.gbaCpu) return {game.gbaEnv.cellX(p), game.gbaEnv.cellY(p)};
        return {game.cpu[p].cx, game.cpu[p].cy};
    }
    bool keyPlayer(const SDL_KeyboardEvent& key) {
        const int direction = arrowKey(key.keysym.sym);
        if (!mine(me) || direction < 0) return false;
        if (!paused && !key.repeat) {
            // Mouse steering: every arrow/WASD key places at the pointer, as before. Otherwise the arrow keys move player 1's cursor (KeyCursor) and WASD place on its cell.
            if (mouseCursor && aim.inside) place(me, aim.cellX(), aim.cellY(), direction);
            else if (key.keysym.sym == SDLK_w || key.keysym.sym == SDLK_a || key.keysym.sym == SDLK_s || key.keysym.sym == SDLK_d) { mouseCursor = false; place(me, curX[me], curY[me], direction); }
        }
        return true;
    }
    void padButton(int p, int button) {
        if (p < 0 || p > 3 || !mine(p)) return;
        if (p == me) mouseCursor = false;
        const bool aOrBHeld = pads[p] && (SDL_GameControllerGetButton(pads[p], SDL_CONTROLLER_BUTTON_A) || SDL_GameControllerGetButton(pads[p], SDL_CONTROLLER_BUTTON_B));
        int ownDir = -1;
        for (const auto& ar : game.sim.arrows) if (ar.live && ar.x == curX[p] && ar.y == curY[p] && ar.owner == p) { ownDir = ar.dir; break; }
        const int d = gbaControlPlaceDir(gApp->settings.controlMethod, gApp->padMap, button, aOrBHeld, ownDir);
        if (d >= 0) place(p, curX[p], curY[p], d);
    }
    void padTrigger(int p, int side, int value) {
        if (p < 0 || p > 3 || side < 0 || side > 1) return;
        const bool down = value > SDL_JOYSTICK_AXIS_MAX / 2;
        const bool pressed = down && !tauntTriggerHeld[p][side];
        tauntTriggerHeld[p][side] = down; (void)pressed;   // read once per pass by phraseTick (0x8c027d68's 0x20000 / 0x10000 are the clock's 2:00 / 1:00, not L / R)
    }
    bool load(const std::string& root, int stage, uint32_t sd,
              const SettingsPaneItems::PadRules* rules = nullptr, int localTeam = -1) {
        if (!loadBattleBoards(root, stages, gApp && gApp->gbaBattleBoards())) return false; cur = stage % (int)stages.list.size(); seed = sd;
        game.teamMode = localTeam < 0 ? getenv("CCR_TEAM") != nullptr : localTeam != 0;
        if (getenv("CCR_SPLIT")) splitScreen = true;   // headless checks
        dcProjection = gApp && gApp->dcLook && gApp->useModels3d();
        phoneArt = !dcProjection && gApp && !gApp->dcLook && gApp->retBattleReady();
        field = dcProjection ? dcBattleField : phoneArt ? App::phoneField : FieldLayout{};
        if (gApp) prepareDrum(*gApp);
        const bool gbaRom = !gApp || gApp->gbaRomInstalled();   // the CCR_ switches need it too
        game.gbaCpu = getenv("CCR_CPU") ? gbaRom && std::string(getenv("CCR_CPU")) == "gba" : (gApp && gApp->rules().cpuStyle == "gba");
        game.rouletteManager = true;
        game.gbaRoulette = getenv("CCR_GBA_ROULETTE") ? gbaRom && atoi(getenv("CCR_GBA_ROULETTE")) != 0 : gApp && gApp->settings.gbaRoulette && gApp->gbaRouletteInstalled();
        game.gbaCatGrowth = game.gbaCatHit = getenv("CCR_BATTLE_CATS") ? gbaRom && std::string(getenv("CCR_BATTLE_CATS")) == "gba" : gApp && gApp->rules().battleCats == "gba";   // GBA cats (settings battle_cats)
        std::string battleField = getenv("CCR_BATTLE_FIELD") ? getenv("CCR_BATTLE_FIELD") : gApp ? gApp->rules().battleField : "dreamcast"; if (battleField == "gba" && !gbaRom) battleField = "dreamcast";
        game.gbaField = battleField == "gba";
        game.sim.gbaCells = false;
        game.mouseFactor = 1.5f;  // Reusing a BattleMode after the GBA field must restore continuous movement.
        // SH-4 0x8c075d6c and HD 0x15a70 differ only at index 4. GBA replaces the scale in BattleGame::start.
        constexpr float speeds[] = {0.25f, 0.75f, 1.0f, 1.25f, 2.0f};
        game.gbaSpeed = std::clamp(rules ? rules->speedIndex : gApp ? gApp->settings.battleSpeed - 1 : 2, 0, 4);
        game.baseScale = battleField == "dreamcast" && game.gbaSpeed == 4 ? 4.0f : speeds[game.gbaSpeed];
        for (int p = 0; p < 4; p++) game.handicap[p] = gApp ? gApp->settings.handicap[p] : 0;
        if (const char* h = getenv("CCR_HANDICAP")) sscanf(h, "%d %d %d %d", game.handicap, game.handicap + 1, game.handicap + 2, game.handicap + 3);   // headless checks
        game.rotateOwn = !game.dreamcastRng;
        game.generatorParams = GenParams{};
        if (const char* force = getenv("CCR_ROULETTE_FORCE")) { game.forceOutcome = atoi(force); game.generatorParams.pSpecial2 = 0.9f; }   // headless checks: this outcome, and ? mice from the start
        if (const char* gp = getenv("CCR_GOLDEN_P")) game.generatorParams.pSpecial1 = (float)atof(gp);   // headless comparison: the original's pSpecial1 lives at RAM 0x8c1ae8f8 (flyhost FLY_POKE 1.0 forces golden mice)
        if (rules) {
            // HD 1.0 GA_OnGameFlag and GE_StartGenerator4Manager.
            game.roundFrames = (rules->timeIndex + 1) * 60 * 60;
            game.generatorParams.pSpecial2 *= rules->highMice ? 5.0f : 1.0f;
            winPoint = rules->pointIndex;
        } else {
            int minutes = getenv("CCR_MINUTES") ? atoi(getenv("CCR_MINUTES")) : (gApp ? gApp->settings.battleTime : 3);
            game.roundFrames = minutes * 60 * 60;
            winPoint = getenv("CCR_WINPOINT") ? atoi(getenv("CCR_WINPOINT")) : 2;
            if (gApp) {
                game.generatorParams.pSpecial2 *= gApp->settings.battleMice ? 5.0f : 1.0f;
                game.rotateOwn = gApp->settings.battleArrow != 0;
            }
        }
        if (localTeam < 0) if (const char* h = getenv("CCR_HUMANS")) { int n = std::max(1, std::min(4, atoi(h))); for (int p = 0; p < 4; p++) lv[p] = p < n ? -1 : (lv[p] < 0 ? 3 : lv[p]); }   // CCR_HUMANS=1..4 human players, the rest CPU
        for (int p = 0; p < 4; p++) game.setCpu(p, lv[p]);
        for (int p = 0; p < 4; p++) if (lv[p] >= 0) game.gbaType[p] = (uint8_t)(std::min(lv[p], 4) + 1);   // GBA CPU skill per player from the set-up choice: Weak 1, Hates Cats 2, Loves Mice 3, Tough 4, Random 5 (the ROM's Skill grid, gba_notes.md; Start Immediately gives every CPU 1)
        randomNextBoard = getenv("CCR_NEXT_BOARD") ? gbaRom && std::string(getenv("CCR_NEXT_BOARD")) == "random" : gApp && gApp->rules().battleNextBoard == "random"; boardLcg = sd | 1;
        game.sfx = [this](int id) {
            if (!gApp) return;
            if (gApp->headless && (id == 10 || id == 11 || id == 13 || (id >= 117 && id <= 124)) &&
                getenv("CCR_ROULETTE_AUDIO_TRACE"))
                printf("roulette cue %d %d\n", game.frame, id);
            gApp->playBattleSfx(id);
        };
        game.gbaSfx = [](int sound) { return gApp && gApp->playGba(sound); };
        game.localPlayer = 0;
        adoptConnectedPads();
        restart(); return true;
    }
    bool fixedSeed = false;   // the attract demo: recorded input for one seed
    bool started = false;   // a round has been played: the next one goes on with its random stream
    ccr::Rng& sessionStream() const { return game.dreamcastRng ? gApp->battleRandom.dreamcast : gApp->battleRandom.mobile; }
    void resetRound() {
        paused = false; pauseQuit = false; quitToStages = false;
        sub5 = 0; cnt5 = 0; congra = false; rockets_.clear(); smokes_.clear(); flashes_.clear();
        mode = 2; modeTick = 0; tapped = false; matchOver = false; intro = 0; cursorTaskPasses = 0; banners.clear();
        for (auto& ph : phrases) { const bool l = ph.prev[0], r = ph.prev[1]; ph = Phrase{}; ph.prev[0] = l; ph.prev[1] = r; } phraseBalloons.clear();   // new tasks each round
        cursorTrails = {}; after = {};
    }
    void restart() {
        resetRound(); if (gApp) gApp->playGba(0x27);   // the ROM starts every round with this and the battle tune (0x08005748)
        // FourBattleLoop masks the task server by RL_GetRoulette4Status.
        game.freezeOnRoll = game.cpuRunsOnFreeze = true;
        const bool nextRoundOfMatch = started;
        if (nextRoundOfMatch) seed = seed * 1103515245u + 12345u;
        if (nextRoundOfMatch) game.stream = game.gen->rng();
        else if (!fixedSeed && gApp && gApp->battleRandom.live) game.stream = sessionStream();
        started = true;
        game.start(stages.list[cur].st, seed);
        showRound();
    }
    void showRound() {                                  // the screen's part of a round's start
        if (game.dreamcastRng && game.sfx) game.sfx(5);   // FUN_8c027a6c queues ChuSECall(5) during Battle task setup at 0x8c027ada.
        if (dcProjection) {
            // The Dreamcast cursor constructor (0x8c0148c0) starts at the
            // centre of the player's rocket cell (0x8c01c65c).
            for (int p = 0; p < 4; ++p) {
                curX[p] = game.sim.rocketPos[p][0];
                curY[p] = game.sim.rocketPos[p][1];
                padAim[p] = {(curX[p] + 0.5f) * kCell, (curY[p] + 0.5f) * kCell};
            }
        }
        const float toNative = 640.0f / (float)cw();
        const float cursorInset = dcProjection ? 0.0f : field.cell / 2.0f;
        for (int p = 0; p < 4; ++p) {
            playerTagStart[p] = {(padAim[p].logicalX(1.0f, field) - cursorInset) * toNative - 130,
                                 (padAim[p].logicalY(1.0f, field) - cursorInset) * toNative -
                                     (dcProjection ? 20.0f : 35.0f)};
        }
        prev.clear();
        if (gApp) gApp->resetEntityAnim();
    }
    // Android Battle music (FUN_0003c56c / FUN_0003c534 / FUN_0003c828) selects roulette songs and an urgent song in the final 30 seconds.
    // Dreamcast Battle queues only CD track 5 during setup, then track 17 at match end; it has no roulette or 30-second BGM request.
    int music() override {
        if (game.dreamcastRng && mode == 4) return 7;   // FUN_8c027ef2 uses the common BGM_Change(11, 120) branch for between-round results, including draws.
        if (mode == 5 && sub5 >= 3) return 13;   // FourBattleLoop requests CD track 17 after the 180-tick wait, on entry to congratulations (1ST_READ.BIN 0x8c028204).
        if (gApp && !gApp->gbaBank.data.empty()) {   // the ROM starts an event's tune with the event, not with the wheel; its own five events keep their tunes in every version's sound
            const int event = game.activeEventKind(), tune = event >= GbaGoldenMice || gApp->gbaSound ? gbaEventTune(event) : 0;
            if (tune) return App::kGbaSong + tune;
            if (gApp->gbaSound) return game.clock > game.roundFrames - 60 * 21 ? App::kGbaFast : 1;   // 0x080058f8: from 0:20 on the clock the battle tune plays faster (tempo 0x160)
        }
        const int normalSong = game.dreamcastRng ? 1 :
            (game.clock > game.roundFrames - 60 * 30 ? 2 : 1);   // Dreamcast Battle queues track 5 at setup and has no 30-second BGM request.
        return battleMusicSong(game.musicEventKind(), normalSong, !game.dreamcastRng);   // Outcome songs are Android/HD-only; Dreamcast roulette has no event-music CD request.
    }
    void event(App& a, const SDL_Event& e) override {
        if (online && ended) { const MenuPress press(e); if (press.ok || press.cancel || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)) { a.playSfx(2); back = true; } return; }
        const PhoneScope scope(a, phoneArt);
        if (e.type == SDL_KEYDOWN && !e.key.repeat) touchInput = false;
        if (e.type == SDL_CONTROLLERBUTTONDOWN) touchInput = false;
        kb.event(e, !(mouseCursor && aim.inside));
        if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
            const bool isTouch = ccrIsTouchMouse(e);
            if (isTouch) { touchInput = true; mouseCursor = false; }
            aim.update(a, e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x,
                          e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y, field);
            if (!isTouch) mouseCursor = true;
        } else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_LEAVE) aim.inside = false;
        if (e.type == SDL_CONTROLLERDEVICEADDED) {
            const auto id = SDL_JoystickGetDeviceInstanceID(e.cdevice.which);
            if (id < 0 || findUnassignedPad(id) != unassignedPads.end()) return;
            for (auto* pad : pads) if (padMatches(pad, id)) return;
            if (auto* pad = SDL_GameControllerOpen(e.cdevice.which)) unassignedPads.push_back(pad);
        }
        else if (e.type == SDL_CONTROLLERDEVICEREMOVED) {
            for (int p = 0; p < 4; ++p) if (padMatches(pads[p], e.cdevice.which)) {
                SDL_GameControllerClose(pads[p]);
                pads[p] = nullptr;
                tauntTriggerHeld[p][0] = tauntTriggerHeld[p][1] = false;
            }
            const auto unassigned = findUnassignedPad(e.cdevice.which);
            if (unassigned != unassignedPads.end()) {
                SDL_GameControllerClose(*unassigned);
                unassignedPads.erase(unassigned);
            }
        }
        else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            for (int p = 0; p < 4; ++p) {
                if (padMatches(pads[p], e.cbutton.which)) {
                    const int button = e.cbutton.button;
                    if (mode >= 4 && mine(p) && (button == SDL_CONTROLLER_BUTTON_A || button == a.padMap.pause)) tapped = true;   // the results go on with A or Start as well
                    else if (mine(p) && paused) {
                        if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) {
                            pauseQuit = !pauseQuit; a.playSfx(0);
                        } else if (button == SDL_CONTROLLER_BUTTON_A || button == a.padMap.pause) acceptPause(a);
                    } else if (mine(p) && button == a.padMap.pause) { togglePause(a); if (paused) pausedBy = p; }
                    else padButton(p, button);
                    return;
                }
            }
            const auto unassigned = findUnassignedPad(e.cbutton.which);
            if (unassigned == unassignedPads.end()) return;
            for (int p = 0; p < 4; ++p) {
                if (!pads[p] && mine(p)) {
                    pads[p] = *unassigned;
                    unassignedPads.erase(unassigned);
                    if (p == me) mouseCursor = false;
                    return;
                }
            }
        }
        else if (e.type == SDL_CONTROLLERAXISMOTION &&
                 (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) {
            for (int p = 0; p < 4; ++p) if (padMatches(pads[p], e.caxis.which)) {
                padTrigger(p, e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? 0 : 1, e.caxis.value);
                return;
            }
        }
        else if (e.type == SDL_KEYDOWN && paused && (dcProjection || (e.key.keysym.sym != SDLK_ESCAPE && e.key.keysym.sym != SDLK_r &&
                 e.key.keysym.sym != SDLK_LEFTBRACKET && e.key.keysym.sym != SDLK_RIGHTBRACKET))) {   // Mobile keeps the leave, restart and stage keys while paused
            if (e.key.repeat) return;
            const SDL_Keycode k = e.key.keysym.sym;
            if (k == SDLK_LEFT || k == SDLK_RIGHT) { pauseQuit = !pauseQuit; a.playSfx(0); }
            else if (k == SDLK_RETURN || k == SDLK_SPACE) acceptPause(a);
        }
        else if (e.type == SDL_KEYDOWN && arrowKey(e.key.keysym.sym) >= 0) {
            if (!a.headless) aim.updateFromMouseState(a, field);
            keyPlayer(e.key);
        }
        else if (e.type == SDL_KEYDOWN) { SDL_Keycode k = e.key.keysym.sym;
            if (mode >= 4 && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) { if (!e.key.repeat) tapped = true; }
            else if (online) { if (!e.key.repeat && (k == SDLK_SPACE || k == SDLK_ESCAPE)) togglePause(a); }
            else if (k == SDLK_SPACE) { if (!dcProjection || !e.key.repeat) togglePause(a); }
            else if (k == SDLK_r) restart(); else if (k == SDLK_ESCAPE) back = true;
            else if (k == SDLK_RIGHTBRACKET) { cur = (cur + 1) % (int)stages.list.size(); restart(); } else if (k == SDLK_LEFTBRACKET) { cur = (cur + (int)stages.list.size() - 1) % (int)stages.list.size(); restart(); } }
        else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            tapped = true;
            float lx = 0, ly = 0;
            const int GW = cw(), GH = ch(); SDL_RenderSetLogicalSize(a.ren, GW, GH);
            ccrWindowToLogical(a.ren, e.button.x, e.button.y, &lx, &ly);
            if (paused) {
                if (dcProjection) {
                    if (lx >= 195.0f && lx < 475.0f && ly >= 200.0f && ly < 345.0f) { pauseQuit = false; acceptPause(a); }
                    else if (lx >= 550.0f && lx < 855.0f && ly >= 200.0f && ly < 345.0f) { pauseQuit = true; acceptPause(a); }
                } else if (a.hdPause.tex || phoneArt) {
                    const bool directTap = ccrIsTouchMouse(e);
                    auto inside = [&](int rect, float x0, float y0, float x1, float y1) {   // phone: Input::checkRect 1 / 2 (layout +0x658), which lie under the Battle banner's buttons, and the buttons themselves
                        if (phoneArt) { const int at = 0x648 + 0x10 * rect; return lx >= a.retLayF(at) && lx <= a.retLayF(at + 8) && ly >= 158.0f && ly <= a.retLayF(at + 12); }
                        return lx >= x0 && lx < x1 && ly >= y0 && ly < y1;
                    };
                    if (inside(1, 128, 313, 403, 413)) {
                        if (pauseQuit && !directTap) { pauseQuit = false; a.playSfx(0); }
                        else { paused = false; pauseQuit = false; a.playSfx(2); }
                    } else if (inside(2, 590, 314, 881, 414)) {
                        if (!pauseQuit && !directTap) { pauseQuit = true; a.playSfx(0); }
                        else { paused = false; pauseQuit = false; a.playSfx(2); back = true; }
                    }
                }
                return;
            }
            if (!splitScreen && mode == 2 &&
                (dcProjection ? (lx >= 0.0f && lx < 185.0f && ly >= 40.0f && ly < 210.0f)
                              : (phoneArt ? lx >= 0.0f && lx < 118.0f && ly >= 9.0f && ly < 124.0f : lx >= 0.0f && lx < 165.0f && ly >= 20.0f && ly < 145.0f) ||   // the clock; and the Pause label, with the original's rect 0 (HD 1.0 layout +0x62c..+0x638)
                                (lx >= a.layF(0x62c) && lx < a.layF(0x634) && ly >= a.layF(0x630) && ly < a.layF(0x638)))) {
                drag.on = false;
                togglePause(a);
                return;
            }
            if (splitScreen && !dcProjection) {
                dragPlayer = lx >= GW * 0.5f ? 1 : 0;
                FieldLayout paneField = field;
                paneField.left = (dragPlayer * GW * 0.5f) + field.left * 0.5f;
                paneField.top = GH * 0.25f + field.top * 0.5f;
                paneField.cell = field.cell * 0.5f;
                drag.begin(a, e, paneField, phoneArt);
            } else {
                dragPlayer = me;
                drag.begin(a, e, field, phoneArt); if (drag.on) lastTouch = {drag.cx, drag.cy};
            }
        }
        else if (e.type == SDL_MOUSEMOTION && drag.on) drag.move(a, e);
        else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && drag.on) { int cx = drag.cx, cy = drag.cy; int d = drag.end(a, e); if (d >= 0) place(dragPlayer, cx, cy, d); }   // no drag = no arrow (Input::getArrowType returns 0)
    }
    void tick(App& a) override {
        const PhoneScope scope(a, phoneArt);
        if (back || quitToStages) return;
        tickBattle(a);
        // The iPad camera task switches StarsExec when the final win starts its rocket parade.
        a.stars.tick(mode == 5 && sub5 == 3);
    }
    int loggedMode_ = 0;
    void logRound(App& a) {   // match results for the rotating log
        char b[200]; snprintf(b, sizeof b, "battle %s: stage %d, round winner player %d%s, wins %d-%d-%d-%d, scores %d %d %d %d", matchOver ? "match over" : "round over", cur, roundWinner + 1, drawFlag ? " (draw)" : "", wins[0], wins[1], wins[2], wins[3], game.score.player[0], game.score.player[1], game.score.player[2], game.score.player[3]);
        a.log.write(1, b);
    }
    void playBattleExitSound(App& a) {
        if (game.dreamcastRng && game.sfx) { game.sfx(3); game.sfx(7); }
        else a.playSfx(3);
    }
    void samplePads(App& a) {
        const int padIntroTick = std::min(intro + (intro < 120 ? 1 : 0), 120);
        if (mode == 2 && dcBattleSamplesPad(dcProjection, padIntroTick, intro >= 120,
                                             game.activeTaskMask(), game.rollPending())) {
            for (int p = 0; p < 4; ++p) {
                if (!mine(p) || (!pads[p] && p != me)) continue;   // player 1 can also steer with the keyboard arrows
                const bool aOrBHeld = pads[p] && (SDL_GameControllerGetButton(pads[p], SDL_CONTROLLER_BUTTON_A) || SDL_GameControllerGetButton(pads[p], SDL_CONTROLLER_BUTTON_B));
                if (gbaControlBlocksCursor(a.settings.controlMethod, aOrBHeld)) continue;
                auto& pointer = padAim[p];
                pointer.tick(pads[p], p == me ? kb.held : 0);
                if (p == me && (pointer.x != pointer.previousX || pointer.y != pointer.previousY)) { mouseCursor = false; touchInput = false; }
                curX[p] = pointer.cellX();
                curY[p] = pointer.cellY();
            }
        } else {
            for (auto& pointer : padAim) { pointer.previousX = pointer.x; pointer.previousY = pointer.y; }
        }
    }
    void tickTrails() {
        for (int p = 0; p < 4; ++p) {
            const bool cpuCursor = lv[p] >= 0 && dcProjection;
            const bool mouse = p == me && mouseCursor && !cpuCursor;
            const auto [cx, cy] = cpuCursor ? cursorCell(p) : std::pair<int, int>{-1, -1};
            const float x = cpuCursor ? field.x(cx + 0.5f) : mouse ? aim.x : padAim[p].logicalX(1.0f, field);
            const float y = cpuCursor ? field.y(cy + 0.5f) : mouse ? aim.y : padAim[p].logicalY(1.0f, field);
            const bool vis = !(p == me && touchInput && !cpuCursor) && (!online || cpuCursor || mine(p) || pointerSeen[p]) && (cpuCursor || (lv[p] < 0 && (!mouse || aim.inside)));
            cursorTrails[p].tick(x, y, vis, mouse);
        }
    }
    // Behind the round result: the winner's rocket lifts off (cue 21) and the board goes on (BoardAfter). On the Dreamcast the scores, crowns and cursors go too, and a camera (0x8c027620) wanders around it.
    struct After : BoardAfter {
        ResultCamera camera; ResultCamera::Point eyeWas;
        std::vector<ParadeRocket> parade; struct Puff { ResultCamera::Point at; int age; }; std::vector<Puff> puffs;
    } after;
    int leader() const {   // the player (Team Battle: the side) alone in front, or -1
        const int n = game.teamMode ? 2 : 4; const int* score = game.teamMode ? game.score.team : game.score.player; const int w = (int)(std::max_element(score, score + n) - score);
        return std::count(score, score + n, score[w]) == 1 ? w : -1;
    }
    void startAfter() {
        after = {}; after.startFrom(game.sim, prev, game.puku, (uint32_t)game.frame * 2654435761u + (uint32_t)game.score.player[0] + 1u); after.camera.start(after.lcg);
        if (after.launch(game.sim, leader(), game.teamMode)) { if (game.sfx) game.sfx(21); if (gApp) gApp->requestVibration(); }   // VS_EasyVibRo(player, 0xd, 2) as the clock stops (Android FUN_0003bb18), not with the result panels a second later
    }
    void tickAfter(App& a) {
        if (mode < 3) { after.on = false; return; }
        if (!after.on) startAfter();
        after.tickBoard(a); mousePose = dcMousePoseClock(true, a.globalTime, mousePose);
        if (!dcProjection) return;
        after.eyeWas = after.camera.eye; const bool stood = after.camera.placed && !after.camera.parade; const bool over = mode == 5 && sub5 == 3; after.camera.tick(over);
        if (!stood || over) after.eyeWas = after.camera.eye;
        if (!over) return;
        for (auto& p : after.puffs) ++p.age; after.puffs.erase(std::remove_if(after.puffs.begin(), after.puffs.end(), [](const After::Puff& p) { return p.age > 15; }), after.puffs.end());
        if (after.parade.empty()) for (int k = 0; k <= winPoint; ++k) after.parade.push_back(ParadeRocket::make(k));
        for (auto& r : after.parade) { r.tick(); if ((a.globalTime & 7) == 0) { const auto low = r.turned({0, -10, 0}); after.puffs.push_back({{r.at.x + low.x, r.at.y + low.y, r.at.z + low.z}, 0}); } }
    }
    void aimAfter(App& a, float alpha) const {
        const auto &e = after.camera.eye, &w = after.eyeWas; const auto t = after.camera.target();
        a.models3d.camera3d.aim({w.x + (e.x - w.x) * alpha, w.y + (e.y - w.y) * alpha, w.z + (e.z - w.z) * alpha}, {t.x, t.y, t.z}, {::GW / 2.0f, ::GH / 2.0f}, field.cell / 15.0f); a.models3d.gpu.wide = true;
    }
    void drawParade(App& a) const {   // the winner's rockets fly past, the first with the winner's name over it (0x8c013780)
        static constexpr const char* bodies[] = {"launch_blue", "launch_orange", "launch_red", "launch_green"};
        std::vector<std::array<float, 4>> smoke; for (const auto& p : after.puffs) if (p.age > 0) smoke.push_back({p.at.x, p.at.y, p.at.z, (float)((p.age + 15) & 15)});
        const Model3D* body = a.models3d.find(game.teamMode ? (roundWinner & 1 ? "launch_team_b" : "launch_team_a") : bodies[roundWinner & 3]);
        for (size_t k = 0; k < after.parade.size(); ++k) a.models3d.drawParadeRocket(a.ren, after.parade[k], body, a.models3d.find("fire"), k == 0 && !smoke.empty() ? reinterpret_cast<const float (*)[4]>(smoke.data()) : nullptr, k == 0 ? (int)smoke.size() : 0);
    }
    void drawParadeNames(App& a) const {
        if (after.parade.empty() || !a.hasDcResult()) return; const auto& at = after.parade[0].at;
        auto plate = [&](int player, float z) {
            SDL_FPoint p; float pixels; if (!a.models3d.camera3d.project({at.x, at.y + 15.0f, at.z + z}, p, pixels)) return;
            const float scale = 0.2f * pixels / 1.6f; a.dcResultSprite(a.dcBattleResult, App::DcrPlayer + player, p.x / 1.6f - 94.0f * scale, p.y / 1.6f - 20.0f * scale, scale);
        };
        if (game.teamMode) { plate(roundWinner, -20.0f); plate(roundWinner + 2, 20.0f); } else plate(roundWinner, winPoint == 1 || winPoint == 3 ? -10.0f : 0.0f);
    }
    void tickRockets() {
        for (auto& rk : rockets_) { if (rk.state == 0) { rk.y -= 2.0f; if (rk.y > rk.tx) { if ((gTime & 7) == 0) smokes_.push_back({rk.x, rk.y, 0}); } else { rk.state = 1; rk.scale = 1.0f; rk.dscale = 0.4f; flashes_.push_back({rk.x + 17.0f, rk.tx + 32.0f, 0.1f, 0.4f}); rk.y = rk.tx; if (gApp) { gApp->playSfx(0x14); } } }
            else if (rk.state == 1) { if (rk.scale >= 1.0f) { rk.scale += rk.dscale; if (rk.scale >= 4.0f) rk.dscale = -rk.dscale; } else { rk.scale = 1.0f; rk.state = 2; } } }
        for (auto& s : smokes_) s.n++; smokes_.erase(std::remove_if(smokes_.begin(), smokes_.end(), [&](const Smoke& s) { return s.n > (gApp && gApp->hasDcResult() ? 15 : 8); }), smokes_.end());
        for (auto& f : flashes_) { if (f.scale < 0.1f) { f.scale = -1.0f; continue; } f.scale += f.delta; if (f.scale >= 1.4f) f.delta = -f.delta; } flashes_.erase(std::remove_if(flashes_.begin(), flashes_.end(), [](const Flash& f) { return f.scale < 0.0f; }), flashes_.end());
    }
    void drawCongraRockets(App& a) const {   // CongraRocketCons / Exec / DrawPriority (iPad 0x1f7e4, 0x1f900, 0x1fa48; iPhone 0x1f1f4): one rocket for every round won climbs over the board, 2.5 a tick, with the winner's name on the last
        const int n = winPoint + 1, team = game.teamMode; const float step = a.layF(0x224), base = a.layF(0x21c), from = a.layF(0x220), smokeDown = a.layF(0x460);
        auto x = [&](int k) { return base + step * (float)(1 - n + 2 * k); };
        for (int born = std::max(1, cnt5 - 29); born <= cnt5; ++born) if (((gTime - cnt5 + born) & 7) == 0)   // a puff every eighth tick of the game's clock, 30 ticks long
            for (int k = 0; k < n; ++k) a.fieldImage(0x92, (cnt5 - born) / 3, x(k), from - 2.5f * (float)born + smokeDown, 0, 2.0f, 0x80);
        const float y = from - 2.5f * (float)cnt5; static constexpr int solo[4] = {138, 141, 140, 139};
        for (int k = 0; k < n; ++k) a.fieldImage(team ? 142 + (roundWinner & 1) : solo[roundWinner & 3], cnt5 % 10, x(k), y, 0, team ? 2.0f : 3.0f);
        if (!team) a.fieldImage(0x62, roundWinner, base, y, 0, 2.0f);
        else for (int k = 0; k < 2; ++k) a.fieldImage(0x62, roundWinner + 2 * k, a.layF(0x414 + 4 * k), y, 0, 2.0f);
    }
    void tickMatchOver(App& a) {
        if (tapped && sub5 >= 1) { playBattleExitSound(a); back = true; }
        else if (sub5 == 0) { if (game.teamMode && !(gApp && gApp->hasDcResult())) { sub5 = 1; cnt5 = 0x1e; } for (auto& rk : rockets_) if (rk.state >= 2) { sub5 = 1; cnt5 = 0x1e; } }
        else if (sub5 == 1) { if (--cnt5 < 0) { sub5 = 2; cnt5 = 0xb4; } }
        else if (sub5 == 2) { if (--cnt5 < 0) { sub5 = 3; cnt5 = 0; } }
        else { cnt5++; if (cnt5 == 0xf0) { congra = true; if (gApp) gApp->requestVibration(); if (game.dreamcastRng && game.sfx) game.sfx(20); else if (gApp) gApp->playSfx(0x14); } if (cnt5 <= 0x5f && (cnt5 & 0x1f) == 0) { if (game.dreamcastRng && game.sfx) game.sfx(21); else if (gApp) gApp->playSfx(0x15); } if (cnt5 > 0x538) { playBattleExitSound(a); back = true; } }
    }
    // ---- online
    void prepareDrum(App& a) const {                    // the roulette's drum is painted and handed to the GPU before the battle, not when it first appears (90 ms on a phone)
        if (!dcProjection || !a.models3d.find("roulette") || (a.headless && !getenv("CCR_WARM"))) return;
        a.prepareRoulette(true, 0, false, 0); if (a.drumWidth != a.drumWarm) { a.drumWarm = a.drumWidth; a.models3d.warm(a.ren); }
    }
    bool loadOnline(App& a, net::Online& o) {
        gDrawLaps.lap("before the match");
        const net::Client* c = o.client(); if (!c || !c->matchOn) return false; online = &o; const MatchRules& r = c->room.rules;
        if (!loadBattleBoards(a.root, stages, r.gbaBoards)) return false;
        dcProjection = a.dcLook && a.useModels3d(); phoneArt = !dcProjection && !a.dcLook && a.retBattleReady(); field = dcProjection ? dcBattleField : phoneArt ? App::phoneField : FieldLayout{};
        gDrawLaps.lap("battle pictures"); prepareDrum(a); gDrawLaps.lap("drum"); winPoint = r.wins; adoptConnectedPads(); hookMatch(); takeMatch(a, 0); gDrawLaps.lap("first round"); return true;
    }
    void hookMatch() {
        net::Client& c = *online->client(); RollbackSession& s = c.session; netSerial = online->matchSeen = c.matchSerial; netShown = s.predicted.tick; netRollbacks = s.rollbacks; clockSeen = 0; viewRound = 0; netNew.clear(); netPlayed.clear(); slip.clear(); netOk = ended = false; noticeTicks = 0; std::fill(seatWas, seatWas + 4, 99); for (auto& q : netQueue) q.clear();
        me = 0; for (int p = 3; p >= 0; --p) if (s.local[p]) me = p;
        for (BattleMatch* m : {&s.confirmed, &s.predicted}) { m->game.localPlayer = me; }   // only this screen hears its own arrows
        s.onStep = [this](int t) { netStep = t; }; s.predicted.game.sfx = [this](int id) { netNew.push_back({netStep, id}); }; s.predicted.game.vibrate = [this] { netNew.push_back({netStep, -1}); };
        online->pad = [this](int local, int) { return netPad(local); };
        game.sfx = [](int id) { if (gApp) gApp->playBattleSfx(id); };
    }
    void unhookMatch() { if (online->matchSeen != netSerial) return; if (online->client()) { RollbackSession& s = online->client()->session; s.onStep = nullptr; s.predicted.game.sfx = nullptr; s.predicted.game.vibrate = nullptr; } online->pad = nullptr; }
    PadInput netPad(int local) {                        // what one person at this device does in this tick
        PadInput in; int p = 0; while (p < 4 && line()->localIndex(p) != local) ++p; if (p > 3) return in;
        static const bool plays = gApp->headless && getenv("CCR_NET_PLAY"); if (plays && rand() % 40 == 0) in.setArrow(rand() % 12, rand() % 9, rand() & 3); if (plays && mode == 4) netOk = true;   // headless checks
        if (!netQueue[p].empty()) { in = netQueue[p].front(); netQueue[p].pop_front(); }
        if (netOk) in.flags |= PadInput::Ok; if (tauntTriggerHeld[p][0]) in.flags |= PadInput::TriggerL; if (tauntTriggerHeld[p][1]) in.flags |= PadInput::TriggerR;
        float x = padAim[p].x / kCell, y = padAim[p].y / kCell; bool seen = true;
        if (p == me && mouseCursor) { seen = aim.inside; x = (aim.x - field.left) / field.cell; y = (aim.y - field.top) / field.cell; }
        else if (p == me && touchInput) { seen = lastTouch.x >= 0; x = (float)lastTouch.x + 0.5f; y = (float)lastTouch.y + 0.5f; }
        if (seen) { in.flags |= PadInput::Pointer; in.px = (uint8_t)std::clamp(x / kCols * 256.0f, 0.0f, 255.0f); in.py = (uint8_t)std::clamp(y / kRows * 256.0f, 0.0f, 255.0f); } return in;
    }
    void netCues(int tick, bool quiet) {                // a tick that is played again must not sound again, only what the late input changed
        for (const NetCue& c : netNew) {
            const bool again = c.tick < netShown; if (quiet || (again && (c.tick < tick - 12 || std::any_of(netPlayed.begin(), netPlayed.end(), [&](const NetCue& o) { return o.id == c.id && std::abs(o.tick - c.tick) <= 8; })))) continue;
            if (c.id < 0) { if (gApp) gApp->requestVibration(); } else game.sfx(c.id); netPlayed.push_back(c);
        }
        netNew.clear(); netShown = std::max(netShown, tick); netPlayed.erase(std::remove_if(netPlayed.begin(), netPlayed.end(), [&](const NetCue& c) { return c.tick < tick - 80; }), netPlayed.end());
    }
    void takeMatch(App& a, int moved) {                 // shows the predicted battle as it is now
        const RollbackSession& s = online->client()->session; const BattleMatch &now = s.predicted, &sure = s.confirmed; const bool quiet = moved > 4; const bool fresh = viewRound != now.roundNo;
        const std::vector<Entity> old = fresh ? std::vector<Entity>() : game.sim.ents; const auto oldPrev = prev; const int wasIntro = fresh ? 0 : intro, wasNow = fresh ? -1 : game.sim.now; const bool rolled = s.rollbacks != netRollbacks; netRollbacks = s.rollbacks;
        if (fresh) { viewRound = roundNo = now.roundNo; cur = now.board; resetRound(); clockSeen = now.game.clock > 60 ? now.game.clock : 0; netOk = false; for (int p = 0; p < 4; ++p) wins[p] = now.wins[p]; slip.clear(); }
        const bool look = a.dcLook; game.copyState(now.game); game.dreamcastRng = look; if (mode < 4) for (int p = 0; p < 4; ++p) lv[p] = now.level[p];
        if (fresh) { const auto vibrate = game.sfx; if (now.intro > 60) game.sfx = nullptr; showRound(); game.sfx = vibrate; }
        prev.resize(game.sim.ents.size()); slip.resize(game.sim.ents.size(), SDL_FPoint{0, 0});
        for (size_t i = 0; i < game.sim.ents.size(); ++i) { // where a late input moved a mouse or cat, it glides to its new place
            Entity& e = game.sim.ents[i]; SDL_FPoint& d = slip[i]; const bool same = i < old.size() && old[i].alive && e.alive && !old[i].done && old[i].mouse == e.mouse && old[i].type == e.type && !e.rocketIn;
            if (!same) { d = {0, 0}; prev[i] = {e.x, e.z}; continue; }
            const float vx = i < oldPrev.size() ? old[i].x - oldPrev[i].first : 0.0f, vz = i < oldPrev.size() ? old[i].z - oldPrev[i].second : 0.0f;
            if (rolled) { d = {old[i].x + vx * (float)moved - e.x, old[i].z + vz * (float)moved - e.z}; if (std::fabs(d.x) + std::fabs(d.y) > 2.5f * kCell) d = {0, 0}; } else { d.x *= 0.75f; d.y *= 0.75f; } if (std::fabs(d.x) + std::fabs(d.y) < 0.05f) d = {0, 0};
            e.x += d.x; e.z += d.y; const float jump = std::fabs(old[i].x - e.x) + std::fabs(old[i].z - e.z); prev[i] = jump > 2.5f * kCell ? std::pair<float, float>{e.x, e.z} : std::pair<float, float>{old[i].x, old[i].z};
        }
        intro = now.intro; const int steps = std::min(moved, 4); if (dcProjection) for (int k = wasIntro + 1; k <= intro; ++k) if (dcBattleCursorIntroPass(k)) ++cursorTaskPasses;
        if (!quiet) { if (wasIntro < 1 && intro >= 1 && intro < 60) banners.push_back({1, roundNo, 0, 75}); if (wasIntro < 90 && intro >= 90 && intro < 119) banners.push_back({0, 6, 0, 45}); }
        netCues(now.tick, quiet); if (intro < 120) return;
        const bool frozen = game.sim.now == wasNow; if (dcProjection && mode < 4 && battleTaskClassRuns(4, game.activeTaskMask())) cursorTaskPasses += steps;
        if (mode == 2) while (clockSeen < game.clock) { ++clockSeen; if (!quiet) clockCues(game.roundFrames - clockSeen); }
        if (mode < 4) mode = now.game.over ? 3 : 2; if (mode == 3) paused = false;
        if (!dcProjection || mode < 3) mousePose = dcMousePoseClock(!frozen, a.globalTime, mousePose); if (!dcProjection || mode < 3) for (int k = 0; k < std::max(1, steps); ++k) a.stepAngles(game.sim, frozen || moved == 0);
        if (mode < 4 && sure.roundNo == roundNo && sure.phase >= BattleMatch::Results) {   // the result is shown once it is certain
            game.copyState(sure.game); game.dreamcastRng = look; for (int p = 0; p < 4; ++p) wins[p] = sure.wins[p]; if (!sure.draw) --wins[sure.roundWinner]; endRound(); paused = false;
        }
    }
    void clockCues(int left) {                          // FB_Exe_GAME checks the BCD time after decrementing it
        if (left < 0) return;
        if (game.dreamcastRng && game.sfx) { if (left == 2 * 60 * 60) game.sfx(125); else if (left == 60 * 60) game.sfx(126); else if (left == 30 * 60) game.sfx(127); }
        if (left % 60 == 0) { const int seconds = left / 60, banner = seconds == 3 ? 2 : seconds == 2 ? 1 : seconds == 1 ? 0 : seconds == 30 ? 3 : seconds == 60 ? 4 : seconds == 120 ? 5 : -1; if (banner >= 0) banners.push_back({0, banner, 0, App::countLife(banner)}); }
    }
    std::string notice, seatNames[4]; int noticeTicks = 0, seatWas[4] = {99, 99, 99, 99}; bool ended = false;   // notice: the line under the match while noticeTicks run; ended: the players' games no longer matched
    static int netWords(const App& a) { return a.dcLook || (a.lang == 5 && !a.dcBiosSjis.tex) ? 0 : a.lang; }
    void notices(App& a, const net::Client& c) {        // who left, who is back, and whether the players' games still match
        if (noticeTicks > 0) --noticeTicks; if (c.outOfStep && !ended) { ended = true; a.playSfx(0x13); }
        for (int p = 0; p < 4; ++p) {
            const auto& s = c.room.seats[p]; if (s.kind == net::SeatInfo::Person && s.member >= 0 && s.member < 4 && !c.room.members[s.member].name.empty()) seatNames[p] = NetPages::fit(c.room.members[s.member].name, 16);
            const int now = c.session.predicted.level[p]; if (seatWas[p] != 99 && (now < 0) != (seatWas[p] < 0) && !mine(p)) { notice = netText(netWords(a), now < 0 ? tIsBack : tHasLeft, seatNames[p].empty() ? netText(netWords(a), tPlayer) + " " + std::to_string(p + 1) : seatNames[p]); noticeTicks = 240; } seatWas[p] = now; }
    }
    void drawNotices(App& a) const {
        const net::Client* c = line(); if (!c || !c->matchOn) return; const int lang = netWords(a); std::string big = ended ? netText(lang, tOutOfStep) : c->reconnecting ? netText(lang, tLineLost) : c->waiting() ? netText(lang, tWaiting) : "";
        std::string low = noticeTicks > 0 ? notice : ""; static const int show = a.headless && getenv("CCR_NET_NOTICE") ? atoi(getenv("CCR_NET_NOTICE")) : 0;   // headless captures: 1-3 the windows, 4 the line
        if (show && show < 4) big = netText(lang, show == 1 ? tOutOfStep : show == 2 ? tWaiting : tLineLost); else if (show) low = netText(lang, tHasLeft, "Anna");
        if (!big.empty()) drawNetWindow(a, big, ended || show == 1 ? netText(lang, tOk) : ""); else if (!low.empty()) drawNetLine(a, low);
    }
    void tickOnline(App& a) {
        const net::Client* c = line(); if (!c || (!c->matchOn && mode < 5)) { back = true; return; }   // the match or the line has ended: the room's screen says why
        if (c->matchOn && c->matchSerial != netSerial) hookMatch();
        for (int p = 0; p < 4; ++p) { if (mine(p) || lv[p] >= 0) { pointerSeen[p] = false; continue; }
            const PadInput in = c->session.shown(p); pointerSeen[p] = (in.flags & PadInput::Pointer) != 0; tauntTriggerHeld[p][0] = (in.flags & PadInput::TriggerL) != 0; tauntTriggerHeld[p][1] = (in.flags & PadInput::TriggerR) != 0; }
        if (a.dcLook && (mode == 2 || mode == 3)) phraseTick(a);
        if (dcProjection) ++skyPasses;
        if (mode >= 4 && loggedMode_ != mode) { loggedMode_ = mode; logRound(a); } else if (mode < 4) loggedMode_ = 0;
        samplePads(a);
        for (int p = 0; p < 4; ++p) if (!mine(p) && lv[p] < 0 && pointerSeen[p]) {   // the others' pointers follow softly
            const PadInput in = c->session.shown(p); PadAim& at = padAim[p]; at.previousX = at.x; at.previousY = at.y; at.x += ((in.px + 0.5f) / 256.0f * kCols * kCell - at.x) * 0.5f; at.y += ((in.py + 0.5f) / 256.0f * kRows * kCell - at.y) * 0.5f; curX[p] = at.cellX(); curY[p] = at.cellY(); }
        tickTrails();
        for (auto& bn : banners) bn.tick++; banners.erase(std::remove_if(banners.begin(), banners.end(), [](const Banner& bn) { return bn.tick >= bn.life; }), banners.end());
        notices(a, *c);
        if (mode < 4 || c->session.predicted.roundNo != viewRound) { const BattleMatch& sure = c->session.confirmed; if (online->moved > 0 || viewRound != c->session.predicted.roundNo || (sure.roundNo == viewRound && sure.phase >= BattleMatch::Results)) takeMatch(a, online->moved); else for (size_t i = 0; i < game.sim.ents.size() && i < prev.size(); ++i) prev[i] = {game.sim.ents[i].x, game.sim.ents[i].z}; }
        if (intro < 120) return;
        gTime++; tickRockets(); tickAfter(a);
        if (mode >= 4) { modeTick++; if (mode == 5) tickMatchOver(a); else if (tapped) { tapped = false; netOk = true; } }
    }
    void tickBattle(App& a) { static const int pauseAt = getenv("CCR_PAUSE_TICK") ? atoi(getenv("CCR_PAUSE_TICK")) : -1; if (pauseAt >= 0 && game.frame == pauseAt) paused = true;   // headless test hook: pause at a Battle frame
        if (online) { tickOnline(a); return; }
        if (paused) return;
        if (const char* tt = a.headless ? getenv("CCR_TAUNT") : nullptr) {   // headless checks: "p,side,from,to;..." holds player p's L (0) or R (1) trigger over battle ticks [from, to)
            ++tauntHookTick;
            for (const char* s = tt; *s;) { int p, side, from, to, n = 0; if (sscanf(s, "%d,%d,%d,%d%n", &p, &side, &from, &to, &n) != 4) break;
                if (p >= 0 && p < 4 && (side == 0 || side == 1)) tauntTriggerHeld[p][side] = tauntHookTick >= from && tauntHookTick < to;
                s += n; if (*s == ';') ++s; }
        }
        if (a.dcLook && (mode == 2 || mode == 3)) phraseTick(a);
        if (dcProjection) ++skyPasses;   // background task 0x8c01f272 runs through the 120-tick intro and freezes with the paused task server
        if (mode >= 4 && loggedMode_ != mode) { loggedMode_ = mode; logRound(a); } else if (mode < 4) loggedMode_ = 0;
        samplePads(a); tickTrails();
        for (auto& bn : banners) bn.tick++; banners.erase(std::remove_if(banners.begin(), banners.end(), [](const Banner& bn) { return bn.tick >= bn.life; }), banners.end());   // SmpTskDelete when the counter reaches the lifetime
        if (intro < 120) { intro++; if (dcProjection && dcBattleCursorIntroPass(intro)) ++cursorTaskPasses; if (intro == 1) banners.push_back({1, roundNo, 0, 75}); if (intro == 90) banners.push_back({0, 6, 0, 45}); for (size_t i = 0; i < game.sim.ents.size() && i < prev.size(); i++) prev[i] = {game.sim.ents[i].x, game.sim.ents[i].z}; return; }
        if (dcProjection && (mode == 2 || mode == 3) &&
            battleTaskClassRuns(4, game.activeTaskMask())) ++cursorTaskPasses;
        gTime++;
        tickRockets();
        if (mode == 2 && game.over) { mode = 3; modeTick = 0; }
        tickAfter(a);
        if (mode >= 4) { modeTick++;
            if (mode == 4 && modeTick > 0xf0 && tapped) { tapped = false; nextRound(); }
            else if (mode == 5) {   // FourBattleLoop mode 5 sub-states 0..3 (0x1c5c4): wait for the rocket, 30 ticks, 180 ticks (song 0x11), then the congratulations after 0xf0 ticks; a touch or 0x538 ticks ends
                tickMatchOver(a); }
            return; }   // mode 4: JudgeWin until 0xf0 ticks and a touch   // mode 4: JudgeWin until 0xf0 ticks and a touch; mode 5: until a touch (the original waits at most 0x538 ticks)
        if (mode == 3) { modeTick++; if (modeTick > 0x3b) endRound(); }
        for (size_t i = 0; i < game.sim.ents.size() && i < prev.size(); i++) prev[i] = {game.sim.ents[i].x, game.sim.ents[i].z}; for (int q = 0; q < 4; q++) { game.humanCell[q][0] = curX[q]; game.humanCell[q][1] = curY[q]; }
        if (mouseCursor && aim.inside) { game.humanCell[0][0] = aim.cellX(); game.humanCell[0][1] = aim.cellY(); }
        const int previousClock = game.clock;
        const int simNow = game.sim.now;
        if (mode == 2 || mode == 3) {
            game.vibrate = [] { if (gApp) gApp->requestVibration(); }; game.tick();   // FUN_00035488: a 50 or ? mouse enters a rocket
            if (const char* ce = getenv("CCR_CAT_EATEN")) for (Entity& c : game.sim.ents) if (!c.mouse && !c.rocketIn && c.gbaEaten < atoi(ce)) c.gbaEaten = atoi(ce); }   // headless checks: cats that already ate this many (50 = big)
        if (a.headless && getenv("CCR_SIGN_TRACE")) for (const FieldSign& s : game.sim.signs) if (s.age == 0) printf("sign %d frame %d at %.1f %.1f value %d event %d\n", (int)s.kind, game.frame, s.x, s.z, s.value, game.activeEventKind());
        if (!after.on) mousePose = dcMousePoseClock(game.sim.now != simNow, a.globalTime, mousePose);
        // FB_Exe_GAME checks the BCD time after decrementing it.
        const int left = game.roundFrames - game.clock;
        if (mode == 2 && game.clock != previousClock && left >= 0) {
            if (game.dreamcastRng && game.sfx) {
                if (left == 2 * 60 * 60) game.sfx(125);
                else if (left == 60 * 60) game.sfx(126);
                else if (left == 30 * 60) game.sfx(127);
            }
            if (left % 60 == 0) {
                const int seconds = left / 60;
                const int banner = seconds == 3 ? 2 : seconds == 2 ? 1 : seconds == 1 ? 0 :
                                   seconds == 30 ? 3 : seconds == 60 ? 4 : seconds == 120 ? 5 : -1;
                if (banner >= 0) banners.push_back({0, banner, 0, App::countLife(banner)});
            }
        }
        if (!after.on) a.stepAngles(game.sim, game.sim.now == simNow);   // the entity tasks do not run while the roulette freezes them (Flycast: the cat's phase advanced 15 times over 56 frames of the spin, then every frame)
    }
    void endRound() {   // FourBattleLoop mode 3 after 60 ticks: the only player (team battle: team) with dense rank 0 wins the round
        if (game.teamMode) { int ts[2] = {game.score.team[0], game.score.team[1]}; int tr[2] = {ts[0] >= ts[1] ? 0 : 1, ts[1] >= ts[0] ? 0 : 1}; for (int p = 0; p < 4; p++) rank[p] = tr[p & 1]; modeTick = 0; rockets_.clear(); smokes_.clear(); flashes_.clear();
            if (tr[0] != tr[1]) { int w = tr[0] == 0 ? 0 : 1; roundWinner = w; drawFlag = 0; int old = wins[w]++; matchOver = old == winPoint; if (gApp) { const int k = wins[w] - 1; const float x = (float)w * gApp->layF(0x3e8) + gApp->layF(0x3e4) + gApp->layF(0x30c + winPoint * 0x14 + w * 0x64 + 4 * k); if (gApp->hasDcResult()) rockets_.push_back({4 + w, 0, App::dcWinMarkX(true, w, winPoint, k), 620.0f, 340.0f, 1.0f, 0.4f}); else rockets_.push_back({4 + w, 0, x, 620.0f, phoneArt ? 340.0f : 361.0f, 1.0f, 0.4f}); } } else { drawFlag = 1; matchOver = false; } mode = matchOver ? 5 : 4; return; }
        int sc[4]; for (int p = 0; p < 4; p++) sc[p] = game.score.player[p]; int cnt = 0, w = 0; for (int p = 0; p < 4; p++) { int r = 0; for (int q = 0; q < 4; q++) if (sc[q] > sc[p]) { bool dup = false; for (int k = 0; k < q; k++) if (sc[k] == sc[q]) dup = true; if (!dup) r++; } rank[p] = r; if (r == 0) { cnt++; w = p; } }
        modeTick = 0; rockets_.clear(); smokes_.clear(); flashes_.clear(); if (cnt == 1) { roundWinner = w; drawFlag = 0; int old = wins[w]++; matchOver = old == winPoint; if (gApp) { const int k = wins[w] - 1; const float x = (float)w * gApp->layF(0x108) + gApp->layF(0x104) + gApp->layF(0x19c + winPoint * 0x14 + 4 * k); if (gApp->hasDcResult()) rockets_.push_back({w, 0, App::dcWinMarkX(false, w, winPoint, k), 620.0f, 297.0f, 1.0f, 0.4f}); else rockets_.push_back({w, 0, x, 620.0f, phoneArt ? 297.0f : 361.0f, 1.0f, 0.4f}); } } else { drawFlag = 1; matchOver = false; }
        mode = matchOver ? 5 : 4; }
    void nextRound() { roundNo++; cur = nextBoard(); restart(); mode = 2; }
    int nextBoard() {   // settings battle_next_board: "next" = GA_SetStageNumber(stage + 1, wrapping to 0); "random" = the GBA rule (0x080213B4): a draw mod the board count, redrawn up to 5 times while it equals the last board (the port's own generator, not the ROM's LCG)
        const int n = (int)stages.list.size(); if (!randomNextBoard || n < 2) return (cur + 1) % n;
        int b = cur; for (int k = 0; k < 6 && b == cur; ++k) { boardLcg = boardLcg * 1103515245u + 12345u; b = (int)((boardLcg >> 16) % (uint32_t)n); } return b; }
    const char* next() override { if (online) { const bool out = back || quitToStages; back = quitToStages = false; return out ? "NET_ROOM" : nullptr; } /* Dreamcast: Quit (0x8c01a38c) and the end of the match (0x8c0282b4) both set mode 7, which opens the Stage Select of 4P or Team Battle (Flycast, local/setup_speed/bq, 2026-12-24). */
        if (quitToStages || (back && dcProjection && gApp && gApp->battleReturn.set)) { quitToStages = back = false; return "DC_BATTLE_STAGES"; } if (back) { back = false; return "MENU"; } return nullptr; }
    void draw(App& a, float alpha) override {
        const PhoneScope scope(a, phoneArt); const int GW = cw(), GH = ch();   // the canvas of this battle
        SDL_RenderSetLogicalSize(a.ren, GW, GH); SDL_SetRenderDrawColor(a.ren, 0, 0, a.useDcBattleHud() ? 8 : 0, 255); SDL_RenderClear(a.ren);   // Dreamcast background plane (0, 0, 8) in the Battle and Team Battle frames
        const int panes = (splitScreen && !dcProjection) ? 2 : 1;
        for (int paneIdx = 0; paneIdx < panes; ++paneIdx) {
            if (panes == 2) {
                const SDL_Rect vp{paneIdx * (GW / 2), GH / 4, GW / 2, GH / 2};
                ccrSetLogicalSubViewport(a.ren, GW, GH, vp, 0.5f);
            }
        a.stars.draw(a);
        const bool scene = after.on && dcProjection; if (scene) aimAfter(a, still() ? 1.0f : alpha);   // the board seen by the wandering camera, without anything flat over it
        const Sim& shown = after.on ? after.sim : game.sim;
        if (dcProjection) if (const Model3D* sky = a.models3d.find("sky")) {
            const int ang[3] = {8 * skyPasses, 16 * skyPasses, 8 * skyPasses};
            a.models3d.drawDcSky(a.ren, *sky,
                {field.x(90.0f / 15.0f), field.y(67.5f / 15.0f)},
                {GW / 2.0f, GH / 2.0f}, field.cell / 15.0f, ang, 5.0f, ModelPack::fastSky());
        }
        const bool dcHud = mode < 4 && !scene && a.useDcBattleHud() && (!game.teamMode || a.dcBattleHud.fr.size() >= 41);
        const bool dcPlayerOverlays = dcHud && a.dcBattleHud.fr.size() >= 39;
        const int left = game.over ? 0 : std::max(0, game.roundFrames - game.clock);
        const int seconds = (left + 59) / 60;
        const bool dcResult = mode >= 4 && a.hasDcResult();
        if (phoneArt) { if (mode < 4) a.retBattleHud(game.teamMode, game.score, lv, seconds, intro > 0 && !game.over); }
        else if (!dcHud && !dcResult && !scene) a.drawBattleHud(game.teamMode, intro > 0 && !game.over, game.score, lv);
        const int cursorTicks = dcBattleCursorPasses(dcProjection, cursorTaskPasses, game.frame);
        const int eventKind = game.over ? -1 : game.activeEventKind();
        const bool night = eventKind == GbaNight; int humans = 0, human = 0;
        for (int p = 3; p >= 0; --p) if (mine(p)) { humans++; human = p; }
        // GBA: the leader's own screen loses its mice and cats. Several players on one screen: a dark patch over every leader's rocket instead (this port's adaptation, docs/combine.md).
        const bool blindSolo = eventKind == GbaBlindfold && humans == 1, blindShared = eventKind == GbaBlindfold && humans != 1;
        auto brackets = [&] { for (int p = 0; p < 4; ++p) {
            if (panes == 2 && p != paneIdx) continue;
            const bool cpuCursor = lv[p] >= 0 && dcProjection;
            if (!cpuCursor && ((p == me && touchInput) || (online && !mine(p) && !pointerSeen[p]))) continue;
            const bool mouse = p == me && mouseCursor && !cpuCursor;
            if ((lv[p] >= 0 && !cpuCursor) || (mouse && !aim.inside)) continue;
            const auto [cpuX, cpuY] = cpuCursor ? cursorCell(p) : std::pair<int, int>{-1, -1};
            const int x = cpuCursor ? cpuX : mouse ? aim.cellX() : curX[p];
            const int y = cpuCursor ? cpuY : mouse ? aim.cellY() : curY[p];
            if ((dcProjection && !mouse) || (game.sim.coll[y][x] & 0xF00)) a.queueBracket(x, y, p, dcProjection ? cursorTicks : game.sim.now, dcProjection && (game.sim.coll[y][x] & 0xF00));
        } };
        if (!blindShared && !scene) brackets();
        if (scene) a.models3d.beginDepthScene(a.ren);
        std::optional<ModelPack::Batch> batch(std::in_place, a.models3d, a.ren);
        if (!after.camera.parade) { static const int fc[4] = {1, 3, 4, 5}; a.board(stages.list[cur].st, fc[cur & 3], 0, field); }   // battle floor colour {1,3,4,5}[stage & 3], wall colour 0 (createPlayfieldPreview)
        for (auto& ar : shown.arrows) if (ar.live && !after.camera.parade) {
            if (a.headless && getenv("CCR_ENT_TRACE")) printf("arrow cell %d %d dir %d owner %d hits %d ttl %d\n", ar.x, ar.y, ar.dir, ar.owner, ar.hits, ar.ttl);
            a.arrow(ar.x, ar.y, ar.dir, ar.owner, ar.hits, ar.ttl, field);
        }
        a.mousePoseOverride = dcProjection ? mousePose : -1;
        if (scene && after.camera.parade) drawParade(a);
        else { static const int kTeam[4] = {2, 3, 0, 1}; 
          auto objects = [&] { if (after.on) a.drawFieldObjects(after.sim, after.prev, still() ? 1.0f : alpha, after.puku, field, dcProjection, 0, &after.lids, 1, game.teamMode ? kTeam : nullptr); else a.drawFieldObjects(game.sim, prev, still() ? 1.0f : alpha, game.puku, field, dcProjection, 0, nullptr, -1, game.teamMode ? kTeam : nullptr); };
          auto black = [&](float x0, float y0, float x1, float y1) { float sx = 1, sy = 1; SDL_RenderGetScale(a.ren, &sx, &sy); auto snap = [](float v, float s) { return (std::round(v * s) + 0.01f) / s; };   // whole output pixels, so neighbours leave no seam
              const float l = snap(field.x(x0), sx), t = snap(field.y(y0), sy); const SDL_FRect r{l, t, snap(field.x(x1), sx) - l + 0.01f / sx, snap(field.y(y1), sy) - t + 0.01f / sy}; a.models3d.flushBatch(a.ren); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderFillRectF(a.ren, &r); };
          a.hideCharacters = blindSolo && game.blindfolded(human); a.rocketsInDark = 0;
          if (night) {   // 0x08006c14: everything black but 6 x 6 cells around the player's own rocket; only the pointers show over it (sprites of layer 0; mice, cats, signs and the frames on the cells are on layer 2, the black on layer 1)
              objects(); batch.reset(); a.flushMarkers(field); batch.emplace(a.models3d, a.ren);
              std::vector<SDL_FPoint> lit; for (int p = 0; p < 4; ++p) if (mine(p) || (!humans && p == me)) lit.push_back({game.sim.rocketPos[p][0] + 0.5f, game.sim.rocketPos[p][1] + 0.5f});
              for (int p = 0; p < 4; ++p) if (std::none_of(lit.begin(), lit.end(), [&](const SDL_FPoint& c) { return std::fabs(game.sim.rocketPos[p][0] + 0.5f - c.x) < 3.0f && std::fabs(game.sim.rocketPos[p][1] + 0.5f - c.y) < 3.0f; })) a.rocketsInDark |= 1u << p;
              constexpr float edge = 0.4f; const float left = phoneArt ? 11.0f / 70.0f : edge;   // covers the outer walls; the phone layout's score boxes and Pause begin right beside the wall
              std::vector<float> xs{-left, kCols + edge}, ys{-edge, kRows + edge};
              for (const auto& c : lit) for (float d : {-3.0f, 3.0f}) { xs.push_back(std::clamp(c.x + d, -left, kCols + edge)); ys.push_back(std::clamp(c.y + d, -edge, kRows + edge)); }
              std::sort(xs.begin(), xs.end()); std::sort(ys.begin(), ys.end());
              for (size_t y = 0; y + 1 < ys.size(); ++y) for (size_t x = 0; x + 1 < xs.size(); ++x) {
                  if (xs[x + 1] - xs[x] < 1e-4f || ys[y + 1] - ys[y] < 1e-4f) continue;
                  const float mx = (xs[x] + xs[x + 1]) / 2, my = (ys[y] + ys[y + 1]) / 2;
                  if (std::none_of(lit.begin(), lit.end(), [&](const SDL_FPoint& c) { return std::fabs(mx - c.x) < 3.0f && std::fabs(my - c.y) < 3.0f; })) black(xs[x], ys[y], xs[x + 1], ys[y + 1]);
              }
          } else objects();
          a.hideCharacters = false;
          if (blindShared) { batch.reset(); a.flushMarkers(field); batch.emplace(a.models3d, a.ren);
              for (int p = 0; p < 4; ++p) if (game.blindfolded(p) && (!online || mine(p))) { const float x = game.sim.rocketPos[p][0] + 0.5f, y = game.sim.rocketPos[p][1] + 0.5f; black(std::max(0.0f, x - 2.5f), std::max(0.0f, y - 2.5f), std::min((float)kCols, x + 2.5f), std::min((float)kRows, y + 2.5f)); }
              brackets(); a.flushBrackets(field);
          } }
        batch.reset();
        if (scene) { a.flushMarkers(field); a.models3d.endDepthScene(); drawParadeNames(a); a.models3d.camera3d.on = a.models3d.gpu.wide = false; } gDrawLaps.lap("board");
        a.mousePoseOverride = -1;
        if (!a.dcLook) a.flushMarkers(field); else if (!scene) a.drawFieldSigns(game.sim, field, dcProjection, 0, 2);
        if (dcHud) { if (game.teamMode) a.drawDcTeamHud(game.score, lv, left, game.roundFrames); else a.drawDcBattleHud(game.score, lv, left, game.roundFrames); }
        if (a.dcLook && !scene) a.drawFieldSigns(game.sim, field, dcProjection, 3, 3);   // "Ouch!!" lies over the score boxes and under the crowns, the bursts are behind the boxes (Flycast, local/setup_speed/bq/run5.py)
        const int ranks[] = {game.rankOf(0), game.rankOf(1), game.rankOf(2), game.rankOf(3)};
        const int taskAge = intro + game.frame; gDrawLaps.lap("scores", a.ren);
        if (intro > 0 && !game.over)
            a.drawBattleRankOverlay(game.teamMode, paused, taskAge, game.score, ranks,
                                    wins, game.sim.rocketPos, dcPlayerOverlays, field);
        if (dcPlayerOverlays) { if (game.teamMode) a.drawDcTeamCrowns(taskAge, game.score); else a.drawDcScoreCrowns(taskAge, game.score, ranks); }
        if (!a.dcLook) a.drawFieldSigns(shown, field, dcProjection);   // over the crowns, under the pointers
        if (!a.dcLook && drag.on && !paused && intro >= 120 && !game.over && mine(dragPlayer) && dcBattleAcceptsArrow(dcProjection, game.activeTaskMask(), game.rollPending()) && !(game.sim.coll[drag.cy][drag.cx] & 0xF00)) drag.draw(a, field, 15, dragPlayer);
        if (!scene) for (int p = 0; p < 4; ++p)
            if (lv[p] < 0 || dcProjection) cursorTrails[p].draw(a, p, field.cell, dcProjection);
        gDrawLaps.lap("crowns and trails", a.ren); a.flushMarkers(field); gDrawLaps.lap("markers", a.ren);
        const float cursorAlpha = still() ? 1.0f : alpha;
        if (!scene) for (int p = 0; p < 4; ++p) {
            const bool cpuCursor = lv[p] >= 0 && dcProjection;
            if (lv[p] >= 0 && !cpuCursor) continue;
            if (!cpuCursor && ((p == me && touchInput) || (online && !mine(p) && !pointerSeen[p]))) continue;
            if (!cpuCursor && p == me && mouseCursor) {
                if (aim.inside) a.mouseCursorAt(aim.x, aim.y, p, cursorTicks, field.scale());
            } else if (dcProjection) {
                const auto [cx, cy] = cpuCursor ? cursorCell(p) : std::pair<int, int>{-1, -1};
                const float x = cpuCursor ? field.x(cx + 0.5f) : padAim[p].logicalX(cursorAlpha, field);
                const float y = cpuCursor ? field.y(cy + 0.5f) : padAim[p].logicalY(cursorAlpha, field);
                a.drawDcBattlePadCursor(x, y, p, cursorTicks);   // task+32 starts at player << 14 and advances 0x1000 only in update 0x8c0145ee; Dreamcast sim.now excludes intro, pause and frozen entity-task passes
            } else padAim[p].draw(a, p, game.frame, cursorAlpha, field);
        }
        if (dcPlayerOverlays) {
            for (int p = 0; p < 4; ++p)
                if (lv[p] < 0) a.drawDcPlayerTag(p, taskAge, playerTagStart[p]);
        }
        if (!phoneArt && !dcHud && !dcResult && !scene) { if (panes == 1) ccrResetLogicalViewport(a.ren);   // in-play timer (HD 1.0 clock2D 0x20e54): image 0x69 at scale 0.8; layout struct +0xf0 x = 78, +0xf8 step = 14, +0xf4 y = 84;
          // minutes at x, colon (frame 10) at x + step, tens at x + step + step / 2, ones at that + step; the value is TI_GetGameBCDTime = the BCD countdown rounded up to the next second
          int mm = seconds / 60, ss = seconds % 60;
          const float y = 84.0f; float x = 78.0f; const float step = 14.0f;
          if (a.hdTime.tex) {
              a.blit(a.hdTime, mm % 10, x, y, 0.8f);
              a.blit(a.hdTime, 10, x + step, y, 0.8f);
              const float x2 = x + step + static_cast<int>(step) / 2;
              a.blit(a.hdTime, ss / 10, x2, y, 0.8f);
              a.blit(a.hdTime, ss % 10, x2 + step, y, 0.8f);
          } else if (a.timefont.fr.size() > 10 && a.timefont.fr[0].w > 0) {
              const float scale = 14.0f / a.timefont.fr[0].w;
              const int frames[] = {mm % 10, 10, ss / 10, ss % 10};
              for (int i = 0; i < 4; ++i) a.blit(a.timefont, frames[i], 65.0f + i * 19.0f, y, scale);
          } }
        if (panes == 1) ccrResetLogicalViewport(a.ren); if (!a.dcLook) for (auto& bn : banners) { if (bn.kind == 1) a.roundPanel(bn.mode, bn.tick); else a.battleCount(bn.mode, bn.tick); }
        else { for (auto& bn : banners) { if (bn.kind == 1) a.drawDcRoundPanel(bn.mode, bn.tick); else a.drawDcBattleCount(bn.mode, bn.tick); }
            for (const auto& ph : phrases) if (ph.held >= 0 && (mode == 2 || mode == 3)) a.drawDcPhrase(ph.held, ph.x, ph.y, 1.3f, 1.0f);
            for (const auto& b : phraseBalloons) if (b.t > 0) a.drawDcPhrase(b.index, b.x - 2.0f * b.t, b.y + 1.4f * b.t, 1.3f + (b.t - 1) / 30.0f, (255.0f - 6.0f * b.t) / 255.0f); }   // iPad banner tasks drawn over the HUD (mobile art: not in the Dreamcast look)
        gDrawLaps.lap("cursors, tags, banners", a.ren); int rollTick, roller, outcome; if (dcProjection ? game.gbaRoulette : true) { if (dcProjection) a.paintDrumAhead(); else a.fitLabelsAhead(); if (game.gbaRoulette) a.gbaPicture(2); gDrawLaps.lap("a drum face"); }
        if (game.rouletteDrawState(rollTick, roller, outcome)) {
            const auto& cell = game.sim.rocketPos[roller];
            const bool dcDrum = dcProjection && a.models3d.find("roulette");
            a.prepareRoulette(dcDrum, outcome, game.gbaRoulette, (int)game.lastRoll.size());
            gDrawLaps.lap("drum labels"); const int stop = RouletteLabels::poseOutcome(outcome);
            const auto pose = battleRoulettePose(rollTick, cell[0], cell[1], stop, field.left, field.top, field.cell / kCell);
            // Slot 99 is byte-identical across the five exported iPad language packs.
            if (dcDrum) {
                const auto native = dreamcastRoulettePose(rollTick, cell[0], cell[1], stop);
                a.models3d.drawDcRoulette(a.ren, *a.models3d.find("roulette"),
                    {field.x(native.x / kCell), field.y(native.z / kCell)}, {GW / 2.0f, GH / 2.0f},
                    field.cell / kCell, native.height, native.angle * (6.283185307179586f / 65536.0f), native.scale);
            } else a.rouletteDraw.draw(a.ren, a.models3d, a.root + "/ret_all/loc_en/img_99", pose, GW, GH);
            // The ROM's "Special!" bubble (0x08006F45: OBJ 64 x 32 at 160, 38; the GBA board starts at 40, 1 with 16-pixel cells), from 30 ticks after the drum stops until the event starts. The Dreamcast drum's name is larger and higher: there the tail's tip is moved to the same place above it.
            if (outcome == GbaGoldenMice && rollTick >= 60) if (SDL_Texture* bubble = a.gbaPicture(2)) {
                const float px = field.cell / 16.0f; const SDL_FRect to{field.x(dcDrum ? 8.5f : 7.5f), field.y(dcDrum ? 1.7f : 37.0f / 16.0f), 64.0f * px, 32.0f * px};
                SDL_RenderCopyF(a.ren, bubble, nullptr, &to); }
            if (a.headless && getenv("CCR_ROULETTE_DRAW_TRACE"))
                printf("roulette %d %d %d %d %d %a %a %a %a\n", game.frame, rollTick, roller,
                       cell[0], cell[1], pose.x, pose.y, pose.degrees, pose.scale);
        }
        if (mode >= 4) { int sc[4]; for (int p = 0; p < 4; p++) sc[p] = game.score.player[p]; int reach = 0; if (!(gTime & 0x20) && !matchOver) for (int p = 0; p < 4; p++) if (wins[p] == winPoint) reach |= 1 << p;   // PM_DispReach: blinks with the global time, none when the match is over
            if (dcResult) {
                if (panes == 1) ccrResetLogicalViewport(a.ren);
                const int ts[2] = {game.score.team[0], game.score.team[1]};
                if (mode == 4 || sub5 < 3) {   // the match-over phase that counts up to Congratulations no longer draws the panels (0x8c028280)
                a.drawDcBattleResult(game.teamMode, game.teamMode ? ts : sc, wins, roundWinner, drawFlag != 0, winPoint, game.teamMode ? reach & 3 : reach, !rockets_.empty());
                for (auto& s : smokes_) if (s.n >= 1) a.dcResultSprite(a.dcBattleResult, App::DcrSmoke + std::min(14, s.n - 1), s.x + 15.0f - 17.6f, s.y + 40.0f - 17.6f, 1.1f, {255, 255, 255, 255}, SDL_BLENDMODE_ADD);
                for (auto& f : flashes_) a.dcResultSprite(a.dcBattleResult, App::DcrBurst, f.x - 128.0f * f.scale, f.y - 64.0f * f.scale, f.scale, {204, 204, 204, 178}, SDL_BLENDMODE_ADD);
                for (auto& rk : rockets_) a.dcWinMark(rk.player + 1, rk.x + 14.0f - 14.0f * rk.scale, rk.y + 19.0f - 19.0f * rk.scale, rk.scale);
                }
                if (congra) a.drawDcCongratulations(game.teamMode, roundWinner, lv[roundWinner] >= 0, cnt5 - 0xf0);
            } else {
            const bool panels = mode == 4 || sub5 < 3;   // FourBattleLoop, iPad 0x1c664 and iPhone 1.1.2 0x1bbd8: the scene after the match no longer calls JudgeWin, and the win rocket is gone
            if (!panels) {} else if (game.teamMode) { int ts[2] = {game.score.team[0], game.score.team[1]}, tr[2] = {rank[0], rank[1]}; a.judgeWinTeam(ts, tr, wins, roundWinner, drawFlag, winPoint, reach & 3, !phoneArt); } else a.judgeWin(sc, rank, wins, roundWinner, drawFlag, winPoint, reach, !phoneArt);   // 1.1.2 lights the new win only from the next round on
            if (panels) for (auto& s : smokes_) a.drawImage(0x92, s.n, s.x, s.y - a.layF(game.teamMode ? 0x410 : 0x230), 0, 1.0f, 255);
            if (panels) for (auto& rk : rockets_) a.drawImage(0x5d, rk.player, rk.x, rk.y - a.layF(game.teamMode ? 0x40c : 0x22c), 0, rk.scale, 255);
            if (mode == 5 && sub5 == 3 && cnt5 <= 0xf0 + 30) drawCongraRockets(a);
            if (congra && phoneArt && game.teamMode) { a.drawImage(0x90, 0, a.layF(0x208), a.layF(0x20c), 0, 1.0f, 255); for (int k = 0; k < 2; ++k) a.drawImage(0x62, roundWinner + 2 * k, a.retLayF(0x430 + 4 * k), a.retLayF(0x438), 0, 2.0f, 255); }
            else if (congra) { a.drawImage(0x90, 0, a.layF(0x208), a.layF(0x20c), 0, 1.0f, 255); a.drawImage(0x62, roundWinner, a.layF(0x214), a.layF(0x218), 0, 2.0f, 255); }   // DispCongraDrawPriority 0x1f990
            for (auto& f : flashes_) a.drawImage(0x87, 4, f.x, f.y - a.layF(game.teamMode ? 0x40c : 0x22c), 0, f.scale, 0x40); } }
        if (panes == 1) ccrResetLogicalViewport(a.ren);
        if (paused && dcProjection && a.dcPause.tex) {
            if (game.teamMode && a.dcPauseTeam.tex) {   // Team Battle: four quads at y 352 (Flycast team pause frame): 256 x 128 at x 16 and 320, 64 x 128 at x 272 and 576
                for (int t = 0; t < 2; ++t) {   // each pair of quads is one piece of the sheet
                    const SDL_FRect dst{(16 + 304 * t) * 1.6f, 352 * 1.6f, 320 * 1.6f, 128 * 1.6f};
                    SDL_RenderCopyF(a.ren, a.dcPauseTeam.tex, &a.dcPauseTeam.fr[t], &dst);
                }
            } else if (a.dcPauseBoxes.tex) for (int p = 0; p < 4; ++p) {   // the score panels become the four win boxes (Flycast Battle pause frame, 640 x 480): 128 x 128 at x 16 + 152p, y 320, with a 32 x 128 end piece
                const SDL_FRect dst{(16 + 152 * p) * 1.6f, 512, 256, 128 * 1.6f};   // drawn as one piece: two rounded ones left a line between them at 1920x1200
                SDL_RenderCopyF(a.ren, a.dcPauseBoxes.tex, &a.dcPauseBoxes.fr[p], &dst);
            }
            if (a.dcPauseMarks.tex) {   // three 64 x 64 rockets per box (Flycast pause frames): the sheet's grey rocket for rounds not won, the player's colour for each win (marks: white, blue, yellow, red, green, rebl, yegr)
                const int count = game.teamMode ? 2 : 4;
                for (int p = 0; p < count; ++p) for (int k = 0; k < 3; ++k) {
                    const bool won = k < wins[p];
                    const int tile = won ? (game.teamMode ? 5 + p : 1 + p) : 0;
                    const float x = game.teamMode ? 191.0f + 150.0f * p + 40.0f * k : 38.0f + 152.0f * p + 40.0f * k, y = game.teamMode ? 395.0f : 361.0f;
                    const SDL_Rect src = a.dcPauseMarks.fr[tile], dst{(int)std::lround(x * 1.6f), (int)std::lround(y * 1.6f), 102, 102};
                    SDL_RenderCopy(a.ren, a.dcPauseMarks.tex, &src, &dst);
                }
            }
            a.drawDcPause(-60.0f, 270.0f, pauseQuit);
        }   // Flycast Battle pause frame: the Puzzle overlay 60 pixels higher (the "Player 1" plate and the win boxes are not drawn yet)
        else if (paused) {
            if (phoneArt) { int reach = 0; if (!(gTime & 0x20)) for (int p = 0; p < (game.teamMode ? 2 : 4); ++p) if (wins[p] == winPoint) reach |= 1 << p; a.retBattlePause(game.teamMode, wins, winPoint, reach, pausedBy, !pauseQuit); }
            else if (a.hdPause.tex) {
                SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 0xc0);
                SDL_Rect all{0, 0, GW, GH};
                SDL_RenderFillRect(a.ren, &all);
                a.drawIpadPauseBanner(!pauseQuit);
            }
        }
        if (panes == 2) a.text(paneIdx == 0 ? "P1" : "P2", phoneArt ? 136 : 24, 16, 28, 255);   // phone: on the board, clear of the clock
        }
        if (panes == 2) {
            SDL_RenderSetLogicalSize(a.ren, GW, GH);
            SDL_SetRenderDrawColor(a.ren, 220, 220, 240, 255);
            const SDL_Rect div{GW / 2 - 1, GH / 4, 2, GH / 2};
            SDL_RenderFillRect(a.ren, &div);
        }
        if (online) drawNotices(a);
    }
};

// Title attract playback: USA KEY_STAGE000.BIN, measured against the original task loop.
struct DcAttractMode : BattleMode {
    DcDemo demo;
    size_t record = 0;
    int loading = 11; // synchronous Flycast seed -> first replay frame; black through record zero
    int exitTick = -1;
    bool naturalEnd = false;
    bool loadDemo(App& a) {
        if (!demo.load((a.root + "/dreamcast/files/ENGLISH/KEY_STAGE000.BIN").c_str())) return false;
        for (int& level : lv) level = -1;
        game.dreamcastRng = true;
        fixedSeed = true;
        if (!load(a.root, 0, 0xdead0cabu, nullptr, 0)) return false;
        a.resetEntityAnim();
        game.gbaRoulette = false; // a recorded Dreamcast battle
        game.gbaCatGrowth = game.gbaCatHit = false; for (int& h : game.handicap) h = 0;
        game.rotateOwn = false; // original arrow manager flag at 0x8c186171 is zero
        game.gtOff = -1; // first roll: original TI_GetGameTime 309, simulation frame 310
        return true;
    }
    void event(App&, const SDL_Event& e) override {
        if ((e.type == SDL_KEYDOWN && !e.key.repeat &&
             (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_SPACE)) ||
            e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_FINGERDOWN ||
            (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_START)) {
            if (exitTick < 0) exitTick = 0;
        }
    }
    void tick(App& a) override {
        if (loading > 0) { --loading; return; }
        if (exitTick >= 0) { BattleMode::tick(a); ++exitTick; return; }
        if (++record >= demo.frames.size()) { naturalEnd = true; exitTick = 0; return; }
        if (intro >= 120 && !game.rollPending()) {
            static constexpr uint32_t masks[] = {4, 0x400, 0x200, 2};
            for (int p = 0; p < 4; ++p) {
                auto& cursor = padAim[p];
                cursor.previousX = cursor.x; cursor.previousY = cursor.y;
                const auto& input = demo.frames[record][p];
                cursor.DcCursor::tick(input.held, input.x, input.y);
                curX[p] = cursor.cellX(); curY[p] = cursor.cellY();
                for (int dir = 0; dir < 4; ++dir) if (demo.pressed(record, p) & masks[dir])
                    game.placeArrow(p, curX[p], curY[p], dir);
            }
        } else for (auto& cursor : padAim) { cursor.previousX = cursor.x; cursor.previousY = cursor.y; }
        BattleMode::tick(a);
        if (a.headless && getenv("CCR_DEMO_STATE_TRACE"))
            printf("demo %zu %d %08x %d %d %d %d %.9g %.9g\n", record, game.frame,
                   game.gen->rng().dreamcastState(), game.score.player[0], game.score.player[1],
                   game.score.player[2], game.score.player[3], padAim[0].x, padAim[0].y);
    }
    const char* next() override { return exitTick >= 13 ? (naturalEnd ? "STARTUP" : "DC_TITLE") : nullptr; }
    void draw(App& a, float alpha) override {
        if (loading > 0 || record == 0) {
            SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren); return;
        }
        BattleMode::draw(a, alpha);
        // FUN_8c015160: counter & 0x18, at (176,220), UV ends 255/256.
        if (exitTick < 0 && ((record + 1) & 0x18) && a.dcStartup.fr.size() >= 8) {
            SDL_RenderSetLogicalSize(a.ren, 640, 480);
            const SDL_Rect& r = a.dcStartup.fr[7];
            const float u0 = (float)r.x / a.dcStartup.w, v0 = (float)r.y / a.dcStartup.h;
            const float u1 = (r.x + r.w * (255.0f / 256.0f)) / a.dcStartup.w;
            const float v1 = (r.y + r.h * (255.0f / 256.0f)) / a.dcStartup.h;
            const SDL_Color white{255,255,255,255};
            SDL_Vertex v[4] = {{{176,220},white,{u0,v0}},{{176,252},white,{u0,v1}},
                               {{688,220},white,{u1,v0}},{{688,252},white,{u1,v1}}};
            const int indices[] = {0,1,2,2,1,3};
            SDL_RenderGeometry(a.ren, a.dcStartup.tex, v, 4, indices, 6);
        }
        if (exitTick > 0) {
            SDL_RenderSetLogicalSize(a.ren, 640, 480);
            SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(a.ren, 0, 0, 0, static_cast<Uint8>(std::lround(std::min(exitTick,11) * (255.0f / 11.0f))));
            SDL_RenderFillRect(a.ren, nullptr);
        }
    }
};

static int saveFrame(SDL_Renderer* renderer, const char* path) {
    int width, height;
    if (SDL_GetRendererOutputSize(renderer, &width, &height) < 0) return 1;
    // SDL2 reads back the current viewport. Capture the full output even if
    // the screen changed its logical size after drawing, as TitleMode does.
    if (SDL_RenderSetLogicalSize(renderer, 0, 0) < 0) return 1;
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return 1;
    const bool saved = SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888,
                                            surface->pixels, surface->pitch) == 0 &&
                       SDL_SaveBMP(surface, path) == 0;
    SDL_FreeSurface(surface);
    return saved ? 0 : 1;
}

// Keeps the CPU side of drawing inside the 60 Hz budget on big outputs (the 3D raster cost follows the pixel count). `smoothed` is a running average of the draw time in ms.
// Over 14 ms the scene is rasterised a little smaller and smoothed up (never below 1.2 pixels per logical pixel, never above the output scale); under 9 ms it creeps back
// to full size. Sizes that already fit never change; a pinned cap (CCR_3D_SCALE) disables this.
static void adaptRasterScale(ModelPack& pack, double& smoothed, double sampleMs, bool pinned) {
    smoothed += (sampleMs - smoothed) * 0.1;
    if (pinned) return;
    if (smoothed > 14.0 && pack.lastOutputScale > 1.25f) pack.scaleCap = std::max(1.2f, std::min(pack.scaleCap, pack.lastOutputScale) * 0.94f);
    else if (smoothed < 9.0 && pack.scaleCap < 100.0f) pack.scaleCap = pack.scaleCap * 1.03f >= pack.lastOutputScale ? 100.0f : pack.scaleCap * 1.03f;
}

// Adds one display frame to the 60 Hz tick accumulator. On a display running at the tick rate, timer jitter alone would give 0 or 2 ticks on some frames (visible stutter),
// so such a frame counts as exactly one tick. The difference is kept in `debt` and repaid as a whole tick, so the game speed stays exact on 59.94 Hz or 57 Hz displays too.
// Whether the display runs at the tick rate is judged by `usual`, the running average of the frame times (0 at the start): a slow tablet hands its frames over after 10 to 26 ms although the display
// shows them evenly, one per refresh, and going by each single time made everything stand still on some frames and jump on others (Fire HD 10, the title's rocket, 2026-12-24).
static void paceFrame(double& acc, double& debt, double& usual, double frameDt, double dt, bool vsync) {
    usual = usual <= 0 ? frameDt : usual + (std::min(frameDt, 4 * dt) - usual) * 0.05;
    if (vsync && std::fabs(usual - dt) < 0.0025 && frameDt < 2.2 * dt) {
        debt += acc + frameDt - dt; acc = dt;
        if (debt >= dt) { acc += dt; debt -= dt; }
        else if (debt <= -dt) { acc = 0; debt += dt; }
    } else {
        acc += frameDt + debt; debt = 0;
        if (acc < 0) { debt = acc; acc = 0; }
    }
    if (acc > 0.25) acc = 0.25;
}

// Opt-in frame-time trace for performance work: CCR_PERF=1, or on a phone `adb shell setprop debug.ccr.perf 1` before starting the app (read with `adb logcat -s SDL/APP`).
// `cpu` is the frame thread's own processor time, so 16.7 ms minus cpu is its headroom at 60 fps. `wall` also contains waiting: with vsync a phone's driver often waits for the
// display inside the first draw call of the next frame instead of in Present.
struct FrameTrace {
    enum Phase { Events, Ticks, Music, Draw, Present, Count };
    bool on = false; double phase[Count] = {}; std::vector<double> work, intervals; Uint64 mark = 0; double cpuMark = 0; std::string screen; int still = 0, jumps = 0;   // frames without a tick and with more than one
    void moved(int ticks) { still += ticks < 1; jumps += ticks > 1; }
    FrameTrace() {
        on = getenv("CCR_PERF") != nullptr;
#ifdef __ANDROID__
        char v[PROP_VALUE_MAX] = {}; if (__system_property_get("debug.ccr.perf", v) > 0 && v[0] == '1') on = true;
#endif
    }
    static double ms(Uint64 a, Uint64 b) { return 1000.0 * (double)(b - a) / (double)SDL_GetPerformanceFrequency(); }
    static double cpuMs() {
#if defined(__ANDROID__) || defined(__linux__) || defined(__APPLE__)
        timespec t{}; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
#else
        return ms(0, SDL_GetPerformanceCounter());
#endif
    }
    void begin() { if (on) { gDrawLaps.on = true; gDrawLaps.begin(); cpuMark = cpuMs(); mark = SDL_GetPerformanceCounter(); for (double& p : phase) p = 0; } }
    void lap(Phase p) { if (on) { const Uint64 t = SDL_GetPerformanceCounter(); phase[p] += ms(mark, t); mark = t; } }
    void end(double interval, float scale) {
        if (!on) return;
        const double w = cpuMs() - cpuMark, late = interval * 1000.0;
        work.push_back(w); intervals.push_back(interval * 1000.0);
        if (w > 10.0 || late > 25.0) SDL_Log("perf SLOW %s cpu %.1f ms, last interval %.1f; wall: events %.1f ticks %.1f music %.1f draw %.1f present %.1f; steps:%s", screen.c_str(), w, late, phase[Events], phase[Ticks], phase[Music], phase[Draw], phase[Present], gDrawLaps.steps.c_str());
        if (work.size() < 120) return;
        double sum = 0, isum = 0; for (double x : work) sum += x; for (double x : intervals) isum += x;
        const size_t lateFrames = (size_t)std::count_if(intervals.begin(), intervals.end(), [](double x) { return x > 20.0; });
        std::sort(work.begin(), work.end());
        SDL_Log("perf %s fps %.1f still %d jumps %d late %d/120 cpu avg %.2f p95 %.2f max %.2f ms scale %.2f", screen.c_str(), 1000.0 * intervals.size() / isum, still, jumps, (int)lateFrames, sum / work.size(), work[114], work.back(), scale);
        work.clear(); intervals.clear(); still = jumps = 0;
    }
};

#ifdef __ANDROID__
extern "C" __attribute__((visibility("default"), used)) int ccr_render_sounds(const char* source, const char* target) { FILE* in = fopen(source, "rb"); return ccr::sound::renderAndClose(in, in ? fopen(target, "wb") : nullptr); }   // called by tools/native_sound.py during setup
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
    if (argc == 4 && !strcmp(argv[1], "--render-sound")) {   // tools/native_sound.py, during setup; the names as Windows has them, in any alphabet
        int count = 0; LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count); FILE* in = wide && count == 4 ? _wfopen(wide[2], L"rb") : nullptr;
        return ccr::sound::renderAndClose(in, in ? _wfopen(wide[3], L"wb") : nullptr);
    }
#elif !defined(__EMSCRIPTEN__)
    if (argc == 4 && !strcmp(argv[1], "--render-sound")) { FILE* in = fopen(argv[2], "rb"); return ccr::sound::renderAndClose(in, in ? fopen(argv[3], "wb") : nullptr); }
#endif
#ifdef _WIN32
    if (argc > 1 && !strcmp(argv[1], "--prepare")) return prepareLauncherAssets();
#elif !defined(__EMSCRIPTEN__)
    if (argc > 1 && !strcmp(argv[1], "--prepare")) return prepareLauncherAssets(argc, argv);
#endif
    if (getenv("CCR_STARTUP_FLOW_TRACE")) {
        Startup splash;
        float elapsed;
        int press;
        while (scanf("%f %d", &elapsed, &press) == 2) {
            if (press) splash.press();
            const bool jingle = splash.tick(elapsed);
            printf("%d %a %d %d %d\n", static_cast<int>(splash.phase), splash.timer,
                   jingle ? 1 : 0, splash.opacity(), splash.blackout());
            if (splash.phase == Startup::Title) splash = Startup{};
        }
        return 0;
    }
    if (getenv("CCR_MOUSE_GHOST_TRACE")) {
        MouseGhost ghost{};
        while (scanf("%f %f %d", &ghost.x, &ghost.z, &ghost.angle) == 3) {
            ghost.age = 0;
            for (int i = 1; i < 48; ++i) {
                ghost.tick();
                printf("%d %d %d %a %a %a\n", ghost.image(), ghost.age & 7, ghost.flags(),
                       ghost.x * (CELL / kCell) + OX, ghost.z * (CELL / kCell) + OY, ghost.scale());
            }
        }
        return 0;
    }
    if (getenv("CCR_ROCKET_LAUNCH_TRACE")) {
        int player, team, x, y;
        unsigned globalTime;
        while (scanf("%d %d %d %d %u", &player, &team, &x, &y, &globalTime) == 5) {
            if (player < 0 || player >= 4 || x < 0 || x >= kCols || y < 0 || y >= kRows) return 1;
            const float worldX = (x + 0.5f) * kCell, worldZ = (y + 0.5f) * kCell;
            RocketLaunch launch;
            RocketLid lid;
            std::vector<std::pair<RocketLaunchImage, int>> images;
            for (int tick = 0; tick < 240; ++tick) {
                images.clear();
                lid.tick(x, y, globalTime + tick);
                launch.tick(globalTime + tick);
                if (launch.visible())
                    images.emplace_back(rocketLaunchImage(player, team != 0, worldX, worldZ, launch.height,
                                                          CELL / kCell, OX, OY), 0);
                const auto lidImage = rocketLidImage(player, team != 0, x, y, lid.openness,
                                                     worldX, worldZ, CELL / kCell, OX, OY);
                images.emplace_back(RocketLaunchImage{static_cast<int>(worldZ), lidImage.image, lidImage.frame,
                    255, lidImage.x, lidImage.y, 0.8f}, lidImage.flags);
                for (const auto& puff : launch.smoke)
                    if (puff.visible())
                        images.emplace_back(rocketSmokeImage(worldX, worldZ, puff, CELL / kCell, OX, OY), 0);
                std::stable_sort(images.begin(), images.end(),
                                 [](const auto& a, const auto& b) { return a.first.depth < b.first.depth; });
                for (const auto& [image, flags] : images)
                    printf("%d %d %d %d %d %d %a %a %a\n", tick, image.depth, image.image, image.frame,
                           image.alpha, flags, image.x, image.y, image.scale);
            }
            puts("");
        }
        return 0;
    }
    if (getenv("CCR_ROCKET_LID_TRACE")) {
        int player, team, x, y;
        unsigned globalTime;
        while (scanf("%d %d %d %d %u", &player, &team, &x, &y, &globalTime) == 5) {
            if (player < 0 || player >= 4 || x < 0 || x >= kCols || y < 0 || y >= kRows) return 1;
            RocketLid lid;
            for (int i = 0; i < 640; ++i) {
                lid.tick(x, y, globalTime + i);
                const auto image = rocketLidImage(player, team != 0, x, y, lid.openness,
                    (x + 0.5f) * kCell, (y + 0.5f) * kCell, CELL / kCell, OX, OY);
                printf("%d %d %d %a %d %d %d %a %a\n", lid.phase, lid.count, lid.angle,
                       lid.openness, image.image, image.frame, image.flags, image.x, image.y);
            }
        }
        return 0;
    }
    if (getenv("CCR_ROULETTE_MESH_TRACE")) {
        RoulettePose pose;
        float u0, v0, u1, v1;
        while (scanf("%f %f %f %f %f %f %f %f", &pose.x, &pose.y, &pose.degrees,
                     &pose.scale, &u0, &v0, &u1, &v1) == 8) {
            const auto mesh = makeRouletteMesh(u0, v0, u1, v1);
            for (const auto index : mesh.indices) printf("%u ", static_cast<unsigned>(index));
            puts("");
            for (const auto& v : mesh.vertices) {
                const auto p = projectRouletteVertex(v, pose);
                printf("%a %a %a %a %a %a %a %a %a %a %a\n",
                       v.nx, v.ny, v.nz, v.x, v.y, v.z, v.u, v.v, p.x, p.y, p.inverseDepth);
            }
        }
        return 0;
    }
    if (getenv("CCR_ROULETTE_POSE_TRACE")) {
        int rocketX, rocketY, outcome;
        while (scanf("%d %d %d", &rocketX, &rocketY, &outcome) == 3) {
            if (rocketX < 0 || rocketX >= kCols || rocketY < 0 || rocketY >= kRows ||
                outcome < 0 || outcome >= 8) return 1;
            for (int tick = 0; tick < 120; ++tick) {
                const auto pose = battleRoulettePose(tick, rocketX, rocketY, outcome, OX, OY, CELL / kCell);
                printf("%a %a %a %a\n", pose.x, pose.y, pose.degrees, pose.scale);
            }
        }
        return 0;
    }
    if (getenv("CCR_PSTEST23")) {
        PlayersTextureLoad load;
        int width, count;
        float dt;
        if (scanf("%d %d %f %f %f %f %u %u %f %u %u", &width, &count, &dt,
                  &load.pulse, &load.pulseRate,
                  &load.preview.elapsed, &load.preview.frame, &load.preview.frameCount,
                  &load.character.elapsed, &load.character.frame, &load.character.frameCount) != 11 ||
            count < 0) return 1;
        for (int i = 0; i < count; ++i) {
            int texture;
            if (scanf("%d", &texture) != 1) return 1;
            load.textures.push_back(texture);
        }
        while (true) {
            const bool finished = load.step(dt, width,
                [](int texture, int space) { printf("put:%d:%d ", texture, space); },
                [](int texture) { printf("destroy:%d ", texture); });
            printf("%d %zu %a %a %a %u %a %u\n", finished ? 0x24 : 0x23, load.loaded,
                   load.pulse, load.pulseRate, load.preview.elapsed, load.preview.frame,
                   load.character.elapsed, load.character.frame);
            if (finished) return 0;
        }
    }
    bool portableFlag = false;   // --portable anywhere on the command line: saves, settings and logs go to <program folder>/data
    for (int i = 1; i < argc; ) { if (!strcmp(argv[i], "--portable")) { portableFlag = true; for (int j = i; j < argc; j++) argv[j] = argv[j + 1]; --argc; } else ++i; }
    // Asset folder: first argument, else CCR_ASSETS, else the usual places (next to the exe, the repo's local cache, %APPDATA%/ChuChuRocketReNyastered/assets, then the older %APPDATA%/ReNyastered/assets).
    std::string root; int shift = 0;
    auto hasAssets = [](const std::string& d) {
        for (const std::string& path : {d + "/ret_all/r0930.tex.bin", d + "/dreamcast/models.bin"}) {
            FILE* f = fopen(path.c_str(), "rb");
            if (f) { fclose(f); return true; }
        }
        return false;
    };
    if (argc >= 2 && std::string(argv[1]) != "--pack" && std::string(argv[1]) != "menu" && std::string(argv[1]) != "models" && std::string(argv[1]) != "puzzle" && std::string(argv[1]) != "battle" && std::string(argv[1]) != "title") { root = argv[1]; shift = 1; }
    else {
        std::vector<std::string> cand; if (const char* e = getenv("CCR_ASSETS")) cand.push_back(e);
        char* bp = SDL_GetBasePath(); std::string base = bp ? bp : ""; if (bp) SDL_free(bp);
        cand.push_back(base + "assets"); cand.push_back(base + "../../local/cache/assets"); cand.push_back(base + "../../../local/cache/assets"); cand.push_back("local/cache/assets");
#ifndef _WIN32
        if (const char* xdg = getenv("XDG_CONFIG_HOME")) cand.push_back(std::string(xdg) + "/ChuChuRocketReNyastered/assets");   // where RecompLauncher's {config} points on Linux
        if (const char* home = getenv("HOME")) { cand.push_back(std::string(home) + "/.config/ChuChuRocketReNyastered/assets"); cand.push_back(std::string(home) + "/Library/Application Support/ChuChuRocketReNyastered/assets"); }
#endif
        if (const char* ap = getenv("APPDATA")) { cand.push_back(std::string(ap) + "/ChuChuRocketReNyastered/assets"); cand.push_back(std::string(ap) + "/ReNyastered/assets"); }   // the second is the folder name used before 2026-11-17
        for (auto& c : cand) if (hasAssets(c)) { root = c; break; }
        if (root.empty()) {
#ifdef _WIN32
            const char* msg = "Game assets not found.\n\nIn RecompLauncher run Easy Setup first and pick the folder with your original game files. Without the launcher, run setup.cmd from a source checkout, or start ccr with the asset folder as its first argument (or set CCR_ASSETS).";
#else
            const char* msg = "Game assets not found.\n\nThey are extracted once from your own copies of the game. In RecompLauncher run Easy Setup first and pick the folder with your original files. Without the launcher, run this once in a terminal:\n    ./ccr --prepare \"/folder/with/your/game/files\"\n(needs Python 3.10+ with Pillow; add --download-python to let setup install Pillow into a private environment), then start ccr again. The assets go to ~/.config/ChuChuRocketReNyastered/assets and setup.log there lists problems.";
#endif
            printf("%s\n", msg); if (!getenv("CCR_SHOT") && !getenv("CCR_HEADLESS") && !getenv("CCR_BENCH") && SDL_Init(SDL_INIT_VIDEO) == 0) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "ChuChu Rocket! Re-Nyastered", msg, nullptr); SDL_Quit(); } return 2;
        }
    }
#ifndef __EMSCRIPTEN__
    if (argc > 1 + shift && !strcmp(argv[1 + shift], "--pack")) {   // ccr [assets folder] --pack [file]: the finished data in one file for another device
        const std::string file = argc > 2 + shift ? argv[2 + shift] : ccr::pack::kFileName; ccr::pack::Job job; job.start(root, file);
        for (int shown = -1; job.state == 1; SDL_Delay(50)) if (const int p = job.progress / 10; p != shown) { printf("%d%%\n", shown = p); fflush(stdout); }
        if (job.state != 2) { printf("The pack could not be made: %s\n", job.problem.c_str()); return 1; }
        printf("Ready: %s\nCopy it to the other device and choose it on the app's first screen.\n", file.c_str()); return 0;
    }
#endif
    if (argc > 1 + shift && !strcmp(argv[1 + shift], "--launcher")) {
        if (!hasAssets(root)) {   // launched by RecompLauncher before setup finished (or setup failed): say so instead of exiting silently
            const std::string m = "The extracted game assets were not found in:\n" + root + "\n\nIn RecompLauncher run Easy Setup (pick the folder with your original game files) and wait for it to finish; its log is setup.log in the same data folder.";
            printf("%s\n", m.c_str()); if (!getenv("CCR_SHOT") && !getenv("CCR_HEADLESS") && !getenv("CCR_BENCH") && SDL_Init(SDL_INIT_VIDEO) == 0) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "ChuChu Rocket! Re-Nyastered", m.c_str(), nullptr); SDL_Quit(); }
            return 2;
        }
        ++shift;
        if (!getenv("CCR_FULLSCREEN")) {
            const char* mode = getenv("RECOMPLAUNCHER_MODE");
            if (mode && !strcmp(mode, "bigpicture")) ccrSetEnv("CCR_FULLSCREEN", "1", 1);
        }
        while (argc > 1 + shift) {
            const char* arg = argv[1 + shift];
            if (!strcmp(arg, "--fullscreen")) ccrSetEnv("CCR_FULLSCREEN", "1", 1);
            else if (!strcmp(arg, "--windowed")) ccrSetEnv("CCR_FULLSCREEN", "", 1);
            else if (!strcmp(arg, "--vsync")) ccrSetEnv("CCR_VSYNC", "1", 1);
            else if (!strcmp(arg, "--no-vsync")) ccrSetEnv("CCR_VSYNC", "0", 1);
            else if (!strcmp(arg, "--filter=nearest")) ccrSetEnv("CCR_FILTER", "nearest", 1);
            else if (!strcmp(arg, "--filter=linear")) ccrSetEnv("CCR_FILTER", "linear", 1);
            else if (!strncmp(arg, "--presentation=", 15)) ccrSetEnv("CCR_PRESENTATION", arg + 15, 1);   // RecompLauncher "Look": dreamcast or mobile (absent = the settings.ini choice)
            else if (!strncmp(arg, "--mobile-layout=", 16)) ccrSetEnv("CCR_LAYOUT", arg + 16, 1);   // RecompLauncher "Mobile layout": phone or tablet
            else if (!strncmp(arg, "--sound=", 8)) ccrSetEnv("CCR_SOUND_SOURCE", arg + 8, 1);
            else break;
            ++shift;
        }
    }

    App app; app.root = root;
    {   // data folder, readable settings and the rotating log (core/userdata.hpp)
        char* bp2 = SDL_GetBasePath(); const std::string programDir = bp2 ? bp2 : "."; if (bp2) SDL_free(bp2);
        const bool quiet = (getenv("CCR_SHOT") || getenv("CCR_HEADLESS") || getenv("CCR_BENCH")) && !getenv("CCR_USERDATA_TEST");   // test runs never create settings or logs (CCR_USERDATA_TEST=1 exercises them headlessly)
        app.saveDir = quiet ? root : resolveDataDir(programDir, root, portableFlag); app.testRun = quiet;
        if (quiet) if (const char* saves = getenv("CCR_TEST_SAVE_DIR")) app.saveDir = saves; // isolate comparison fixtures from cache-local player progress
        if (const char* v = getenv("CCR_MINUTES")) app.settings.battleTime = std::max(1, std::min(3, atoi(v)));   // online matches take their rules from the settings
        if (const char* v = getenv("CCR_PUZZLE_BOARDS")) app.settings.puzzleBoards = v;   // headless runs: "gba" picks the GBA main 100 (settings puzzle_boards)
        if (const char* v = getenv("CCR_BATTLE_BOARDS")) app.settings.battleBoards = v;   // headless runs: "gba" picks the GBA battle boards (settings battle_boards)
        if (const char* v = getenv("CCR_CHALLENGE_BOARDS")) app.settings.challengeBoards = v;   // headless runs: "gba" picks the GBA Challenge set (settings challenge_boards)
        if (const char* cs = getenv("CCR_CHARACTER_STYLE")) { app.settings.characterStyle = atoi(cs); app.settings.unlockAll = true; }   // headless comparison: force the Chao (1) or Pian (2) costume
        if (const char* ds = getenv("CCR_DLC_SKIN")) app.settings.dlcSkin = ds;                                                         // headless comparison: force a DLC skin (.VMS stem) or GBA_CUSTOM
        if (!quiet) {
            const Settings st = loadOrCreateSettings(app.saveDir); app.settings = st;
            if (st.fullscreen) ccrSetEnv("CCR_FULLSCREEN", "1", 0);
            if (!st.vsync) ccrSetEnv("CCR_VSYNC", "0", 0);
            ccrSetEnv("CCR_FILTER", st.filter.c_str(), 0);
            if (st.width > 0 && st.height > 0) { char sz[40]; snprintf(sz, sizeof sz, "%dx%d", st.width, st.height); ccrSetEnv("CCR_SIZE", sz, 0); }
            app.padMap = loadOrCreatePadMap(app.saveDir);
            app.log.open(app.saveDir, st.logLevel, st.logMaxKb, st.logKeepFiles);
            gImportDir = app.saveDir + "/imports"; std::error_code iec; std::filesystem::create_directories(gImportDir, iec);
            app.log.write(1, ("session start; data folder " + app.saveDir + "; assets " + root).c_str());
        }
    }
    if (!app.init()) return 2; gApp = &app; gTitleReady = [](const std::string& t) { return gApp->dcTitleGlyphsAvailable(t); }; app.syncChallengeSet();
    { net::Online::Setup s; s.saveFile = app.testRun && !getenv("CCR_TEST_SAVE_DIR") ? "" : app.saveDir + "/online.txt"; s.loopback = app.testRun || app.headless; if (const char* p = getenv("CCR_NET_PORT")) s.ports = {(uint16_t)atoi(p)};
      if (getenv("CCR_NET_ADDRESS")) s.loopback = false; if (const char* t = getenv("CCR_NET_TROUBLE")) sscanf(t, "%d,%d,%d", &s.trouble.delay, &s.trouble.jitter, &s.trouble.loss); s.router = !getenv("CCR_NET_NO_ROUTER");
#ifdef __ANDROID__
      char v[PROP_VALUE_MAX] = {}; if (__system_property_get("debug.ccr.norouter", v) > 0 && v[0] == '1') s.router = false;   // tests on a phone: `adb shell setprop debug.ccr.norouter 1`
#endif
      app.online.setup(s); }   // test runs stay on this computer, except one told to join another by CCR_NET_ADDRESS
    if (!app.headless || getenv("CCR_WARM")) {   // read before the first frame instead of when a screen first needs them
        if (app.useModels3d()) app.models3d.gpu.usable(app.ren);
        app.rouletteLabels.load(app.root);
        if (!app.dcLook) {
            if (app.loadBattlePreview()) app.drawBattlePreview(0, false, {0, 0, 1, 1});   // the board that battle set-up shows first
            app.rouletteDraw.prepare(app.models3d, app.ren, app.root + "/ret_all/loc_en/img_99");
            // The first board a GPU draws takes about 20 ms on a phone (texture uploads, shader variants): draw one now into the select screens' preview texture, which they redraw.
            Stages boards;
            if (app.models3d.gpu.usable(app.ren) && loadStageSet(app.root, 0, boards) && !boards.list.empty()) {
                if (!app.ssPrev) { app.ssPrev = SDL_CreateTexture(app.ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, 832, 640); SDL_SetTextureBlendMode(app.ssPrev, SDL_BLENDMODE_BLEND); }
                SDL_SetRenderTarget(app.ren, app.ssPrev); app.board(boards.list[0].st, 2, 2, {32, 32}); SDL_RenderSetViewport(app.ren, nullptr); SDL_SetRenderTarget(app.ren, nullptr);
            }
        }
    }
    OpenControllers openControllers; openControllers.openExisting(); app.pads = &openControllers;
    std::string start = argc > 1 + shift ? argv[1 + shift] : "STARTUP"; int stageNo = argc > 2 + shift ? atoi(argv[2 + shift]) : 0; uint32_t seed = argc > 3 + shift ? (uint32_t)atoi(argv[3 + shift]) : 1;
    int lv[4] = {-1, 3, 3, 3}; if (argc > 4 + shift) { int k = 1; for (const char* p = argv[4 + shift]; *p && k < 4; ) { lv[k++] = atoi(p); while (*p && *p != ',') p++; if (*p == ',') p++; } }
    std::unique_ptr<Screen> mode;
    FrameTrace trace;
    const bool randomBattles = !app.headless && argc <= 3 + shift;
    if (randomBattles) app.battleRandom.title();
    const auto battleSeed = [&] { return app.battleRandom.live ? app.battleRandom.mobile.u32() : seed; };
    auto enter = [&](const std::string& wanted) -> bool {
        const std::string name = wanted == "DC_BATTLE_STAGES" && !DcBattleSetupMode::available(app) ? "MENU" : wanted;
        trace.screen = name;
        if (randomBattles && (name == "STARTUP" || name == "TITLE" || name == "DC_TITLE")) app.battleRandom.title();
        app.log.write(2, ("screen " + name).c_str());
        if (name == "DC_DEMO") {
            auto demo = std::make_unique<DcAttractMode>();
            if (!demo->loadDemo(app)) { puts("cannot load Dreamcast demo recording"); return false; }
            mode = std::move(demo);
        }
        else if (name == "DC_TITLE" && (app.dcLook || !app.titleOk) && DcStartupMode::available(app)) { app.playSong(0); auto title = std::make_unique<DcStartupMode>(); title->phase = 2; mode = std::move(title); }
        else if (name == "DC_VMU_SELECT" && DcVmuSelectMode::available(app)) mode = std::make_unique<DcVmuSelectMode>();
        else if (name == "STARTUP" && (app.dcLook || !app.titleOk) && DcStartupMode::available(app)) mode = std::make_unique<DcStartupMode>();
        else if (name == "STARTUP" && app.titleOk && StartupMode::available(app)) mode = std::make_unique<StartupMode>();
        else if ((name == "STARTUP" || name == "TITLE" || name == "title" || name == "DC_TITLE") && app.titleOk) mode = std::make_unique<TitleMode>();
        else if (name == "PUZZLE" || name == "puzzle") { auto m = std::make_unique<PuzzleMode>(); int sn = app.nextStage >= 0 ? app.nextStage : stageNo; app.nextStage = -1; if (!m->load(app.root, sn)) { printf("cannot load puzzle stages\n"); return false; } mode = std::move(m); }
        else if (name == "CHALLENGE_SELECT" && ChallengeSelectMode::available(app)) {
            auto m = std::make_unique<ChallengeSelectMode>();
            if (!m->load(app, app.nextStage >= 0 ? app.nextStage : 0)) { puts("cannot load challenge stages"); return false; }
            app.nextStage = -1;
            mode = std::move(m);
        }
        else if (name == "CHALLENGE_SELECT" && HdChallengeSelectMode::ok(app)) {
            auto m = std::make_unique<HdChallengeSelectMode>();
            if (!m->load(app)) { puts("cannot load challenge stages"); return false; }
            app.nextStage = -1;
            mode = std::move(m);
        }
        else if (name == "CHALLENGE" || name == "challenge" || name == "CHALLENGE_FROM_SELECT" || name == "CHALLENGE_SELECT") {
            auto m = std::make_unique<ChallengeMode>();
            if (!m->load(app.root, app.nextStage >= 0 ? app.nextStage : stageNo)) { puts("cannot load challenge stages"); return false; }
            m->fromStageSelect = name == "CHALLENGE_FROM_SELECT";
            if (m->fromStageSelect && m->ipad(app)) m->ipadHold = (500000 + 16383) / 16384;   // state 0x39: 31 ticks at the port's 16384 us fade step
            app.nextStage = -1;
            mode = std::move(m);
        }
        else if (name == "BASICS") { auto m = std::make_unique<PuzzleMode>(); app.nextStage = -1; app.stageSet = 0; m->basics = true; if (!m->load(app.root, 0)) { printf("cannot load the Tutorial's boards\n"); return false; } m->tut.enabled = true; m->tut.reset(0); if (const char* lesson = getenv("CCR_LESSON")) { m->cur = atoi(lesson); m->reset(); m->tut.enabled = true; m->tut.reset(m->cur); } mode = std::move(m); }   // The Basics: Main Menu item 0 starts Puzzle stage 0 with the tutorial flag (MenuScreen 0xf410 writes AppData +0x378)
        else if (name == "STAGES") { auto m = std::make_unique<StageSelectMode>(); if (!m->load(app.root, app.nextStage >= 0 ? app.nextStage : stageNo)) { printf("cannot load puzzle stages\n"); return false; } mode = std::move(m); }
        else if (name == "GBA_CHAR_EDIT" || name == "MENU_CHAR_EDIT") { auto m = std::make_unique<GbaCharEditMode>(); if (name == "MENU_CHAR_EDIT") m->home = "MENU"; mode = std::move(m); }
        else if (name == "BATTLE" && !app.dcLook && BattleSetupMode::available(app)) mode = std::make_unique<BattleSetupMode>();
        else if ((name == "BATTLE" || name == "TEAM_BATTLE" || name == "DC_BATTLE_STAGES") && DcBattleSetupMode::available(app)) {
            auto m = std::make_unique<DcBattleSetupMode>(); m->team = name == "TEAM_BATTLE"; if (!m->load(app)) { puts("cannot load battle stages"); return false; }
            if (name == "DC_BATTLE_STAGES") m->resume(app.battleReturn);
            mode = std::move(m);
        }
        else if ((name == "DC_NET_LOBBY" || name == "NET_ROOM" || name == "NET_HOST" || name == "NET_JOIN") && (DcNetMode::available(app) || MobileNetMode::available(app))) {
            if (app.online.client() && app.online.client()->where == net::Client::InMatch) app.online.client()->backToRoom();
            if (DcNetMode::available(app)) mode = std::make_unique<DcNetMode>(app); else mode = std::make_unique<MobileNetMode>(app, name == "NET_HOST");
        }
        else if (name == "NET_MATCH") { auto battle = std::make_unique<BattleMode>(); if (!battle->loadOnline(app, app.online)) { app.online.leave(); return false; } mode = std::move(battle); }
        else if (name == "DC_BATTLE_MATCH") {
            const auto& setup = static_cast<const DcBattleSetupMode&>(*mode);
            auto battle = std::make_unique<BattleMode>();
            for (int i = 0; i < 4; ++i) battle->lv[i] = setup.level(i);
            battle->game.dreamcastRng = true;   // before load: start() seeds the generator's stream
            const uint32_t pick = app.battleRandom.live ? (uint32_t)(app.battleRandom.dreamcast.next() * 24.0f) : seed;   // stage "?": the original's own draw is not traced
            if (!battle->load(app.root, setup.chosenStage(pick), battleSeed(), nullptr, setup.team ? 1 : -1)) { puts("cannot load battle stages"); return false; }
            battle->winPoint = setup.points - 1;
            app.battleReturn.set = true; app.battleReturn.team = setup.team; app.battleReturn.stage = battle->cur; app.battleReturn.points = setup.points;   // "?" comes back as the stage that was drawn, later rounds do not change it
            for (int i = 0; i < 4; ++i) { app.battleReturn.human[i] = setup.human[i]; app.battleReturn.type[i] = setup.type[i]; }
            for (int i = 0; i < SDL_NumJoysticks(); ++i) if (SDL_IsGameController(i)) { SDL_Event event{}; event.type = SDL_CONTROLLERDEVICEADDED; event.cdevice.which = i; battle->event(app, event); }
            mode = std::move(battle);
        }
        else if (name == "BATTLE" || name == "battle" || name == "BATTLE_MATCH" || name == "TEAM_BATTLE") {
            auto battle = std::make_unique<BattleMode>();
            if (name == "BATTLE_MATCH") {
                auto& setup = static_cast<BattleSetupMode&>(*mode);
                {
                    const auto& p = setup.players.controls;
                    const int cpu[] = {0, p.d3c, p.d40, p.d44};
                    for (int i = 0; i < 4; ++i) battle->lv[i] = cpu[i] ? setup.players.levels[i] : -1;
                    battle->splitScreen = setup.settings.rules.split;
                    const uint32_t matchSeed = battleSeed();
                    if (!battle->load(app.root, app.battleRandom.live && setup.settings.stage == 24 ? (int)(matchSeed % 24u) : setup.settings.stage, matchSeed, &setup.settings.rules, setup.frame.team)) return false;
                }
                if (app.headless && getenv("CCR_BATTLE_SETUP_TRACE")) {
                    printf("battle %d %d %d %d %a %a %d %d %d %d\n", battle->cur, battle->game.teamMode,
                           battle->winPoint, battle->game.roundFrames, battle->game.baseScale,
                           battle->game.generatorParams.pSpecial2, battle->lv[0], battle->lv[1], battle->lv[2], battle->lv[3]);
                }
            } else {
                memcpy(battle->lv, lv, sizeof lv);
                if (!battle->load(app.root, stageNo, battleSeed(), nullptr, name == "TEAM_BATTLE" ? 1 : -1)) { puts("cannot load battle stages"); return false; }
            }
            for (int i = 0; i < SDL_NumJoysticks(); ++i) if (SDL_IsGameController(i)) {
                SDL_Event event{};
                event.type = SDL_CONTROLLERDEVICEADDED;
                event.cdevice.which = i;
                battle->event(app, event);
            }
            mode = std::move(battle);
        }
        else if ((name == "GBA_HELP" || name == "GBA_HELP_BACK") && GbaHelpMode::available(app)) {
            auto m = std::make_unique<GbaHelpMode>(); if (name == "GBA_HELP_BACK") { m->section = GbaHelpMode::Downloads2; m->x = app.helpPointer.x; m->y = app.helpPointer.y; }
            if (const char* at = getenv("CCR_HELP_PAGE")) sscanf(at, "%d:%d", &m->section, &m->sub);   // headless captures: section:page
            mode = std::move(m);
        }
        else if (name == "HELP_DOWNLOAD") { auto m = std::make_unique<GbaCharEditMode>(); m->home = "GBA_HELP_BACK"; m->fromHelp = true; m->original = app.helpDownload; m->pickOriginal(app); mode = std::move(m); }
        else if ((name == "HELP" || name == "HELP_LIST") && (DcHelpMode::available(app) || HelpMode::ok(app))) {
            const bool back = name == "HELP_LIST";   // from the GBA's home page: its row stays marked
            if (!GbaHelpMode::available(app)) app.countHelpVisit();   // without its pictures, opening Help counts as a visit to the home page
            if (DcHelpMode::available(app) && (app.dcLook || !HelpMode::ok(app))) { auto m = std::make_unique<DcHelpMode>(); if (back) m->sel = std::max(0, DcHelpMode::homeRow(app)); mode = std::move(m); }
            else { auto m = std::make_unique<HelpMode>(); if (back) { m->sel = HelpMode::rows(app) - 1; m->stair.lit = true; } mode = std::move(m); }
        }
        else if (name == "CREDITS" && CreditsMode::ok(app)) mode = std::make_unique<CreditsMode>(app);
        else if (name == "DC_EDIT" && app.dcEditor.tex) mode = std::make_unique<DcEditMode>();
        else if ((name == "DC_STAFFROLL" || name == "DC_STAFFROLL_CHAO" || name == "DC_STAFFROLL_PLAIN") && app.dcStaffRoll.tex)
            mode = std::make_unique<DcStaffRollMode>(app, name == "DC_STAFFROLL_CHAO", name != "DC_STAFFROLL_PLAIN");
        else if (name.size() == 8 && name.compare(0, 7, "UNLOCK_") == 0 && name[7] >= '0' && name[7] <= '4' && MobileUnlockMode::layout(app)) mode = std::make_unique<MobileUnlockMode>(name[7] - '0');
        else if (name == "MODELS" || name == "models") { auto m = std::make_unique<ModelViewerMode>(); if (!m->load(app)) { printf("cannot load dreamcast/models.bin (run tools/export_dc_models.py)\n"); return false; } mode = std::move(m); }
        else if (name == "OPTIONS" && app.dcLook && DcOptionsMode::available(app)) mode = std::make_unique<DcOptionsMode>();
        else if (name == "OPTIONS" && app.retReady()) mode = std::make_unique<RetOptionsMode>();
        else if (name == "OPTIONS" && OptionsMode::ok(app)) mode = std::make_unique<OptionsMode>();
        else if (name == "OPTIONS" && DcOptionsMode::available(app)) mode = std::make_unique<DcOptionsMode>();
        else if (DcModeSelect::available(app)) {   // requires the Dreamcast presentation
            auto m = std::make_unique<DcModeSelect>();
            if (name == "MENU_CHALLENGE") m->selected = 3;
            mode = std::move(m);
        }
        else if (app.retReady()) mode = std::make_unique<RetMenuMode>();
        else if (HdMenuMode::ok(app) && !(app.phoneLayout() && app.menuOk)) mode = std::make_unique<HdMenuMode>();
        else mode = std::make_unique<MenuMode>();
        return true;
    };
    // The network runs whatever screen is open; a match that starts opens the battle. Headless checks: CCR_ONLINE = "host,<people here>,<players to wait for>[,team]" "join,<people here>", "find,<people here>" (the first game of the list of nearby games) or "back,1" (the seat in the last match) on this computer.
    const char* onlineTest = getenv("CCR_ONLINE"); double onlineNext = 0; bool onlineAsked = false; unsigned onlineTraced = 0;
    auto pumpOnline = [&] {
        if (onlineTest && app.testRun) {
            const double now = net::clockMs(); if (onlineNext == 0) { onlineNext = now; app.readyOnline(); const char* c = strchr(onlineTest, ','); app.online.saved.people = c ? atoi(c + 1) : 1; app.online.saved.name = getenv("CCR_NET_NAME") ? getenv("CCR_NET_NAME") : onlineTest[0] == 'h' ? "Anna" : "Ben"; }
            onlineNext += 1000.0 / 60; if (now > onlineNext + 500) onlineNext = now; while (net::clockMs() < onlineNext) SDL_Delay(1);
            net::Online& o = app.online; int people = 1, wait = 1; sscanf(onlineTest, "%*[a-z],%d,%d", &people, &wait);
            if (onlineTest[0] == 'h') { if (!o.client() && !onlineAsked) { onlineAsked = true; o.host("ChuChu Room", getenv("CCR_NET_PASSWORD") ? getenv("CCR_NET_PASSWORD") : "", app.onlineRules(strstr(onlineTest, "team") != nullptr, stageNo, getenv("CCR_WINPOINT") ? atoi(getenv("CCR_WINPOINT")) + 1 : 3)); }
                else if (o.isHost() && wait && o.stage() == net::Online::Room && !o.client()->busy() && !o.client()->room.match) { int n = 0; for (auto& s : o.client()->room.seats) n += s.kind == net::SeatInfo::Person; bool all = true; for (auto& m : o.client()->room.members) all &= !m.here || m.ready || &m == &o.client()->room.members[o.client()->room.me]; if (n >= wait && all && !o.matchSeen) o.client()->start(); } }
            else if (onlineTest[0] == 'f' && !o.client() && !onlineAsked) { o.look(true); if (!o.finder.found.empty()) { SDL_Log("perf net found \"%s\", players %d", o.finder.found[0].name.c_str(), o.finder.found[0].players); onlineAsked = true; o.connect(o.finder.found[0].address); } }
            else if (onlineTest[0] == 'b' && !o.client() && !onlineAsked) { onlineAsked = true; SDL_Log("perf net seat kept %d", (int)o.canReturn()); if (o.canReturn()) o.comeBack(); }
            else if (onlineTest[0] == 'j' && !o.client() && !onlineAsked) { onlineAsked = true; o.connect(getenv("CCR_NET_ADDRESS") ? getenv("CCR_NET_ADDRESS") : "127.0.0.1:" + std::string(getenv("CCR_NET_PORT") ? getenv("CCR_NET_PORT") : "19784")); }
        }
        app.online.tick(); if (app.online.newMatch()) enter("NET_MATCH");
        if (trace.on) if (net::Client* c = app.online.client()) if (c->matchOn && ++onlineTraced % 120 == 0) SDL_Log("perf net tick %d sure %d round %d phase %d/%d event %d clock %d wins %d of %d rollbacks %d longest %d out of step %d", c->session.predicted.tick, c->session.confirmed.tick, c->session.confirmed.roundNo, c->session.confirmed.phase, c->session.confirmed.phaseTick, c->session.confirmed.game.musicEventKind(), c->session.confirmed.game.clock, *std::max_element(c->session.confirmed.wins, c->session.confirmed.wins + 4), c->session.confirmed.rules.wins + 1, c->session.rollbacks, c->session.longest, (int)c->outOfStep);
    };
    if (const char* bt = getenv("CCR_BUBBLE")) {   // development check: CCR_BUBBLE="x,y,w,flags,p6,alpha|text" prints the draw calls of Render::drawBubble (tools/bubble_diff.py compares them with the original)
        int x, y, w, fl, p6, al; int n = 0; if (sscanf(bt, "%d,%d,%d,%d,%d,%d|%n", &x, &y, &w, &fl, &p6, &al, &n) >= 6 && n > 0) { std::vector<std::string> lg; app.bubbleLog = &lg; app.drawBubble(x, y, w, bt + n, fl, p6, al); for (auto& s : lg) printf("%s\n", s.c_str()); } return 0; }
    if (const char* cst = getenv("CCR_CSTEST")) {   // "sel,mask,fade,state;t0,...,t24": HdChallengeSelectMode::render's draw calls (tools/challenge_select_diff.py)
        int sel = 0, state = 0x29; unsigned mask = 0; double fade = 0; std::vector<std::string> lg; HdChallengeSelectMode m;
        if (sscanf(cst, "%d,%u,%lf,%d", &sel, &mask, &fade, &state) == 4 && HdChallengeSelectMode::ok(app)) {
            m.progress.mask = mask; if (const char* t = strchr(cst, ';')) for (int i = 0; i < 25 && *t; i++) { m.progress.best[i] = (uint32_t)strtoul(t + 1, (char**)&t, 10); if (*t != ',') break; }
            m.sel = sel; m.timer = fade; m.phase = state; app.uiLog = &lg; m.render(app); app.uiLog = nullptr; for (auto& l : lg) printf("%s%c", l.c_str(), 10);
        } else puts("CSTEST unavailable");
        return 0;
    }
    if (const char* sst = getenv("CCR_SSTEST")) { int pg, sl; unsigned b0; if (sscanf(sst, "%d,%d,%u", &pg, &sl, &b0) == 3) { std::vector<std::string> lg; app.uiLog = &lg; app.loadProgress(); for (int i = 0; i < 4; i++) app.clr[i] = 0; app.clr[0] = b0; StageSelectMode ss; ss.selPage = pg; ss.sel = sl; ss.phase = 0x21; ss.timer = 0; ss.origDraw(app); for (auto& l : lg) printf("%s%c", l.c_str(), 10); } return 0; }
    if (const char* ht = getenv("CCR_HELPTEST")) { int tp, pg; if (sscanf(ht, "%d,%d", &tp, &pg) == 2) { std::vector<std::string> lg; app.uiLog = &lg; HelpMode hm; hm.phase = 0x15; hm.a20 = 0; if (tp < 0) hm.a34 = -1; else { hm.a34 = 1; hm.topic = tp; hm.page = pg; } hm.draw(app, 0); for (auto& l : lg) printf("%s%c", l.c_str(), 10); } return 0; }
    if (const char* jt = getenv("CCR_JUDGET")) { int s[2], r[2], wn[2], rw, df, wp, rc; if (sscanf(jt, "%d,%d;%d,%d;%d,%d;%d,%d,%d,%d", s, s + 1, r, r + 1, wn, wn + 1, &rw, &df, &wp, &rc) == 10) { std::vector<std::string> lg; app.imgLog = &lg; app.judgeWinTeam(s, r, wn, rw, df, wp, rc); for (auto& l : lg) printf("%s%c", l.c_str(), 10); } return 0; }
    if (const char* jw = getenv("CCR_JUDGE")) { int s[4], r[4], wn[4], rw, df, wp, rc; if (sscanf(jw, "%d,%d,%d,%d;%d,%d,%d,%d;%d,%d,%d,%d;%d,%d,%d,%d", s, s + 1, s + 2, s + 3, r, r + 1, r + 2, r + 3, wn, wn + 1, wn + 2, wn + 3, &rw, &df, &wp, &rc) == 16) { std::vector<std::string> lg; app.imgLog = &lg; app.judgeWin(s, r, wn, rw, df, wp, rc); for (auto& l : lg) printf("%s%c", l.c_str(), 10); } return 0; }
    if (const char* bn = getenv("CCR_BANNER")) { int kind, m, t; if (sscanf(bn, "%d,%d,%d", &kind, &m, &t) == 3) { std::vector<std::string> lg; app.imgLog = &lg; if (kind == 1) app.roundPanel(m, t); else app.battleCount(m, t); for (auto& l : lg) printf("%s%c", l.c_str(), 10); } return 0; }
    if (const char* sc = getenv("CCR_SCROLL")) { int off0, ly, y; if (sscanf(sc, "%d,%d,%d", &off0, &ly, &y) == 3) { SettingsListScroll s; s.offset = (float)off0; s.press(ly); s.move(ly); s.move(y); int d = (int)s.offset; s.release(); printf("%d %d %d\n", d, (int)s.offset, s.selected); } return 0; }
    if (const char* ht = getenv("CCR_HIT")) { int x, y; if (sscanf(ht, "%d,%d", &x, &y) == 2) printf("%d\n", SettingsPaneItems::hit(x, y)); return 0; }
    if (getenv("CCR_FILL")) { printf("%d %d %d %d %d %d %d %d\n", SettingsListFill::x, SettingsListFill::y, SettingsListFill::w, SettingsListFill::h, SettingsListFill::r, SettingsListFill::g, SettingsListFill::bl, SettingsListFill::a); return 0; }
    if (getenv("CCR_PANELS")) { SettingsListPanels::Draw d[4]; SettingsListPanels::draws(d); for (int i = 0; i < 4; i++) printf("%d %d %d %d %d %d %d %d\n", d[i].sx, d[i].sy, d[i].sw, d[i].sh, d[i].x, d[i].y, d[i].w, d[i].h); return 0; }
    if (getenv("CCR_LEVELROWS")) { std::vector<SettingsLevelList::Row> rw; SettingsLevelList::rows(0.0f, rw); for (auto& r : rw) printf("PS %s %.1f %.1f %.3f\n", r.text.c_str(), r.x, r.y, r.scale); return 0; }
    if (getenv("CCR_SETTINGSRECTS")) { SettingsPaneItems::PaneRect r[10]; SettingsPaneItems::layout(r); for (int i = 0; i < 10; i++) printf("%d %d %d %d %d\n", i, r[i].x, r[i].y, r[i].w, r[i].h); return 0; }
    if (const char* spec = getenv("CCR_PAD_RULES")) {
        int points, speed, time, high, split;
        if (sscanf(spec, "%d,%d,%d,%d,%d", &points, &speed, &time, &high, &split) != 5 ||
            speed < 0 || speed >= 5) return 1;
        const SettingsPaneItems::PadRules rules{points, speed, time, high != 0, split != 0};
        if (const char* shot = getenv("CCR_SHOT")) {
            int stage = 0, team = 0;
            if (const char* selection = getenv("CCR_PAD_PREVIEW")) {
                if (sscanf(selection, "%d,%d", &stage, &team) != 2 || stage < 0 || stage >= 25 ||
                    (team != 0 && team != 1)) return 1;
            }
            SDL_RenderSetLogicalSize(app.ren, GW, GH);
            PlayersFrame frame;
            frame.state = 0x25;
            frame.pane = 1;
            frame.team = team;
            frame.draw(app, [&](int) {
                SettingsPaneItems::drawPadStageGrid(app, stage, nullptr);
                SettingsPaneItems::drawPadRules(app, rules, [&](const SDL_Rect& rect) {
                    app.drawBattlePreview(stage, team != 0, rect);
                }, nullptr);
            });
            return saveFrame(app.ren, shot);
        }
        std::vector<std::string> trace;
        SettingsPaneItems::drawPadRules(app, rules, [&](const SDL_Rect& r) {
            char line[100];
            snprintf(line, sizeof line, "preview %d %d %d %d", r.x, r.y, r.w, r.h);
            trace.push_back(line);
        }, &trace);
        for (const auto& call : trace) puts(call.c_str());
        return 0;
    }
    if (const char* path = getenv("CCR_PAD_PREVIEW_DUMP")) {
        std::ofstream output(path, std::ios::binary);
        for (bool team : {false, true}) {
            for (int stage = 0; stage < 25; ++stage) {
                const auto pixels = app.battlePreviewPixels(stage, team);
                if (pixels.empty() || !output.write(reinterpret_cast<const char*>(pixels.data()),
                                                    pixels.size() * sizeof(uint16_t))) return 1;
            }
        }
        output.close();
        return output.fail() ? 1 : 0;
    }
    if (getenv("CCR_CHALLENGE_HUD_TRACE")) {   // tools/challenge_hud_diff.py: one request per line, the draw calls of the iPad Challenge screens
        char kind[8];
        while (scanf("%7s", kind) == 1) {
            std::vector<std::string> trace; app.imgLog = &trace; int v[5] = {};
            if (!strcmp(kind, "S") && scanf("%d", &v[0]) == 1) app.hdStartChallenge(v[0]);
            else if (!strcmp(kind, "H") && scanf("%d %d %d %d", &v[0], &v[1], &v[2], &v[3]) == 4) app.hdChallengeHud(v[0], v[1], v[2], v[3]);
            else if (!strcmp(kind, "C") && scanf("%d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4]) == 5) app.hdChallengeClear(v[0], v[1], v[2], v[3], v[4]);
            else if (!strcmp(kind, "F") && scanf("%d %d %d", &v[0], &v[1], &v[2]) == 3) app.hdChallengeFailed(v[0], v[1], v[2]);
            else if (!strcmp(kind, "K") && scanf("%d %d %d", &v[0], &v[1], &v[2]) == 3) app.hdChallengeClock(v[0], v[1], v[2]);
            else return 1;
            app.imgLog = nullptr;
            for (const auto& call : trace) puts(call.c_str());
            puts("end");
        }
        return 0;
    }
    if (getenv("CCR_BATTLE_HUD_TRACE")) {
        int team, showScores, tick, paused, ranks[4], wins[4], rockets[4][2];
        Scoreboard score;
        while (scanf("%d %d %d %d %d %d %d %d %d %d %d %d %d", &team, &showScores, &tick,
                     &score.player[0], &score.player[1], &score.player[2], &score.player[3],
                     &score.team[0], &score.team[1], &ranks[0], &ranks[1], &ranks[2], &ranks[3]) == 13) {
            if (scanf("%d %d %d %d %d", &paused, &wins[0], &wins[1], &wins[2], &wins[3]) != 5) return 1;
            for (auto& rocket : rockets)
                if (scanf("%d %d", &rocket[0], &rocket[1]) != 2) return 1;
            std::vector<std::string> trace;
            app.imgLog = &trace;
            app.drawBattleHud(team != 0, showScores != 0, score);
            app.drawBattleRankOverlay(team != 0, paused != 0, tick, score, ranks, wins, rockets);
            app.imgLog = nullptr;
            for (const auto& call : trace) puts(call.c_str());
            puts("end");
        }
        return 0;
    }
    if (getenv("CCR_PAD_MATCH_RULES")) {
        int points, speed, time, high;
        while (scanf("%d %d %d %d", &points, &speed, &time, &high) == 4) {
            if (points < 0 || points > 4 || speed < 0 || speed > 4 || time < 0 || time > 2 ||
                high < 0 || high > 1) return 1;
            const SettingsPaneItems::PadRules rules{points, speed, time, high != 0, false};
            BattleMode battle;
            if (!battle.load(app.root, 0, 1, &rules)) return 1;
            for (int round = 0; round < 2; ++round) {
                printf("%d %d %a %a %a\n", battle.winPoint, battle.game.roundFrames,
                       battle.game.sim.catSpeed, battle.game.sim.mouseSpeed, battle.game.gen->params().pSpecial2);
                if (round == 0) battle.restart();
            }
        }
        return 0;
    }
    if (getenv("CCR_PAD_SETTINGS_INPUT")) {
        SettingsPaneItems::LocalPadInput input;
        int x, y, phase, high, split, locked;
        while (scanf("%d %d %d %d %d %d %d %d %d %d", &x, &y, &phase, &input.stage,
                     &input.rules.pointIndex, &input.rules.speedIndex, &input.rules.timeIndex,
                     &high, &split, &locked) == 10) {
            input.rules.highMice = high != 0;
            input.rules.split = split != 0;
            input.launching = locked != 0;
            const auto result = input.touch(x, y, phase);
            printf("%d %d %d %d %d %d %d %d %d\n", static_cast<int>(result.action), result.sound,
                   input.stage, input.rules.pointIndex, input.rules.speedIndex, input.rules.timeIndex,
                   input.rules.highMice, input.rules.split, input.launching);
        }
        return 0;
    }
    if (const char* spec = getenv("CCR_PAD_SETTINGS_GRID")) {
        const int selected = atoi(spec);
        if (const char* shot = getenv("CCR_SHOT")) {
            SDL_RenderSetLogicalSize(app.ren, GW, GH);
            PlayersFrame frame;
            frame.state = 0x25;
            frame.pane = 1;
            frame.draw(app, [&](int) { SettingsPaneItems::drawPadStageGrid(app, selected, nullptr); });
            return saveFrame(app.ren, shot);
        }
        std::vector<std::string> trace;
        SettingsPaneItems::drawPadStageGrid(app, selected, &trace);
        for (const auto& call : trace) puts(call.c_str());
        return 0;
    }
    if (getenv("CCR_PAD_SETTINGS")) {
        for (bool network : {false, true}) {
            SettingsPaneItems::PaneRect rects[37];
            const int count = SettingsPaneItems::layoutPad(rects, network);
            printf("count %d\n", count);
            for (int i = 0; i < count; ++i) {
                const auto& r = rects[i];
                printf("%d %d %d %d\n", r.x, r.y, r.w, r.h);
            }
            int tests;
            if (scanf("%d", &tests) != 1 || tests < 0) return 1;
            for (int i = 0; i < tests; ++i) {
                int x, y;
                if (scanf("%d %d", &x, &y) != 2) return 1;
                printf("hit %d\n", SettingsPaneItems::hit(rects, count, x, y));
            }
        }
        return 0;
    }
    if (getenv("CCR_PSTEST24")) { for (float dt : {1.0f, 1.0f / 60.0f}) for (float f0 : {0.0f, 0.5f, 1.5f}) { std::string ops; float fade = f0; int req = playersFlowStep(0x24, 0, 0, 0, 0, 0, dt, fade, ops);
        printf("0x24 dt%.4f fade%.1f -> req=%d ops=[%s] fade=%.4f%c", dt, f0, req, ops.c_str(), fade, 10); }
        for (int a44 : {0, 1, 2}) printf("0x25 a44=%d -> req=%d ops=[%s]%c", a44, 0, playersRouteOps(a44).c_str(), 10); return 0; }
    if (getenv("CCR_PSTEST")) { int idx = 0; for (int st : {0x26, 0x27}) for (int tim : {3, 5}) for (int a3c : {0, 1}) for (int a40 : {0, 1, 2}) for (int net : {0, 1}) for (int split : {0, 1}) for (int k = 0; k < 2; k++) {
        float dt = k == 0 ? 1.0f : 1.0f / 60.0f, f0 = k == 0 ? (st == 0x26 ? 499999.5f : 0.0f) : 0.5f; std::string ops; float fade = f0; int req = playersFlowStep(st, tim, a3c, a40, net, split, dt, fade, ops);
        printf("%#x t%d a3c%d a40=%d net%d split%d dt%.4f fade%.1f -> req=%d ops=[%s] fade=%.4f%c", st, tim, a3c, a40, net, split, dt, f0, req, ops.c_str(), fade, 10); idx++; } return 0; }
    if (const char* pin = getenv("CCR_PLAYIN")) { PlayersInputLogic pil; for (int i = 0; i < 14; i++) { pil.sfx.clear(); pil.press(i); printf("%d d3c=%d d40=%d d44=%d d58=%d a40=%d a3c=%d a38=%d d20=%d\n", i, pil.d3c, pil.d40, pil.d44, pil.d58, pil.a40, pil.a3c, pil.a38, pil.d20); } return 0; }
    if (getenv("CCR_PAD_PLAYERS_INPUT")) {
        LocalPlayersPaneInput input;
        int x, y, phase;
        while (scanf("%d %d %d", &x, &y, &phase) == 3) {
            input.touch(x, y, phase);
            const auto& p = input.controls;
            printf("%d %d %d %d %d %d %d %d %d %d", p.d3c, p.d40, p.d44, p.d58, p.a40,
                   input.levels[1], input.levels[2], input.levels[3], p.openSettings, p.gameState38);
            for (int sound : p.sfx) printf(" %d", sound);
            puts("");
        }
        return 0;
    }
    if (getenv("CCR_PLAY_SETTINGS")) {
        for (int connections : {0, 1})
            for (int host : {0, 1})
                for (bool ready : {false, true})
                    for (bool d34 : {false, true}) {
                        PlayersInputLogic input;
                        input.d20 = connections;
                        input.g170 = host;
                        input.networkReady = ready;
                        input.d34 = d34;
                        input.press(14);
                        printf("%d %d", input.openSettings, input.settingsSyncRequested);
                        for (int sound : input.sfx) printf(" %d", sound);
                        puts("");
                    }
        return 0;
    }
    if (const char* ph = getenv("CCR_PLAYHELP")) { int a, bb, v, x, y; int h[6] = {0,0,0,0,0,0}; if (sscanf(ph, "m:%d,%d,%d", &a, &bb, &v) == 3) { uint8_t lit[8] = {0,0,0,0,0,0,0,0}; if (a != 0 || bb != 1 || true) {} PlayersInputHelpers::mutexPlayer(lit, a, bb, v); printf("%d %d\n", lit[a], lit[bb]); return 0; } if (sscanf(ph, "r:%d,%d,%d,%d,%d,%d,%d", &x, &y, h, h + 1, h + 2, h + 3, h + 4) == 7) { PlayersInputHelpers::Row rows[6]; for (int i = 0; i < 5; i++) rows[i].h = h[i]; rows[5].h = 0; PlayersInputHelpers::reposition(x, y, rows); printf("%d %d\n", x, y); for (int i = 0; i < 5; i++) printf("%d %d\n", rows[i].x, rows[i].y); return 0; } return 0; }
    if (const char* spec = getenv("CCR_PSRENDER")) {
        PlayersFrame frame;
        if (sscanf(spec, "%d,%d,%d,%d,%d,%d,%d,%d,%f,%f,%f", &frame.state, &frame.pane,
                   &frame.team, &frame.costume, &frame.loaded, &frame.textureCount, &frame.catFrame,
                   &frame.mouseFrame, &frame.fade, &frame.catX, &frame.mouseX) != 11) return 1;
        if (const char* shot = getenv("CCR_SHOT")) {
            SDL_RenderSetLogicalSize(app.ren, GW, GH);
            frame.draw(app, [](int) {});
            return saveFrame(app.ren, shot);
        }
        std::vector<std::string> trace;
        app.uiLog = &trace;
        frame.draw(app, [&](int pane) { trace.push_back("pane " + std::to_string(pane)); });
        for (const auto& call : trace) puts(call.c_str());
        return 0;
    }
    if (const char* spec = getenv("CCR_PAD_PLAYERS")) {
        int human[4], level[4], slider, pressed;
        if (sscanf(spec, "%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", &human[0], &human[1], &human[2],
                   &human[3], &level[0], &level[1], &level[2], &level[3], &slider, &pressed) != 10) return 1;
        if (const char* shot = getenv("CCR_SHOT")) {
            SDL_RenderSetLogicalSize(app.ren, GW, GH);
            PlayersFrame frame;
            frame.state = 0x25;
            frame.draw(app, [&](int) { PlayersPane::drawPad(app, human, level, slider, pressed, nullptr); });
            return saveFrame(app.ren, shot);
        }
        std::vector<std::string> trace;
        PlayersPane::drawPad(app, human, level, slider, pressed, &trace);
        for (const auto& call : trace) puts(call.c_str());
        return 0;
    }
    if (const char* pp = getenv("CCR_PLAYERSTEST")) { int h[4] = {0, 1, 0, 1}, l[4] = {0, 0, 0, 0}; if (sscanf(pp, "%d,%d,%d,%d;%d,%d,%d,%d", h, h + 1, h + 2, h + 3, l, l + 1, l + 2, l + 3) >= 4) { std::vector<std::string> lg; PlayersPane::draw(app, h, l, &lg); for (auto& s : lg) printf("%s%c", s.c_str(), 10); } return 0; }
    if (const char* st = getenv("CCR_SNDTEST")) { int m, s2, d; if (sscanf(st, "%d,%d,%d", &m, &s2, &d) == 3) { OptionsMode om; std::vector<std::string> lg; om.drawSounds(app, m, s2, d, &lg); for (auto& l : lg) printf("%s\n", l.c_str()); } return 0; }
    if (!enter(start)) return 2;
    const double dt = 1.0 / 60.0; double acc = 0;
    constexpr int kHeldClick = 100000; std::vector<std::array<int, 5>> clicks; if (const char* c = getenv("CCR_CLICKS")) { int t, x, y, n; const char* p = c; while (sscanf(p, "%d:%d,%d%n", &t, &x, &y, &n) == 3) { p += n; int x2 = x, y2 = y; if (const char way = *p; (way == '>' || way == '~') && sscanf(p + 1, "%d,%d%n", &x2, &y2, &n) == 2) { p += 1 + n; if (way == '~') x2 += kHeldClick; } clicks.push_back({t, x, y, x2, y2}); if (*p == ';') p++; else break; } }   // headless test input: tick:x,y[>x2,y2];... (window pixels; ">" releases elsewhere = a swipe; "~" moves there and keeps holding)
    auto playClicks = [&](long i) {
        for (auto& ck : clicks) if (ck[0] == i && ck[1] < 0) { SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN; mode->event(app, e); if (const char* nx = mode->next()) enter(nx); }   // x < 0: a Return key press
        for (auto& ck : clicks) if (ck[0] == i && ck[1] >= 0) for (int ty : {SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP}) { SDL_Event e{}; if (ck[3] >= kHeldClick && ty == SDL_MOUSEBUTTONUP) { e.type = SDL_MOUSEMOTION; e.motion.x = ck[3] - kHeldClick; e.motion.y = ck[4]; mode->event(app, e); continue; } e.type = ty; e.button.button = SDL_BUTTON_LEFT; e.button.x = ty == SDL_MOUSEBUTTONUP ? ck[3] : ck[1]; e.button.y = ty == SDL_MOUSEBUTTONUP ? ck[4] : ck[2]; mode->event(app, e); if (const char* nx = mode->next()) enter(nx); }
    };
    if (const char* shot = getenv("CCR_SHOT")) {
        int ticks = getenv("CCR_TICKS") ? atoi(getenv("CCR_TICKS")) : 600;
        if (const char* aim = getenv("CCR_AIM")) {
            SDL_Event e{};
            e.type = SDL_MOUSEMOTION;
            if (sscanf(aim, "%d,%d", &e.motion.x, &e.motion.y) == 2) mode->event(app, e);
        }
        auto sendKeys = [&](const char* var = "CCR_KEYS", Uint32 eventType = SDL_KEYDOWN) {   // CCR_KEYS at CCR_KEY_TICK; CCR_KEYS2 at CCR_KEY_TICK2; CCR_KEYS_UP can release keys at CCR_KEYUP_TICK
            const char* keys = getenv(var);
            if (!keys) return;
            for (const char* p = keys; *p; p++) {
                SDL_Event e{};
                e.type = eventType;
                switch (*p) {
                case 'D': e.key.keysym.sym = SDLK_DOWN; break;
                case 'T': e.key.keysym.sym = SDLK_TAB; break;
                case 'U': e.key.keysym.sym = SDLK_UP; break;
                case 'L': e.key.keysym.sym = SDLK_LEFT; break;
                case 'R': e.key.keysym.sym = SDLK_RIGHT; break;
                case 'E': e.key.keysym.sym = SDLK_RETURN; break;
                default: e.key.keysym.sym = *p; break;
                }
                mode->event(app, e);
                if (const char* nx = mode->next()) enter(nx);
            }
        };
        const char* keyTickOption = getenv("CCR_KEY_TICK");
        const int keyTick = keyTickOption ? atoi(keyTickOption) : -1;
        if (keyTick < 0) sendKeys();
        const int keyTick2 = getenv("CCR_KEY_TICK2") ? atoi(getenv("CCR_KEY_TICK2")) : -1;
        const int keyUpTick = getenv("CCR_KEYUP_TICK") ? atoi(getenv("CCR_KEYUP_TICK")) : -1;
        if (const char* clock = getenv("CCR_GLOBAL_TIME")) app.globalTime = (uint32_t)strtoul(clock, nullptr, 0);
        int lastSong = -2; for (int i = 0; i < ticks; i++) {
            app.warmImages();
            if (i == keyTick) sendKeys();
            if (i == keyTick2) sendKeys("CCR_KEYS2");
            if (i == keyUpTick) sendKeys("CCR_KEYS_UP", SDL_KEYUP);
            playClicks(i); pumpOnline(); mode->tick(app); ++app.globalTime; if (const char* nx = mode->next()) enter(nx); if (getenv("CCR_AUDIO_TEST")) { app.pumpMusic(mode->music()); if (app.curTrack != lastSong) { lastSong = app.curTrack; if (lastSong >= 0) printf("tick %d: song %d (DC track %d), loop %zu..%zu of %zu samples\n", i, lastSong, lastSong + 4, app.songs[lastSong].loopStart, app.songs[lastSong].loopEnd, app.songs[lastSong].pcm.size()); else printf("tick %d: music stopped\n", i); } } }
        app.models3d.beginFrame();
        mode->draw(app, 1.0f);
        const int result = saveFrame(app.ren, shot);
        if (getenv("CCR_UILOG")) { std::vector<std::string> calls; app.uiLog = &calls; mode->draw(app, 1.0f); app.uiLog = nullptr; for (const auto& call : calls) puts(call.c_str()); }   // the drawing calls of the last picture, for comparison with a recording of the original
        app.finishSongLoad(); app.stopWarming(); mode.reset(); app.releaseTextures(); SDL_Quit();
        return result;
    }
    if (const char* cap = getenv("CCR_3D_SCALE")) app.models3d.scaleCap = (float)atof(cap);   // pinned raster scale for benchmarks and captures
    if (getenv("CCR_BENCH")) {   // headless render benchmark: CCR_BENCH=<frames> CCR_HZ=<simulated display rate> CCR_SIZE=WxH; fixed 60 Hz ticks, interpolated draws at the output size
        int frames = atoi(getenv("CCR_BENCH")); double hz = getenv("CCR_HZ") ? atof(getenv("CCR_HZ")) : 60.0; double a2 = 0; long ticks = 0;
        Uint64 t0 = SDL_GetPerformanceCounter(); double drawMs = 0;
        std::minstd_rand walk(getenv("CCR_WALK") ? (unsigned)atoi(getenv("CCR_WALK")) + 1u : 1u); const bool walking = getenv("CCR_WALK") != nullptr; int walkNext = 40;   // CCR_WALK=<seed>: random keys and clicks, to see everything the screens can draw (tools/content_seen.py)
        auto walkOn = [&] {
            if (!walking || --walkNext > 0) return;
            walkNext = 3 + (int)(walk() % 50); if (walk() % 6 == 0) walkNext += 300; SDL_Event e{}; const unsigned pick = walk() % 20;
            static const SDL_Keycode keys[] = {SDLK_RETURN, SDLK_RETURN, SDLK_RETURN, SDLK_UP, SDLK_DOWN, SDLK_LEFT, SDLK_RIGHT, SDLK_ESCAPE, SDLK_SPACE, SDLK_TAB, SDLK_w, SDLK_a, SDLK_s, SDLK_d};
            if (pick < 14) { for (Uint32 type : {SDL_KEYDOWN, SDL_KEYUP}) { e = SDL_Event{}; e.type = type; e.key.keysym.sym = keys[pick]; mode->event(app, e); } }
            else { int w = 1024, h = 768; SDL_GetRendererOutputSize(app.ren, &w, &h); const int x = (int)(walk() % (unsigned)w), y = (int)(walk() % (unsigned)h); for (Uint32 type : {SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP}) { e = SDL_Event{}; e.type = type; e.button.button = SDL_BUTTON_LEFT; e.button.x = x; e.button.y = y; mode->event(app, e); } }
        };
        const double walkEnd = getenv("CCR_WALK_SECONDS") ? atof(getenv("CCR_WALK_SECONDS")) : 1e9;
        for (int f = 0; f < frames && (double)(SDL_GetPerformanceCounter() - t0) / (double)SDL_GetPerformanceFrequency() < walkEnd; f++) {
            app.warmImages(); a2 += 1.0 / hz; while (a2 >= dt) { if (!clicks.empty()) playClicks(ticks); walkOn(); pumpOnline(); mode->tick(app); ++app.globalTime; if (const char* nx = clicks.empty() && !walking ? nullptr : mode->next()) if (!enter(nx)) return 2; a2 -= dt; ticks++; }
            Uint64 d0 = SDL_GetPerformanceCounter(); app.models3d.beginFrame(); mode->draw(app, (float)(a2 / dt)); SDL_RenderPresent(app.ren); if (getenv("CCR_GPU") && !getenv("CCR_NOSYNC")) { Uint32 px; SDL_Rect r1{0, 0, 1, 1}; SDL_RenderReadPixels(app.ren, &r1, SDL_PIXELFORMAT_ARGB8888, &px, 4); } drawMs += 1000.0 * (SDL_GetPerformanceCounter() - d0) / SDL_GetPerformanceFrequency();
        }
        double sec = (double)(SDL_GetPerformanceCounter() - t0) / SDL_GetPerformanceFrequency(); int ow = 0, oh = 0; SDL_GetRendererOutputSize(app.ren, &ow, &oh);
        printf("output %dx%d simulated %.0f Hz: %d frames, %ld sim ticks (%.3f s simulated, %.1f ticks/s), draw %.2f ms/frame (%s renderer)\n", ow, oh, hz, frames, ticks, frames / hz, ticks / (frames / hz), drawMs / frames, getenv("CCR_GPU") ? "GPU" : "software");
        if (const char* out = getenv("CCR_OUT")) { SDL_RenderSetLogicalSize(app.ren, 0, 0); SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, ow, oh, 32, SDL_PIXELFORMAT_ARGB8888); SDL_RenderReadPixels(app.ren, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch); SDL_SaveBMP(s, out); SDL_FreeSurface(s); }
        (void)sec; app.finishSongLoad(); app.stopWarming(); mode.reset(); app.releaseTextures(); SDL_Quit(); return 0;
    }
    if (app.useModels3d()) app.models3d.warm(app.ren);   // load the 3D pack and its GPU textures during startup, not on the first frame of the first 3D screen
    Uint64 last = SDL_GetPerformanceCounter(); double paceDebt = 0, paceUsual = 0;
    std::function<void()> frame = [&]() {
        trace.begin();
        SDL_Event e;
        // SDL rewrites mouse event positions into the renderer's logical coordinates (using the logical size set when the events were pumped, i.e. after the last draw), so the
        // handlers' own window-to-logical conversion ran twice: Puzzle Stage Select at 640x480 in a 1024x768 window picked the cell at 0.625 of the click (user log 2026-11-19).
        // Undo that rewrite once here so every handler receives true window coordinates (headless injected clicks are never rewritten).
        int pumpLw = 0, pumpLh = 0; SDL_RenderGetLogicalSize(app.ren, &pumpLw, &pumpLh);
        while (SDL_PollEvent(&e)) {
            if (!app.headless && pumpLw > 0 && pumpLh > 0 && (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)) {
                int sw = 0, sh = 0; SDL_RenderGetLogicalSize(app.ren, &sw, &sh); SDL_RenderSetLogicalSize(app.ren, pumpLw, pumpLh);
                int wx = 0, wy = 0; const bool motion = e.type == SDL_MOUSEMOTION;
                SDL_RenderLogicalToWindow(app.ren, (float)(motion ? e.motion.x : e.button.x), (float)(motion ? e.motion.y : e.button.y), &wx, &wy);
                if (motion) { e.motion.x = wx; e.motion.y = wy; } else { e.button.x = wx; e.button.y = wy; }
                if (sw > 0 && sh > 0) SDL_RenderSetLogicalSize(app.ren, sw, sh);
            }
            if (e.type == SDL_QUIT) app.quit = true;
            else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_AC_BACK) {
                if (!e.key.repeat) {
                    if (!mode->onBackButton(app)) {
                        e.key.keysym.sym = SDLK_ESCAPE;
                        mode->event(app, e);
                    }
                    if (const char* nx = mode->next()) { enter(nx); acc = 0; }
                }
            }
            else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F11) { Uint32 f = SDL_GetWindowFlags(app.win); SDL_SetWindowFullscreen(app.win, (f & SDL_WINDOW_FULLSCREEN_DESKTOP) ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP); }
            else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_v) { app.vsync = !app.vsync; SDL_RenderSetVSync(app.ren, app.vsync); }
            else {
                if (e.type == SDL_CONTROLLERDEVICEADDED) openControllers.add(e.cdevice.which);
                if (e.type == SDL_CONTROLLERDEVICEREMOVED) openControllers.remove(e.cdevice.which);
                if (e.type == SDL_CONTROLLERDEVICEREMOVED) app.titleChord.disconnect(e.cdevice.which);
                if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) {
                    const auto result = app.titleChord.button(e.cbutton.which, e.cbutton.button,
                                                              e.type == SDL_CONTROLLERBUTTONDOWN);
                    if (result.activate) {
                        app.log.write(1, "input: Dreamcast all-face-buttons + Start returned to Title");
                        enter("DC_TITLE");
                        acc = 0;
                    }
                    if (result.consume) continue;
                }
                if (e.type == SDL_MOUSEBUTTONDOWN && getenv("CCR_MOUSEDBG")) {   // diagnostic: where the game thinks this click is (docs/roadmap.md, mouse mapping)
                    int ww = 0, wh = 0, ow = 0, oh = 0, lw = 0, lh = 0; SDL_GetWindowSize(app.win, &ww, &wh); SDL_GetRendererOutputSize(app.ren, &ow, &oh); SDL_RenderGetLogicalSize(app.ren, &lw, &lh);
                    float sx = 0, sy = 0, cx = 0, cy = 0; SDL_RenderWindowToLogical(app.ren, e.button.x, e.button.y, &sx, &sy); ccrWindowToLogical(app.ren, e.button.x, e.button.y, &cx, &cy);
                    if (FILE* df = fopen("mousedebug.log", "ab")) { fprintf(df, "click window(%d,%d) windowSize %dx%d outputSize %dx%d logicalSize %dx%d sdlLogical(%.1f,%.1f) ours(%.1f,%.1f)\n", e.button.x, e.button.y, ww, wh, ow, oh, lw, lh, sx, sy, cx, cy); fclose(df); }
                }
                mode->event(app, e); if (const char* nx = mode->next()) { enter(nx); acc = 0; } }
        }
        trace.lap(FrameTrace::Events);
        Uint64 now = SDL_GetPerformanceCounter();
        double frameDt = (double)(now - last) / (double)SDL_GetPerformanceFrequency();
        last = now;
        paceFrame(acc, paceDebt, paceUsual, frameDt, dt, app.vsync); trace.moved((int)(acc / dt + 1e-9));
        while (acc >= dt) { bool a1 = false, a2 = false;   // controller-only quit: hold the two quit buttons on any pad
            for (SDL_GameController* c : openControllers.devices) { if (SDL_GameControllerGetButton(c, (SDL_GameControllerButton)app.padMap.quitA) && SDL_GameControllerGetButton(c, (SDL_GameControllerButton)app.padMap.quitB)) a1 = a2 = true; }
            if (app.quitHold.tick(a1, a2, app.padMap.quitHoldTicks)) { app.log.write(1, "quit: controller quit combo held"); app.quit = true; break; }
            pumpOnline(); mode->tick(app); ++app.globalTime; if (const char* nx = mode->next()) { enter(nx); acc = 0; break; } acc -= dt; }   // screens that finish by themselves (fade-outs) are polled after every tick
        app.flushVibration();
        trace.lap(FrameTrace::Ticks);
        app.pumpMusic(mode->music());
        app.warmImages();
        trace.lap(FrameTrace::Music);
        { int prevLw = 0, prevLh = 0; SDL_RenderGetLogicalSize(app.ren, &prevLw, &prevLh);
          SDL_RenderSetLogicalSize(app.ren, 0, 0);
          SDL_SetRenderDrawColor(app.ren, 0, 0, 0, 255);
          SDL_RenderClear(app.ren);
          if (prevLw > 0 && prevLh > 0) SDL_RenderSetLogicalSize(app.ren, prevLw, prevLh);
          app.models3d.beginFrame();
          const Uint64 drawStart = SDL_GetPerformanceCounter(); mode->draw(app, (float)(acc / dt));
          // Keep the CPU side of drawing inside the 60 Hz budget on big outputs (the 3D raster cost follows the pixel count): while it runs over 14 ms the scene is
          // rasterised a little smaller and smoothed up (never below 1.2 pixels per logical pixel); it creeps back to full size under 9 ms. Sizes that already fit are
          // untouched, and CCR_3D_SCALE=<n> pins the cap and turns this off.
          // The GPU path has no raster scale to adapt.
          static const char* pinned = getenv("CCR_3D_SCALE"); static double drawMs = 0;
          adaptRasterScale(app.models3d, drawMs, 1000.0 * (SDL_GetPerformanceCounter() - drawStart) / SDL_GetPerformanceFrequency(), pinned != nullptr || app.models3d.gpu.usable(app.ren)); }
        trace.lap(FrameTrace::Draw);
        SDL_RenderPresent(app.ren);
        trace.lap(FrameTrace::Present);
        trace.end(frameDt, app.models3d.gpu.usable(app.ren) ? 0.0f : app.models3d.effectiveScale(app.ren));   // scale 0: drawn by the GPU at full resolution
    };
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop_arg([](void* f) { (*(std::function<void()>*)f)(); }, &frame, 0, 1);   // browser drives the frames (requestAnimationFrame); never returns
#else
    while (!app.quit) frame();
#endif
    app.log.write(1, "session end"); app.finishSongLoad(); app.stopWarming(); mode.reset(); openControllers.closeAll(); app.releaseTextures(); SDL_Quit(); return 0;
}
#ifdef __ANDROID__
extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char** argv) { return main(argc, argv); }
#endif
