// The GBA game's ending, included by main.cpp: its staff roll, then what can be selected now, or the card for all 2500 puzzles. Its pictures are the ROM's own (gba/ending.bin, tools/export_gba_ending.py).
// From the ROM: opening 0x0801BA38, the roll's clock 0x0801B92C, its pages 0x0801B56C, the screen after it 0x0801B694. It follows the GBA's own boards only: a puzzle group or Challenge stage 25
// (0x0800B294, 0x080082E4); the other versions' boards keep the endings of those versions.
struct GbaEndingMode : Screen {
    static constexpr int W = GbaHelpMode::W, H = GbaHelpMode::H, kUp = GbaHelpMode::kUp, kPages = 11, kStop = 0x9f1, kEnd = 0xa60;
    enum Kind { Challenge, Puzzles, All2500 };   // 0x030034B4: 0, 1, -1
    int kind = Challenge, unlocked = -1;   // unlocked: 0 "Hard", 1 "Special", 2 "Mania"; -1 = the roll is the end
    int y = 0x68, beat = 0, wait = 0xb4, swing = 0, mosaic = 0x3f; bool card = false, back = false, fast = false, leave = false; std::map<int, bool> held;

    static const GbaHelpMode::Data& data(App& a) {
        static std::string root; static GbaHelpMode::Data d; if (root == a.root) return d;
        root = a.root; d.start = 0x350a38; d.all.clear(); if (!readFile(a.root + "/gba/ending.bin", d.all) || d.all.size() != 0x380518 - 0x350a38 + 0x8718c - 0x84174) d.all.clear();
        return d;
    }
    static bool available(App& a) { return !data(a).all.empty(); }
    GbaEndingMode(App& a, int k) : kind(k) {
        a.loadProgress(); auto done = [&](int g) { return (a.clr[g] & 0x1ffffff) == 0x1ffffff; };
        if (k == All2500) unlocked = 3; else if (k == Puzzles && !done(3)) unlocked = done(2) ? 2 : done(1) ? 1 : 0;   // 0x0801B9A0, 0x0801B738
    }
    int music() override { return App::kGbaRoll; }   // the ROM's tune 13, a little slower than in its BGM Test, with every sound setting
    void hold(int key, bool down) { held[key] = down; fast = false; for (auto& h : held) fast |= h.second; }
    void press() { if (card) leave = true; }                                       // A or START
    void skip() { if (!card && y == kStop) wait = 1; }                             // B at the last lines
    bool onBackButton(App&) override { if (card) leave = true; else finish(); return true; }   // not in the ROM: Esc and Android's Back go past the roll
    void finish() { if (unlocked < 0) leave = true; else { card = true; page.reset(); } }
    void event(App& a, const SDL_Event& e) override {
        if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) {
            const bool down = e.type == SDL_KEYDOWN; const SDL_Keycode k = e.key.keysym.sym; if (e.key.repeat) return;
            if (k == SDLK_BACKSPACE || k == SDLK_x) { hold(0, down); if (down) skip(); } else if (down && (k == SDLK_RETURN || k == SDLK_SPACE || k == SDLK_z)) press(); else if (down && k == SDLK_ESCAPE) onBackButton(a);
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) {
            const bool down = e.type == SDL_CONTROLLERBUTTONDOWN;
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B) { hold(1, down); if (down) skip(); } else if (down && (e.cbutton.button == SDL_CONTROLLER_BUTTON_A || e.cbutton.button == SDL_CONTROLLER_BUTTON_START)) press();
        } else if ((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) && e.button.button == SDL_BUTTON_LEFT) {
            const bool down = e.type == SDL_MOUSEBUTTONDOWN; hold(2, down); if (down) { if (card) press(); else skip(); }
        }
    }
    void tick(App&) override {
        if (card) {
            if (kind == All2500) { if (mosaic) --mosaic; }
            else if (!back) { if (swing < 0x19) swing += 2; else back = true; } else { if (swing > -9) swing -= 2; else back = false; }
            return;
        }
        beat = (beat + 1) % 3; if (beat && !fast) return;   // a line every third frame, or every frame with B held
        if (y == kStop) { if (--wait <= 0) ++y; } else if (y >= kEnd) finish(); else ++y;
    }
    const char* next() override { return std::exchange(leave, false) ? gApp && gApp->dcLook ? "DC_TITLE" : "TITLE" : nullptr; }   // the ROM goes back to its start-up logos

    GbaHelpMode::Texture page{nullptr, SDL_DestroyTexture}, rollPage[2] = {{nullptr, SDL_DestroyTexture}, {nullptr, SDL_DestroyTexture}}, cat{nullptr, SDL_DestroyTexture}; int have[2] = {-1, -1}, shownMosaic = -1, turned = 99; std::vector<uint32_t> cardPixels;
    static std::vector<uint32_t> tiles(const GbaHelpMode::Data& d, uint32_t art, uint32_t map, int rows, uint32_t colors) {
        const auto tile = d.unpack(art); std::vector<uint32_t> px((size_t)(W * rows * 8));
        for (int j = 0; j < rows * 8; ++j) for (int i = 0; i < W; ++i) { const int m = d.half(map + 2u * (uint32_t)(j / 8 * 30 + i / 8)), tx = m & 0x400 ? 7 - i % 8 : i % 8, ty = m & 0x800 ? 7 - j % 8 : j % 8; const size_t at = (size_t)((m & 1023) * 64 + ty * 8 + tx); px[(size_t)(j * W + i)] = d.color(colors + 2u * (uint32_t)std::min<int>(at < tile.size() ? tile[at] : 0, 63)); }
        return px;
    }
    void clear(App& a, uint32_t c) { SDL_RenderSetLogicalSize(a.ren, W, H); SDL_SetRenderDrawColor(a.ren, c & 255, c >> 8 & 255, c >> 16 & 255, 255); SDL_RenderClear(a.ren); }
    void drawRoll(App& a, const GbaHelpMode::Data& d) {
        static constexpr uint32_t art[kPages] = {0x350ab8, 0x352a94, 0x354ab8, 0x357ae0, 0x359e50, 0x35c018, 0x35e3ec, 0x3609e8, 0x363b4c, 0x367914, 0x36a4c4};
        clear(a, d.color(0x350a38)); const int at = std::min(y, kEnd);
        for (int p = at / 256; p <= (at + H - 1) / 256 && p < kPages; ++p) {
            if (have[p & 1] != p) { GbaHelpMode::fill(a, rollPage[p & 1], tiles(d, art[p], p ? 0x3705f4u + (uint32_t)(p - 1) * 0x780u : 0x36b374u, 32, 0x350a38), W, 256); have[p & 1] = p; }
            const SDL_Rect dst{0, p * 256 - at, W, 256}; if (rollPage[p & 1]) SDL_RenderCopy(a.ren, rollPage[p & 1].get(), nullptr, &dst);
        }
    }
    void drawWords(App& a, const GbaHelpMode::Data& d) {
        const uint32_t paper = d.color(0x350a38 + 2 * 42); clear(a, paper); const bool ja = GbaHelpMode::language(a) == 0;
        if (!page) GbaHelpMode::fill(a, page, tiles(d, 0x375eb4, (ja ? 0x375914u : 0x375be4u) + 0xf0u * (uint32_t)unlocked, 4, 0x350a38), W, 32);
        if (!cat || turned != swing) {   // turned as the GBA turns a sprite (its SWI 15): dot by dot, and only inside its own square
            const double r = swing * 3.14159265358979 / 128.0; const int co = (int)std::lround(std::cos(r) * 256), si = (int)std::lround(std::sin(r) * 256); std::vector<uint32_t> px(64 * 64, 0);
            for (int j = 0; j < 64; ++j) for (int i = 0; i < 64; ++i) {
                const int x = ((co * (i - 32) - si * (j - 32)) >> 8) + 32, v = ((si * (i - 32) + co * (j - 32)) >> 8) + 32; if (x < 0 || v < 0 || x > 63 || v > 63) continue;
                const uint8_t two = *d.at(0x375114u + (uint32_t)((v / 8 * 8 + x / 8) * 32 + v % 8 * 4 + x % 8 / 2)); const int c = x & 1 ? two >> 4 : two & 15; if (c) px[(size_t)(j * 64 + i)] = d.color(0x3750f4u + 2u * (uint32_t)c); }
            for (auto& p : px) if (!(p >> 24)) p = paper; GbaHelpMode::fill(a, cat, px, 64, 64); turned = swing;
        }
        const SDL_Rect words{0, 96, W, 32}; if (page) SDL_RenderCopy(a.ren, page.get(), nullptr, &words);
        const SDL_Rect at{88, 24, 64, 64}; if (cat) SDL_RenderCopy(a.ren, cat.get(), nullptr, &at);
    }
    void drawCard(App& a, const GbaHelpMode::Data& d) {   // it comes out of coarse squares (0x0400004C)
        const bool ja = GbaHelpMode::language(a) == 0;
        if (cardPixels.empty()) cardPixels = tiles(d, ja ? 0x379db4 : 0x37ce00, ja ? 0x37fb38 : 0x37ffe8, 20, 0x380498);
        if (!page || shownMosaic != mosaic) {
            const int w = (mosaic >> 2) + 1, h = (mosaic >> 4) + 1; std::vector<uint32_t> px(cardPixels.size()); for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i) px[(size_t)(j * W + i)] = cardPixels[(size_t)(j / h * h * W + i / w * w)];
            GbaHelpMode::fill(a, page, px, W, H); shownMosaic = mosaic;
        }
        clear(a, cardPixels[0]); if (page) SDL_RenderCopy(a.ren, page.get(), nullptr, nullptr);
    }
    void draw(App& a, float) override { const auto& d = data(a); if (d.all.empty()) return; if (!card) drawRoll(a, d); else if (kind == All2500) drawCard(a, d); else drawWords(a, d); }
};

