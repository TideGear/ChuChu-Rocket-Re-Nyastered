// Reads the user's real DEPuzzle and PuzzleP packs (local/cache/assets/dlc, skipped when absent), re-encodes every slot and compares, and round-trips a synthetic pack.
#include "../core/vms.hpp"
#include <cstdio>
using namespace ccr;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static bool load(const char* p, std::vector<uint8_t>& d) { FILE* f = fopen(p, "rb"); if (!f) return false; uint8_t b[4096]; size_t n; d.clear(); while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n); fclose(f); return true; }
int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : "../local/cache/assets/dlc";
    for (const char* name : {"DEPuzzle", "PuzzleP"}) {
        std::vector<uint8_t> d; char path[512]; snprintf(path, sizeof path, "%s/%s.VMS", dir, name);
        if (!load(path, d)) { printf("%s: not found, skipped\n", path); continue; }
        std::vector<VmsPuzzle> ps; const int n = vms::readPack(d, ps); CHECK(n >= 24);
        const auto preserved = vms::writePack(ps, d.data()); CHECK(preserved.size() == vms::kPackSize && !memcmp(preserved.data(), d.data(), 0x46) && !memcmp(preserved.data() + 0x4c, d.data() + 0x4c, vms::kHeader - 0x4c));
        CHECK((uint32_t)preserved[0x48] + ((uint32_t)preserved[0x49] << 8) + ((uint32_t)preserved[0x4a] << 16) + ((uint32_t)preserved[0x4b] << 24) == vms::kFinalSlot - 4);
        int bad = 0;
        for (int k = 0; k < n; k++) {
            uint8_t e[vms::kSlot]; CHECK(vms::encodeSlot(ps[k], e));
            const uint8_t* s = d.data() + vms::kHeader + k * vms::kSlot; const int an = s[475] > 12 ? 12 : s[475];
            if (memcmp(e, s, 476) || memcmp(e + 476, s + 476, an) || ((e[488] | e[489] << 8 | e[490] << 16) & ((1 << (2 * an)) - 1)) != ((s[488] | s[489] << 8 | s[490] << 16) & ((1 << (2 * an)) - 1)) || strncmp((const char*)e + 491, (const char*)s + 491, 21)) bad++;
        }
        printf("%s: %d puzzles, %d differ after re-encoding\n", name, n, bad); CHECK(bad == 0);
        if (!strcmp(name, "PuzzleP")) for (int k = 0; k < n; ++k) {
            const auto& puzzle = ps[k];
            const uint8_t* slot = d.data() + vms::kHeader + k * vms::kSlot;
            const uint32_t dirs = slot[488] | slot[489] << 8 | slot[490] << 16;
            CHECK(slot[475] >= 1 && slot[475] <= 12 && puzzle.arrows.size() == slot[475]);
            for (size_t i = 0; i < puzzle.arrows.size(); ++i) {
                CHECK(puzzle.arrows[i].x == 0 && puzzle.arrows[i].y == 0);
                CHECK(puzzle.arrows[i].dir == ((dirs >> (2 * i)) & 3));
            }
        }
    }
    VmsPuzzle p; for (int i = 0; i < 108; i++) p.tiles[i] = (i % 7 == 0) ? 1 : (i % 11 == 0 ? 0x11 : 0); for (int i = 0; i < 237; i++) p.walls[i] = (i % 5 == 0);
    p.arrows = {{1, 2, 0}, {3, 4, 1}, {5, 6, 2}, {11, 8, 3}}; p.title = "Test Puzzle";
    std::vector<VmsPuzzle> in{p, p}; auto v = vms::writePack(in); CHECK(v.size() == 38400 && v.size() == vms::kPackSize);
    std::vector<VmsPuzzle> out; vms::readPack(v, out); CHECK(out.size() == 2);
    CHECK((uint32_t)v[0x48] + ((uint32_t)v[0x49] << 8) + ((uint32_t)v[0x4a] << 16) + ((uint32_t)v[0x4b] << 24) == vms::kFinalSlot - 4);
    CHECK((uint16_t)(v[0x46] | (uint16_t)v[0x47] << 8) == vms::fileCrc(v));
    std::array<uint8_t, vms::kHeader> originalHeader{}; for (size_t i = 0; i < originalHeader.size(); ++i) originalHeader[i] = (uint8_t)(i * 37 + 11);
    const auto preservedHeaderPack = vms::writePack(in, originalHeader.data()); CHECK(preservedHeaderPack.size() == vms::kPackSize && !memcmp(preservedHeaderPack.data(), originalHeader.data(), 0x46) && !memcmp(preservedHeaderPack.data() + 0x4c, originalHeader.data() + 0x4c, originalHeader.size() - 0x4c));
    CHECK((uint16_t)(preservedHeaderPack[0x46] | (uint16_t)preservedHeaderPack[0x47] << 8) == vms::fileCrc(preservedHeaderPack));
    auto vmi = vms::writeVmi(v.size(), "CCRPUZ", "CHU_CHU__D00"); CHECK(vmi.size() == vms::kVmiSize);
    const uint8_t checksum[4] = {0x43, 0x41, 0x42, 0x40}; CHECK(!memcmp(vmi.data(), checksum, sizeof checksum));
    CHECK(!memcmp(vmi.data() + 80, "CCRPUZ", 6) && !memcmp(vmi.data() + 88, "CHU_CHU__D00", 12));
    CHECK((uint32_t)vmi[104] + ((uint32_t)vmi[105] << 8) + ((uint32_t)vmi[106] << 16) + ((uint32_t)vmi[107] << 24) == v.size());
    CHECK(out[0].title == "Test Puzzle" && out[0].arrows.size() == 4 && out[0].arrows[3].dir == 3 && out[0].arrows[3].x == 11 && !memcmp(out[0].tiles, p.tiles, 108));
    VmsPuzzle badArrow = p; badArrow.arrows[0].x = 12; uint8_t badSlot[vms::kSlot];
    CHECK(!vms::encodeSlot(badArrow, badSlot));
    badArrow = p; badArrow.arrows[0].dir = 4; CHECK(!vms::encodeSlot(badArrow, badSlot));
    VmsPuzzle longTitle = p; longTitle.title.assign(21, 'x'); CHECK(!vms::encodeSlot(longTitle, badSlot));
    auto malformed = v;
    malformed[640 + 476] = 0xc0; // x=12 is outside the 12-column board
    CHECK(vms::readPack(malformed, out) == -1 && out.empty());
    malformed = v; malformed[640 + 491] ^= 1; // populated title changed without updating the VMS CRC
    CHECK(vms::readPack(malformed, out) == -1 && out.empty());
    malformed = v; malformed[0x48] = 0xff; malformed[0x49] = 0xff; malformed[0x4a] = 0xff; malformed[0x4b] = 0x7f;
    CHECK(vms::readPack(malformed, out) == -1 && out.empty());
    std::vector<VmsPuzzle> fullPack(25, p); fullPack.back().title = "Puzzle 25";
    const auto retailSizePack = vms::writePack(fullPack); std::vector<VmsPuzzle> fullOut;
    CHECK(retailSizePack.size() == 38400 && vms::readPack(retailSizePack, fullOut) == 25 && fullOut.back().title == "Puzzle 25");
    auto damaged = vms::writePack({p, p, p}); damaged[vms::kHeader + vms::kSlot + 26] = 0xff;
    CHECK(vms::readPack(damaged, out) == -1 && out.empty());
    CHECK(vms::readPack(std::vector<uint8_t>(40000, 0), out) == -1);
    {   // Puzzle Edit slot files (CHU_CHU__Enn): synthetic round trip, then the file the original wrote in Flycast when present (local only)
        VmsPuzzle p; p.tiles[0] = 9; p.tiles[5] = 1; p.walls[3] = 1; p.arrows.push_back({2, 3, 1}); p.title = "AB";
        const auto f = vms::writeEditFile(p, 7); CHECK(f.size() == vms::kEditFileSize); CHECK(!memcmp(f.data(), "CHU_CHU__E07    CHUCHU!/PZ EDIT ", 32));
        CHECK(f[0x48] == 0x7c && f[0x49] == 3); CHECK(!memcmp(f.data() + vms::kHeader + 491, "AB                  ", 20) && f[vms::kHeader + 511] == 0);
        VmsPuzzle q; CHECK(vms::readEditFile(f, q) == 7); CHECK(q.tiles[0] == 9 && q.tiles[5] == 1 && q.walls[3] == 1 && q.arrows.size() == 1 && q.arrows[0].dir == 1 && q.title.substr(0, 2) == "AB");
        CHECK(vms::writeEditFile(p, 0).empty() && vms::writeEditFile(p, 26).empty());
        std::vector<uint8_t> bad = f; bad[vms::kHeader + 100] ^= 1; CHECK(vms::readEditFile(bad, q) == 0);
        std::vector<uint8_t> d; const char* real = argc > 2 ? argv[2] : "../local/kbcap/E01.bin";
        if (load(real, d)) {
            VmsPuzzle r; CHECK(vms::readEditFile(d, r) == 1);
            const auto w = vms::writeEditFile(r, 1, d.data() + 0x60, d.data() + 0x80);
            CHECK(!memcmp(w.data(), d.data(), 0x46) && !memcmp(w.data() + 0x48, d.data() + 0x48, vms::kHeader - 0x48));   // header except the CRC (the original's CRC covers RAM left after byte 512)
            CHECK(!memcmp(w.data() + vms::kHeader, d.data() + vms::kHeader, 512));
            printf("%s: original E01 read, header and board identical\n", real);
        } else printf("%s: not found, skipped\n", real);
    }
    {   // DLC character skin .VMS scanner (GBIX+PVRT after 0x200 header)
        std::vector<uint8_t> syn(0x280 + 32 + 32 * 32 * 2, 0);
        const size_t o = 0x280;
        memcpy(&syn[o], "GBIX", 4); syn[o + 8] = 0x22; syn[o + 9] = 0x6f;
        memcpy(&syn[o + 16], "PVRT", 4); syn[o + 20] = (uint8_t)((8 + 32 * 32 * 2) & 0xff); syn[o + 21] = (uint8_t)((8 + 32 * 32 * 2) >> 8); syn[o + 24] = 2; syn[o + 25] = 1;
        syn[o + 28] = 32; syn[o + 30] = 32;
        // Pixel (0, 0) -> twiddle 0: ARGB4444 0xF123 -> RGBA (0x11, 0x22, 0x33, 0xFF)
        syn[o + 32] = 0x23; syn[o + 33] = 0xF1;
        const auto skins = vms::listSkinTextures(syn);
        CHECK(skins.size() == 1 && skins[0].gbix == 0x6f22u && skins[0].width == 32 && skins[0].height == 32);
        std::vector<uint8_t> rgba;
        CHECK(vms::decodeSkinTextureRgba(syn, skins[0], rgba) && rgba.size() == 32 * 32 * 4);
        CHECK(rgba[0] == 0x11 && rgba[1] == 0x22 && rgba[2] == 0x33 && rgba[3] == 0xff);
        std::vector<uint8_t> dlc;
        if (load("../local/cache/assets/dlc/Cartoony.VMS", dlc)) {
            const auto cartoony = vms::listSkinTextures(dlc);
            CHECK(cartoony.size() == 8 && cartoony[0].gbix == 0x6f22u && cartoony[7].gbix == 0x6f68u);
            for (const auto& tex : cartoony) CHECK(vms::decodeSkinTextureRgba(dlc, tex, rgba) && rgba.size() == 32 * 32 * 4);
        }
    }
    printf("vms test: %s\n", fails ? "FAILED" : "ok"); return fails;
}
