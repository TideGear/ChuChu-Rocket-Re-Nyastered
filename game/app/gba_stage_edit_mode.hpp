// Stage creation ("Let's create a stage" of the GBA game), included by main.cpp. The board and its rules are core/gba_stage.hpp.
// Behaviour from the ROM: kinds 0x0801179C, challenges 0x080116B4, editor 0x08010FF8 (SELECT steps the tools), File 0x08013308, Play 0x0801343C with its trial 0x0800C2EC, slots 0x0801C360 and 0x0801BE1C, comment 0x0801A4E0.
// Drawn like Character Edit, from which it takes the keyboard for the comment, the pens and the key repeat: X and Y take the GBA's L and R, and L and R step the tools. A finger or the mouse picks a button and then taps the board.
struct GbaStageEditMode : GbaCharEditMode {
    using G = ccr::GbaStage;
    enum View { KindList, ChallengeList, Board, Slots, Message, Trial };
    G made; int kind = 0, from = 0; bool solved = false;   // from: the view a message or question closes to
    View view = KindList; int at = 0, tx = 0, ty = 0, now = 0, brush = BtnA, heldButton = -1; bool wallOn = false; int message = G::None;
    int slotAction = Save, slotRow = 0, slotTop = 0; enum SlotQuestion { NoQuestion, NewBoard, Overwrite, Remove }; int asking = NoQuestion;
    std::unique_ptr<BattleGame> battle; Sim solo; int trialEnd = 0; bool fast = false; PuzzleAudioRequests cues;
    int ticks = 0;   // the marker on the tool blinks
    Sim shown; Stage shownStage{}; std::vector<std::pair<float, float>> shownPrev; bool stale = true;

    int music() override { return gApp && !gApp->gbaBank.data.empty() ? App::kGbaSong + 11 : 0; }   // the ROM's own tune for it (0x080117FC, 0x08011504)
    const char* next() override { return std::exchange(leave, false) ? then : nullptr; }
    const char* then = "MENU";
    static bool puzzleElsewhere(App& a) { return a.dcEditor.tex != nullptr; }   // the disc's own Puzzle Edit makes the puzzles then
    int lang(App& a) const { return a.ownLang(); }
    std::string word(App& a, int id) const { return stageText(lang(a), id); }
    std::vector<int> tools() const { return G::tools(kind); }
    int toolId() const { return tools()[(size_t)now]; }

    // ---- sounds: the ROM's numbers when its sounds are on, otherwise the nearest shared cue
    static void cue(App& a, int gba, int shared) { if (!a.playGba(gba)) a.playSfx(shared); }
    void say(App& a, int what) { message = what; from = view; view = Message; heldButton = -1; painting = false; cue(a, 0x23, 4); }
    void question(App& a, int what) { asking = what; from = view; view = Message; message = G::None; heldButton = -1; painting = false; cue(a, 0x23, 4); }

    // ---- the lists of modes
    int listRows() const { return view == KindList ? 5 : 6; }
    void pick(App& a) {
        if (at == listRows() - 1) { goBack(a); return; }
        a.playSfx(2);
        if (view == ChallengeList) { open(a, G::GetMice + at); return; }
        if (at == 2) { view = ChallengeList; at = 0; return; }
        if (at == 3 && puzzleElsewhere(a)) { then = "DC_PUZZLE_EDIT"; leave = true; return; }
        open(a, at == 3 ? G::Puzzle : at);
    }
    void goBack(App& a) { a.playSfx(3); if (view == ChallengeList) { view = KindList; at = 2; } else { then = "MENU"; leave = true; } }
    void open(App& a, int k) {
        kind = k; made = G{};
        // 080132a8..080132e4 closes both ends of every row and column on Create New.
        for (int x = 0; x < kCols; ++x) made.setWall(x, 0, G::BtnA, true);
        for (int y = 0; y < kRows; ++y) made.setWall(0, y, G::BtnL, true);
        solved = false; view = Board; now = 2; tx = ty = 0; brush = action(a, BtnA); stale = true;
    }

    // ---- the editor
    // The disc's Puzzle Edit has its own places for the same actions: A makes a new one, B deletes, X loads, Y saves; A plays and X runs fast; A faces down, B right, X left, Y up.
    // The Dreamcast look follows it. Everything behind the buttons keeps the GBA's numbers, so a button of the pad is turned into one of those first.
    static int discAction(int tool, int k) {
        static constexpr int file[4] = {BtnX, BtnY, BtnB, BtnA}, facing[4] = {BtnB, BtnY, BtnX, BtnA}, playing[4] = {BtnA, BtnB, BtnY, BtnX};
        return tool == G::File ? file[k] : tool == G::Play ? playing[k] : turning(tool) ? facing[k] : k;
    }
    int action(App& a, int k) const { return skin(a) == Disc ? discAction(toolId(), k) : k; }
    void stepTools(App& a, int by) { const int n = (int)tools().size(); now = (now + by + n) % n; brush = action(a, BtnA); heldButton = -1; painting = false; cue(a, 4, 0); }
    void setTool(App& a, int to) { if (to == now) return; now = to; brush = action(a, BtnA); heldButton = -1; cue(a, 4, 0); }
    void changed() { stale = true; solved = false; }
    void wall(App& a, bool first) {
        if (first) wallOn = !made.wall(tx, ty, heldButton);
        if (made.wall(tx, ty, heldButton) == wallOn) return;
        made.setWall(tx, ty, heldButton, wallOn); changed(); cue(a, wallOn ? 5 : 6, wallOn ? 1 : 0);
    }
    void press(App& a, int button) {   // a button with the cursor on tx, ty
        const int tool = toolId();
        if (tool == G::File) {
            if (button == BtnX) { question(a, NewBoard); return; }
            if (button == BtnA) { if (!made.ready(kind, solved)) { say(a, made.whyNot(kind)); return; } slotAction = Save; }
            else { if (a.madeCount(kind) == 0) { say(a, G::NoFiles); return; } slotAction = button == BtnB ? Load : Delete; }
            openSlots(a); return;
        }
        if (tool == G::Play) { if (button == BtnA || button == BtnY) { if (const int why = made.playRefusal(kind); why != G::None) say(a, why); else play(a, button == BtnY); } return; }
        if (tool == G::Walls) { heldButton = button; wall(a, true); return; }
        const G::Result r = made.use(kind, tool, button, tx, ty);
        if (r.message != G::None) { say(a, r.message); return; }
        if (r.changed) { changed(); cue(a, r.set ? 5 : 6, r.set ? 1 : 0); }
    }

