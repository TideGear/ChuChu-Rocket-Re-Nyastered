// Dreamcast 3D character models (assets/dreamcast/models.bin from tools/export_dc_models.py), drawn with SDL_RenderGeometry: the triangles are transformed
// on the CPU (yaw, pitch, uniform scale, perspective), sorted back to front (the Dreamcast draws chunk models without a depth buffer in the same way) and
// submitted in runs of one texture. Works with the software and the accelerated renderer.
#pragma once
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <array>
#include <string>
#include <vector>
#include <functional>
#include <utility>
#include <map>
#include "gl_raster.hpp"
struct Model3D {
    struct V { float x, y, z, u, v, nx, ny, nz; };
    struct Tri { uint8_t mat; V v[3]; bool alphaStrip = false; bool envMap = false; bool untextured = false; };   // alphaStrip: the Ninja strip chunk's use-alpha flag (0x08), exported in the material byte's top bit
    std::string name; std::vector<Tri> tris; std::vector<uint32_t> matTex; std::vector<std::vector<float>> frames; bool hasStripAlpha = false; std::vector<std::array<uint8_t, 8>> colours;   /* CCM4: per triangle material diffuse then ambient (B, G, R, A) */   // animation poses: 18 floats per triangle (3 x position xyz + normal xyz)
    // Corners that are the same in every pose and on the same kind of surface are transformed once: shared[index[3 * triangle + k]] is the corner (3 * triangle + k) to read.
    std::vector<uint32_t> shared, index;
    // Only these three per-triangle fields affect surface() in the indexed path.
    // Texture remaps and translucency masks are still evaluated on every draw.
    std::vector<uint32_t> surfaceEnds;
    void shareCorners() {
        surfaceEnds.clear();
        for (size_t i = 1; i < tris.size(); ++i) {
            const auto& a = tris[i - 1]; const auto& b = tris[i];
            if (a.mat != b.mat || a.untextured != b.untextured || a.alphaStrip != b.alphaStrip)
                surfaceEnds.push_back((uint32_t)i);
        }
        if (!tris.empty()) surfaceEnds.push_back((uint32_t)tris.size());
        const size_t count = tris.size() * 3; shared.clear(); index.assign(count, 0);
        const auto surface = [&](size_t t) { return (uint64_t)(tris[t].envMap ? 1 : 0) | (tris[t].mat == 10 ? 2u : 0u); };
        const auto same = [&](uint32_t a, uint32_t b) {
            if (surface(a / 3) != surface(b / 3) || memcmp(&tris[a / 3].v[a % 3], &tris[b / 3].v[b % 3], sizeof(V)) != 0) return false;
            if (a / 3 < colours.size() && b / 3 < colours.size() && colours[a / 3] != colours[b / 3]) return false;
            for (const auto& f : frames) if (memcmp(&f[a * 6], &f[b * 6], 24) != 0) return false;
            return true;
        };
        size_t slots = 16; while (slots < count * 2) slots *= 2;
        std::vector<uint32_t> table(slots, UINT32_MAX);
        for (uint32_t c = 0; c < count; ++c) {
            uint32_t words[8]; memcpy(words, &tris[c / 3].v[c % 3], 32);
            uint64_t h = 1469598103934665603ull + surface(c / 3); for (uint32_t w : words) h = (h ^ w) * 1099511628211ull;
            for (const auto& f : frames) { memcpy(words, &f[c * 6], 24); for (int i = 0; i < 6; ++i) h = (h ^ words[i]) * 1099511628211ull; }
            size_t at = (h ^ (h >> 32)) & (slots - 1);
            while (table[at] != UINT32_MAX && !same(shared[table[at]], c)) at = (at + 1) & (slots - 1);
            if (table[at] == UINT32_MAX) { table[at] = (uint32_t)shared.size(); shared.push_back(c); }
            index[c] = table[at];
        }
    }
};
// Lighting: the Dreamcast chunk models carry vertex normals (chunk type 41) and a material with diffuse 0xffffffff and ambient 0x7f7f7fff; the colour of a vertex is
// ambient + diffuse * max(0, N.L) with N turned to view space. L, ambient and diffuse are set from the fit against the mobile art (docs/dreamcast_models.md) or CCR_LIGHT=lx,ly,lz,amb,diff.
struct ModelLight { float lx = 0.0f, ly = 0.25f, lz = 0.5f, amb = 0.3f, diff = 0.559f; };   // the game's own Battle light read from the rocket lids (0.3 + max(0, 0.5 up + 0.25 screen-up)); the earlier fit to the mobile turntable was 0.6, 0.1, 0.5, 0.75, 0.8   // fitted to the mobile turntable (tools/fit_light.py, fine pass): mean luminance error 0.080 (first guess 0.148)
inline ModelLight& modelLight() {
    static ModelLight l; static bool init = false;
    if (!init) { init = true; if (const char* e = getenv("CCR_LIGHT")) sscanf(e, "%f,%f,%f,%f,%f", &l.lx, &l.ly, &l.lz, &l.amb, &l.diff); float n = sqrtf(l.lx * l.lx + l.ly * l.ly + l.lz * l.lz); if (n > 0) { l.lx /= n; l.ly /= n; l.lz /= n; } }
    return l;
}
struct ModelPack {
    std::vector<SDL_Texture*> textures; std::vector<Model3D> models;
    std::vector<std::vector<uint8_t>> cpuPixels;
    mutable std::map<int, std::vector<std::pair<SDL_Point, std::vector<uint8_t>>>> mipCache;   // softRender mip chains (level 0 first), built on first use
    std::vector<SDL_Point> cpuSize;   // RGBA bytes of every texture, for the software rasteriser (softRender)
    mutable std::vector<float> sceneDepth;
    // Raster scale cap (pixels per logical pixel), pinned by CCR_3D_SCALE for benchmarks. A cap below the output scale draws the scene smaller and upscales it; that path
    // is lowered by the frame loop only while the CPU side of drawing runs over budget (3840x2160 took 42 ms; capped at 1.4 it takes 17).
    mutable float scaleCap = 100.0f, lastOutputScale = 1.0f;   // lastOutputScale: the scale the last draw would use uncapped
    // Phones render the 3D layers at no more than this many pixels per logical pixel (a 3120x1440 screen would ask for 1.875) and smooth them up; desktop is not limited.
#ifdef __ANDROID__
    static constexpr float kScaleCeiling = 1.25f;
#else
    static constexpr float kScaleCeiling = 100.0f;
#endif
    mutable int sceneWidth = 0, sceneHeight = 0;
    mutable bool sceneDepthDirty = false;

    struct SoftTri;
    mutable GlRaster gpu;   // draws the triangles instead of softRender where it is available
    struct CachedLayer {
        std::vector<SoftTri> tris;   // GPU: the triangles themselves
        SDL_Texture* tex = nullptr;
        SDL_Rect src{};
        SDL_FRect dst{};
        bool upscaled = false, complete = true;   // complete: replaying this layer reproduces the draw (false when it had an additive part or its texture failed)
        void clear() {
            if (tex) { SDL_DestroyTexture(tex); tex = nullptr; }
            src = {}; dst = {}; upscaled = false; complete = true; tris.clear();
        }
        void draw(SDL_Renderer* ren) const {
            if (!tex) return;
            SDL_SetTextureScaleMode(tex, upscaled ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
            if (upscaled) {
                SDL_SetTextureBlendMode(tex, SDL_ComposeCustomBlendMode(
                    SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                    SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD));
            } else {
                SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            }
            SDL_RenderCopyF(ren, tex, &src, &dst);
        }
    };
    struct BoardCache {
        uint64_t key = 0;
        bool valid = false;
        CachedLayer floor, walls;
        std::vector<CachedLayer> pads;   // holes and generators, in draw order
        std::vector<float> depth;        // the scene depth after the board, when it was drawn inside a depth scene
        bool complete() const { for (const auto& p : pads) if (!p.complete) return false; return floor.complete && walls.complete; }
        void clear() { floor.clear(); walls.clear(); for (auto& p : pads) p.clear(); pads.clear(); depth.clear(); valid = false; }
    };
    struct Hash {   // FNV-1a over plain values (floats and integers without padding)
        uint64_t value = 14695981039346656037ull;
        template <class T> void add(const T& v) { const auto* b = reinterpret_cast<const uint8_t*>(&v); for (size_t i = 0; i < sizeof v; ++i) { value ^= b[i]; value *= 1099511628211ull; } }
    };
    mutable BoardCache boardCache;
    struct SkyCache {
        uint64_t key = 0;
        bool valid = false;
        CachedLayer layer;
        void clear() { layer.clear(); valid = false; }
    };
    mutable SkyCache skyCache;
    struct StreamSlot { SDL_Texture* tex = nullptr; int w = 0, h = 0; };
    mutable std::vector<StreamSlot> streamPool;
    mutable size_t streamUsed = 0;

