/* GPU TA renderer for the recomp (docs/recomp.md goal 2 step 3). Draws the raw TA parameter stream a frame captured (opaque, punch-through and
   translucent lists) with OpenGL 3.3 into a 640x480 target, following the rules of the CPU reference tools/recomp/ta_render.py exactly (that file is
   the correctness reference; its per-element comparison is the test): triangle strips expanded to independent triangles, 1/w depth with the
   header's depth function, translucent polygons sorted by their smallest 1/w, perspective-correct UVs from 1/w, per-polygon shading and blend,
   textures decoded from the VRAM image (twiddled, stride, VQ, 565/1555/4444, 4/8-bit palettes) and filtered in the fragment shader with the
   reference's wrap/flip/clamp rules. Written from the public PowerVR2 documentation and the reference, not from emulator source.
   Context: SDL2 window (hidden unless rc_gpu_init(1)); the host owns presentation. Build: tools/recomp/rcbackend.py gpu. */
#include <SDL.h>
#include <SDL_opengl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define GPU_EXPORT __declspec(dllexport)
#else
#define GPU_EXPORT __attribute__((visibility("default")))
#endif
#define W 640
#define H 480

/* ---- GL entry points beyond 1.1 ---- */
#define GLFUNCS \
    X(GLuint, glCreateShader, (GLenum)) X(void, glShaderSource, (GLuint, GLsizei, const char* const*, const GLint*)) X(void, glCompileShader, (GLuint)) \
    X(void, glGetShaderiv, (GLuint, GLenum, GLint*)) X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei*, char*)) X(GLuint, glCreateProgram, (void)) \
    X(void, glAttachShader, (GLuint, GLuint)) X(void, glLinkProgram, (GLuint)) X(void, glGetProgramiv, (GLuint, GLenum, GLint*)) \
    X(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei*, char*)) X(void, glUseProgram, (GLuint)) X(GLint, glGetUniformLocation, (GLuint, const char*)) \
    X(void, glUniform1i, (GLint, GLint)) X(void, glUniform1f, (GLint, GLfloat)) X(void, glUniform2i, (GLint, GLint, GLint)) \
    X(void, glGenBuffers, (GLsizei, GLuint*)) X(void, glBindBuffer, (GLenum, GLuint)) X(void, glBufferData, (GLenum, ptrdiff_t, const void*, GLenum)) \
    X(void, glGenVertexArrays, (GLsizei, GLuint*)) X(void, glBindVertexArray, (GLuint)) X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
    X(void, glEnableVertexAttribArray, (GLuint)) X(void, glGenFramebuffers, (GLsizei, GLuint*)) X(void, glBindFramebuffer, (GLenum, GLuint)) \
    X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) X(GLenum, glCheckFramebufferStatus, (GLenum)) \
    X(void, glBlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) X(void, glActiveTexture, (GLenum))
#define X(r, n, a) typedef r (APIENTRY* PFN_##n) a; static PFN_##n p_##n;
GLFUNCS
#undef X
#define X(r, n, a) static const int dummy_##n = 0;
#undef X

/* SDL_opengl.h prototypes the same names; the loaded pointers shadow them from here on */
#define glCreateShader p_glCreateShader
#define glShaderSource p_glShaderSource
#define glCompileShader p_glCompileShader
#define glGetShaderiv p_glGetShaderiv
#define glGetShaderInfoLog p_glGetShaderInfoLog
#define glCreateProgram p_glCreateProgram
#define glAttachShader p_glAttachShader
#define glLinkProgram p_glLinkProgram
#define glGetProgramiv p_glGetProgramiv
#define glGetProgramInfoLog p_glGetProgramInfoLog
#define glUseProgram p_glUseProgram
#define glGetUniformLocation p_glGetUniformLocation
#define glUniform1i p_glUniform1i
#define glUniform1f p_glUniform1f
#define glUniform2i p_glUniform2i
#define glGenBuffers p_glGenBuffers
#define glBindBuffer p_glBindBuffer
#define glBufferData p_glBufferData
#define glGenVertexArrays p_glGenVertexArrays
#define glBindVertexArray p_glBindVertexArray
#define glVertexAttribPointer p_glVertexAttribPointer
#define glEnableVertexAttribArray p_glEnableVertexAttribArray
#define glGenFramebuffers p_glGenFramebuffers
#define glBindFramebuffer p_glBindFramebuffer
#define glFramebufferTexture2D p_glFramebufferTexture2D
#define glCheckFramebufferStatus p_glCheckFramebufferStatus
#define glBlendFuncSeparate p_glBlendFuncSeparate
#define glActiveTexture p_glActiveTexture

static SDL_Window* win; static SDL_GLContext ctx;
static GLuint prog, vao, vbo, fbo, fbo_color, fbo_depth;
static GLint u_tex, u_hastex, u_shade, u_filt, u_flip, u_clamp, u_ign, u_usealpha, u_lt, u_texsize, u_dscale;