    // ---- the trial: the board runs by itself, with no cursor and no clock
    void play(App& a, bool quick) {
        a.playSfx(2); fast = quick; trialEnd = 0; view = Trial; const Stage st = made.stage(kind); a.resetEntityAnim(); shownPrev.clear();
        if (kind == G::FourPlayer || kind == G::Team || kind == G::HundredMice || kind == G::CatSoccer) {
            battle = std::make_unique<BattleGame>(); BattleGame& b = *battle; b.roundFrames = 1 << 30; b.rouletteEnabled = false; b.rouletteManager = false; b.teamMode = kind == G::Team || kind == G::CatSoccer;
            b.sfx = [&a](int id) { a.playBattleSfx(id); }; b.gbaSfx = [&a](int sound) { return a.playGba(sound); };
            if (kind <= G::Team) b.gbaField = true; else { b.baseScale = 224.0f * 15.0f / 4096.0f; b.gbaCatHit = kind == G::HundredMice; }
            b.start(st, (uint32_t)SDL_GetTicks() * 2654435761u + 1);
            if (kind == G::HundredMice) { b.gen->flags = 6; b.gen->params().pSpawn = 0.075f; } else if (kind == G::CatSoccer) { b.gen->flags = 0xf; b.startCatFever(); }
        } else {
            battle.reset(); solo = Sim(); solo.load(st); if (kind != G::Puzzle) { solo.mouseSpeed = 336.0f * 15.0f / 4096.0f; solo.catSpeed = 224.0f * 15.0f / 4096.0f; solo.gbaCells = true; }
            for (const G::Placed& s : made.solution()) if (kind == G::Puzzle) solo.placeArrow(s.x, s.y, s.dir);
        }
    }
    Sim& trialSim() { return battle ? battle->sim : solo; }
    void stopTrial(App& a) { battle.reset(); view = Board; stale = true; a.resetEntityAnim(); }
    void endTrial(App& a, bool won) { trialEnd = 128; if (won && kind == G::Puzzle) solved = true; a.playSfx(won ? 21 : 27); }
    void trialPass(App& a) {
        Sim& s = trialSim(); shownPrev.resize(s.ents.size()); for (size_t i = 0; i < s.ents.size(); ++i) shownPrev[i] = {s.ents[i].x, s.ents[i].z};
        if (battle) {
            battle->tick(); a.stepAngles(s); if (trialEnd) return;
            if (kind == G::HundredMice && battle->score.player[0] >= 100) endTrial(a, true);
            else if (kind == G::CatSoccer && (!battle->score.catCounter[0] || !battle->score.catCounter[1])) endTrial(a, battle->score.catCounter[0] != 0);
            return;
        }
        s.events.clear(); s.tick(); a.stepAngles(s); cues.afterSimulationPass(s.events, [&](int id) { a.playSfx(id); }); if (trialEnd) return;
        int mice = 0; for (const Entity& e : s.ents) mice += e.mouse;
        if (kind == G::LunchTime) { if (s.killedByHole > 0 || s.catLostInHole()) endTrial(a, false); else if (s.killedByCat == mice) endTrial(a, true); }
        else if (s.killed > 0 || s.catsInRocket > 0) endTrial(a, false); else if (s.saved == mice) endTrial(a, true);
    }

    // ---- the files
    // 0801c3b4 counts occupied slots. 0801c03c scrolls after the sixth row.
    // Keep list indices separate from file numbers when Read or Delete skips holes.
    static constexpr int kShown = 6;
    std::vector<int> files;
    int fileCount() const { return slotAction == Save ? G::slots(kind) : (int)files.size(); }
    int fileAt(int i) const { return slotAction == Save ? i : files[(size_t)i]; }
    int selectedFile() const { return fileAt(slotRow); }
    void refreshFiles(App& a) {
        files.clear();
        if (slotAction != Save)
            for (int i = 0; i < G::slots(kind); ++i) if (a.made(kind, i)) files.push_back(i);
        if (!fileCount()) { view = Board; return; }
        slotRow = std::min(slotRow, fileCount() - 1);
        slotTop = std::clamp(slotTop, std::max(0, slotRow - kShown + 1), std::min(slotRow, std::max(0, fileCount() - kShown)));
        stale = true;
    }
    void openSlots(App& a) {
        view = Slots; slotTop = slotRow = 0;
        refreshFiles(a); cue(a, 5, 2);
    }
    void moveSlot(App& a, int by) {
        const int nextRow = std::clamp(slotRow + by, 0, fileCount() - 1);
        if (slotRow == nextRow) return;
        slotRow = nextRow;
        slotTop = std::clamp(slotTop, std::max(0, slotRow - kShown + 1), slotRow);
        stale = true; a.playSfx(0);
    }
    void pickSlot(App& a) {
        const G* saved = a.made(kind, selectedFile());
        if (slotAction == Save) { if (saved) question(a, Overwrite); else afterSave(a); return; }
        if (!saved) { a.playSfx(0x13); return; }
        if (slotAction == Delete) { question(a, Remove); return; }
        made = *saved; solved = true; view = Board; stale = true; a.playSfx(2);
    }
    void afterSave(App& a) { if (G::named(kind)) { a.playSfx(2); name = made.name; cursor = (int)name.size(); keyRow = 1; keyCol = keyPage = 0; view = Slots; page = Name; SDL_StartTextInput(); } else store(a); }
    void store(App& a) { if (a.saveMade(kind, slotRow, made)) { view = Board; stale = true; a.playSfx(2); } else { view = Slots; a.playSfx(0x13); } }
    void save(App& a) override { made.name = name; page = Edit; SDL_StopTextInput(); store(a); }
    void answerStage(App& a, bool yes) {
        const int what = asking; asking = NoQuestion; view = (View)from; a.playSfx(yes ? 2 : 3); if (!yes) return;
        if (what == NewBoard) { const int k = kind; open(a, k); now = 0; } else if (what == Overwrite) afterSave(a);
        else if (what == Remove) { a.deleteMade(kind, selectedFile()); refreshFiles(a); }
    }
    std::string otherKeys(App& a) const override { return word(a, keyPage ? sNumbersKey : sSymbolsKey); }
    std::string nameLine(int k) const override { const std::string t = gApp ? word(*gApp, sComment) : std::string(); size_t cut = t.size() / 2; while (cut < t.size() && t[cut] != ' ') ++cut; return k ? t.substr(std::min(cut + 1, t.size())) : t.substr(0, cut); }