    void beginFrame() const { streamUsed = 0; gpu.beginFrame(); }
    void replay(SDL_Renderer* ren, const CachedLayer& layer) const { if (!layer.tris.empty()) softRender(ren, layer.tris); else layer.draw(ren); }
    SDL_Texture* acquireStreamTex(SDL_Renderer* ren, int W, int H) const {
        const int allocW = std::max(64, (W + 63) & ~63);
        const int allocH = std::max(64, (H + 63) & ~63);
        if (streamUsed >= 256) streamUsed = 0;
        for (size_t j = streamUsed; j < streamPool.size(); ++j) {
            const auto& s = streamPool[j];
            if (s.tex && s.w >= W && s.h >= H && s.w <= allocW * 2 && s.h <= allocH * 2) {
                if (j != streamUsed) std::swap(streamPool[streamUsed], streamPool[j]);
                return streamPool[streamUsed++].tex;
            }
        }
        SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, allocW, allocH);
        if (!tex) return nullptr;
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        streamPool.insert(streamPool.begin() + (ptrdiff_t)streamUsed, StreamSlot{tex, allocW, allocH});
        return streamPool[streamUsed++].tex;
    }
    float effectiveScale(SDL_Renderer* ren, float maxScale = 100.0f) const {
        int ow = 0, oh = 0, lw = 0, lh = 0;
        SDL_GetRendererOutputSize(ren, &ow, &oh);
        SDL_RenderGetLogicalSize(ren, &lw, &lh);
        if (!lw || !lh) { lw = ow; lh = oh; }
        if (lw <= 0 || lh <= 0) return 1.0f;
        const float outputScale = std::max(0.25f, std::min(ow / (float)lw, oh / (float)lh));
        return std::max(0.25f, std::min({outputScale, scaleCap, kScaleCeiling, maxScale}));
    }
    void beginDepthScene(SDL_Renderer* ren) const {
        int ow = 0, oh = 0, lw = 0, lh = 0;
        SDL_GetRendererOutputSize(ren, &ow, &oh);
        SDL_RenderGetLogicalSize(ren, &lw, &lh);
        if (!lw || !lh) { lw = ow; lh = oh; }
        const float sc = effectiveScale(ren);
        sceneWidth = std::max(1, (int)std::ceil(lw * sc) + 2);
        sceneHeight = std::max(1, (int)std::ceil(lh * sc) + 2);
        sceneDepthDirty = true;
    }
    void ensureDepthScene() const {
        if (sceneWidth > 0 && sceneDepthDirty) {
            sceneDepth.assign((size_t)sceneWidth * sceneHeight, -1.0f);
            sceneDepthDirty = false;
        }
    }
    void restoreDepthScene(const std::vector<float>& snap) const { sceneDepth = snap; sceneDepthDirty = false; }
    // Collects the GPU draws of a whole field (see GlRaster::beginBatch). flushBatch goes before anything SDL draws itself inside it.
    struct Batch {
        const ModelPack& pack; SDL_Renderer* ren;
        Batch(const ModelPack& p, SDL_Renderer* r) : pack(p), ren(r) { pack.gpu.beginBatch(); }
        ~Batch() { pack.gpu.endBatch(ren); }
        Batch(const Batch&) = delete; Batch& operator=(const Batch&) = delete;
    };
    // Uploads every texture and compiles the shader with one triangle each outside the screen, so the first 3D screen does not stop for it.
    void warm(SDL_Renderer* ren) const {
        if (!gpu.usable(ren)) return;
        std::vector<SoftTri> tris;
        const auto add = [&](int tex, bool wrap, bool translucent, bool mip = false) {
            SoftTri t{}; t.tex = tex; t.wrap = wrap; t.translucent = translucent; t.mip = mip;
            for (int k = 0; k < 3; ++k) { t.p[k] = {-40.0f - (float)(k == 1) * 8, -40.0f - (float)(k == 2) * 8}; t.iw[k] = 0.01f; }
            tris.push_back(t);
        };
        for (int i = -2; i < (int)cpuPixels.size(); ++i) add(i, false, (i & 1) != 0);
        if (const Model3D* floor = find("floor")) for (uint32_t tex : floor->matTex) add((int)tex, true, false);   // the floor repeats its texture
        if (const Model3D* sky = find("sky")) for (uint32_t tex : sky->matTex) add((int)tex, false, false, true);   // the sky uses mip levels
        softRender(ren, tris);
    }
    void flushBatch(SDL_Renderer* ren) const { gpu.flush(ren); }
    void endDepthScene() const { sceneWidth = sceneHeight = 0; sceneDepthDirty = false; gpu.endScene(); }
    ModelPack() = default;
    ModelPack(const ModelPack&) = delete;
    ModelPack& operator=(const ModelPack&) = delete;
    ~ModelPack() { clear(); }
    void clear() {
        for (auto* texture : textures) SDL_DestroyTexture(texture);
        textures.clear();
        for (auto& s : streamPool) if (s.tex) SDL_DestroyTexture(s.tex);
        streamPool.clear(); streamUsed = 0;
        boardCache.clear();
        skyCache.clear();
        gpu.clear();
        models.clear(); cpuPixels.clear(); cpuSize.clear(); mipCache.clear(); extraTexture = -1;
    }
    // Replaces the pixels the software rasteriser reads (the battle roulette drum).
    void setCpuTexture(int index, int w, int h, std::vector<uint8_t> rgba) { cpuPixels[index] = std::move(rgba); cpuSize[index] = {w, h}; mipCache.erase(index); gpu.dropTexture(index); }
    void cpuTextureChanged(int index, const SDL_Rect& r) { mipCache.erase(index); gpu.updateTexture(index, r, cpuPixels[(size_t)index].data(), cpuSize[(size_t)index].x); }   // part of cpuPixels[index] was painted
    // A texture that is not part of the pack (the Mobile roulette drum), in the slot after the pack's own. The slot goes away with them.
    int extraTexture = -1;
    void setExtraTexture(int w, int h, const std::vector<uint8_t>& rgba) {
        if (extraTexture < 0) { extraTexture = (int)cpuPixels.size(); cpuPixels.emplace_back(); cpuSize.push_back({0, 0}); }
        setCpuTexture(extraTexture, w, h, rgba);
    }
    const Model3D* find(const std::string& n) const { for (const auto& m : models) if (m.name == n) return &m; return nullptr; }
    bool load(SDL_Renderer* ren, const std::string& path) {
        ModelPack loaded;
        if (!loaded.read(ren, path)) return false;
        textures.swap(loaded.textures);
        models.swap(loaded.models); cpuPixels.swap(loaded.cpuPixels); cpuSize.swap(loaded.cpuSize); extraTexture = -1;
        gpu.clear(); mipCache.clear(); boardCache.clear(); skyCache.clear();   // they hold the previous pack's textures
        return true;
    }
private:
    bool read(SDL_Renderer* ren, const std::string& path) {
        FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
        std::vector<uint8_t> d; uint8_t buf[65536]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + n); fclose(f);
        size_t p = 0;
        auto remaining = [&] { return d.size() - p; };
        auto rd = [&](void* o, size_t k) { if (k > remaining()) return false; memcpy(o, d.data() + p, k); p += k; return true; };
        char magic[4]; uint32_t nt; if (!rd(magic, 4) || (memcmp(magic, "CCM3", 4) && memcmp(magic, "CCM4", 4)) || !rd(&nt, 4)) return false; const bool ccm4 = !memcmp(magic, "CCM4", 4);
        for (uint32_t i = 0; i < nt; i++) {
            uint16_t w, h;
            if (!rd(&w, 2) || !rd(&h, 2) || !w || !h || h > remaining() / (size_t(w) * 4)) return false;
            SDL_Texture* t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
            if (!t) return false;
            drawlog::name(t, "models/" + std::to_string(i)); textures.push_back(t); cpuPixels.emplace_back(d.data() + p, d.data() + p + (size_t)w * h * 4); cpuSize.push_back({w, h});
            if (SDL_UpdateTexture(t, nullptr, d.data() + p, w * 4) != 0 ||
                SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND) != 0) return false;
            p += (size_t)w * h * 4;
        }
        uint32_t nm; if (!rd(&nm, 4)) return false;
        for (uint32_t i = 0; i < nm; i++) {
            Model3D m; char nm24[25] = {}; uint32_t ntri, nmat; if (!rd(nm24, 24) || !rd(&ntri, 4) || !rd(&nmat, 4)) return false; m.name = nm24;
            if (nmat > remaining() / 4) return false;
            m.matTex.resize(nmat); if (nmat && !rd(m.matTex.data(), size_t(nmat) * 4)) return false;
            constexpr size_t triangleBytes = 1 + 3 * 32;
            if (ntri > remaining() / triangleBytes) return false;
            m.tris.resize(ntri);
            for (auto& t : m.tris) { if (!rd(&t.mat, 1)) return false; t.untextured = (t.mat & 0xc0) == 0xc0; t.alphaStrip = !t.untextured && (t.mat & 0x80) != 0; t.envMap = !t.untextured && (t.mat & 0x40) != 0; t.mat &= 0x3f;   /* 0xc0: a strip without UVs and without environment mapping, drawn untextured (white x light: the Pian's white piece) */ if (t.alphaStrip) m.hasStripAlpha = true; for (auto& v : t.v) if (!rd(&v, 32)) return false; }
            const size_t frameBytes = size_t(ntri) * 18 * 4;
            uint32_t nf;
            if (!rd(&nf, 4) || (nf && (!frameBytes || nf > remaining() / frameBytes))) return false;
            m.frames.resize(nf);
            for (auto& fr : m.frames) { fr.resize((size_t)ntri * 18); if (!rd(fr.data(), fr.size() * 4)) return false; }
            if (ccm4) { uint32_t nc; if (!rd(&nc, 4) || (nc && (nc != ntri || nc > remaining() / 8))) return false; m.colours.resize(nc); for (auto& c : m.colours) if (!rd(c.data(), 8)) return false; }
            m.shareCorners(); models.push_back(std::move(m));
        }
        return true;
    }