static const char* VS =
    "#version 330 core\n"
    "layout(location=0) in vec3 aPos; layout(location=1) in vec2 aUV; layout(location=2) in vec4 aCol;\n"
    "noperspective out vec2 vUVw; noperspective out float vZ; noperspective out vec4 vCol;\n"
    "void main() { gl_Position = vec4(aPos.x / 320.0 - 1.0, 1.0 - aPos.y / 240.0, 0.0, 1.0); vUVw = aUV * aPos.z; vZ = aPos.z; vCol = aCol; }\n";
static const char* FS =
    "#version 330 core\n"
    "noperspective in vec2 vUVw; noperspective in float vZ; noperspective in vec4 vCol; out vec4 oCol;\n"
    "uniform sampler2D tex; uniform int hasTex, shade, filt, ign, useAlpha, lt; uniform ivec2 flipUV, clampUV, texSize; uniform float dscale;\n"
    "float wrapc(float c, float n, int flip, int clampit) {\n"
    "  if (clampit != 0) return clamp(c, 0.0, n - 1e-4);\n"
    "  if (flip != 0) { float m = mod(c, 2.0 * n); return m >= n ? 2.0 * n - m - 1e-4 : m; }\n"
    "  return mod(c, n); }\n"
    "vec4 texel(int x, int y) { int tw = texSize.x, th = texSize.y;\n"
    "  x = clampUV.x != 0 ? clamp(x, 0, tw - 1) : ((x % tw) + tw) % tw; y = clampUV.y != 0 ? clamp(y, 0, th - 1) : ((y % th) + th) % th;\n"
    "  return texelFetch(tex, ivec2(x, y), 0); }\n"
    "vec4 sampleTex(vec2 uv) { float tw = float(texSize.x), th = float(texSize.y);\n"
    "  float uu = wrapc(uv.x * tw, tw, flipUV.x, clampUV.x), vv = wrapc(uv.y * th, th, flipUV.y, clampUV.y);\n"
    "  if (filt == 0) return texelFetch(tex, ivec2(clamp(int(uu), 0, texSize.x - 1), clamp(int(vv), 0, texSize.y - 1)), 0);\n"
    "  uu -= 0.5; vv -= 0.5; int x0 = int(floor(uu)), y0 = int(floor(vv)); float fx = uu - float(x0), fy = vv - float(y0);\n"
    "  return texel(x0, y0) * (1.0 - fx) * (1.0 - fy) + texel(x0 + 1, y0) * fx * (1.0 - fy) + texel(x0, y0 + 1) * (1.0 - fx) * fy + texel(x0 + 1, y0 + 1) * fx * fy; }\n"
    "void main() {\n"
    "  float zz = vZ == 0.0 ? 1.0 : vZ; vec2 uv = vUVw / zz; vec4 base = vCol; vec3 rgb; float a;\n"
    "  if (hasTex != 0) { vec4 tx = sampleTex(uv);\n"
    "    if (shade == 0) { rgb = tx.rgb; a = tx.a; } else if (shade == 1) { rgb = tx.rgb * base.rgb; a = base.a; }\n"
    "    else if (shade == 2) { rgb = tx.rgb * tx.a + base.rgb * (1.0 - tx.a); a = base.a; } else { rgb = tx.rgb * base.rgb; a = tx.a * base.a; }\n"
    "    if (ign != 0) a = shade != 0 ? base.a : 1.0;\n"
    "  } else { rgb = base.rgb; a = base.a; }\n"
    "  if (useAlpha == 0) a = 1.0;\n"
    "  if (lt == 4 && a < 0.5) discard;\n"
    "  oCol = vec4(rgb, a); gl_FragDepth = clamp(vZ * dscale, 0.0, 1.0); }\n";

static int load_gl(void) {
#define X(r, n, a) p_##n = (PFN_##n)SDL_GL_GetProcAddress(#n); if (!p_##n) { fprintf(stderr, "rc_gpu: missing %s\n", #n); return 0; }
    GLFUNCS
#undef X
    return 1;
}
static GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type); glShaderSource(s, 1, &src, 0); glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[2048]; glGetShaderInfoLog(s, sizeof log, 0, log); fprintf(stderr, "rc_gpu shader: %s\n", log); return 0; }
    return s;
}

