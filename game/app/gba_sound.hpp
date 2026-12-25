// The GBA version's own tunes and sounds, played from the player's ROM: gba/sound.bin is the ROM's sound data (tools/export_gba_sound.py).
// The sequencer, the 8-channel mixer (10512 Hz, 176 samples a frame, 8 bits) and the four tone channels follow the ROM's driver (0x08023ca8-0x08025c40)
// and tools/oracle/gba_sound_check.py compares every frame of every song with the original code.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace gbasound {
constexpr uint32_t kBase = 0x08028a00;   // the first address in sound.bin
constexpr uint32_t kClock = 0x08028ba0, kKeys = 0x08028abc, kSteps = 0x08028b70, kToneKeys = 0x08028bea, kToneSteps = 0x08028c6e, kNoise = 0x08028c86, kWaveVolume = 0x08028cc2, kPlayers = 0x08029828, kSongs = 0x08029858;
constexpr int kSongCount = 83, kFrameSamples = 176, kPcmFreq = 10512, kDivFreq = 798;
constexpr double kCyclesPerSecond = 16777216.0, kCyclesPerFrame = 280896.0;

struct Bank {
    std::vector<uint8_t> data;
    bool load(const std::string& path) {
        data.clear();
        FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
        fseek(f, 0, SEEK_END); const long n = ftell(f); fseek(f, 0, SEEK_SET);
        data.resize(n > 0 ? n : 0); const bool ok = !data.empty() && fread(data.data(), 1, data.size(), f) == data.size(); fclose(f);
        if (!ok || data.size() < 0x1200) data.clear();
        return !data.empty();
    }
    uint8_t u8(uint32_t a) const { a -= kBase; return a < data.size() ? data[a] : 0; }
    uint16_t u16(uint32_t a) const { return uint16_t(u8(a) | u8(a + 1) << 8); }
    uint32_t u32(uint32_t a) const { return u16(a) | uint32_t(u16(a + 2)) << 16; }
    uint32_t song(int n) const { return n >= 0 && n < kSongCount ? u32(kSongs + 8 * n) : 0; }
    int tracks(int n) const { return song(n) ? u8(song(n)) : 0; }
};

struct Voice { uint8_t type = 1, key = 0, length = 0, pan = 0; uint32_t wave = 0; uint8_t attack = 0, decay = 0, sustain = 0, release = 0; };

struct Track {
    bool exists = false; uint8_t flags = 0, wait = 0, pattern = 0, repeat = 0, gate = 0, key = 0, velocity = 0, running = 0;
    int8_t keyM = 0; uint8_t pitM = 0; int8_t keyShift = 0, keyShiftX = 0, tune = 0; uint8_t pitX = 0; int8_t bend = 0; uint8_t bendRange = 0, volMR = 0, volML = 0, vol = 0, volX = 0;
    int8_t pan = 0, panX = 0, modM = 0; uint8_t mod = 0, modT = 0, lfoSpeed = 0, lfoSpeedC = 0, lfoDelay = 0, lfoDelayC = 0, priority = 0, echoVolume = 0, echoLength = 0;   // this early driver has no command that sets the echo
    Voice tone; uint32_t ptr = 0, stack[3] = {}; std::vector<int> chans;   // newest first, as the driver's list
    int loops = 0, firstLoop = -1, secondLoop = -1;
};

struct Chan {
    uint8_t status = 0, type = 0, right = 0, left = 0, attack = 0, decay = 0, sustain = 0, release = 0, key = 0, ev = 0, evR = 0, evL = 0, echoVolume = 0, echoLength = 0, gate = 0, midiKey = 0, velocity = 0, priority = 0;
    uint32_t count = 0, fw = 0, freq = 0, wave = 0, pos = 0; int track = -1;
    uint8_t goal = 0, counter = 0, sustainGoal = 0, n4 = 0, pan = 0, panMask = 0, modify = 0, length = 0, sweep = 0; uint32_t currentWave = 0;   // tone channels only
};

