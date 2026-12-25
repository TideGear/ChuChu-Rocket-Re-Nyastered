// The GBA sound player against the ROM's own sound code: checksums of the first 240 frames (tone registers and mixed samples) of every tune and sound,
// taken from runs that tools/oracle/gba_sound_check.py found equal to the original, frame by frame. usage: gba_sound_test [gba/sound.bin]
#include "../app/gba_sound.hpp"
static const struct { int song; uint32_t sum; } kExpected[] = {
    {1, 0x5ccb3938u}, {2, 0x8da7be80u}, {3, 0x4c2a7f53u}, {4, 0x7fba46adu}, {5, 0x20286186u}, {6, 0x74c12781u},
    {7, 0xc9a5dceau}, {9, 0xa6f4de29u}, {10, 0xc1666a94u}, {11, 0xbaf19d15u}, {12, 0xc5fcf740u}, {13, 0x68e30fe2u},
    {14, 0x1a08ec20u}, {15, 0xcdb4921bu}, {16, 0x5b146be4u}, {17, 0x5240ecbau}, {19, 0x24155bf9u}, {20, 0xac091890u},
    {21, 0x6d5a7450u}, {22, 0x9cefbab3u}, {23, 0xba731078u}, {35, 0x33141b11u}, {36, 0xb8efdc8fu}, {37, 0x755fbb27u},
    {38, 0x981e9391u}, {39, 0x31da42aau}, {40, 0x9d654cbau}, {41, 0xe6ede8f7u}, {42, 0x1224a29eu}, {43, 0x6937ea05u},
    {44, 0xca134553u}, {45, 0x9a43b33bu}, {46, 0x7e9d761du}, {47, 0x7b78d50eu}, {48, 0xbf808c19u}, {49, 0xce9a1ac9u},
    {50, 0x5a9259aau}, {51, 0x51df5ee2u}, {52, 0x8ae43027u}, {53, 0x4d60a725u}, {54, 0x296851f7u}, {55, 0x53ddef4bu},
    {56, 0x2f2fd756u}, {57, 0xee7aaa76u}, {58, 0xbdeb8bd7u}, {59, 0x9f6850ecu}, {60, 0x2874f702u}, {61, 0x801d36f6u},
    {62, 0xa33d5acau}, {63, 0x8d264a58u}, {69, 0x4ae12ea1u}, {70, 0x7d90baafu}, {74, 0x9bee0ee9u}, {75, 0xb66f2ac9u},
    {76, 0x789f7af5u}, {77, 0xf61d6712u}, {78, 0xb2fc1582u}, {79, 0x99b3b224u}, {80, 0x1897c141u}, {81, 0x1e74693bu},
    {82, 0xeafb86afu}};
int main(int argc, char** argv) {
    gbasound::Bank bank;
    if (!bank.load(argc > 1 ? argv[1] : "../local/cache/assets/gba/sound.bin")) { printf("gba/sound.bin is not installed: nothing to compare\n"); return 0; }
    int bad = 0;
    for (const auto& want : kExpected) {
        gbasound::Player p(bank); if (!p.start(want.song)) { printf("FAIL song %d is missing\n", want.song); ++bad; continue; }
        uint32_t h = 2166136261u; const auto add = [&](uint8_t v) { h = (h ^ v) * 16777619u; };
        for (int f = 0; f < 240; ++f) {
            p.step();
            for (int i = 0; i < 0x22; ++i) if (i != 1 && i != 6 && i != 7 && i != 0xa && i != 0xb && i != 0xe && i != 0xf && i != 0x11 && i != 0x16 && i != 0x17 && i != 0x1a && i != 0x1b && i != 0x1e && i != 0x1f && i != 0x20) add(p.tones.r[i]);
            for (const auto& side : p.pcm) for (int8_t s : side) add(uint8_t(s));
        }
        if (h != want.sum || p.unknown) { printf("FAIL song %d\n", want.song); ++bad; }
    }
    const auto battle = gbasound::render(bank, 7), fast = gbasound::render(bank, 7, 1.0f, 0x160); const double ratio = double(battle.loopEnd - battle.loopStart) / double(std::max<size_t>(1, fast.loopEnd - fast.loopStart));
    if (!battle.loop || !fast.loop || ratio < 1.36 || ratio > 1.39) { printf("FAIL the last seconds' tempo: %.3f\n", ratio); ++bad; }
    printf(bad ? "%d failures\n" : "gba sound: all %d songs and sounds as the ROM plays them\n", bad ? bad : int(sizeof kExpected / sizeof *kExpected)); return bad != 0;
}
