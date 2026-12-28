// GPU version of ModelPack::softRender for SDL's "opengles2" and "opengl" renderers. It draws the same triangles with the same per-pixel rules (depth test on 1/w where the
// later polygon wins ties, perspective-correct bilinear texturing, screen-linear vertex light that saturates at white, nearest box-filtered mip level) straight into the
// window or a render target (the stage select previews), between SDL's own draws. The software rasteriser stays the reference: headless captures and parity checks use it.
#pragma once
#define SDL_USE_BUILTIN_OPENGL_DEFINITIONS
#include <SDL.h>
#include <SDL_opengles2.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

// Where a slow frame's drawing time went: every step of a millisecond or more between two laps (only while the performance log is on).
struct DrawLaps {
    bool on = false; Uint64 mark = 0; std::string steps;
    void begin() { if (on) { mark = SDL_GetPerformanceCounter(); steps.clear(); } }
    void lap(const char* name) { if (!on) return; const Uint64 t = SDL_GetPerformanceCounter(); const double ms = 1000.0 * (double)(t - mark) / (double)SDL_GetPerformanceFrequency(); if (ms >= 1) { char b[64]; snprintf(b, sizeof b, " %s %.1f,", name, ms); steps += b; } mark = t; }
    void lap(const char* name, SDL_Renderer* ren) { if (on) { SDL_RenderFlush(ren); lap(name); } }
};
inline DrawLaps gDrawLaps;

class GlRaster {
public:
    // Phones use the GPU unless told otherwise; elsewhere it is opt-in. CCR_GPU_RASTER=0/1, or `adb shell setprop debug.ccr.raster 0` on a phone.
    static bool wanted() {
        static const bool want = [] {
            if (const char* e = getenv("CCR_GPU_RASTER")) return atoi(e) != 0;
#ifdef __ANDROID__
            char v[PROP_VALUE_MAX] = {}; return !(__system_property_get("debug.ccr.raster", v) > 0 && v[0] == '0');
#else
            return false;
#endif
        }();
        return want;
    }
    bool usable(SDL_Renderer* ren) {
        if (!wanted()) return false;
        SDL_RendererInfo info{};
        if (state == 0 && (!ren || SDL_GetRendererInfo(ren, &info) != 0)) return false;   // no renderer yet: ask again later
        if (state == 0) { if (SDL_GetRenderTarget(ren)) return false; state = init(ren) ? 1 : -1; }
        return state == 1 && selectTarget(ren);
    }
    void beginFrame() {
        discard(); batching = 0; cursor = 0; sceneOpen = false; target = nullptr;
        if (state != 1) return;
        if (!gl.IsProgram(program)) { textures.clear(); patches.clear(); targetDepth = 0; targetWorks = true; state = 0; return; }   // a lost context takes every object with it
        clearDepth();   // on 2D screens too: phones free an unused depth buffer, and allocating it again stopped the next 3D screen's first frame for 20 ms
    }
    bool wide = false;   // the scene is seen by a free camera, from near to far
    void endScene() { sceneOpen = false; }
    // Part of a texture has new pixels (`data`, `width` wide): only that part is sent, just before the texture is drawn with again.
    void updateTexture(int index, const SDL_Rect& r, const uint8_t* data, int width) {
        for (const auto& t : textures) if (t.first >> 2 == index) {
            patches.erase(std::remove_if(patches.begin(), patches.end(), [&](const Patch& p) { return p.id == t.second && SDL_RectEquals(&p.r, &r); }), patches.end());
            Patch p{t.second, r, {}}; p.data.reserve((size_t)r.w * r.h * 4); for (int y = r.y; y < r.y + r.h; ++y) { const uint8_t* row = data + ((size_t)y * width + r.x) * 4; p.data.insert(p.data.end(), row, row + (size_t)r.w * 4); } patches.push_back(std::move(p));
        }
    }
    void dropTexture(int index) { for (auto it = textures.begin(); it != textures.end();) if (it->first >> 2 == index) { patches.erase(std::remove_if(patches.begin(), patches.end(), [&](const Patch& p) { return p.id == it->second; }), patches.end()); stale.push_back(it->second); it = textures.erase(it); } else ++it; }
    void clear() {
        discard();
        for (auto& t : textures) stale.push_back(t.second);
        textures.clear(); patches.clear();
        if (state == 1) { deleteStale(); gl.DeleteProgram(program); gl.DeleteBuffers(2, buffers); if (targetDepth) gl.DeleteRenderbuffers(1, &targetDepth); }
        stale.clear(); state = 0; target = nullptr; targetDepth = 0; targetWorks = true;
    }

