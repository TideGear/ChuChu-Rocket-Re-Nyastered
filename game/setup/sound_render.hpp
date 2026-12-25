// The Dreamcast sound chip's sampled voices, driven by the register writes that tools/dc_sfx_render.py works out from the disc's own sound driver.
// The same steps as tools/aica_pcm.py (SampleStream) and VoiceEngine in tools/dc_sfx_render.py, which stay the reference and are used where this program is
// missing; tools/test_sound_render.py compares both bit for bit. Setup spent more than half of its time in the Python version.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

namespace ccr::sound {

struct Unsupported : std::runtime_error { using std::runtime_error::runtime_error; };   // the Python version raises an error here too
enum EventKind : uint32_t { Write = 0, Advance = 1, StopIfSilent = 2 };
struct Event { uint32_t kind, a, size, value; };   // Write: register offset, bytes, value. Advance: play up to sample a. StopIfSilent: end here when nothing sounds
constexpr uint32_t kRamSize = 0x200000, kRegisterSize = 0x8000;
constexpr int64_t kSilence = 0x3ffLL << 16;

inline double decayMs(int i) {
    static const double t[64] = {-1, -1, 118200, 101300, 88600, 70900, 59100, 50700, 44300, 35500, 29600, 25300, 22200, 17700, 14800, 12700, 11100, 8900, 7400, 6300, 5500, 4400,
        3700, 3200, 2800, 2200, 1800, 1600, 1400, 1100, 920, 790, 690, 550, 460, 390, 340, 270, 230, 200, 170, 140, 110, 98, 85, 68, 57, 49, 43, 34, 28, 25, 22, 18, 14, 12, 11, 8.5, 7.1,
        6.1, 5.4, 4.3, 3.6, 3.1};
    return (float)t[i];
}
inline double attackMs(int i) {
    static const double t[64] = {-1, -1, 8100, 6900, 6000, 4800, 4000, 3400, 3000, 2400, 2000, 1700, 1500, 1200, 1000, 860, 760, 600, 500, 430, 380, 300, 250, 220, 190, 150, 130, 110, 95,
        76, 63, 55, 47, 38, 31, 27, 24, 19, 15, 13, 12, 9.4, 7.9, 6.8, 6, 4.7, 3.8, 3.4, 3, 2.4, 2, 1.8, 1.6, 1.3, 1.1, .93, .85, .65, .53, .44, .40, .35, 0, 0};
    return (float)t[i];
}

struct Stream {
    // derived from the registers (SampleStream.__init__)
    int64_t rate = 0, attackDelta = 0, releaseDelta = 0, decay1Delta = 0, decay2Delta = 0, decay2Value = 0;
    int period = 0; int pitchScale[256] = {}; bool loopLink = false;
    bool filterActive = false, filterCached = false; int64_t filterDeltas[4] = {}, filterTargets[4] = {}, resonance = 0, filterValueCached = 0, coeff[3] = {}; int filterExponent = 0;
    // registers
    uint32_t words[18] = {}; int mode = 0; bool loop = false; int loopStart = 0, loopEnd = 0, fns = 0, octave = 0, pan = 0, direct = 0, total = 0; uint32_t lfo = 0;
    // state
    uint32_t address = 0; int64_t position = 0, fraction = 0, s0 = 0, s1 = 0; int lfoCounter = 1, lfoPhase = 0; bool enabled = true;
    int64_t amp = kSilence; int ampState = 3; int64_t filterValue = 0; int filterState = 3; int64_t previous1 = 0, previous2 = 0, filterFraction = 0;
    int64_t quant = 127, loopQuant = 0, loopPrevious = 0; bool inLoop = false;
    const uint8_t* ram = nullptr;

    void fields() {
        mode = words[0] >> 7 & 3; loop = words[0] & 0x200; loopStart = words[2] & 0xffff; loopEnd = words[3] & 0xffff; fns = words[6] & 1023; octave = words[6] >> 11 & 15;
        lfo = words[7]; pan = words[9] & 31; direct = words[9] >> 8 & 15; total = words[10] >> 8 & 255;
    }
    uint32_t sampleAddress() const { const uint32_t at = (words[0] & 127) << 16 | (words[1] & 0xffff); return mode == 0 ? at & ~1u : at; }
    static int periodOf(uint32_t lfoWord) { const int f = lfoWord >> 10 & 31, division = 128 >> (f >> 2); return (division - 1) * 4 + division * ((~f & 3) + 1); }