// The four tone channels of the hardware, driven by register writes.
struct Tones {
    uint8_t r[0x40] = {}, wave[16] = {}; double cycle = 0;
    struct Ch { bool on = false; int vol = 0, envTimer = 0, length = 0, phase = 0; double left = 0; uint16_t lfsr = 0x7fff; int sweepTimer = 0, shadow = 0; bool sweepOn = false; } c[4];
    int nextStep = 0; double stepLeft = 32768;
    int freq(int i) const { static const int lo[3] = {0x04, 0x0c, 0x14}; return r[lo[i]] | (r[lo[i] + 1] & 7) << 8; }
    void write(uint32_t reg, uint8_t v) {   // reg: 0x60..0x81
        const int o = reg - 0x60; if (o < 0 || o >= 0x40) return;
        r[o] = v;
        const int e[4] = {0x03, 0x09, 0x13, 0x19};
        for (int i : {0, 1, 3}) if (o == e[i] && !(v & 0xf8)) c[i].on = false;   // its converter is off
        if (o == 0x10 && !(v & 0x80)) c[2].on = false;
        const int lengthAt[4] = {0x02, 0x08, 0x12, 0x18}, start[4] = {0x05, 0x0d, 0x15, 0x1d};
        for (int i = 0; i < 4; ++i) {
            if (o == lengthAt[i]) c[i].length = i == 2 ? 256 - v : 64 - (v & 63);
            if (o != start[i] || !(v & 0x80)) continue;
            Ch& h = c[i]; if (h.length == 0) h.length = i == 2 ? 256 : 64;
            if (i == 2) { h.on = r[0x10] & 0x80; h.phase = 0; h.left = period(i); continue; }
            h.on = (r[e[i]] & 0xf8) != 0; h.vol = r[e[i]] >> 4; h.envTimer = r[e[i]] & 7; if (h.left <= 0) h.left = period(i);
            if (i == 3) h.lfsr = 0x7fff;
            if (i == 0) { h.shadow = freq(0); const int p = r[0] >> 4 & 7; h.sweepTimer = p ? p : 8; h.sweepOn = p || (r[0] & 7); if ((r[0] & 7) && swept() > 2047) h.on = false; }
        }
    }
    int swept() const { const int d = c[0].shadow >> (r[0] & 7); return r[0] & 8 ? c[0].shadow - d : c[0].shadow + d; }
    double period(int i) const {
        if (i < 2) return (2048 - freq(i)) * 16.0;
        if (i == 2) return (2048 - freq(2)) * 8.0;
        const int d = r[0x1c] & 7; return (d ? d * 16 : 8) * 4.0 * (2 << (r[0x1c] >> 4)) ;
    }
    void step() {   // the 512 Hz sequencer: lengths at 256, sweep at 128, envelopes at 64
        const int s = nextStep; nextStep = (nextStep + 1) & 7;
        if (!(s & 1)) { const int st[4] = {0x05, 0x0d, 0x15, 0x1d}; for (int i = 0; i < 4; ++i) if ((r[st[i]] & 0x40) && c[i].length > 0 && --c[i].length == 0) c[i].on = false; }
        if ((s == 2 || s == 6) && c[0].sweepOn && --c[0].sweepTimer <= 0) {
            const int p = r[0] >> 4 & 7; c[0].sweepTimer = p ? p : 8;
            if (p) { const int f = swept(); if (f > 2047) c[0].on = false; else if (r[0] & 7) { c[0].shadow = f; r[4] = uint8_t(f); r[5] = uint8_t((r[5] & ~7) | f >> 8); if (swept() > 2047) c[0].on = false; } }
        }
        if (s == 7) { const int e[4] = {0x03, 0x09, 0, 0x19}; for (int i : {0, 1, 3}) { const int p = r[e[i]] & 7; if (!p || --c[i].envTimer > 0) continue; c[i].envTimer = p; c[i].vol = std::clamp(c[i].vol + (r[e[i]] & 8 ? 1 : -1), 0, 15); } }
    }
    double level(int i) const {   // -1..1
        const Ch& h = c[i];
        if (i < 2) { static const uint8_t duty[4] = {0x01, 0x81, 0x87, 0x7e}; return (duty[r[i ? 0x08 : 0x02] >> 6] >> h.phase & 1 ? h.vol : -h.vol) / 15.0; }
        if (i == 3) return (h.lfsr & 1 ? -h.vol : h.vol) / 15.0;
        const int b = wave[h.phase >> 1], v = h.phase & 1 ? b & 15 : b >> 4, sel = r[0x13] >> 5; const double g = sel & 4 ? .75 : (sel & 3) == 0 ? 0 : 1.0 / (1 << ((sel & 3) - 1));
        return (v * 2 - 15) / 15.0 * g;
    }
    void advance(int i) { Ch& h = c[i]; if (i < 2) h.phase = (h.phase + 1) & 7; else if (i == 2) h.phase = (h.phase + 1) & 31; else { const int x = (h.lfsr ^ h.lfsr >> 1) & 1; h.lfsr = uint16_t(h.lfsr >> 1 | x << 14); if (r[0x1c] & 8) h.lfsr = uint16_t((h.lfsr & ~0x40) | x << 6); } h.left = std::max(8.0, period(i)); }
    void render(double cycles, double& L, double& R) {   // the average over this many cycles, one channel at full volume = 1/4
        double sumL = 0, sumR = 0;
        for (double left = cycles; left > 0;) {
            const double span = std::min(left, stepLeft);
            for (int i = 0; i < 4; ++i) {
                if (!c[i].on) continue;
                double area = 0, t = span;
                while (t > 0) { const double d = std::min(t, c[i].left); area += level(i) * d; c[i].left -= d; t -= d; if (c[i].left <= 0) advance(i); }
                if (r[0x21] >> i & 1) sumR += area;
                if (r[0x21] >> (4 + i) & 1) sumL += area;
            }
            left -= span; stepLeft -= span; if (stepLeft <= 0) { step(); stepLeft = 32768; }
        }
        L = sumL / cycles / 4; R = sumR / cycles / 4;
    }
};