    // Between beginBatch and endBatch the draws are collected and sent together: one upload and one state save for the whole field instead of one per mouse.
    // Anything SDL draws in between needs a flush() first, or it would end up underneath.
    void beginBatch() { ++batching; }
    void endBatch(SDL_Renderer* ren) { if (batching > 0 && --batching == 0) flush(ren); }

    struct Material { int tex; bool wrap, mip, translucent, additive, depthWrite; };
    struct Corner { SDL_FPoint p; float iw, u, v, light[3]; };

    template <class Tri> void draw(SDL_Renderer* ren, const std::vector<Tri>& tris, bool inScene, const std::vector<std::vector<uint8_t>>& pixels, const std::vector<SDL_Point>& sizes) {
        bool additive = false; float low = 1e30f, high = 0;
        for (const Tri& t : tris) { additive = additive || t.additive; for (float iw : t.iw) if (iw > 0) { low = std::min(low, iw); high = std::max(high, iw); } }
        if (additive) flush(ren);   // additive triangles may come before opaque ones: such a draw keeps its exact order
        if (!open(ren, pixels, sizes) || !makeRoom(ren, 0, depthNeeded(inScene))) return;
        openDraw(inScene, low, high, additive);
        for (int pass = 0; pass < 2; ++pass) for (const Tri& t : tris) {
            if (t.translucent != (pass == 1) || !(t.iw[0] > 0 && t.iw[1] > 0 && t.iw[2] > 0)) continue;
            if (!makeRoom(ren, 3)) return;
            const uint16_t first = (uint16_t)vertices.size();
            for (int k = 0; k < 3; ++k) {
                const Corner c{t.p[k], t.iw[k], t.u[k], t.v[k], {t.rgb ? t.lightRGB[k][0] : t.light[k], t.rgb ? t.lightRGB[k][1] : t.light[k], t.rgb ? t.lightRGB[k][2] : t.light[k]}};
                push(c);
            }
            auto& list = bucket({t.tex, t.wrap, t.mip, t.translucent, t.additive, t.depthWrite}).indices;
            for (int k = 0; k < 3; ++k) list.push_back((uint16_t)(first + k));
        }
        if (!batching || additive) flush(ren);
    }
    // A model whose triangles share corners: index[3 * t + k] is the corner, material(t) its surface. All corners must be in front of the camera.
    template <class MaterialOf> void drawIndexed(SDL_Renderer* ren, const std::vector<Corner>& corners, const std::vector<uint32_t>& index,
                                                 const std::vector<uint32_t>& surfaceEnds, MaterialOf&& material, bool inScene,
                                                 const std::vector<std::vector<uint8_t>>& pixels, const std::vector<SDL_Point>& sizes) {
        if (!open(ren, pixels, sizes) || !makeRoom(ren, corners.size(), depthNeeded(inScene))) return;
        float low = 1e30f, high = 0;
        if (!inScene) for (const Corner& c : corners) { low = std::min(low, c.iw); high = std::max(high, c.iw); }
        openDraw(inScene, low, high, false);
        const size_t first = vertices.size();
        for (const Corner& c : corners) push(c);
        bool translucent = false;
        for (int pass = 0; pass < (translucent ? 2 : 1); ++pass) {
            size_t start = 0;
            for (size_t end : surfaceEnds) {
                const Material m = material(start);
                translucent = translucent || m.translucent;
                if (m.translucent == (pass == 1)) {
                    auto& list = bucket(m).indices;
                    const size_t offset = list.size(), count = 3 * (end - start);
                    list.resize(offset + count);
                    for (size_t k = 0; k < count; ++k)
                        list[offset + k] = (uint16_t)(first + index[3 * start + k]);
                }
                start = end;
            }
        }
        if (!batching) flush(ren);
    }

