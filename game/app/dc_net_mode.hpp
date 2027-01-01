// The Dreamcast look's online screens. The disc's own pictures, windows, colours, font and places: "How many players on this Dreamcast?" (mode 15's first screen), the lobby's list with its
// two panels on the right (page 3), the green message window (page 7) and the name / password entry with the comment keyboard (page 6), all read from 1ST_READ.BIN and seen in Flycast by
// jumping to these pages. The disc's line went over a modem to one server that is gone, so what the lists offer is this port's: hosting, games nearby, a typed address, rooms, seats and rules.
#pragma once
struct DcNetMode : NetPages {
    DcEditMode kb; Stages stages; int stagesGba = -1;

    static bool available(const App& a) { return a.dcLook && a.dcEditorFiles.tex && a.dcEditorFiles.fr.size() >= 11 && a.dcBiosAnsi.tex && a.dcBiosAnsi.fr.size() == 95; }
    static bool art(const App& a) { return a.dcNet.tex && a.dcNet.fr.size() >= 8 && a.dcModeSelect.tex && a.dcModeSelect.fr.size() == DcModeSelect::FrameCount; }
    explicit DcNetMode(App& a) { begin(a); }
    ~DcNetMode() override { if (kb.titleEntry) SDL_StopTextInput(); }
    bool hasPlayersPage(App& a) const override { return art(a); }
    bool typing() const override { return kb.titleEntry; }
    std::string typed() const override { return kb.titleInput; }
    void openKeyboard(const std::string& text, int most) override {
        kb.titleInput = text; kb.titleCursor = (int)text.size(); kb.titleKey = 32; kb.titlePage = 0; kb.titleConfirmed = false; kb.titleMax = most; kb.titleDone = true; kb.titleX = most > 20 ? 32 : 200; kb.titleWide = most > 20 ? 577 : 12 * most + 1; kb.titleEntry = true; SDL_StartTextInput();
        kb.titleHeader = [this](App& a) { header(a); };
    }
    void tick(App& a) override { ++kb.ticks; NetPages::tick(a); }
    int music() override { return 0; }                  // Mode Select's song goes on; the disc's lobby could not be heard without its server

