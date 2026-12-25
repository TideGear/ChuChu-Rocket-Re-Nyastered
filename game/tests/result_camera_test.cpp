// The camera behind the Dreamcast's round result (core/result_camera.hpp). "--trace" prints it for tools/oracle/dc_result_camera.py, which compares it with the original's code.
#include "../core/result_camera.hpp"
#include <cstdio>
#include <cstring>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "--trace")) {
        for (uint32_t seed : {1u, 77u, 123456u}) {
            ResultCamera c; c.start(seed);
            for (int i = 0; i < 1500; ++i) { c.tick(false); printf("cam %u %d %.6f %.6f %.6f %.6f %.6f %.6f\n", seed, c.timer, c.eye.x, c.eye.y, c.eye.z, c.goal.x, c.goal.y, c.goal.z); }
        }
        for (int k = 0; k < 5; ++k) { const auto r = ParadeRocket::make(k); printf("rocket %d %.6f %.6f %.6f %.6f %.6f %.6f\n", k, r.at.x, r.at.y, r.at.z, r.step.x, r.step.y, r.step.z); }
        return 0;
    }
    ResultCamera c; c.tick(false); CHECK(!c.placed);   // nothing before the round ends
    for (uint32_t seed = 1; seed < 40; ++seed) {
        c.start(seed); c.tick(false);
        CHECK(std::fabs(c.eye.x - 90) <= 0.5f && std::fabs(c.eye.y - 20) <= 0.5f && std::fabs(c.eye.z - 337.5f) <= 0.5f);   // the low view from the front
        for (int i = 0; i < 5000; ++i) {
            const auto was = c.eye; c.tick(false);
            const float x = c.eye.x - was.x, y = c.eye.y - was.y, z = c.eye.z - was.z; CHECK(x * x + y * y + z * z < 0.2501f);
            CHECK(c.eye.y >= 9.9f && c.eye.y <= 200.1f);   // always above the board
        }
        CHECK(c.target().y == 5.0f); c.tick(true); CHECK(c.parade && c.eye.y == 200.0f && c.target().x == -800.0f);
    }
    for (int k = 0; k < 5; ++k) { auto r = ParadeRocket::make(k); const auto s = r.step; CHECK(std::fabs(s.x * s.x + s.y * s.y + s.z * s.z - 16.0f) < 0.01f); CHECK(s.x > 3 && s.z > 1); r.tick(); CHECK(r.age == 1); }
    printf(failures ? "%d failures\n" : "result camera: ok\n", failures); return failures != 0;
}
