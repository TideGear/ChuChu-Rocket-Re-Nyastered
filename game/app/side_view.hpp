#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include <SDL.h>

// The mobile games look at the board from the side as soon as the clock of a battle stops (Render::drawSideView: iPad 0x19f00, iPhone 1.1.2 0x18da0, Android 1.15 0x378f0).
// The camera does not move. The board and the arrows lie flat; every character stands on its spot.
struct SideView {
    using Vec = std::array<float, 3>;
    Vec right, up, ahead, shift;   // shift: the place of the board's origin seen from the camera
    float unit, focus; SDL_FPoint middle;

    // fov: the angle the canvas height or width `span` covers; move and unit: the board's own glTranslatef and glScalef
    static SideView make(Vec eye, Vec target, Vec move, float unit, float fov, float span, SDL_FPoint middle) {
        auto cross = [](const Vec& a, const Vec& b) { return Vec{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
        auto normal = [](Vec v) { const float n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); return Vec{v[0] / n, v[1] / n, v[2] / n}; };
        SideView s; s.ahead = normal({target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]}); s.right = normal(cross(s.ahead, {0, -1, 0})); s.up = cross(s.right, s.ahead);
        s.shift = {move[0] - eye[0], move[1] - eye[1], move[2] - eye[2]}; s.unit = unit; s.focus = span / 2 / std::tan(fov * 3.14159265f / 360.0f); s.middle = middle; return s;
    }
    static const SideView& tablet() { static const SideView s = make({512, 950, -480}, {512, -174, 0}, {-56, -476, -56}, 1.0f, 50, 1024, {512, 384}); return s; }
    static const SideView& phone() { static const SideView s = make({480, 282, -186}, {480, -156, 0}, {350, -44, -102}, 0.24f, 40, 640, {480, 320}); return s; }
    static const SideView& android() { static const SideView s = make({240, 178, -156}, {240, -110, 0}, {148, -50, -83}, 0.34f / 2, 40, 640, {480, 320}); return s; }   // its board is measured in half our units

    // x, y: a place on the canvas as the board is seen from above; height: how far over the board
    SDL_FPoint at(float x, float y, float height = 0.0f) const {
        const Vec p{shift[0] + unit * x, shift[1] + unit * y, shift[2] - unit * height};
        auto dot = [&](const Vec& a) { return a[0] * p[0] + a[1] * p[1] + a[2] * p[2]; }; const float k = focus / dot(ahead);
        return {middle.x + k * dot(right), middle.y - k * dot(up)};
    }
    // A picture standing at y, from x0 to x1 and from height low to high (_BHLib_RenderTextureFastScale3)
    void stand(SDL_Renderer* ren, SDL_Texture* tex, const SDL_Rect& from, float x0, float x1, float y, float low, float high, int flags, Uint8 alpha = 255) const {
        int tw = 0, th = 0; if (!tex || SDL_QueryTexture(tex, nullptr, nullptr, &tw, &th) != 0 || !tw || !th) return;
        Uint8 r = 255, g = 255, b = 255; SDL_GetTextureColorMod(tex, &r, &g, &b);
        float u0 = (float)from.x / (float)tw, u1 = (float)(from.x + from.w) / (float)tw, v0 = (float)from.y / (float)th, v1 = (float)(from.y + from.h) / (float)th;
        if (flags & 2) std::swap(u0, u1);
        if (flags & 4) std::swap(v0, v1);
        constexpr int bands = 6; SDL_Vertex v[2 * (bands + 1)]; int index[6 * bands];
        for (int k = 0; k <= bands; ++k) { const float t = (float)k / bands, h = high + (low - high) * t, w = v0 + (v1 - v0) * t; v[2 * k] = {at(x0, y, h), {r, g, b, alpha}, {u0, w}}; v[2 * k + 1] = {at(x1, y, h), {r, g, b, alpha}, {u1, w}}; }
        for (int k = 0; k < bands; ++k) { const int at[6] = {2 * k, 2 * k + 1, 2 * k + 2, 2 * k + 1, 2 * k + 3, 2 * k + 2}; std::copy(at, at + 6, index + 6 * k); }
        SDL_RenderGeometry(ren, tex, v, 2 * (bands + 1), index, 6 * bands);
    }
    // A picture of the whole canvas and `edge` around it seen from above, laid down on the board's plane; only the part `area` of it is drawn
    void lay(SDL_Renderer* ren, SDL_Texture* tex, SDL_FPoint canvas, float edge, const SDL_FRect& area) const {
        constexpr int nx = 40, ny = 32; std::vector<SDL_Vertex> v; std::vector<int> index; v.reserve((nx + 1) * (ny + 1)); index.reserve(nx * ny * 6);
        for (int j = 0; j <= ny; ++j) for (int i = 0; i <= nx; ++i) {
            const float x = area.x + area.w * (float)i / nx, y = area.y + area.h * (float)j / ny; v.push_back({at(x, y), {255, 255, 255, 255}, {(x + edge) / (canvas.x + 2 * edge), (y + edge) / (canvas.y + 2 * edge)}});
            if (i < nx && j < ny) { const int a = j * (nx + 1) + i; for (int k : {a, a + 1, a + nx + 1, a + 1, a + nx + 2, a + nx + 1}) index.push_back(k); }
        }
        SDL_RenderGeometry(ren, tex, v.data(), (int)v.size(), index.data(), (int)index.size());
    }
};
