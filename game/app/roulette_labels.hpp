// Roulette Graphics option: puts Dreamcast, HD (iPad/Android) or Game Boy Advance labels on either drum, in English or Japanese.
// All pictures come from the player's own files; the four GBA-only names exist only in the GBA ROM (tools/export_gba_roulette.py).
#pragma once
#include "../core/roulette_gba.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

struct LabelImage {
    int w = 0, h = 0; std::vector<uint8_t> rgba;
    bool ok() const { return !rgba.empty(); }
};

// Area average: enlarged GBA pixels stay square and sharp, larger sources shrink cleanly.
inline LabelImage resampleLabel(const LabelImage& s, int w, int h) {
    LabelImage o{w, h, std::vector<uint8_t>((size_t)w * h * 4)};
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const float x0 = (float)x * s.w / w, x1 = (float)(x + 1) * s.w / w, y0 = (float)y * s.h / h, y1 = (float)(y + 1) * s.h / h;
        float sum[4] = {}, area = 0.0f;
        for (int v = (int)y0; v < s.h && v < y1; ++v) for (int u = (int)x0; u < s.w && u < x1; ++u) {
            const float a = (std::min(x1, u + 1.0f) - std::max(x0, (float)u)) * (std::min(y1, v + 1.0f) - std::max(y0, (float)v));
            if (a <= 0.0f) continue;
            area += a; for (int c = 0; c < 4; ++c) sum[c] += a * s.rgba[((size_t)v * s.w + u) * 4 + c];
        }
        for (int c = 0; c < 4; ++c) o.rgba[((size_t)y * w + x) * 4 + c] = (uint8_t)std::lround(sum[c] / area);
    }
    return o;
}

class RouletteLabels {
public:
    enum Source { Dreamcast, Hd, Gba, SourceCount };
    // Names in the order of the drum's eight faces, then the four GBA-only ones.
    enum Name { SlowDown, MouseMania, CatMania, PlaceAgain, EverybodyMove, SpeedUp, CatAttack, MouseMonopoly, KittenMania, StealingMania, Blindfold, NightTime, NameCount };
    using Faces = std::array<int, 8>;
    struct Rect { int x, y, w, h; };
    static constexpr Rect kDcFace[8] = {{0,17,29,152}, {33,13,28,160}, {64,15,27,158}, {94,17,29,154}, {125,23,28,146}, {157,23,26,148}, {188,19,28,156}, {224,17,28,158}};   // texture coordinates of the drum model's faces (object 0x8c0b302c); the labels lie on their side

