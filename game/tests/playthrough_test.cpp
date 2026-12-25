// Scripted Puzzle play-through (goal.md "Playable first"): for each Look and each input device, solve real stages with the disc's own solution arrows through
// PuzzleMode::event, the way a player does: place every arrow, Cancel and re-place one, Go, pause and resume, clear, Next. Checks along the way: each control
// answers, the drawn facing of every live mouse settles on its simulation heading, and the stage clears. Port-side check only: it says nothing about original parity.
//
// usage: playthrough_test <assets> [--stages 0,1,25] [--look dreamcast|mobile] [--device keyboard|mouse|pad] [--frames <dir>] [--time]
//   --frames <dir>  save BMP frames of the moving board, the launch and the result (scan with: py -3 tools/playthrough.py <dir>)
//   --time          draw and present every tick and report the frame times; only meaningful with CCR_GPU=1 and through tools/quiet.ps1
#define main ccrApplicationMain
#include "../app/main.cpp"
#undef main

static int gFailures = 0;
static void expect(bool ok, const std::string& what) { if (!ok) { ++gFailures; printf("FAILED: %s\n", what.c_str()); } }

struct Solution { std::vector<std::array<int, 3>> arrows; };   // x, y, direction (0 south, 1 west, 2 north, 3 east)
static std::vector<Solution> readSolutions(const std::string& path) {
    std::vector<Solution> out; FILE* f = fopen(path.c_str(), "rb"); if (!f) return out;
    uint32_t n = 0; if (fread(&n, 4, 1, f) != 1) n = 0;
    for (uint32_t i = 0; i < n; ++i) {
        uint8_t head[4], skip[108 + 237], title[32]; Solution s;
        if (fread(head, 1, 4, f) != 4 || fread(skip, 1, sizeof skip, f) != sizeof skip) break;
        for (int k = 0; k < head[1]; ++k) { uint8_t a[3]; if (fread(a, 1, 3, f) != 3) break; s.arrows.push_back({a[0], a[1], a[2] & 3}); }
        if (fread(title, 1, 32, f) != 32) break;
        out.push_back(s);
    }
    fclose(f); return out;
}

enum Device { Keyboard, Mouse, Pad };
static const char* kDeviceName[] = {"keyboard", "mouse", "pad"};

struct Player {
    App& a; PuzzleMode& p; Device device; SDL_Joystick* stick; std::string tag, frameDir; bool timing = false; int tickNo = 0;
    std::vector<double> frameMs, withGpuMs, drawOnlyMs; size_t entityCount = 0; std::vector<int> lastHeading, sinceTurn; long facingChecks = 0, facingBad = 0;
    double drawMs = 0;

