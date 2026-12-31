// The GBA game's Help: a pretend home page, included by main.cpp. Its pictures and texts are the ROM's own (gba/help.bin, tools/export_gba_help.py), in the ROM's five languages.
// From the ROM: opening 0x080192B8, main loop 0x0801874C (a jump table by section), pages 0x080194B0, picture loader 0x08019624, pointer 0x080193C0, the way back from a download 0x08019358.
struct GbaHelpMode : Screen {
    static constexpr int W = 240, H = 160, kUp = 4;   // the GBA's screen; pictures are enlarged four times so that scaling keeps their pixels square
    enum Section { Downloads1 = 7, Downloads2 = 9, Connecting, Connected, Menu };   // 0..6 and 8: pages of text
    struct Data {
        static constexpr uint32_t kStart = 0x23d878;
        std::string all; uint32_t start = kStart;
        const uint8_t* at(uint32_t rom) const { return (const uint8_t*)all.data() + (rom - start); }
        int half(uint32_t rom) const { const uint8_t* p = at(rom); return p[0] | p[1] << 8; }
        uint32_t color(uint32_t rom) const { const int c = half(rom); auto up = [](int v) { return (uint32_t)(v * 255 / 31); }; return 0xff000000u | up(c >> 10 & 31) << 16 | up(c >> 5 & 31) << 8 | up(c & 31); }   // ABGR8888
        std::vector<uint8_t> unpack(uint32_t rom) const {   // the GBA's LZ77
            const size_t from = rom - start; const uint8_t* d = (const uint8_t*)all.data(); const size_t size = d[from + 1] | d[from + 2] << 8 | d[from + 3] << 16; std::vector<uint8_t> out; out.reserve(size);
            for (size_t p = from + 4; out.size() < size && p < all.size();) { const int flags = d[p++]; for (int b = 7; b >= 0 && out.size() < size && p + 1 < all.size(); --b) {
                if (!(flags >> b & 1)) { out.push_back(d[p++]); continue; }
                const size_t back = (size_t)((d[p] & 15) << 8 | d[p + 1]) + 1; int n = (d[p] >> 4) + 3; p += 2; if (back > out.size()) return out;
                while (n-- > 0 && out.size() < size) out.push_back(out[out.size() - back]); } }
            return out;
        }
    };
    static const Data& data(App& a) {
        static std::string root; static Data d; if (root == a.root) return d;
        root = a.root; d.all.clear(); if (!readFile(a.root + "/gba/help.bin", d.all) || d.all.size() != 0x338a00 - Data::kStart) d.all.clear();
        return d;
    }
    static bool available(App& a) { return !data(a).all.empty(); }

    int section = Connecting, sub = 0, wait = 150, beat = 0, parade = 0, paradeBeat = 0, download = -1;
    float x = 120, y = 80; int heldX = 0, heldY = 0; bool isNew = false, pointer = true, leave = false, heldB = false, heldSelect = false, heldStart = false, heldPicture = false;
    int music() override { return gApp && gApp->gbaSound ? 0 : gApp && gApp->dcLook ? Screen::music() : 5; }   // the ROM's tune 1; otherwise Help's

    static int language(App& a) { static constexpr int of[6] = {1, 3, 1, 2, 4, 0}; return of[std::clamp(a.lang, 0, 5)]; }   // the ROM has no Italian
    static int visits(App& a) { a.loadProgress(); return a.settings.unlockAll || getenv("CCR_CLEAR_ALL") ? 10 : 4 + (int)std::min<uint32_t>(a.helpVisits, App::kMostVisits); }   // byte 0x030035BC
    static int lastSub(int s) { static constexpr int last[9] = {1, 3, 4, 0, 0, 1, 3, 0, 1}; return s < 9 ? last[s] : 0; }
    int picture() const { static constexpr int first[13] = {0, 2, 6, 11, 12, 13, 15, 19, 20, 22, 23, 24, 25}; return first[section] + sub; }
    void say(App& a, int song, int cue) { if (!a.playGba(song)) a.playSfx(cue); }
    void go(int to, int page = 0) { section = to; sub = page; }

