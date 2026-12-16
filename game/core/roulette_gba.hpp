// Game Boy Advance roulette: weights, selector and the numbers of its five extra events (docs/rules_events.md, "GBA-only roulette events").
// Outcomes 0..7 keep the Dreamcast/mobile numbers; the five GBA-only ones follow.
#pragma once
#include <cstdint>
namespace ccr {
enum GbaOutcome { GbaGoldenMice = 8, GbaStealing = 9, GbaBlindfold = 10, GbaKittens = 11, GbaNight = 12, GbaOutcomeCount = 13 };
enum MouseType { MouseGolden3 = 3, MouseKitten = 4 };     // battle mouse types past 0 normal, 1 golden, 2 roulette: the ROM's own fourth golden mouse (cat speed) and the kitten

namespace gbaroulette {
constexpr int kEventFrames = 600, kCap = 64;
constexpr float kMouseSpeed = 303.0f, kCatSpeed = 202.0f;             // 0x03000134 / 0x03000136 in normal play
constexpr int kGoldenMouse = 202 * 68 / 100, kGoldenCat = (202 * 68 / 100) * 136 / 100;   // 0x08001f4c: 137 and 186
constexpr int kSteal[4] = {3276, 3276, 1638, 1092};                   // 0x08087c12, draw <= value, 15-bit draws, by rank
constexpr int kKitten = 0x0e7f, kKittenCat = 0x1479;                  // 0x08002384
// 0x08094468: 1 minute or more left / 30-59 s / under 30 s, then rank 0-3 of the player who rolled.
constexpr uint16_t kWeights[3][4][12] = {
    {{1638,5898,2621,2621,655,9830,327,655,3932,1310,327,655}, {2293,7208,2621,2621,983,4915,327,1638,3932,1310,327,2293},
     {1638,6881,2621,2621,983,655,2293,4587,3932,1638,327,2293}, {983,6553,2621,2621,983,655,2293,5570,3932,1638,327,2293}},
    {{1638,5242,1310,4259,655,2949,327,327,3604,4915,4259,2293}, {1638,5242,1310,4259,983,983,327,327,5570,4915,3932,2293},
     {1638,5242,1310,4259,983,983,2293,327,3604,4915,3932,2293}, {983,5242,1310,4259,983,983,4915,4915,983,1638,3276,2293}},
    {{11468,4915,4587,655,327,1310,327,327,1966,1638,2293,2293}, {11468,4915,4587,655,327,655,327,327,1966,2293,2293,2293},
     {11468,4915,4587,655,327,655,327,327,1966,2293,2293,2293}, {11468,4915,4587,655,327,655,655,655,1966,1310,2621,2293}}};
// 0x080945b3 = 1, 0, 2, 3, 5, 4, 9, 7, 0x80, 10, 6, 8, 11 (ROM event numbers), as outcomes of this port.
constexpr int kOutcome[13] = {0, 1, 2, 3, 4, 5, 6, 7, GbaGoldenMice, GbaKittens, GbaStealing, GbaBlindfold, GbaNight};

// 0x08007d3a: walk the weights with one 15-bit draw; past the twelfth comes Night Time.
inline int position(int secondsLeft, int rank, int draw) {
    const uint16_t* row = kWeights[secondsLeft >= 60 ? 0 : secondsLeft >= 30 ? 1 : 2][rank < 0 ? 0 : rank & 3];
    int k = 0;
    while (k < 12 && (draw -= row[k]) >= 0) k++;
    return k;
}
} // namespace gbaroulette
} // namespace ccr