GPU_EXPORT int rc_gpu_init(int visible) {
    if (win) return 1;
    if (SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) != 0) { fprintf(stderr, "rc_gpu: SDL video: %s\n", SDL_GetError()); return 0; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    win = SDL_CreateWindow("ChuChu Rocket (recomp)", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, W, H, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | (visible ? 0 : SDL_WINDOW_HIDDEN));
    if (!win) { fprintf(stderr, "rc_gpu: window: %s\n", SDL_GetError()); return 0; }
    ctx = SDL_GL_CreateContext(win);
    if (!ctx) { fprintf(stderr, "rc_gpu: GL context: %s\n", SDL_GetError()); return 0; }
    if (!load_gl()) return 0;
    GLuint vs = compile(GL_VERTEX_SHADER, VS), fs = compile(GL_FRAGMENT_SHADER, FS); if (!vs || !fs) return 0;
    prog = glCreateProgram(); glAttachShader(prog, vs); glAttachShader(prog, fs); glLinkProgram(prog);
    GLint ok = 0; glGetProgramiv(prog, GL_LINK_STATUS, &ok); if (!ok) { char log[2048]; glGetProgramInfoLog(prog, sizeof log, 0, log); fprintf(stderr, "rc_gpu link: %s\n", log); return 0; }
    u_tex = glGetUniformLocation(prog, "tex"); u_hastex = glGetUniformLocation(prog, "hasTex"); u_shade = glGetUniformLocation(prog, "shade"); u_filt = glGetUniformLocation(prog, "filt");
    u_flip = glGetUniformLocation(prog, "flipUV"); u_clamp = glGetUniformLocation(prog, "clampUV"); u_ign = glGetUniformLocation(prog, "ign"); u_usealpha = glGetUniformLocation(prog, "useAlpha");
    u_lt = glGetUniformLocation(prog, "lt"); u_texsize = glGetUniformLocation(prog, "texSize"); u_dscale = glGetUniformLocation(prog, "dscale");
    glGenVertexArrays(1, &vao); glBindVertexArray(vao); glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * 4, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 9 * 4, (void*)(3 * 4));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 9 * 4, (void*)(5 * 4));
    glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(1, &fbo_color); glBindTexture(GL_TEXTURE_2D, fbo_color); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_color, 0);
    glGenTextures(1, &fbo_depth); glBindTexture(GL_TEXTURE_2D, fbo_depth); glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, W, H, 0, GL_DEPTH_COMPONENT, GL_FLOAT, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, fbo_depth, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { fprintf(stderr, "rc_gpu: framebuffer incomplete\n"); return 0; }
    return 1;
}
GPU_EXPORT void rc_gpu_shutdown(void) { if (ctx) SDL_GL_DeleteContext(ctx); if (win) SDL_DestroyWindow(win); ctx = 0; win = 0; }

/* ---- texture decode (mirrors ta_render.Textures.get) ---- */
static uint32_t twiddle_index(int x, int y, int w, int h) {
    int m = w < h ? w : h, nb = 0; while ((1 << (nb + 1)) <= m) ++nb;
    uint32_t idx = 0; for (int b = 0; b < nb; ++b) { idx |= (uint32_t)((y >> b) & 1) << (2 * b); idx |= (uint32_t)((x >> b) & 1) << (2 * b + 1); }
    int hi = w > h ? x / m : y / m; return idx + (uint32_t)hi * m * m;
}
static uint32_t px16(uint16_t r, int fmt) {   /* -> packed RGBA bytes (little-endian: R lowest) */
    uint32_t R, G, B, A;
    if (fmt == 0) { A = (r >> 15) & 1 ? 255 : 0; R = ((r >> 10) & 31) * 255 / 31; G = ((r >> 5) & 31) * 255 / 31; B = (r & 31) * 255 / 31; }
    else if (fmt == 1) { A = 255; R = ((r >> 11) & 31) * 255 / 31; G = ((r >> 5) & 63) * 255 / 63; B = (r & 31) * 255 / 31; }
    else { A = ((r >> 12) & 15) * 17; R = ((r >> 8) & 15) * 17; G = ((r >> 4) & 15) * 17; B = (r & 15) * 17; }
    return R | (G << 8) | (B << 16) | (A << 24);
}
static const uint8_t* g_vram; static const uint32_t* g_pal; static int g_pal_mode;
static uint32_t pal_color(uint32_t idx) {
    uint32_t v = g_pal[idx & 1023];
    if (g_pal_mode == 3) return ((v >> 16) & 255) | (((v >> 8) & 255) << 8) | ((v & 255) << 16) | (((v >> 24) & 255) << 24);
    return px16((uint16_t)(v & 0xffff), g_pal_mode);
}
static uint16_t vram16(uint32_t o) { uint16_t v; memcpy(&v, g_vram + (o & 0x7fffff), 2); return v; }
static uint32_t* decode_texture(uint32_t tcw, uint32_t tsp, int* pw, int* ph) {
    int ws = 8 << ((tsp >> 3) & 7), hs = 8 << (tsp & 7);
    int vq = (tcw >> 30) & 1, fmt = (tcw >> 27) & 7, stride = (tcw >> 26) & 1; uint32_t base = (tcw & 0x1fffff) << 3;
    if (((tcw >> 31) & 1) && !vq && ws == hs) {       /* mip-mapped twiddled texture: the smaller levels come first (ta_render.MIP_TEXELS) */
        static const struct { int size; uint32_t texels; } mt[8] = { { 8, 0x18 }, { 16, 0x58 }, { 32, 0x158 }, { 64, 0x558 }, { 128, 0x1558 }, { 256, 0x5558 }, { 512, 0x15558 }, { 1024, 0x55558 } };
        for (int k = 0; k < 8; ++k) if (mt[k].size == ws) base += fmt == 5 ? mt[k].texels / 2 : fmt == 6 ? mt[k].texels : mt[k].texels * 2;
    }
    uint32_t* out = (uint32_t*)malloc((size_t)ws * hs * 4); *pw = ws; *ph = hs;
    if (vq) {
        int bw = ws / 2, bh = hs / 2;
        for (int by = 0; by < bh; ++by) for (int bx = 0; bx < bw; ++bx) {
            uint8_t code = g_vram[(base + 2048 + twiddle_index(bx, by, bw, bh)) & 0x7fffff];
            uint16_t t0 = vram16(base + code * 8), t1 = vram16(base + code * 8 + 2), t2 = vram16(base + code * 8 + 4), t3 = vram16(base + code * 8 + 6);
            out[(2 * by) * ws + 2 * bx] = px16(t0, fmt); out[(2 * by + 1) * ws + 2 * bx] = px16(t1, fmt);
            out[(2 * by) * ws + 2 * bx + 1] = px16(t2, fmt); out[(2 * by + 1) * ws + 2 * bx + 1] = px16(t3, fmt);
        }
        return out;
    }
    for (int y = 0; y < hs; ++y) for (int x = 0; x < ws; ++x) {
        uint32_t ti = stride ? (uint32_t)(y * ws + x) : twiddle_index(x, y, ws, hs);
        if (fmt == 5) { uint8_t byte = g_vram[(base + ti / 2) & 0x7fffff]; uint32_t px = (byte >> ((ti & 1) * 4)) & 15; out[y * ws + x] = pal_color(px + (((tcw >> 21) & 63) << 4)); }
        else if (fmt == 6) { uint32_t px = g_vram[(base + ti) & 0x7fffff]; out[y * ws + x] = pal_color(px + (((tcw >> 25) & 3) << 8)); }
        else if (fmt <= 2) out[y * ws + x] = px16(vram16(base + ti * 2), fmt);
        else out[y * ws + x] = 0xffff00ffu;                                 /* YUV and bump maps: not drawn by the reference either; visible magenta */
    }
    return out;
}