// The cat behind the battle's "Congratulations!": SELECT makes it look out from behind the sign, up, right, down or left; the rays are in front of it as well (0x08003FC0, set up by 0x08004078).
struct GbaSignCat {
    int count = 0, side = 0; GbaHelpMode::Texture tex{nullptr, SDL_DestroyTexture}; int made = -1;
    void press(App& a, int random) { if (count || !GbaEndingMode::available(a)) return; side = random & 3; count = 0x50; }   // only when it is back
    void tick() { if (count > 0) --count; }
    float reach() const { return std::min({30, 0x50 - count, count}) / 30.0f; }   // 30 ticks out, 20 still, 30 back
    void draw(App& a, const SDL_FRect& letters) {   // call it before the sign; letters: the sign's lettering on the screen, 186 x 24 dots on the GBA; the cat's 32 x 32 square starts in the middle and ends 18 dots past the letters
        if (!count) return;
        SDL_Texture* own = a.ensureGbaCharTexture() ? a.gbaCatTex.get() : nullptr; const float dot = letters.w / 186.0f, half = 16 * dot;   // a drawn character has its own cat there (0x08087B00)
        if (!own && !tex) {
            const GbaHelpMode::Data& all = GbaEndingMode::data(a); if (all.all.empty()) return;
            GbaHelpMode::Data d; d.start = 0x84174; d.all = all.all.substr(0x380518 - 0x350a38); const std::vector<uint8_t> t = d.unpack(0x8626c); if (t.size() < 5120 + 512) return;
            std::vector<uint32_t> px(32 * 32, 0); for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) { const int two = t[(size_t)(5120 + (y / 8 * 4 + x / 8) * 32 + y % 8 * 4 + x % 8 / 2)], k = x & 1 ? two >> 4 : two & 15; if (k) px[(size_t)(y * 32 + x)] = d.color(0x84174u + 2u * (uint32_t)k); }
            GbaHelpMode::fill(a, tex, px, 32, 32); SDL_SetTextureBlendMode(tex.get(), SDL_BLENDMODE_BLEND);
        }
        const float mx = letters.x + letters.w / 2, my = letters.y + letters.h / 2, go = reach() * (18 * dot + (side & 1 ? letters.w : letters.h) / 2);
        const float x = mx + (side == 1 ? go : side == 3 ? -go : 0), y = my + (side == 2 ? go : side == 0 ? -go : 0);
        const int k = ccr::GbaCharSlot::kSize; const SDL_Rect first{0, 0, k, k}; const SDL_FRect to{x - half, y - half, 2 * half, 2 * half};
        SDL_RenderCopyExF(a.ren, own ? own : tex.get(), own ? &first : nullptr, &to, side * 90.0, nullptr, SDL_FLIP_NONE);
    }
};
