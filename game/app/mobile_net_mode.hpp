// The Mobile look's online screens, Phone and Tablet. The room is the original player screen (PlayerSelectScreen's player pane: team banner, four panes, Human / Computer, the two buttons whose
// labels change to Cancel / Disconnect while connected); the lists, messages and names lie on the same jigsaw in the game's own frames and plates. Host and Join there open these screens.
#pragma once
struct MobileNetMode : NetPages {
    using Kit = GbaCharEditMode; using Pen = Kit::Pen;
    static constexpr SDL_Color kInk{33, 32, 110, 255}, kWhite{255, 255, 255, 255}, kOrange{238, 156, 17, 255};
    static constexpr int kRows = 7;
    bool keyboard = false; std::string text; int cursor = 0, most = 16, keyRow = 2, keyCol = 0, keyPage = 0; int pressY = -1, pressTop = 0; bool dragged = false, noKana = false;

    static bool available(App& a) { return !a.dcLook && BattleSetupMode::available(a); }
    MobileNetMode(App& a, bool host) { noKana = !a.dcBiosSjis.tex; begin(a); if (host && page == Servers && !failed && a.online.stage() == net::Online::Closed) { sel = a.online.canReturn() ? 1 : 0; open(AskGame, a.online.saved.game, 16); } }
    ~MobileNetMode() override { if (keyboard) SDL_StopTextInput(); }
    int words(App& a) const override { return a.lang == 5 && noKana ? 0 : a.lang; }
    const char* home() const override { return "BATTLE"; }
    int music() override { return 5; }                  // the player screen's song
    static bool phone(App& a) { return a.retReady(); }