    // ---- input
    void back(App& a) override {
        if (paused) { paused = pauseQuit = false; a.playSfx(2); return; }
        if (page == Name) { page = Edit; SDL_StopTextInput(); a.playSfx(3); return; }
        switch (view) {
        case KindList: case ChallengeList: goBack(a); break;
        case Message: if (asking != NoQuestion) answerStage(a, false); else { view = (View)from; a.playSfx(3); } break;
        case Slots: view = Board; stale = true; a.playSfx(3); break;
        case Trial: stopTrial(a); a.playSfx(3); break;
        case Board: paused = true; pauseQuit = false; release(); heldButton = -1; a.playSfx(4); break; }
    }
    void step(App& a, int dx, int dy) override {
        pencil = true;
        if (paused) { if (dx) { pauseQuit = dx > 0; a.playSfx(0); } return; }
        if (page == Name) { moveKey(a, dx, dy); return; }
        if (view == KindList || view == ChallengeList) { if (dy) { at = (at + dy + listRows()) % listRows(); a.playSfx(0); } return; }
        if (view == Slots) { if (dy) moveSlot(a, dy); return; }
        if (view != Board) return;
        tx = (tx + dx + kCols) % kCols; ty = (ty + dy + kRows) % kRows;
        if (heldButton >= 0 && toolId() == G::Walls) wall(a, false); else a.playSfx(0);
    }
    void button(App& a, int which) override {
        if (paused) { if (which == BtnA) { if (pauseQuit) { paused = false; then = "MENU"; leave = true; a.playSfx(2); } else back(a); } else if (which == BtnB) back(a); return; }
        if (page == Name) { GbaCharEditMode::button(a, which); return; }
        pencil = true;
        switch (view) {
        case KindList: case ChallengeList: if (which == BtnA) pick(a); else if (which == BtnB) goBack(a); break;
        case Message: if (asking == NoQuestion) { if (which <= BtnB) back(a); } else if (which <= BtnB) answerStage(a, which == BtnA); break;
        case Slots: if (which == BtnA) pickSlot(a); else if (which == BtnB) back(a); break;
        case Trial: which = action(a, which); if (which == BtnB) back(a); else if (which == BtnY) fast = true; else if (which == BtnA) fast = false; break;
        case Board: brush = action(a, which); press(a, brush); break; }
    }
    void start(App& a) override {
        if (paused) { back(a); return; }
        if (page == Name) save(a); else if (view == KindList || view == ChallengeList) pick(a); else if (view == Slots) pickSlot(a); else if (view == Message && asking != NoQuestion) answerStage(a, true); else back(a);
    }
    void shoulder(App& a, int by) override { if (paused) return; if (page == Name) { keyPage ^= 1; a.playSfx(0); } else if (view == Board) stepTools(a, by); }
    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_KEYUP || e.type == SDL_CONTROLLERBUTTONUP || e.type == SDL_MOUSEBUTTONUP) {
            const SDL_Keycode k = e.type == SDL_KEYUP ? e.key.keysym.sym : 0; const int b = e.type == SDL_CONTROLLERBUTTONUP ? e.cbutton.button : -1;
            const bool arrow = k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_UP || k == SDLK_DOWN || (b >= SDL_CONTROLLER_BUTTON_DPAD_UP && b <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT); if (!arrow) heldButton = -1;
        }
        if (e.type == SDL_MOUSEWHEEL && view == Slots && page != Name && !paused && e.wheel.y) { moveSlot(a, e.wheel.y > 0 ? -1 : 1); return; }
        GbaCharEditMode::event(a, e);
    }
    void tick(App& a) override {
        if (paused) return; ++ticks;
        if (heldX || heldY) { ++heldTicks; if (heldTicks >= kRepeatDelay && (heldTicks - kRepeatDelay) % kRepeatEvery == 0) step(a, heldX, heldY); }
        if (view != Trial) return;
        // 0x0800C31E counts down after the board's passes and before 0x0800C33C reads the result: the frame that sets 128 does not count.
        const bool ending = trialEnd != 0;
        cues.beginFrame(); for (int k = 0; k < (fast ? 2 : 1); ++k) trialPass(a);
        if (ending && --trialEnd == 0) stopTrial(a);
    }

    // ---- layout: Character Edit's canvases; the board has the cell size its pictures are made for, so the phone draws it on a larger canvas
    // A cat on the first row stands 0.64 of a cell above its tile and the wall ends 0.125 of a cell below the last one (measured on both mobile looks). The phone's
    // board therefore needs 9.77 cells between the top of the screen and its buttons at 576; the tablet's starts low enough to keep the ears off the title bar.
    static constexpr int kPhoneW = 1152, kPhoneH = 768;
    static FieldLayout field(Skin s) { return s == Disc ? DcEditMode::field : s == Phone ? FieldLayout{260, 46, 70, 1.0f, {kPhoneW / 2.0f, kPhoneH / 2.0f}} : FieldLayout{236, 102, 64, 1.0f, {GW / 2.0f, GH / 2.0f}}; }
    static void boardCanvas(App& a, Skin s, float zoom = 1) { SDL_RenderSetLogicalSize(a.ren, (int)((float)(s == Phone ? 960 : GW) * zoom + 0.5f), (int)((float)(s == Phone ? 640 : GH) * zoom + 0.5f)); }
    static float boardZoom(Skin s) { return s == Phone ? 1.2f : 1.0f; }
    static void canvas(App& a, Skin s) { if (s == Disc) SDL_RenderSetLogicalSize(a.ren, 640, 480); else if (s == Phone) SDL_RenderSetLogicalSize(a.ren, 960, 640); else SDL_RenderSetLogicalSize(a.ren, GW, GH); }
    static SDL_Rect toolBox(Skin s, int t) { return s == Disc ? SDL_Rect{35, 181 + 30 * t, 72, 30} : SDL_Rect{20, 12 + 66 * t, 172, 60}; }
    static constexpr int footer(Skin s) { return s == Tablet ? 598 : 576; }   // the tablet's wall ends at 686 - kTabletY
    static SDL_Rect slotButton(Skin s, int k) { static constexpr int plate[4] = {120, 248, 374, 502}; return s == Disc ? SDL_Rect{plate[k], 410, 123, 50} : SDL_Rect{102 + 170 * k, footer(s), 168, 60}; }   // the disc's four white plates
    static SDL_Rect okBox(Skin s) { return s == Disc ? SDL_Rect{35, 407, 72, 60} : SDL_Rect{784, footer(s), 150, 60}; }
    SDL_Rect kindRow(Skin s, int r) const { const bool few = view == KindList; return s == Disc ? SDL_Rect{180, (few ? 112 : 104) + (few ? 60 : 52) * r, 280, 40} : SDL_Rect{290, (few ? 140 : 124) + (few ? 82 : 72) * r, 380, 60}; }
    // Reserve a full arrow strip above the Disc footer (434 minus its 2px rim).
    static constexpr int discRow = (434 - 2 - 72 - 36) / kShown;
    static constexpr int discBottom = 72 + kShown * discRow;
    static SDL_Rect slotRect(Skin s, int r) {
        constexpr int touchRow = (542 - 92) / kShown;
        return s == Disc ? SDL_Rect{28, 72 + discRow * r, 292, discRow} : SDL_Rect{44, 92 + touchRow * r, 420, touchRow};
    }
    static SDL_Rect slotPicture(Skin s) { return s == Disc ? SDL_Rect{364, discBottom + 18 - 189, 252, 189} : SDL_Rect{520, 206, 384, 300}; }
    static SDL_Rect slotOk(Skin) { return {612, 526, 200, 60}; }
    bool confirmNamedFile() const { return G::named(kind) && (asking == Overwrite || asking == Remove); }
    SDL_Rect messageBox(Skin s) const {
        SDL_Rect r = s == Disc ? SDL_Rect{154, 160, 344, 96 + 10 + kDiscYesNo.h} : SDL_Rect{160, 130, 640, 344};
        // The ROM (0801bca4) overlays the preview but leaves the saved comment visible.
        if (confirmNamedFile()) r.y = slotPicture(s).y;
        return r;
    }
    SDL_Rect answerBox(Skin s, bool yes) const {
        const SDL_Rect r = messageBox(s);
        return s == Disc ? SDL_Rect{kDiscYesNo.x, r.y + 106 + (yes ? 0 : 31), kDiscYesNo.w, yes ? 31 : 30}
                         : SDL_Rect{yes ? 292 : 496, r.y + r.h - 94, 172, 60};
    }

    bool cell(App& a, const SDL_Event& e, Skin s, int& cellX, int& cellY, int& edge) const {
        const bool motion = e.type == SDL_MOUSEMOTION; const FieldLayout f = field(s); float lx = 0, ly = 0; boardCanvas(a, s, boardZoom(s)); ccrWindowToLogical(a.ren, motion ? e.motion.x : e.button.x, motion ? e.motion.y : e.button.y, &lx, &ly);
        const float u = (lx - f.left) / f.cell, v = (ly - f.top) / f.cell; if (u < -0.3f || v < -0.3f || u >= kCols + 0.3f || v >= kRows + 0.3f) return false;
        cellX = std::clamp((int)std::floor(u), 0, kCols - 1); cellY = std::clamp((int)std::floor(v), 0, kRows - 1); const float x = u - (float)cellX, y = v - (float)cellY, d[4] = {y, 1 - y, x, 1 - x};
        edge = (int)(std::min_element(d, d + 4) - d); return true;
    }
    void pointer(App& a, const SDL_Event& e, bool down) override {
        if (page == Name || paused) { GbaCharEditMode::pointer(a, e, down); return; }
        if (down && ccrIsTouchMouse(e)) pencil = false;
        const Skin s = skin(a); int x = 0, y = 0; if (!toCanvas(a, e, s, x, y)) return; const SDL_Point p{x, y}; auto in = [&](const SDL_Rect& r) { return SDL_PointInRect(&p, &r) != 0; }; const bool arrow = s != Disc && in(backRect(s));
        if (view == Board) {
            int px = 0, py = 0, edge = 0;
            if (cell(a, e, s, px, py, edge)) {
                const int tool = toolId(); const bool moved = px != tx || py != ty; if (tool <= G::Play) return; pencil = false;
                if (tool == G::Walls) { if (!down && !moved && edge == heldButton) return; tx = px; ty = py; if (down) { heldButton = edge; painting = true; wall(a, true); } else { heldButton = edge; wall(a, false); } return; }
                if (!down && !moved) return; tx = px; ty = py; if (down) { painting = true; press(a, brush); } return;
            }
            if (!down) return;
            if (arrow || (s == Disc && in({29, 21, 86, 72}))) { back(a); return; }
            if (s == Disc && in({29, 94, 86, 62})) { stepTools(a, x < 72 ? -1 : 1); return; }
            for (int t = 0; t < (int)tools().size(); ++t) if (in(toolBox(s, t))) { setTool(a, t); return; }
            for (int k = 0; k < 4; ++k) if (const int act = action(a, k); has(act) && in(slotButton(s, k))) { if (toolId() <= G::Play) press(a, act); else if (toolId() != G::Walls) { brush = act; a.playSfx(0); } return; }
            return;
        }
        if (!down) return;
        if (view == KindList || view == ChallengeList) {
            if (arrow) { goBack(a); return; }
            if (s == Disc && y >= 434 && y < 476) { if (x >= kDiscBar.x + kBarBack) goBack(a); else if (x >= kDiscBar.x + kBarEnter) pick(a); return; }
            for (int r = 0; r < listRows(); ++r) if (in(kindRow(s, r))) { at = r; pick(a); return; }
        } else if (view == Message) {
            if (asking == NoQuestion) back(a); else if (in(answerBox(s, true))) answerStage(a, true); else if (in(answerBox(s, false))) answerStage(a, false);
        } else if (view == Trial) {
            if (arrow) { back(a); return; }
            for (int k = 0; k < 4; ++k) if (in(slotButton(s, k))) { const int act = action(a, k); if (act == BtnB) back(a); else if (act == BtnA || act == BtnY) { fast = act == BtnY; a.playSfx(0); } return; }
        } else if (view == Slots) {
            if (arrow) { back(a); return; }
            if (s == Disc && y >= 434 && y < 476) { if (x >= kDiscBar.x + kBarBack) back(a); else if (x >= kDiscBar.x + kBarEnter) pickSlot(a); return; }
            const int n = std::min(kShown, fileCount()); const SDL_Rect first = slotRect(s, 0), up{first.x, first.y - 34, first.w, 34}, below{first.x, first.y + first.h * n, first.w, s == Disc ? 36 : 40};
            if (in(slotPicture(s)) || (s != Disc && in(slotOk(s)))) { pickSlot(a); return; }
            if (slotTop > 0 && in(up)) { pageSlots(a, -1); return; } if (slotTop + n < fileCount() && in(below)) { pageSlots(a, 1); return; }
            for (int r = 0; r < n; ++r) if (in(slotRect(s, r))) { slotRow = slotTop + r; stale = true; pickSlot(a); return; }
        }
    }
    void pageSlots(App& a, int by) { const int n = fileCount(); slotTop = std::clamp(slotTop + by * (kShown - 1), 0, n - kShown); slotRow = std::clamp(slotRow, slotTop, slotTop + kShown - 1); stale = true; a.playSfx(0); }

    // ---- drawing
    static bool turning(int t) { return t == G::Walls || t == G::Mice || t == G::Cats || t == G::Solution || t == G::Hatch; }
    bool turns() const { return turning(toolId()); }
    bool has(int k) const { const int t = toolId(); return t == G::Play ? k == BtnA || k == BtnY : t == G::Pits || (t == G::Rockets && kind != G::FourPlayer) ? k <= BtnB : true; }
    std::string caption(App& a, int k) const {
        const int t = toolId(); if (!has(k)) return {};
        if (view == Trial) return {};
        if (t == G::File) { static constexpr int of[4] = {sSave, sLoad, sNew, sDelete}; return word(a, of[k]); }
        if (t == G::Play) return word(a, k == BtnA ? sPlay : sFast);
        if (t == G::Rockets && kind == G::FourPlayer) { static constexpr int of[4] = {sBlue, sRed, sYellow, sGreen}; return word(a, of[k]); }
        if (t == G::Rockets && (kind == G::Team || kind == G::CatSoccer)) return k == BtnA ? word(a, sBlue) + "/" + word(a, sRed) : word(a, sYellow) + "/" + word(a, sGreen);
        return word(a, k == BtnA ? sSet : sDelete);
    }
    static void turn(const Pen& p, float x, float y, float r, int k, SDL_Color c) {   // an arrow: A up, B down, L left, R right
        x += (float)p.ox; y += (float)p.oy; static constexpr float dx[4] = {0, 0, -1, 1}, dy[4] = {-1, 1, 0, 0}; const float u = dx[k], v = dy[k], w = r * 0.32f;
        auto q = [&](float along, float side) { return SDL_FPoint{x + u * along - v * side, y + v * along + u * side}; };
        const SDL_Vertex t[7] = {{q(r, 0), c, {}}, {q(0, -r * 0.85f), c, {}}, {q(0, r * 0.85f), c, {}}, {q(0.5f, -w), c, {}}, {q(0.5f, w), c, {}}, {q(-r, w), c, {}}, {q(-r, -w), c, {}}}; static constexpr int index[9] = {0, 1, 2, 3, 4, 5, 3, 5, 6};
        SDL_RenderGeometry(p.a.ren, nullptr, t, 7, index, 9);
    }
    static std::string spaced(std::string s) { for (size_t i = 0; i < s.size(); ++i) { const unsigned char c = (unsigned char)s[i]; if (c == 0xa0) s[i] = ' '; else if (c >= 0x81 && c <= 0x9f) ++i; } return s; }   // 0xA0 is a no-break space, or the second byte of a kana (netLetters)
    static std::vector<std::string> wrap(const Pen& p, const std::string& t, float px, float room) {   // kana has spaces between its words too; a no-break space keeps a name together
        std::vector<std::string> out; std::string line; size_t i = 0;
        while (i < t.size()) { size_t end = t.find(' ', i); if (end == std::string::npos) end = t.size(); const std::string w = t.substr(i, end - i), longer = line.empty() ? w : line + " " + w; if (!line.empty() && p.width(spaced(longer), px) > room) { out.push_back(line); line = w; } else line = longer; i = end + 1; }
        if (!line.empty()) out.push_back(line); for (std::string& l : out) l = spaced(l); return out;
    }
    void pieces(App& a, const Stage& st, const Sim& sim, const FieldLayout& f, const std::vector<G::Placed>& arrows) {
        const bool fight = kind == G::FourPlayer || kind == G::Team || kind == G::HundredMice || kind == G::CatSoccer, dc = a.dcLook && a.useModels3d(); static constexpr float still[4] = {1, 1, 1, 1};
        a.board(st, kind == G::Puzzle ? 2 : 1, kind == G::Puzzle ? 2 : kind <= G::Team ? 0 : 1, f, App::PreviewLids::None, f.cell == App::phoneField.cell);
        for (const G::Placed& s : arrows) a.arrow(s.x, s.y, s.dir, 0, 0, -1, f);
        a.everyRocket = true; const int* lids = kind == G::FourPlayer || kind == G::Puzzle ? nullptr : ChallengeMode::rocketPartnerLids(kind == G::Team || kind == G::CatSoccer);
        a.drawFieldObjects(sim, shownPrev, 1.0f, fight ? (battle ? battle->puku : still) : nullptr, f, dc, 0, nullptr, -1, lids); a.everyRocket = false;
        a.flushMarkers(f); a.drawFieldSigns(sim, f, dc);
    }
    void refresh(App& a, const G& g) { if (!stale) return; stale = false; shownStage = g.stage(kind); shown = Sim(); shown.battle = kind == G::FourPlayer || kind == G::Team || kind == G::HundredMice || kind == G::CatSoccer; shown.load(shownStage); shownPrev.clear(); a.resetEntityAnim(); }
    void drawBoard(App& a, Skin s) {
        const FieldLayout f = field(s); boardCanvas(a, s, boardZoom(s));
        if (view == Trial) { Sim& t = trialSim(); std::vector<G::Placed> arrows; for (const auto& r : t.arrows) if (r.live) arrows.push_back({r.x, r.y, r.dir}); pieces(a, made.stage(kind), t, f, arrows); }
        else {
            refresh(a, made); a.stepAngles(shown, true); a.cphase.assign(shown.ents.size(), 0.0f); a.cphasePrev = a.cphase; pieces(a, shownStage, shown, f, made.solution());
            // 08013d7c stores a heading per hatch. Only the editing board shows
            // the arrow (8 px outline, 6 px center on a 16 px ROM tile).
            const Pen boardPen{a, s, 0, 0};
            for (const auto& hatch : shown.gens) {
                static constexpr int button[] = {BtnB, BtnX, BtnA, BtnY}; // south, west, north, east
                const float x = f.x(hatch.x + 0.5f), y = f.y(hatch.y + 0.5f);
                turn(boardPen, x, y, f.cell * 4 / 16, button[hatch.dir], kBlack);
                turn(boardPen, x, y, f.cell * 3 / 16, button[hatch.dir], kWhite);
            }
            if (pencil && toolId() > G::Play) { a.bracketStill = true; a.cursorAt(f.x((float)tx + 0.5f), f.y((float)ty + 0.5f), 0, 0, true, f.scale()); a.bracketStill = false; }
        }
        canvas(a, s);
    }
    void drawPicture(App& a, const Pen& p) {   // the marked file: its board, or None
        const SDL_Rect r = slotPicture(p.s); const G* saved = a.made(kind, selectedFile());
        p.fill(r, kBlack); if (!saved) { a.drawNone(p.s == Disc ? 2 : p.s == Phone ? 4 : 1, word(a, sNone), {(float)(r.x + p.ox), (float)(r.y + p.oy), (float)r.w, (float)r.h}); return; }
        refresh(a, *saved); a.stepAngles(shown, true); a.cphase.assign(shown.ents.size(), 0.0f); a.cphasePrev = a.cphase;
        if (p.s == Disc) {
            auto preview = ChallengeSelectMode::preview;
            // Translate the entire projection with the clip, retaining the original scale.
            const float dy = (float)(r.y - 243);
            preview.top += dy; preview.camera.y += dy;
            SDL_RenderSetClipRect(a.ren, &r);
            pieces(a, shownStage, shown, preview, saved->solution());
            SDL_RenderSetClipRect(a.ren, nullptr); return; }
        const float zoom = p.s == Phone ? 2.4f : 2.25f, cellSize = p.s == Phone ? 70.0f : 64.0f; boardCanvas(a, p.s, zoom); const float w = (float)(p.s == Phone ? 960 : GW) * zoom, h = (float)(p.s == Phone ? 640 : GH) * zoom;
        const FieldLayout f{((float)(r.x + p.ox) + (float)r.w * 0.5f) * zoom - 6 * cellSize, ((float)(r.y + p.oy) + (float)r.h * 0.5f) * zoom - 4.5f * cellSize, cellSize, 1.0f, {w / 2, h / 2}}; pieces(a, shownStage, shown, f, saved->solution()); canvas(a, p.s);
    }
    std::string slotName(App& a, int i) const { char n[8]; snprintf(n, sizeof n, " %02d", i + 1); return word(a, kind <= G::Team ? sFourPlayer + kind : kind == G::Puzzle ? sPuzzle : sChallenge) + n; }
    int slotPrompt() const { return slotAction == Save ? sWhereSave : slotAction == Load ? sWhichLoad : sWhichDelete; }
    void slotRows(App& a, const Pen& p, float px, SDL_Color ink, SDL_Color mark) const {
        const int n = std::min(kShown, fileCount()); const SDL_Rect first = slotRect(p.s, 0); const float mid = (float)first.x + (float)first.w * 0.5f;
        for (int r = 0; r < n; ++r) { const SDL_Rect at = slotRect(p.s, r); const int i = fileAt(slotTop + r); p.text(slotName(a, i), (float)at.x + 16, (float)at.y + (float)at.h * 0.5f, px, ink, (float)at.w - 32, 1); if (slotTop + r == slotRow) p.rim({at.x + 4, at.y + 4, at.w - 8, at.h - 8}, 3, mark); }
        if (slotTop > 0) turn(p, mid, (float)first.y - 17, 11, BtnA, ink); if (slotTop + n < fileCount()) turn(p, mid, (float)(first.y + first.h * n) + 18, 11, BtnB, ink);
    }

    void discKinds(App& a, const Pen& p) const {
        discBackground(a); const auto lines = wrap(p, word(a, view == KindList ? sWhichMode : sWhichChallenge), 30, 500); for (size_t i = 0; i < lines.size(); ++i) p.text(lines[i], 320, 36 + 32 * (float)i, 30, kBlack);
        for (int r = 0; r < listRows(); ++r) { const SDL_Rect k = kindRow(Disc, r); const bool on = r == at; p.round({(float)k.x, (float)k.y, (float)k.w, (float)k.h}, 12, on ? kOrange : kPurple); p.text(kindName(a, r), (float)k.x + (float)k.w * 0.5f, (float)k.y + 20, 30, kWhite, (float)k.w - 24); }
        discFoot(a);
    }
    std::string kindName(App& a, int r) const { return r == listRows() - 1 ? netText(lang(a), tBack) : view == ChallengeList ? word(a, sGetMice + r) : word(a, sFourPlayer + r); }
    // The disc's Puzzle Edit, with its pictures, places and shade (DcEditMode::draw). Only the words of other tools and buttons are ours: the list is written again, as each kind of
    // stage has its own, and the plates of File and the rockets lose their words, which speak of puzzles or do not exist on the disc.
    void discTools(App& a, const Pen& p) const {
        static constexpr SDL_Color kGround{150, 183, 177, 255}, kWord{13, 13, 92, 255};
        discArt(a, 4, {17, 0, 96, 255}, {29.3f, 21.2f, 84.9f, 226.0f}, kDiscShade); discArt(a, 4, {145, 1, 96, 254}, {29.3f, 247.2f, 84.9f, 226.1f}, kDiscShade);
        p.fill(37.5f, 183, 67.5f, 234, kGround);
        static constexpr SDL_Rect word[] = {{25, 187, 79, 22}, {25, 220, 79, 24}, {153, 0, 77, 20}, {153, 31, 77, 24}, {153, 65, 77, 24}, {153, 98, 77, 24}, {153, 132, 77, 24}};   // File, Play, Walls, Mice, Cats, Solution, Rockets
        static constexpr float line[] = {197.5f, 230.5f, 8, 41.5f, 75.5f, 109, 142.5f};   // the middle of their capitals
        static_assert(G::File == 0 && G::Rockets == 6);
        const auto list = tools(); for (int t = 0; t < (int)list.size(); ++t) {
            const SDL_Rect r = toolBox(Disc, t); const int id = list[(size_t)t]; const float mid = (float)r.y + 14.5f; constexpr float scale = 0.8846f;
            if (id <= G::Rockets) { const SDL_Rect& w = word[id]; discArt(a, 4, w, {29.3f + (float)(w.x % 128 - 17) * scale, mid + ((float)w.y - line[id]) * scale, (float)w.w * scale, (float)w.h * scale}, kDiscShade); }
            else { const int label = id == G::Hatch ? kCedLblToolHatch : kCedLblToolPits; drawDiscLabel(a, label, 71, mid, kWord, 0, kDcCharEditLabelRects[label].w1 * 0.69f); }
            if (t == now && ticks % 40 < 20) p.rim({r.x + 2, r.y + 2, r.w - 4, r.h - 4}, 2, {255, 16, 16, 255}); }
        if (made.ready(kind, solved)) discArt(a, 6, {0, 0, 64, 64}, {32.8f, 404.8f, 76.8f, 76.8f}, kDiscShade);
    }
    void discPlates(App& a, const Pen& p) const {
        static constexpr SDL_Color kPlate{203, 203, 203, 255};
        const int tool = toolId(); const bool teams = tool == G::Rockets && (kind == G::Team || kind == G::CatSoccer), four = tool == G::Rockets && kind == G::FourPlayer, own = tool == G::File || teams || four;
        const int sheet = tool == G::File || four ? 0 : tool == G::Play ? 1 : turning(tool) ? 2 : 3;
        discArt(a, own ? 3 : sheet, {5, 31, 251, 64}, {113.2f, 401.5f, 259.3f, 65}, kDiscShade); discArt(a, sheet, {0, 159, 253, 64}, {372.5f, 401.5f, 259.4f, 65}, kDiscShade);
        for (int k = 0; k < 4; ++k) {
            const SDL_Rect r = slotButton(Disc, k); const int act = action(a, k);
            if (own && has(act)) {
                int one = -1, two = -1;
                if (tool == G::File) { if (k == BtnB) continue; static constexpr int of[4] = {kCedLblSave, kCedLblLoad, kCedLblPlateCreate, -1}; one = of[act];   // the disc's own "Delete"
                    if (act == BtnX) two = kCedLblPlateNew; }
                else if (four) { static constexpr int of[4] = {kCedLblBtnBlue, kCedLblBtnRed, kCedLblBtnYellow, kCedLblBtnGreen}; one = of[k]; }
                else { one = k == BtnA ? kCedLblPlateBlue : kCedLblPlateYellow; two = k == BtnA ? kCedLblPlateRed : kCedLblPlateGreen; }
                p.fill((float)r.x + 42, (float)r.y + 4, (float)r.w - 47, (float)r.h - 8, kPlate);
                const float x = (float)r.x + 80, y = (float)r.y + 25; auto fit = [](int id, float by) { return std::min(72.0f, kDcCharEditLabelRects[id].w1 * by); };
                if (two >= 0) { drawDiscLabel(a, one, x, y - 10, kBlack, 0, fit(one, 1)); drawDiscLabel(a, two, x, y + 10, kBlack, 0, fit(two, 1)); } else if (one >= 0) drawDiscLabel(a, one, x, y, kBlack, 0, fit(one, 0.92f));
            }
            if (has(act) && (view == Trial ? (act == BtnA || act == BtnY) && fast == (act == BtnY) : !pencil && tool > G::Walls && act == brush)) p.rim({r.x + 2, r.y + 2, r.w - (sheet == 1 && k == BtnX ? 14 : 4), r.h - 4}, 2, kRed);   // the disc's F.F. plate is narrower; the speed, or what a tap puts down
        }
    }
    void discBoard(App& a, const Pen& p) { p.fill({0, 0, 640, 480}, kBlack); drawBoard(a, Disc); discTools(a, p); discPlates(a, p); }
    void discSlots(App& a, const Pen& p) {
        discBackground(a); p.text(word(a, slotPrompt()), 320, 24, 24, kBlack, 614); const SDL_Rect f = slotRect(Disc, 0), all{f.x, f.y, f.w, f.h * kShown};
        p.rim(all, 4, kPurple); p.fill(all, kWhite); slotRows(a, p, 28, kBlack, kRed);
        if (G::named(kind)) { p.round({352, 168, 272, 44}, 12, kPurple); p.round({355, 171, 266, 38}, 10, kWhite); if (const G* g = a.made(kind, selectedFile())) p.text(g->name, 488, 190, 26, kBlack, 250); }
        p.rim(slotPicture(Disc), 5, kPurple); drawPicture(a, p); discFoot(a);
    }
    void discMessage(App& a, const Pen& p) const {
        std::vector<std::string> lines; std::string line; const std::string text = spaced(messageText(a)) + " ";   // 27 letters leave a margin in the disc's window
        for (size_t i = 0, end; (end = text.find(' ', i)) != std::string::npos; i = end + 1) { const std::string w = text.substr(i, end - i); if (w.empty()) continue; if (!line.empty() && line.size() + 1 + w.size() > 27) { lines.push_back(line); line.clear(); } line += (line.empty() ? "" : " ") + w; }
        if (!line.empty()) lines.push_back(line); discWindow(a, p, lines, asking != NoQuestion, messageBox(Disc).y, from == Board ? kDiscShade : (Uint8)255);
    }
    std::string messageText(App& a) const { return word(a, asking == NewBoard ? (int)G::AskNew : asking == Overwrite ? (int)sOverwrite : asking == Remove ? (int)sSureDelete : message); }

    void mobileKinds(App& a, const Pen& p) const {
        const auto lines = wrap(p, word(a, view == KindList ? sWhichMode : sWhichChallenge), 38, 800); for (size_t i = 0; i < lines.size(); ++i) p.text(lines[i], 480, (lines.size() > 1 ? 32.0f : 56.0f) + 42 * (float)i, 38, kInk);
        for (int r = 0; r < listRows(); ++r) p.plate(kindRow(p.s, r), r == at ? 3 : 2, kindName(a, r), kWhite); backArrow(a);
    }
    void mobileBoard(App& a, const Pen& p) {
        const auto list = tools(); for (int t = 0; t < (int)list.size(); ++t) p.plate(toolBox(p.s, t), t == now ? 3 : 2, word(a, sFile + list[(size_t)t]), kWhite);
        drawBoard(a, p.s); if (made.ready(kind, solved) && view != Trial) p.plate(okBox(p.s), 3, word(a, sSaveOk), kWhite, 26);
        if (view == Trial) { p.plate(slotButton(p.s, BtnA), fast ? 5 : 3, word(a, sSlow), fast ? kInk : kWhite); p.plate(slotButton(p.s, BtnB), 5, word(a, sStop), kInk); p.plate(slotButton(p.s, BtnY), fast ? 3 : 5, word(a, sFast), fast ? kWhite : kInk); backArrow(a); return; }
        for (int k = 0; k < 4; ++k) if (has(k)) { const SDL_Rect r = slotButton(p.s, k); const bool on = toolId() > G::Walls && k == brush; const SDL_Color ink = on ? kWhite : kInk; p.plate(r, on ? 3 : 5, turns() ? "" : caption(a, k), ink); if (turns()) turn(p, (float)r.x + (float)r.w * 0.5f, (float)r.y + (float)r.h * 0.5f, 17, k, ink); }
        backArrow(a);
    }
    void mobileSlots(App& a, const Pen& p) {
        p.text(word(a, slotPrompt()), 480, 34, 38, kInk, 900); const SDL_Rect f = slotRect(p.s, 0), all{f.x, f.y, f.w, f.h * kShown}; p.rim(all, 4, kInk); p.fill(all, kWhite); slotRows(a, p, 34, kInk, {238, 156, 17, 255});
        if (G::named(kind) && !confirmNamedFile()) mobileComment(a, p);
        const SDL_Rect r = slotPicture(p.s); p.rim(r, 5, kInk); drawPicture(a, p); p.plate(slotOk(p.s), 3, word(a, slotAction == Save ? sSave : slotAction == Load ? sLoad : sDelete), kWhite); backArrow(a);
    }
    void mobileComment(App& a, const Pen& p) const {
        const SDL_Rect r{520, 126, 384, 60};
        p.rim(r, 4, kInk); p.fill(r, kWhite);
        if (const G* g = a.made(kind, selectedFile())) p.text(g->name, 712, 156, 34, kInk, 364);
    }
    void mobileMessage(App& a, const Pen& p) const {
        p.dim();
        if (confirmNamedFile()) mobileComment(a, p);
        const SDL_Rect r = messageBox(p.s);
        p.frame(0, 480, r.y + r.h / 2, r.w, r.h);
        const auto lines = wrap(p, messageText(a), 36, 540);
        const float mid = (float)r.y + (asking == NoQuestion ? (float)r.h * 0.5f : 130.0f);
        for (size_t i = 0; i < lines.size(); ++i) p.text(lines[i], 480, mid + 42 * ((float)i - 0.5f * (float)(lines.size() - 1)), 36, kInk, 560);
        if (asking != NoQuestion) for (const bool yes : {true, false}) p.plate(answerBox(p.s, yes), yes ? 3 : 2, word(a, yes ? sYes : sNo), kWhite);
    }
    void draw(App& a, float) override {
        const Skin s = skin(a); const Pen p{a, s, s == Tablet ? kTabletX : 0, s == Tablet ? kTabletY : 0}; const View v = view == Message ? (View)from : view; const View kept = view; canvas(a, s); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        if (s != Disc) {
            const bool jigsaw = v != Board && v != Trial;
            if (s == Phone) { a.retBegin(); if (jigsaw || page == Name) a.retTiles(0x24, 9, 0, 0); else a.retTiles(0x1a, 8, 0, 0); }
            else {
                if (jigsaw && a.ssBg.tex) stageJigsaw(a); else { SDL_SetRenderDrawColor(a.ren, 250, 246, 150, 255); SDL_RenderClear(a.ren); if (a.opBg.tex) OptionsMode::background(a); }
                if (a.opHdr.tex) { a.rtex(a.opHdr, 0, 208, 20, a.opHdr.fr[0].w, a.opHdr.fr[0].h); const SDL_Rect cover{320, 23, 192, 32}; SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255); SDL_RenderFillRect(a.ren, &cover); } p.text(word(a, sCreate), 416.0f - (float)p.ox, 38.0f - (float)p.oy, 28, kInk, 186);
            }
        }
        if (page == Name) { if (s == Disc) drawDiscName(a, p); else drawMobileName(a, p); }
        else {
            view = v;   // a message lies over the view it came from
            if (v == Slots) { if (s == Disc) discSlots(a, p); else mobileSlots(a, p); } else if (v == Board || v == Trial) { if (s == Disc) discBoard(a, p); else mobileBoard(a, p); } else if (s == Disc) discKinds(a, p); else mobileKinds(a, p);
            view = kept; if (view == Message) { if (s == Disc) discMessage(a, p); else mobileMessage(a, p); }
        }
        if (!paused) return;
        if (s == Disc) { if (a.cleanPause.show()) { SDL_RenderSetLogicalSize(a.ren, GW, GH); a.drawDcPause(1.1f, -1.0f, pauseQuit); SDL_RenderSetLogicalSize(a.ren, 640, 480); } } else { p.dim(); if (s == Phone) a.retPauseBanner(359, !pauseQuit); else a.drawIpadPauseBanner(!pauseQuit); }
    }
};