    void load(const std::string& root) {
        if (loaded_) return; loaded_ = true;
        const LabelImage gba = read(root + "/gba/roulette_labels.tex.bin", 128, 576);
        static constexpr int rom[NameCount] = {3, 0, 1, 5, 4, 2, 9, 7, 10, 6, 8, 11};
        if (gba.ok()) for (int ja = 0; ja < 2; ++ja) for (int n = 0; n < NameCount; ++n) images_[Gba][ja][n] = crop(gba, {0, ((ja ? 0 : 12) + rom[n]) * 24, 128, 24});
        for (int ja = 0; ja < 2; ++ja) { const LabelImage hd = read(root + (ja ? "/ret_all/loc_ja/img_99.tex.bin" : "/ret_all/loc_en/img_99.tex.bin"), 0, 0); if (hd.w >= 364 && hd.h >= 513) for (int n = 0; n < 8; ++n) images_[Hd][ja][n] = crop(hd, {14, 1 + 64 * n, 350, 64}); }
        const std::string dc[2] = {root + "/ret_all/dc_roulette.tex.bin", root + "/ret_all/dc_loc_ja/dc_roulette.tex.bin"};
        for (int ja = 0; ja < 2; ++ja) { const LabelImage sheet = read(dc[ja], 256, 256); if (sheet.ok()) for (int n = 0; n < 8; ++n) images_[Dreamcast][ja][n] = turn(crop(sheet, kDcFace[n])); }
    }
    bool has(Source s) const { return images_[s][0][MouseMania].ok(); }
    // "auto" and choices whose files are missing: HD labels when installed, else Dreamcast, else GBA.
    Source resolve(const std::string& want) const {
        const Source w = want == "dreamcast" ? Dreamcast : want == "gba" ? Gba : Hd;
        for (Source s : {w, Hd, Dreamcast, Gba}) if (has(s)) return s;
        return w;
    }
    // A source without Japanese labels (an install made before they were exported) borrows the Dreamcast's, then the GBA's.
    const LabelImage* image(Source s, bool japanese, int name) const {
        if (name >= 8) s = Gba;
        if (japanese) for (Source k : {s, Dreamcast, Gba}) if (images_[k][1][name].ok()) return &images_[k][1][name];
        return images_[s][0][name].ok() ? &images_[s][0][name] : nullptr;
    }
    // The eight names on the drum. A GBA-only outcome takes the place of the label its angle shows; `spin` varies which of the others pass by.
    static Faces faces(int outcome, bool gbaRoulette, int spin) {
        Faces f; for (int i = 0; i < 8; ++i) f[i] = i;
        if (!gbaRoulette && outcome < 8) return f;
        const int stop = kFaceOfOutcome[poseOutcome(outcome)];
        if (outcome > ccr::GbaGoldenMice) {
            static constexpr int name[4] = {StealingMania, Blindfold, KittenMania, NightTime}, next[4] = {Blindfold, StealingMania, NightTime, KittenMania};
            f[stop] = name[outcome - ccr::GbaStealing]; f[(stop + 1) & 7] = next[outcome - ccr::GbaStealing];
        } else { f[(stop + 3) & 7] = 8 + (spin & 3); f[(stop + 5) & 7] = 8 + ((spin + 2) & 3); }   // on the far side when the drum stops
        return f;
    }
    // The shared outcome whose stopping angle an outcome uses.
    static int poseOutcome(int outcome) { static constexpr int pose[5] = {1, 2, 3, 0, 6}; return outcome < 8 ? outcome : pose[outcome - 8]; }
private:
    static constexpr int kFaceOfOutcome[8] = {CatMania, MouseMania, SpeedUp, SlowDown, PlaceAgain, EverybodyMove, CatAttack, MouseMonopoly};
    static LabelImage read(const std::string& path, int w, int h) {
        LabelImage o; FILE* f = fopen(path.c_str(), "rb"); if (!f) return o;
        uint32_t size[2];
        if (fread(size, 4, 2, f) == 2 && size[0] && size[1] && size[0] <= 4096 && size[1] <= 4096 && (!w || ((int)size[0] == w && (int)size[1] == h))) {
            o.w = (int)size[0]; o.h = (int)size[1]; o.rgba.resize((size_t)o.w * o.h * 4);
            if (fread(o.rgba.data(), 1, o.rgba.size(), f) != o.rgba.size()) o = LabelImage{};
        }
        fclose(f); return o;
    }
    static LabelImage crop(const LabelImage& s, Rect r) {
        LabelImage o{r.w, r.h, {}}; o.rgba.reserve((size_t)r.w * r.h * 4);
        for (int y = 0; y < r.h; ++y) { const auto row = s.rgba.begin() + (((size_t)(r.y + y) * s.w + r.x) * 4); o.rgba.insert(o.rgba.end(), row, row + r.w * 4); }
        return o;
    }
public:
    static LabelImage turn(const LabelImage& s) {        // swaps x and y: the Dreamcast sheet stores its labels transposed
        LabelImage o{s.h, s.w, std::vector<uint8_t>(s.rgba.size())};
        for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) std::copy_n(&s.rgba[((size_t)y * s.w + x) * 4], 4, &o.rgba[((size_t)x * o.w + y) * 4]);
        return o;
    }
    // Paints a label over a rectangle of a texture; `bleed` repeats its edge outwards so that filtering never mixes in the old picture.
    static void paint(std::vector<uint8_t>& art, int width, int height, const LabelImage& label, Rect r, int bleed) {
        const LabelImage fit = resampleLabel(label, r.w, r.h);
        for (int y = std::max(0, r.y - bleed); y < std::min(height, r.y + r.h + bleed); ++y) for (int x = std::max(0, r.x - bleed); x < std::min(width, r.x + r.w + bleed); ++x) {
            const int u = std::clamp(x - r.x, 0, r.w - 1), v = std::clamp(y - r.y, 0, r.h - 1);
            std::copy_n(&fit.rgba[((size_t)v * r.w + u) * 4], 4, &art[((size_t)y * width + x) * 4]);
        }
    }
private:
    bool loaded_ = false;
    LabelImage images_[SourceCount][2][NameCount];
};