    // ---- the keyboard, as in Character Edit
    bool typing() const override { return keyboard; }
    std::string typed() const override { return text; }
    void openKeyboard(const std::string& t, int n) override { text = t; cursor = (int)t.size(); most = n; keyRow = 2; keyCol = 0; keyPage = 0; keyboard = true; SDL_StartTextInput(); }
    void closeKeyboard(App& a, bool ok) { keyboard = false; SDL_StopTextInput(); if (ok) entered(a); else { a.playSfx(3); cancelled(a); } }
    void type(App& a, char c) { if ((int)text.size() >= most || c < 0x20 || c > 0x7e) return; text.insert((size_t)cursor++, 1, c); a.playSfx(1); }
    void erase(App& a, bool ahead) { if (ahead ? cursor >= (int)text.size() : cursor <= 0) return; if (!ahead) --cursor; text.erase((size_t)cursor, 1); a.playSfx(1); }
    void step(App& a, int d) { const int to = std::clamp(cursor + d, 0, (int)text.size()); if (to != cursor) { cursor = to; a.playSfx(0); } }
    void moveKey(App& a, int dx, int dy) {
        if (dy) { keyRow = (keyRow + dy + 6) % 6; if (keyRow == 0) keyCol = std::max(keyCol, 12); if (Kit::wideRow(keyRow)) keyCol = std::min(keyCol, 14); }
        const int first = keyRow == 0 ? 12 : 0, count = (Kit::wideRow(keyRow) ? 15 : 16) - first; if (dx) keyCol = first + (keyCol - first + dx + count) % count; a.playSfx(0);
    }
    void pushKey(App& a) {
        if (keyRow == 0) { if (keyCol == 12) step(a, -1); else if (keyCol == 13) step(a, 1); else erase(a, false); return; }
        if (Kit::wideRow(keyRow) && keyCol >= 14) { if (keyRow == 1) erase(a, true); else if (keyRow == 4) type(a, ' '); else closeKeyboard(a, true); return; } type(a, Kit::keys(keyPage, keyRow)[keyCol]);
    }
    void keyboardEvent(App& a, const SDL_Event& e) {
        if (e.type == SDL_TEXTINPUT) { for (const char* c = e.text.text; *c; ++c) type(a, *c); return; }
        if (e.type == SDL_KEYDOWN) switch (e.key.keysym.sym) {
            case SDLK_LEFT: step(a, -1); return; case SDLK_RIGHT: step(a, 1); return; case SDLK_HOME: step(a, -99); return; case SDLK_END: step(a, 99); return; case SDLK_BACKSPACE: erase(a, false); return; case SDLK_DELETE: erase(a, true); return;
            case SDLK_RETURN: case SDLK_KP_ENTER: if (!e.key.repeat) closeKeyboard(a, true); return; case SDLK_ESCAPE: case SDLK_AC_BACK: closeKeyboard(a, false); return;
            case SDLK_v: if (e.key.keysym.mod & KMOD_CTRL) if (char* clip = SDL_GetClipboardText()) { for (const char* c = clip; *c; ++c) type(a, *c); SDL_free(clip); } return; default: return; }
        if (e.type == SDL_CONTROLLERBUTTONDOWN) switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: moveKey(a, -1, 0); return; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: moveKey(a, 1, 0); return; case SDL_CONTROLLER_BUTTON_DPAD_UP: moveKey(a, 0, -1); return; case SDL_CONTROLLER_BUTTON_DPAD_DOWN: moveKey(a, 0, 1); return;
            case SDL_CONTROLLER_BUTTON_A: pushKey(a); return; case SDL_CONTROLLER_BUTTON_B: closeKeyboard(a, false); return; case SDL_CONTROLLER_BUTTON_X: erase(a, false); return; case SDL_CONTROLLER_BUTTON_START: closeKeyboard(a, true); return;
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: keyPage ^= 1; a.playSfx(0); return; default: return; }
        int x, y; if (e.type != SDL_MOUSEBUTTONDOWN || e.button.button != SDL_BUTTON_LEFT || !at(a, e, x, y, true)) return; const SDL_Point p{x, y}; auto in = [&](const SDL_Rect& r) { return SDL_PointInRect(&p, &r); };
        const Kit::Skin s = skin(a); for (int r = 0; r < 6; ++r) for (int c = r == 0 ? 12 : 0; c < (Kit::wideRow(r) ? 15 : 16); ++c) if (in(Kit::keyRect(s, r, c))) { keyRow = r; keyCol = c; pushKey(a); return; }
        if (in(Kit::backRect(s))) closeKeyboard(a, false); else if (in(Kit::shiftRect())) { keyPage ^= 1; a.playSfx(0); }
    }

    // ---- places. The lists use Character Edit's 960 x 640 layout; the room uses the whole original canvas (960 x 640 or 1024 x 768)
    static Kit::Skin skin(App& a) { return phone(a) ? Kit::Phone : Kit::Tablet; }
    static Pen pen(App& a, bool inset) { const bool move = inset && !phone(a); return Pen{a, skin(a), move ? Kit::kTabletX : 0, move ? Kit::kTabletY : 0}; }
    static bool at(App& a, const SDL_Event& e, int& x, int& y, bool inset) {
        if (phone(a)) return a.retPoint(e, x, y); float lx = 0, ly = 0; const bool motion = e.type == SDL_MOUSEMOTION; SDL_RenderSetLogicalSize(a.ren, GW, GH); ccrWindowToLogical(a.ren, motion ? e.motion.x : e.button.x, motion ? e.motion.y : e.button.y, &lx, &ly);
        x = (int)std::floor(lx) - (inset ? Kit::kTabletX : 0); y = (int)std::floor(ly) - (inset ? Kit::kTabletY : 0); return true;
    }
    static SDL_Rect rowRect(int r) { return {24, 112 + 60 * r, 508, 56}; }
    static constexpr SDL_Rect kList{20, 96, 540, 448}, kInfo{580, 96, 360, 448}, kUp{522, 100, 60, 90}, kDown{522, 450, 60, 90}, kOk{374, 384, 212, 60};
    static SDL_Rect pane(bool ph, int p) { return ph ? SDL_Rect{46 + 222 * p, 150, 200, 390} : SDL_Rect{222 + 151 * p, 208, 128, 290}; }
    static SDL_Rect button(bool ph, int k) { return ph ? SDL_Rect{k ? 560 : 84, 574, 306, 60} : SDL_Rect{k ? 634 : 84, 560, 306, 60}; }   // the original Host and Join buttons
    static SDL_Rect corner(bool ph, int k) { return ph ? SDL_Rect{k ? 876 : 0, 556, 84, 84} : SDL_Rect{k ? 940 : 0, 684, 84, 84}; }

    bool onBackButton(App& a) override { if (keyboard) closeKeyboard(a, false); else if (window(a)) windowPress(a, false, true); else back(a); return true; }
    void event(App& a, const SDL_Event& e) override {
        if (keyboard) { keyboardEvent(a, e); return; }
        if (const MenuPress press(e); press.ok || press.cancel || press.dx || press.dy || press.page) {
            if (window(a)) { windowPress(a, press.ok, press.cancel); return; } if (press.cancel) { back(a); return; }
            if (page == Room) { roomKey(a, press); return; }
            if (press.dy) move(a, press.dy); else if (press.page) { const int n = (int)rows(a).size(); sel = std::clamp(sel + kRows * press.page, 0, std::max(0, n - 1)); a.playSfx(0); } else if (press.dx) act(a, press.dx); else act(a); return;
        }
        if (e.type == SDL_MOUSEWHEEL && e.wheel.y && !window(a) && page != Room) { const int n = (int)rows(a).size(); sel = std::clamp(sel - (e.wheel.y > 0 ? 1 : -1), 0, std::max(0, n - 1)); return; }
        const bool down = e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT, up = e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT, motion = e.type == SDL_MOUSEMOTION; if (!down && !up && !motion) return;
        int x, y; if (!at(a, e, x, y, page != Room || window(a))) return; const SDL_Point p{x, y}; auto in = [&](const SDL_Rect& r) { return SDL_PointInRect(&p, &r); };
        if (window(a)) { if (down && in(kOk)) windowPress(a, !message.empty(), message.empty()); return; }
        if (page == Room) { if (down) roomTap(a, p); return; }
        const auto v = rows(a); const int n = (int)v.size();
        if (down) {
            if (in(Kit::backRect(skin(a)))) { back(a); return; } if (n > kRows && in(kUp)) { scroll(n, top - kRows + 1); a.playSfx(0); return; } if (n > kRows && in(kDown)) { scroll(n, top + kRows - 1); a.playSfx(0); return; }
            if (in(kList)) { pressY = y; pressTop = top; dragged = false; } return;
        }
        if (motion) { if (pressY >= 0 && n > kRows) { if (std::abs(y - pressY) > 16) dragged = true; if (dragged) scroll(n, pressTop - (int)std::lround((float)(y - pressY) / 60.0f)); } else if (pressY < 0 && !ccrIsTouchMouse(e)) for (int i = 0; i < kRows && top + i < n; ++i) if (in(rowRect(i)) && sel != top + i) { sel = top + i; a.playSfx(0); } return; }
        if (pressY >= 0 && !dragged) for (int i = 0; i < kRows && top + i < n; ++i) if (in(rowRect(i))) { sel = top + i; pressY = -1; act(a, v[(size_t)sel].act == Rule || v[(size_t)sel].act == People ? x < 290 ? -1 : 1 : 0); return; } pressY = -1;
    }
    void scroll(int n, int to) { top = std::clamp(to, 0, std::max(0, n - kRows)); sel = std::clamp(sel, top, top + kRows - 1); }
    static int rowOf(const std::vector<Row>& v, Act what, int arg = -1) { for (size_t i = 0; i < v.size(); ++i) if (v[i].act == what && (arg < 0 || v[i].arg == arg)) return (int)i; return -1; }
    void press(App& a, int row) { if (row >= 0) { sel = row; act(a); } }
    void roomKey(App& a, const MenuPress& k) {          // Start (or the note), the four seats, Rules, Exit: rows 0, 1-4, 5, 6
        if (k.ok) { act(a); return; } int to = sel; const bool seat = sel >= 1 && sel <= 4;
        if (seat) { if (k.dx) to = std::clamp(sel + k.dx, 1, 4); else if (k.dy > 0) to = sel <= 2 ? 6 : 5; else if (k.dy < 0) to = sel; } else if (k.dy < 0) to = sel == 6 ? 1 : sel == 5 ? 3 : 4; else if (k.dx) { static constexpr int order[3] = {6, 5, 0}; const int i = sel == 6 ? 0 : sel == 5 ? 1 : 2; to = order[std::clamp(i + k.dx, 0, 2)]; }
        if (to != sel) { sel = to; a.playSfx(0); }
    }
    void roomTap(App& a, SDL_Point p) {
        const bool ph = phone(a); const auto v = rows(a); if (v.size() < 7) return; auto in = [&](const SDL_Rect& r) { return SDL_PointInRect(&p, &r); };
        if (in(corner(ph, 0))) { back(a); return; } if (in(corner(ph, 1))) { press(a, 0); return; } if (in(button(ph, 0))) { press(a, 6); return; } if (in(button(ph, 1))) { press(a, 5); return; } for (int s = 0; s < 4; ++s) if (in(pane(ph, s))) { press(a, 1 + s); return; }
    }

    // ---- drawing
    void background(App& a) const {
        if (phone(a)) { a.retBegin(); a.retTiles(0x24, 9, 0, 0); return; }
        SDL_RenderSetLogicalSize(a.ren, GW, GH); SDL_SetRenderDrawColor(a.ren, 0, 0, 0, 255); SDL_RenderClear(a.ren); stageJigsaw(a);
    }
    void heading(App& a, const std::string& t) const {
        if (phone(a)) { pen(a, true).plate({40, 16, 400, 60}, 5, t, kInk, 36); return; }
        if (a.opHdr.tex) { a.rtex(a.opHdr, 0, 208, 40, a.opHdr.fr[0].w, a.opHdr.fr[0].h); const SDL_Rect word{320, 43, 192, 32}; SDL_SetRenderDrawColor(a.ren, 255, 255, 255, 255); SDL_RenderFillRect(a.ren, &word); }   // the title bar with this page's name over the word "Options"
        pen(a, false).text(t, 416, 58, 28, kInk, 190);
    }
    void arrows(App& a, bool forward) const {
        if (phone(a)) { a.retQuad(0x19, 0, 0, 556); if (forward) a.retQuad(0x19, 1, 876, 556); return; }
        if (Sheet* s = a.imgSheet(17)) for (int k = 0; k < (forward ? 2 : 1); ++k) a.imgQuad(*s, k, k ? 967 : 0, 711, s->sz[(size_t)k].x, s->sz[(size_t)k].y);
    }
    static void paragraph(const Pen& p, const std::string& t, float x, float y, float px, SDL_Color c, float maxW, int align = 0, float step = 1.1f) { size_t from = 0; while (from <= t.size()) { size_t end = t.find('\n', from); if (end == std::string::npos) end = t.size(); p.text(t.substr(from, end - from), x, y, px, c, maxW, align); y += px * step; from = end + 1; } }
    std::string help(App& a, const Row& r) const { return r.act == Kick ? t(a, tKickHelp) : r.act == KeepOut ? t(a, tKeepOutHelp) : r.act == Report ? t(a, tReportHelp) : r.act == Block ? t(a, a.online.blocked(page == Seat ? room(a)->members[room(a)->seats[seat].member].who : who) ? tUnblockHelp : tBlockHelp) : std::string(); }
    std::string about(App& a) const {                   // the right-hand panel
        net::Online& o = a.online; const net::Client* c = o.client(); const auto v = rows(a); const Row* r = sel < (int)v.size() ? &v[(size_t)sel] : nullptr;
        if (page == Servers && r && r->act == Found && r->arg < (int)o.finder.found.size()) { const auto& f = o.finder.found[(size_t)r->arg]; return t(a, tPlayer) + ": " + std::to_string(f.players) + "/4\nPing: " + std::to_string((int)f.ping) + " ms" + (f.sameVersion ? "" : "\n" + t(a, tUpdate)); }
        if ((page == Servers && r && r->act == HideMine)) return t(a, tAddressHelp); if (page == Warn) return t(a, tBlockedThere); if (page == Person && r) if (const std::string s = help(a, *r); !s.empty()) return s; if (page == Met || page == Person || (page == Servers && r && r->act == OpenMet)) return t(a, tBlockHelp); if (page == Reasons) return o.knownName(who);
        if (page == Servers) return o.finder.found.empty() ? t(a, tLooking) : t(a, tFound, std::to_string(o.finder.found.size()));
        if (page == Rooms && c) return "Ping: " + std::to_string((int)c->ping()) + " ms"; if (page == Seat && c) { const std::string s = r ? help(a, *r) : std::string(); return seatName(a, seat) + (s.empty() ? s : "\n\n" + s); } if (page == Leave && c) { std::string s = c->room.name; for (int k = 0; k < 4; ++k) s += "\n" + std::to_string(k + 1) + "  " + seatName(a, k); return s; } return "";
    }
    std::string roomInfo(App& a) const {                // under the four players: how to reach the host, and what the game needs
        net::Online& o = a.online; const net::Client* c = o.client(); if (!c) return ""; const MatchRules& m = c->room.rules; std::string s;
        if (o.hosting()) { const auto st = o.mapper.state(); s = t(a, tYourAddress) + " " + net::addressText(st == net::PortMapper::Open ? o.mapper.outside() : o.hostAddress()) + "  (" + t(a, st == net::PortMapper::Open ? tToInternet : st == net::PortMapper::Trying ? tAskingRouter : tOnlyNetwork) + (o.ownPassword() ? ", " + t(a, tNeedsPassword) : "") + ")"; } else s = t(a, tHostStarts);
        if (m.needsRom()) { std::string g = t(a, tGbaNeeded); std::replace(g.begin(), g.end(), '\n', ' '); s += "\n" + g; } return s;
    }
    void drawRoom(App& a) const {
        const bool ph = phone(a); const net::Client* c = a.online.client(); if (!c) return; const net::RoomInfo& r = c->room; const Pen p = pen(a, false); const std::string right = t(a, tRules);
        if (ph) {
            a.retQuad(0x2b, r.rules.team ? 1 : 0, 24, 8); const bool ja = a.lang == 5; const SDL_Color ink{0, 0, 0, 255};
            for (int s = 0; s < 4; ++s) a.retQuad(0x2c, s, 30.0f + 222.0f * (float)s, 100);
            for (int s = 0; s < 4; ++s) { const int kind = r.seats[s].kind; const float x = 62.0f + 222.0f * (float)s;
                for (int k = 0; k < 2; ++k) { a.retQuad(0x2d, kind == (k ? net::SeatInfo::Computer : net::SeatInfo::Person) ? 3 : 2, x, k ? 250.0f : 162.0f); if (k || kind != net::SeatInfo::Person) a.retPrint(0, a.retText(0x222 + k), x + 77, (k ? 250.0f : 162.0f) + (ja ? 10.35f : 5.4f), ink, 1.1f, 0, 152); }
                a.retQuad(0x2d, 1, 74.0f + 222.0f * (float)s, 302); }
            for (int k = 0; k < 2; ++k) a.retQuad(0x13, sel == 6 - k ? 3 : 2, k ? 560.0f : 84.0f, 574); a.retPrint(0, a.retText(0x221), 237, ja ? 586.5f : 582.0f, kWhite, 1.5f, 0, 240);
        } else {
            PlayersFrame f; f.state = 0x25; f.team = r.rules.team; f.draw(a, [](int) {}); Sheet *panes = a.imgSheet(35), *labels = a.imgSheet(36), *buttons = a.imgSheet(12); if (!panes || !labels || !buttons) return;
            auto quad = [&](Sheet& s, int k, int x, int y) { if (k < (int)s.sz.size()) a.imgQuad(s, k, x, y, s.sz[(size_t)k].x, s.sz[(size_t)k].y); }; int x = 213; for (int s = 0; s < 4; ++s) { quad(*panes, s, x, 178); x += panes->sz[(size_t)s].x + 5; }
            const float line = (float)a.hdFont.box[91].y; auto label = [&](int key, float cx, float cy, float scale, float room, int shade) { if (const std::string* w = a.hdString(key)) { while (scale > 0.2f && (float)a.hdTextWidth(*w, 0, scale) > room) scale -= 0.05f; a.printString(*w, cx, cy - line * scale * 0.5f, shade, shade, shade, 255, scale, 0, false); } };
            for (int s = 0; s < 4; ++s) { const int kind = r.seats[s].kind; for (int k = 0; k < 2; ++k) { quad(*labels, kind == (k ? net::SeatInfo::Computer : net::SeatInfo::Person) ? 3 : 2, 234 + 151 * s, k ? 278 : 219); if (k || kind != net::SeatInfo::Person) label(0x1df + k, 285.5f + 151.0f * (float)s, k ? 293.5f : 234.5f, 0.55f, 103, 0); } quad(*labels, 1, 244 + 151 * s, 314); }
            for (int k = 0; k < 2; ++k) quad(*buttons, sel == 6 - k ? 3 : 2, k ? 634 : 84, 560); label(0x1de, 237, 590, 1.0f, 290, 255);
        }
        const SDL_Rect rb = button(ph, 1); p.text(right, (float)rb.x + (float)rb.w * 0.5f, (float)rb.y + (float)rb.h * 0.5f, ph ? 42.0f : 34.0f, kWhite, 270);
        for (int s = 0; s < 4; ++s) {                   // who sits there, and how good the line is
            const float x = ph ? 152.0f + 222.0f * (float)s : 296.0f + 151.0f * (float)s, y = ph ? 323.0f : 328.5f, w = ph ? 144.0f : 96.0f; const auto& q = r.seats[s]; const bool person = q.kind == net::SeatInfo::Person;
            if (person) p.text(seatName(a, s), ph ? 139.0f + 222.0f * (float)s : 285.5f + 151.0f * (float)s, ph ? 186.0f : 234.5f, ph ? 34.0f : 22.0f, {0, 0, 0, 255}, ph ? 144.0f : 98.0f);
            p.text(person ? pingText(a, s) : q.kind == net::SeatInfo::Computer ? level(a, q.level) : t(a, tOpen), x, y, ph ? 28.0f : 18.0f, {0, 0, 0, 255}, w);
            if (r.rules.team) p.text(s & 1 ? "B" : "A", x, y + (ph ? 48.0f : 34.0f), ph ? 44.0f : 32.0f, kInk);   // 1 and 3 against 2 and 4
            if (sel == 1 + s) p.rim(ph ? SDL_Rect{(int)x - 74, 304, 150, 38} : SDL_Rect{(int)x - 50, 316, 100, 25}, ph ? 4 : 3, kOrange);
        }
        { const std::string s = roomInfo(a); const size_t cut = s.find('\n'); const int two = cut != std::string::npos; const float mid = ph ? (two ? 452.0f : 500.0f) : (two ? 430.0f : 522.0f);
          for (int k = 0; k <= two; ++k) { const std::string one = k ? s.substr(cut + 1) : s.substr(0, cut); const float x = ph ? 474.0f : 512.0f, y = mid + (float)k * (ph ? 60.0f : 92.0f), px = ph ? 28.0f : 26.0f; const int w = std::clamp((int)p.width(one, px) + 80, 240, ph ? 860 : 900); p.plate({(int)x - w / 2, (int)y - 30, w, 60}, 5, one, kInk, px); } }
        const bool can = a.online.isHost() || r.match; arrows(a, can);
        if (can && sel == 0) { const SDL_Rect k = ph ? SDL_Rect{880, 560, 76, 76} : SDL_Rect{967, 711, 55, 55}; p.rim(k, 3, kOrange); }
        if (can) p.text(t(a, r.match ? tJoinGame : tStartGame), ph ? 876.0f : 886.0f, ph ? 542.0f : 740.0f, ph ? 28.0f : 26.0f, kInk, ph ? 160.0f : 150.0f);
    }
    void drawList(App& a) {
        const Pen p = pen(a, true); const auto v = rows(a); const int n = (int)v.size(); sel = std::clamp(sel, 0, std::max(0, n - 1)); if (pressY < 0) { if (sel < top) top = sel; if (sel > top + kRows - 1) top = sel - kRows + 1; } top = std::clamp(top, 0, std::max(0, n - kRows));
        heading(a, title(a)); for (const SDL_Rect& r : {kList, kInfo}) { p.rim(r, 4, kInk); p.fill(r, {250, 246, 150, 255}); }
        for (int i = 0; i < kRows && top + i < n; ++i) { const Row& r = v[(size_t)(top + i)]; const bool on = top + i == sel; const SDL_Rect k = rowRect(i); p.plate(k, on ? 3 : 5, "", kInk); SDL_Color c = on ? kWhite : kInk; if (!r.on) c.a = 140; const float mid = (float)k.y + 28; p.text(r.left, (float)k.x + 26, mid, 32, c, r.right.empty() ? 460.0f : 270.0f, 1); if (!r.right.empty()) p.text(r.right, 420, mid, 32, c, 180); }
        if (top > 0) triangle(p, 544, 130, -1); if (top + kRows < n) triangle(p, 544, 510, 1);
        if (page == Rules) { const MatchRules& r = shownRules(a); p.text(t(a, tRuleStage) + " " + ruleValue(a, r, 1), 760, 136, 36, kInk, 330); drawStage(a, p, r); }
        else paragraph(p, about(a), 760, 150, 32, kInk, 330);
        arrows(a, false);
    }
    static void triangle(const Pen& p, float x, float y, int d) { const float l = x + (float)p.ox, m = y + (float)p.oy, h = 18.0f * (float)d; const SDL_Color c{230, 0, 0, 255}; const SDL_Vertex v[3] = {{{l, m + h}, c, {}}, {{l - 15, m - h * 0.4f}, c, {}}, {{l + 15, m - h * 0.4f}, c, {}}}; SDL_RenderGeometry(p.a.ren, nullptr, v, 3, nullptr, 0); }
    void drawStage(App& a, const Pen& p, const MatchRules& r) const {
        if (r.stage == 24) { p.text("?", 760, 330, 200, kInk); return; } if (r.gbaBoards) { p.text("GBA", 760, 330, 100, kInk); return; } const SDL_Rect d{600 + p.ox, 190 + p.oy, 320, 246}; a.drawBattlePreview(r.stage, r.team != 0, d);
    }
    void drawKeyboard(App& a) const {
        const Pen p = pen(a, true); const Kit::Skin s = skin(a); const bool twice = ask == AskGamePassword || ask == AskRoomPassword;
        p.text(t(a, twice ? tAskNewPassword : ask == AskJoin ? tAskPassword : ask == AskName ? tAskName : ask == AskAddress ? tAskAddress : tAskRoom), 480, 62, 38, kInk); const SDL_Rect field{160, 130, 640, 54}; p.rim(field, 4, kInk); p.fill(field, kWhite);
        const float px = 40, fit = std::min(1.0f, 620.0f / std::max(1.0f, p.width(text, px) + px * 0.5f)); if (cursor < most) p.fill(166 + p.width(text.substr(0, (size_t)cursor), px) * fit, 132, px * 0.5f * fit, 50, kOrange); p.text(text, 166, 157, px, kInk, std::max(1.0f, p.width(text, px) * fit), 1);
        for (int r = 0; r < 6; ++r) for (int c = r == 0 ? 12 : 0; c < (Kit::wideRow(r) ? 15 : 16); ++c) {
            const SDL_Rect k = Kit::keyRect(s, r, c); const bool on = r == keyRow && c == keyCol, word = r == 0 || (Kit::wideRow(r) && c >= 14); p.fill(k, kInk); p.fill({k.x + 2, k.y + 2, k.w - 4, k.h - 4}, on ? kOrange : kWhite);
            const std::string t = !word ? std::string(1, Kit::keys(keyPage, r)[c]) : r == 0 ? (c == 12 ? "<" : c == 13 ? ">" : "Back Space") : r == 1 ? "Delete" : r == 4 ? "Space" : "Enter"; p.text(t, (float)k.x + (float)k.w * 0.5f, (float)k.y + (float)k.h * 0.5f, !word ? 38.0f : r == 0 && c < 14 ? 36.0f : 28.0f, kInk, (float)k.w - 8); }
        p.plate(Kit::shiftRect(), 2, t(a, keyPage ? tNumbers : tSymbols), kWhite); arrows(a, false);
    }
    void draw(App& a, float) override {
        background(a); if (keyboard && message.empty()) { drawKeyboard(a); return; } if (page == Players) page = Servers;
        if (page == Room && a.online.client()) drawRoom(a); else drawList(a);
        if (window(a)) {
            const Pen p = pen(a, true); p.dim(); p.frame(0, 480, 300, 640, 344); const std::string w = message.empty() ? busyText(a) : message; const int lines = 1 + (int)std::count(w.begin(), w.end(), '\n'); paragraph(p, w, 480, 250 - 20.0f * (float)(lines - 1), 34, kInk, 540, 0, 1.18f);
            p.plate(kOk, message.empty() ? 2 : 3, t(a, message.empty() ? tCancel : tOk), kWhite);
        }
    }
};

