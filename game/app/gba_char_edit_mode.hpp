// Character Edit ("Let's create a character" of the GBA game), included by main.cpp.
// Behaviour from the ROM: main loop 0x08014240 (SELECT steps File, Write, Color, Animation, Copy), Write 0x0801527C, Color 0x080155D8, Animation 0x080157B8 (a box every 8 frames),
// Copy 0x080157F4, File 0x080151F8, create new 0x08014800, paste 0x08014974, file list 0x0801D4A0; the default colours are the 16 words at 0x081F9BC0. Key repeat: 15 frames, then every 7 (measured).
// The four boxes are the walk of a character that faces left. The GBA's own pictures are not used: the Dreamcast look draws it with the disc's Puzzle Edit screen, the mobile look with
// the frames, plates and arrows of the iPhone or iPad game. Unlike the GBA there are four action buttons, as in Puzzle Edit, so L and R step the tools and X / Y take the GBA's L (next box) and R (next colour).
struct GbaCharEditMode : Screen {
    using Slot = ccr::GbaCharSlot;
    enum Tool { File, Write, Color, Animation, Copy, Tools };
    enum Page { Edit, List, Ask, Name };
    enum Action { Load, Save, Delete };
    enum Question { AskNew, AskPaste, AskDelete, AskOverwrite };
    enum Button { BtnA, BtnB, BtnX, BtnY };
    enum Hit { HitNone, HitExit, HitTool, HitButton = HitTool + Tools, HitBox = HitButton + 4, HitColor, HitBar, HitRow = HitBar + 3, HitYes = HitRow + Slot::kSlots, HitNo, HitBack };
    static constexpr int kNameLength = 20, kRepeatDelay = 15, kRepeatEvery = 7, kAnimationTicks = 8;

    Slot slot; std::array<uint8_t, Slot::kSize * Slot::kSize> clip{};
    int cx = 0, cy = 0, box = 0, color = 1, channel = 0, tool = Write, shownBox = 0, animationTicks = 0;
    Page page = Edit; int action = Load, question = AskNew, row = 0;
    std::string name; int cursor = 0, keyRow = 1, keyCol = 0, keyPage = 0;
    bool paused = false, pauseQuit = false, leave = false, painting = false, eraser = false; int dragBar = -1;
    int heldX = 0, heldY = 0, heldTicks = 0; bool heldA = false, heldB = false;

    GbaCharEditMode() { slot.palette = Slot::defaultPalette(); }

    // ---- editing
    static uint8_t fileAction(int button) { return button == BtnB ? Delete : button == BtnX ? Load : Save; }
    int current() const { return tool == Animation ? shownBox : box; }
    void stepTool(App& a, int by) { setTool(a, (tool + by + Tools) % Tools); }
    void setTool(App& a, int to) { tool = to; channel = 0; shownBox = box; animationTicks = kAnimationTicks - 1; release(); a.playSfx(0); }
    void release() { heldX = heldY = heldTicks = 0; heldA = heldB = painting = false; dragBar = -1; }
    void nextBox(App& a) { box = (box + 1) % Slot::kFrames; a.playSfx(0); }
    void nextColor(App& a) { color = (color + 1) % Slot::kColors; a.playSfx(0); }
    void paint(App& a, bool erase, bool sound) { slot.paint(box, cx, cy, erase ? 0 : (uint8_t)color); if (sound) a.playSfx(1); }
    void move(App& a, int dx, int dy) { cx = (cx + dx + Slot::kSize) % Slot::kSize; cy = (cy + dy + Slot::kSize) % Slot::kSize; if (heldA || heldB) paint(a, heldB, true); else a.playSfx(0); }
    int channelValue(int k) const { return slot.palette[(size_t)color] >> (5 * k) & 31; }
    void changeChannel(App& a, int by) { slot.adjustColor(color, channel, by); a.playSfx(1); }
    void setChannel(int k, int value) { const uint16_t c = slot.palette[(size_t)color]; int v[3] = {c & 31, c >> 5 & 31, c >> 10 & 31}; v[k] = std::clamp(value, 0, 31); slot.setColorRgb5(color, v[0], v[1], v[2]); }
    void ask(App& a, int what) { question = what; page = Ask; release(); a.playSfx(4); }
    void openList(App& a, int what) { action = what; page = List; release(); a.playSfx(2); }
    void press(App& a, int button, bool finger) {   // one of the four action buttons
        if (tool == File) { if (button == BtnA) ask(a, AskNew); else openList(a, fileAction(button)); return; }
        if (tool == Animation) return;
        if (button == BtnX) { nextBox(a); return; }
        if (tool == Copy) { if (button == BtnA) ask(a, AskPaste); else if (button == BtnB) { clip = slot.pixels[(size_t)box]; a.playSfx(1); } return; }
        if (button == BtnY) { nextColor(a); return; }
        if (tool == Color) { changeChannel(a, button == BtnA ? 1 : -1); return; }
        if (finger) { eraser = button == BtnB; a.playSfx(0); } else paint(a, button == BtnB, true);   // a finger picks the pencil or the eraser and then draws
    }
    void answer(App& a, bool yes) {
        const bool list = question == AskDelete || question == AskOverwrite; page = list ? List : Edit; a.playSfx(yes ? 2 : 3); if (!yes) return;
        if (question == AskNew) { for (auto& p : slot.pixels) p.fill(0); slot.name.clear(); color = 1; tool = Write; }
        else if (question == AskPaste) slot.pixels[(size_t)box] = clip;
        else if (question == AskDelete) { a.deleteGbaSlot(row); page = Edit; }
        else openName(a);
    }
    void pickRow(App& a) {
        const Slot* saved = a.gbaSlot(row);
        if (action == Save) { if (saved) ask(a, AskOverwrite); else { a.playSfx(2); openName(a); } return; }
        if (!saved) { a.playSfx(0x13); return; }
        if (action == Delete) { ask(a, AskDelete); return; }
        slot = *saved; page = Edit; a.playSfx(2);
    }
    void openName(App&) {
        name = slot.name; cursor = (int)name.size(); keyRow = 1; keyCol = keyPage = 0; page = Name;
#ifndef __ANDROID__
        SDL_StartTextInput();
#endif
    }
    void closeName(Page to) { page = to; SDL_StopTextInput(); }
    void save(App& a) {
        slot.name = name; slot.header = {1, 1};
        if (a.saveGbaSlot(row, slot)) { closeName(Edit); a.playSfx(2); } else a.playSfx(0x13);
    }