public:
    struct SoftTri { SDL_FPoint p[3]; float iw[3], u[3], v[3], light[3]; int tex; bool translucent; bool wrap = false; bool mip = false; bool additive = false; bool rgb = false; bool depthWrite = false; float lightRGB[3][3] = {}; };   // rgb: per-channel vertex light (material colours)   // wrap: repeat the texture (the floor quad's UVs run past 1)

    // A free camera over the Dreamcast field (the round result, core/result_camera.hpp). Every field model is projected for the usual view straight down from 218 units and keeps its true
    // 1 / depth, so its point on the board can be recovered and seen from anywhere else. World units: 15 per cell, y up, z down the board; that usual eye stands at (72, 218, 85.5) (0x8c02757c).
    struct SceneCamera {
        bool on = false; float eye[3]{}, right[3]{}, up[3]{}, front[3]{}; SDL_FPoint centre{}; float ppu = 1;
        static constexpr float kEyeX = 72.0f, kEyeY = 218.0f, kEyeZ = 85.5f, kNear = 1.0f;
        void aim(const float (&from)[3], const float (&to)[3], SDL_FPoint screenCentre, float pixelsPerUnit) {   // njLookAt with the up axis upright
            on = true; centre = screenCentre; ppu = pixelsPerUnit; float n = 0;
            for (int i = 0; i < 3; ++i) { eye[i] = from[i]; front[i] = to[i] - from[i]; n += front[i] * front[i]; }
            n = 1.0f / std::sqrt(std::max(n, 1e-9f)); for (float& v : front) v *= n;
            const float h = 1.0f / std::sqrt(std::max(front[0] * front[0] + front[2] * front[2], 1e-9f));
            right[0] = -front[2] * h; right[1] = 0; right[2] = front[0] * h;
            up[0] = right[1] * front[2] - right[2] * front[1]; up[1] = right[2] * front[0] - right[0] * front[2]; up[2] = right[0] * front[1] - right[1] * front[0];
        }
        // The Dreamcast's lights are fixed to the camera, and the models' light formulas are written for the view straight down: turn a normal into that view's axes.
        void turnNormal(float& x, float& y, float& z) const {
            if (!on) return;
            const float a = x * right[0] + y * right[1] + z * right[2], b = x * up[0] + y * up[1] + z * up[2], c = -(x * front[0] + y * front[1] + z * front[2]);
            x = a; y = c; z = -b;
        }
        void faceViewer(float& x, float& y, float& z) const {   // a flat sprite of the usual view (x right, z down the screen) as a sprite of this one
            if (!on) return;
            const float a = x, b = -z, c = y;
            x = a * right[0] + b * up[0] - c * front[0]; y = a * right[1] + b * up[1] - c * front[1]; z = a * right[2] + b * up[2] - c * front[2];
        }
        void view(const float (&w)[3], float (&v)[3]) const {
            const float x = w[0] - eye[0], y = w[1] - eye[1], z = w[2] - eye[2];
            v[0] = x * right[0] + y * right[1] + z * right[2]; v[1] = x * up[0] + y * up[1] + z * up[2]; v[2] = x * front[0] + y * front[1] + z * front[2];
        }
        bool project(const float (&w)[3], SDL_FPoint& p, float& pixels) const {   // pixels: of one world unit there
            float v[3]; view(w, v); if (v[2] < kNear) return false;
            pixels = ppu * kEyeY / v[2]; p = {centre.x + v[0] * pixels, centre.y - v[1] * pixels}; return true;
        }
    };
    mutable SceneCamera camera3d;
    void appendWorldTri(const SoftTri& t, const float (&world)[3][3], std::vector<SoftTri>& out) const {   // projects through camera3d, cut at the near plane
        struct C { float v[3], u, w, light, rgb[3]; } in[3], poly[4]; int n = 0;
        for (int k = 0; k < 3; ++k) { camera3d.view(world[k], in[k].v); in[k].u = t.u[k]; in[k].w = t.v[k]; in[k].light = t.light[k]; for (int c = 0; c < 3; ++c) in[k].rgb[c] = t.lightRGB[k][c]; }
        for (int k = 0; k < 3; ++k) {
            const C& a = in[k]; const C& b = in[(k + 1) % 3]; const bool ain = a.v[2] >= SceneCamera::kNear, bin = b.v[2] >= SceneCamera::kNear;
            if (ain) poly[n++] = a;
            if (ain != bin) {
                const float f = (SceneCamera::kNear - a.v[2]) / (b.v[2] - a.v[2]); const auto mix = [f](float x, float y) { return x + (y - x) * f; }; C c;
                for (int i = 0; i < 3; ++i) { c.v[i] = mix(a.v[i], b.v[i]); c.rgb[i] = mix(a.rgb[i], b.rgb[i]); }
                c.v[2] = SceneCamera::kNear; c.u = mix(a.u, b.u); c.w = mix(a.w, b.w); c.light = mix(a.light, b.light); poly[n++] = c;
            }
        }
        for (int k = 1; k + 1 < n; ++k) {
            SoftTri o = t; const C* q[3] = {&poly[0], &poly[k], &poly[k + 1]};
            for (int i = 0; i < 3; ++i) {
                const float iw = 1.0f / q[i]->v[2], pixels = camera3d.ppu * SceneCamera::kEyeY * iw;
                o.p[i] = {camera3d.centre.x + q[i]->v[0] * pixels, camera3d.centre.y - q[i]->v[1] * pixels}; o.iw[i] = iw; o.u[i] = q[i]->u; o.v[i] = q[i]->w; o.light[i] = q[i]->light;
                for (int c = 0; c < 3; ++c) o.lightRGB[i][c] = q[i]->rgb[c];
            }
            out.push_back(o);
        }
    }
    // Blended triangles go far to near like the PowerVR's (by the smallest 1 / depth), after the solid ones.
    static void sortForDepth(std::vector<SoftTri>& tris) {
        std::stable_sort(tris.begin(), tris.end(), [](const SoftTri& a, const SoftTri& b) {
            if (a.translucent != b.translucent) return !a.translucent;
            return a.translucent && std::min({a.iw[0], a.iw[1], a.iw[2]}) < std::min({b.iw[0], b.iw[1], b.iw[2]});
        });
    }
    std::vector<SoftTri> seenFromCamera(const std::vector<SoftTri>& tris) const {
        std::vector<SoftTri> out; out.reserve(tris.size());
        for (const auto& t : tris) {
            float world[3][3];
            for (int k = 0; k < 3; ++k) {
                const float depth = 1.0f / t.iw[k], units = depth / (camera3d.ppu * SceneCamera::kEyeY);
                world[k][0] = SceneCamera::kEyeX + (t.p[k].x - camera3d.centre.x) * units; world[k][1] = SceneCamera::kEyeY - depth; world[k][2] = SceneCamera::kEyeZ + (t.p[k].y - camera3d.centre.y) * units;
            }
            appendWorldTri(t, world, out);
        }
        sortForDepth(out); return out;
    }
    // A rocket of the parade before "Congratulations" (0x8c013780): Translate, RotateZ, RotateX, the launched body in the winner's colours and its flame 7 units below (0x8c01b77c, 0x8c01b7e4).
    template <class Rocket> void drawParadeRocket(SDL_Renderer* ren, const Rocket& r, const Model3D* body, const Model3D* flame, const float (*smoke)[4], int puffs) const {
        std::vector<SoftTri> out;
        auto add = [&](const Model3D* m, float lift, int frame, bool additive) {
            if (!m) return;
            const std::vector<float>* pose = frame >= 0 && !m->frames.empty() ? &m->frames[(size_t)frame % m->frames.size()] : nullptr;
            for (size_t ti = 0; ti < m->tris.size(); ++ti) {
                const auto& tri = m->tris[ti]; if (tri.mat >= m->matTex.size()) continue;
                SoftTri o{}; o.tex = (int)m->matTex[tri.mat]; o.translucent = o.additive = additive; float world[3][3];
                for (int k = 0; k < 3; ++k) {
                    auto v = tri.v[k]; if (pose) { const float* q = &(*pose)[ti * 18 + k * 6]; v.x = q[0]; v.y = q[1]; v.z = q[2]; v.nx = q[3]; v.ny = q[4]; v.nz = q[5]; }
                    const auto p = r.turned({v.x, v.y + lift, v.z}); auto n = r.turned({v.nx, v.ny, v.nz}); camera3d.turnNormal(n.x, n.y, n.z);
                    world[k][0] = r.at.x + p.x; world[k][1] = r.at.y + p.y; world[k][2] = r.at.z + p.z;
                    o.light[k] = std::min(1.0f, 0.3f + std::max(0.0f, 0.5f * n.y - 0.25f * n.z)); o.u[k] = 1.0f - v.v; o.v[k] = v.u;
                }
                appendWorldTri(o, world, out);
            }
        };
        add(body, 0, -1, false); add(flame, -7.0f, r.age & 15, true);
        for (int i = 0; i < puffs; ++i) if (const Model3D* m = find("smoke" + std::to_string((int)smoke[i][3]))) for (const auto& tri : m->tris) {
            SoftTri o{}; o.tex = tri.mat < m->matTex.size() ? (int)m->matTex[tri.mat] : -1; o.translucent = true; float world[3][3];
            for (int k = 0; k < 3; ++k) { float x = tri.v[k].x, y = tri.v[k].y, z = tri.v[k].z; camera3d.faceViewer(x, y, z); world[k][0] = smoke[i][0] + x; world[k][1] = smoke[i][1] + y; world[k][2] = smoke[i][2] + z; o.light[k] = 1; o.u[k] = 1.0f - tri.v[k].v; o.v[k] = tri.v[k].u; }
            appendWorldTri(o, world, out);
        }
        sortForDepth(out); submit(ren, out, nullptr, 100.0f);
    }

    void drawDcPuzzlePreviewDome(SDL_Renderer* ren, const Model3D& lid,
                                 SDL_FPoint position, SDL_FPoint camera,
                                 float pixelsPerUnit, float distance) const {
        // 0x8c015fac..15fd6: Puzzle preview draws at yaw 0 and 0x8000.
        // Battle/Challenge preview takes 0x8c015f60 (0x4000 / 0xc000).
        drawDcRocketDome(ren, lid, position, camera, pixelsPerUnit, 1.0f, distance,
                         nullptr, 0.0f, nullptr, -1, nullptr, nullptr, nullptr, 1.0f, true);
    }

    // The Battle draw task builds a dome from two copies of the lid,
    // at yaw 90 and 270 degrees (0x8c01b4e0, Flycast frame 3100).
    // The launch base alone (0x8c01b97a): the dark place a rocket left in Everybody Move. Unlit, flat on the floor at height 0.1.
    void drawDcRocketBase(SDL_Renderer* ren, const Model3D& base, SDL_FPoint floorPosition, SDL_FPoint cameraCenter, float pixelsPerUnit, float cameraDistance = 218.0f) const {
        std::vector<SoftTri> out;
        for (const auto& tri : base.tris) {
            if (tri.mat >= base.matTex.size()) continue;
            SoftTri o{}; o.tex = base.matTex[tri.mat];
            for (int i = 0; i < 3; ++i) {
                const auto& v = tri.v[i]; const float depth = cameraDistance - 0.1f - v.y, perspective = cameraDistance / depth;
                o.p[i] = {cameraCenter.x + (floorPosition.x - cameraCenter.x + v.x * pixelsPerUnit) * perspective, cameraCenter.y + (floorPosition.y - cameraCenter.y + v.z * pixelsPerUnit) * perspective};
                o.iw[i] = 1.0f / depth; o.light[i] = 0.0f; o.u[i] = 1.0f - v.v; o.v[i] = v.u;
            }
            out.push_back(o);
        }
        softRender(ren, out);
    }

    void drawDcRocketDome(SDL_Renderer* ren, const Model3D& lid, SDL_FPoint floorPosition,
                          SDL_FPoint cameraCenter, float pixelsPerUnit, float pulse,
                          float cameraDistance = 218.0f, const Model3D* oppositeLid = nullptr,
                          float opening = 0.0f, const Model3D* launchedBody = nullptr, int launchAge = -1,
                          const Model3D* launchBase = nullptr, const Model3D* flame = nullptr,
                          const std::vector<int>* smokeBirths = nullptr, float launchScale = 1.0f, bool puzzlePreview = false, float lift = 0.0f) const {   // lift: the height of a closed dome in flight (Everybody Move)
        const float scale = pixelsPerUnit * pulse * launchScale;
        const float diffuseScale = pulse * launchScale;   // the source's uniform dome scale also scales its diffuse normal term
        // Original 0x8c01b628: TranslateZ(+/-opening), RotateY(+/-90),
        // RotateZ(-int(opening * 12743.111328125)). Keep one shared depth
        // buffer for both lid halves and the body as in the original scene.
        const float angle = -(int)(opening * 12743.111328125f) * (6.283185307f / 65536.0f);
        const float ca = std::cos(angle), sa = std::sin(angle);
        std::vector<SoftTri> projected;
        projected.reserve(2 * lid.tris.size());
        for (float side : {1.0f, -1.0f}) {
            const Model3D& half = side < 0.0f && oppositeLid ? *oppositeLid : lid;
            for (const auto& tri : half.tris) {
                if (tri.mat >= half.matTex.size() || half.matTex[tri.mat] >= cpuPixels.size()) continue;
                SoftTri out{};
                out.tex = half.matTex[tri.mat];
                for (int i = 0; i < 3; ++i) {
                    const auto& v = tri.v[i];
                    const float vx = v.x * ca - v.y * sa, vy = v.x * sa + v.y * ca;
                    const float nx = v.nx * ca - v.ny * sa, ny = v.nx * sa + v.ny * ca;
                    const float depth = cameraDistance - lift - vy * pulse * launchScale;
                    const float perspective = cameraDistance / depth;
                    const float dx = floorPosition.x - cameraCenter.x + side * (puzzlePreview ? vx : v.z) * scale;
                    const float dy = floorPosition.y - cameraCenter.y + (puzzlePreview ? side * v.z * scale : -side * vx * scale) + side * opening * pixelsPerUnit;
                    // The live age -1 TA vertices confirm that the Dreamcast's uniform rocket scale also scales its diffuse normal term.
                    float wx = side * v.nz, wy = ny, wz = puzzlePreview ? side * v.nz : -side * nx; camera3d.turnNormal(wx, wy, wz);
                    const float intensity = std::clamp(0.3f + std::max(0.0f, (0.5f * wy - 0.25f * wz) * diffuseScale), 0.0f, 1.0f);
                    const auto intensityByte = (unsigned)(intensity * 255.0f);
                    const float light = (float)(255u * intensityByte / 256u) / 255.0f;
                    out.p[i] = {cameraCenter.x + dx * perspective, cameraCenter.y + dy * perspective};
                    out.iw[i] = 1.0f / depth;
                    out.light[i] = light;
                    // The decoded PVR's axes are transposed relative to the Ninja UVs.
                    out.u[i] = 1.0f - v.v;
                    out.v[i] = v.u;
                }
                projected.push_back(out);
            }
        }
        auto emit = [&](const Model3D* model, float height, int yawUnits, float diffuse, bool shadow, bool additive, int frame, bool translucent = false, bool unlit = false) {
            // Raw TA stream of the launched body (Flycast Puzzle launch, polygons tex 0x80a7fb0 / 0x880a7e58, ages 1-76): base intensity = 0.3 + (0.5 ny - 0.25 nz) exactly
            // (rms 1e-6 over 98 vertices; maximum 0.8 at every age), i.e. the body is lit with unit diffuse. The 1.63 -> 1.0 ramp fitted earlier belonged to the rotating lid halves (tex 0x80ac4f8), whose normals turn with the opening.
            if (!model) return;
            const float yaw = yawUnits * (6.283185307f / 65536.0f), cy = std::cos(yaw), sy = std::sin(yaw);
            const std::vector<float>* pose = frame >= 0 && !model->frames.empty() ? &model->frames[frame % model->frames.size()] : nullptr;
            for (size_t ti = 0; ti < model->tris.size(); ++ti) {
                const auto& tri = model->tris[ti];
                if (tri.mat >= model->matTex.size()) continue;
                SoftTri out{}; out.tex = model->matTex[tri.mat]; out.translucent = additive || translucent; out.additive = additive; bool clipped = false;
                for (int i = 0; i < 3; ++i) {
                    auto v = tri.v[i];
                    if (pose) { const float* p = &(*pose)[ti * 18 + i * 6]; v.x = p[0]; v.y = p[1]; v.z = p[2]; v.nx = p[3]; v.ny = p[4]; v.nz = p[5]; }
                    float x = v.x * cy + v.z * sy, z = -v.x * sy + v.z * cy;
                    float nx = v.nx * cy + v.nz * sy, ny = v.ny, nz = -v.nx * sy + v.nz * cy; camera3d.turnNormal(nx, ny, nz);
                    if (unlit) camera3d.faceViewer(x, v.y, z);   // smoke: a sprite that faces the viewer (0x8c01cc10)
                    const float depth = cameraDistance - height - v.y;
                    if (depth <= 0) { clipped = true; break; }
                    const float perspective = cameraDistance / depth;
                    out.p[i] = {cameraCenter.x + (floorPosition.x - cameraCenter.x + x * pixelsPerUnit) * perspective,
                                cameraCenter.y + (floorPosition.y - cameraCenter.y + z * pixelsPerUnit) * perspective};
                    out.iw[i] = 1.0f / depth;
                    out.light[i] = shadow ? 0.0f : unlit ? 1.0f : 0.3f + diffuse * std::max(0.0f, 0.5f * ny - 0.25f * nz);   // the ambient 0.3 is not scaled by the diffuse factor: the launched body's TA intensities run 0.3..0.642 = 0.3 + (178/255) x 0.49 (Flycast raw TA capture, launch ages 10-77)
                    out.u[i] = 1.0f - v.v; out.v[i] = v.u;
                }
                if (!clipped) projected.push_back(out);
            }
        };
        // Base wrapper 0x8c0e9d44 disables directional lights; material ambient is zero.
        if (launchAge >= 0) emit(launchBase, 0, 0, 1, true, false, -1);
        if (launchAge >= 0 && launchAge <= 200) {
            emit(launchedBody, (float)launchAge, launchAge * 0x200, 1.0f, false, false, -1);
            // 0x8c01b7e4: TranslateY(-7), 16-frame vertex morph. Real
            // packet TSP 0x3891a4db uses ONE / DST_ALPHA (additive on the opaque scene).
            emit(flame, launchAge - 7.0f, launchAge * 0x200, 1.0f, false, true, launchAge & 15);
        }
        if (smokeBirths) for (int born : *smokeBirths) if (launchAge != born)
            emit(find("smoke" + std::to_string((launchAge - born + 15) & 15)), born - 11.0f, 0, 1, false, false, -1, true, true);
        // Flycast ta_util.cpp sortTriangles: translucent triangles sort by
        // their minimum reciprocal depth, far to near, retaining ties.
        std::stable_sort(projected.begin(), projected.end(), [](const SoftTri& a, const SoftTri& b) {
            if (a.translucent != b.translucent) return !a.translucent;
            return a.translucent && std::min({a.iw[0], a.iw[1], a.iw[2]}) < std::min({b.iw[0], b.iw[1], b.iw[2]});
        });
        softRender(ren, projected);
    }

    // log2 for x >= 1 to about 0.01, enough to pick a mip level without a library call per pixel.
    static inline float fastLog2Min1(float x) {
        uint32_t bits = 0;
        std::memcpy(&bits, &x, 4);
        const int exp = (int)((bits >> 23) & 255) - 127;
        bits = (bits & 0x7fffffu) | 0x3f800000u;
        float m = 1.0f;
        std::memcpy(&m, &bits, 4);
        return (float)exp + ((-0.34484843f * m + 2.02466578f) * m - 1.67487759f);
    }
    // Software rasteriser with the PowerVR's per-pixel behaviour (the SDL geometry renderer has no depth buffer, and a painter's order cannot reproduce the real overlaps, such as a wall's end
    // caps, or a mouse's foot meeting its body): depth test on the interpolated 1/w (greater is nearer, later wins ties), perspective-correct texture coordinates, bilinear filtering with
    // clamping (the real tsp words say bilinear and clamp), per-vertex intensity multiplied with the texture and saturated at 255 (intensities above 1.0 are real), and a second pass for the
    // translucent list (depth-tested against the opaque pixels, no depth write, source-alpha blend). Rendered at the output resolution into a small buffer covering the triangles.
    void softRender(SDL_Renderer* ren, const std::vector<SoftTri>& tris, CachedLayer* capture = nullptr, float maxScale = 100.0f) const {
        if (camera3d.on) submit(ren, seenFromCamera(tris), nullptr, maxScale); else submit(ren, tris, capture, maxScale);
    }
    void submit(SDL_Renderer* ren, const std::vector<SoftTri>& tris, CachedLayer* capture, float maxScale) const {
        if (capture) capture->clear();
        if (tris.empty()) return;
        if (gpu.usable(ren)) { gpu.draw(ren, tris, sceneWidth > 0, cpuPixels, cpuSize); if (capture) capture->tris = tris; return; }
        ensureDepthScene();
        int ow = 0, oh = 0, lw = 0, lh = 0; SDL_GetRendererOutputSize(ren, &ow, &oh); SDL_RenderGetLogicalSize(ren, &lw, &lh);
        if (!lw || !lh) { lw = ow; lh = oh; }
        const float outputScale = std::max(0.25f, std::min(ow / (float)lw, oh / (float)lh));
        const float sc = std::max(0.25f, std::min({outputScale, scaleCap, kScaleCeiling, maxScale}));
        if (maxScale >= 99.0f) lastOutputScale = outputScale;
        const bool upscaled = sc < outputScale - 1e-3f;
        float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
        for (const auto& t : tris) for (int k = 0; k < 3; ++k) { minx = std::min(minx, t.p[k].x); maxx = std::max(maxx, t.p[k].x); miny = std::min(miny, t.p[k].y); maxy = std::max(maxy, t.p[k].y); }
        minx = std::max(minx, 0.0f); miny = std::max(miny, 0.0f); maxx = std::min(maxx, (float)lw); maxy = std::min(maxy, (float)lh);   // only the screen is rendered: geometry that surrounds the eye (the sky sphere) projects far past it
        if (!(maxx > minx) || !(maxy > miny)) return;
        int x0 = (int)std::floor(minx * sc) - 1, y0 = (int)std::floor(miny * sc) - 1, x1 = (int)std::ceil(maxx * sc) + 1, y1 = (int)std::ceil(maxy * sc) + 1;
        const bool useSceneDepth = maxScale >= 99.0f && sceneWidth > 0;
        // The one-pixel margin leaves the scene when geometry touches the screen edge; those pixels are off screen, and every remaining one must share the scene depth.
        if (useSceneDepth) { x0 = std::max(x0, 0); y0 = std::max(y0, 0); x1 = std::min(x1, sceneWidth); y1 = std::min(y1, sceneHeight); }
        const int W = x1 - x0, H = y1 - y0;
        if (W <= 0 || H <= 0 || W > 4096 || H > 4096) return;
        static std::vector<uint32_t> color, added; static std::vector<float> depth;
        // The three work buffers are sized here and cleared band by band inside the workers (clearing 18 MB serially cost more than rasterising a band).
        // `added` is only touched by additive and translucent triangles, and the local depth only when the draw reaches outside the shared scene depth.
        bool hasAdditive = false, needAdded = false;
        for (const auto& t : tris) if (t.additive || t.translucent) { needAdded = true; break; }
        const bool needDepth = !useSceneDepth;
        const size_t cells = (size_t)W * H;
        if (color.size() < cells) color.resize(cells);
        if (needAdded && added.size() < cells) added.resize(cells);
        if (needDepth && depth.size() < cells) depth.resize(cells);
        // Mipmapped textures (PowerVR tex word bit 31, e.g. the Puzzle sky 0x880a6800): box-filtered levels built on first use; the level is chosen per pixel
        // from the screen-space UV step (log2 of the larger texel footprint), then sampled bilinearly like level 0.
        auto mipLevel = [&](int tex, int level) -> const std::pair<SDL_Point, std::vector<uint8_t>>* {
            auto& chain = mipCache[tex];
            if (chain.empty()) chain.push_back({cpuSize[tex], cpuPixels[tex]});
            while ((int)chain.size() <= level) {
                const auto& prev = chain.back(); const int pw = prev.first.x, ph = prev.first.y; if (pw <= 1 && ph <= 1) break;
                const int nw = std::max(1, pw / 2), nh = std::max(1, ph / 2); std::vector<uint8_t> px((size_t)nw * nh * 4);
                for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) for (int c = 0; c < 4; ++c) {
                    int sum = 0; for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx) sum += prev.second[((size_t)std::min(ph - 1, 2 * y + dy) * pw + std::min(pw - 1, 2 * x + dx)) * 4 + c];
                    px[((size_t)y * nw + x) * 4 + c] = (uint8_t)((sum + 2) / 4); }
                chain.push_back({SDL_Point{nw, nh}, std::move(px)});
            }
            return &chain[std::min(level, (int)chain.size() - 1)];
        };
        using MipChain = std::vector<std::pair<SDL_Point, std::vector<uint8_t>>>;
        auto sampleBilinear = [](const uint8_t* px, int tw, int th, float u, float v, bool wrap, float out[4]) {
            const float fx = u * tw - 0.5f, fy = v * th - 0.5f;
            int ix = (int)fx; if (fx < (float)ix) --ix;
            int iy = (int)fy; if (fy < (float)iy) --iy;
            const float ax = fx - ix, ay = fy - iy;
            int x0s = ix, x1s = ix + 1, y0s = iy, y1s = iy + 1;
            if (wrap) {
                if ((tw & (tw - 1)) == 0) { x0s &= tw - 1; x1s &= tw - 1; }
                else { x0s = ((x0s % tw) + tw) % tw; x1s = ((x1s % tw) + tw) % tw; }
                if ((th & (th - 1)) == 0) { y0s &= th - 1; y1s &= th - 1; }
                else { y0s = ((y0s % th) + th) % th; y1s = ((y1s % th) + th) % th; }
            } else {
                x0s = x0s < 0 ? 0 : (x0s >= tw ? tw - 1 : x0s);
                x1s = x1s < 0 ? 0 : (x1s >= tw ? tw - 1 : x1s);
                y0s = y0s < 0 ? 0 : (y0s >= th ? th - 1 : y0s);
                y1s = y1s < 0 ? 0 : (y1s >= th ? th - 1 : y1s);
            }
            const uint8_t* row0 = px + (size_t)y0s * tw * 4;
            const uint8_t* row1 = px + (size_t)y1s * tw * 4;
            const uint8_t* p00 = row0 + x0s * 4; const uint8_t* p10 = row0 + x1s * 4;
            const uint8_t* p01 = row1 + x0s * 4; const uint8_t* p11 = row1 + x1s * 4;
            const float omx = 1.0f - ax, omy = 1.0f - ay;
            const float w00 = omx * omy, w10 = ax * omy, w01 = omx * ay, w11 = ax * ay;
            out[0] = p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11;
            out[1] = p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11;
            out[2] = p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11;
            out[3] = p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11;
        };
        auto sampleLevel = [&](const MipChain& chain, int level, float u, float v, bool wrap, float out[4]) {
            const auto* lv = &chain[(size_t)std::min(level, (int)chain.size() - 1)];
            sampleBilinear(lv->second.data(), lv->first.x, lv->first.y, u, v, wrap, out);
        };
        auto sample = [&](int tex, float u, float v, bool wrap, float out[4]) {
            if (tex == -2) { out[0] = out[1] = out[2] = 255; out[3] = 255; return; }   // untextured strip: white, lit by the vertex intensity
            if (tex < 0 || tex >= (int)cpuPixels.size()) { out[0] = out[1] = out[2] = 0; out[3] = 255; return; }
            sampleBilinear(cpuPixels[tex].data(), cpuSize[tex].x, cpuSize[tex].y, u, v, wrap, out);
        };
        // Rasterise in horizontal bands on worker threads. Every band runs the complete triangle list in the same order over its own rows, and a
        // pixel belongs to exactly one band, so the output is bit-identical to a single pass (no shared writes: colour, additive and depth are
        // per pixel). The mip chains are built first because mipLevel() grows the cache. The cost scales with the output pixel count (user playtest
        // 2026-12-01: Puzzle ran at about 6 fps at 1920x1080 when this was one thread).
        for (const auto& t : tris) if (t.mip && t.tex >= 0 && t.tex < (int)cpuPixels.size()) mipLevel(t.tex, 64);
        auto renderBand = [&](int bandStart, int bandEnd, bool& bandAdditive) {
        const size_t from = (size_t)bandStart * W, to = (size_t)bandEnd * W;
        std::fill(color.begin() + from, color.begin() + to, 0u);
        if (needAdded) std::fill(added.begin() + from, added.begin() + to, 0u);
        if (needDepth) std::fill(depth.begin() + from, depth.begin() + to, -1.0f);
        for (int pass = 0; pass < 2; ++pass) {
            for (const auto& t : tris) {
                if (t.translucent != (pass == 1)) continue;
                const MipChain* mipChain = t.mip && t.tex >= 0 && t.tex < (int)cpuPixels.size() ? &mipCache[t.tex] : nullptr;
                float X[3], Y[3]; for (int k = 0; k < 3; ++k) { X[k] = t.p[k].x * sc - x0; Y[k] = t.p[k].y * sc - y0; }
                const float det = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
                if (std::fabs(det) < 1e-6f) continue;
                const int bx0 = std::max(0, (int)std::floor(std::min({X[0], X[1], X[2]}))), bx1 = std::min(W - 1, (int)std::ceil(std::max({X[0], X[1], X[2]})));
                const int by0 = std::max(bandStart, (int)std::floor(std::min({Y[0], Y[1], Y[2]}))), by1 = std::min(bandEnd - 1, (int)std::ceil(std::max({Y[0], Y[1], Y[2]})));
                if (bx0 > bx1 || by0 > by1) continue;
                const float invDet = 1.0f / det;
                const float db1_dx = (Y[2] - Y[0]) * invDet, db1_dy = (X[0] - X[2]) * invDet;
                const float db2_dx = (Y[0] - Y[1]) * invDet, db2_dy = (X[1] - X[0]) * invDet;
                const float db0_dx = -(db1_dx + db2_dx);
                const float iu0 = t.iw[0] * t.u[0], iu1 = t.iw[1] * t.u[1], iu2 = t.iw[2] * t.u[2];
                const float iv0 = t.iw[0] * t.v[0], iv1 = t.iw[1] * t.v[1], iv2 = t.iw[2] * t.v[2];
                const float diw_dx = (t.iw[1] - t.iw[0]) * db1_dx + (t.iw[2] - t.iw[0]) * db2_dx;
                const float diw_dy = (t.iw[1] - t.iw[0]) * db1_dy + (t.iw[2] - t.iw[0]) * db2_dy;
                const float diu_dx = (iu1 - iu0) * db1_dx + (iu2 - iu0) * db2_dx;
                const float diu_dy = (iu1 - iu0) * db1_dy + (iu2 - iu0) * db2_dy;
                const float div_dx = (iv1 - iv0) * db1_dx + (iv2 - iv0) * db2_dx;
                const float div_dy = (iv1 - iv0) * db1_dy + (iv2 - iv0) * db2_dy;
                const float mipTw = mipChain ? (float)cpuSize[t.tex].x : 0.0f;
                const float mipTh = mipChain ? (float)cpuSize[t.tex].y : 0.0f;
                const float pxBase = bx0 + 0.5f - X[0];
                const int maxDx = bx1 - bx0;
                auto clipSpan = [](float v0, float step, int& lo, int& hi) {
                    if (step > 1e-12f) {
                        const float need = (-1e-4f - v0) / step;
                        if (need > (float)(hi + 1)) { lo = hi + 1; return; }
                        if (need > 1.0f) lo = std::max(lo, (int)std::floor(need) - 1);
                    } else if (step < -1e-12f) {
                        const float need = (-1e-4f - v0) / step;
                        if (need < -1.0f) { lo = hi + 1; return; }
                        if (need < (float)hi) hi = std::min(hi, (int)std::ceil(need) + 1);
                    } else if (v0 < -1e-4f) {
                        lo = hi + 1;
                    }
                };
                for (int y = by0; y <= by1; ++y) {
                    const float pyOff = (y + 0.5f) - Y[0];
                    const float b1_0 = pxBase * db1_dx + pyOff * db1_dy;
                    const float b2_0 = pyOff * db2_dy + pxBase * db2_dx;
                    const float b0_0 = 1.0f - b1_0 - b2_0;
                    int dx0 = 0, dx1 = maxDx;
                    clipSpan(b1_0, db1_dx, dx0, dx1);
                    if (dx0 <= dx1) clipSpan(b2_0, db2_dx, dx0, dx1);
                    if (dx0 <= dx1) clipSpan(b0_0, db0_dx, dx0, dx1);
                    if (dx0 > dx1) continue;
                    const int xEnd = bx0 + dx1;
                    float* zbRow = useSceneDepth ? &sceneDepth[(size_t)(y + y0) * sceneWidth + x0] : &depth[(size_t)y * W];
                    uint32_t* colorRow = &color[(size_t)y * W];
                    uint32_t* addedRow = needAdded ? &added[(size_t)y * W] : nullptr;
                    for (int x = bx0 + dx0; x <= xEnd; ++x) {
                        const float dxf = (float)(x - bx0);
                        const float b1 = b1_0 + dxf * db1_dx, b2 = b2_0 + dxf * db2_dx, b0 = 1.0f - b1 - b2;
                        if (b0 < -1e-4f || b1 < -1e-4f || b2 < -1e-4f) continue;
                        const float iw = b0 * t.iw[0] + b1 * t.iw[1] + b2 * t.iw[2]; if (iw <= 0) continue;
                        float& zb = zbRow[x];
                        if (iw < zb - 2e-7f) continue;   // nearer (greater 1/w) wins; equal depth (within float noise): the later polygon wins
                        const float invW = 1.0f / iw;
                        const float iu = b0 * iu0 + b1 * iu1 + b2 * iu2;
                        const float iv = b0 * iv0 + b1 * iv1 + b2 * iv2;
                        const float u = iu * invW, v = iv * invW;
                        const float lum = b0 * t.light[0] + b1 * t.light[1] + b2 * t.light[2];
                        float c[4];
                        if (mipChain) {
                            const float iwX = iw + diw_dx, iwY = iw + diw_dy;
                            const float invWx = iwX > 1e-9f ? 1.0f / iwX : invW;
                            const float invWy = iwY > 1e-9f ? 1.0f / iwY : invW;
                            const float dux = ((iu + diu_dx) * invWx - u) * mipTw, dvx = ((iv + div_dx) * invWx - v) * mipTh;
                            const float duy = ((iu + diu_dy) * invWy - u) * mipTw, dvy = ((iv + div_dy) * invWy - v) * mipTh;
                            const float m2 = std::max(1.0f, std::max(dux * dux + dvx * dvx, duy * duy + dvy * dvy));
                            const int level = std::max(0, (int)(0.5f * fastLog2Min1(m2) + 0.5f));
                            sampleLevel(*mipChain, level, u, v, t.wrap, c);
                        } else sample(t.tex, u, v, t.wrap, c);
                        uint32_t& dst = colorRow[x];
                        float lr = lum, lg = lum, lb = lum;
                        if (t.rgb) { lr = b0 * t.lightRGB[0][0] + b1 * t.lightRGB[1][0] + b2 * t.lightRGB[2][0]; lg = b0 * t.lightRGB[0][1] + b1 * t.lightRGB[1][1] + b2 * t.lightRGB[2][1]; lb = b0 * t.lightRGB[0][2] + b1 * t.lightRGB[1][2] + b2 * t.lightRGB[2][2]; }
                        const float r = std::min(255.0f, c[0] * lr), g = std::min(255.0f, c[1] * lg), bl = std::min(255.0f, c[2] * lb);
                        if (t.additive) {
                            uint32_t& d = addedRow[x];
                            const auto rr = (uint32_t)std::min(255.0f, (d & 255) + r + 0.5f);
                            const auto gg = (uint32_t)std::min(255.0f, (d >> 8 & 255) + g + 0.5f);
                            const auto bb = (uint32_t)std::min(255.0f, (d >> 16 & 255) + bl + 0.5f);
                            d = rr | gg << 8 | bb << 16 | 0xff000000u; bandAdditive = true;
                        }
                        else if (!t.translucent) { dst = (uint32_t)(r + 0.5f) | (uint32_t)(g + 0.5f) << 8 | (uint32_t)(bl + 0.5f) << 16 | 0xFF000000u; zb = iw; }
                        else {
                            const float a = c[3] / 255.0f; const float dr = (float)(dst & 255), dg = (float)(dst >> 8 & 255), db = (float)(dst >> 16 & 255), da = (float)(dst >> 24) / 255.0f;
                            const float oa = a + da * (1 - a); const float orr = oa > 0 ? (r * a + dr * da * (1 - a)) / oa : 0, og = oa > 0 ? (g * a + dg * da * (1 - a)) / oa : 0, ob = oa > 0 ? (bl * a + db * da * (1 - a)) / oa : 0;
                            // A later source-alpha sprite also covers previously
                            // accumulated additive light (flame before smoke).
                            uint32_t& ad = addedRow[x];
                            ad = (uint32_t)((ad & 255) * (1 - a) + 0.5f) |
                                 (uint32_t)((ad >> 8 & 255) * (1 - a) + 0.5f) << 8 |
                                 (uint32_t)((ad >> 16 & 255) * (1 - a) + 0.5f) << 16 | (ad & 0xff000000u);
                            dst = (uint32_t)(orr + 0.5f) | (uint32_t)(og + 0.5f) << 8 | (uint32_t)(ob + 0.5f) << 16 | (uint32_t)(oa * 255.0f + 0.5f) << 24;
                            if (t.depthWrite) zb = iw; // ISP.ZWriteDis=0 can also occur in the translucent list
                        }
                    }
                }
            }
        }
        if (upscaled) {
            for (size_t ci = from; ci < to; ++ci) {
                uint32_t& c = color[ci];
                const uint32_t al = c >> 24;
                if (al > 0 && al < 255)
                    c = (((c & 255) * al + 127) / 255) | ((((c >> 8) & 255) * al + 127) / 255) << 8 | ((((c >> 16) & 255) * al + 127) / 255) << 16 | al << 24;
            }
        }
        };
        {
            // A persistent worker pool pulls thin strips of rows from a shared counter, so a strip crowded with triangles does not leave the other threads idle
            // (equal-sized bands left the sky/floor draws waiting on their busiest band). Each strip is still rendered in full triangle order.
            // Small draws (single characters) stay on this thread: waking the pool costs more than rasterising them.
            const bool parallel = (long long)W * H >= 48000;
            const int strips = parallel ? std::max(1, std::min(H / 8, 128)) : 1;
            std::array<char, 128> additive{};   // strips is capped at 128; keep per-render flags on the stack instead of allocating per character
            auto runStrip = [&](int k) { bool add = false; renderBand((int)((long long)H * k / strips), (int)((long long)H * (k + 1) / strips), add); additive[(size_t)k] = add; };
            if (!parallel) runStrip(0);
            else {
                struct Pool {
                    std::vector<SDL_sem*> go; SDL_sem* done = nullptr; std::function<void()> job;
                    struct Arg { Pool* pool; int id; };
                    static int worker(void* p) {   // a named function: SDL_CreateThread is a macro on Windows and cannot take a lambda with commas
                        Arg* me = static_cast<Arg*>(p);
                        for (;;) { SDL_SemWait(me->pool->go[(size_t)me->id - 1]); me->pool->job(); SDL_SemPost(me->pool->done); }
                        return 0;
                    }
                    void ensure(int workers) {
                        if (!done) done = SDL_CreateSemaphore(0);
                        while ((int)go.size() < workers) {
                            const int id = (int)go.size() + 1; go.push_back(SDL_CreateSemaphore(0));
                            Arg* arg = new Arg{this, id}; SDL_Thread* t = SDL_CreateThread(worker, "softRender", arg);
                            if (t) SDL_DetachThread(t);
                        }
                    }
                };
                static Pool pool; const int workers = std::max(1, std::min(31, (int)SDL_GetCPUCount() - 1)); pool.ensure(workers);
                SDL_atomic_t next; SDL_AtomicSet(&next, 0);
                pool.job = [&]() { for (;;) { const int k = SDL_AtomicAdd(&next, 1); if (k >= strips) break; runStrip(k); } };
                for (int k = 0; k < workers; ++k) SDL_SemPost(pool.go[(size_t)k]);
                pool.job();
                for (int k = 0; k < workers; ++k) SDL_SemWait(pool.done);
            }
            for (int k = 0; k < strips; ++k) hasAdditive = hasAdditive || additive[(size_t)k];
        }
        const SDL_Rect src{0, 0, W, H};
        const SDL_FRect dst{x0 / sc, y0 / sc, W / sc, H / sc};
        if (capture) capture->complete = false;
        if (capture && !hasAdditive) {
            capture->tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, W, H);
            if (!capture->tex) return;
            SDL_UpdateTexture(capture->tex, &src, color.data(), W * 4);
            capture->src = src;
            capture->dst = dst;
            capture->upscaled = upscaled;
            capture->complete = true;
            capture->draw(ren);
            return;
        }
        SDL_Texture* buffer = acquireStreamTex(ren, W, H);
        if (!buffer) return;
        // Nearest keeps the exact pixels when drawn 1:1; an upscaled (capped) scene is smoothed, with premultiplied colour so transparent edges do not darken.
        SDL_SetTextureScaleMode(buffer, upscaled ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
        if (upscaled) {
            SDL_SetTextureBlendMode(buffer, SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD, SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD));
        } else {
            SDL_SetTextureBlendMode(buffer, SDL_BLENDMODE_BLEND);
        }
        SDL_UpdateTexture(buffer, &src, color.data(), W * 4);
        SDL_RenderCopyF(ren, buffer, &src, &dst);
        if (upscaled) SDL_SetTextureBlendMode(buffer, SDL_BLENDMODE_BLEND);
        if (hasAdditive) {
            SDL_Texture* addBuf = acquireStreamTex(ren, W, H);
            if (addBuf) {
                SDL_SetTextureScaleMode(addBuf, upscaled ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
                SDL_UpdateTexture(addBuf, &src, added.data(), W * 4);
                SDL_SetTextureBlendMode(addBuf, SDL_BLENDMODE_ADD);
                SDL_RenderCopyF(ren, addBuf, &src, &dst);
            }
        }
    }

    // A board piece (wall bar, generator or hole pad) exactly as the Dreamcast board task submits it (Flycast Puzzle 01 stream, wall piece at state offset 0x253eb0; fitted with zero residual):
    // the piece origin sits on the floor grid (no separate wall plane), the mesh is turned about the vertical axis (0 for horizontal edges, -90 degrees for vertical ones) and every vertex is
    // projected with its own height, sx = camera.x + k * 218 * X / (218 - Y), so a wall's lower side face shows under the bar (the 218 / 215 "wall plane" is this perspective at height 3).
    // Lighting per vertex: 0.3 + max(0, 0.5 * ny - 0.25 * nz) of the turned normal (exact to four decimals on the real vertices), multiplied with the texture. `material` >= 0 forces one
    // material. The pack's textures are stored transposed, so the stream's (u, v) is sampled as (v, u).
    void appendDcPiece(const Model3D& piece, int material, SDL_FPoint planePos, SDL_FPoint camera,
                       float pixelsPerUnit, float yawDeg, std::vector<SoftTri>& out,
                       float cameraDistance) const {
        if (piece.tris.empty()) return;
        const float a = yawDeg * 0.017453292f, c = cosf(a), s = sinf(a);
        const float ox = (planePos.x - camera.x) / pixelsPerUnit, oz = (planePos.y - camera.y) / pixelsPerUnit;
        struct P { float x, y, z, u, v, light; };
        for (const auto& tri : piece.tris) {
            const int mi = material >= 0 ? material : tri.mat;
            const int tex = mi < (int)piece.matTex.size() ? (int)piece.matTex[mi] : -1;
            P poly[4]; int n = 0; P in[3];
            for (int i = 0; i < 3; ++i) {
                const auto& v = tri.v[i];
                float nx = v.nx * c + v.nz * s, ny = v.ny, nz = -v.nx * s + v.nz * c; camera3d.turnNormal(nx, ny, nz);
                in[i] = {v.x * c + v.z * s, v.y, -v.x * s + v.z * c, 1.0f - v.v, v.u, std::min(1.0f, 0.3f + std::max(0.0f, 0.5f * ny - 0.25f * nz))};
            }
            // Clip at the floor plane (height 0): the real floor is drawn first and hides what lies below it; the floor is not in this buffer.
            for (int i = 0; i < 3; ++i) {
                const P& a = in[i]; const P& b = in[(i + 1) % 3];
                const bool ain = a.y >= 0.0f || camera3d.on, bin = b.y >= 0.0f || camera3d.on;   // seen from the side, the board's rim goes on below the floor
                if (ain) poly[n++] = a;
                if (ain != bin) { const float t = a.y / (a.y - b.y); poly[n++] = {a.x + (b.x - a.x) * t, 0.0f, a.z + (b.z - a.z) * t, a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t, a.light + (b.light - a.light) * t}; }
            }
            for (int k = 1; k + 1 < n; ++k) {
                SoftTri o{}; o.tex = tex; o.translucent = false; const P* q[3] = {&poly[0], &poly[k], &poly[k + 1]};
                for (int i = 0; i < 3; ++i) {
                    const float depth = cameraDistance - q[i]->y, scale = pixelsPerUnit * cameraDistance / depth;
                    o.p[i] = {camera.x + (ox + q[i]->x) * scale, camera.y + (oz + q[i]->z) * scale}; o.iw[i] = 1.0f / depth; o.u[i] = q[i]->u; o.v[i] = q[i]->v; o.light[i] = q[i]->light;
                }
                out.push_back(o);
            }
        }
    }

    // A character (mouse or cat) exactly as the Dreamcast field callbacks draw it (0x8c0193e0 for mice, 0x8c011060 for cats; verified by fitting the real PowerVR vertices of 40 mice and
    // the cats in Flycast frames with zero residual, docs/dreamcast_models.md): matrix = position * translate(0, 0, translateZ) * RotateX(-45 degrees) * RotateY(yaw) * scale 1, in world
    // units (15 per cell; X right, Y up, Z down the screen) seen from 218 units above the floor with the screen centre at `camera`: sx = camera.x + k * 218 * X / (218 - Y), likewise
    // sy with Z. Lighting per vertex: 0.3 + max(0, light . R n). `blend` > 0 mixes pose frame `frame` with pose frame `frame + 1` (the cat's head morph and walk pose are interpolated by
    // the fractional part of its phase); basic mice and golden mice select their source-derived frame (the golden mouse's eight poses are sampled from its position/angle motion).
    void drawDcCharacter(SDL_Renderer* ren, const Model3D& m, SDL_FPoint planePos, SDL_FPoint camera, float pixelsPerUnit, float yawDeg, float translateZ,
                         const float (&light)[3], int frame, float blend, int uvMode, uint32_t translucentMaterials = 0, const int* texRemap = nullptr, float run10Diffuse = 1.0f, float height = 0.0f, float modelScale = 1.0f, const float* constRGB = nullptr, float tiltDeg = -45.0f, float rollDeg = 0.0f, bool translucentDepthWrite = false) const {   // constRGB: a constant per-channel vertex colour (the focus ring: face (1, 0.3, 0.3) x intensity 0.8 in the stream)
        if (m.tris.empty()) return;
        if (camera3d.on) tiltDeg = translateZ = 0.0f;   // characters lean back only for the view straight down ([0x8c18616c]: 0x8c011080, 0x8c019400, 0x8c0192fc)
        const float ya = yawDeg * 0.017453292f, cy = cosf(ya), sy = sinf(ya);
        const float ra = rollDeg * 0.017453292f, cr = cosf(ra), sr = sinf(ra);
        const float kTilt = tiltDeg * 0.017453292f; const float ct = cosf(kTilt), st = sinf(kTilt);   // characters stand at RotateX(-45); a model drawn flat on the board (the focus ring) passes 0
        const float ox = (planePos.x - camera.x) / pixelsPerUnit, oz = (planePos.y - camera.y) / pixelsPerUnit + translateZ;
        const std::vector<float>* a = (frame >= 0 && !m.frames.empty()) ? &m.frames[frame % (int)m.frames.size()] : nullptr;
        const std::vector<float>* b = (frame >= 0 && !m.frames.empty() && blend > 0.0f) ? &m.frames[(frame + 1) % (int)m.frames.size()] : nullptr;
        const bool costume = m.name.rfind("chao", 0) == 0 || m.name.rfind("pian", 0) == 0;
        const auto surface = [&](size_t ti) {
            const auto& tri = m.tris[ti]; GlRaster::Material s{}; const size_t mat = (texRemap && tri.mat < 10) ? (size_t)texRemap[tri.mat] : (size_t)tri.mat; s.tex = tri.untextured ? -2 : (mat < m.matTex.size()) ? (int)m.matTex[mat] : -1; s.translucent = (m.hasStripAlpha && costume) ? tri.alphaStrip : ((translucentMaterials >> (tri.mat & 31)) & 1u);   /* costumes: per strip (strips without use-alpha are opaque even on alpha textures: the Pian's white piece); the cat and mice keep their verified material masks (the cat's second-list blend is not the strip flag) */
            s.depthWrite = translucentDepthWrite;
            return s;
        };
        // Each shared corner once; then the GPU gets corners and indices, the software rasteriser whole triangles. Rendering is synchronous on this thread, so the scratch storage is reused.
        static thread_local std::vector<GlRaster::Corner> corners;
        corners.resize(m.shared.size());
        for (size_t ci = 0; ci < corners.size(); ++ci) {
            const size_t ti = m.shared[ci] / 3; const int k = (int)(m.shared[ci] % 3); const auto& tri = m.tris[ti]; auto& o = corners[ci];
            float vx = tri.v[k].x, vy = tri.v[k].y, vz = tri.v[k].z, nx = tri.v[k].nx, ny = tri.v[k].ny, nz = tri.v[k].nz;
            if (a) {
                const float* pa = &(*a)[ti * 18 + k * 6];
                vx = pa[0]; vy = pa[1]; vz = pa[2]; nx = pa[3]; ny = pa[4]; nz = pa[5];
                if (b) { const float* pb = &(*b)[ti * 18 + k * 6]; const float f = blend; vx += (pb[0] - vx) * f; vy += (pb[1] - vy) * f; vz += (pb[2] - vz) * f; nx += (pb[3] - nx) * f; ny += (pb[4] - ny) * f; nz += (pb[5] - nz) * f; }
            }
            vx *= modelScale; vy *= modelScale; vz *= modelScale;                              // Scale (the ghost task shrinks its model at the end of its life)
            if (rollDeg != 0.0f) { // 0x8c011120 appends RotateZ after RotateY: apply it first to model vertices and normals
                const float x = vx * cr - vy * sr; vy = vx * sr + vy * cr; vx = x;
                const float n = nx * cr - ny * sr; ny = nx * sr + ny * cr; nx = n;
            }
            const float x1 = vx * cy + vz * sy, z1 = -vx * sy + vz * cy;                 // RotateY(yaw)
            const float y2 = vy * ct - z1 * st + height, z2 = vy * st + z1 * ct;         // RotateX(-45), then the task position's height

            const float n1x = nx * cy + nz * sy, n1z = -nx * sy + nz * cy;
            float n2x = n1x, n2y = ny * ct - n1z * st, n2z = ny * st + n1z * ct; camera3d.turnNormal(n2x, n2y, n2z);
            const float depth = 218.0f - y2, scale = pixelsPerUnit * 218.0f / depth;
            o.light[0] = o.light[1] = o.light[2] = std::min(1.0f, 0.3f + std::max(0.0f, (light[0] * n2x + light[1] * n2y + light[2] * n2z) * modelScale)) * (tri.mat == 10 ? run10Diffuse : 1.0f);   // a uniform njScale also scales the normals the Dreamcast lights with (as for the rocket dome)   // material slot 10 = the mouse's cream run with chunk diffuse b2b2b2 (0xb2 / 255)   // the stream's intensities reach 1.08 (mice), but the packed vertex intensity saturates at 1.0 before the texture multiply: unsaturated looked too white against the real frame
            if (costume && ti < m.colours.size()) {   // costume material colours: channel = min(1, 0.3 + diffuse term) * material diffuse (face colour)
                const auto& mc = m.colours[ti]; const float dterm = std::max(0.0f, (light[0] * n2x + light[1] * n2y + light[2] * n2z) * modelScale);
                for (int ch = 0; ch < 3; ++ch) { const int bi = 2 - ch; o.light[ch] = (mc[7] == 0 ? 0.912f : std::min(1.0f, 0.3f + dterm)) * mc[bi] / 255.0f; }   /* mc[7] == 0: the strip's ignore-light flag (0x01): a constant intensity, 0.912 on every vertex of that Pian strip in Flycast s202390.state (origin of the value not traced) */   // the material diffuse is the PowerVR face colour (Flycast s102390.state: header face (1, 0, 0.498, 1) for the Chao's ff7f00ff chunk) and multiplies the whole vertex intensity; the ambient chunks do not reach the hardware
            }
            if (constRGB) { for (int ch = 0; ch < 3; ++ch) o.light[ch] = constRGB[ch]; }
            o.p = {camera.x + (ox + x1) * scale, camera.y + (oz + z2) * scale}; o.iw = 1.0f / depth;
            float mu = tri.v[k].u, mv = tri.v[k].v;
            if (tri.envMap) {   // Ninja strip flag 0x40 (environment map, strips without UVs: the golden mouse's body): UV from the view-space normal
                mu = 0.5f + 0.5f * n2x; mv = 0.5f - 0.5f * n2y;   // the usual Ninja mapping; the four sign variants all leave the body ~15% brighter than Flycast (open)
            }
            const SDL_FPoint uv = uvMode == 1 ? SDL_FPoint{1.0f - mv, mu} : SDL_FPoint{mu, mv};
            o.u = uv.x; o.v = uv.y;
        }
        if (!camera3d.on && gpu.usable(ren) && std::all_of(corners.begin(), corners.end(), [](const GlRaster::Corner& c) { return c.iw > 0; })) {
            gpu.drawIndexed(ren, corners, m.index, m.surfaceEnds, surface, sceneWidth > 0, cpuPixels, cpuSize);
            return;
        }
        static thread_local std::vector<SoftTri> out;
        out.clear(); out.reserve(m.tris.size());
        for (size_t ti = 0; ti < m.tris.size(); ++ti) {
            const GlRaster::Material s = surface(ti); SoftTri o{}; o.tex = s.tex; o.translucent = s.translucent; o.depthWrite = s.depthWrite;
            o.rgb = constRGB || (costume && ti < m.colours.size());
            for (int k = 0; k < 3; ++k) {
                const auto& c = corners[m.index[ti * 3 + k]];
                o.p[k] = c.p; o.iw[k] = c.iw; o.u[k] = c.u; o.v[k] = c.v; o.light[k] = c.light[0];
                if (o.rgb) for (int ch = 0; ch < 3; ++ch) o.lightRGB[k][ch] = c.light[ch];
            }
            out.push_back(o);
        }
        softRender(ren, out);
    }

    // The sky turns every tick and covers the screen, so phones draw it at a reduced scale. CCR_FAST_SKY=0/1 overrides this for benchmarks and captures.
    static bool fastSky() {
        static const char* force = getenv("CCR_FAST_SKY");
        if (force) return atoi(force) != 0;
#ifdef __ANDROID__
        return true;
#else
        return false;
#endif
    }
    // Background sky (draw 0x8c01f2a0): njTranslate(centre), njRotateXYZ(ang) (X, then Y, then Z, the order measured for node angles in
    // tools/export_dc_models.py), njScale(scale), drawn with the Puzzle view (straight down from height 218). The sphere surrounds the eye,
    // so triangles are clipped at the eye plane. Lit like a chunk model, 0.3 + 0.8 max(0, -n.L) (this sign matches Flycast's margin brightness, Normal 03 right 6.7 vs 7.0). Rotation X, then Y, then Z: projecting the export with the real view puts every vertex on the stream's (Hard 05 sky strip at 0x26a310, angles 0x850/0x10a0/0x850: 0.0 px mean). Mipmapped (tex word 0x880a6800 bit 31): softRender now samples box-filtered levels for these triangles, which gives Flycast's dim specks. 
    void drawDcSky(SDL_Renderer* ren, const Model3D& m, SDL_FPoint planePos, SDL_FPoint camera, float pixelsPerUnit, const int ang[3], float scale, bool allowHalfRes = false) const {
        const float maxSc = allowHalfRes ? 0.85f : 100.0f;   // still above the Dreamcast's own 640x480 (0.625)
        const bool canCache = SDL_GetRenderTarget(ren) == nullptr && sceneWidth == 0 && !gpu.usable(ren) && !camera3d.on;
        Hash h;
        if (canCache) {
            int ow = 0, oh = 0, lw = 0, lh = 0; SDL_GetRendererOutputSize(ren, &ow, &oh); SDL_RenderGetLogicalSize(ren, &lw, &lh);
            for (int i = 0; i < 3; ++i) h.add(ang[i] & 0xffff);
            h.add(planePos); h.add(camera); h.add(pixelsPerUnit); h.add(scale); h.add(ow); h.add(oh); h.add(lw); h.add(lh); h.add(effectiveScale(ren, maxSc));
            if (skyCache.valid && skyCache.key == h.value) { skyCache.layer.draw(ren); return; }
        }
        const float kNear = 1.0f;
        const float ox = (planePos.x - camera.x) / pixelsPerUnit, oz = (planePos.y - camera.y) / pixelsPerUnit;
        float c[3], s[3]; for (int i = 0; i < 3; ++i) { const float t = ang[i] * 6.283185307f / 65536.0f; c[i] = cosf(t); s[i] = sinf(t); }
        static const float kL[3] = {-0.0114f, -0.9893f, -0.1455f};   // the scene light 0x8c018d9c in world axes (view = (x, z, -y))
        struct V { float x, z2, depth, u, v, light; };
        std::vector<SoftTri> out; out.reserve(m.tris.size() * 2);
        for (const auto& tri : m.tris) {
            V in[3]; float world[3][3];
            for (int k = 0; k < 3; ++k) {
                float x = tri.v[k].x * scale, y = tri.v[k].y * scale, z = tri.v[k].z * scale, t;
                t = y * c[0] - z * s[0]; z = y * s[0] + z * c[0]; y = t;      // X
                t = x * c[1] + z * s[1]; z = -x * s[1] + z * c[1]; x = t;     // Y
                t = x * c[2] - y * s[2]; y = x * s[2] + y * c[2]; x = t;      // Z
                float nx = tri.v[k].nx, ny = tri.v[k].ny, nz = tri.v[k].nz;
                t = ny * c[0] - nz * s[0]; nz = ny * s[0] + nz * c[0]; ny = t; t = nx * c[1] + nz * s[1]; nz = -nx * s[1] + nz * c[1]; nx = t; t = nx * c[2] - ny * s[2]; ny = nx * s[2] + ny * c[2]; nx = t;
                camera3d.turnNormal(nx, ny, nz); world[k][0] = SceneCamera::kEyeX + ox + x; world[k][1] = y; world[k][2] = SceneCamera::kEyeZ + oz + z;
                const float lit = std::min(1.0f, 0.3f + 0.8f * scale * std::max(0.0f, -(nx * kL[0] + ny * kL[1] + nz * kL[2]))   /* Ninja lights with the njScale(5) normals: stream base intensity 0.3..3.09 (local/hd5, sky strip at 0x26a310) */);
                in[k] = {ox + x, oz + z, 218.0f - y, 1.0f - tri.v[k].v, tri.v[k].u, lit};   // sphere_tx is stored transposed: pairing the export's triangles with the stream's (Hard 05 sky strip) gives stream v = 1 - export v, and sampling (1 - v, u) on the exported texture matches Flycast (Hard 05 margins 0.263 without a sky -> 0.192)   // the Puzzle view matrix (RAM matrix stack at [0x8c2c75d4], local/tip2 2390): rows (1,0,0), (0,0,-1), (0,1,0), translation (-72, -85.5, 218): straight down from height 218, no tilt
            }
            if (camera3d.on) {   // the whole sphere, not only the part below the usual eye
                SoftTri o{}; o.tex = tri.mat < m.matTex.size() ? (int)m.matTex[tri.mat] : -1; o.mip = true;
                for (int k = 0; k < 3; ++k) { o.light[k] = in[k].light; o.u[k] = in[k].u; o.v[k] = in[k].v; }
                appendWorldTri(o, world, out); continue;
            }
            V poly[4]; int n = 0;   // clip against depth >= kNear (Sutherland-Hodgman on one plane)
            for (int k = 0; k < 3; ++k) {
                const V& a = in[k]; const V& b = in[(k + 1) % 3]; const bool ain = a.depth >= kNear, bin = b.depth >= kNear;
                if (ain) poly[n++] = a;
                if (ain != bin) { const float t = (kNear - a.depth) / (b.depth - a.depth); poly[n++] = {a.x + (b.x - a.x) * t, a.z2 + (b.z2 - a.z2) * t, kNear, a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t, a.light + (b.light - a.light) * t}; }
            }
            for (int k = 1; k + 1 < n; ++k) {
                SoftTri o{}; o.tex = (tri.mat < m.matTex.size()) ? (int)m.matTex[tri.mat] : -1;
                const V* q[3] = {&poly[0], &poly[k], &poly[k + 1]};
                for (int e = 0; e < 3; ++e) { const float sc = pixelsPerUnit * 218.0f / q[e]->depth; o.p[e] = {camera.x + q[e]->x * sc, camera.y + q[e]->z2 * sc}; o.iw[e] = 1.0f / q[e]->depth; o.light[e] = q[e]->light; o.mip = true; o.u[e] = q[e]->u; o.v[e] = q[e]->v; }
                out.push_back(o);
            }
        }
        if (canCache) {
            softRender(ren, out, &skyCache.layer, maxSc);
            skyCache.key = h.value;
            skyCache.valid = skyCache.layer.complete;
        } else {
            submit(ren, out, nullptr, maxSc);
        }
    }

    // 0x8c056d00 marker quad: an unlit white-vertex plane of half size h centred on `centre`, drawn as a screen-aligned square of `size` pixels (the field camera looks straight down at it).
    void drawMarkerQuad(SDL_Renderer* ren, const Model3D& m, SDL_FPoint centre, float size, float halfUnits) const {
        std::vector<SoftTri> out; out.reserve(m.tris.size());
        for (const auto& tri : m.tris) {
            SoftTri o{}; o.tex = tri.mat < m.matTex.size() ? (int)m.matTex[tri.mat] : -1; o.translucent = true;
            for (int k = 0; k < 3; ++k) {
                o.light[k] = 1.0f; o.iw[k] = camera3d.on ? size / (2.0f * halfUnits * camera3d.ppu * SceneCamera::kEyeY) : 1.0f;   // the size on screen tells the height
                o.p[k] = {centre.x + tri.v[k].x / halfUnits * size * 0.5f, centre.y - tri.v[k].y / halfUnits * size * 0.5f};
                o.u[k] = tri.v[k].v; o.v[k] = tri.v[k].u;   // transposed: the asymmetric "50" reads correctly only this way (flyhost golden-mouse capture, 2026-11-24); the "?" is symmetric
            }
            out.push_back(o);
        }
        softRender(ren, out);
    }

    // FUN_8c01d9a0: Translate(position), RotateX(angle), Scale(uniform), native chunk drum.
    void drawDcRoulette(SDL_Renderer* ren, const Model3D& m, SDL_FPoint planePos, SDL_FPoint camera,
                        float pixelsPerUnit, float height, float angle, float size) const {
        const float c = cosf(angle), s = sinf(angle);
        const float ox = (planePos.x - camera.x) / pixelsPerUnit;
        const float oz = (planePos.y - camera.y) / pixelsPerUnit;
        std::vector<SoftTri> out;
        for (const auto& tri : m.tris) {
            SoftTri o{}; o.tex = tri.mat < m.matTex.size() ? static_cast<int>(m.matTex[tri.mat]) : -1;
            for (int k = 0; k < 3; ++k) {
                const auto& v = tri.v[k];
                const float y = height + (v.y * c - v.z * s) * size;
                const float z = (v.y * s + v.z * c) * size;
                const float depth = 218.0f - y;
                const float scale = pixelsPerUnit * 218.0f / depth;
                const float ny = (v.ny * c - v.nz * s) * size;
                const float nz = (v.ny * s + v.nz * c) * size;
                o.p[k] = {camera.x + (ox + v.x * size) * scale, camera.y + (oz + z) * scale};
                o.iw[k] = 1.0f / depth; o.u[k] = 1.0f - v.v; o.v[k] = v.u;
                // The chunk path transforms normals with the scaled model matrix.
                // Keep that length: normalization would darken the bright front faces.
                o.light[k] = std::min(1.0f, 0.3f + std::max(0.0f, 0.5f * ny - 0.25f * nz));
            }
            out.push_back(o);
        }
        softRender(ren, out);
    }

    // Draws the model centred at (cx, cy) on screen. Scale is in pixels per model unit and angles are in degrees.
    void draw(SDL_Renderer* ren, const Model3D& m, float cx, float cy, float scale, float yawDeg, float pitchDeg, float brightness = 1.0f, int frame = -1, int forceMat = -1, uint64_t skipMats = 0) const {
        const std::vector<float>* pose = (frame >= 0 && !m.frames.empty()) ? &m.frames[frame % (int)m.frames.size()] : nullptr;
        const float ya = yawDeg * 0.017453292f, pa = pitchDeg * 0.017453292f, cyw = cosf(ya), syw = sinf(ya), cp = cosf(pa), sp = sinf(pa);
        struct T { float z; int tex; SDL_Vertex v[3]; };
        std::vector<T> out; out.reserve(m.tris.size());
        const ModelLight& L = modelLight();
        static const int uvOverride = getenv("CCR_UV_MODE") ? atoi(getenv("CCR_UV_MODE")) : -1;
        // The Dreamcast textures are stored with U and V transposed (as the lids need): the mouse faces match Flycast with (1 - v, u); other models keep the exported mapping until a real frame checks them.
        const int uvMode = uvOverride >= 0 ? uvOverride : (m.name.rfind("mouse", 0) == 0 ? 1 : 0);
        for (size_t ti = 0; ti < m.tris.size(); ti++) {
            const auto& t = m.tris[ti];
            if (skipMats >> (t.mat & 63) & 1) continue;
            T o; float zsum = 0;
            for (int k = 0; k < 3; k++) {
                const float* pp = pose ? &(*pose)[ti * 18 + k * 6] : nullptr;
                const float vx = pp ? pp[0] : t.v[k].x, vy = pp ? pp[1] : t.v[k].y, vz = pp ? pp[2] : t.v[k].z;
                const float wx = pp ? pp[3] : t.v[k].nx, wy = pp ? pp[4] : t.v[k].ny, wz = pp ? pp[5] : t.v[k].nz;
                float x = vx * cyw + vz * syw, z = -vx * syw + vz * cyw, y = vy;
                float y2 = y * cp - z * sp, z2 = y * sp + z * cp;
                float nx = wx * cyw + wz * syw, nz0 = -wx * syw + wz * cyw, ny0 = wy;   // the normal turns like the position (view space)
                float ny = ny0 * cp - nz0 * sp, nz = ny0 * sp + nz0 * cp;
                const float ndl = std::max(0.0f, nx * L.lx + ny * L.ly + nz * L.lz);
                const float lum = std::min(1.0f, L.amb + L.diff * ndl);
                const uint8_t c = (uint8_t)(255.0f * lum * brightness);
                o.v[k].position = SDL_FPoint{cx + x * scale, cy - y2 * scale};
                o.v[k].color = SDL_Color{c, c, c, 255}; o.v[k].tex_coord = uvMode == 1 ? SDL_FPoint{1.0f - t.v[k].v, t.v[k].u} : uvMode == 2 ? SDL_FPoint{t.v[k].v, t.v[k].u} : uvMode == 3 ? SDL_FPoint{t.v[k].v, 1.0f - t.v[k].u} : SDL_FPoint{t.v[k].u, t.v[k].v};   // comparison switch CCR_UV_MODE
                zsum += z2;
            }
            const int mi = forceMat >= 0 ? forceMat : t.mat; o.z = zsum / 3; o.tex = mi < (int)m.matTex.size() ? (int)m.matTex[mi] : 0; out.push_back(o);
        }
        std::stable_sort(out.begin(), out.end(), [](const T& a, const T& b) { return a.z < b.z; });   // Far to near, with positive view-space z toward the camera.
        std::vector<SDL_Vertex> batch;
        for (size_t i = 0; i < out.size();) {
            size_t j = i; batch.clear();
            while (j < out.size() && out[j].tex == out[i].tex) { batch.insert(batch.end(), out[j].v, out[j].v + 3); j++; }
            if (out[i].tex >= 0 && out[i].tex < (int)textures.size()) SDL_RenderGeometry(ren, textures[out[i].tex], batch.data(), (int)batch.size(), nullptr, 0);
            i = j;
        }
    }
};