/* ---- TA parse (mirrors ta_render.parse) ---- */
typedef struct { float x, y, z, u, v; float c[4]; } Vtx;                    /* c = RGBA base colour after face-colour multiply */
typedef struct { int list, type, tex, uv16; uint32_t ctrl, isp, tsp, tcw; Vtx* v; int nv; float minz; int order; } Poly;   /* v: independent triangles, 3 per triangle */
static float f32(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t rd(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void packed_uv(uint32_t pk, float* u, float* v) { *u = f32(pk & 0xffff0000u); *v = f32(pk << 16); }

typedef struct { Vtx* a; int n, cap; } VVec;
static void vpush(VVec* s, const Vtx* v) { if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 64; s->a = (Vtx*)realloc(s->a, (size_t)s->cap * sizeof(Vtx)); } s->a[s->n++] = *v; }

static Poly* polys; static int npoly, cappoly;
static Poly* new_poly(void) { if (npoly == cappoly) { cappoly = cappoly ? cappoly * 2 : 256; polys = (Poly*)realloc(polys, (size_t)cappoly * sizeof(Poly)); } Poly* p = &polys[npoly]; memset(p, 0, sizeof *p); p->order = npoly++; return p; }

static void flush_strip(Poly* p, VVec* strip, int gouraud) {
    for (int i = 0; i + 2 < strip->n; ++i) {
        Vtx t[3] = { strip->a[i], strip->a[i + 1], strip->a[i + 2] };
        if (!gouraud) { for (int k = 0; k < 2; ++k) memcpy(t[k].c, t[2].c, sizeof t[k].c); }
        p->v = (Vtx*)realloc(p->v, (size_t)(p->nv + 3) * sizeof(Vtx)); memcpy(p->v + p->nv, t, sizeof t); p->nv += 3;
    }
    strip->n = 0;
}
static void parse(const uint8_t* s, size_t n) {
    size_t o = 0; Poly* cur = NULL; float face[4] = { 1, 1, 1, 1 }, sbase[4] = { 1, 1, 1, 1 }; VVec strip = { 0 }; int cur_col = 0, cur_tex = 0, cur_uv16 = 0, cur_type = 0, cur_gour = 0;
    npoly = 0;
    while (o + 32 <= n) {
        uint32_t w0 = rd(s + o); uint32_t t = w0 >> 29;
        if (t == 0 || t == 1 || t == 2 || t == 3 || t == 6) { o += 32; continue; }
        if (t == 4 || t == 5) {
            if (cur) flush_strip(cur, &strip, cur_gour);
            uint32_t ctrl = rd(s + o), isp = rd(s + o + 4), tsp = rd(s + o + 8), tcw = rd(s + o + 12);
            int col = (ctrl >> 4) & 3, offset = (ctrl >> 2) & 1, tex = (ctrl >> 3) & 1, uv16 = ctrl & 1, vol = (ctrl >> 6) & 1; size_t size = 32;
            if (t == 4 && ((col >= 2 && offset) || vol)) size = 64;
            if (t == 4 && col == 2) { face[0] = f32(rd(s + o + 16)); face[1] = f32(rd(s + o + 20)); face[2] = f32(rd(s + o + 24)); face[3] = f32(rd(s + o + 28)); }
            cur = new_poly(); cur->list = (ctrl >> 24) & 7; cur->type = (int)t; cur->tex = tex; cur->uv16 = uv16; cur->ctrl = ctrl; cur->isp = isp; cur->tsp = tsp; cur->tcw = tcw;
            cur_col = col; cur_tex = tex; cur_uv16 = uv16; cur_type = (int)t; cur_gour = (isp >> 23) & 1;
            if (t == 5) { uint32_t bc = rd(s + o + 16); sbase[0] = (float)((bc >> 16) & 255) / 255; sbase[1] = (float)((bc >> 8) & 255) / 255; sbase[2] = (float)(bc & 255) / 255; sbase[3] = (float)((bc >> 24) & 255) / 255; }
            o += size; strip.n = 0; continue;
        }
        if (t == 7 && cur) {
            if (cur_type == 5) {                           /* sprite: A, B, C, D corners in one 64-byte vertex, 16-bit packed UVs for A, B, C */
                if (o + 64 <= n) {
                    float g[16]; uint32_t wd[16]; for (int k = 0; k < 16; ++k) { wd[k] = rd(s + o + 4 * k); g[k] = f32(wd[k]); }
                    float au, av, bu, bv, cu, cv; packed_uv(wd[13], &au, &av); packed_uv(wd[14], &bu, &bv); packed_uv(wd[15], &cu, &cv);
                    float* base = sbase;
                    float az = g[3], bz = g[6], cz = g[9];
                    Vtx q[4] = { { g[1], g[2], az, au, av, { 0 } }, { g[4], g[5], bz, bu, bv, { 0 } }, { g[10], g[11], az + cz - bz, au + cu - bu, av + cv - bv, { 0 } }, { g[7], g[8], cz, cu, cv, { 0 } } };
                    for (int k = 0; k < 4; ++k) { memcpy(q[k].c, base, 16); vpush(&strip, &q[k]); }
                    flush_strip(cur, &strip, 1);
                }
                o += 64; continue;
            }
            size_t size = (cur_col == 1 && cur_tex) ? 64 : 32;
            Vtx v; memset(&v, 0, sizeof v); v.x = f32(rd(s + o + 4)); v.y = f32(rd(s + o + 8)); v.z = f32(rd(s + o + 12));
            size_t ci;
            if (cur_tex) {
                if (cur_uv16) { packed_uv(rd(s + o + 16), &v.u, &v.v); ci = o + 24; } else { v.u = f32(rd(s + o + 16)); v.v = f32(rd(s + o + 20)); ci = o + 24; }
            } else ci = o + 24;
            if (cur_col == 0) { uint32_t pc = rd(s + ci); v.c[0] = (float)((pc >> 16) & 255) / 255; v.c[1] = (float)((pc >> 8) & 255) / 255; v.c[2] = (float)(pc & 255) / 255; v.c[3] = (float)((pc >> 24) & 255) / 255; }
            else if (cur_col == 1) { size_t b = cur_tex ? o + 32 : o + 24; float a = f32(rd(s + b)), r = f32(rd(s + b + 4)), g = f32(rd(s + b + 8)), bl = f32(rd(s + b + 12)); v.c[0] = r; v.c[1] = g; v.c[2] = bl; v.c[3] = a; }
            else { float in = f32(rd(s + ci)); if (in < 0) in = 0; if (in > 1) in = 1; v.c[0] = face[1] * in; v.c[1] = face[2] * in; v.c[2] = face[3] * in; v.c[3] = face[0] * in; }
            vpush(&strip, &v);
            if (w0 & (1u << 28)) flush_strip(cur, &strip, cur_gour);
            o += size; continue;
        }
        o += 32;
    }
    if (cur) flush_strip(cur, &strip, cur_gour);
    free(strip.a);
}

static GLenum depth_func[8] = { GL_NEVER, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER, GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS };
static GLenum src_factor(int i) { static const GLenum f[8] = { GL_ZERO, GL_ONE, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA }; return f[i & 7]; }
static GLenum dst_factor(int i) { static const GLenum f[8] = { GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA }; return f[i & 7]; }

static void draw_poly(const Poly* p, int lt, float dscale) {
    uint32_t tsp = p->tsp, isp = p->isp;
    int dmode = (int)(isp >> 29), zwrite = !((isp >> 26) & 1), src_i = (int)(tsp >> 29), dst_i = (int)((tsp >> 26) & 7);
    int use_alpha = (tsp >> 20) & 1, ign = (tsp >> 19) & 1, shade = (tsp >> 6) & 3, filt = (tsp >> 13) & 3, flip_u = (tsp >> 17) & 1, flip_v = (tsp >> 18) & 1, clamp_u = (tsp >> 16) & 1, clamp_v = (tsp >> 15) & 1;
    GLuint tex = 0;
    if (p->tex) {
        int tw, th; uint32_t* img = decode_texture(p->tcw, p->tsp, &tw, &th);
        glGenTextures(1, &tex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        free(img); glUniform2i(u_texsize, tw, th);
    }
    glUniform1i(u_tex, 0); glUniform1i(u_hastex, p->tex); glUniform1i(u_shade, shade); glUniform1i(u_filt, filt); glUniform1i(u_ign, ign); glUniform1i(u_usealpha, use_alpha); glUniform1i(u_lt, lt);
    glUniform2i(u_flip, flip_u, flip_v); glUniform2i(u_clamp, clamp_u, clamp_v); glUniform1f(u_dscale, dscale);
    if (lt == 2) { glDepthFunc(GL_GEQUAL); glDepthMask(GL_FALSE); glEnable(GL_BLEND); glBlendFuncSeparate(src_factor(src_i), dst_factor(dst_i), GL_ZERO, GL_ONE); }
    else { glDepthFunc(depth_func[dmode]); glDepthMask(zwrite ? GL_TRUE : GL_FALSE); glDisable(GL_BLEND); }
    glBufferData(GL_ARRAY_BUFFER, (ptrdiff_t)p->nv * 9 * 4, 0, GL_STREAM_DRAW);
    float* buf = (float*)malloc((size_t)p->nv * 9 * 4);
    for (int i = 0; i < p->nv; ++i) { const Vtx* v = &p->v[i]; float* d = buf + 9 * i; d[0] = v->x; d[1] = v->y; d[2] = v->z; d[3] = v->u; d[4] = v->v; memcpy(d + 5, v->c, 16); }
    glBufferData(GL_ARRAY_BUFFER, (ptrdiff_t)p->nv * 9 * 4, buf, GL_STREAM_DRAW); free(buf);
    glDrawArrays(GL_TRIANGLES, 0, p->nv);
    if (tex) glDeleteTextures(1, &tex);
}

/* Render one frame: stream = raw TA bytes; vram = 8 MiB; pal = 1024 words (PVR palette RAM); pal_mode = PAL_RAM_CTRL & 3. rgb_out: 640*480*3 bytes (top row first) or NULL. */
GPU_EXPORT int rc_gpu_render(const uint8_t* ta, size_t n, const uint8_t* vram, const uint32_t* pal, int pal_mode, uint8_t* rgb_out) {
    if (!win) return 0;
    g_vram = vram; g_pal = pal; g_pal_mode = pal_mode;
    parse(ta, n);
    float maxz = 1e-6f; for (int i = 0; i < npoly; ++i) { float mz = 1e30f; for (int k = 0; k < polys[i].nv; ++k) { float z = polys[i].v[k].z; if (z > maxz && z < 1e20f) maxz = z; if (z < mz) mz = z; } polys[i].minz = polys[i].nv ? mz : 0; }
    float dscale = 1.0f / maxz;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, W, H); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1); glClearDepth(0.0); glDepthMask(GL_TRUE); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST); glUseProgram(prog); glBindVertexArray(vao); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    static const int lists[3] = { 0, 4, 2 };
    for (int li = 0; li < 3; ++li) {
        int lt = lists[li]; int cnt = 0; Poly** sel = (Poly**)malloc((size_t)(npoly + 1) * sizeof(Poly*));
        for (int i = 0; i < npoly; ++i) if (polys[i].list == lt && (polys[i].type == 4 || polys[i].type == 5) && polys[i].nv) sel[cnt++] = &polys[i];
        if (lt == 2) { /* stable sort by smallest 1/w */ for (int a = 1; a < cnt; ++a) { Poly* k = sel[a]; int b = a - 1; while (b >= 0 && (sel[b]->minz > k->minz)) { sel[b + 1] = sel[b]; --b; } sel[b + 1] = k; } }
        for (int i = 0; i < cnt; ++i) draw_poly(sel[i], lt, dscale);
        free(sel);
    }
    for (int i = 0; i < npoly; ++i) free(polys[i].v);
    if (rgb_out) {
        uint8_t* tmp = (uint8_t*)malloc((size_t)W * H * 4); glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const uint8_t* s = tmp + ((size_t)(H - 1 - y) * W + x) * 4; uint8_t* d = rgb_out + ((size_t)y * W + x) * 3; d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; }
        free(tmp);
    }
    return 1;
}