    // ---- the name keyboard: row 0 holds the arrows and Back Space, rows 1..5 the characters; the last key of rows 1, 4 and 5 is two wide
    static const char* keys(int page, int row) { return DcEditMode::kKbTyped[page][row - 1]; }
    static bool wideRow(int row) { return row == 0 || row == 1 || row == 4 || row == 5; }
    void moveKey(App& a, int dx, int dy) {
        if (dy) { keyRow = (keyRow + dy + 6) % 6; if (keyRow == 0) keyCol = std::max(keyCol, 12); if (wideRow(keyRow)) keyCol = std::min(keyCol, 14); }
        const int first = keyRow == 0 ? 12 : 0, count = (wideRow(keyRow) ? 15 : 16) - first; if (dx) keyCol = first + (keyCol - first + dx + count) % count;
        a.playSfx(0);
    }
    void typeChar(App& a, char c) { if ((int)name.size() >= kNameLength || c < 0x20 || c > 0x7e) return; name.insert((size_t)cursor++, 1, c); a.playSfx(1); }
    void backSpace(App& a) { if (cursor > 0) { name.erase((size_t)--cursor, 1); a.playSfx(1); } }
    void deleteChar(App& a) { if (cursor < (int)name.size()) { name.erase((size_t)cursor, 1); a.playSfx(1); } }
    void moveCursor(App& a, int by) { cursor = std::clamp(cursor + by, 0, (int)name.size()); a.playSfx(0); }
    void typeKey(App& a) {
        if (keyRow == 0) { if (keyCol == 12) moveCursor(a, -1); else if (keyCol == 13) moveCursor(a, 1); else backSpace(a); return; }
        if (wideRow(keyRow) && keyCol >= 14) { if (keyRow == 1) deleteChar(a); else if (keyRow == 4) typeChar(a, ' '); else save(a); return; }
        typeChar(a, keys(keyPage, keyRow)[keyCol]);
    }

