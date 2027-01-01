// Character Edit ("Let's create a character" of the GBA game), included by main.cpp.
// Behaviour from the ROM: main loop 0x08014240 (SELECT steps File, Write, Color, Animation, Copy), Write 0x0801527C, Color 0x080155D8, Animation 0x080157B8 (a box every 8 frames),
// Copy 0x080157F4, File 0x080151F8, create new 0x08014800, paste 0x08014974, file list 0x0801D4A0; the default colours are the 16 words at 0x081F9BC0. Key repeat: 15 frames, then every 7 (measured).
// The four boxes are the walk of a character that faces left. The GBA's own pictures are not used: the Dreamcast look draws it with the disc's Puzzle Edit screen, the mobile look with
// the frames, plates and arrows of the iPhone or iPad game. Unlike the GBA there are four action buttons, as in Puzzle Edit, so L and R step the tools and X / Y take the GBA's L (next box) and R (next colour).
struct GbaCharEditMode : Screen {
    int music() override { return gApp && !gApp->gbaBank.data.empty() ? App::kGbaSong + 12 : 0; }   // the ROM's own tune for it (0x08014620)
    using Slot = ccr::GbaCharSlot;
    enum Tool { File, Write, Color, Animation, Copy, Tools };
    enum Page { Edit, List, Ask, Name, Download };
    enum Action { Load, Save, Delete };
    enum Question { AskNew, AskPaste, AskDelete, AskOverwrite };
    enum Button { BtnA, BtnB, BtnX, BtnY };
    enum Hit { HitNone, HitExit, HitTool, HitButton = HitTool + Tools, HitBox = HitButton + 4, HitColor, HitBar, HitRow = HitBar + 3, HitYes = HitRow + Slot::kSlots, HitNo, HitBack };
    static constexpr int kNameLength = 20, kRepeatDelay = 15, kRepeatEvery = 7, kAnimationTicks = 8;