    void flush(SDL_Renderer* ren) {
        if (!opened) return;
        opened = false;
        if (vertices.empty()) return;
        gDrawLaps.lap("collecting"); SDL_RenderFlush(ren); gDrawLaps.lap("2D before 3D");
        GLint oldProgram, oldBuffers[2], oldTexture, blend[6];
        gl.GetIntegerv(GL_CURRENT_PROGRAM, &oldProgram); gl.GetIntegerv(GL_ARRAY_BUFFER_BINDING, &oldBuffers[0]); gl.GetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &oldBuffers[1]); gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture);
        static const GLenum kBlend[6] = {GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA, GL_BLEND_DST_ALPHA, GL_BLEND_EQUATION_RGB, GL_BLEND_EQUATION_ALPHA};
        for (int i = 0; i < 6; ++i) gl.GetIntegerv(kBlend[i], &blend[i]);
        const GLboolean blendOn = gl.IsEnabled(GL_BLEND);
        deleteStale();
        indices.clear();
        for (auto* group : {&solid, &ordered}) for (size_t i = 0; i < group->used; ++i) { Bucket& b = group->list[i]; b.first = indices.size(); indices.insert(indices.end(), b.indices.begin(), b.indices.end()); }
        gl.UseProgram(program); gl.BindBuffer(GL_ARRAY_BUFFER, buffers[0]); gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[1]);
        gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STREAM_DRAW);
        gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(indices.size() * sizeof(uint16_t)), indices.data(), GL_STREAM_DRAW);
        const GLint parts[3] = {4, 2, 3}; const size_t offsets[3] = {0, offsetof(Vertex, u), offsetof(Vertex, r)};
        for (int i = 0; i < 3; ++i) { gl.EnableVertexAttribArray(kAttrib + i); gl.VertexAttribPointer(kAttrib + i, parts[i], GL_FLOAT, GL_FALSE, sizeof(Vertex), (const void*)offsets[i]); }
        gl.Enable(GL_DEPTH_TEST); gl.DepthFunc(GL_LEQUAL); gl.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        for (auto* group : {&solid, &ordered}) for (size_t i = 0; i < group->used; ++i) {
            const Bucket& b = group->list[i];
            gDrawLaps.lap("3D setup"); gl.BindTexture(GL_TEXTURE_2D, texture(b.key)); gDrawLaps.lap("3D texture"); gl.DepthMask(b.key.depthWrite ? GL_TRUE : GL_FALSE); gl.Uniform1f(opaque, b.key.mode == Opaque ? 1.0f : 0.0f);
            if (b.key.mode == Opaque) gl.Disable(GL_BLEND);
            else { gl.Enable(GL_BLEND); if (b.key.mode == Add) gl.BlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE); else gl.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); }
            gl.DrawElements(GL_TRIANGLES, (GLsizei)b.indices.size(), GL_UNSIGNED_SHORT, (const void*)(b.first * sizeof(uint16_t)));
            gDrawLaps.lap(b.key.mode == Add ? "3D additive" : b.key.mode == Blend ? (b.key.depthWrite ? "3D blend, depth" : "3D blend") : "3D opaque");
        }
        for (int i = 0; i < 3; ++i) gl.DisableVertexAttribArray(kAttrib + i);
        gl.Disable(GL_DEPTH_TEST); gl.DepthMask(GL_TRUE);
        // SDL remembers the state it set and skips repeats, so everything goes back exactly.
        gl.UseProgram((GLuint)oldProgram); gl.BindBuffer(GL_ARRAY_BUFFER, (GLuint)oldBuffers[0]); gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint)oldBuffers[1]); gl.BindTexture(GL_TEXTURE_2D, (GLuint)oldTexture);
        gl.BlendFuncSeparate((GLenum)blend[0], (GLenum)blend[1], (GLenum)blend[2], (GLenum)blend[3]); gl.BlendEquationSeparate((GLenum)blend[4], (GLenum)blend[5]);
        if (blendOn) gl.Enable(GL_BLEND); else gl.Disable(GL_BLEND);
        discard();
    }

