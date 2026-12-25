// "Pack for another device": the finished game data of this computer in one file, for phones and tablets on which setup itself takes long. The Android app's first screen takes it (PackImport.java).
// The file is an ordinary ZIP: pack.json first, then assets/... Saves and settings stay out, and so do unpacked archives that only setup's own tools read (tools/extract_all.py needed()) and
// manifest.json, which names folders on this computer. tools/test_pack.py checks both lists against setup's.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace ccr::pack {
constexpr const char* kFileName = "ChuChuRocket.ccrpack";

struct Crc { uint32_t t[256]; constexpr Crc() : t{} { for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320u ^ c >> 1 : c >> 1; t[i] = c; } } };
inline uint32_t crc32(const uint8_t* p, size_t n) { static constexpr Crc table; uint32_t c = ~0u; while (n--) c = table.t[(c ^ *p++) & 255] ^ c >> 8; return ~c; }

// Deflate (RFC 1951) with the fixed code: one look back per position is enough for pictures with large even areas, and quick.
class Deflate {
    std::vector<uint8_t>& out; uint64_t bits = 0; int count = 0;
    void put(uint32_t v, int n) { bits |= (uint64_t)v << count; count += n; while (count >= 8) { out.push_back((uint8_t)bits); bits >>= 8; count -= 8; } }
    static uint32_t reversed(uint32_t v, int n) { uint32_t r = 0; while (n--) { r = r << 1 | (v & 1); v >>= 1; } return r; }
    struct Code { uint16_t v; uint8_t n; };
    struct Tables {
        Code symbol[288]; uint8_t lengthCode[259]; uint16_t lengthBase[29]; uint8_t lengthExtra[29]; uint16_t distBase[30]; uint8_t distExtra[30]; uint8_t distCode[512], dist5[30];
        Tables() {
            for (int i = 0; i < 288; ++i) { const int n = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; symbol[i] = {(uint16_t)reversed(i < 144 ? 0x30 + i : i < 256 ? 0x190 + i - 144 : i < 280 ? i - 256 : 0xc0 + i - 280, n), (uint8_t)n}; }
            int at = 3; for (int c = 0; c < 28; ++c) { lengthExtra[c] = (uint8_t)(c < 8 ? 0 : c / 4 - 1); lengthBase[c] = (uint16_t)at; for (int k = 0; k < 1 << lengthExtra[c] && at < 259; ++k) lengthCode[at++] = (uint8_t)c; }
            lengthBase[28] = 258; lengthExtra[28] = 0; lengthCode[258] = 28;
            at = 1; for (int c = 0; c < 30; ++c) { distExtra[c] = (uint8_t)(c < 4 ? 0 : c / 2 - 1); distBase[c] = (uint16_t)at; dist5[c] = (uint8_t)reversed(c, 5); at += 1 << distExtra[c]; }
            for (int d = 1; d <= 256; ++d) distCode[d - 1] = find(d);
            for (int k = 0; k < 256; ++k) distCode[256 + k] = find((k << 7) + 1);       // distances above 256 share a code within each 128
        }
        uint8_t find(int d) const { int c = 29; while (distBase[c] > d) --c; return (uint8_t)c; }
    };
public:
    explicit Deflate(std::vector<uint8_t>& o) : out(o) {}
    void run(const uint8_t* p, size_t n) {
        static const Tables t; static constexpr size_t kWindow = 32768; std::vector<uint32_t> last(1 << 15, UINT32_MAX);
        put(1, 1); put(1, 2);                                                                  // one block, fixed code
        const auto word = [&](size_t i) { uint32_t w; memcpy(&w, p + i, 4); return w; };
        for (size_t i = 0; i < n;) {
            size_t length = 0, distance = 0;
            if (i + 4 <= n) {
                const uint32_t w = word(i); uint32_t& slot = last[w * 2654435761u >> 17]; const size_t before = slot; slot = (uint32_t)i;
                if (before != UINT32_MAX && i - before <= kWindow && word(before) == w) { const size_t most = std::min<size_t>(258, n - i); length = 4; while (length < most && p[before + length] == p[i + length]) ++length; distance = i - before; }
            }
            if (!length) { const Code c = t.symbol[p[i++]]; put(c.v, c.n); continue; }
            const int lc = t.lengthCode[length], dc = t.distCode[distance <= 256 ? distance - 1 : 256 + ((distance - 1) >> 7)]; const Code c = t.symbol[257 + lc];
            put(c.v, c.n); put((uint32_t)length - t.lengthBase[lc], t.lengthExtra[lc]); put(t.dist5[dc], 5); put((uint32_t)distance - t.distBase[dc], t.distExtra[dc]);
            const size_t stop = i + length; if (stop + 4 <= n && length > 8) last[word(stop - 2) * 2654435761u >> 17] = (uint32_t)(stop - 2);
            i = stop;
        }
        put(t.symbol[256].v, t.symbol[256].n); if (count) put(0, 8 - count);
    }
};

