#pragma once
#include <cmath>
#include <cstdint>

// The camera behind the Dreamcast's round result: task 0x8c027620 of 1ST_READ.BIN (FB_NazoCamExec in the mobile games, which draw no 3D scene with it).
// Created when the round's clock reaches zero (0x8c027eb4). World units: 15 per cell, x right, y up, z down the board.
struct ResultCamera {
    struct Point { float x = 0, y = 0, z = 0; };
    static constexpr int kTries = 10;
    bool active = false, placed = false, parade = false;
    int timer = 0;
    uint32_t seed = 0;
    Point eye, goal;   // goal: where the eye is heading; once the match is over, the point it looks at

    void start(uint32_t s) { *this = ResultCamera{}; active = true; seed = s; }
    int random() { seed = seed * 1103515245u + 12345u; return (int)((seed >> 16) & 0x7fff); }   // 0x8c060e2c
    Point target() const { return parade ? goal : Point{90.0f, 5.0f, 67.5f}; }

    void tick(bool matchOver) {   // matchOver: 0x8c22d6cc, set as the wait before the congratulations ends
        if (!active || parade) return;
        if (matchOver) { parade = true; eye = {0, 200, 0}; goal = {-800, 200, 0}; return; }
        if (--timer <= 0) {
            if (!placed) { eye = {90.0f, 20.0f, 337.5f}; placed = true; }
            goal.y = 10.0f + (float)random() * 0.00579833984375f;   // 190 / 32768
            for (int i = 0; i < kTries; ++i) {
                const int angle = (int)((float)random() * 2.0f);
                const float radius = (0.25f + (float)random() * 8.392333984375e-05f) * 180.0f;   // 2.75 / 32768
                const float a = (float)angle * (6.283185307179586f / 65536.0f);
                goal.x = 90.0f + radius * std::sin(a); goal.z = 67.5f + radius * std::cos(a);
                const float x = goal.x - eye.x, y = goal.y - eye.y, z = goal.z - eye.z;
                if (std::sqrt(x * x + y * y + z * z) > 45.0f) break;
            }
            timer = ((int)((float)random() * 9.1552734375e-05f) + 2) * 60;   // 3 / 32768
        }
        const float x = goal.x - eye.x, y = goal.y - eye.y, z = goal.z - eye.z, length = std::sqrt(x * x + y * y + z * z);
        if (length < 1.0f) { timer = 0; return; }
        eye.x += x / length * 0.5f; eye.y += y / length * 0.5f; eye.z += z / length * 0.5f;
    }
};

// One rocket of the parade before "Congratulations": 0x8c013580 (set-up), 0x8c01368a (update), 0x8c013780 (draw).
struct ParadeRocket {
    ResultCamera::Point at, step;
    float roll = 0, pitch = 0;   // RotateZ, then RotateX, in radians
    int age = 0;                 // the flame's frame
    static ParadeRocket make(int index) {
        static constexpr float spread[5] = {0, -20, 20, -40, 40};   // 0x8c085670
        const float off = spread[index < 0 ? 0 : index > 4 ? 4 : index];
        ParadeRocket r; r.at = {-800, 200, off - 400};
        const float dx = 0 - r.at.x, dy = 200 - r.at.y - 10, dz = 0 - r.at.z + off + 40;
        r.roll = -std::atan2(dx, dy); r.pitch = std::atan2(dz, std::sqrt(dx * dx + dy * dy));
        const auto s = r.turned({0, 4, 0}); r.step = s; return r;
    }
    ResultCamera::Point turned(ResultCamera::Point p) const {   // a point of the rocket's own axes in world directions
        const float cx = std::cos(pitch), sx = std::sin(pitch), cz = std::cos(roll), sz = std::sin(roll);
        const float y = p.y * cx - p.z * sx, z = p.y * sx + p.z * cx;
        return {p.x * cz - y * sz, p.x * sz + y * cz, z};
    }
    void tick() { at.x += step.x; at.y += step.y; at.z += step.z; ++age; }
};
