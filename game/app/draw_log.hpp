// CCR_DRAW_LOG=<file>: which frames of which original sheets were drawn, one line "sheet<tab>frame<tab>times" each, appended when the program ends.
// CCR_DRAW_PLACES=<file> with it: where the pieces of the captured picture lie, one line "sheet, frame, source w, h, x, y, w, h, red, green, blue, alpha" each, in output pixels (tools/element_audit.py).
// For the content audit (tools/content_seen.py). Off without the variable: each draw then costs one test of a bool.
#pragma once
#include <SDL.h>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>
namespace drawlog {
struct Entry { std::string name; std::vector<SDL_Rect> frames; std::map<int, long> seen; };
struct Log {
    std::unordered_map<SDL_Texture*, Entry> open; std::map<std::string, std::map<int, long>> done;
    void close(SDL_Texture* t) { auto it = open.find(t); if (it == open.end()) return; for (auto& [f, n] : it->second.seen) done[it->second.name][f] += n; open.erase(it); }
    ~Log() {
        while (!open.empty()) close(open.begin()->first);
        if (FILE* f = fopen(getenv("CCR_DRAW_LOG"), "a")) { for (auto& [name, frames] : done) for (auto& [k, n] : frames) fprintf(f, "%s\t%d\t%ld\n", name.c_str(), k, n); fclose(f); }
    }
};
inline const bool on = getenv("CCR_DRAW_LOG") != nullptr;
inline Log& log() { static Log l; return l; }
inline void name(SDL_Texture* t, const std::string& path, std::vector<SDL_Rect> frames = {}) {
    if (!on || !t) return;
    log().close(t); std::string n = path; const size_t cut = n.find_last_of("/\\"), up = cut == std::string::npos ? cut : n.find_last_of("/\\", cut - 1);
    log().open[t] = {up == std::string::npos ? n : n.substr(up + 1), std::move(frames), {}};
}
inline void at(Entry& e, float x, float y) {   // the frame holding a point; -1 when the sheet has no frames
    int best = -1; for (size_t i = 0; i < e.frames.size(); ++i) { const SDL_Rect& r = e.frames[i]; if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h) { best = (int)i; break; } }
    ++e.seen[best];
}
inline void draw(SDL_Texture* t, const SDL_Rect* src) {
    if (!on) return;
    auto it = log().open.find(t); if (it == log().open.end()) return;
    if (!src) { ++it->second.seen[it->second.frames.empty() ? -1 : 0]; return; }
    at(it->second, src->x + src->w * 0.5f, src->y + src->h * 0.5f);
}
inline void geometry(SDL_Texture* t, const SDL_Vertex* v, int n, const int* index, int count) {
    if (!on || !t) return;
    auto it = log().open.find(t); if (it == log().open.end()) return;
    int w = 0, h = 0; SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
    for (int i = 0; i + 2 < (index ? count : n); i += 3) {
        float x = 0, y = 0; for (int k = 0; k < 3; ++k) { const SDL_Vertex& p = v[index ? index[i + k] : i + k]; x += p.tex_coord.x; y += p.tex_coord.y; }
        at(it->second, x / 3 * (float)w, y / 3 * (float)h);
    }
}
inline FILE* places = nullptr;   // open while the captured picture is drawn
inline void place(SDL_Renderer* r, SDL_Texture* t, const SDL_Rect* src, float x, float y, float w, float h) {
    auto it = log().open.find(t); if (it == log().open.end() || SDL_GetRenderTarget(r)) return;
    int sw = 0, sh = 0; SDL_QueryTexture(t, nullptr, nullptr, &sw, &sh); const SDL_Rect s = src ? *src : SDL_Rect{0, 0, sw, sh}; int frame = -1;
    for (size_t i = 0; i < it->second.frames.size() && frame < 0; ++i) { const SDL_Rect& f = it->second.frames[i]; const int cx = s.x + s.w / 2, cy = s.y + s.h / 2; if (cx >= f.x && cy >= f.y && cx < f.x + f.w && cy < f.y + f.h) frame = (int)i; }
    float kx = 1, ky = 1; SDL_RenderGetScale(r, &kx, &ky); SDL_Rect v{}; SDL_RenderGetViewport(r, &v); Uint8 c[4] = {}; SDL_GetTextureColorMod(t, c, c + 1, c + 2); SDL_GetTextureAlphaMod(t, c + 3);
    fprintf(places, "%s\t%d\t%d\t%d\t%.2f\t%.2f\t%.2f\t%.2f\t%d\t%d\t%d\t%d\n", it->second.name.c_str(), frame, s.w, s.h, (x + (float)v.x) * kx, (y + (float)v.y) * ky, w * kx, h * ky, c[0], c[1], c[2], c[3]);
}
inline void place(SDL_Renderer* r, SDL_Texture* t, const SDL_Rect* s, const SDL_Rect* d) { if (places && d) place(r, t, s, (float)d->x, (float)d->y, (float)d->w, (float)d->h); }
inline void place(SDL_Renderer* r, SDL_Texture* t, const SDL_Rect* s, const SDL_FRect* d) { if (places && d) place(r, t, s, d->x, d->y, d->w, d->h); }
inline void place(SDL_Renderer*, SDL_Texture*, const SDL_Rect*, std::nullptr_t) {}
inline SDL_Texture* made(SDL_Texture* t) { if (on && t) log().close(t); return t; }   // a new texture may get an old one's address
} // namespace drawlog
#define SDL_CreateTexture(...) drawlog::made((SDL_CreateTexture)(__VA_ARGS__))
#define SDL_RenderCopy(r, t, s, d) (drawlog::draw(t, s), drawlog::place(r, t, s, d), (SDL_RenderCopy)(r, t, s, d))
#define SDL_RenderCopyF(r, t, s, d) (drawlog::draw(t, s), drawlog::place(r, t, s, d), (SDL_RenderCopyF)(r, t, s, d))
#define SDL_RenderCopyEx(r, t, s, d, a, c, f) (drawlog::draw(t, s), drawlog::place(r, t, s, d), (SDL_RenderCopyEx)(r, t, s, d, a, c, f))
#define SDL_RenderCopyExF(r, t, s, d, a, c, f) (drawlog::draw(t, s), drawlog::place(r, t, s, d), (SDL_RenderCopyExF)(r, t, s, d, a, c, f))
#define SDL_RenderGeometry(r, t, v, n, i, c) (drawlog::geometry(t, v, n, i, c), (SDL_RenderGeometry)(r, t, v, n, i, c))