inline bool isSave(const std::string& name) {   // name inside assets, with '/'
    static const char* const files[] = {"progress.bin", "extra_clears.bin", "challenge.bin", "challenge_gba.bin", "options.bin", "online.txt", "settings.ini", "controls.ini", "gba_char_slot0.bin", "gba_char_slot1.bin", "gba_char_slot2.bin", "gba_char_slot3.bin", "gba_char_slot4.bin", "gba_char_slot5.bin", "gba_char_slot6.bin", "gba_char_slot7.bin"};
    static const char* const folders[] = {"imports", "puzzle_edit", "gba_stages", "logs"};
    for (const char* f : files) if (name == f) return true;
    for (const char* f : folders) if (name == f || name.rfind(std::string(f) + "/", 0) == 0) return true;
    return false;
}
inline bool isWorkingFile(const std::string& name) {   // the reverse of tools/extract_all.py needed()
    std::vector<std::string> part; for (size_t at = 0;;) { const size_t to = name.find('/', at); part.push_back(name.substr(at, to - at)); if (to == std::string::npos) break; at = to + 1; }
    if (part[0] == "dreamcast" && part.size() > 1) return part[1] != "audio" && part[1] != "sfx" && part[1] != "models.bin" && name != "dreamcast/files/1ST_READ.BIN" && name != "dreamcast/files/ENGLISH/KEY_STAGE000.BIN";
    if ((part[0] == "ios" || part[0] == "android") && part.size() > 2) return part[2] != "audio_song" && part[2] != "audio_sfx" && !(part[0] == "ios" && part.size() == 4 && part[2] == "ccrpad" && (part[3] == "0872.bin" || part[3] == "0873.bin"));
    return false;
}

struct Entry { std::string name; uint32_t crc, packed, size, offset; uint16_t method; };
struct Writer {
    FILE* f; uint64_t at = 0; std::vector<Entry> entries;
    bool raw(const void* p, size_t n) { at += n; return fwrite(p, 1, n, f) == n; }
    static void number(std::vector<uint8_t>& b, uint32_t v, int n) { while (n--) { b.push_back((uint8_t)v); v >>= 8; } }
    static void common(std::vector<uint8_t>& b, const Entry& e) { number(b, 20, 2); number(b, 0x800, 2); number(b, e.method, 2); number(b, 0, 2); number(b, 0x21, 2); number(b, e.crc, 4); number(b, e.packed, 4); number(b, e.size, 4); number(b, (uint32_t)e.name.size(), 2); number(b, 0, 2); }   // 0x800: names in UTF-8; dated 1980-01-01
    bool add(const std::string& name, const std::vector<uint8_t>& data) {
        std::vector<uint8_t> small; small.reserve(data.size() / 2 + 64); Deflate(small).run(data.data(), data.size()); const bool use = small.size() < data.size();
        const std::vector<uint8_t>& body = use ? small : data; const Entry e{name, crc32(data.data(), data.size()), (uint32_t)body.size(), (uint32_t)data.size(), (uint32_t)at, (uint16_t)(use ? 8 : 0)};
        if (at + body.size() > 0xf0000000u || entries.size() >= 65000) return false;
        std::vector<uint8_t> head; number(head, 0x04034b50, 4); common(head, e); head.insert(head.end(), name.begin(), name.end()); entries.push_back(e);
        return raw(head.data(), head.size()) && raw(body.data(), body.size());
    }
    bool finish() {
        std::vector<uint8_t> b; const uint32_t start = (uint32_t)at;
        for (const Entry& e : entries) { number(b, 0x02014b50, 4); number(b, 20, 2); common(b, e); number(b, 0, 2); number(b, 0, 2); number(b, 0, 2); number(b, 0, 4); number(b, e.offset, 4); b.insert(b.end(), e.name.begin(), e.name.end()); }
        const uint32_t size = (uint32_t)b.size(); number(b, 0x06054b50, 4); number(b, 0, 4); number(b, (uint32_t)entries.size(), 2); number(b, (uint32_t)entries.size(), 2); number(b, size, 4); number(b, start, 4); number(b, 0, 2);
        return raw(b.data(), b.size());
    }
};