// What the ROM's BGM Test and SE Test play, in their order (0x08028970, 0x08028982); 8 stands for its last-seconds battle tune, 0xff there.
inline constexpr uint8_t kTuneTest[18] = {1, 2, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 19, 20, 21, 22, 23};
inline constexpr uint8_t kSoundTest[44] = {3, 4, 5, 6, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 76, 77, 78, 79, 80, 69, 81, 70, 82, 74, 75};
// The tunes: everything the BGM Test lists.
inline bool isTune(int song) { return song == 1 || song == 2 || song == 7 || (song >= 9 && song <= 17) || (song >= 19 && song <= 23); }

struct Player {
    const Bank& b; Track t[16]; Chan ch[8], cg[4]; Tones tones; int8_t pcm[2][kFrameSamples] = {};   // [0] right, [1] left
    int trackCount = 0, frame = 0, tempoD = 150, tempoI = 150, tempoU = 0x100, tempoC = 0, c15 = 0; uint8_t songPriority = 0; uint32_t voices = 0; bool playing = false, unknown = false;
    explicit Player(const Bank& bank) : b(bank) { static const uint8_t mask[4] = {0x11, 0x22, 0x44, 0x88}; for (int i = 0; i < 4; ++i) { cg[i].panMask = mask[i]; cg[i].type = uint8_t(i + 1); } }
    bool start(int song) {
        const uint32_t h = b.song(song); if (!h || !b.u8(h)) return false;
        trackCount = std::min<int>(b.u8(h), 16); tempoI = tempoD * tempoU >> 8; songPriority = b.u8(h + 2); voices = b.u32(h + 4);
        for (int i = 0; i < trackCount; ++i) { t[i] = Track{}; t[i].exists = true; t[i].flags = 0xc0; t[i].ptr = b.u32(h + 8 + 4 * i); }
        return playing = true;
    }
    Chan& chan(int id) { return id < 8 ? ch[id] : cg[id - 8]; }
    void unlink(int id) { Chan& c = chan(id); if (c.track >= 0) { auto& l = t[c.track].chans; l.erase(std::remove(l.begin(), l.end(), id), l.end()); } c.track = -1; }
    uint32_t toneFreq(uint32_t wave, int key, uint8_t fine) const {   // 0x08023ca8's callers: MidiKeyToFreq
        uint32_t f = uint32_t(fine) << 24; if (key > 178) { key = 178; f = 255u << 24; }
        auto at = [&](int k) { const uint8_t v = b.u8(kKeys + k); return b.u32(kSteps + 4 * (v & 15)) >> (v >> 4); };
        const uint32_t v1 = at(key), v2 = at(key + 1); const uint32_t s = v1 + uint32_t(uint64_t(v2 - v1) * f >> 32);
        return uint32_t(uint64_t(b.u32(wave + 4)) * s >> 32);
    }
    uint32_t cgbFreq(int type, int key, uint8_t fine) const {
        if (type == 4) { key = key <= 20 ? 0 : std::min(key - 21, 59); return b.u8(kNoise + key); }
        if (key <= 35) { fine = 0; key = 0; } else { key -= 36; if (key > 130) { key = 130; fine = 255; } }
        auto at = [&](int k) { const uint8_t v = b.u8(kToneKeys + k); return int16_t(b.u16(kToneSteps + 2 * (v & 15))) >> (v >> 4); };
        const int v1 = at(key), v2 = at(key + 1); return uint32_t(v1 + (fine * (v2 - v1) >> 8) + 2048);
    }
    static void clearMod(Track& k) { k.lfoSpeedC = 0; k.modM = 0; k.flags |= k.modT ? 3 : 0xc; }
    static void volumePitch(Track& k) {
        if (k.flags & 1) {
            int x = k.vol * k.volX >> 5; if (k.modT == 1) x = x * (k.modM + 128) >> 7;
            int y = 2 * k.pan + k.panX; if (k.modT == 2) y += k.modM;
            y = std::clamp(y, -128, 127); k.volMR = uint8_t((y + 128) * x >> 8); k.volML = uint8_t((127 - y) * x >> 8);
        }
        if (k.flags & 4) { int x = (k.tune + k.bend * k.bendRange) * 4 + (k.keyShift << 8) + (k.keyShiftX << 8) + k.pitX; if (!k.modT) x += 16 * k.modM; k.keyM = int8_t(x >> 8); k.pitM = uint8_t(x); }
        k.flags &= ~5;
    }
    static void chanVolume(Chan& c, const Track& k) { c.right = uint8_t(c.velocity * k.volMR >> 7); c.left = uint8_t(c.velocity * k.volML >> 7); }
    Voice voice(uint32_t a) const { Voice v; v.type = b.u8(a); v.key = b.u8(a + 1); v.length = b.u8(a + 2); v.pan = b.u8(a + 3); v.wave = b.u32(a + 4); v.attack = b.u8(a + 8); v.decay = b.u8(a + 9); v.sustain = b.u8(a + 10); v.release = b.u8(a + 11); return v; }
    void note(int ti, int code) {
        Track& k = t[ti]; k.gate = b.u8(kClock + code);
        if (b.u8(k.ptr) < 0x80) { k.key = b.u8(k.ptr++); if (b.u8(k.ptr) < 0x80) { k.velocity = b.u8(k.ptr++); if (b.u8(k.ptr) < 0x80) k.gate = uint8_t(k.gate + b.u8(k.ptr++)); } }
        Voice v = k.tone; int key = k.key;
        if (v.type & 0xc0) {
            int i = key; if (v.type & 0x40) i = b.u8((uint32_t(v.attack) | v.decay << 8 | v.sustain << 16 | uint32_t(v.release) << 24) + key);
            const bool drums = v.type & 0x80; v = voice(v.wave + 12 * i); if (v.type & 0xc0) return;
            if (drums) { if (v.pan & 0x80) { k.panX = int8_t((v.pan - 0xc0) * 2); k.flags |= 3; } key = v.key; }
        }
        const int priority = std::min(255, songPriority + k.priority), type = v.type & 7; int id = -1;
        if (type) {
            id = 7 + type; const Chan& c = chan(id); if (id > 11) return;
            if ((c.status & 0xc7) && !(c.status & 0x40)) { if (c.priority > priority) return; if (c.priority == priority && c.track >= 0 && c.track < ti) return; }
        } else {
            int bestPriority = priority, bestTrack = ti; bool releasing = false;
            for (int i = 0; i < 8; ++i) {
                const Chan& c = ch[i]; if (!(c.status & 0xc7)) { id = i; break; }
                if (c.status & 0x40) { if (!releasing) { releasing = true; bestPriority = c.priority; bestTrack = c.track; id = i; continue; } } else if (releasing) continue;
                if (c.priority < bestPriority) { bestPriority = c.priority; bestTrack = c.track; id = i; }
                else if (c.priority == bestPriority) { if (c.track > bestTrack) { bestTrack = c.track; id = i; } else if (c.track == bestTrack) id = i; }
            }
            if (id < 0) return;
        }
        Chan& c = chan(id); unlink(id); k.chans.insert(k.chans.begin(), id); c.track = ti;
        k.lfoDelayC = k.lfoDelay; if (k.lfoDelay) clearMod(k);
        volumePitch(k);
        c.gate = k.gate; c.midiKey = k.key; c.velocity = k.velocity; c.priority = uint8_t(priority); c.key = uint8_t(key);
        c.type = v.type; c.wave = v.wave; c.attack = v.attack; c.decay = v.decay; c.sustain = v.sustain; c.release = v.release; c.echoVolume = k.echoVolume; c.echoLength = k.echoLength;
        chanVolume(c, k); const int pitched = std::max(0, c.key + k.keyM);
        if (type) { c.length = v.length; c.sweep = (v.pan & 0x80) || !(v.pan & 0x70) ? 8 : v.pan; c.freq = cgbFreq(type, pitched, k.pitM); }
        else c.freq = toneFreq(c.wave, pitched, k.pitM);
        c.status = 0x80; k.flags &= 0xf0;
    }
    void command(int ti, int cmd) {
        Track& k = t[ti]; const auto arg = [&] { return b.u8(k.ptr++); };
        switch (cmd) {
        case 0xb1: for (int id : std::vector<int>(k.chans)) { Chan& c = chan(id); if (c.status & 0xc7) c.status |= 0x40; unlink(id); } k.exists = false; k.flags = 0; break;
        case 0xb2: k.ptr = b.u32(k.ptr); if (++k.loops == 1) k.firstLoop = frame; else if (k.loops == 2) k.secondLoop = frame; break;
        case 0xb3: if (k.pattern < 3) { k.stack[k.pattern++] = k.ptr + 4; k.ptr = b.u32(k.ptr); } else { k.exists = false; k.flags = 0; } break;
        case 0xb4: if (k.pattern) k.ptr = k.stack[--k.pattern]; break;
        case 0xb5: { const int n = b.u8(k.ptr); if (!n) { k.ptr = b.u32(k.ptr + 1); break; } if (++k.repeat < n) k.ptr = b.u32(k.ptr + 1); else { k.repeat = 0; k.ptr += 5; } break; }
        case 0xba: k.priority = arg(); break;
        case 0xbb: tempoD = arg() * 2; tempoI = tempoD * tempoU >> 8; break;
        case 0xbc: k.keyShift = int8_t(arg()); k.flags |= 0xc; break;
        case 0xbd: k.tone = voice(voices + 12 * arg()); break;
        case 0xbe: k.vol = arg(); k.flags |= 3; break;
        case 0xbf: k.pan = int8_t(arg() - 0x40); k.flags |= 3; break;
        case 0xc0: k.bend = int8_t(arg() - 0x40); k.flags |= 0xc; break;
        case 0xc1: k.bendRange = arg(); k.flags |= 0xc; break;
        case 0xc2: k.lfoSpeed = arg(); if (!k.lfoSpeed) clearMod(k); break;
        case 0xc3: k.lfoDelay = arg(); break;
        case 0xc4: k.mod = arg(); if (!k.mod) clearMod(k); break;
        case 0xc5: { const uint8_t v = arg(); if (v != k.modT) { k.modT = v; k.flags |= 0xf; } break; }
        case 0xc8: k.tune = int8_t(arg() - 0x40); k.flags |= 0xc; break;
        case 0xce: { if (b.u8(k.ptr) < 0x80) k.key = arg(); for (int id : k.chans) { Chan& c = chan(id); if ((c.status & 0x83) && !(c.status & 0x40) && c.midiKey == k.key) { c.status |= 0x40; break; } } break; }
        default: unknown = true;
        }
    }
    void tick() {
        bool any = false;
        for (int i = 0; i < trackCount; ++i) {
            Track& k = t[i]; if (!(k.flags & 0x80)) continue;
            any = true;
            for (int id : std::vector<int>(k.chans)) { Chan& c = chan(id); if (!(c.status & 0xc7)) unlink(id); else if (c.gate && --c.gate == 0) c.status |= 0x40; }
            if (k.flags & 0x40) { const uint32_t p = k.ptr; auto l = k.chans; k = Track{}; k.exists = true; k.ptr = p; k.chans = l; k.flags = 0x80; k.bendRange = 2; k.volX = 0x40; k.lfoSpeed = 0x16; k.tone.type = 1; }
            while (!k.wait) {
                int cmd = b.u8(k.ptr); if (cmd < 0x80) cmd = k.running; else { ++k.ptr; if (cmd >= 0xbd) k.running = uint8_t(cmd); }
                if (cmd >= 0xcf) note(i, cmd - 0xcf);
                else if (cmd > 0xb0) { command(i, cmd); if (!k.flags) break; if (unknown) { k.flags = 0; break; } }
                else k.wait = b.u8(kClock + cmd - 0x80);
            }
            if (!k.flags) continue;
            --k.wait;
            if (!k.lfoSpeed || !k.mod) continue;
            if (k.lfoDelayC) { --k.lfoDelayC; continue; }
            k.lfoSpeedC = uint8_t(k.lfoSpeedC + k.lfoSpeed); const int s = k.lfoSpeedC, w = int8_t(s - 0x40) >= 0 ? 0x80 - s : int8_t(s), m = k.mod * w >> 6;
            if (uint8_t(m) != uint8_t(k.modM)) { k.modM = int8_t(m); k.flags |= k.modT ? 3 : 0xc; }
        }
        if (!any) playing = false;
    }
    void sequence() {
        if (!playing) return;
        for (tempoC += tempoI; tempoC >= 150; tempoC -= 150) tick();
        for (int i = 0; i < trackCount; ++i) {
            Track& k = t[i]; if (!(k.flags & 0x80) || !(k.flags & 0xf)) continue;
            volumePitchAll(k);
        }
    }
    void volumePitchAll(Track& k) {
        const uint8_t f = k.flags; volumePitch(k);
        for (int id : std::vector<int>(k.chans)) {
            Chan& c = chan(id); if (!(c.status & 0xc7)) { unlink(id); continue; }
            const int type = c.type & 7;
            if (f & 3) { chanVolume(c, k); if (type) c.modify |= 1; }
            if (f & 0xc) { const int key = std::max(0, c.key + k.keyM); if (type) { c.freq = cgbFreq(type, key, k.pitM); c.modify |= 2; } else c.freq = toneFreq(c.wave, key, k.pitM); }
        }
        k.flags &= 0xf0;
    }
    static void toneVolume(Chan& c) {   // 0x080252e0
        const int r = c.right, l = c.left; bool one = false;
        if (r >= l) { if (r / 2 >= l) { c.pan = 0x0f; one = true; } } else if (l / 2 >= r) { c.pan = 0xf0; one = true; }
        c.goal = uint8_t((r + l) >> 4); if (!one) c.pan = 0xff; else if (c.goal > 15) c.goal = 15;
        c.sustainGoal = uint8_t((c.goal * c.sustain + 15) >> 4); c.pan &= c.panMask;
    }
    void toneChannels() {   // 0x08025348
        static const uint8_t n0[4] = {0x60, 0x61, 0x70, 0x71}, n1[4] = {0x62, 0x68, 0x72, 0x78}, n2[4] = {0x63, 0x69, 0x73, 0x79}, n3[4] = {0x64, 0x6c, 0x74, 0x7c}, n4[4] = {0x65, 0x6d, 0x75, 0x7d};
        c15 = c15 ? c15 - 1 : 14;
        for (int i = 0; i < 4; ++i) {
            Chan& c = cg[i]; if (!(c.status & 0xc7)) continue;
            int extra = c15; const auto put = [&](uint8_t reg, int v) { tones.write(reg, uint8_t(v)); }; const auto get = [&](uint8_t reg) { return tones.r[reg - 0x60]; };
            const auto off = [&] { if (i == 2) put(0x70, 0); else { put(n2[i], 8); put(n4[i], 0x80); } c.status = 0; c.modify = 0; };
            enum { Repeat, Step, Complete, Echo, DecayStart, SustainStart, Off } go = Repeat;
            if (c.status & 0x80) {
                if (c.status & 0x40) { off(); continue; }
                c.status = 3; c.modify = 3; toneVolume(c);
                if (i == 2) { if (c.wave != c.currentWave) { put(0x70, 0x40); for (int j = 0; j < 16; ++j) tones.wave[j] = b.u8(c.wave + j); c.currentWave = c.wave; } put(0x70, 0); put(0x72, c.length); c.n4 = c.length ? 0xc0 : 0x80; }
                else { if (i == 0) put(0x60, c.sweep); if (i < 2) put(n1[i], (c.wave << 6) + c.length); else { put(n1[i], c.length); put(n3[i], c.wave << 3); } put(n2[i], c.attack + 8); c.n4 = c.length ? 0x40 : 0; }
                c.counter = c.attack; if (c.attack) { c.ev = 0; go = Step; } else go = DecayStart;
            } else if (c.status & 4) { if (int8_t(--c.echoLength) <= 0) { off(); continue; } go = Complete; }
            else if ((c.status & 0x40) && (c.status & 3)) { c.status &= 0xfc; c.counter = c.release; if (c.release) { c.modify |= 1; if (i != 2) put(n2[i], c.release); go = Step; } else go = Echo; }
            for (bool done = false; !done;) switch (go) {
            case Repeat:
                if (c.counter) { go = Step; break; }
                if (i == 2) c.modify |= 1;
                toneVolume(c); go = Step;
                switch (c.status & 3) {
                case 0: if (int8_t(--c.ev) <= 0) go = Echo; else c.counter = c.release; break;
                case 1: c.ev = c.sustainGoal; c.counter = 7; break;
                case 2: if (int8_t(--c.ev) <= int8_t(c.sustainGoal)) go = SustainStart; else c.counter = c.decay; break;
                default: if (++c.ev >= c.goal) go = DecayStart; else c.counter = c.attack;
                } break;
            case DecayStart: --c.status; c.counter = c.decay; if (!c.decay) { go = SustainStart; break; } c.modify |= 1; c.ev = c.goal; if (i != 2) put(n2[i], c.decay); go = Step; break;
            case SustainStart: if (!c.sustain) { c.status &= 0xfc; go = Echo; break; } --c.status; c.modify |= 1; if (i != 2) put(n2[i], 8); c.ev = c.sustainGoal; c.counter = 7; go = Step; break;
            case Echo: c.ev = uint8_t((c.goal * c.echoVolume + 255) >> 8); if (!c.ev) { go = Off; break; } c.status |= 4; c.modify |= 1; go = Complete; break;
            case Step: --c.counter; if (extra == 0) { extra = -1; go = Repeat; } else go = Complete; break;
            case Off: case Complete: done = true; break;
            }
            if (go == Off) { off(); continue; }
            if (c.modify & 2) {
                if (i < 3 && (c.type & 8)) c.freq = (c.freq + 1) & 0x7fe;   // SOUNDBIAS holds 0x42 in this game
                put(n3[i], i == 3 ? (get(n3[i]) & 8) | int(c.freq) : int(c.freq)); c.n4 = uint8_t((c.freq >> 8 & 0xff) + (c.n4 & 0xc0)); put(n4[i], c.n4);
            }
            if (c.modify & 1) {
                put(0x81, (get(0x81) & ~c.panMask) | c.pan);
                if (i == 2) { put(0x73, b.u8(kWaveVolume + c.ev)); if (c.n4 & 0x80) { put(0x70, 0x80); put(0x75, c.n4); c.n4 &= 0x7f; } }
                else { put(n2[i], (get(n2[i]) & 15) + (c.ev << 4)); put(n4[i], c.n4 | 0x80); }
            }
            c.modify = 0;
        }
    }
    void mix() {   // 0x08023dc0 on, run from the GBA's fast memory
        std::memset(pcm, 0, sizeof pcm);
        for (Chan& c : ch) {
            if (!(c.status & 0xc7)) continue;
            const uint32_t start = c.wave + 16, size = b.u32(c.wave + 12), loop = b.u32(c.wave + 8); int ev = c.ev; bool attack = false;
            if (c.status & 0x80) { if (c.status & 0x40) { c.status = 0; continue; } c.status = 3; c.pos = start; c.count = size; ev = 0; c.fw = 0; if (b.u8(c.wave + 3) & 0xc0) c.status |= 0x10; attack = true; }
            else if (c.status & 4) { if (--c.echoLength == 0) { c.status = 0; continue; } }
            else if (c.status & 0x40) { ev = ev * c.release >> 8; if (ev <= c.echoVolume) { if (!c.echoVolume) { c.status = 0; continue; } ev = c.echoVolume; c.status |= 4; } }
            else if ((c.status & 3) == 2) { ev = ev * c.decay >> 8; if (ev <= c.sustain) { ev = c.sustain; if (!ev) { if (!c.echoVolume) { c.status = 0; continue; } ev = c.echoVolume; c.status |= 4; } else --c.status; } }
            else if ((c.status & 3) == 3) attack = true;
            if (attack) { ev += c.attack; if (ev >= 255) { ev = 255; --c.status; } }
            c.ev = uint8_t(ev); ev = 16 * ev >> 4; c.evR = uint8_t(c.right * ev >> 8); c.evL = uint8_t(c.left * ev >> 8);
            const uint32_t back = (c.status & 0x10) ? size - loop : 0; const auto s8 = [&](uint32_t a) { return int(int8_t(b.u8(a))); };
            const auto out = [&](int i, int s) { pcm[0][i] = int8_t(pcm[0][i] + (s * c.evR >> 8)); pcm[1][i] = int8_t(pcm[1][i] + (s * c.evL >> 8)); };
            for (int i = 0; i < kFrameSamples; ++i) {
                if (c.type & 8) { out(i, s8(c.pos++)); if (--c.count == 0) { if (!back) { c.status = 0; break; } c.count = back; c.pos = start + loop; } continue; }
                bool ended = false;
                while (c.fw >= uint32_t(kPcmFreq)) { if (--c.count == 0) { if (!back) { ended = true; break; } c.count = back; c.pos = start + loop; } else ++c.pos; c.fw -= kPcmFreq; }
                if (ended) { c.status = 0; break; }
                const int s0 = s8(c.pos), s1 = s8(c.pos + 1); out(i, s0 + (int32_t(uint32_t((s1 - s0) * int(c.fw)) * uint32_t(kDivFreq)) >> 23)); c.fw += c.freq;
            }
        }
    }
    void step() { sequence(); toneChannels(); mix(); ++frame; }
    bool silent() const { if (playing) return false; for (const Chan& c : ch) if (c.status & 0xc7) return false; for (const Chan& c : cg) if (c.status & 0xc7) return false; return true; }
};