private:
    enum Mode { Opaque, Blend, Add };
    struct Vertex { float x, y, z, w, u, v, r, g, b; };
    struct Key { int tex; bool wrap, mip; Mode mode; bool depthWrite; bool operator==(const Key& o) const { return tex == o.tex && wrap == o.wrap && mip == o.mip && mode == o.mode && depthWrite == o.depthWrite; } };
    struct Bucket { Key key; size_t first; std::vector<uint16_t> indices; };
    struct Group {   // keeps its index storage between frames
        std::vector<Bucket> list; size_t used = 0;
        Bucket& add(const Key& k) { if (used == list.size()) list.emplace_back(); Bucket& b = list[used++]; b.key = k; b.indices.clear(); return b; }
    };
    static constexpr float kSceneSlice = 0.25f, kDrawSlice = 1.0f / 1024.0f;
    static constexpr float kSceneLow = 1.0f / 400.0f, kSceneHigh = 1.0f / 40.0f, kWideLow = 1.0f / 4000.0f, kWideHigh = 1.0f / 8.0f;   // the field camera is 218 units above the floor
    static constexpr GLuint kAttrib = 3;   // SDL's GLES2 renderer owns attributes 0..2
    struct Api {
#define CCR_GL_FUNCTIONS(X) \
    X(void, GetIntegerv, GLenum, GLint*) X(const GLubyte*, GetString, GLenum) X(GLboolean, IsEnabled, GLenum) X(void, Enable, GLenum) X(void, Disable, GLenum) X(void, Clear, GLbitfield) \
    X(void, DepthFunc, GLenum) X(void, DepthMask, GLboolean) X(void, BlendFuncSeparate, GLenum, GLenum, GLenum, GLenum) X(void, BlendEquationSeparate, GLenum, GLenum) \
    X(GLuint, CreateShader, GLenum) X(void, ShaderSource, GLuint, GLsizei, const GLchar* const*, const GLint*) X(void, CompileShader, GLuint) X(void, GetShaderInfoLog, GLuint, GLsizei, GLsizei*, GLchar*) \
    X(void, DeleteShader, GLuint) X(GLuint, CreateProgram, void) X(void, AttachShader, GLuint, GLuint) X(void, BindAttribLocation, GLuint, GLuint, const GLchar*) X(void, LinkProgram, GLuint) \
    X(void, GetProgramiv, GLuint, GLenum, GLint*) X(void, DeleteProgram, GLuint) X(GLboolean, IsProgram, GLuint) X(void, UseProgram, GLuint) X(GLint, GetUniformLocation, GLuint, const GLchar*) \
    X(void, Uniform1f, GLint, GLfloat) X(void, GenBuffers, GLsizei, GLuint*) X(void, DeleteBuffers, GLsizei, const GLuint*) X(void, BindBuffer, GLenum, GLuint) \
    X(void, BufferData, GLenum, GLsizeiptr, const void*, GLenum) X(void, EnableVertexAttribArray, GLuint) X(void, DisableVertexAttribArray, GLuint) \
    X(void, VertexAttribPointer, GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) X(void, GenTextures, GLsizei, GLuint*) X(void, DeleteTextures, GLsizei, const GLuint*) \
    X(void, BindTexture, GLenum, GLuint) X(void, TexImage2D, GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*) X(void, TexParameteri, GLenum, GLenum, GLint) X(void, TexSubImage2D, GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*) \
    X(void, GenerateMipmap, GLenum) X(void, PixelStorei, GLenum, GLint) X(void, DrawElements, GLenum, GLsizei, GLenum, const void*) \
    X(void, GenRenderbuffers, GLsizei, GLuint*) X(void, DeleteRenderbuffers, GLsizei, const GLuint*) X(void, BindRenderbuffer, GLenum, GLuint) \
    X(void, RenderbufferStorage, GLenum, GLenum, GLsizei, GLsizei) X(void, FramebufferRenderbuffer, GLenum, GLenum, GLenum, GLuint) X(GLenum, CheckFramebufferStatus, GLenum)
#define X(ret, name, ...) ret (GL_APIENTRY* name)(__VA_ARGS__) = nullptr;
        CCR_GL_FUNCTIONS(X)
#undef X
        bool load() {
            bool ok = true;
#define X(ret, name, ...) name = reinterpret_cast<decltype(name)>(SDL_GL_GetProcAddress("gl" #name)); ok = ok && name;
            CCR_GL_FUNCTIONS(X)
#undef X
            return ok;
        }
#undef CCR_GL_FUNCTIONS
    } gl;
    int state = 0;   // 0 not tried, 1 ready, -1 unavailable (the software rasteriser is used)
    bool desktop = false, sceneOpen = false; int sceneDraws = 0; float cursor = 0, sceneFar = 1; GLuint program = 0, buffers[2] = {}; GLint opaque = -1;
    struct Patch { GLuint id; SDL_Rect r; std::vector<uint8_t> data; }; std::vector<Patch> patches;
    std::map<int, GLuint> textures; std::vector<GLuint> stale; std::vector<Vertex> vertices; std::vector<uint16_t> indices;
    // Opaque triangles of a batch, one bucket per surface (every draw has its own depth slice, so their order does not matter), then the blended ones in drawing order.
    Group solid, ordered; int batching = 0; bool opened = false, strict = false; size_t solidFrom = 0;
    float kx = 1, ky = 1, top = 1, low = 0, range = 1, farZ = 1, slice = 0;
    const std::vector<std::vector<uint8_t>>* pixels = nullptr; const std::vector<SDL_Point>* sizes = nullptr;
    SDL_Texture* target = nullptr; GLuint targetDepth = 0; SDL_Point targetSize{0, 0}; bool targetWorks = true; float windowCursor = 0;   // the render target being drawn into (null: the window), and its own depth buffer

    // SDL's render targets have colour only. The first draw into one after a switch attaches a depth buffer and clears it; the window's place in its own depth range is kept meanwhile.
    bool selectTarget(SDL_Renderer* ren) {
        SDL_Texture* now = SDL_GetRenderTarget(ren);
        if (now == target) return true;
        if (now && !targetWorks) return false;
        if (!target) windowCursor = cursor;
        target = nullptr; cursor = windowCursor; sceneOpen = false;
        if (!now) return true;
        int w = 0, h = 0; if (SDL_QueryTexture(now, nullptr, nullptr, &w, &h) != 0) return false;
        SDL_RenderFlush(ren);
        GLint old = 0; gl.GetIntegerv(GL_RENDERBUFFER_BINDING, &old);
        if (!targetDepth) { gl.GenRenderbuffers(1, &targetDepth); targetSize = {0, 0}; }
        gl.BindRenderbuffer(GL_RENDERBUFFER, targetDepth);
        if (targetSize.x != w || targetSize.y != h) { gl.RenderbufferStorage(GL_RENDERBUFFER, 0x81A6 /* GL_DEPTH_COMPONENT24 */, w, h); targetSize = {w, h}; }
        gl.BindRenderbuffer(GL_RENDERBUFFER, (GLuint)old);
        gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, targetDepth);
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
            targetWorks = false; SDL_Log("GPU 3D: no depth buffer for render targets, using the CPU there"); return false;
        }
        target = now; clearDepth(); return true;
    }
    void discard() { vertices.clear(); solid.used = ordered.used = solidFrom = 0; opened = false; }
    bool open(SDL_Renderer* ren, const std::vector<std::vector<uint8_t>>& texels, const std::vector<SDL_Point>& texelSizes) {
        if (opened) return true;
        // An off-screen point makes SDL apply its current viewport and clip rectangle; after the flush GL holds exactly the state an SDL draw would have here.
        SDL_RenderDrawPointF(ren, -16.0f, -16.0f); SDL_RenderFlush(ren);
        GLint view[4]; gl.GetIntegerv(GL_VIEWPORT, view);
        if (view[2] <= 0 || view[3] <= 0) return false;
        float sx = 1, sy = 1; SDL_RenderGetScale(ren, &sx, &sy);
        kx = 2.0f * sx / view[2]; ky = (target ? -2.0f : 2.0f) * sy / view[3]; top = target ? -1.0f : 1.0f; pixels = &texels; sizes = &texelSizes;
        return opened = true;   // SDL draws a render target upside down (its first row is GL's bottom row), hence the signs of ky and top
    }
    // Depth: one clear per frame. Every separate draw gets its own slice of the depth range, nearer than all earlier ones, so it covers them without another clear;
    // draws inside a depth scene share one slice and are ordered by 1/w. The tiny step per draw keeps "the later polygon wins" for coplanar surfaces.
    void openDraw(bool inScene, float iwLow, float iwHigh, bool exactOrder) {
        solidFrom = 0; strict = inScene || exactOrder;   // objects of a depth scene can interleave in depth, so a blended surface may not move past a later opaque one
        if (inScene) {
            if (!sceneOpen) { sceneFar = allocate(kSceneSlice); sceneOpen = true; sceneDraws = 0; }
            low = wide ? kWideLow : kSceneLow; range = (wide ? kWideHigh : kSceneHigh) - low; farZ = sceneFar - 1.2e-7f * (float)std::min(sceneDraws++, 4000); slice = kSceneSlice - 6e-4f;
        } else { low = iwLow; range = std::max(iwHigh - iwLow, 1e-9f); farZ = allocate(kDrawSlice); slice = kDrawSlice * 0.98f; }
    }
    void push(const Corner& c) {
        const float w = 1.0f / c.iw, z = farZ - slice * std::min(1.0f, std::max(0.0f, (c.iw - low) / range));
        // Light is linear on screen, not perspective-correct: carried as light * w and multiplied by the pixel's 1/w (gl_FragCoord.w) in the shader.
        vertices.push_back({(c.p.x * kx - 1.0f) * w, (top - c.p.y * ky) * w, (2.0f * z - 1.0f) * w, w, c.u, c.v, c.light[0] * w, c.light[1] * w, c.light[2] * w});
    }
    float depthNeeded(bool inScene) const { return !inScene ? kDrawSlice : sceneOpen ? 0.0f : kSceneSlice; }
    // Sends what is waiting when the 16-bit indices run out, or before the depth range is used up and cleared (the waiting triangles were placed in it).
    bool makeRoom(SDL_Renderer* ren, size_t count, float depth = 0.0f) {
        if (vertices.size() + count <= 65535 && cursor - depth >= 0.0f) return true;
        flush(ren); return open(ren, *pixels, *sizes);
    }
    // The bucket for a triangle. Within one draw the surfaces keep their order (a later one wins where they are coplanar): only buckets from the draw's last one onwards qualify.
    Bucket& bucket(const Material& m) {
        const int tex = m.tex == -2 ? -2 : m.tex >= 0 && m.tex < (int)pixels->size() ? m.tex : -1;
        const Key k{tex, m.wrap, m.mip && tex >= 0, m.additive ? Add : m.translucent ? Blend : Opaque, m.additive ? false : !m.translucent || m.depthWrite};
        if (strict || k.mode != Opaque) return ordered.used && ordered.list[ordered.used - 1].key == k ? ordered.list[ordered.used - 1] : ordered.add(k);
        for (size_t i = solidFrom; i < solid.used; ++i) if (solid.list[i].key == k) { solidFrom = i; return solid.list[i]; }
        solidFrom = solid.used; return solid.add(k);
    }

    bool init(SDL_Renderer* ren) {
        SDL_RendererInfo info{}; SDL_GetRendererInfo(ren, &info);
        desktop = info.name && !strcmp(info.name, "opengl");
        if (!desktop && !(info.name && !strcmp(info.name, "opengles2"))) { SDL_Log("GPU 3D: renderer %s not supported, using the CPU", info.name ? info.name : "?"); return false; }
        SDL_RenderFlush(ren);
        GLint depthBits = 0; if (!SDL_GL_GetCurrentContext() || !gl.load()) { SDL_Log("GPU 3D: no usable GL context, using the CPU"); return false; }
        gl.GetIntegerv(GL_DEPTH_BITS, &depthBits);
        if (depthBits < 24) { SDL_Log("GPU 3D: %d depth bits, using the CPU", depthBits); return false; }
        const char* head = desktop ? "#version 120\n" : "precision highp float;\n";
        const char* vs[2] = {head, "attribute vec4 aPos; attribute vec2 aUv; attribute vec3 aLight; varying vec2 vUv; varying vec3 vLight;\n"
                                   "void main() { gl_Position = aPos; vUv = aUv; vLight = aLight; }"};
        const char* fs[2] = {head, "uniform sampler2D uTex; uniform float uOpaque; varying vec2 vUv; varying vec3 vLight;\n"
                                   "void main() { vec4 c = texture2D(uTex, vUv); gl_FragColor = vec4(min(c.rgb * vLight * gl_FragCoord.w, 1.0), max(c.a, uOpaque)); }"};
        const GLuint v = gl.CreateShader(GL_VERTEX_SHADER), f = gl.CreateShader(GL_FRAGMENT_SHADER);
        gl.ShaderSource(v, 2, vs, nullptr); gl.CompileShader(v); gl.ShaderSource(f, 2, fs, nullptr); gl.CompileShader(f);
        program = gl.CreateProgram(); gl.AttachShader(program, v); gl.AttachShader(program, f);
        gl.BindAttribLocation(program, kAttrib, "aPos"); gl.BindAttribLocation(program, kAttrib + 1, "aUv"); gl.BindAttribLocation(program, kAttrib + 2, "aLight");
        gl.LinkProgram(program); GLint linked = 0; gl.GetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) { char log[512] = {}; gl.GetShaderInfoLog(f, sizeof log, nullptr, log); SDL_Log("GPU 3D: shader failed, using the CPU: %s", log); }
        gl.DeleteShader(v); gl.DeleteShader(f);
        if (!linked) { gl.DeleteProgram(program); return false; }
        opaque = gl.GetUniformLocation(program, "uOpaque"); gl.GenBuffers(2, buffers);   // the sampler uniform keeps its default, unit 0
        SDL_Log("GPU 3D: on (%s, %s, %d depth bits)", info.name, (const char*)gl.GetString(GL_RENDERER), depthBits);
        return true;
    }
    void deleteStale() { if (!stale.empty()) { gl.DeleteTextures((GLsizei)stale.size(), stale.data()); stale.clear(); } }
    void clearDepth() {
        const GLboolean scissor = gl.IsEnabled(GL_SCISSOR_TEST); if (scissor) gl.Disable(GL_SCISSOR_TEST);
        gl.DepthMask(GL_TRUE); gl.Clear(GL_DEPTH_BUFFER_BIT); if (scissor) gl.Enable(GL_SCISSOR_TEST);
        cursor = 1.0f;
    }
    float allocate(float size) {   // returns the far end of the next slice
        if (cursor - size < 0.0f) clearDepth();
        const float farZ = cursor; cursor -= size; return farZ;
    }
    GLuint texture(const Key& b) {
        GLuint& id = textures[b.tex * 4 + (b.wrap ? 2 : 0) + (b.mip ? 1 : 0)];
        if (id) {
            bool any = false; for (const Patch& p : patches) if (p.id == id) { if (!any) { gl.BindTexture(GL_TEXTURE_2D, id); gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4); if (desktop) gl.PixelStorei(0x0CF2, 0); } any = true; gl.TexSubImage2D(GL_TEXTURE_2D, 0, p.r.x, p.r.y, p.r.w, p.r.h, GL_RGBA, GL_UNSIGNED_BYTE, p.data.data()); }
            if (any) { if (b.mip) gl.GenerateMipmap(GL_TEXTURE_2D); patches.erase(std::remove_if(patches.begin(), patches.end(), [&](const Patch& p) { return p.id == id; }), patches.end()); }
            return id;
        }
        static const uint8_t white[4] = {255, 255, 255, 255}, black[4] = {0, 0, 0, 255};   // untextured strip, missing texture
        const uint8_t* data = b.tex >= 0 ? (*pixels)[(size_t)b.tex].data() : b.tex == -2 ? white : black; const SDL_Point size = b.tex >= 0 ? (*sizes)[(size_t)b.tex] : SDL_Point{1, 1};
        gl.GenTextures(1, &id); gl.BindTexture(GL_TEXTURE_2D, id);
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4); if (desktop) gl.PixelStorei(0x0CF2 /* GL_UNPACK_ROW_LENGTH */, 0);
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, size.x, size.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, b.wrap ? GL_REPEAT : GL_CLAMP_TO_EDGE); gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, b.wrap ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, b.mip ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
        if (b.mip) gl.GenerateMipmap(GL_TEXTURE_2D);
        return id;
    }
};
