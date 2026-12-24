// GBA Character Edit core data model (0x080173AA empty-slot header check, 16x16 4-bit indexed frames, 16 RGB555 colors).
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ccr {
struct GbaCharSlot {
    static constexpr int kCharacters = 4, kSlots = 2 * kCharacters;   // files 2n and 2n + 1: the mouse and the cat of character n
    static constexpr int kFrames = 4;   // the walk, facing left
    static constexpr int kSize = 16;    // 16x16 indexed pixels
    static constexpr int kColors = 16;  // 4-bit palette (RGB555)
    static constexpr int kNameBytes = 20;
    static constexpr size_t kUnnamedBytes = 4 + kColors * 2 + kFrames * kSize * kSize / 2;   // files of releases before 2026.12.23.1
    static constexpr size_t kSerializedBytes = kUnnamedBytes + kNameBytes;

    std::array<uint16_t, 2> header{0xFFFFu, 0xFFFFu};   // 0x080173AA: both 0xFFFF = empty slot
    std::array<uint16_t, kColors> palette{};
    std::array<std::array<uint8_t, kSize * kSize>, kFrames> pixels{};

    std::string name;

    static std::array<uint16_t, kColors> defaultPalette() {   // 0x081F9BC0; colour 0 is see-through in the game
        return {0x03e0, 0x7fff, 0x4210, 0x0000, 0x3c48, 0x4d06, 0x59a0, 0x76c0, 0x5280, 0x3280, 0x1ec0, 0x1330, 0x03df, 0x027e, 0x0dbd, 0x141c};
    }

    bool isEmpty() const { return header[0] == 0xFFFFu && header[1] == 0xFFFFu; }

    void clear() {
        header = {0xFFFFu, 0xFFFFu};
        palette.fill(0);
        for (auto& f : pixels) f.fill(0);
        name.clear();
    }

    uint8_t pixel(int dir, int x, int y) const {
        if (dir < 0 || dir >= kFrames || x < 0 || x >= kSize || y < 0 || y >= kSize) return 0;
        return pixels[dir][static_cast<size_t>(y * kSize + x)];
    }

    void paint(int dir, int x, int y, uint8_t colorIdx) {
        if (dir < 0 || dir >= kFrames || x < 0 || x >= kSize || y < 0 || y >= kSize) return;
        pixels[dir][static_cast<size_t>(y * kSize + x)] = static_cast<uint8_t>(colorIdx & 0x0Fu);
        if (isEmpty() && (colorIdx & 0x0Fu) != 0) header = {0x0001u, 0x0001u};
    }

    void erase(int dir, int x, int y) {
        if (dir < 0 || dir >= kFrames || x < 0 || x >= kSize || y < 0 || y >= kSize) return;
        pixels[dir][static_cast<size_t>(y * kSize + x)] = 0;
    }

    void setColorRgb5(int idx, int r, int g, int b) {
        if (idx < 0 || idx >= kColors) return;
        const uint16_t r5 = static_cast<uint16_t>(std::clamp(r, 0, 31));
        const uint16_t g5 = static_cast<uint16_t>(std::clamp(g, 0, 31));
        const uint16_t b5 = static_cast<uint16_t>(std::clamp(b, 0, 31));
        palette[idx] = static_cast<uint16_t>(r5 | (g5 << 5) | (b5 << 10));
    }

    void adjustColor(int idx, int ch, int delta) {
        if (idx < 0 || idx >= kColors || ch < 0 || ch > 2) return;
        const uint16_t c = palette[idx];
        int rgb[3] = {c & 31, (c >> 5) & 31, (c >> 10) & 31};
        rgb[ch] = std::clamp(rgb[ch] + delta, 0, 31);
        setColorRgb5(idx, rgb[0], rgb[1], rgb[2]);
    }

    void copyFrame(int srcDir, int dstDir) {
        if (srcDir < 0 || srcDir >= kFrames || dstDir < 0 || dstDir >= kFrames || srcDir == dstDir) return;
        pixels[dstDir] = pixels[srcDir];
    }

    std::vector<uint8_t> serialize() const {
        std::vector<uint8_t> out(kSerializedBytes, 0);
        size_t o = 0;
        auto put16 = [&](uint16_t v) { out[o++] = static_cast<uint8_t>(v & 0xFFu); out[o++] = static_cast<uint8_t>(v >> 8); };
        put16(header[0]); put16(header[1]);
        for (uint16_t c : palette) put16(c);
        for (int f = 0; f < kFrames; ++f) {
            for (int i = 0; i < kSize * kSize; i += 2) {
                out[o++] = static_cast<uint8_t>((pixels[f][i] & 0x0Fu) | ((pixels[f][i + 1] & 0x0Fu) << 4));
            }
        }
        for (size_t i = 0; i < name.size() && i < (size_t)kNameBytes; ++i) out[o + i] = static_cast<uint8_t>(name[i]);
        return out;
    }

    static bool deserialize(const std::vector<uint8_t>& data, GbaCharSlot& out) {
        if (data.size() != kSerializedBytes && data.size() != kUnnamedBytes) return false;
        size_t o = 0;
        auto get16 = [&]() -> uint16_t { const uint16_t lo = data[o++]; const uint16_t hi = data[o++]; return static_cast<uint16_t>(lo | (hi << 8)); };
        out.header[0] = get16();
        out.header[1] = get16();
        for (int c = 0; c < kColors; ++c) out.palette[c] = get16();
        for (int f = 0; f < kFrames; ++f) {
            for (int i = 0; i < kSize * kSize; i += 2) {
                const uint8_t b = data[o++];
                out.pixels[f][i] = static_cast<uint8_t>(b & 0x0Fu);
                out.pixels[f][i + 1] = static_cast<uint8_t>(b >> 4);
            }
        }
        out.name.clear();
        for (; o < data.size() && data[o]; ++o) out.name += data[o] >= 0x20 && data[o] < 0x7f ? static_cast<char>(data[o]) : ' ';
        return true;
    }
};
} // namespace ccr