/* ---- host: presentation and input (goal 2 step 4) ---------------------------------------------------------------------------------------------
   rc_gpu_present blits the last rendered frame to the window (4:3 letterbox) and swaps. rc_gpu_poll pumps SDL events and returns the pad state in the
   recomp's rc_set_pad layout (buttons active low as shots.py: C 1, B 2, A 4, Start 8, Up 0x10, Down 0x20, Left 0x40, Right 0x80, Y 0x200, X 0x400),
   trigger and stick bytes; the return value is 1 when the user asked to quit. Keyboard (like the earlier port): arrows = D-pad (the cursor steps cell by
   cell), W / A / S / D = Y / X / A / B = the arrow put up / left / down / right in Puzzle (the face buttons place arrows: A down, B right, X left), Z = A,
   X = B, Enter or P = Start, Q = L trigger (Cancel), E or Space = R trigger (Puzzle: Start / Dash), Esc = quit. Mouse = pad emulation: moving it steers
   the cursor with the left stick (the game moves its cursor by stick * 256 * 0.00009 world units per frame, 15 per cell, dead zone 0.09, 0x8c014220,
   so the stick byte is the remaining distance / 0.02304 and lands on the pointer), left click = A, right click = B, middle click = Start; the board is
   the floor quad of the 640x480 frame (136.93, 22.60, 38.14 per cell, the 12 x 9 floor of Puzzle and Battle). Any D-pad key or stick hands the cursor back.
   First game controller (SDL_GameController): face buttons, D-pad, Start, sticks, triggers. */
