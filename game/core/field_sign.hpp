// The short pictures over a rocket: "Ouch!!" with the mice lost and the explosion when a cat gets in, "All right!" and the fireworks for a 50 mouse, the cats that fly out in Cat Attack.
// All are tasks of the original (Dreamcast 0x8c0575f0 / 0x8c0577ca / 0x8c01d280, iPad CrushDrawInit / FireBombInit / RL_Eve_NekoPreEnsyutsuExec); they touch no rule.
#pragma once
#include <cmath>
namespace ccr {
struct FieldSign {
    enum Kind { Crush, Nice, Bomb, Flower, FlyingCat } kind;
    float x, z;                 // field units (15 a cell)
    int value = 0;              // Crush: the mice lost
    int age = 0;                // below 0: not started
    bool left = false, up = false;   // the side the words drift to, from where it happened
    float height = 0, toX = 0, toZ = 0; int angle = 0; bool arrived = false;   // FlyingCat
    static FieldSign words(Kind k, float px, float pz, int v = 0, int startAge = 0) {   // away from the nearer edge
        FieldSign s{k, px, pz, v, startAge}; s.left = px > 90.0f; s.up = pz > 67.5f; if (k == Crush) { s.x += 6.0f; s.z += 4.0f; } return s;
    }
    static FieldSign flyingCat(float tx, float tz) { FieldSign s{FlyingCat, 90.0f, 67.5f}; s.height = 100.0f; s.toX = tx; s.toZ = tz; return s; }
    int life() const { return kind == Flower ? 47 : kind == Bomb ? 31 : kind == FlyingCat ? 60 : 30; }
    bool started() const { return age >= 0; }
    bool finished() const { return age >= life(); }
    float drawX() const { return kind > Nice ? x : left ? x - 0.4f * (float)age - 12.0f : x + 0.4f * (float)age + 12.0f; }
    float drawZ() const { return kind > Nice ? z : up ? z - 0.3f * (float)age - 8.0f : z + 0.3f * (float)age + 8.0f; }
    int burst() const { return age < 16 ? 0 : age < 32 ? 1 : 2; }              // Flower: three colours one after the other
    int frame() const { return kind == Flower ? (age - 16 * burst()) / 2 : age / 2; }
    float burstX() const { static const float d[3] = {6, 13, -9}; return x + d[burst()]; }
    float burstZ() const { static const float d[3] = {-10, 7, -3}; return z + d[burst()]; }
    void tick() {
        ++age;
        if (kind != FlyingCat) return;
        angle += 0x888;
        if (arrived) { height -= 1.5f; return; }
        const float dx = (toX - x) * 0.2f, dh = (20.0f - height) * 0.2f, dz = (toZ - z) * 0.2f;
        x += dx; height += dh; z += dz; arrived = std::sqrt(dx * dx + dh * dh + dz * dz) < 0.01f;
    }
};
} // namespace ccr