    // What is under the pointer. Text pages: 1 Next, 2 Go back, 3 Menu. The second Download page: 1..6 the characters, 7 Go back, 8 Menu. The menu: 1 + the section.
    int under(App& a, int px, int py) const {
        const bool ja = language(a) == 0; auto in = [&](int l, int r, int t, int b) { return px >= l && px <= r && py >= t && py <= b; };
        if (section == Menu) {
            struct Spot { uint8_t l, t, ja, b, r; }; static constexpr Spot spot[9] = {{16, 28, 83, 38, 83}, {16, 44, 93, 54, 61}, {16, 60, 105, 70, 101}, {172, 28, 202, 38, 204}, {172, 44, 200, 54, 198}, {16, 76, 146, 86, 150}, {16, 92, 116, 102, 109}, {16, 108, 130, 118, 115}, {16, 124, 104, 134, 111}};   // 0x080289B0
            for (int i = 0; i < std::min(visits(a), 9); ++i) if (px > spot[i].l && px < (ja ? spot[i].ja : spot[i].r) && py > spot[i].t && py < spot[i].b) return i + 1;
            return 0;
        }
        if (section >= Connecting) return 0;
        const bool back = ja ? in(97, 143, 119, 131) : in(89, 151, 119, 131), menu = ja ? in(153, 215, 119, 131) : in(161, 207, 119, 131);
        if (section == Downloads2) {
            if (back) return 7; if (menu) return 8;
            for (int i = 0; i < 6; ++i) if (i % 2 ? in(189, 219, 72 + 16 * (i / 2), 84 + 16 * (i / 2)) : in(149, 179, 72 + 16 * (i / 2), 84 + 16 * (i / 2))) return i + 1;
            return 0;
        }
        return (ja ? in(41, 87, 119, 131) : in(41, 79, 119, 131)) ? 1 : back ? 2 : menu ? 3 : 0;
    }
    void choose(App& a, int what) {
        if (what == 0) return;
        if (section == Menu) { say(a, 5, 2); go(what - 1); return; }
        if (section == Downloads2) { if (what < 7) { say(a, 5, 2); download = what - 1; } else { say(a, 6, 3); go(what == 7 ? Downloads1 : Menu); } return; }
        if (what == 1) { say(a, 5, 2); if (section == Downloads1) go(Downloads2); else if (sub == lastSub(section)) go(Menu); else ++sub; }
        else { say(a, 6, 3); if (what == 2 && sub > 0) --sub; else go(Menu); }
    }
    void enter(App& a) {   // A
        if (section == Connected) { a.countHelpVisit(); isNew = visits(a) < 10; say(a, 5, 2); go(Menu); }   // 0x08018F9E: the visit that completes the menu is not marked
        else choose(a, under(a, (int)x, (int)y));
    }
    void back(App& a) {   // B
        if (section == Menu || section == Connecting) { say(a, 6, 3); leave = true; } else if (section != Connected) choose(a, section == Downloads2 ? 7 : 2);
    }
    bool onBackButton(App& a) override { if (section == Connected) leave = true; else back(a); return true; }
    void hold(int dx, int dy, bool down) { pointer = true; if (dx) heldX = down ? dx : heldX == dx ? 0 : heldX; if (dy) heldY = down ? dy : heldY == dy ? 0 : heldY; }
    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) {
            if (e.key.repeat) return;
            const bool down = e.type == SDL_KEYDOWN; const SDL_Keycode k = e.key.keysym.sym;
            if (k == SDLK_LEFT || k == SDLK_a) hold(-1, 0, down); else if (k == SDLK_RIGHT || k == SDLK_d) hold(1, 0, down); else if (k == SDLK_UP || k == SDLK_w) hold(0, -1, down); else if (k == SDLK_DOWN || k == SDLK_s) hold(0, 1, down);
            else if (k == SDLK_RETURN || k == SDLK_SPACE || k == SDLK_z) { if (down) enter(a); } else if (k == SDLK_BACKSPACE || k == SDLK_x) { heldB = down; if (down) back(a); }
            else if (k == SDLK_TAB) heldSelect = down; else if (k == SDLK_p) heldStart = down; else if (k == SDLK_ESCAPE && down) onBackButton(a);
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) {
            const bool down = e.type == SDL_CONTROLLERBUTTONDOWN;
            switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: hold(-1, 0, down); break; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: hold(1, 0, down); break;
            case SDL_CONTROLLER_BUTTON_DPAD_UP: hold(0, -1, down); break; case SDL_CONTROLLER_BUTTON_DPAD_DOWN: hold(0, 1, down); break;
            case SDL_CONTROLLER_BUTTON_A: if (down) enter(a); break; case SDL_CONTROLLER_BUTTON_B: heldB = down; if (down) back(a); break;
            case SDL_CONTROLLER_BUTTON_BACK: heldSelect = down; break; case SDL_CONTROLLER_BUTTON_START: heldStart = down; break; default: break; }
        } else if (e.type == SDL_MOUSEBUTTONUP) heldPicture = false;
        else if (e.type == SDL_MOUSEMOTION || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)) {
            const bool motion = e.type == SDL_MOUSEMOTION; float lx = 0, ly = 0; SDL_RenderSetLogicalSize(a.ren, W, H); ccrWindowToLogical(a.ren, motion ? e.motion.x : e.button.x, motion ? e.motion.y : e.button.y, &lx, &ly);
            pointer = false; const bool green = ly >= 119 + 4, list = section == Menu;   // a finger or the mouse points at the button itself: the ROM's places are for the pointer's corner, 7,4 / 4,1 / 0,0 from what is drawn
            x = std::clamp(lx - (list ? 0 : green ? 7 : 4), 0.0f, 222.0f); y = std::clamp(ly - (list ? 0 : green ? 4 : 1), 2.0f, 142.0f); if (motion) return;
            if (section == Connecting) { if (ly >= 136) back(a); return; }
            if (section == Connected) { if (ly >= 136) enter(a); else heldPicture = lx >= 104 && lx < 136 && ly >= 52 && ly < 100; return; }
            if (section == Menu && ly >= 138) { if (lx >= 158) back(a); return; }   // "B Go back" of the line at the bottom
            choose(a, under(a, (int)x, (int)y));
        }
    }
    bool paradeOn() const { return section == Connected && ((heldB && heldSelect && heldStart) || heldPicture); }   // 0x0801900C: B, SELECT and START held; a finger holds the cat
    void tick(App& a) override {
        beat = (beat + 1) & 255;
        if (section == Connecting) { if (--wait < 0) { say(a, 0x2a, 2); go(Connected); parade = paradeBeat = 0; } return; }
        if (section == Connected) { if (paradeOn() && (++paradeBeat & 7) == 0) parade = (parade + 1) & 3; return; }
        if (heldY < 0) y = std::max(2.0f, y - 1.2f); else if (heldY > 0) y = std::min(142.0f, y + 1.2f);
        if (heldX < 0) x = std::max(0.0f, x - 1.9f); else if (heldX > 0) x = std::min(222.0f, x + 1.9f);
    }
    const char* next() override { if (download >= 0) { if (gApp) { gApp->helpDownload = std::exchange(download, -1); gApp->helpPointer = {x, y}; } return "HELP_DOWNLOAD"; } return std::exchange(leave, false) ? "HELP_LIST" : nullptr; }

    // ---- drawing
    using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
    Texture page{nullptr, SDL_DestroyTexture}, sprites{nullptr, SDL_DestroyTexture}, cats{nullptr, SDL_DestroyTexture}; int pageKey = -1; uint32_t corner = 0; bool catsTried = false;
    static void fill(App& a, Texture& tex, const std::vector<uint32_t>& px, int w, int h) {
        std::vector<uint32_t> big((size_t)(w * h * kUp * kUp)); for (int j = 0; j < h * kUp; ++j) for (int i = 0; i < w * kUp; ++i) big[(size_t)(j * w * kUp + i)] = px[(size_t)(j / kUp * w + i / kUp)];
        tex.reset(SDL_CreateTexture(a.ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w * kUp, h * kUp)); if (!tex) return;
        SDL_UpdateTexture(tex.get(), nullptr, big.data(), w * kUp * 4); SDL_SetTextureBlendMode(tex.get(), SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(tex.get(), SDL_ScaleModeLinear);
    }
    void loadPage(App& a) {
        const int lang = language(a), n = picture(), seen = section == Menu ? visits(a) : 0, key = n * 1000 + lang * 100 + seen; if (key == pageKey && page) return;
        static constexpr uint32_t tiles[26][5] = {
            {0x23d878, 0x23f2e4, 0x24108c, 0x242fc8, 0x2450a0}, {0x247080, 0x248b10, 0x24a5c0, 0x24c294, 0x24de44}, {0x24fc0c, 0x251ce8, 0x25401c, 0x25639c, 0x258734}, {0x25aa78, 0x25c0f4, 0x25d6f4, 0x25edd4, 0x260640}, {0x261d34, 0x2634e0, 0x264f10, 0x2669ec, 0x2684f8},
            {0x26a0d0, 0x26b9dc, 0x26d588, 0x26f40c, 0x2717f4}, {0x2736a8, 0x274b7c, 0x275f44, 0x277264, 0x2786a4}, {0x279ff8, 0x27b4a8, 0x27cb24, 0x27e418, 0x27fd34}, {0x281790, 0x282b28, 0x283d70, 0x285294, 0x2863d8}, {0x287584, 0x288f60, 0x28ac9c, 0x28d2bc, 0x28f340},
            {0x291548, 0x293574, 0x295bf8, 0x298450, 0x29ace8}, {0x29d2bc, 0x29e754, 0x29fbfc, 0x2a10a8, 0x2a254c}, {0x2a38c8, 0x2a4c34, 0x2a4c34, 0x2a5ff4, 0x2a7474}, {0x2a8804, 0x2aa76c, 0x2ac570, 0x2ae8a8, 0x2b0c98}, {0x2b312c, 0x2b49f8, 0x2b6208, 0x2b7ac4, 0x2b9594},
            {0x2bae70, 0x2bc534, 0x2bdee8, 0x2bfb74, 0x2c192c}, {0x2c344c, 0x2c4edc, 0x2c6878, 0x2c81a0, 0x2c9ab4}, {0x2cb418, 0x2cd628, 0x2cf7b4, 0x2d198c, 0x2d3b64}, {0x2d5d58, 0x2d7af8, 0x2d9980, 0x2dbe88, 0x2de0f8}, {0x2e027c, 0x2e1f2c, 0x2e3bcc, 0x2e59ac, 0x2e78e8},
            {0x2e98d8, 0x2eb570, 0x2ed7ec, 0x2efca4, 0x2f21d8}, {0x2f45ac, 0x2f6a90, 0x2f8f54, 0x2fb3cc, 0x2fd890}, {0x2ffdbc, 0x3018d0, 0x3035b8, 0x3052a0, 0x307418}, {0x309174, 0x30a4f8, 0x30a4f8, 0x30a4f8, 0x30a4f8}, {0x30b950, 0x30c84c, 0x30c84c, 0x30c84c, 0x30c84c}, {0x30d714, 0x30efa8, 0x30efa8, 0x30efa8, 0x30efa8}};
        const Data& d = data(a); const auto tile = d.unpack(tiles[n][lang]); std::array<int, 600> map; for (int i = 0; i < 600; ++i) map[(size_t)i] = d.half(0x312784u + (uint32_t)(n * 6000 + lang * 1200 + i * 2));
        if (section == Menu) {   // 0x0801A3C4: entries appear with the visits
            const int blank = lang == 0 ? 0x40 : 0x4b; auto clear = [&](int row, int col, int count) { for (int r = row; r < row + 2; ++r) for (int c = col; c < col + count; ++c) map[(size_t)(r * 30 + c)] = blank; };
            if (seen <= 5) clear(9, 1, 28);
            if (seen <= 6) clear(11, 1, 28);
            if (seen <= 8) clear(15, 1, 28);
            if (seen > 7) { if (lang == 0) clear(13, 17, 11); else clear(13, 15, 14); }   // "(Under construction)"
        }
        std::vector<uint32_t> px((size_t)(W * H));
        for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i) { const int m = map[(size_t)(j / 8 * 30 + i / 8)], tx = m & 0x400 ? 7 - i % 8 : i % 8, ty = m & 0x800 ? 7 - j % 8 : j % 8; const size_t at = (size_t)((m & 1023) * 64 + ty * 8 + tx); const int c = at < tile.size() ? tile[at] : 0; px[(size_t)(j * W + i)] = d.color(0x310ab4u + 2u * (uint32_t)std::min(c, 191)); }
        corner = px[W / 2]; fill(a, page, px, W, H); if (page) SDL_SetTextureBlendMode(page.get(), SDL_BLENDMODE_NONE); pageKey = key;
    }
    struct Sprite { int tile, w, h, palette, x; };   // x: its place in the texture
    static const Sprite& sprite(int k) { static constexpr Sprite s[8] = {{0, 16, 16, 0, 0}, {4, 16, 16, 0, 16}, {8, 16, 16, 0, 32}, {12, 16, 16, 1, 48}, {16, 32, 16, 2, 64}, {24, 32, 32, 3, 96}, {40, 32, 64, 4, 128}, {72, 32, 64, 4, 160}}; return s[k]; }
    enum Picture { Arrow, Hand, Surprise, Mouse, New, Waves, CatA, CatB };
    void loadSprites(App& a) {
        if (sprites) return;
        const Data& d = data(a); std::vector<uint32_t> px(192 * 64, 0);
        for (int k = 0; k < 8; ++k) { const Sprite& s = sprite(k); for (int j = 0; j < s.h; ++j) for (int i = 0; i < s.w; ++i) { const uint8_t two = *d.at(0x310cd4u + (uint32_t)((s.tile + j / 8 * (s.w / 8) + i / 8) * 32 + j % 8 * 4 + i % 8 / 2)); const int c = i & 1 ? two >> 4 : two & 15; if (c) px[(size_t)(j * 192 + s.x + i)] = d.color(0x310c34u + (uint32_t)(s.palette * 32 + c * 2)); } }
        fill(a, sprites, px, 192, 64);
    }
    void put(App& a, int k, float px, float py) { const Sprite& s = sprite(k); const SDL_Rect src{s.x * kUp, 0, s.w * kUp, s.h * kUp}; const SDL_FRect dst{px, py, (float)s.w, (float)s.h}; SDL_RenderCopyF(a.ren, sprites.get(), &src, &dst); }
    void loadCats(App& a) {   // the player's own cat in three sizes: 16, 24 (0x080201C8, which leaves out a row) and 32 pixels (0x080206EC)
        if (std::exchange(catsTried, true)) return;
        const int at = App::gbaSkinCharacter(a.settings.dlcSkin); const ccr::GbaCharSlot* slot = at < 0 ? nullptr : a.gbaSlot(2 * at + 1); if (!slot) return;
        static constexpr int col[24] = {0, 1, 1, 2, 3, 3, 4, 5, 5, 6, 7, 7, 8, 9, 9, 10, 11, 11, 12, 13, 13, 14, 15, 15}, row[23] = {0, 1, 1, 2, 3, 3, 4, 5, 5, 6, 7, 7, 8, 9, 10, 10, 11, 12, 12, 13, 14, 14, 15};
        std::vector<uint32_t> px(128 * 96, 0);
        for (int f = 0; f < 4; ++f) for (int size = 0; size < 3; ++size) for (int j = 0; j < 32; ++j) for (int i = 0; i < 32; ++i) {
            const int sx = size == 0 ? i : size == 1 ? (i < 24 ? col[i] : 16) : i / 2, sy = size == 0 ? j : size == 1 ? (j < 23 ? row[j] : 16) : j / 2; const int c = slot->pixel(f, sx, sy); if (!c) continue;
            const int v = slot->palette[(size_t)c]; auto up = [](int n) { return (uint32_t)(n * 255 / 31); }; px[(size_t)((size * 32 + j) * 128 + f * 32 + i)] = 0xff000000u | up(v >> 10 & 31) << 16 | up(v >> 5 & 31) << 8 | up(v & 31); }
        fill(a, cats, px, 128, 96);
    }
    void draw(App& a, float) override {
        loadPage(a); loadSprites(a); SDL_RenderSetLogicalSize(a.ren, W, H); SDL_SetRenderDrawColor(a.ren, corner & 255, corner >> 8 & 255, corner >> 16 & 255, 255); SDL_RenderClear(a.ren); if (!page || !sprites) return;
        SDL_RenderCopy(a.ren, page.get(), nullptr, nullptr);
        if (section == Connecting) {
            put(a, beat & 16 ? CatB : CatA, 104, 52); if (!(beat & 0x28)) put(a, Waves, 80, 34);
            for (int i = 0; i < 5 - std::max(wait, 0) / 30; ++i) put(a, Mouse, (float)(128 + 20 * i), 112);
        } else if (section == Connected) {
            put(a, CatA, 104, 52); put(a, Surprise, 112, 36);
            if (paradeOn()) { loadCats(a); if (cats) { static constexpr struct { int x, y, size, ahead; } at[5] = {{34, 118, 0, 0}, {68, 110, 1, 1}, {108, 102, 2, 2}, {152, 110, 1, 1}, {186, 118, 0, 0}};
                // SDL software truncates the origin and extent independently. Snap both
                // edges of the ROM's 32px OBJ (08019034) to keep the five sprites aligned.
                float sx, sy;
                SDL_RenderGetScale(a.ren, &sx, &sy);
                SDL_RendererInfo info{};
                const bool software = SDL_GetRendererInfo(a.ren, &info) == 0 && (info.flags & SDL_RENDERER_SOFTWARE);
                for (const auto& s : at) {
                    const SDL_Rect src{((parade + s.ahead) & 3) * 32 * kUp, s.size * 32 * kUp, 32 * kUp, 32 * kUp};
                    SDL_FRect dst{(float)s.x, (float)s.y, 32, 32};
                    if (software && sx > 0 && sy > 0) {
                        const float x = std::round(s.x * sx), y = std::round(s.y * sy);
                        dst = {(x + 0.01f) / sx, (y + 0.01f) / sy,
                               (std::round((s.x + 32) * sx) - x + 0.01f) / sx,
                               (std::round((s.y + 32) * sy) - y + 0.01f) / sy};
                    }
                    SDL_RenderCopyF(a.ren, cats.get(), &src, &dst);
                }
            } }
        } else {
            const int seen = visits(a); static constexpr int newJa[5] = {0x74, 0x9c, 0x80, 0x8c, 0x74}, newOther[5] = {0x70, 0xa0, 0x79, 0x7d, 0x7c};   // 0x080289DD, 0x080289E2
            if (section == Menu && isNew && seen >= 5 && seen < 10 && !(beat & 16)) put(a, New, (float)(language(a) == 0 ? newJa : newOther)[seen - 5], (float)(seen * 16 - 22));
            if (pointer) put(a, under(a, (int)x, (int)y) ? Hand : Arrow, std::floor(x), std::floor(y));
        }
    }
};