static float mouse_x = -1, mouse_y = -1, cur_wx = -1, cur_wy = -1; static int mouse_active;     /* pointer in 640x480 frame pixels; the game's cursor in world units (set by the host from RAM) */
static int use_controller = 1;                                                    /* 0: never open a game controller (headless tests) */
static SDL_GameController* pad_dev; static uint32_t key_held, key_tap, trig_held, trig_tap;   /* *_tap: pressed since the last poll, so a tap shorter than a frame is not lost */
static uint32_t key_bit(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_UP: return 0x10; case SDL_SCANCODE_DOWN: return 0x20; case SDL_SCANCODE_LEFT: return 0x40; case SDL_SCANCODE_RIGHT: return 0x80;
    case SDL_SCANCODE_Z: case SDL_SCANCODE_S: return 0x4; case SDL_SCANCODE_X: case SDL_SCANCODE_D: return 0x2; case SDL_SCANCODE_A: return 0x400; case SDL_SCANCODE_W: return 0x200;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_P: return 0x8; default: return 0; }
}
GPU_EXPORT void rc_gpu_push_key(int scancode, int down) {      /* tests: the same path a real key press takes */
    SDL_Event e; memset(&e, 0, sizeof e); e.type = down ? SDL_KEYDOWN : SDL_KEYUP; e.key.keysym.scancode = (SDL_Scancode)scancode; e.key.state = down ? SDL_PRESSED : SDL_RELEASED; SDL_PushEvent(&e);
}
GPU_EXPORT int rc_gpu_poll(uint32_t* out /* buttons_active_low, ltrig, rtrig, jx, jy */) {
    int quit = 0; SDL_Event e;
    if (!pad_dev && use_controller) { if (SDL_WasInit(SDL_INIT_GAMECONTROLLER) == 0) SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS); for (int i = 0; i < SDL_NumJoysticks(); ++i) if (SDL_IsGameController(i)) { pad_dev = SDL_GameControllerOpen(i); break; } }
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) quit = 1;
        else if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) {
            if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_ESCAPE) quit = 1;
            SDL_Scancode sc = e.key.keysym.scancode; uint32_t b = key_bit(sc), tb = sc == SDL_SCANCODE_Q ? 1 : (sc == SDL_SCANCODE_E || sc == SDL_SCANCODE_SPACE) ? 2 : 0;
            if (e.type == SDL_KEYDOWN) { key_held |= b; key_tap |= b; trig_held |= tb; trig_tap |= tb; if (b & 0xf0) mouse_active = 0; } else { key_held &= ~b; trig_held &= ~tb; }
        }
        else if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
            int wx = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x, wy = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y, ww = W, wh = H;
            if (win) SDL_GetWindowSize(win, &ww, &wh);
            int vw = ww, vh = ww * 3 / 4; if (vh > wh) { vh = wh; vw = wh * 4 / 3; } int vx = (ww - vw) / 2, vy = (wh - vh) / 2;      /* the present() letterbox, in window coordinates */
            if (vw > 0 && vh > 0) { mouse_x = (wx - vx) * (float)W / vw; mouse_y = (wy - vy) * (float)H / vh; mouse_active = 1; }
            if (e.type != SDL_MOUSEMOTION) {
                uint32_t mb = e.button.button == SDL_BUTTON_LEFT ? 0x4 : e.button.button == SDL_BUTTON_RIGHT ? 0x2 : e.button.button == SDL_BUTTON_MIDDLE ? 0x8 : 0;
                if (e.type == SDL_MOUSEBUTTONDOWN) { key_held |= mb; key_tap |= mb; } else key_held &= ~mb;
            }
        }
        else if (e.type == SDL_CONTROLLERDEVICEREMOVED) { if (pad_dev) SDL_GameControllerClose(pad_dev); pad_dev = 0; }
        else if (e.type == SDL_CONTROLLERDEVICEADDED && !pad_dev) pad_dev = SDL_GameControllerOpen(e.cdevice.which);
    }
    uint32_t held = key_held | key_tap, lt = ((trig_held | trig_tap) & 1) ? 255 : 0, rt = ((trig_held | trig_tap) & 2) ? 255 : 0, jx = 128, jy = 128;
    key_tap = 0; trig_tap = 0;
    if (pad_dev) {
#define BTN(sb, bit) if (SDL_GameControllerGetButton(pad_dev, sb)) held |= bit
        BTN(SDL_CONTROLLER_BUTTON_A, 0x4); BTN(SDL_CONTROLLER_BUTTON_B, 0x2); BTN(SDL_CONTROLLER_BUTTON_X, 0x400); BTN(SDL_CONTROLLER_BUTTON_Y, 0x200); BTN(SDL_CONTROLLER_BUTTON_START, 0x8);
        BTN(SDL_CONTROLLER_BUTTON_DPAD_UP, 0x10); BTN(SDL_CONTROLLER_BUTTON_DPAD_DOWN, 0x20); BTN(SDL_CONTROLLER_BUTTON_DPAD_LEFT, 0x40); BTN(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 0x80);
#undef BTN
        jx = (uint32_t)((SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_LEFTX) + 32768) >> 8); jy = (uint32_t)((SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_LEFTY) + 32768) >> 8);
        { uint32_t l = (uint32_t)(SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_TRIGGERLEFT) >> 7), r = (uint32_t)(SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) >> 7); if (l > lt) lt = l; if (r > rt) rt = r; }
    }
    if (mouse_active && jx == 128 && jy == 128 && cur_wx >= 0) {              /* mouse steering: the stick byte moves the cursor by (byte - 128) * 0.02304 world units this frame */
        float tx = (mouse_x - 136.92937f) / 38.139711f * 15.0f, ty = (mouse_y - 22.60363f) / 38.139711f * 15.0f, ex = tx - cur_wx, ey = ty - cur_wy;
        int sx = (int)lroundf(ex / 0.02304f), sy = (int)lroundf(ey / 0.02304f);
        if (sx > 127) sx = 127; if (sx < -128) sx = -128; if (sy > 127) sy = 127; if (sy < -128) sy = -128;
        if (abs(sx) < 4) sx = 0; if (abs(sy) < 4) sy = 0;                              /* below 0.09 world units the game's dead zone zeroes it */
        jx = (uint32_t)(128 + sx); jy = (uint32_t)(128 + sy);
    }
    out[0] = 0xffffu & ~held; out[1] = lt; out[2] = rt; out[3] = jx > 255 ? 255 : jx; out[4] = jy > 255 ? 255 : jy;
    return quit;
}
GPU_EXPORT void rc_gpu_use_controller(int on) { use_controller = on; }
GPU_EXPORT void rc_gpu_rumble(int strength, int ms) { if (pad_dev && use_controller) SDL_GameControllerRumble(pad_dev, (Uint16)strength, (Uint16)strength, (Uint32)ms); }   /* Jump Pack: both motors, 0..65535; 0 stops */
GPU_EXPORT void rc_gpu_set_cursor(float wx, float wy) { cur_wx = wx; cur_wy = wy; }     /* the game's cursor (RAM 0x8c186cf0 +12, +20), before each poll */
GPU_EXPORT void rc_gpu_push_mouse(int kind /* 0 move, 1 down, 2 up */, int wx, int wy, int button) {      /* tests: the same path a real mouse takes */
    SDL_Event e; memset(&e, 0, sizeof e);
    if (kind == 0) { e.type = SDL_MOUSEMOTION; e.motion.x = wx; e.motion.y = wy; }
    else { e.type = kind == 1 ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP; e.button.x = wx; e.button.y = wy; e.button.button = (Uint8)button; e.button.state = kind == 1 ? SDL_PRESSED : SDL_RELEASED; }
    SDL_PushEvent(&e);
}
GPU_EXPORT void rc_gpu_present(void) {
    if (!win) return;
    typedef void (APIENTRY * BLIT)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
    static BLIT blit; if (!blit) blit = (BLIT)SDL_GL_GetProcAddress("glBlitFramebuffer");
    int dw, dh; SDL_GL_GetDrawableSize(win, &dw, &dh); if (dw <= 0 || dh <= 0) return;
    int vw = dw, vh = dw * 3 / 4; if (vh > dh) { vh = dh; vw = dh * 4 / 3; } int vx = (dw - vw) / 2, vy = (dh - vh) / 2;
    glBindFramebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, fbo); glBindFramebuffer(0x8CA9 /* GL_DRAW_FRAMEBUFFER */, 0);
    glViewport(0, 0, dw, dh); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    blit(0, 0, W, H, vx, vy, vx + vw, vy + vh, GL_COLOR_BUFFER_BIT, GL_LINEAR);   /* the target is already bottom-up in GL window space */
    SDL_GL_SwapWindow(win);
}
/* ---- audio out (play.py --window only): 44.1 kHz stereo 16-bit through SDL's queue; SDL_AUDIODRIVER=dummy opens no real device (tests) ---- */
static SDL_AudioDeviceID adev;
GPU_EXPORT int rc_audio_open(void) {
    if (adev) return 1;
    if (SDL_WasInit(SDL_INIT_AUDIO) == 0 && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return 0;
    SDL_AudioSpec want, have; SDL_zero(want); want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    adev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0); if (!adev) return 0;
    SDL_PauseAudioDevice(adev, 0); return 1;
}
GPU_EXPORT int rc_audio_queue(const void* pcm, int bytes) {                 /* returns the bytes still queued; the host drops frames when it runs far ahead */
    if (!adev) return -1;
    if (SDL_GetQueuedAudioSize(adev) < 44100 * 4 / 2) SDL_QueueAudio(adev, pcm, (Uint32)bytes);
    return (int)SDL_GetQueuedAudioSize(adev);
}
GPU_EXPORT void rc_gpu_set_title(const char* t) { if (win) SDL_SetWindowTitle(win, t); }