// Empty: the pack is complete at target. Otherwise what went wrong, and nothing is left there. progress runs from 0 to 1000.
inline std::string make(const std::string& assets, const std::string& target, std::atomic<int>& progress, const std::atomic<bool>& stop) {
    namespace fs = std::filesystem;
    const std::string part = target + ".part"; FILE* f = nullptr; std::string problem;
    try {
        std::vector<std::pair<std::string, uint64_t>> files; uint64_t total = 0, done = 0; const fs::path root(assets);
        for (fs::recursive_directory_iterator it(root), end; it != end; ++it) {
            const std::string name = it->path().lexically_relative(root).generic_string();
            if (isSave(name)) { if (it->is_directory()) it.disable_recursion_pending(); continue; }
            if (it->is_symlink() || !it->is_regular_file() || isWorkingFile(name) || name[0] == '.') continue;
            const uint64_t size = it->file_size(); if (size > 0x7fffffff) return "A file is too large: " + name;
            files.emplace_back(name, size); total += size;
        }
        if (files.empty()) return "There is no game data here.";
        std::sort(files.begin(), files.end());
        f = fopen(part.c_str(), "wb"); if (!f) return "Cannot write " + part;
        Writer w{f}; char head[160]; snprintf(head, sizeof head, "{\"ccrpack\": 1, \"files\": %zu, \"bytes\": %llu}\n", files.size(), (unsigned long long)total);
        if (!w.add("pack.json", std::vector<uint8_t>(head, head + strlen(head)))) problem = "The disk is full.";
        std::vector<uint8_t> data;
        for (const auto& [name, size] : files) {
            if (stop) problem = "Stopped.";
            if (!problem.empty()) break;
            data.resize((size_t)size); FILE* in = fopen((assets + "/" + name).c_str(), "rb"); const bool good = in && fread(data.data(), 1, data.size(), in) == data.size() && fgetc(in) == EOF; if (in) fclose(in);
            if (!good) problem = "Cannot read " + name;
            else if (!w.add("assets/" + name, data)) problem = "The disk is full.";
            done += size; progress = (int)(total ? done * 999 / total : 999);
        }
        if (problem.empty() && !w.finish()) problem = "The disk is full.";
        if (fclose(f) && problem.empty()) problem = "The disk is full.";
        f = nullptr;
        if (problem.empty()) { fs::rename(part, target); progress = 1000; }
    } catch (const std::exception& e) { problem = e.what(); }
    if (f) fclose(f);
    if (!problem.empty()) remove(part.c_str());
    return problem;
}

struct Job {   // the Settings row: makes the pack in the background
    std::thread thread; std::atomic<int> progress{0}, state{0}; std::atomic<bool> stop{false};   // state: 0 nothing yet, 1 working, 2 ready, 3 failed (problem says why)
    std::string file, problem;
    void start(const std::string& assets, const std::string& target) {
        if (state == 1) return;
        if (thread.joinable()) thread.join();
        file = target; progress = 0; stop = false; state = 1;
        try { thread = std::thread([this, assets] { problem = make(assets, file, progress, stop); state = problem.empty() ? 2 : 3; }); } catch (const std::exception& e) { problem = e.what(); state = 3; }
    }
    ~Job() { stop = true; if (thread.joinable()) thread.join(); }
};
} // namespace ccr::pack