    // ---- input
    bool onBackButton(App& a) override { back(a); return true; }
    void back(App& a) {
        if (paused) { paused = pauseQuit = false; a.playSfx(2); return; }
        if (page == Name) { closeName(List); a.playSfx(3); } else if (page == Ask) answer(a, false); else if (page == List) { page = Edit; a.playSfx(3); }
        else { paused = true; pauseQuit = false; release(); a.playSfx(4); }
    }
    void quit(App& a) { a.playSfx(2); paused = false; leave = true; }
    void direction(App& a, int dx, int dy, bool down) {
        if (!down) { if (dx && heldX == dx) heldX = 0; if (dy && heldY == dy) heldY = 0; heldTicks = 0; return; }
        if (dx) heldX = dx; if (dy) heldY = dy; heldTicks = 0; step(a, dx, dy);
    }
    void step(App& a, int dx, int dy) {
        if (paused) { if (dx) { pauseQuit = dx > 0; a.playSfx(0); } return; }
        if (page == Name) { moveKey(a, dx, dy); return; }
        if (page == List) { if (dy) { row = (row + dy + Slot::kSlots) % Slot::kSlots; a.playSfx(0); } return; }
        if (page != Edit) return;
        if (tool == Write) move(a, dx, dy);
        else if (tool == Color) { if (dx) { channel = (channel + dx + 3) % 3; a.playSfx(0); } else changeChannel(a, -dy); }
    }
    void button(App& a, int which) {   // A, B, X, Y on a controller or their keys
        if (paused) { if (which == BtnA) { if (pauseQuit) quit(a); else back(a); } else if (which == BtnB) back(a); return; }
        if (page == Name) { if (which == BtnA) typeKey(a); else if (which == BtnB) back(a); else if (which == BtnX) backSpace(a); return; }
        if (page == Ask) { if (which == BtnA) answer(a, true); else if (which == BtnB) answer(a, false); return; }
        if (page == List) { if (which == BtnA) pickRow(a); else if (which == BtnB) back(a); return; }
        heldTicks = 0; if (which == BtnA) heldA = true; if (which == BtnB) heldB = true; press(a, which, false);
    }
    void start(App& a) {
        if (paused) { back(a); return; }
        if (page == Name) save(a); else if (page == List) pickRow(a); else if (page == Edit) back(a);
    }
    void shoulder(App& a, int by) { if (paused) return; if (page == Name) { keyPage ^= 1; a.playSfx(0); } else if (page == Edit) stepTool(a, by); }
    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_TEXTINPUT) { if (page == Name) for (const char* c = e.text.text; *c; ++c) typeChar(a, *c); return; }
        if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) { keyboard(a, e.key.keysym.sym, e.type == SDL_KEYDOWN, e.key.repeat != 0); return; }
        if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) {
            const bool down = e.type == SDL_CONTROLLERBUTTONDOWN;
            switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: direction(a, -1, 0, down); break; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: direction(a, 1, 0, down); break;
            case SDL_CONTROLLER_BUTTON_DPAD_UP: direction(a, 0, -1, down); break; case SDL_CONTROLLER_BUTTON_DPAD_DOWN: direction(a, 0, 1, down); break;
            case SDL_CONTROLLER_BUTTON_A: if (down) button(a, BtnA); else heldA = false; break; case SDL_CONTROLLER_BUTTON_B: if (down) button(a, BtnB); else heldB = false; break;
            case SDL_CONTROLLER_BUTTON_X: if (down) button(a, BtnX); break; case SDL_CONTROLLER_BUTTON_Y: if (down) button(a, BtnY); break;
            case SDL_CONTROLLER_BUTTON_START: if (down) start(a); break; case SDL_CONTROLLER_BUTTON_BACK: if (down) shoulder(a, 1); break;
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: if (down) shoulder(a, -1); break; case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: if (down) shoulder(a, 1); break;
            default: break; }
            return; }
        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) { painting = false; dragBar = -1; return; }
        const bool down = e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT; if (!down && !(e.type == SDL_MOUSEMOTION && (painting || dragBar >= 0))) return;
        pointer(a, e, down);
    }
    void keyboard(App& a, SDL_Keycode k, bool down, bool repeat) {
        const int dx = k == SDLK_LEFT ? -1 : k == SDLK_RIGHT ? 1 : 0, dy = k == SDLK_UP ? -1 : k == SDLK_DOWN ? 1 : 0;
        if (page == Name && !paused) {   // a real keyboard types: its arrows move the text cursor
            if (!down) return;
            if (dx) moveCursor(a, dx); else if (k == SDLK_RETURN) save(a); else if (k == SDLK_ESCAPE) back(a); else if (k == SDLK_BACKSPACE) backSpace(a); else if (k == SDLK_DELETE) deleteChar(a);
#ifdef __ANDROID__
            else if (k >= 0x20 && k < 0x7f) { const bool shift = (SDL_GetModState() & (KMOD_SHIFT | KMOD_CAPS)) != 0; typeChar(a, (char)(shift && k >= 'a' && k <= 'z' ? k - 32 : k)); }
#endif
            return; }
        if (repeat) return;   // the held directions repeat in tick(), at the GBA's rate
        if (dx || dy) { direction(a, dx, dy, down); return; }
        const bool isA = k == SDLK_RETURN || k == SDLK_SPACE || k == SDLK_z, isB = k == SDLK_BACKSPACE || k == SDLK_DELETE || k == SDLK_x;
        if (!down) { if (isA) heldA = false; if (isB) heldB = false; return; }
        if (isA) button(a, BtnA); else if (isB) button(a, BtnB); else if (k == SDLK_c) button(a, BtnX); else if (k == SDLK_v) button(a, BtnY);
        else if (k == SDLK_TAB || k == SDLK_e || k == SDLK_PAGEDOWN) shoulder(a, 1); else if (k == SDLK_q || k == SDLK_PAGEUP) shoulder(a, -1);
        else if (k == SDLK_p) start(a); else if (k == SDLK_ESCAPE) back(a);
    }
    void tick(App& a) override {
        if (paused || page == Ask) return;
        if (heldX || heldY) { ++heldTicks; if (heldTicks >= kRepeatDelay && (heldTicks - kRepeatDelay) % kRepeatEvery == 0) step(a, heldX, heldY); }
        else if (page == Edit && tool == Color && (heldA || heldB)) { ++heldTicks; if (heldTicks >= kRepeatDelay && (heldTicks - kRepeatDelay) % kRepeatEvery == 0) changeChannel(a, heldA ? 1 : -1); }
        if (page == Edit && tool == Animation && ++animationTicks >= kAnimationTicks) { animationTicks = 0; shownBox = (shownBox + 1) % Slot::kFrames; }
    }
    const char* next() override { return std::exchange(leave, false) ? "OPTIONS" : nullptr; }

    // ---- layout: the same parts in three canvases
    enum Skin { Disc, Phone, Tablet };
    static Skin skin(App& a) { if (a.retReady() && a.ret(0x83)) return Phone; return a.dcLook && a.dcEditor.tex && a.dcEditor.fr.size() >= 6 ? Disc : Tablet; }
    static constexpr int kTabletX = 32, kTabletY = 98;   // the 960 x 640 layout on the 1024 x 768 screen, under its title bar
    struct Layout { SDL_Point canvas; int cell; SDL_Rect preview, bars[3], copy; };
    static const Layout& layout(Skin s) {
        static constexpr Layout disc{{134, 28}, 21, {506, 62, 96, 96}, {{501, 224, 30, 124}, {539, 224, 30, 124}, {577, 224, 30, 124}}, {54, 430, 32, 32}};
        static constexpr Layout mobile{{232, 16}, 32, {782, 140, 128, 128}, {{776, 372, 44, 186}, {824, 372, 44, 186}, {872, 372, 44, 186}}, {58, 400, 96, 96}};
        return s == Disc ? disc : mobile;
    }
    static SDL_Rect toolRect(Skin s, int t) { return s == Disc ? SDL_Rect{35, 181 + 30 * t, 72, 30} : SDL_Rect{20, 18 + 66 * t, 172, 60}; }
    static SDL_Rect buttonRect(Skin s, int k) { static constexpr int x[4] = {120, 246, 374, 500}; return s == Disc ? SDL_Rect{x[k], 405, 124, 58} : SDL_Rect{102 + 170 * k, 576, 168, 60}; }
    static SDL_Rect boxRect(Skin s) { return s == Disc ? SDL_Rect{492, 28, 124, 28} : SDL_Rect{760, 10, 172, 60}; }
    static SDL_Rect forwardRect(Skin s) { return s == Disc ? SDL_Rect{0, 0, 0, 0} : SDL_Rect{760, 72, 172, 60}; }   // the Dreamcast look has it on the X button
    static SDL_Rect rowRect(Skin s, int r) { return s == Disc ? SDL_Rect{40, 92 + 66 * r, 560, 62} : SDL_Rect{40, 90 + 114 * r, 880, 106}; }
    static SDL_Rect yesRect(Skin s, bool yes) { return s == Disc ? SDL_Rect{388, yes ? 266 : 297, 111, 31} : SDL_Rect{yes ? 292 : 496, 360, 172, 60}; }
    static SDL_Rect keyRect(Skin s, int r, int c) { const int w = s == Disc ? 28 : 54, h = s == Disc ? 28 : 56, x = s == Disc ? 32 : 48, y = s == Disc ? 286 : 222; return {x + w * c, y + h * r, wideRow(r) && c >= 14 ? 2 * w : w, h}; }
    static SDL_Rect backRect(Skin s) { return s == Disc ? SDL_Rect{494, 370, 122, 89} : SDL_Rect{0, 554, 96, 86}; }   // file list and keyboard: the disc's legend, or the red arrow
    const char* label(int button) const {
        static constexpr const char* const text[Tools][4] = {{"Create\nNew", "Delete", "Load", "Save"}, {"Write", "Delete", "Next\nBox", "Next\nColor"}, {"Increase", "Decrease", "Next\nBox", "Next\nColor"}, {"", "", "", ""}, {"Paste\nBox", "Copy\nBox", "Next\nBox", ""}};
        return text[tool][button];
    }
    bool toCanvas(App& a, const SDL_Event& e, Skin s, int& x, int& y) {
        if (s == Phone) return a.retPoint(e, x, y);
        float lx = 0, ly = 0; const bool motion = e.type == SDL_MOUSEMOTION; if (s == Disc) SDL_RenderSetLogicalSize(a.ren, 640, 480); else SDL_RenderSetLogicalSize(a.ren, GW, GH);
        ccrWindowToLogical(a.ren, motion ? e.motion.x : e.button.x, motion ? e.motion.y : e.button.y, &lx, &ly); x = (int)std::floor(lx) - (s == Tablet ? kTabletX : 0); y = (int)std::floor(ly) - (s == Tablet ? kTabletY : 0); return true;
    }
    void pointer(App& a, const SDL_Event& e, bool down) {
        const Skin s = skin(a); int x = 0, y = 0; if (!toCanvas(a, e, s, x, y)) return; const SDL_Point at{x, y}; const Layout& l = layout(s);
        auto in = [&](const SDL_Rect& r) { return r.w > 0 && SDL_PointInRect(&at, &r); };
        if (paused) { if (!down) return; const int mid = s == Disc ? 320 : 480, top = s == Disc ? 190 : s == Phone ? 296 : 215, high = s == Disc ? 82 : s == Phone ? 134 : 100;   // PuzzleMode's areas
            if (y < top || y >= top + high) return; if (x < mid - (s == Disc ? 26 : 40)) { pauseQuit = false; back(a); } else if (x >= mid + (s == Disc ? 26 : 40)) quit(a); return; }
        if (page == Ask) { if (down) { if (in(yesRect(s, true))) answer(a, true); else if (in(yesRect(s, false))) answer(a, false); } return; }
        if (page == List) {
            if (!down) return; if (in(backRect(s))) { if (s == Disc && y < backRect(s).y + 50) pickRow(a); else back(a); return; }
            for (int r = 0; r < Slot::kSlots; ++r) if (in(rowRect(s, r))) { const bool pick = r == row || ccrIsTouchMouse(e); row = r; if (pick) pickRow(a); else a.playSfx(0); return; }
            return; }
        if (page == Name) {
            if (!down) return;
            for (int r = 0; r < 6; ++r) for (int c = r == 0 ? 12 : 0; c < (wideRow(r) ? 15 : 16); ++c) if (in(keyRect(s, r, c))) { keyRow = r; keyCol = c; typeKey(a); return; }
            if (s != Disc) { if (in(backRect(s))) back(a); else if (in(shiftRect())) { keyPage ^= 1; a.playSfx(0); } return; }
            if (x >= 488 && x < 626 && y >= 324 && y < 464) { if (y < 385) save(a); else if (y < 412) back(a); else { keyPage ^= 1; a.playSfx(0); } }   // the lines of the legend
            return; }
        const int size = l.cell * Slot::kSize;
        if (dragBar >= 0 || down) for (int k = 0; k < 3; ++k) {
            SDL_Rect r = l.bars[k]; r.y -= 8; r.h += 40; if (dragBar >= 0 ? dragBar != k : !in(r)) continue;
            if (down) { if (tool != Color) setTool(a, Color); dragBar = k; channel = k; } setChannel(k, (int)std::lround((float)(l.bars[k].y + l.bars[k].h - y) * 31.0f / (float)l.bars[k].h)); if (down) a.playSfx(1); return; }
        if (x >= l.canvas.x && y >= l.canvas.y && x < l.canvas.x + size && y < l.canvas.y + size) {
            if (tool != Write) { if (down) setTool(a, Write); return; }
            const int nx = (x - l.canvas.x) / l.cell, ny = (y - l.canvas.y) / l.cell; const bool changed = down || nx != cx || ny != cy; cx = nx; cy = ny; painting = true; if (changed) paint(a, eraser, true); return; }
        if (!down) return;
        if (x >= l.canvas.x && x < l.canvas.x + size && y >= l.canvas.y + size && y < l.canvas.y + size + l.cell + 6) { color = (x - l.canvas.x) / l.cell; eraser = false; a.playSfx(0); return; }
        if (s == Disc ? x >= 24 && x < 116 && y >= 20 && y < 80 : in(backRect(s))) { back(a); return; }
        if (s == Disc && x >= 24 && x < 116 && y >= 80 && y < 145) { stepTool(a, x < 70 ? -1 : 1); return; }
        for (int t = 0; t < Tools; ++t) if (in(toolRect(s, t))) { if (t != tool) setTool(a, t); return; }
        if (tool != File && tool != Animation && (in(boxRect(s)) || in(forwardRect(s)) || in(l.preview))) { nextBox(a); return; }
        for (int k = 0; k < 4; ++k) if (label(k)[0] && !(s != Disc && tool != File && k >= BtnX) && in(buttonRect(s, k))) { press(a, k, true); return; }
    }
    static SDL_Rect shiftRect() { return {760, 566, 172, 60}; }

    // ---- drawing
    static SDL_Color rgb(uint16_t c) { return {(Uint8)((c & 31) * 255 / 31), (Uint8)((c >> 5 & 31) * 255 / 31), (Uint8)((c >> 10 & 31) * 255 / 31), 255}; }
    static constexpr SDL_Color kInk{33, 32, 110, 255}, kWhite{255, 255, 255, 255}, kRed{255, 41, 8, 255}, kGrid{255, 98, 98, 255};
    struct Pen {   // draws in the layout's coordinates on any of the canvases
        App& a; Skin s; int ox, oy;
        void fill(float x, float y, float w, float h, SDL_Color c) const {   // edges on whole screen pixels, so that neighbours meet at every window size
            float sx = 1, sy = 1; SDL_RenderGetScale(a.ren, &sx, &sy); const float l = std::round((x + (float)ox) * sx), t = std::round((y + (float)oy) * sy), wide = std::max(1.0f, std::round((x + w + (float)ox) * sx) - l), high = std::max(1.0f, std::round((y + h + (float)oy) * sy) - t);
            const SDL_FRect d{(l + 0.02f) / sx, (t + 0.02f) / sy, (wide + 0.02f) / sx, (high + 0.02f) / sy}; SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, c.r, c.g, c.b, c.a); SDL_RenderFillRectF(a.ren, &d); }
        void fill(const SDL_Rect& r, SDL_Color c) const { fill((float)r.x, (float)r.y, (float)r.w, (float)r.h, c); }
        void rim(const SDL_Rect& r, int t, SDL_Color c) const { fill({r.x - t, r.y - t, r.w + 2 * t, t}, c); fill({r.x - t, r.y + r.h, r.w + 2 * t, t}, c); fill({r.x - t, r.y, t, r.h}, c); fill({r.x + r.w, r.y, t, r.h}, c); }
        void text(const std::string& t, float x, float y, float px, SDL_Color c, float maxW = 900, int align = 0) const {   // y: the line's middle; px: the line's height
            x += (float)ox; y += (float)oy;
            if (s == Disc) a.drawTitle(t, x, y, maxW, px, 2, align, c);
            else if (s == Phone) a.drawTitle(t, x, y, maxW, px / (float)a.ret(2)->box[91].y, 4, align, c);
            else if (a.hdFont1.box.size() > 91) a.drawTitle(t, x, y, maxW, px / (float)a.hdFont1.box[91].y, 1, align, c);
            else a.drawTitle(t, x, y, maxW, px, 3, align, c);
        }
        float width(const std::string& t, float px) const {   // what text() takes without a limit
            const Sheet* sheet = s == Phone ? a.ret(2) : s == Tablet ? &a.hdFont1 : nullptr; const std::vector<uint8_t>& adv = s == Phone ? a.retWidths[2] : a.hdFontW1; if (!sheet || sheet->box.size() < 92 || adv.size() < 256) return px * 0.5f * (float)t.size();
            float w = 0; for (const char c : t) w += (float)adv[(uint8_t)c]; return w * px / (float)sheet->box[91].y;
        }
        void dim() const {   // the whole window, with the sides of a wide one
            int w = 0, h = 0; SDL_RenderGetLogicalSize(a.ren, &w, &h); SDL_RenderSetLogicalSize(a.ren, 0, 0); SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 0xc0); SDL_RenderFillRect(a.ren, nullptr); SDL_RenderSetLogicalSize(a.ren, w, h);
        }
        void lines(const std::string& t, float x, float y, float px, SDL_Color c, float maxW = 900) const { const size_t cut = t.find('\n'); if (cut == std::string::npos) { text(t, x, y, px, c, maxW); return; } text(t.substr(0, cut), x, y - px * 0.48f, px, c, maxW); text(t.substr(cut + 1), x, y + px * 0.48f, px, c, maxW); }
        void frame(int id, int x, int y, int w, int h) const { if (s == Phone) a.retFrame(id, x + ox, y + oy, w, h, 255); else a.hdFrame(id, x + ox, y + oy, w, h, 255); }
        void plate(const SDL_Rect& r, int id, const std::string& t, SDL_Color c, float px = 30) const { frame(id, r.x + r.w / 2, r.y + r.h / 2, r.w, 0); std::string one = t; std::replace(one.begin(), one.end(), '\n', ' '); text(one, (float)r.x + (float)r.w * 0.5f, (float)r.y + (float)r.h * 0.5f, px, c, (float)r.w - 30); }   // 2 purple, 3 orange, 5 white
    };
    static void picture(const Pen& p, const Slot& of, const std::array<uint8_t, Slot::kSize * Slot::kSize>& px, const SDL_Rect& r) {   // a box, over colour 0 as on the GBA
        p.fill(r, rgb(of.palette[0])); const int k = r.w / Slot::kSize;
        for (int y = 0; y < Slot::kSize; ++y) for (int x = 0; x < Slot::kSize;) { const int c = px[(size_t)(y * Slot::kSize + x)]; int n = 1; while (x + n < Slot::kSize && px[(size_t)(y * Slot::kSize + x + n)] == c) ++n; if (c) p.fill({r.x + x * k, r.y + y * k, n * k, k}, rgb(of.palette[(size_t)c])); x += n; }
    }
    void drawCanvas(const Pen& p) const {
        const Layout& l = layout(p.s); const int c = l.cell, n = Slot::kSize, size = c * n, u = std::max(1, c / 8); const SDL_Rect all{l.canvas.x, l.canvas.y, size, size + c};
        p.rim({all.x - 5, all.y - 5, all.w + 10, all.h + 10}, p.s == Disc ? 2 : 4, kInk); p.rim(all, 5, kWhite); p.fill({all.x, all.y, size, size}, rgb(slot.palette[0]));
        float sx = 1, sy = 1; SDL_RenderGetScale(p.a.ren, &sx, &sy); const float line = std::max(1.0f, std::floor(sx)) / sx;   // every grid line has the same whole number of screen pixels
        auto grid = [&](float x, float y, float w, float h) { p.fill(std::round((x + (float)p.ox) * sx) / sx - (float)p.ox, std::round((y + (float)p.oy) * sy) / sy - (float)p.oy, w, h, kGrid); };
        for (int k = 0; k <= n; ++k) { grid((float)(all.x + k * c), (float)all.y, line, (float)size); grid((float)all.x, (float)(all.y + k * c), (float)size, line); }
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) { const int at = slot.pixel(current(), x, y); const SDL_Rect r{all.x + x * c, all.y + y * c, c, c}; if (at) p.fill(r, rgb(slot.palette[(size_t)at])); else p.fill({r.x + (c - u) / 2, r.y + (c - u) / 2, u, u}, kGrid); }
        for (int k = 0; k < Slot::kColors; ++k) p.fill({all.x + k * c, all.y + size, c, c}, rgb(slot.palette[(size_t)k]));
        p.rim({all.x + color * c + 2, all.y + size + 2, c - 4, c - 4}, 2, kRed);
        if (tool == Write) { const SDL_Rect r{all.x + cx * c, all.y + cy * c, c, c}; p.rim(r, 2, kWhite); p.rim({r.x + 2, r.y + 2, r.w - 4, r.h - 4}, 2, kInk); }
    }
    void drawColors(const Pen& p, float px) const {
        const Layout& l = layout(p.s); static constexpr SDL_Color of[3] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}}; static constexpr const char* const letter[3] = {"R", "G", "B"};
        const SDL_Rect all{l.bars[0].x, l.bars[0].y, l.bars[2].x + l.bars[2].w - l.bars[0].x, l.bars[0].h}; p.rim(all, 4, kInk); p.fill(all, {0, 0, 0, 255});
        for (int k = 0; k < 3; ++k) { const SDL_Rect& r = l.bars[k]; const int h = r.h * channelValue(k) / 31; p.fill({r.x, r.y + r.h - h, r.w, h}, of[k]); p.text(letter[k], (float)r.x + (float)r.w * 0.5f, (float)(r.y + r.h) + px * 0.75f, px, tool == Color && k == channel ? kRed : kInk); }
    }
    static void arrowLeft(const Pen& p, float x, float y, float r) { const float l = x + (float)p.ox, m = y + (float)p.oy; const SDL_Color c{230, 0, 0, 255}; const SDL_Vertex v[3] = {{{l, m}, c, {}}, {{l + r, m - r * 0.7f}, c, {}}, {{l + r, m + r * 0.7f}, c, {}}}; SDL_RenderGeometry(p.a.ren, nullptr, v, 3, nullptr, 0); }
    std::string boxName() const { return "Box " + std::to_string(current() + 1); }
    static const char* prompt(int action) { static constexpr const char* const t[3] = {"Please select the character that you wish to load.", "Please select where you wish to save.", "Please select the character that you wish to delete."}; return t[action]; }
    std::vector<std::string> questionLines() const {
        if (question == AskNew) return {"The character being created", "will be deleted. Is this OK?"}; if (question == AskPaste) return {"The copied box will be pasted", "in this box. Is this OK?"};
        if (question == AskDelete) return {"The selected character will", "be deleted. Is this OK?"}; return {"A character is saved here", "and will be overwritten.", "Is this OK?"};
    }

    // the Dreamcast look: the disc's Puzzle Edit screen, with this editor's words on its panels
    static constexpr float kShade = 203.0f / 255.0f;   // the HUD art is drawn at this strength (DcEditMode)
    static constexpr SDL_Color shade(int r, int g, int b) { return {(Uint8)((float)r * kShade), (Uint8)((float)g * kShade), (Uint8)((float)b * kShade), 255}; }
    void drawDiscEdit(App& a, const Pen& p) const {
        const Sheet& sh = a.dcEditor; const SDL_Color teal = shade(189, 230, 222), orange = shade(255, 125, 0), paper = shade(255, 255, 255), navy{8, 8, 132, 255}, black{0, 0, 0, 255};
        SDL_SetTextureColorMod(sh.tex, 203, 203, 203);
        auto quad = [&](int k, int u, int v, int w, int h, float x, float y, float dw, float dh) { const SDL_Rect src{sh.fr[(size_t)k].x + u, sh.fr[(size_t)k].y + v, w, h}; const SDL_FRect d{x, y, dw, dh}; SDL_RenderCopyF(a.ren, sh.tex, &src, &d); };
        p.fill(113, 19, 519, 384, orange); p.rim({113, 21, 517, 380}, 2, {8, 8, 66, 255});
        quad(4, 17, 0, 96, 255, 29.3f, 21.2f, 84.9f, 226.0f); quad(4, 145, 1, 96, 254, 29.3f, 247.2f, 84.9f, 226.1f);
        quad(0, 5, 31, 251, 64, 113.2f, 401.5f, 259.3f, 65.0f); quad(0, 0, 159, 253, 64, 372.5f, 401.5f, 259.4f, 65.0f);
        SDL_SetTextureColorMod(sh.tex, 255, 255, 255);
        p.fill({38, 182, 66, 236}, teal);
        static constexpr const char* const names[Tools] = {"File", "Write", "Color", "Animation", "Copy"};
        for (int t = 0; t < Tools; ++t) { const SDL_Rect r = toolRect(Disc, t); p.text(names[t], 71, (float)r.y + 15, 22, navy, 66); if (t == tool) p.rim({r.x + 2, r.y + 2, r.w - 4, r.h - 4}, 2, {255, 16, 16, 255}); }
        // the words of the four buttons; a button without a use is covered whole
        static constexpr float x0[4] = {166, 294, 423, 548}, x1[4] = {241, 370, 495, 622}, whole[4] = {120, 247, 373, 499};
        for (int k = 0; k < 4; ++k) { const std::string t = label(k); if (t.empty()) p.fill(whole[k], 406, x1[k] - whole[k] + 3, 56, orange); else { p.fill(x0[k] - 2, 411, x1[k] - x0[k] + 2, 48.5f, paper); p.lines(t, (x0[k] + x1[k]) * 0.5f, 434, 22, black, x1[k] - x0[k] - 4); } }
        if (tool == Animation) p.text("Automatic Play", 372, 434, 26, black);
        drawCanvas(p); const Layout& l = layout(Disc);
        auto plate = [&](const SDL_Rect& r, const std::string& t) { p.rim(r, 2, kInk); p.fill(r, paper); p.text(t, (float)r.x + (float)r.w * 0.5f, (float)r.y + (float)r.h * 0.5f, 24, black, (float)r.w - 8); };
        plate(boxRect(Disc), boxName()); p.rim(l.preview, 3, kInk); picture(p, slot, slot.pixels[(size_t)current()], l.preview);
        arrowLeft(p, 488, 174, 10); p.text("Walk direction", 502, 174, 18, black, 118, 1); plate({492, 188, 124, 26}, "Color"); drawColors(p, 24);
        if (tool == Copy) { p.rim(layout(Disc).copy, 2, kInk); picture(p, slot, clip, l.copy); }
    }
    static void discWindow(App& a, const SDL_Rect& r, SDL_Color c) {   // the disc's window border (DcEditMode::drawWindowFrame)
        const Sheet& f = a.dcEditorFiles; if (f.tex && f.fr.size() >= 11) {
            auto piece = [&](int k, float x, float y, float w, float h) { const SDL_FRect d{x, y, w, h}; SDL_RenderCopyF(a.ren, f.tex, &f.fr[(size_t)k], &d); }; const float x = (float)r.x, y = (float)r.y, w = (float)r.w, h = (float)r.h;
            piece(7, x - 6, y - 6, 8, 8); piece(3, x, y - 6, w, 8); piece(8, x + w - 2, y - 6, 8, 8); piece(6, x + w - 2, y, 8, h); piece(9, x + w - 2, y + h - 2, 8, 8); piece(4, x, y + h - 2, w, 8); piece(10, x - 6, y + h - 2, 8, 8); piece(5, x - 6, y, 8, h); }
        SDL_SetRenderDrawColor(a.ren, c.r, c.g, c.b, c.a); SDL_RenderFillRect(a.ren, &r);
    }
    static void discBackground(App& a) { if (a.dcEditorFiles.tex && !a.dcEditorFiles.fr.empty()) SDL_RenderCopy(a.ren, a.dcEditorFiles.tex, &a.dcEditorFiles.fr[0], nullptr); else { SDL_SetRenderDrawColor(a.ren, 214, 214, 214, 255); SDL_RenderClear(a.ren); } }
    void drawDiscList(App& a, const Pen& p) const {
        discBackground(a); p.text(prompt(action), 320, 52, 24, {0, 0, 0, 255}, 600); discWindow(a, {40, 92, 560, 260}, {8, 8, 128, 255});
        for (int r = 0; r < Slot::kSlots; ++r) {
            const SDL_Rect at = rowRect(Disc, r); if (r == row) p.fill(at, {8, 128, 8, 255}); const Slot* saved = a.gbaSlot(r); const float mid = (float)at.y + 31;
            p.text("Character " + std::to_string(r + 1), 52, mid - (saved && !saved->name.empty() ? 13.0f : 0.0f), 24, {230, 230, 230, 255}, 220, 1); if (!saved) continue;
            p.text(saved->name, 52, mid + 13, 24, {230, 230, 230, 255}, 220, 1); for (int k = 0; k < Slot::kFrames; ++k) picture(p, *saved, saved->pixels[(size_t)k], {300 + 74 * k, at.y + 7, 48, 48});
        }
        if (a.dcEditorFiles.fr.size() > 2) { SDL_SetTextureColorMod(a.dcEditorFiles.tex, 203, 203, 203); const SDL_Rect src{a.dcEditorFiles.fr[2].x, a.dcEditorFiles.fr[2].y, 128, 91}; const SDL_FRect d{494, 370, 112, 89}; SDL_RenderCopyF(a.ren, a.dcEditorFiles.tex, &src, &d); SDL_SetTextureColorMod(a.dcEditorFiles.tex, 255, 255, 255); }
    }
    void drawDiscQuestion(App& a, const Pen& p) const {
        p.fill({154, 160, 344, 96}, kWhite); const auto text = questionLines(); for (size_t i = 0; i < text.size(); ++i) p.text(text[i], 326, 208 + 27.0f * ((float)i - 0.5f * (float)(text.size() - 1)), 24, {8, 8, 132, 255}, 336);
        const Sheet& sh = a.dcEditor; SDL_SetTextureColorMod(sh.tex, 203, 203, 203); const SDL_Rect src{sh.fr[5].x, sh.fr[5].y, 112, 63}; const SDL_FRect d{388, 266, 111, 61}; SDL_RenderCopyF(a.ren, sh.tex, &src, &d); SDL_SetTextureColorMod(sh.tex, 255, 255, 255);
    }
    void drawKeys(const Pen& p, float px, SDL_Color ink) const { for (int r = 1; r < 6; ++r) for (int c = 0; c < (wideRow(r) ? 14 : 16); ++c) { const SDL_Rect k = keyRect(p.s, r, c); p.text(std::string(1, keys(keyPage, r)[c]), (float)k.x + (float)k.w * 0.5f, (float)k.y + (float)k.h * 0.5f, px, ink); } }
    void drawName(const Pen& p, const SDL_Rect& field, float px, SDL_Color ink, SDL_Color mark) const {   // the text with its cursor
        const float room = (float)field.w - 12, fit = std::min(1.0f, room / std::max(1.0f, p.width(name, px) + px * 0.5f)), left = (float)field.x + 6, high = (float)field.y + (float)field.h * 0.5f;
        if (cursor < kNameLength) p.fill(left + p.width(name.substr(0, (size_t)cursor), px) * fit, (float)field.y + 2, px * 0.5f * fit, (float)field.h - 4, mark);
        p.text(name, left, high, px, ink, std::max(1.0f, p.width(name, px) * fit), 1);
    }
    void drawDiscName(App& a, const Pen& p) const {
        discBackground(a); p.text("Please enter the name of the", 320, 108, 24, {0, 0, 0, 255}); p.text("character that you wish to save.", 320, 136, 24, {0, 0, 0, 255});
        const SDL_Rect field{194, 186, 12 * kNameLength + 12, 28}; p.fill(field, {8, 8, 128, 255}); drawName(p, field, 24, {230, 230, 230, 255}, {32, 128, 32, 255});
        const Sheet& kb = a.dcEditorKeyboard; const SDL_Rect on = keyRect(Disc, keyRow, keyCol); const bool art = kb.tex && kb.fr.size() >= 5; constexpr float grow = 458.0f / 456.0f;
        if (art) { const SDL_FRect bed{28, 282, 512 * grow, 256 * grow}; SDL_RenderCopyF(a.ren, kb.tex, &kb.fr[0], &bed); }
        p.fill(on, {32, 128, 32, 255});
        if (art) {
            { SDL_Rect src = kb.fr[1]; src.x += 342; src.w = 114; const SDL_FRect d{28 + 342 * grow, 282, 114 * grow, 32}; SDL_RenderCopyF(a.ren, kb.tex, &src, &d); }   // the arrows and Back Space; the phrase keys before them have no use here
            { const SDL_Rect d{431, 316, kb.fr[2].w, kb.fr[2].h}; SDL_RenderCopy(a.ren, kb.tex, &kb.fr[2], &d); }
            { SDL_Rect top = kb.fr[3]; top.h = 32; SDL_Rect bottom = top; bottom.y += 32; const SDL_Rect d1{430, 406, top.w, 32}, d2{430, 438, top.w, 32}; SDL_RenderCopy(a.ren, kb.tex, &top, &d1); SDL_RenderCopy(a.ren, kb.tex, &bottom, &d2); }
            SDL_SetTextureColorMod(kb.tex, 216, 216, 216); { const SDL_FRect d{494, 324, 122, 131}; SDL_RenderCopyF(a.ren, kb.tex, &kb.fr[4], &d); } SDL_SetTextureColorMod(kb.tex, 255, 255, 255);
        }
        drawKeys(p, 24, {8, 8, 128, 255});
    }

    // the mobile look: frames, plates, arrows and background of the iPhone game, or of the iPad game on the tablet layout
    void backArrow(App& a) const { if (skin(a) == Phone) a.retQuad(0x18, 0, 0, 556); else if (a.ssArrows.tex && !a.ssArrows.sz.empty()) { const int w = a.ssArrows.sz[0].x - 2, h = a.ssArrows.sz[0].y - 2; a.rtex(a.ssArrows, 0, 0, (float)(GH - h), w, h); } }
    void drawMobileEdit(App& a, const Pen& p) const {
        static constexpr const char* const names[Tools] = {"File", "Write", "Color", "Animation", "Copy"}; const Layout& l = layout(p.s);
        for (int t = 0; t < Tools; ++t) p.plate(toolRect(p.s, t), t == tool ? 3 : 2, names[t], kWhite);
        drawCanvas(p); const bool own = tool != File && tool != Animation;
        p.plate(boxRect(p.s), 5, boxName(), kInk); if (own) p.plate(forwardRect(p.s), 2, "Next Box", kWhite, 26);
        p.rim(l.preview, 4, kInk); picture(p, slot, slot.pixels[(size_t)current()], l.preview); arrowLeft(p, 764, 290, 14); p.text("Walk direction", 784, 290, 24, kInk, 150, 1);
        p.plate({760, 306, 172, 60}, 5, "Color", kInk); drawColors(p, 30);
        if (tool == Copy) { p.rim(l.copy, 4, kInk); picture(p, slot, clip, l.copy); p.text("Copied box", (float)l.copy.x + (float)l.copy.w * 0.5f, (float)(l.copy.y - 22), 24, kInk, 170); }
        if (tool == Animation) p.text("Automatic Play", 488, 606, 32, kInk);
        for (int k = 0; k < (tool == File ? 4 : 2); ++k) if (const std::string t = label(k); !t.empty()) p.plate(buttonRect(p.s, k), tool == Write && k == (eraser ? BtnB : BtnA) ? 3 : 5, t, tool == Write && k == (eraser ? BtnB : BtnA) ? kWhite : kInk);
        backArrow(a);
    }
    void drawMobileList(App& a, const Pen& p) const {
        p.text(prompt(action), 480, 46, 38, kInk);
        for (int r = 0; r < Slot::kSlots; ++r) {
            const SDL_Rect at = rowRect(p.s, r); const Slot* saved = a.gbaSlot(r); p.rim({at.x + 4, at.y + 4, at.w - 8, at.h - 8}, r == row ? 6 : 4, r == row ? SDL_Color{238, 156, 17, 255} : kInk); p.fill({at.x + 4, at.y + 4, at.w - 8, at.h - 8}, kWhite);
            p.plate({at.x + 14, at.y + 23, 172, 60}, r == row ? 3 : 2, "Character " + std::to_string(r + 1), kWhite, 26); if (!saved) continue;
            p.text(saved->name, (float)at.x + 210, (float)at.y + 53, 32, kInk, 250, 1); for (int k = 0; k < Slot::kFrames; ++k) picture(p, *saved, saved->pixels[(size_t)k], {at.x + 480 + 98 * k, at.y + 13, 80, 80});
        }
        backArrow(a);
    }
    void drawMobileQuestion(const Pen& p) const {
        p.dim(); p.frame(0, 480, 300, 640, 344); const auto text = questionLines(); for (size_t i = 0; i < text.size(); ++i) p.text(text[i], 480, 250 + 44.0f * ((float)i - 0.5f * (float)(text.size() - 1)), 36, kInk, 560);
        p.plate(yesRect(p.s, true), 3, "Yes", kWhite); p.plate(yesRect(p.s, false), 2, "No", kWhite);
    }
    void drawMobileName(App& a, const Pen& p) const {
        p.text("Please enter the name of the", 480, 40, 36, kInk); p.text("character that you wish to save.", 480, 82, 36, kInk); const SDL_Rect field{160, 130, 32 * kNameLength, 54}; p.rim(field, 4, kInk); p.fill(field, kWhite); drawName(p, field, 40, kInk, {238, 156, 17, 255});
        for (int r = 0; r < 6; ++r) for (int c = r == 0 ? 12 : 0; c < (wideRow(r) ? 15 : 16); ++c) {
            const SDL_Rect k = keyRect(p.s, r, c); const bool on = r == keyRow && c == keyCol; p.fill(k, kInk); p.fill({k.x + 2, k.y + 2, k.w - 4, k.h - 4}, on ? SDL_Color{238, 156, 17, 255} : kWhite);
            if (const char* t = r == 0 ? (c == 12 ? "<" : c == 13 ? ">" : "Back Space") : wideRow(r) && c >= 14 ? (r == 1 ? "Delete" : r == 4 ? "Space" : "Enter") : nullptr) p.text(t, (float)k.x + (float)k.w * 0.5f, (float)k.y + (float)k.h * 0.5f, r == 0 && c < 14 ? 36.0f : 28.0f, kInk, (float)k.w - 8); }
        drawKeys(p, 38, kInk); p.plate(shiftRect(), 2, "Symbols", kWhite); backArrow(a);
    }
    void draw(App& a, float) override {
        const Skin s = skin(a); const Pen p{a, s, s == Tablet ? kTabletX : 0, s == Tablet ? kTabletY : 0};
        if (s == Disc) {
            SDL_RenderSetLogicalSize(a.ren, 640, 480); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
            const bool list = page == List || (page == Ask && (question == AskDelete || question == AskOverwrite));
            if (page == Name) drawDiscName(a, p); else if (list) drawDiscList(a, p); else drawDiscEdit(a, p);
            if (page == Ask) drawDiscQuestion(a, p);
            if (paused) { SDL_RenderSetLogicalSize(a.ren, GW, GH); a.drawDcPause(1.1f, -1.0f, pauseQuit); SDL_RenderSetLogicalSize(a.ren, 640, 480); }
            return; }
        if (s == Phone) { a.retBegin(); a.retTiles(0x1a, 8, 0, 0); }
        else {
            SDL_RenderSetLogicalSize(a.ren, GW, GH); SDL_SetRenderDrawColor(a.ren, 250, 246, 150, 255); SDL_RenderClear(a.ren); if (a.opBg.tex) OptionsMode::background(a);
            if (a.opHdr.tex) { a.rtex(a.opHdr, 0, 208, 40, a.opHdr.fr[0].w, a.opHdr.fr[0].h); const SDL_Rect word{320, 43, 192, 32}; SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255); SDL_RenderFillRect(a.ren, &word); }   // the title bar with this screen's name over the word "Options"
            p.text("Character Edit", 416.0f - (float)p.ox, 58.0f - (float)p.oy, 28, kInk);
        }
        const bool list = page == List || (page == Ask && (question == AskDelete || question == AskOverwrite));
        if (page == Name) drawMobileName(a, p); else if (list) drawMobileList(a, p); else drawMobileEdit(a, p);
        if (page == Ask) drawMobileQuestion(p);
        if (paused) { p.dim(); if (s == Phone) a.retPauseBanner(359, !pauseQuit); else a.drawIpadPauseBanner(!pauseQuit); }
    }
};