// ---- the notices of an online match, in the look it is played in: a window while the match stands still, a line at the bottom while it goes on
static void drawNetWindow(App& a, const std::string& t, const std::string& button) {
    const int lines = 1 + (int)std::count(t.begin(), t.end(), '\n');
    if (DcNetMode::available(a)) {
        SDL_RenderSetLogicalSize(a.ren, 640, 480); size_t wide = 0, from = 0; while (from <= t.size()) { const size_t end = std::min(t.find('\n', from), t.size()); wide = std::max(wide, end - from); from = end + 1; }
        const int w = 12 * (int)wide + 48, h = 24 * lines + 40, top = 240 - h / 2; DcNetMode::box(a, 320 - w / 2, top, 320 + w / 2, top + h, DcNetMode::kWait); DcNetMode::centred(a, t, (float)(top + 20), {230, 230, 230, 255});
        if (!button.empty() && DcNetMode::art(a)) { const SDL_Rect& r = a.dcNet.fr[7]; const SDL_FRect d{(float)(320 + w / 2 - 84), (float)(top + h + 12), (float)r.w, (float)r.h}; SDL_RenderCopyF(a.ren, a.dcNet.tex, &r, &d); } return;
    }
    if (MobileNetMode::phone(a)) SDL_RenderSetLogicalSize(a.ren, App::kPhW, App::kPhH); else SDL_RenderSetLogicalSize(a.ren, GW, GH);
    const auto p = MobileNetMode::pen(a, true); p.frame(0, 480, 300, 640, 256); MobileNetMode::paragraph(p, t, 480, (button.empty() ? 300.0f : 268.0f) - 20.0f * (float)(lines - 1), 34, MobileNetMode::kInk, 560, 0, 1.18f); if (!button.empty()) p.plate({374, 340, 212, 60}, 3, button, MobileNetMode::kWhite);
}
static void drawNetLine(App& a, const std::string& t) {
    if (DcNetMode::available(a)) { SDL_RenderSetLogicalSize(a.ren, 640, 480); const int w = 12 * (int)t.size() + 24; DcNetMode::box(a, 320 - w / 2, 440, 320 + w / 2, 466, DcNetMode::kPanel); DcNetMode::centred(a, t, 441, {230, 230, 230, 255}); return; }
    if (MobileNetMode::phone(a)) SDL_RenderSetLogicalSize(a.ren, App::kPhW, App::kPhH); else SDL_RenderSetLogicalSize(a.ren, GW, GH);
    const bool ph = MobileNetMode::phone(a); const auto p = MobileNetMode::pen(a, false); const float x = ph ? 480.0f : 512.0f, y = ph ? 606.0f : 736.0f; const int w = std::clamp((int)p.width(t, 30) + 90, 240, ph ? 760 : 900); p.plate({(int)x - w / 2, (int)y - 30, w, 60}, 5, t, MobileNetMode::kInk, 30);
}