    void derive(bool amplitude, bool filter) {
        if (words[0] & 0x400) throw Unsupported("noise voice");
        if ((lfo >> 8 & 3) == 3 || ((lfo >> 3 & 3) == 3 && (lfo & 7))) throw Unsupported("random LFO");
        const int64_t base = 1024 + fns; rate = octave & 8 ? base >> (16 - octave) : base << octave;
        period = periodOf(lfo);
        if (lfoCounter < 1 || lfoCounter > period || fraction < 0 || fraction >= 1024) throw Unsupported("stream phase");
        static const double cents[8] = {0, 3.61, 7.22, 14.44, 28.88, 57.75, 115.5, 231};
        const float c = (float)cents[lfo >> 5 & 7];
        for (int i = -128; i < 128; ++i) {
            float e = (float)((double)(float)((double)c * i) / 128); e = (float)((double)e / 1200);
            pitchScale[i + 128] = (int)(float)(1024 * (double)(float)std::pow(2.0, (double)e));
        }
        int scale = 0; const int keyScale = words[5] >> 10 & 15;
        if (keyScale < 15) scale = (fns >> 9 & 1) + std::max(0, (keyScale + ((octave ^ 8) - 8)) * 2);
        const auto decay = [&](uint32_t r) { const double ms = decayMs(std::min(63, (int)r * 2 + scale)); return ms > 0 ? (int64_t)std::floor(((1024 << 16) - 1) / (44.1 * ms) + 0.5) : 0; };
        if (amplitude) {
            releaseDelta = decay(words[5] & 31); decay1Delta = decay(words[4] >> 6 & 31); decay2Delta = decay(words[4] >> 11 & 31); decay2Value = (int64_t)(words[5] >> 5 & 31) << 5;
            const double ms = attackMs(std::min(63, (int)(words[4] & 31) * 2 + scale));
            attackDelta = ms < 0 ? 0 : ms == 0 ? 65536 : (int64_t)std::floor(65536 / (1 - 1 / std::pow(640.0, 1 / (44.1 * ms))) + .5);
        }
        loopLink = words[5] & 0x4000;
        if (filter) {
            bool low = false; for (int i = 11; i < 16; ++i) low |= (words[i] & 0x1fff) < 0x1ff8;
            filterActive = !(words[10] & 32) && (low || (words[10] & 31) != 4);
            if (filterActive) {
                const uint32_t r[4] = {words[16] >> 8 & 31, words[16] & 31, words[17] >> 8 & 31, words[17] & 31};
                for (int i = 0; i < 4; ++i) { filterDeltas[i] = decay(r[i]); filterTargets[i] = (int64_t)(words[12 + i] & 0x1fff) << 16; }
                static const int q[32] = {2048, 1536, 1024, 512, 0, -256, -512, -768, -1024, -1280, -1536, -1792, -2048, -2176, -2304, -2432, -2560, -2688, -2816, -2944, -3072, -3136, -3200,
                    -3264, -3328, -3392, -3456, -3520, -3584, -3648, -3712, -3776};
                resonance = q[words[10] & 31]; filterCached = false;
            }
        }
    }
    void start(const uint32_t (&w)[18], const uint8_t* memory, int phase, int counter) {   // from_registers + the engine's LFO hand-over; counter 0: a fresh period
        std::copy(w, w + 18, words); ram = memory; fields(); address = sampleAddress(); lfoPhase = phase; lfoCounter = 1;
        derive(true, true); keyOn(); lfoCounter = counter ? counter : period;
    }
    void keyOff() { if (ampState != 3) ampState = filterState = 3; }
    void keyOn() {
        enabled = true; ampState = 0; amp = 640LL << 16; filterState = 0; filterValue = (int64_t)(words[11] & 0x1fff) << 16; previous1 = previous2 = filterFraction = 0;
        position = fraction = 0; s0 = 0; quant = 127; loopQuant = loopPrevious = 0; inLoop = false; decode(true);
    }
    void writeRegister(uint32_t offset, uint32_t size, uint32_t value) {
        if ((size != 1 && size != 2) || offset % size || offset % 4 >= 2) throw Unsupported("register write");
        uint32_t& w = words[offset / 4]; const uint32_t shift = 8 * (offset % 4), mask = ((1u << 8 * size) - 1) << shift; w = (w & ~mask) | value << shift;
        fields();
        if (offset == 0 || offset == 4 || offset == 5) address = sampleAddress();
        if (offset == 0x1c || offset == 0x1d) { lfoCounter = periodOf(words[7]); if (words[7] & 0x8000) lfoPhase = 0; }
        // Only the written register's own derived values change (sgc_if.cpp RegWrite).
        derive(offset == 0x10 || offset == 0x11 || offset == 0x14 || offset == 0x15 || offset == 0x18 || offset == 0x19,
               offset == 0x18 || offset == 0x19 || offset == 0x28 || (offset >= 0x2c && offset <= 0x45));
    }
    int64_t end() const { return mode == 3 ? (loopEnd + 3) & ~3 : loopEnd; }
    int nibble(int64_t at) const { return ram[(address + (at >> 1)) & (kRamSize - 1)] >> (4 * (at & 1)) & 15; }
    static int64_t adpcm(int n, int64_t previous, int64_t& q) {
        static const int scale[8] = {230, 230, 230, 230, 307, 409, 512, 614}; const int m = n & 7; const int64_t delta = std::min<int64_t>(32767, q * (2 * m + 1) >> 3);
        const int64_t sample = previous + (n & 8 ? -delta : delta); q = std::min<int64_t>(24576, std::max<int64_t>(127, q * scale[m] >> 8));
        return std::min<int64_t>(32767, std::max<int64_t>(-32768, sample));
    }
    int64_t pcm16(int64_t at) const { const uint32_t p = (uint32_t)(address + 2 * at) & 0x1ffffe; return (int16_t)(ram[p] | ram[p + 1] << 8); }
    int64_t pcm8(int64_t at) const { return (int64_t)(int8_t)ram[(uint32_t)(address + at) & 0x1fffff] * 256; }
    void decode(bool last) {
        if (mode < 2 && !last) return;
        const int64_t stop = end(); int64_t following = position + 1; if (following >= stop && stop > loopStart) following = loopStart;
        if (mode == 0) { s0 = pcm16(position); s1 = pcm16(following); }
        else if (mode == 1) { s0 = pcm8(position); s1 = pcm8(following); }
        else {
            int64_t before = s0, q = quant;
            if (position == loopStart) {
                if (!inLoop) { loopQuant = q; loopPrevious = before; inLoop = true; }
                else if (mode == 2) { q = loopQuant; before = loopPrevious; }
            }
            int64_t sample = adpcm(nibble(position), before, q); s0 = sample; quant = q; s1 = 0;
            if (last) { if (following == loopStart && inLoop && mode == 2) { q = loopQuant; sample = loopPrevious; } s1 = adpcm(nibble(following), sample, q); }
        }
    }
    int64_t filter(int64_t sample) {
        if (!filterActive) return sample;
        const int64_t v = filterValue >> 16;
        if (!filterCached || v != filterValueCached) {
            const int64_t e = v >> 9, m = (v & 511) | 512; const int64_t a0 = ((m << 30 >> ((15 - e) * 2)) * ((m - 1) / 8)) >> 17;
            int64_t feedback = m << e << 5; const int64_t product = resonance * feedback; feedback += product < 0 ? -(-product / 4096) : product / 4096;
            coeff[0] = a0; coeff[1] = (1LL << 31) - feedback - a0; coeff[2] = (1LL << 30) - feedback; filterExponent = (int)e; filterValueCached = v; filterCached = true;
        }
        const int64_t sum = -coeff[0] * sample + coeff[1] * previous1 - coeff[2] * previous2 - (filterExponent ? filterFraction : 0), out = sum >> 30;
        filterFraction = out * (1LL << 30) - sum; previous2 = previous1; previous1 = std::min<int64_t>(524287, std::max<int64_t>(-524288, out));
        return previous1;
    }
    int attenuation() const {
        if (words[10] & 64) return 0;
        int alfo = 0; const int depth = lfo & 7;
        if (depth) { const int wave = lfo >> 3 & 3, p = lfoPhase; alfo = (wave == 0 ? p : wave == 1 ? (p & 128 ? 255 : 0) : 2 * ((p & 127) ^ (p & 128 ? 127 : 0))) >> (8 - depth); }
        return (int)std::min<int64_t>(255, alfo + (amp >> 18));
    }
    bool silent() const { return !enabled || (ampState == 3 && amp >> 16 > 0x3bf); }
    void render(int32_t* mix, size_t count) {
        static const std::vector<int64_t> gains = [] { std::vector<int64_t> g(256); for (int a = 0; a < 256; ++a) g[a] = (int64_t)(32768 / std::pow(2.0, a / 16.0)); return g; }();
        const auto level = [](int i) { return i ? (15 - i) * 8 : 255; };
        int side[2] = {total + level(direct), total + level(direct)}; side[pan & 16 ? 1 : 0] += level(~pan & 15);
        const int send = total + level(words[8] >> 4 & 15);
        for (size_t i = 0; i < count && enabled; ++i) {       // a voice that has ended adds nothing more
            const int64_t signal = filter((((s0 * (1024 - fraction)) >> 10) + ((s1 * fraction) >> 10)) * 16); const int ofs = attenuation();
            int64_t l = signal * gains[std::min(255, ofs + side[0])] >> 19, r = signal * gains[std::min(255, ofs + side[1])] >> 19;
            if (l + r == 0) l = r = signal * gains[std::min(255, ofs + send)] >> 19;   // with the DSP off, a voice whose direct outputs round to zero is heard through its send level
            mix[2 * i] += (int32_t)l; mix[2 * i + 1] += (int32_t)r;
            step();
        }
    }
    void step() {
        if (ampState == 0 && attackDelta) { amp -= (amp << 16) / attackDelta + 1; if (amp >> 16 <= 0) { amp = 0; if (!loopLink) ampState = 1; } }
        else if (ampState == 1) { amp += decay1Delta; if (amp >> 16 >= decay2Value) ampState = 2; }
        else if (ampState == 2) { amp += decay2Delta; if (amp >> 16 >= 0x3ff) { amp = kSilence; ampState = 3; } }
        else if (ampState == 3) { amp += releaseDelta; if (amp >> 16 >= 0x3ff) { amp = kSilence; enabled = false; position = 0; return; } }
        if (filterActive) {
            const int64_t target = filterTargets[filterState], delta = filterDeltas[filterState];
            if (filterValue < target) filterValue = std::min(target, filterValue + delta); else if (filterValue > target) filterValue = std::max(target, filterValue - delta); else if (filterState < 2) ++filterState;
        }
        const int p = lfoPhase, wave = lfo >> 8 & 3, at = wave == 0 ? p : wave == 1 ? (p & 128 ? 255 : 0) : 2 * (p < 128 ? p & 127 : 127 - (p & 127));
        const int64_t sum = fraction + (rate * pitchScale[at] >> 10), advance = sum >> 10; fraction = sum & 1023;
        const int64_t start = loopStart, stopAt = end();
        for (int64_t k = 0; k < advance; ++k) {
            int64_t next = position + 1;
            if (loopLink && ampState == 0 && next >= start) ampState = 1;
            if (next >= stopAt) {
                bool stop; if (start > stopAt) stop = next >= start; else { stop = !loop; next = start; }
                if (stop) { enabled = false; ampState = 3; amp = kSilence; next = 0; }
            }
            position = next; decode(k == advance - 1);
        }
        if (--lfoCounter == 0) { lfoCounter = period; lfoPhase = (p + 1) & 255; }
    }
};

struct Engine {
    const uint8_t* ram; uint32_t words[64][18]; std::unique_ptr<Stream> streams[64]; bool lfoReset[64] = {};
    Engine(const uint8_t* memory, const uint8_t* registers) : ram(memory) {
        for (int v = 0; v < 64; ++v) for (int i = 0; i < 18; ++i) { const uint8_t* p = registers + v * 128 + i * 4; words[v][i] = p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
    }
    void write(uint32_t at, uint32_t size, uint32_t value) {
        if (at >= 0x2000) return;                            // common registers: no effect on the voices
        const uint32_t index = at / 128, offset = at % 128; if (offset >= 0x48) return;
        if (size == 4) { size = 2; value &= 0xffff; }
        if (offset % 4 + size > 4 || (size == 1 && value > 255)) throw Unsupported("register write");
        uint32_t (&w)[18] = words[index]; const uint32_t shift = 8 * (offset % 4), mask = ((1u << 8 * size) - 1) << shift; w[offset / 4] = (w[offset / 4] & ~mask) | value << shift;
        const bool execute = (offset == 0 || offset == 1) && (size == 2 || offset == 1) && (w[0] & 0x8000);
        Stream* s = streams[index].get();
        if ((offset == 0x1c || offset == 0x1d) && (w[7] & 0x8000) && !s) lfoReset[index] = true;
        if (execute) w[0] &= ~0x8000u;
        if (s) s->writeRegister(offset, size, offset < 2 ? w[0] >> (8 * offset) & ((1u << 8 * size) - 1) : value);
        if (execute) keyScan();
    }
    void keyScan() {
        for (int v = 0; v < 64; ++v) {
            Stream* s = streams[v].get();
            if (words[v][0] & 0x4000) { if (!s || s->ampState == 3) startVoice(v); }
            else if (s && s->ampState != 3) s->keyOff();
        }
    }
    void startVoice(int v) {
        const uint32_t w = words[v][0]; if ((w >> 7 & 3) == 3 || (w & 0x400)) throw Unsupported("voice format at key-on");
        const Stream* before = streams[v].get(); int phase = before ? before->lfoPhase : 0; if (lfoReset[v]) { lfoReset[v] = false; phase = 0; }
        auto next = std::make_unique<Stream>(); next->start(words[v], ram, phase, before ? before->lfoCounter : 0); streams[v] = std::move(next);
    }
    bool audible() const { for (const auto& s : streams) if (s && !s->silent()) return true; return false; }
    void render(int32_t* mix, size_t count) {
        for (auto& s : streams) if (s && !s->silent()) s->render(mix, count);
        for (int v = 0; v < 64; ++v) if (streams[v] && streams[v]->ampState == 3) { words[v][0] &= ~0x4000u; streams[v]->words[0] &= ~0x4000u; }   // entering release clears the key
    }
};

// Plays the events; pcm receives 16-bit stereo. Returns the number of events used: all of them, or up to and including the StopIfSilent that ended the sound.
inline size_t play(const uint8_t* ram, const uint8_t* registers, const Event* events, size_t count, std::vector<int16_t>& pcm) {
    Engine engine(ram, registers); std::vector<int32_t> mix; size_t at = 0;
    for (size_t i = 0; i < count; ++i) {
        const Event& e = events[i];
        if (e.kind == Write) engine.write(e.a, e.size, e.value);
        else if (e.kind == Advance && e.a > at) {
            mix.assign(2 * (e.a - at), 0); engine.render(mix.data(), e.a - at); at = e.a;
            for (int32_t v : mix) pcm.push_back((int16_t)std::min(32767, std::max(-32768, v)));
        } else if (e.kind == StopIfSilent && !engine.audible()) return i + 1;
    }
    return count;
}
} // namespace ccr::sound

// The files of tools/native_sound.py. In: "CCRSND1\0", u32 jobs, 2 MiB of sound RAM, then per job 32 KiB of registers, u32 events, events.
// Out: the same mark, then per job i32 events used (-1: not supported here), u32 bytes, 16-bit stereo. All little-endian, as every supported machine is.
#include <atomic>
#include <cstdio>
#include <thread>
namespace ccr::sound {
inline int renderFile(FILE* in, FILE* out) {
    if (!in || !out) return 1;
    static const char mark[8] = {'C', 'C', 'R', 'S', 'N', 'D', '1', 0}; char got[8]; uint32_t count = 0;
    if (fread(got, 1, 8, in) != 8 || memcmp(got, mark, 8) || fread(&count, 4, 1, in) != 1 || count > 4096) return 1;
    std::vector<uint8_t> ram(kRamSize); if (fread(ram.data(), 1, kRamSize, in) != kRamSize) return 1;
    struct Job { std::vector<uint8_t> registers; std::vector<Event> events; std::vector<int16_t> pcm; int32_t used = -1; };
    std::vector<Job> jobs(count);
    for (Job& j : jobs) {
        uint32_t events = 0; j.registers.resize(kRegisterSize);
        if (fread(j.registers.data(), 1, kRegisterSize, in) != kRegisterSize || fread(&events, 4, 1, in) != 1 || events > 4000000) return 1;
        j.events.resize(events); if (fread(j.events.data(), sizeof(Event), events, in) != events) return 1;
        for (const Event& e : j.events) if (e.kind == Advance && e.a > 44100 * 600) return 1;
    }
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t i; (i = next++) < jobs.size();) {
            Job& j = jobs[i];
            try { j.used = (int32_t)play(ram.data(), j.registers.data(), j.events.data(), j.events.size(), j.pcm); } catch (const std::exception&) { j.used = -1; j.pcm.clear(); }
        }
    };
    std::vector<std::thread> threads; const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    for (unsigned i = 1; i < std::min(cores, 8u); ++i) try { threads.emplace_back(work); } catch (const std::exception&) { break; }
    work(); for (auto& t : threads) t.join();
    bool good = fwrite(mark, 1, 8, out) == 8;
    for (const Job& j : jobs) {
        const uint32_t bytes = (uint32_t)(j.pcm.size() * 2);
        good = good && fwrite(&j.used, 4, 1, out) == 1 && fwrite(&bytes, 4, 1, out) == 1 && fwrite(j.pcm.data(), 1, bytes, out) == bytes;
    }
    return good && fflush(out) == 0 ? 0 : 1;
}
inline int renderAndClose(FILE* in, FILE* out) {
    int result = 1;
    try { result = renderFile(in, out); } catch (const std::exception&) {}
    if (out && fclose(out)) result = 1;
    if (in) fclose(in);
    return result;
}
} // namespace ccr::sound