    Slot slot; std::array<uint8_t, Slot::kSize * Slot::kSize> clip{};
    int cx = 0, cy = 0, box = 0, color = 1, channel = 0, tool = Write, shownBox = 0, animationTicks = 0;
    Page page = Edit; int action = Load, question = AskNew, row = 0;
    std::optional<Slot> incoming; int original = 0;   // the Download corner: the picked character on its way to a file, and the marked button (row * 2 + cats)
    std::string name; int cursor = 0, keyRow = 1, keyCol = 0, keyPage = 0;
    bool paused = false, pauseQuit = false, leave = false, painting = false, eraser = false, pencil = true; int dragBar = -1;   // pencil: shown while buttons or keys move the cursor, not under a finger or the mouse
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
    bool hasDownloads(App& a) const { return action == Load && !incoming && a.downloadCharacters().size() == 6; }
    void openDownloads(App& a) { if (!hasDownloads(a)) return; if (!a.downloadCornerOpen()) { a.playSfx(0x13); return; } page = Download; release(); a.playSfx(2); }
    void pickOriginal(App& a) { const auto& all = a.downloadCharacters(); if (original >= (int)all.size()) return; incoming = all[(size_t)original]; row = row / 2 * 2 + original % 2; openList(a, Save); }   // starts on a file of its kind
    void keepOriginal(App& a) {   // straight into the file under its own name, as on the GBA, and back to the corner; the drawing in the editor stays
        if (!a.saveGbaSlot(row, *incoming)) { page = List; a.playSfx(0x13); return; }
        incoming.reset(); action = Load; page = Download; a.playSfx(2); leave = fromHelp;
    }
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
        else if (incoming) keepOriginal(a);
        else openName(a);
    }
    void pickRow(App& a) {
        const Slot* saved = a.gbaSlot(row);
        if (action == Save) { if (saved) ask(a, AskOverwrite); else if (incoming) keepOriginal(a); else { a.playSfx(2); openName(a); } return; }
        if (!saved) { a.playSfx(0x13); return; }
        if (action == Delete) { ask(a, AskDelete); return; }
        slot = *saved; page = Edit; a.playSfx(2);
    }
    void openName(App&) {
        name = slot.name; cursor = (int)name.size(); keyRow = 1; keyCol = keyPage = 0; page = Name;
        SDL_StartTextInput();
    }
    void closeName(Page to) { page = to; SDL_StopTextInput(); }
    virtual std::string nameLine(int k) const { return k ? "character that you wish to save." : "Please enter the name of the"; }
    virtual void save(App& a) {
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
    virtual void back(App& a) {
        if (paused) { paused = pauseQuit = false; a.playSfx(2); return; }
        if (page == Name) { closeName(List); a.playSfx(3); } else if (page == Ask) answer(a, false); else if (page == Download) { page = List; a.playSfx(3); } else if (page == List && incoming) { incoming.reset(); action = Load; page = Download; a.playSfx(3); leave = fromHelp; } else if (page == List) { page = Edit; a.playSfx(3); }
        else { paused = true; pauseQuit = false; release(); a.playSfx(4); }
    }
    virtual void quit(App& a) { a.playSfx(2); paused = false; leave = true; }
    void direction(App& a, int dx, int dy, bool down) {
        if (!down) { if (dx && heldX == dx) heldX = 0; if (dy && heldY == dy) heldY = 0; heldTicks = 0; return; }
        if (dx) heldX = dx; if (dy) heldY = dy; heldTicks = 0; step(a, dx, dy);
    }
    virtual void step(App& a, int dx, int dy) {
        pencil = true;
        if (paused) { if (dx) { pauseQuit = dx > 0; a.playSfx(0); } return; }
        if (page == Name) { moveKey(a, dx, dy); return; }
        if (page == List) { if (dy) { row = (row + dy + Slot::kSlots) % Slot::kSlots; a.playSfx(0); } return; }
        if (page == Download) { original = dx ? original ^ 1 : (original + 2 * dy + 6) % 6; a.playSfx(0); return; }
        if (page != Edit) return;
        if (tool == Write) move(a, dx, dy);
        else if (tool == Color) { if (dx) { channel = (channel + dx + 3) % 3; a.playSfx(0); } else changeChannel(a, -dy); }
    }
    virtual void button(App& a, int which) {   // A, B, X, Y on a controller or their keys
        if (paused) { if (which == BtnA) { if (pauseQuit) quit(a); else back(a); } else if (which == BtnB) back(a); return; }
        if (page == Name) { if (which == BtnA) typeKey(a); else if (which == BtnB) back(a); else if (which == BtnX) backSpace(a); return; }
        if (page == Ask) { if (which == BtnA) answer(a, true); else if (which == BtnB) answer(a, false); return; }
        if (page == List) { if (which == BtnA) pickRow(a); else if (which == BtnB) back(a); else if (which == BtnX) openDownloads(a); return; }
        if (page == Download) { if (which == BtnA) pickOriginal(a); else if (which == BtnB) back(a); return; }
        pencil = true; heldTicks = 0; if (which == BtnA) heldA = true; if (which == BtnB) heldB = true; press(a, which, false);
    }
    virtual void start(App& a) {
        if (paused) { back(a); return; }
        if (page == Name) save(a); else if (page == List) pickRow(a); else if (page == Download) pickOriginal(a); else if (page == Edit) back(a);
    }
    virtual void shoulder(App& a, int by) { if (paused) return; if (page == Name) { keyPage ^= 1; a.playSfx(0); } else if (page == Edit) stepTool(a, by); }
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
    bool fromHelp = false;   // opened by a button of the GBA home page's Download corner: only to choose a file for the character
    const char* home = "OPTIONS";   // the screen it was opened from: the Costumes page or settings, or the main menu ("MENU")
    const char* next() override { return std::exchange(leave, false) ? home : nullptr; }

    // ---- layout: the same parts in three canvases
    enum Skin { Disc, Phone, Tablet };
    static Skin skin(App& a) { if (a.retReady() && a.ret(0x83)) return Phone; return a.dcLook && a.dcEditor.tex && a.dcEditor.fr.size() >= 6 ? Disc : Tablet; }
    static constexpr int kTabletX = 32, kTabletY = 98;   // the 960 x 640 layout on the 1024 x 768 screen, under its title bar
    struct Layout { SDL_Point canvas; int cell; SDL_Rect preview, bars[3], copy; };
    static const Layout& layout(Skin s) {
        static constexpr Layout disc{{122, 12}, 23, {546, 92, 64, 64}, {{533, 288, 30, 92}, {563, 288, 30, 92}, {593, 288, 30, 92}}, {29, 372, 64, 64}};   // the places of the GBA's screen
        static constexpr Layout mobile{{232, 16}, 32, {782, 140, 128, 128}, {{776, 372, 44, 186}, {824, 372, 44, 186}, {872, 372, 44, 186}}, {58, 400, 96, 96}};
        return s == Disc ? disc : mobile;
    }
    static SDL_Rect toolRect(Skin s, int t) { return s == Disc ? SDL_Rect{9, 165 + 35 * t, 92, 34} : SDL_Rect{20, 12 + 66 * t, 172, 60}; }
    static constexpr SDL_Rect kDiscStart{6, 3, 98, 78}, kDiscShoulder{6, 82, 98, 78};   // the two boxes over the tools, from the disc's Puzzle Edit
    static SDL_Rect buttonRect(Skin s, int k) { static constexpr int x[5] = {8, 196, 340, 466, 600}; return s == Disc ? SDL_Rect{x[k], 434, x[k + 1] - x[k] - 2, 42} : SDL_Rect{102 + 170 * k, 576, 168, 60}; }
    SDL_Rect discButton(int k) const { return tool == File ? buttonRect(Disc, k) : SDL_Rect{k == BtnB ? 122 : 288, 434, 160, 42}; }   // the GBA has B before A
    static SDL_Rect boxRect(Skin s) { return s == Disc ? SDL_Rect{502, 10, 104, 32} : SDL_Rect{760, 10, 172, 60}; }
    static SDL_Rect forwardRect(Skin s) { return s == Disc ? SDL_Rect{503, 48, 133, 36} : SDL_Rect{760, 72, 172, 60}; }
    static SDL_Rect changeRect(Skin s) { return s == Disc ? SDL_Rect{503, 230, 133, 48} : SDL_Rect{0, 0, 0, 0}; }   // Next Color; the mobile looks pick a color in the strip
    static SDL_Rect rowRect(Skin s, int r) { return s == Disc ? SDL_Rect{26, 54 + 46 * r, 588, 46} : SDL_Rect{44, 82 + 58 * r, 872, 58}; }
    static constexpr SDL_Rect kDiscYesNo{388, 266, 111, 61};   // the disc's box with both answers, under its question
    static SDL_Rect yesRect(Skin s, bool yes) { return s == Disc ? SDL_Rect{kDiscYesNo.x, kDiscYesNo.y + (yes ? 0 : 31), kDiscYesNo.w, yes ? 31 : 30} : SDL_Rect{yes ? 292 : 496, 360, 172, 60}; }
    static SDL_Rect keyRect(Skin s, int r, int c) { const int w = s == Disc ? 35 : 54, h = s == Disc ? 42 : 56, x = s == Disc ? 40 : 48, y = s == Disc ? 164 : 212; return {x + w * c, y + h * r, wideRow(r) && c >= 14 ? 2 * w : w, h}; }
    static SDL_Rect downloadRect(bool open = true) { return open ? SDL_Rect{600, 566, 332, 60} : SDL_Rect{372, 566, 560, 60}; }   // the mobile looks' way into the Download corner, under the files to load
    static SDL_Rect originalRect(Skin s, int n) { return s == Disc ? SDL_Rect{n % 2 ? 462 : 306, 172 + 76 * (n / 2), 84, 38} : SDL_Rect{n % 2 ? 736 : 476, 206 + 116 * (n / 2), 172, 60}; }   // Mice, Cats
    static SDL_Rect originalPicture(Skin s, int n) { const SDL_Rect r = originalRect(s, n); return s == Disc ? SDL_Rect{r.x - 58, r.y - 5, 48, 48} : SDL_Rect{r.x - 80, r.y - 2, 64, 64}; }
    static constexpr SDL_Rect kDiscBar{120, 434, 400, 40};   // the disc's line "Select | Enter | Previous", and where its parts begin
    static constexpr int kBarEnter = 145, kBarBack = 273, kBarLeft = 6;   // kBarLeft: its place with the Download corner beside it
    static SDL_Rect backRect(Skin s) { return s == Disc ? kDiscBar : s == Tablet ? SDL_Rect{-kTabletX, GH - 84 - kTabletY, 84, 84} : SDL_Rect{0, 554, 96, 86}; }   // file list and keyboard: the line at the bottom, or the red arrow, which backArrow() draws in the corner of the whole screen
    const char* label(int button) const {
        static constexpr const char* const text[Tools][4] = {{"Create\nNew", "Delete", "Load", "Save"}, {"Write", "Delete", "", ""}, {"Increase", "Decrease", "", ""}, {"", "", "", ""}, {"Paste\nBox", "Copy\nBox", "", ""}};
        return text[tool][button];
    }
    bool toCanvas(App& a, const SDL_Event& e, Skin s, int& x, int& y) {
        if (s == Phone) return a.retPoint(e, x, y);
        float lx = 0, ly = 0; const bool motion = e.type == SDL_MOUSEMOTION; if (s == Disc) SDL_RenderSetLogicalSize(a.ren, 640, 480); else SDL_RenderSetLogicalSize(a.ren, GW, GH);
        ccrWindowToLogical(a.ren, motion ? e.motion.x : e.button.x, motion ? e.motion.y : e.button.y, &lx, &ly); x = (int)std::floor(lx) - (s == Tablet ? kTabletX : 0); y = (int)std::floor(ly) - (s == Tablet ? kTabletY : 0); return true;
    }
    virtual void pointer(App& a, const SDL_Event& e, bool down) {
        if (down && ccrIsTouchMouse(e)) pencil = false;   // nor the hand
        const Skin s = skin(a); int x = 0, y = 0; if (!toCanvas(a, e, s, x, y)) return; const SDL_Point at{x, y}; const Layout& l = layout(s);
        auto in = [&](const SDL_Rect& r) { return r.w > 0 && SDL_PointInRect(&at, &r); };
        if (paused) { if (!down) return; const int mid = s == Disc ? 320 : 480, top = s == Disc ? 190 : s == Phone ? 284 : 215, high = s == Disc ? 82 : s == Phone ? 146 : 100;   // PuzzleMode's areas; the phone's begin at 296, 12 below the top of the drawn buttons, so from there
            if (y < top || y >= top + high) return; if (x < mid - (s == Disc ? 26 : 40)) { pauseQuit = false; back(a); } else if (x >= mid + (s == Disc ? 26 : 40)) quit(a); return; }
        if (page == Ask) { if (down) { if (in(yesRect(s, true))) answer(a, true); else if (in(yesRect(s, false))) answer(a, false); } return; }
        if (page == Download) {
            if (!down) return; if (in(backRect(s))) { if (s != Disc || x >= kDiscBar.x + kBarBack) back(a); else if (x >= kDiscBar.x + kBarEnter) pickOriginal(a); return; }
            for (int n = 0; n < 6; ++n) if (in(originalRect(s, n)) || in(originalPicture(s, n))) { original = n; pickOriginal(a); return; }
            return; }
        if (page == List) {
            if (!down) return; if (s != Disc && hasDownloads(a) && in(downloadRect(a.downloadCornerOpen()))) { openDownloads(a); return; }
            if (s == Disc && hasDownloads(a) && y >= 434 && y < 476) { if (x >= 412) openDownloads(a); else if (x >= kBarLeft + kBarBack) back(a); else if (x >= kBarLeft + kBarEnter) pickRow(a); return; }   // the longer line at the bottom
            if (in(backRect(s))) { if (s != Disc || x >= kDiscBar.x + kBarBack) back(a); else if (x >= kDiscBar.x + kBarEnter) pickRow(a); return; }
            for (int r = 0; r < Slot::kSlots; ++r) if (in(rowRect(s, r))) { row = r; pickRow(a); return; }
            return; }
        if (page == Name) {
            if (!down) return;
            for (int r = 0; r < 6; ++r) for (int c = r == 0 ? 12 : 0; c < (wideRow(r) ? 15 : 16); ++c) if (in(keyRect(s, r, c))) { keyRow = r; keyCol = c; typeKey(a); return; }
            if (s != Disc) { if (in(backRect(s))) back(a); else if (in(shiftRect())) { keyPage ^= 1; a.playSfx(0); } return; }
            if (y >= 434 && y < 476) { if (x < 110) typeKey(a); else if (x < 217) backSpace(a); else if (x < 346) save(a); else if (x < 490) back(a); else { keyPage ^= 1; a.playSfx(0); } }   // the line at the bottom
            return; }
        const int size = l.cell * Slot::kSize;
        if (dragBar >= 0 || down) for (int k = 0; k < 3; ++k) {
            SDL_Rect r = l.bars[k]; r.y -= 8; r.h += 40; if (dragBar >= 0 ? dragBar != k : !in(r)) continue;
            if (down) { if (tool != Color) setTool(a, Color); dragBar = k; channel = k; } setChannel(k, (int)std::lround((float)(l.bars[k].y + l.bars[k].h - y) * 31.0f / (float)l.bars[k].h)); if (down) a.playSfx(1); return; }
        if (x >= l.canvas.x && y >= l.canvas.y && x < l.canvas.x + size && y < l.canvas.y + size) {
            if (tool != Write) { if (down) setTool(a, Write); return; }
            const int nx = (x - l.canvas.x) / l.cell, ny = (y - l.canvas.y) / l.cell; const bool changed = down || nx != cx || ny != cy; cx = nx; cy = ny; painting = true; pencil = false; if (changed) paint(a, eraser, true); return; }
        if (!down) return;
        if (x >= l.canvas.x && x < l.canvas.x + size && y >= l.canvas.y + size && y < l.canvas.y + size + l.cell + 6) { color = (x - l.canvas.x) / l.cell; eraser = false; a.playSfx(0); return; }
        if (s == Disc ? in(kDiscStart) : in(backRect(s))) { back(a); return; }
        if (s == Disc && in(kDiscShoulder)) { stepTool(a, x < kDiscShoulder.x + kDiscShoulder.w / 2 ? -1 : 1); return; }
        for (int t = 0; t < Tools; ++t) if (in(toolRect(s, t))) { if (t != tool) setTool(a, t); return; }
        if (in(changeRect(s)) && (tool == Write || tool == Color)) { nextColor(a); return; }
        if (tool != File && tool != Animation && (in(boxRect(s)) || in(forwardRect(s)) || in(l.preview))) { nextBox(a); return; }
        for (int k = 0; k < 4; ++k) if (label(k)[0] && in(s == Disc ? discButton(k) : buttonRect(s, k))) { press(a, k, true); return; }
    }
    virtual std::string otherKeys(App&) const { return keyPage ? "Numbers" : "Symbols"; }   // the page the switch leads to
    static SDL_Rect shiftRect() { return {760, 566, 172, 60}; }

    // ---- drawing
    static SDL_Color rgb(uint16_t c) { return {(Uint8)((c & 31) * 255 / 31), (Uint8)((c >> 5 & 31) * 255 / 31), (Uint8)((c >> 10 & 31) * 255 / 31), 255}; }
    static constexpr SDL_Color kInk{33, 32, 110, 255}, kWhite{255, 255, 255, 255}, kRed{255, 41, 8, 255}, kGrid{255, 98, 98, 255};
    struct Pen {   // draws in the layout's coordinates on any of the canvases
        App& a; Skin s; int ox, oy;
        void fill(float x, float y, float w, float h, SDL_Color c) const {   // edges on whole screen pixels, so that neighbours meet at every window size
            float sx = 1, sy = 1; SDL_RenderGetScale(a.ren, &sx, &sy); const float l = std::round((x + (float)ox) * sx), t = std::round((y + (float)oy) * sy), wide = std::max(1.0f, std::round((x + w + (float)ox) * sx) - l), high = std::max(1.0f, std::round((y + h + (float)oy) * sy) - t);
            const SDL_FRect d{(l + 0.02f) / sx, (t + 0.02f) / sy, (wide + 0.02f) / sx, (high + 0.02f) / sy}; SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, c.r, c.g, c.b, c.a); SDL_RenderFillRectF(a.ren, &d); }
        void round(const SDL_FRect& r, float radius, SDL_Color c) const {   // a box with round corners and a soft edge
            constexpr int n = 8, all = 4 * (n + 1); float sx = 1, sy = 1; SDL_RenderGetScale(a.ren, &sx, &sy); SDL_Color clear = c; clear.a = 0; SDL_Vertex v[1 + 2 * all]; int index[9 * all]; const float x = r.x + (float)ox, y = r.y + (float)oy; v[0] = {{x + r.w * 0.5f, y + r.h * 0.5f}, c, {}};
            for (int k = 0; k < all; ++k) { const int q = k / (n + 1); const float at = ((float)q + (float)(k % (n + 1)) / n) * 1.5707963f, u = std::cos(at), w = std::sin(at), mx = q == 0 || q == 3 ? x + r.w - radius : x + radius, my = q < 2 ? y + r.h - radius : y + radius;
                v[1 + k] = {{mx + u * (radius - 0.5f / sx), my + w * (radius - 0.5f / sy)}, c, {}}; v[1 + all + k] = {{mx + u * (radius + 0.5f / sx), my + w * (radius + 0.5f / sy)}, clear, {}};
                const int next = (k + 1) % all, i[9] = {0, 1 + k, 1 + next, 1 + k, 1 + all + k, 1 + all + next, 1 + k, 1 + all + next, 1 + next}; std::copy(i, i + 9, index + 9 * k); }
            SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_RenderGeometry(a.ren, nullptr, v, 1 + 2 * all, index, 9 * all);
        }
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
            const float em = (float)sheet->box[91].y; float w = 0; for (size_t i = 0; i < t.size(); ++i) { const uint8_t c = (uint8_t)t[i]; if (c >= 0x81 && c <= 0x9f && i + 1 < t.size()) { w += em * 0.8f; ++i; } else w += (float)adv[c]; } return w * px / em;
        }
        void dim() const {   // the whole window, with the sides of a wide one
            int w = 0, h = 0; SDL_RenderGetLogicalSize(a.ren, &w, &h); SDL_RenderSetLogicalSize(a.ren, 0, 0); SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_BLEND); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 0xc0); SDL_RenderFillRect(a.ren, nullptr); SDL_RenderSetLogicalSize(a.ren, w, h);
        }
        void lines(const std::string& t, float x, float y, float px, SDL_Color c, float maxW = 900) const { const size_t cut = t.find('\n'); if (cut == std::string::npos) { text(t, x, y, px, c, maxW); return; } text(t.substr(0, cut), x, y - px * 0.48f, px, c, maxW); text(t.substr(cut + 1), x, y + px * 0.48f, px, c, maxW); }
        void frame(int id, int x, int y, int w, int h) const { if (s == Phone) a.retFrame(id, x + ox, y + oy, w, h, 255); else a.hdFrame(id, x + ox, y + oy, w, h, 255); }
        void plate(const SDL_Rect& r, int id, const std::string& t, SDL_Color c, float px = 30) const { frame(id, r.x + r.w / 2, r.y + r.h / 2, r.w, 0); std::string one = t; std::replace(one.begin(), one.end(), '\n', ' '); text(one, (float)r.x + (float)r.w * 0.5f, (float)r.y + (float)r.h * 0.5f, px, c, (float)r.w - 30); }   // 2 purple, 3 orange, 5 white
    };
    static void picture(const Pen& p, const Slot& of, const std::array<uint8_t, Slot::kSize * Slot::kSize>& px, const SDL_Rect& r, bool clear = false) {   // a box, over colour 0 as on the GBA; its file list shows it clear
        if (!clear) p.fill(r, rgb(of.palette[0])); const float k = (float)r.w / (float)Slot::kSize;
        for (int y = 0; y < Slot::kSize; ++y) for (int x = 0; x < Slot::kSize;) { const int c = px[(size_t)(y * Slot::kSize + x)]; int n = 1; while (x + n < Slot::kSize && px[(size_t)(y * Slot::kSize + x + n)] == c) ++n; if (c) p.fill((float)r.x + (float)x * k, (float)r.y + (float)y * k, (float)n * k, k, rgb(of.palette[(size_t)c])); x += n; }
    }
    void drawCanvas(const Pen& p) const {
        const Layout& l = layout(p.s); const int c = l.cell, n = Slot::kSize, size = c * n, u = std::max(1, c / 4); const SDL_Rect all{l.canvas.x, l.canvas.y, size, size + c};
        p.rim({all.x - 5, all.y - 5, all.w + 10, all.h + 10}, p.s == Disc ? 2 : 4, kInk); p.rim(all, 5, kWhite); p.fill({all.x, all.y, size, size}, rgb(slot.palette[0]));
        float sx = 1, sy = 1; SDL_RenderGetScale(p.a.ren, &sx, &sy); const float line = std::max(1.0f, std::floor(sx)) / sx;   // every grid line has the same whole number of screen pixels
        auto grid = [&](float x, float y, float w, float h) { p.fill(std::round((x + (float)p.ox) * sx) / sx - (float)p.ox, std::round((y + (float)p.oy) * sy) / sy - (float)p.oy, w, h, kGrid); };
        for (int k = 0; k <= n; ++k) { grid((float)(all.x + k * c), (float)all.y, line, (float)size); grid((float)all.x, (float)(all.y + k * c), (float)size, line); }
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) { const int at = slot.pixel(current(), x, y); const SDL_Rect r{all.x + x * c, all.y + y * c, c, c}; if (at) p.fill(r, rgb(slot.palette[(size_t)at])); else p.fill({r.x + (c - u) / 2, r.y + (c - u) / 2, u, u}, kGrid); }
        for (int k = 0; k < Slot::kColors; ++k) p.fill({all.x + k * c, all.y + size, c, c}, rgb(slot.palette[(size_t)k]));
        p.fill({all.x + (c - u) / 2, all.y + size + (c - u) / 2, u, u}, kGrid);   // color 0, see-through, has the canvas's dot
        p.rim({all.x + color * c + 2, all.y + size + 2, c - 4, c - 4}, 2, kRed);
        if (tool == Write) { const SDL_Rect r{all.x + cx * c, all.y + cy * c, c, c}; p.rim(r, 2, kWhite); p.rim({r.x + 2, r.y + 2, r.w - 4, r.h - 4}, 2, kInk); if (pencil) drawPencil(p, (float)r.x + (float)c * 0.5f, (float)r.y + (float)c * 0.5f, (float)c * 1.3f); }
    }
    static void drawPencil(const Pen& p, float x, float y, float length) {   // the disc's pencil, leaning as on the GBA with its point in the middle of the pixel; without a disc, the GBA's own
        const Sheet& sh = p.a.dcCharEdit; int tw = 0, th = 0;
        if (!sh.tex || sh.fr.empty()) { if (SDL_Texture* own = p.a.gbaPicture(false)) { const float side = length / 1.3f; const SDL_FRect at{x + (float)p.ox, y + (float)p.oy, side, side}; SDL_RenderCopyF(p.a.ren, own, nullptr, &at); } return; } SDL_QueryTexture(sh.tex, nullptr, nullptr, &tw, &th); if (tw <= 0 || th <= 0) return;
        const SDL_Rect& f = sh.fr[0]; const float d = length * 0.70710678f, w = d * 0.5f * (float)f.h / (float)std::max(1, f.w); x += (float)p.ox; y += (float)p.oy;
        const float u0 = ((float)f.x + 0.5f) / (float)tw, u1 = ((float)(f.x + f.w) - 0.5f) / (float)tw, v0 = ((float)f.y + 0.5f) / (float)th, v1 = ((float)(f.y + f.h) - 0.5f) / (float)th;
        const SDL_Vertex v[4] = {{{x + w, y - w}, kWhite, {u0, v0}}, {{x + d + w, y + d - w}, kWhite, {u1, v0}}, {{x + d - w, y + d + w}, kWhite, {u1, v1}}, {{x - w, y + w}, kWhite, {u0, v1}}}; static constexpr int index[6] = {0, 1, 2, 0, 2, 3}; SDL_RenderGeometry(p.a.ren, sh.tex, v, 4, index, 6);
    }
    void drawHand(const Pen& p, float size) const {   // the GBA's hand on the chosen button, its fingertip clear of the word
        const SDL_Rect r = originalRect(p.s, original); if (SDL_Texture* hand = p.a.gbaPicture(true)) { const SDL_FRect at{(float)(r.x + p.ox) + (float)r.w * 0.84f - size * 0.4f, (float)(r.y + p.oy) + (float)r.h * 0.55f, size, size}; SDL_RenderCopyF(p.a.ren, hand, nullptr, &at); }
    }
    static void drawDiscLabel(App& a, int id, float x, float y, SDL_Color c, int align = 0, float maxW = 0.0f) {
        SDL_Texture* tex = a.ensureDcCharEditLabels();
        if (!tex || id < 0 || id >= kCedLblCount) return;
        const DcCharEditRect& lr = kDcCharEditLabelRects[id];
        const SDL_Rect src{lr.x, lr.y, lr.w, lr.h};
        float dw = lr.w1, dh = lr.h1;
        if (maxW > 0.0f && dw > maxW) { const float sc = maxW / dw; dw *= sc; dh *= sc; }
        const float dx = align == 0 ? x - dw * 0.5f : x;
        const SDL_FRect dst{dx, y - (dh - lr.drop * dh / lr.h1) * 0.5f, dw, dh};   // the tails hang below: words in a row share one line
        SDL_SetTextureColorMod(tex, c.r, c.g, c.b);
        SDL_RenderCopyF(a.ren, tex, &src, &dst);
        SDL_SetTextureColorMod(tex, 255, 255, 255);
    }
    void drawColors(const Pen& p, float px) const {
        const Layout& l = layout(p.s); static constexpr SDL_Color of[3] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}}; static constexpr const char* const letter[3] = {"R", "G", "B"};
        const SDL_Rect all{l.bars[0].x, l.bars[0].y, l.bars[2].x + l.bars[2].w - l.bars[0].x, l.bars[0].h}; p.rim(all, 4, kInk); p.fill(all, {0, 0, 0, 255});
        for (int k = 0; k < 3; ++k) { const SDL_Rect& r = l.bars[k]; const int h = r.h * channelValue(k) / 31; p.fill({r.x, r.y + r.h - h, r.w, h}, of[k]); const float x = (float)r.x + (float)r.w * 0.5f, y = (float)(r.y + r.h) + px * 0.75f; const bool on = tool == Color && k == channel; if (on) p.round({x - px * 0.42f, y - px * 0.5f, px * 0.84f, px}, 3, kWhite); if (p.s == Disc) drawDiscLabel(p.a, kCedLblChanR + k, x, y, on ? kRed : kBlack); else p.text(letter[k], x, y, px, on ? kRed : kInk); }   // the GBA marks the channel in red on white
    }
    static void arrowLeft(const Pen& p, float x, float y, float r) { const float l = x + (float)p.ox, m = y + (float)p.oy; const SDL_Color c{230, 0, 0, 255}; const SDL_Vertex v[3] = {{{l, m}, c, {}}, {{l + r, m - r * 0.7f}, c, {}}, {{l + r, m + r * 0.7f}, c, {}}}; SDL_RenderGeometry(p.a.ren, nullptr, v, 3, nullptr, 0); }
    std::string boxName() const { return "Box " + std::to_string(current() + 1); }
    static const char* prompt(int action) { static constexpr const char* const t[3] = {"Please select the character that you wish to load.", "Please select where you wish to save.", "Please select the character that you wish to delete."}; return t[action]; }
    std::vector<std::string> questionLines() const {   // the GBA's words and lines
        if (question == AskNew) return {"The character being created", "will be deleted. Is this OK?"}; if (question == AskPaste) return {"The copied box will be pasted", "in this box. Is this OK?"};
        if (question == AskDelete) return {"The selected character will", "be deleted. Is this OK?"};
        return {"A character has already been saved", "on this file. If you save on this file", "this character will be overwritten.", "Do you wish to save on this file?"};
    }
    // the Dreamcast look: the GBA's screens with their colors and places, in the disc's lettering, round buttons and background
    static constexpr SDL_Color kOrange{255, 123, 0, 255}, kPanel{255, 164, 32, 255}, kCream{255, 222, 131, 255}, kSky{197, 230, 246, 255}, kSkyEdge{156, 172, 205, 255}, kPurple{49, 32, 115, 255}, kBar{255, 180, 0, 255}, kBrown{164, 106, 24, 255}, kClosed{98, 57, 0, 255}, kBlack{0, 0, 0, 255};
    void round(App& a, int button, float x, float y, float d) const { a.drawRoundButton(button, x, y, d); }   // x, y: its middle
    static void cross(const Pen& p, float x, float y) { p.fill(x - 5, y - 12, 10, 24, kBlack); p.fill(x - 12, y - 5, 24, 10, kBlack); p.fill(x - 3.5f, y - 10.5f, 7, 21, kWhite); p.fill(x - 10.5f, y - 3.5f, 21, 7, kWhite); }   // the direction pad
    static void arrowRight(const Pen& p, float x, float y, float r) { const SDL_Color c{230, 0, 0, 255}; const SDL_Vertex v[3] = {{{x + r, y}, c, {}}, {{x, y - r * 0.7f}, c, {}}, {{x, y + r * 0.7f}, c, {}}}; SDL_RenderGeometry(p.a.ren, nullptr, v, 3, nullptr, 0); }
    static void discBar(const Pen& p, const SDL_Rect& r) { p.round({(float)r.x, (float)r.y, (float)r.w, (float)r.h}, 7, {57, 41, 123, 255}); p.round({(float)r.x + 2, (float)r.y + 2, (float)r.w - 4, (float)r.h - 4}, 5, {246, 180, 0, 255}); }   // the plate of the disc's lines, in any length
    // a part of a picture of the disc's Puzzle Edit, in pixels of its 256 x 256 tile; the disc draws them all at 203 of 255
    static constexpr Uint8 kDiscShade = 203;
    static void discArt(App& a, int frame, const SDL_Rect& part, const SDL_FRect& to, Uint8 shade) {
        const Sheet& sh = a.dcEditor; if (!sh.tex || (int)sh.fr.size() <= frame) return;
        const SDL_Rect src{sh.fr[(size_t)frame].x + part.x, sh.fr[(size_t)frame].y + part.y, part.w, part.h}; SDL_SetTextureColorMod(sh.tex, shade, shade, shade); SDL_RenderCopyF(a.ren, sh.tex, &src, &to); SDL_SetTextureColorMod(sh.tex, 255, 255, 255);
    }
    // The disc's question: white, with its box for the two answers below; a text without a question has its "A Enter" there. 24 px lines, four of them fill the 96 px box.
    static void discWindow(App& a, const Pen& p, const std::vector<std::string>& lines, bool ask, int y, Uint8 shade) {
        size_t most = 0; for (const std::string& l : lines) most = std::max(most, l.size()); const int wide = std::max(344, (int)most * 12 + 20), edge = shade == 255 ? 4 : 0; const SDL_Rect r{wide < 380 ? 498 - wide : 326 - wide / 2, y - edge, wide, 96 + 2 * edge};
        if (shade == 255) p.rim(r, 4, kPurple);   // over the white lists and the canvas, framed as they are; the disc has it bare over the board
        p.fill(r, kWhite); const float left = (float)r.x + (float)(r.w - 12 * (int)most) * 0.5f, top = (float)y + 48 - 12.0f * (float)(lines.size() - 1);
        for (size_t i = 0; i < lines.size(); ++i) p.text(lines[i], left, top + 24.0f * (float)i, 24, {8, 8, 132, 255}, 480, 1);
        if (ask) discArt(a, 5, {0, 0, 112, 63}, {(float)kDiscYesNo.x, (float)y + 106, (float)kDiscYesNo.w, (float)kDiscYesNo.h}, shade);
        else if (const Sheet& f = a.dcEditorFiles; f.tex && f.fr.size() >= 2) { SDL_SetTextureColorMod(f.tex, shade, shade, shade); const SDL_FRect d{398, (float)y + 105, 101, 43}; SDL_RenderCopyF(a.ren, f.tex, &f.fr[1], &d); SDL_SetTextureColorMod(f.tex, 255, 255, 255); }
    }
    void drawDiscEdit(App& a, const Pen& p) const {
        static constexpr SDL_Color kDiscGround{189, 230, 222, 255};
        const Layout& l = layout(Disc); p.fill({0, 0, 640, 480}, kOrange);
        auto place = [](const SDL_Rect& r) { return SDL_FRect{(float)r.x, (float)r.y, (float)r.w, (float)r.h}; };
        discArt(a, 4, {22, 13, 85, 68}, place(kDiscStart), 255); discArt(a, 4, {22, 82, 85, 68}, place(kDiscShoulder), 255);   // the disc's own two boxes, and its panel under the tools
        p.round({8, 162, 94, 180}, 7, {24, 24, 115, 255}); p.round({9.5f, 163.5f, 91, 177}, 6, kDiscGround); static constexpr const int toolLbl[Tools] = {kCedLblToolFile, kCedLblToolWrite, kCedLblToolColor, kCedLblToolAnimation, kCedLblToolCopy};
        for (int t = 0; t < Tools; ++t) { const SDL_Rect r = toolRect(Disc, t); drawDiscLabel(a, toolLbl[t], 55, (float)r.y + 17, kInk, 0, 82.0f); if (t == tool) p.rim({r.x + 4, r.y + 3, r.w - 8, r.h - 6}, 2, kRed); }
        // the sheet the canvas lies on and the two separate orange boxes on the cream right strip
        p.fill({113, 0, 388, 418}, kPurple); p.fill({116, 0, 382, 415}, kWhite); drawCanvas(p);
        p.fill({501, 0, 139, 418}, kCream);
        p.fill({514, 24, 126, 182}, kPurple); p.fill({517, 27, 123, 176}, kPanel);
        p.fill({514, 210, 126, 208}, kPurple); p.fill({517, 213, 123, 202}, kPanel);
        // Help-Menu-style rounded purple pills with thin black text
        auto pill = [&](const SDL_Rect& r, int lblId) {
            p.round({(float)r.x, (float)r.y, (float)r.w, (float)r.h}, (float)r.h * 0.5f, kPurple);
            p.round({(float)(r.x + 9), (float)(r.y + 3), (float)(r.w - 18), (float)(r.h - 6)}, (float)(r.h - 6) * 0.5f, kWhite);
            drawDiscLabel(a, lblId, (float)r.x + (float)r.w * 0.5f, (float)r.y + (float)r.h * 0.5f, kBlack, 0, (float)(r.w - 22));
        };
        // Uniform-border rounded prompt boxes (no thick left/right end-caps)
        auto prompt = [&](const SDL_Rect& r, int button, int lbl1, int lbl2) {
            p.round({(float)(r.x - 2), (float)(r.y - 2), (float)(r.w + 4), (float)(r.h + 4)}, 11.0f, {65, 65, 65, 255});
            p.round({(float)r.x, (float)r.y, (float)r.w, (float)r.h}, 9.0f, kWhite);
            round(a, button, (float)r.x + 20, (float)r.y + (float)r.h * 0.5f, 28);
            const float x = (float)r.x + 39, y = (float)r.y + (float)r.h * 0.5f;
            if (lbl2 < 0) drawDiscLabel(a, lbl1, x, y, kBlack, 1, (float)(r.w - 43));
            else { drawDiscLabel(a, lbl1, x, y - 10.5f, kBlack, 1, (float)(r.w - 43)); drawDiscLabel(a, lbl2, x + 20, y + 10.5f, kBlack, 1, (float)(r.w - 63)); }
        };
        pill(boxRect(Disc), kCedLblBox1 + current());
        if (tool != File && tool != Animation) prompt(forwardRect(Disc), BtnX, kCedLblForward, -1);
        p.rim(l.preview, 3, kBrown); picture(p, slot, slot.pixels[(size_t)current()], l.preview);
        arrowLeft(p, 520, 175, 7); drawDiscLabel(a, kCedLblWalkDirection, 529, 175, kBlack, 1, 109.0f);
        pill({502, 192, 104, 32}, kCedLblHeaderColor);
        if (tool == Write || tool == Color) prompt(changeRect(Disc), BtnY, kCedLblChange, kCedLblChangeColor);
        drawColors(p, 26);
        if (tool == Copy) { p.fill({0, 344, 110, 136}, kPurple); p.fill({0, 347, 107, 133}, kPanel); p.rim(l.copy, 4, kBrown); picture(p, slot, clip, l.copy); drawDiscLabel(a, kCedLblCopyPreview, 61, 459, kBlack); }
        auto btnLabelId = [&](int k) -> int {
            if (tool == File) { static constexpr int ids[4] = {kCedLblCreateNew, kCedLblDelete, kCedLblLoad, kCedLblSave}; return ids[k]; }
            if (tool == Write) return k == BtnA ? kCedLblBtnWrite : k == BtnB ? kCedLblDelete : -1;
            if (tool == Color) return k == BtnA ? kCedLblIncrease : k == BtnB ? kCedLblDecrease : -1;
            if (tool == Copy) return k == BtnA ? kCedLblPasteBox : k == BtnB ? kCedLblCopyBox : -1;
            return -1;
        };
        for (int k = 0; k < 4; ++k) if (const int id = btnLabelId(k); id >= 0) { const SDL_Rect r = discButton(k); round(a, k, (float)r.x + 17, 455, 30); drawDiscLabel(a, id, (float)r.x + 36, 455, kBlack, 1, (float)r.w - 38); }
        if (tool == Color) { cross(p, 470, 455); drawDiscLabel(a, kCedLblSelectPaint, 487, 455, kBlack, 1, 148.0f); }
        if (tool == Animation) drawDiscLabel(a, kCedLblAutomaticPlay, 306, 455, kBlack);
    }
    static void discBackground(App& a) { if (a.dcEditorFiles.tex && !a.dcEditorFiles.fr.empty()) SDL_RenderCopy(a.ren, a.dcEditorFiles.tex, &a.dcEditorFiles.fr[0], nullptr); else { SDL_SetRenderDrawColor(a.ren, 214, 214, 214, 255); SDL_RenderClear(a.ren); } }
    void drawDiscList(App& a, const Pen& p) const {   // name, the four boxes, Character n over two lines; the small words Mouse and Cat are ours: the GBA leaves out which line is which
        static constexpr SDL_Color teal{106, 230, 230, 255}, tealLine{41, 172, 172, 255}, soft{180, 176, 214, 255}; static constexpr int boxes = 320, box = 42, side = 494;
        discBackground(a); std::string ask = prompt(action); if (!ask.empty() && ask.back() == '.') ask.pop_back(); p.text(ask, 320, 24, 24, kBlack, 614);
        const SDL_Rect all{26, 54, 588, 46 * Slot::kSlots}; p.rim({all.x - 3, all.y - 3, all.w + 6, all.h + 6}, 3, {123, 115, 180, 255}); p.rim(all, 4, kPurple); p.fill(all, kWhite); p.fill({boxes - 2, all.y, 4 * box + 4, all.h}, teal);
        for (int r = 0; r < Slot::kSlots; ++r) {
            const SDL_Rect at = rowRect(Disc, r); const Slot* saved = a.gbaSlot(r); const float mid = (float)at.y + 23;
            if (r % 2 == 0) { p.fill({at.x, at.y + 45, boxes - at.x, 2}, soft); p.fill({boxes, at.y + 45, 4 * box, 2}, tealLine); p.text("Character", 554, mid, 28, kPurple, 114); p.text("Character", 555, mid, 28, kPurple, 114); p.text(std::to_string(r / 2 + 1), 554, mid + 42, 32, kPurple); p.text(std::to_string(r / 2 + 1), 555, mid + 42, 32, kPurple); }
            else if (r + 1 < Slot::kSlots) p.fill({at.x, at.y + 45, at.w, 3}, kPurple);
            const char* const kind = r % 2 ? "Cat" : "Mouse"; p.text(kind, 284, mid, 22, {123, 115, 180, 255}, 54); if (!saved) continue;
            p.text(saved->name, 36, mid, 26, kBlack, 216, 1); for (int k = 0; k < Slot::kFrames; ++k) picture(p, *saved, saved->pixels[(size_t)k], {boxes + box * k, at.y + 2, box, box}, true);
        }
        p.fill({boxes - 3, all.y, 3, all.h}, kPurple); p.fill({side - 4, all.y, 3, all.h}, kPurple);
        { const SDL_Rect on = rowRect(Disc, row); p.rim({on.x + 2, on.y + 2, boxes - on.x - 6, on.h - 3}, 3, kRed); }
        if (hasDownloads(a)) {   // the GBA's Download corner is on its Help's home page; it can be reached from here too
            discLine(a, kBarLeft); discBar(p, {412, 434, 222, 40});
            round(a, BtnX, 433, 454, 28); if (a.downloadCornerOpen()) p.text("Download corner", 454, 454, 22, kBlack, 172, 1); else { p.text("Download corner", 454, 445, 18, kClosed, 172, 1); p.text("(Under construction)", 454, 463, 18, kClosed, 172, 1); }
            return; }
        discFoot(a);
    }
    static void discLine(App& a, int x) {   // from the disc's Options, as it is
        const Sheet& sh = a.dcOptions; if (!sh.tex || sh.fr.size() < 3) return; const SDL_Rect src{sh.fr[2].x, sh.fr[2].y, kDiscBar.w, kDiscBar.h}, to{x, kDiscBar.y, kDiscBar.w, kDiscBar.h}; SDL_RenderCopy(a.ren, sh.tex, &src, &to);
    }
    static void discFoot(App& a) { discLine(a, kDiscBar.x); }
    void drawDiscDownload(App& a, const Pen& p) const {   // the GBA's second Download Corner page, with the characters beside their buttons
        p.fill({0, 0, 640, 480}, {246, 230, 123, 255}); constexpr SDL_Color navy{16, 16, 115, 255}; p.round({22, 58, 596, 362}, 10, navy); p.round({26, 62, 588, 354}, 7, kWhite); p.round({30, 6, 292, 46}, 12, navy); p.round({50, 10, 252, 38}, 9, kWhite); p.text("Download Corner", 176, 29, 32, navy, 236);
        p.text("Please select the character that you wish to download.", 320, 92, 26, kPurple, 560); p.text("(You can download as many times as you wish.)", 320, 124, 26, kPurple, 560);
        for (int n = 0; n < 6; ++n) {
            const SDL_Rect r = originalRect(Disc, n); if (n % 2 == 0) p.text("Sonic Team Original " + std::to_string(n / 2 + 1), 44, (float)r.y + 19, 24, kPurple, 196, 1);
            const Slot& of = a.downloadCharacters()[(size_t)n]; picture(p, of, of.pixels[0], originalPicture(Disc, n), true);
            const bool on = n == original && !a.gbaPicture(true); auto box = [&](float in, float cut, float radius, SDL_Color c) { p.round({(float)r.x + in, (float)r.y + in, (float)r.w - 2 * in - cut, (float)r.h - 2 * in - cut}, radius, c); };   // the GBA's round red button: lit from the top left
            if (on) { box(-7, 0, 14, kBar); box(-3, 0, 10, kPurple); box(0, 0, 7, kBar); } else { box(-3, 0, 10, {74, 0, 0, 255}); box(-3, 3, 9, {74, 74, 74, 255}); box(0, 0, 7, {189, 0, 0, 255}); box(0, 3, 7, {255, 98, 98, 255}); box(3, 0, 5, {255, 0, 0, 255}); } p.text(n % 2 ? "Cats" : "Mice", (float)r.x + 42, (float)r.y + 19, 26, on ? kBlack : kWhite, 78);
        }
        drawHand(p, 42); discFoot(a);
    }
    void drawDiscQuestion(App& a, const Pen& p) const { discWindow(a, p, questionLines(), true, 160, 255); }
    void drawKeys(const Pen& p, float px, SDL_Color ink) const { for (int r = 1; r < 6; ++r) for (int c = 0; c < (wideRow(r) ? 14 : 16); ++c) { const SDL_Rect k = keyRect(p.s, r, c); p.text(std::string(1, keys(keyPage, r)[c]), (float)k.x + (float)k.w * 0.5f, (float)k.y + (float)k.h * 0.5f, px, ink); } }
    void drawName(const Pen& p, const SDL_Rect& field, float px, SDL_Color ink, SDL_Color mark) const {   // the text with its cursor
        const float room = (float)field.w - 12, fit = std::min(1.0f, room / std::max(1.0f, p.width(name, px) + px * 0.5f)), left = (float)field.x + 6, high = (float)field.y + (float)field.h * 0.5f;
        if (cursor < kNameLength) p.fill(left + p.width(name.substr(0, (size_t)cursor), px) * fit, (float)field.y + 2, px * 0.5f * fit, (float)field.h - 4, mark);
        p.text(name, left, high, px, ink, std::max(1.0f, p.width(name, px) * fit), 1);
    }
    void drawDiscName(App& a, const Pen& p) const {
        static constexpr SDL_Color cell{255, 238, 156, 255}, edge{255, 98, 16, 255}, cyan{0, 238, 255, 255};
        discBackground(a); p.text(nameLine(0), 320, 34, 30, kBlack); p.text(nameLine(1), 320, 68, 30, kBlack);
        const SDL_Rect field{182, 98, 13 * kNameLength + 16, 38}; p.rim(field, 3, {90, 74, 139, 255}); p.fill(field, {255, 246, 139, 255}); drawName(p, field, 26, kBlack, cyan);
        for (int r = 0; r < 6; ++r) for (int c = r == 0 ? 12 : 0; c < (wideRow(r) ? 15 : 16); ++c) { const SDL_Rect k = keyRect(Disc, r, c); p.rim({k.x + 1, k.y + 1, k.w - 2, k.h - 2}, 3, edge); }
        for (int r = 0; r < 6; ++r) for (int c = r == 0 ? 12 : 0; c < (wideRow(r) ? 15 : 16); ++c) {
            const SDL_Rect k = keyRect(Disc, r, c); const float x = (float)k.x + (float)k.w * 0.5f, y = (float)k.y + (float)k.h * 0.5f; p.fill({k.x + 1, k.y + 1, k.w - 2, k.h - 2}, r == keyRow && c == keyCol ? cyan : cell);
            if (r == 0 && c < 14) { const float side = c == 12 ? -1.0f : 1.0f; p.fill(x - 9, y - 1.5f, 18, 3, kBlack); const SDL_Vertex v[3] = {{{x + side * 13, y}, kBlack, {}}, {{x + side * 4, y - 7}, kBlack, {}}, {{x + side * 4, y + 7}, kBlack, {}}}; SDL_RenderGeometry(a.ren, nullptr, v, 3, nullptr, 0); }
            else if (wideRow(r) && c >= 14) p.text(r == 0 ? "BS" : r == 1 ? "Delete" : r == 4 ? "Space" : "Enter", x, y, r == 0 ? 30.0f : 24.0f, kBlack, (float)k.w - 4); }
        drawKeys(p, 30, kBlack);
        discBar(p, {6, 434, 628, 38}); round(a, BtnA, 22, 453, 28); p.text("Select", 38, 453, 22, kBlack, 66, 1); round(a, BtnX, 129, 453, 28); p.text("Delete", 145, 453, 22, kBlack, 66, 1); p.text("Start Enter", 226, 453, 22, kBlack, 120, 1); round(a, BtnB, 368, 453, 28); p.text("Previous", 385, 453, 22, kBlack, 90, 1); p.text("L/R Switch", 500, 453, 22, kBlack, 126, 1);
        for (const int x : {109, 216, 351, 490}) p.fill({x, 436, 2, 34}, kPurple);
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
        for (int k = 0; k < 4; ++k) if (const std::string t = label(k); !t.empty()) p.plate(buttonRect(p.s, k), tool == Write && k == (eraser ? BtnB : BtnA) ? 3 : 5, t, tool == Write && k == (eraser ? BtnB : BtnA) ? kWhite : kInk);
        backArrow(a);
    }
    void drawMobileList(App& a, const Pen& p) const {
        // arranged as on the GBA: name, the four boxes, Character n over two lines
        static constexpr SDL_Color orange{238, 156, 17, 255}, teal{106, 230, 230, 255}, tealLine{41, 172, 172, 255}, soft{180, 176, 214, 255}; constexpr int boxes = 508, box = 56, side = 736;
        p.text(prompt(action), 480, 44, 38, kInk); const SDL_Rect first = rowRect(p.s, 0), all{first.x, first.y, first.w, first.h * Slot::kSlots}; p.rim(all, 4, kInk); p.fill(all, kWhite); p.fill({boxes, all.y, side - boxes, all.h}, teal);
        for (int r = 0; r < Slot::kSlots; ++r) {
            const SDL_Rect at = rowRect(p.s, r); const Slot* saved = a.gbaSlot(r); const float mid = (float)at.y + 29;
            if (r % 2 == 0) { p.fill({at.x, at.y + 57, boxes - at.x, 2}, soft); p.fill({boxes, at.y + 57, side - boxes, 2}, tealLine); p.text("Character", 828, mid + 2, 36, kInk, 164); p.text(std::to_string(r / 2 + 1), 828, mid + 50, 42, kInk); }
            else if (r + 1 < Slot::kSlots) p.fill({at.x, at.y + 56, at.w, 4}, kInk);
            p.text(r % 2 ? "Cat" : "Mouse", 456, mid, 32, {123, 115, 180, 255}, 86); if (!saved) continue;
            p.text(saved->name, 60, mid, 34, kInk, 350, 1); for (int f = 0; f < Slot::kFrames; ++f) picture(p, *saved, saved->pixels[(size_t)f], {boxes + 2 + box * f, at.y + 5, 48, 48}, true);
        }
        p.fill({boxes - 4, all.y, 4, all.h}, kInk); p.fill({side - 4, all.y, 4, all.h}, kInk);
        { const SDL_Rect on = rowRect(p.s, row); p.rim({on.x + 4, on.y + 5, boxes - on.x - 12, on.h - 9}, 4, orange); }
        if (hasDownloads(a)) { const bool open = a.downloadCornerOpen(); p.plate(downloadRect(open), open ? 2 : 5, open ? "Download corner" : "Download corner (Under construction)", open ? kWhite : kInk); }
        backArrow(a);
    }
    void drawMobileDownload(App& a, const Pen& p) const {
        p.plate({44, 16, 372, 60}, 5, "Download Corner", kInk, 36); p.text("Please select the character that you wish to download.", 480, 108, 36, kInk); p.text("(You can download as many times as you wish.)", 480, 148, 30, kInk);
        for (int n = 0; n < 6; ++n) {
            const SDL_Rect r = originalRect(p.s, n); if (n % 2 == 0) { const SDL_Rect line{44, r.y - 20, 872, 100}; p.rim(line, 4, kInk); p.fill(line, kWhite); p.text("Sonic Team Original " + std::to_string(n / 2 + 1), 68, (float)r.y + 30, 34, kInk, 310, 1); }
            const Slot& of = a.downloadCharacters()[(size_t)n]; picture(p, of, of.pixels[0], originalPicture(p.s, n), true); p.plate(r, n == original ? 3 : 2, n % 2 ? "Cats" : "Mice", kWhite);
        }
        if (pencil) drawHand(p, 60);
        backArrow(a);
    }
    void drawMobileQuestion(const Pen& p) const {
        p.dim(); p.frame(0, 480, 300, 640, 344); const auto text = questionLines(); const float step = text.size() > 2 ? 40.0f : 44.0f; for (size_t i = 0; i < text.size(); ++i) p.text(text[i], 480, 250 + step * ((float)i - 0.5f * (float)(text.size() - 1)), 36, kInk, 560);
        p.plate(yesRect(p.s, true), 3, "Yes", kWhite); p.plate(yesRect(p.s, false), 2, "No", kWhite);
    }
    void drawMobileName(App& a, const Pen& p) const {
        p.text(nameLine(0), 480, 40, 36, kInk); p.text(nameLine(1), 480, 82, 36, kInk); const SDL_Rect field{160, 130, 32 * kNameLength, 54}; p.rim(field, 4, kInk); p.fill(field, kWhite); drawName(p, field, 40, kInk, {238, 156, 17, 255});
        for (int r = 0; r < 6; ++r) for (int c = r == 0 ? 12 : 0; c < (wideRow(r) ? 15 : 16); ++c) {
            const SDL_Rect k = keyRect(p.s, r, c); const bool on = r == keyRow && c == keyCol; p.fill(k, kInk); p.fill({k.x + 2, k.y + 2, k.w - 4, k.h - 4}, on ? SDL_Color{238, 156, 17, 255} : kWhite);
            if (const char* t = r == 0 ? (c == 12 ? "<" : c == 13 ? ">" : "Back Space") : wideRow(r) && c >= 14 ? (r == 1 ? "Delete" : r == 4 ? "Space" : "Enter") : nullptr) p.text(t, (float)k.x + (float)k.w * 0.5f, (float)k.y + (float)k.h * 0.5f, r == 0 && c < 14 ? 36.0f : 28.0f, kInk, (float)k.w - 8); }
        drawKeys(p, 38, kInk); p.plate(shiftRect(), 2, otherKeys(a), kWhite); backArrow(a);
    }
    void draw(App& a, float) override {
        const Skin s = skin(a); const Pen p{a, s, s == Tablet ? kTabletX : 0, s == Tablet ? kTabletY : 0};
        if (s == Disc) {
            SDL_RenderSetLogicalSize(a.ren, 640, 480); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
            const bool list = page == List || (page == Ask && (question == AskDelete || question == AskOverwrite));
            if (page == Name) drawDiscName(a, p); else if (page == Download) drawDiscDownload(a, p); else if (list) drawDiscList(a, p); else drawDiscEdit(a, p);
            if (page == Ask) drawDiscQuestion(a, p);
            if (paused && a.cleanPause.show()) { SDL_RenderSetLogicalSize(a.ren, GW, GH); a.drawDcPause(1.1f, -1.0f, pauseQuit); SDL_RenderSetLogicalSize(a.ren, 640, 480); }
            return; }
        const bool list = page == List || (page == Ask && (question == AskDelete || question == AskOverwrite)), jigsaw = (list || page == Name) && (s == Phone || a.ssBg.tex);   // the GBA's files and name lie on the jigsaw: here the mobile game's, from Stage Select
        if (s == Phone) { a.retBegin(); if (jigsaw) a.retTiles(0x24, 9, 0, 0); else a.retTiles(0x1a, 8, 0, 0); }
        else {
            SDL_RenderSetLogicalSize(a.ren, GW, GH); if (jigsaw) SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); else SDL_SetRenderDrawColor(a.ren, 250, 246, 150, 255); SDL_RenderClear(a.ren); if (jigsaw) stageJigsaw(a); else if (a.opBg.tex) OptionsMode::background(a);
            if (a.opHdr.tex) { a.rtex(a.opHdr, 0, 208, 20, a.opHdr.fr[0].w, a.opHdr.fr[0].h); const SDL_Rect word{320, 23, 192, 32}; SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255); SDL_RenderFillRect(a.ren, &word); }   // the title bar with this screen's name over the word "Options"
            p.text("Character Edit", 416.0f - (float)p.ox, 38.0f - (float)p.oy, 28, kInk);
        }
        if (page == Name) drawMobileName(a, p); else if (page == Download) drawMobileDownload(a, p); else if (list) drawMobileList(a, p); else drawMobileEdit(a, p);
        if (page == Ask) drawMobileQuestion(p);
        if (paused) { p.dim(); if (s == Phone) a.retPauseBanner(359, !pauseQuit); else a.drawIpadPauseBanner(!pauseQuit); }
    }
};