    bool onBackButton(App& a) override { if (kb.titleEntry) { kb.onBackButton(a); cancelled(a); } else if (window(a)) windowPress(a, false, true); else back(a); return true; }
    void event(App& a, const SDL_Event& e) override {
        if (kb.titleEntry) { kb.event(a, e); if (!kb.titleEntry) { if (kb.titleConfirmed) entered(a); else cancelled(a); } return; }
        const MenuPress press(e); const bool start = e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_START;
        if (press.ok || press.cancel || press.dx || press.dy || press.page) {
            if (window(a)) { windowPress(a, press.ok, press.cancel); return; } if (press.cancel) { back(a); return; }
            if (press.dy) move(a, press.dy); else if (press.page && page != Players) { const int n = (int)rows(a).size(); sel = std::clamp(sel + 12 * press.page, 0, std::max(0, n - 1)); a.playSfx(0); }
            else if (press.dx && page == Rules) act(a, press.dx); else if (press.ok) { if (page == Players) choosePlayers(a, sel + 1); else if (start && page == Room) back(a); else act(a); } return;
        }
        if (e.type == SDL_MOUSEWHEEL && e.wheel.y && !window(a) && page != Players) { const int n = (int)rows(a).size(); sel = std::clamp(sel - (e.wheel.y > 0 ? 1 : -1), 0, std::max(0, n - 1)); return; }
        const bool click = e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT; if (!click && (e.type != SDL_MOUSEMOTION || ccrIsTouchMouse(e))) return;
        float x, y; SDL_RenderSetLogicalSize(a.ren, 640, 480); ccrWindowToLogical(a.ren, click ? e.button.x : e.motion.x, click ? e.button.y : e.motion.y, &x, &y); auto in = [&](float l, float t, float w, float h) { return x >= l && x < l + w && y >= t && y < t + h; };
        if (window(a)) { if (click) windowPress(a, !message.empty(), message.empty()); return; }
        if (page == Players) {
            for (int i = 0; i < 3; ++i) if (in(150.0f + 56 * i, 194.0f + 68 * i, 200, 50)) { if (sel != i) { sel = i; a.playSfx(0); } if (click) choosePlayers(a, i + 1); return; }
            if (click && in(16, 340, 150, 98)) { if (y >= 406) back(a); else choosePlayers(a, sel + 1); } return;
        }
        const auto v = rows(a); const int row = ((int)y - 113) / 26; if (in(32, 113, 264, 312) && top + row < (int)v.size()) { if (sel != top + row) { sel = top + row; if (!click) a.playSfx(0); } if (click) act(a, v[(size_t)sel].act == Rule ? x < 164 ? -1 : 1 : 0); return; }
        if (click && in(130, 88, 68, 25) && top > 0) { sel = top = std::max(0, top - 6); a.playSfx(0); } else if (click && in(130, 430, 68, 28) && top + 12 < (int)v.size()) { top = std::min((int)v.size() - 12, top + 6); sel = std::max(sel, top); a.playSfx(0); }
        else if (click && in(344, 356, 124, 90)) { if (y >= 416) back(a); else act(a); }
    }
    // ---- drawing (640 x 480)
    static void text(App& a, const std::string& s, float x, float y, SDL_Color c = {230, 230, 230, 255}) {
a.dcText(s, x, y, c);
    }
    static void centred(App& a, const std::string& s, float y, SDL_Color c = {0, 0, 0, 255}) { size_t from = 0; while (from <= s.size()) { size_t end = s.find('\n', from); if (end == std::string::npos) end = s.size(); const std::string l = s.substr(from, end - from); text(a, l, std::floor(320 - 6.0f * (float)l.size()), y, c); y += 24; from = end + 1; } }
    static void box(App& a, int l, int t, int r, int b, SDL_Color c) {   // a window with the disc's light blue frame (0x8c04e460)
        const Sheet& f = a.dcEditorFiles; const float x = (float)l, y = (float)t, w = (float)(r - l), h = (float)(b - t);
        auto piece = [&](int k, float px, float py, float sx, float sy) { const SDL_FRect d{px, py, 8 * sx, 8 * sy}; SDL_RenderCopyF(a.ren, f.tex, &f.fr[(size_t)k], &d); };
        piece(7, x - 6, y - 6, 1, 1); piece(3, x, y - 6, w / 8, 1); piece(8, x + w - 2, y - 6, 1, 1); piece(6, x + w - 2, y, 1, h / 8); piece(9, x + w - 2, y + h - 2, 1, 1); piece(4, x, y + h - 2, w / 8, 1); piece(10, x - 6, y + h - 2, 1, 1); piece(5, x - 6, y, 1, h / 8);
        SDL_SetRenderDrawBlendMode(a.ren, SDL_BLENDMODE_NONE); SDL_SetRenderDrawColor(a.ren, c.r, c.g, c.b, 255); const SDL_FRect d{x, y, w, h}; SDL_RenderFillRectF(a.ren, &d);
    }
    static void triangle(App& a, float x0, float y0, float x1, float y1, float x2, float y2) { const SDL_Color c{255, 0, 0, 255}; const SDL_Vertex v[3] = {{{x0, y0}, c, {}}, {{x1, y1}, c, {}}, {{x2, y2}, c, {}}}; SDL_RenderGeometry(a.ren, nullptr, v, 3, nullptr, 0); }
    static constexpr SDL_Color kPanel{8, 8, 128, 255}, kGreen{32, 128, 32, 255}, kWait{0, 100, 0, 255}, kInk{0, 0, 0, 255};
    void header(App& a) const {                         // above the keyboard: page 6's lines and boxes
        const SDL_Rect upper{200, 120, 193, 25}; const bool second = ask == AskGamePassword || ask == AskRoomPassword;
        if (second) { SDL_SetRenderDrawColor(a.ren, 8, 8, 128, 255); SDL_RenderFillRect(a.ren, &upper); text(a, gameName, 200, 120); centred(a, "You can set a password for your room.", 158); centred(a, "[NOTE] Once a password is set, only those\nwho know the password can enter your room.", 222); return; }
        centred(a, ask == AskJoin ? "Password is required to enter this room.\nEnter password." : ask == AskName ? "Enter your name." : ask == AskAddress ? "Enter the address of the server." : "Enter room name.", ask == AskJoin ? 134.0f : 158.0f);
    }
    void put(App& a, int f, float x, float y) const { const SDL_Rect& r = a.dcNet.fr[(size_t)f]; const SDL_FRect d{x, y, (float)r.w, (float)r.h}; SDL_RenderCopyF(a.ren, a.dcNet.tex, &r, &d); }
    // "on this Dreamcast?" reads "on this device?": the picture's ground is drawn over its two lines and both are written anew (tools/gen_dc_net_question.py).
    void drawQuestion(App& a) const {
        put(a, 1, 168, 96); SDL_Texture* text = a.dcJapanese ? nullptr : a.ensureDcNetQuestion(); if (!text) return;
        const SDL_Rect& r = a.dcNet.fr[1];
        for (const auto& [x, w, clean, y, h] : {std::array<int, 5>{13, 225, 12, 13, 26}, std::array<int, 5>{44, 238, 39, 40, 24}}) { const SDL_Rect src{r.x + x, r.y + clean, w, 1}; const SDL_FRect to{168.0f + (float)x, 96.0f + (float)y, (float)w, (float)h}; SDL_RenderCopyF(a.ren, a.dcNet.tex, &src, &to); }
        const SDL_FRect at{168, 96, kDcNetQuestionW, kDcNetQuestionH}; SDL_RenderCopyF(a.ren, text, nullptr, &at);
    }
    void drawPlayers(App& a) const {
        put(a, 0, 17, 32); drawQuestion(a); put(a, 2, 16, 340); const Sheet& m = a.dcModeSelect; const int can = canPlay(a); static constexpr float lx[3] = {192, 240, 304};
        for (int i = 0; i < 3; ++i) { const float x = 160.0f + 56 * i, y = 200.0f + 68 * i; const SDL_Rect& r = m.fr[i == sel ? DcModeSelect::YellowRocket : DcModeSelect::BlueRocket]; const SDL_FRect d{x, y, (float)r.w * 0.9f, (float)r.h};
            SDL_SetTextureAlphaMod(m.tex, i < can ? 255 : 102); if (i >= can) SDL_SetTextureColorMod(m.tex, 255, 60, 255); SDL_RenderCopyF(a.ren, m.tex, &r, &d); SDL_SetTextureAlphaMod(m.tex, 255); SDL_SetTextureColorMod(m.tex, 255, 255, 255);   /* the pale rockets are redder: (149,132,175) on the gray in Flycast */ put(a, 3 + i, lx[i], 208.0f + 64 * i); }
        const SDL_Rect& c = m.fr[(size_t)(DcModeSelect::Cursor + DcModeSelect::cursorFrame((unsigned)ticks))]; const SDL_FRect d{160.0f + 56 * sel - 90, 200.0f + 68 * sel - 16, (float)c.w, (float)c.h}; SDL_RenderCopyF(a.ren, m.tex, &c, &d);
    }
    std::string info(App& a, const std::vector<Row>& v) const {   // the lower panel
        net::Online& o = a.online; const net::Client* c = o.client(); const Row* r = sel < (int)v.size() ? &v[(size_t)sel] : nullptr;
        if (page == Servers && r && r->act == Found && r->arg < (int)o.finder.found.size()) { const auto& f = o.finder.found[(size_t)r->arg]; return "Players: " + std::to_string(f.players) + "\nPing: " + std::to_string((int)f.ping) + " ms" + (f.sameVersion ? "" : "\n\nThis game has a\ndifferent version."); }
        if (page == Servers) return o.finder.found.empty() ? "Looking for games in\nyour network..." : "Games in your network: " + std::to_string(o.finder.found.size());
        if (page == Seat && c) return fit(seatName(a, seat), 24) + "\n" + (c->room.seats[seat].kind == net::SeatInfo::Open ? "A computer plays here if\nno one joins." : pingText(a, seat)); if (page == Reasons) return fit(o.knownName(who), 24);
        if (page == Rooms && c) return "Connected.\nPing: " + std::to_string((int)c->ping()) + " ms";
        if (page == Room && c) { const MatchRules& m = c->room.rules; std::string t = m.team ? "Team Battle" : "4P Battle"; t += ", stage " + ruleValue(a, m, 1) + "\n" + ruleValue(a, m, 3) + ", speed " + ruleValue(a, m, 5) + ", wins " + ruleValue(a, m, 4);
            if (m.needsRom()) t += "\nGBA rules: every player\nneeds the GBA game."; else if (o.hosting()) t += o.ownPassword() ? "\nLocked. Your address:" : "\nYour address:";
            if (o.hosting() && !m.needsRom()) { const auto s = o.mapper.state(); t += "\n" + net::addressText(s == net::PortMapper::Open ? o.mapper.outside() : o.hostAddress()); t += s == net::PortMapper::Open ? "\nOpen to the internet" : s == net::PortMapper::Trying ? "\nAsking your router..." : "\nOnly in your network"; } return t; }
        return "";
    }
    void draw(App& a, float) override {
        SDL_RenderSetLogicalSize(a.ren, 640, 480); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren);
        if (kb.titleEntry && message.empty()) { kb.drawTitleEntry(a); return; }
        SDL_RenderCopy(a.ren, a.dcEditorFiles.tex, &a.dcEditorFiles.fr[0], nullptr);
        if (window(a)) {
            box(a, 32, 88, 608, 400, kWait); const std::string t = !message.empty() ? message : busyText(a); const int lines = 1 + (int)std::count(t.begin(), t.end(), '\n'); centred(a, t, 244.0f - 12 * lines, {230, 230, 230, 255});
            if (art(a)) { if (!message.empty()) put(a, 7, 540, 420); else { const SDL_Rect& r = a.dcNet.fr[6]; const SDL_Rect src{r.x, r.y + 64, r.w, 30}, edge{r.x, r.y, r.w, 4}; const SDL_FRect d{489, 424, (float)r.w, 30}, e{489, 420, (float)r.w, 4}; SDL_RenderCopyF(a.ren, a.dcNet.tex, &src, &d); SDL_RenderCopyF(a.ren, a.dcNet.tex, &edge, &e); } } return;
        }
        if (page == Players && art(a)) { drawPlayers(a); return; } if (page == Players) { page = Servers; a.online.look(true); }
        const auto v = rows(a); const int n = (int)v.size(); sel = std::clamp(sel, 0, std::max(0, n - 1)); if (sel < top) top = sel; if (sel > top + 11) top = sel - 11; top = std::clamp(top, 0, std::max(0, n - 12));
        box(a, 32, 56, 296, 84, kPanel); text(a, title(a), 40, 58); box(a, 32, 88, 296, 456, kPanel);
        if (n) { SDL_SetRenderDrawColor(a.ren, kGreen.r, kGreen.g, kGreen.b, 255); const SDL_Rect h{32, 113 + 26 * (sel - top), 264, 28}; SDL_RenderFillRect(a.ren, &h); }
        for (int i = 0; i < 12 && top + i < n; ++i) { const Row& r = v[(size_t)(top + i)]; const SDL_Color c = r.on ? SDL_Color{230, 230, 230, 255} : SDL_Color{150, 150, 170, 255}; const float y = 115.0f + 26 * i; text(a, r.left, 32, y, c); if (!r.right.empty()) text(a, r.right, 292 - 12.0f * (float)r.right.size(), y, c); }   // the frame starts at 294
        if (top > 0) triangle(a, 140, 112, 164, 88, 188, 112); if (top + 12 < n) triangle(a, 140, 432, 164, 456, 188, 432);
        box(a, 312, 88, 608, 208, kPanel); if (n) { const std::string& t = v[(size_t)sel].about; const size_t cut = t.find('\n'); text(a, "ABOUT " + t.substr(0, cut), 316, 88); if (cut != std::string::npos) text(a, t.substr(cut + 1), 316, 112); }
        box(a, 312, 224, 608, 344, kPanel); text(a, info(a, v), 316, 224);
        if (art(a)) put(a, 6, 344, 356);
        if (page == Rules) drawStage(a);
    }
    void drawStage(App& a) {                            // the chosen stage in the lower panel
        const MatchRules& r = shownRules(a); if (stagesGba != r.gbaBoards) { stages.list.clear(); stagesGba = r.gbaBoards; loadBattleBoards(a.root, stages, r.gbaBoards); }
        if (r.stage == 24) { text(a, "Stage ?\n\nThe game chooses the\nstage by chance.", 316, 224); return; } if ((size_t)r.stage >= stages.list.size()) return;
        text(a, "Stage\n" + std::to_string(r.stage + 1), 316, 224);
        static constexpr FieldLayout small{446.0f * 1.6f, 230.0f * 1.6f, 12.0f * 1.6f, 218.0f / 215.0f}; Sim pieces; pieces.load(stages.list[r.stage].st); std::vector<std::pair<float, float>> at; SDL_RenderSetLogicalSize(a.ren, GW, GH); a.board(stages.list[r.stage].st, 0, 0, small); a.drawFieldObjects(pieces, at, 1.f, nullptr, small, true); SDL_RenderSetLogicalSize(a.ren, 640, 480);
    }
};