struct Rendered { std::vector<int16_t> pcm; size_t loopStart = 0, loopEnd = 0; bool loop = false; };
// Renders a song or a sound at 44100 Hz stereo: a tune that goes round is rendered up to the end of its second pass, which then repeats.
// gain: the volume of the whole; tempo: 0x100 = as written, as the ROM's own tempo control.
inline Rendered render(const Bank& bank, int song, float gain = 1.0f, int tempo = 0x100, int maxSeconds = 400) {
    Rendered out; Player p(bank); p.tempoU = tempo; if (!p.start(song)) return out;
    const double perSample = kCyclesPerSecond / 44100.0; double at = 0; const auto sampleAt = [&](int f) { return size_t(f * kCyclesPerFrame / perSample) * 2; };
    for (int f = 0; f < maxSeconds * 60; ++f) {
        p.step(); if (p.silent()) break;
        for (const double end = kCyclesPerFrame; at < end; at += perSample) {   // each sample is held for one 176th of a frame, as the hardware does; averaged over the output sample
            const double cell = kCyclesPerFrame / kFrameSamples; double L = 0, R = 0;
            for (double x = at, stop = at + perSample; x < stop - 1e-6;) { const int i = std::min(int(x / cell + 1e-9), kFrameSamples - 1); const double e = i == kFrameSamples - 1 ? stop : std::min(stop, (i + 1) * cell); R += p.pcm[0][i] * (e - x); L += p.pcm[1][i] * (e - x); x = e; }
            double tl, tr; p.tones.render(perSample, tl, tr);
            const auto put = [&](double wave, double tone) { out.pcm.push_back(int16_t(std::clamp((wave / perSample * 4 + tone * 512) * 64 * gain, -32768.0, 32767.0))); };
            put(L, tl); put(R, tr);
        }
        at -= kCyclesPerFrame;
        int first = -1, second = -1; bool all = p.playing;
        for (int i = 0; i < p.trackCount; ++i) { const Track& k = p.t[i]; if (!(k.flags & 0x80)) continue; if (k.secondLoop < 0) { all = false; break; } if (k.firstLoop > first) first = k.firstLoop; if (k.secondLoop > second) second = k.secondLoop; }
        if (all && second > first && first >= 0) { out.loop = true; out.loopStart = std::min(sampleAt(first), out.pcm.size()); out.loopEnd = std::min(sampleAt(second), out.pcm.size()); return out; }
    }
    out.loopEnd = out.pcm.size(); return out;
}
}   // namespace gbasound