    void tick(int n = 1) {
        for (int i = 0; i < n; ++i) {
            const Uint64 t0 = SDL_GetPerformanceCounter();
            const size_t before = p.sim.ents.size(); const int simBefore = p.sim.now;
            if (lastHeading.size() != before) { lastHeading.clear(); sinceTurn.assign(before, 99); for (auto& e : p.sim.ents) lastHeading.push_back(e.heading); }
            p.tick(a); ++a.globalTime; ++tickNo;
            if (p.sim.now != simBefore && p.sim.ents.size() == before) for (size_t k = 0; k < before && k < a.angs.size(); ++k) {
                const Entity& e = p.sim.ents[k];
                if (e.heading != lastHeading[k]) { lastHeading[k] = e.heading; sinceTurn[k] = 0; } else ++sinceTurn[k];
                if (p.state != 1 || p.paused || !e.mouse || !e.alive || e.rocketIn || e.done || e.fallingInHole()) continue;
                ++facingChecks;
                if (sinceTurn[k] >= 8 && diffAngle(a.angs[k], (e.heading << 14) & 0xffff)) ++facingBad;
            }
            if (timing) {
                const auto since = [](Uint64 from) { return 1000.0 * (SDL_GetPerformanceCounter() - from) / SDL_GetPerformanceFrequency(); };
                const Uint64 drawStart = SDL_GetPerformanceCounter();
                if (const char* cap = getenv("CCR_3D_SCALE")) a.models3d.scaleCap = (float)atof(cap);   // the same pin main() applies
                p.draw(a, 1.0f);
                entityCount = std::max(entityCount, p.sim.ents.size()); drawOnlyMs.push_back(since(drawStart)); adaptRasterScale(a.models3d, drawMs, since(drawStart), getenv("CCR_3D_SCALE") != nullptr);   // the main loop's own rule and timing
                frameMs.push_back(since(t0));   // what must fit in 16.7 ms: simulation and drawing on the CPU; the GPU works on the previous frame meanwhile
                SDL_RenderPresent(a.ren);
                Uint32 px; SDL_Rect one{0, 0, 1, 1}; SDL_RenderReadPixels(a.ren, &one, SDL_PIXELFORMAT_ARGB8888, &px, 4);   // waits for the GPU
                withGpuMs.push_back(since(t0));
            }
        }
    }
    void frame(const char* name) {
        if (frameDir.empty()) return;
        p.draw(a, 1.0f);
        saveFrame(a.ren, (frameDir + "/" + tag + "_" + name + ".bmp").c_str());
    }
    void key(SDL_Keycode k, bool down = true) { SDL_Event e{}; e.type = down ? SDL_KEYDOWN : SDL_KEYUP; e.key.keysym.sym = k; p.event(a, e); }
    void press(SDL_Keycode k) { key(k); key(k, false); }
    void button(int b) { SDL_Event e{}; e.type = SDL_CONTROLLERBUTTONDOWN; e.cbutton.which = SDL_JoystickInstanceID(stick); e.cbutton.button = (Uint8)b; p.event(a, e); }
    void mouse(Uint32 type, float lx, float ly, int lw = GW, int lh = GH) {
        SDL_RenderSetLogicalSize(a.ren, lw, lh); int wx = 0, wy = 0; SDL_RenderLogicalToWindow(a.ren, lx, ly, &wx, &wy); SDL_RenderSetLogicalSize(a.ren, GW, GH);
        SDL_Event e{}; e.type = type;
        if (type == SDL_MOUSEMOTION) { e.motion.x = wx; e.motion.y = wy; } else { e.button.button = SDL_BUTTON_LEFT; e.button.x = wx; e.button.y = wy; }
        p.event(a, e);
    }
    void click(float lx, float ly, int lw = GW, int lh = GH) { mouse(SDL_MOUSEMOTION, lx, ly, lw, lh); mouse(SDL_MOUSEBUTTONDOWN, lx, ly, lw, lh); mouse(SDL_MOUSEBUTTONUP, lx, ly, lw, lh); }
    void steer(int dx, int dy, bool down) {   // one cursor direction, by key or D-pad
        if (device == Keyboard) { key(dx > 0 ? SDLK_RIGHT : dx < 0 ? SDLK_LEFT : dy > 0 ? SDLK_DOWN : SDLK_UP, down); return; }
        SDL_JoystickSetVirtualButton(stick, dx > 0 ? SDL_CONTROLLER_BUTTON_DPAD_RIGHT : dx < 0 ? SDL_CONTROLLER_BUTTON_DPAD_LEFT : dy > 0 ? SDL_CONTROLLER_BUTTON_DPAD_DOWN : SDL_CONTROLLER_BUTTON_DPAD_UP, down ? 1 : 0);
        SDL_JoystickUpdate();
    }
    bool moveTo(int x, int y) {
        for (int tries = 0; tries < 80; ++tries) {
            const int dx = x - p.padAim.cellX(), dy = y - p.padAim.cellY();
            if (!dx && !dy) return true;
            const int sx = dx ? (dx > 0 ? 1 : -1) : 0, sy = dx ? 0 : (dy > 0 ? 1 : -1);
            steer(sx, sy, true); tick(1); steer(sx, sy, false); tick(12);
        }
        return false;
    }
    bool hasArrow(int x, int y, int d) const { for (auto& r : p.sim.arrows) if (r.live && r.x == x && r.y == y && r.dir == d) return true; return false; }
    bool place(int x, int y, int d) {
        if (device == Mouse) {
            const FieldLayout f = p.pf(a); const float cx = f.x(x + 0.5f), cy = f.y(y + 0.5f), reach = f.cell * 0.9f;
            mouse(SDL_MOUSEMOTION, cx, cy); mouse(SDL_MOUSEBUTTONDOWN, cx, cy);
            mouse(SDL_MOUSEBUTTONUP, cx + (d == 3 ? reach : d == 1 ? -reach : 0), cy + (d == 0 ? reach : d == 2 ? -reach : 0));
        } else {
            if (!moveTo(x, y)) return false;
            if (device == Keyboard) { const SDL_Keycode keys[4] = {SDLK_s, SDLK_a, SDLK_w, SDLK_d}; press(keys[d]); }
            else button(a.padMap.arrow[d]);
        }
        tick(1); return hasArrow(x, y, d);
    }
    void cancel() {
        if (device == Mouse) { const SDL_Rect r = PuzzleMode::dcCancelRect; if (p.dreamcastPuzzleControls(a)) click(r.x + r.w * 0.5f, r.y + r.h * 0.5f); else click(90, 252); }
        else if (device == Keyboard) press(SDLK_BACKSPACE); else button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    }
    void go() {
        if (device == Mouse) { const SDL_Rect r = PuzzleMode::dcStartRect; if (p.dreamcastPuzzleControls(a)) click(r.x + r.w * 0.5f, r.y + r.h * 0.5f); else click(90, 140); }
        else if (device == Keyboard) press(SDLK_SPACE); else button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    }
    void accept() { if (device == Mouse) click(100, 398, 640, 480); else if (device == Keyboard) press(SDLK_RETURN); else button(SDL_CONTROLLER_BUTTON_A); }
};

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: playthrough_test <assets> [--stages 0,1] [--look x] [--device x] [--frames dir] [--time]\n"); return 2; }
    auto option = [&](const char* name) -> const char* { for (int i = 2; i + 1 < argc; ++i) if (!strcmp(argv[i], name)) return argv[i + 1]; return nullptr; };
    bool timing = false; for (int i = 2; i < argc; ++i) if (!strcmp(argv[i], "--time")) timing = true;
    std::vector<int> stages; for (const char* s = option("--stages") ? option("--stages") : "0,1,25,50,75"; *s; ) { stages.push_back(atoi(s)); while (*s && *s != ',') ++s; if (*s) ++s; }
    ccrSetEnv("CCR_HEADLESS", "1", 1);   // hidden window, no audio, no settings or saves in the player's folder
    namespace fs = std::filesystem; std::error_code ec;
    const fs::path saves = fs::temp_directory_path(ec) / ("ccr-playthrough-" + std::to_string(SDL_GetPerformanceCounter())); fs::create_directories(saves, ec);
    const auto solutions = readSolutions(std::string(argv[1]) + "/dreamcast_puzzles.bin");
    if (solutions.empty()) { printf("SKIP: no dreamcast_puzzles.bin in %s (the solutions come from the disc)\n", argv[1]); return 0; }
    App app; app.root = argv[1]; app.saveDir = saves.string(); app.testRun = true;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");   // the hidden window never has focus, and SDL drops pad presses without it
    if (!app.init()) return 2;
    gApp = &app;
    const int virtualDevice = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
    SDL_Joystick* stick = SDL_JoystickOpen(virtualDevice);
    int runs = 0;
    for (const char* look : {"dreamcast", "mobile"}) {
        if (option("--look") && strcmp(option("--look"), look)) continue;
        ccrSetEnv("CCR_PRESENTATION", look, 1); app.resolvePresentation(); app.models3d.clear(); app.models3dTried = false;
        if (app.dcLook != !strcmp(look, "dreamcast")) { printf("skipped: no %s art in these assets\n", look); continue; }
        for (int device = Keyboard; device <= Pad; ++device) {
            if (option("--device") && strcmp(option("--device"), kDeviceName[device])) continue;
            for (const int stage : stages) {
                if (stage < 0 || stage >= (int)solutions.size()) continue;
                const std::string tag = std::string(look) + "_" + kDeviceName[device] + "_" + std::to_string(stage);
                const int failuresBefore = gFailures;
                PuzzleMode puzzle;
                if (!puzzle.load(app.root, stage)) { expect(false, tag + ": stage loads"); continue; }
                if (puzzle.pad) SDL_GameControllerClose(puzzle.pad);
                puzzle.pad = SDL_GameControllerOpen(virtualDevice);   // the host may have a physical pad first in the list
                Player you{app, puzzle, (Device)device, stick, tag, option("--frames") ? option("--frames") : "", timing};
                you.tick(130);   // the 120-pass stage intro holds input
                const auto& arrows = solutions[stage].arrows;
                for (auto& r : arrows) expect(you.place(r[0], r[1], r[2]), tag + ": arrow placed at " + std::to_string(r[0]) + "," + std::to_string(r[1]));
                if (!arrows.empty()) {
                    you.cancel(); you.tick(2);
                    const auto& last = arrows.back();
                    expect(!you.hasArrow(last[0], last[1], last[2]), tag + ": Cancel removes the newest arrow");
                    if (puzzle.arrowCount() != (int)arrows.size()) for (auto& r : arrows) if (!you.hasArrow(r[0], r[1], r[2])) expect(you.place(r[0], r[1], r[2]), tag + ": arrow re-placed after Cancel");
                }
                you.frame("placing");
                you.go(); expect(puzzle.state == 1 && puzzle.running, tag + ": Go starts the run");
                you.tick(25); you.frame("run");
                if (device == Mouse) { if (!puzzle.dreamcastPuzzleControls(app)) you.click(90, 690); }
                else if (device == Keyboard) you.press(SDLK_p); else you.button(app.padMap.pause);
                you.tick(40);
                if (device != Mouse || !puzzle.dreamcastPuzzleControls(app)) {
                    const bool didPause = puzzle.paused; expect(didPause, tag + ": pause opens");
                    const int now = puzzle.sim.now; you.tick(10); expect(!didPause || puzzle.sim.now == now, tag + ": pause holds the board"); you.frame("pause");
                    if (device == Mouse) you.click(300, 360); else if (device == Keyboard) you.press(SDLK_RETURN); else you.button(SDL_CONTROLLER_BUTTON_A);
                    you.tick(1); if (puzzle.paused && device == Mouse) { you.click(300, 360); you.tick(1); }   // the mobile dialog selects on the first tap and confirms on the second
                    expect(!puzzle.paused, tag + ": pause resumes");
                }
                int t = 0; while (puzzle.state == 1 && t < 7200) { you.tick(); ++t; if (t == 60) you.frame("moving"); }
                expect(puzzle.state == 2, tag + ": the disc's solution clears the stage (state " + std::to_string(puzzle.state) + " after " + std::to_string(t) + " ticks)");
                if (puzzle.state == 2) {
                    you.tick(20); you.frame("launch");
                    for (t = 0; t < 400 && !puzzle.resultReady(); ++t) you.tick();
                    you.tick(5); you.frame("result");
                    if (device == Mouse && puzzle.cardArt == 1) you.click(512, 440); else you.accept();   // the tablet's clear screen has a Next button
                    you.tick(1);
                    expect(puzzle.cur != stage || puzzle.back || puzzle.rollNext || puzzle.staffRoll, tag + ": Next leaves the result");
                }
                expect(you.facingBad == 0, tag + ": mice face their heading (" + std::to_string(you.facingBad) + " of " + std::to_string(you.facingChecks) + " checks off)");
                ++runs;
                printf("%s %s: %ld facing checks", gFailures == failuresBefore ? "ok  " : "FAIL", tag.c_str(), you.facingChecks);
                if (timing && !you.frameMs.empty()) {
                    auto all = you.frameMs; const double first = *std::max_element(all.begin(), all.begin() + std::min<size_t>(all.size(), 30));
                    std::vector<double> steady(all.begin() + std::min<size_t>(all.size(), 30), all.end()); std::sort(steady.begin(), steady.end());
                    const auto at = [&](double q) { return steady.empty() ? 0.0 : steady[std::min(steady.size() - 1, (size_t)(q * steady.size()))]; };
                    const long late = std::count_if(steady.begin(), steady.end(), [](double ms) { return ms > 1000.0 / 60.0; });
                    printf("; %zu frames, CPU median %.2f ms, 99%% %.2f, worst %.2f, over 16.7 ms: %ld (stage load worst %.1f)", steady.size(), at(0.5), at(0.99), steady.empty() ? 0.0 : steady.back(), late, first);
                    std::vector<double> gpu(you.withGpuMs.begin() + std::min<size_t>(you.withGpuMs.size(), 30), you.withGpuMs.end()); std::sort(gpu.begin(), gpu.end());
                    std::vector<double> dr(you.drawOnlyMs.begin() + std::min<size_t>(you.drawOnlyMs.size(), 30), you.drawOnlyMs.end()); std::sort(dr.begin(), dr.end());
                    if (!dr.empty()) printf("; draw alone median %.2f (%zu entities)", dr[dr.size() / 2], you.entityCount);
                    if (!gpu.empty()) printf("; waiting for the GPU every frame: median %.2f, 99%% %.2f", gpu[gpu.size() / 2], gpu[std::min(gpu.size() - 1, (size_t)(0.99 * gpu.size()))]);
                }
                printf("\n"); fflush(stdout);
            }
        }
    }
    printf("%d play-throughs, %d failure(s)\n", runs, gFailures);
    SDL_JoystickClose(stick); app.models3d.clear(); gApp = nullptr; fs::remove_all(saves, ec);
    return gFailures ? 1 : 0;
}
