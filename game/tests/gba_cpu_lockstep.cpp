// Lockstep test of the port's GBA CPU against a whole ROM battle (records from tools/oracle/gba_cpu_lockstep.py): starts from the ROM's own
// CPU state, then each frame feeds the ROM's inputs (lattice, score/arrow table, cursor cells, object lists, LCG at the step and at each task)
// to gba::frameStep and gba::cpuTask and compares the arrows placed and the whole CPU state with the ROM's next snapshot.
// Prints the first differences. usage: gba_cpu_lockstep <record.bin> [max differences]
#include "../core/cpu_gba.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
namespace {
struct Rd { const uint8_t* p; uint8_t u8() { return *p++; } uint16_t u16() { uint16_t v = (uint16_t)(p[0] | p[1] << 8); p += 2; return v; } uint32_t u32() { uint32_t v = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; p += 4; return v; } void raw(void* d, size_t n) { memcpy(d, p, n); p += n; } };
struct Frame {
    uint32_t frame, lcg; uint8_t field[567], arr[80], cur[8], mode, event; int nc, nm; gba::Env::Obj cats[128], mice[128];
    uint8_t recs[64], phase, qn, queue[12]; int16_t heat[108], tabA[108], tabB[108], seed[108]; uint8_t scan[8], rank[4], order[4], types[12], spr[4][36];
    int nt; uint8_t tp[4]; uint32_t tl[4]; uint16_t ts[4]; int np; uint8_t pl[8][4];
};
constexpr size_t kRec = 2995;
Frame parse(const uint8_t* b) {
    Frame f{}; Rd r{b}; f.frame = r.u32(); r.raw(f.field, 567); r.raw(f.arr, 80); r.raw(f.cur, 8); f.mode = r.u8(); f.event = r.u8(); f.lcg = r.u32();
    f.nc = r.u8(); for (int i = 0; i < 128; i++) { f.cats[i].px = r.u16(); f.cats[i].py = r.u16(); f.cats[i].type = 0; }
    f.nm = r.u8(); for (int i = 0; i < 128; i++) { f.mice[i].px = r.u16(); f.mice[i].py = r.u16(); f.mice[i].type = r.u8(); }
    r.raw(f.recs, 64); f.phase = r.u8(); f.qn = r.u8(); r.raw(f.queue, 12); r.raw(f.heat, 216); r.raw(f.tabA, 216); r.raw(f.tabB, 216); r.raw(f.seed, 216);
    r.raw(f.scan, 8); r.raw(f.rank, 4); r.raw(f.order, 4); r.raw(f.types, 12); r.raw(f.spr, 144);
    f.nt = r.u8(); for (int i = 0; i < 4; i++) { f.tp[i] = r.u8(); f.tl[i] = r.u32(); f.ts[i] = r.u16(); } f.np = r.u8(); r.raw(f.pl, 32);
    return f;
}
void inputs(gba::Env& e, const Frame& f) {
    for (int i = 0; i < 567; i++) e.field[i + 1] = f.field[i];
    memcpy(e.arr, f.arr, 80); for (int p = 0; p < 4; p++) { e.curx[p] = f.cur[2 * p]; e.cury[p] = f.cur[2 * p + 1]; }
    e.mode = f.mode; e.c2cc4 = f.event; e.lcg = f.lcg; memcpy(e.ptype, f.types, 12);
    e.nCats = f.nc; e.nMice = f.nm;
    for (int i = 0; i < e.nCats; i++) e.cats[i] = f.cats[i]; for (int i = 0; i < e.nMice; i++) e.mice[i] = f.mice[i];
}
void state(gba::Env& e, const Frame& f) {   // the ROM's CPU state into the port's Env
    for (int p = 0; p < 4; p++) { const uint8_t* r = f.recs + 16 * p;
        e.state[p] = r[0]; e.flags[p] = r[1]; e.target[p] = (int8_t)r[2]; e.counter[p] = (uint16_t)(r[4] | r[5] << 8); e.prevScore[p] = (int16_t)(r[6] | r[7] << 8);
        e.stall[p] = (uint16_t)(r[8] | r[9] << 8); e.stallCnt[p] = r[10]; for (int k = 0; k < 4; k++) e.rec[p][k] = r[12 + k];
        const uint8_t* s = f.spr[p]; e.spx[p] = s[0x1E]; e.spy[p] = s[0x1F]; e.h8[p] = (uint16_t)(s[8] | s[9] << 8); e.hc[p] = (uint16_t)(s[0xC] | s[0xD] << 8);
        e.ha[p] = (uint16_t)(s[0xA] | s[0xB] << 8); e.he[p] = (uint16_t)(s[0xE] | s[0xF] << 8); e.face[p] = s[0x18]; }
    e.phase = f.phase; e.qn = f.qn; memcpy(e.q, f.queue, 12); memcpy(e.heat, f.heat, 216); memcpy(e.tabA, f.tabA, 216); memcpy(e.tabB, f.tabB, 216); memcpy(e.seed, f.seed, 216);
    e.scanv[0] = (int16_t)(f.scan[0] | f.scan[1] << 8); e.scanv[1] = (int16_t)(f.scan[2] | f.scan[3] << 8); e.scanc[0][0] = f.scan[4]; e.scanc[0][1] = f.scan[5]; e.scanc[1][0] = f.scan[6]; e.scanc[1][1] = f.scan[7];
    memcpy(e.rank, f.rank, 4); memcpy(e.order, f.order, 4);
}
}
int main(int argc, char** argv) {
    FILE* in = fopen(argc > 1 ? argv[1] : "../local/testdata/gba_lockstep_4p.bin", "rb"); if (!in) { printf("cannot open record\n"); return 2; }
    std::vector<uint8_t> all; { uint8_t buf[1 << 16]; size_t n; while ((n = fread(buf, 1, sizeof buf, in)) > 0) all.insert(all.end(), buf, buf + n); } fclose(in);
    const int maxDiff = argc > 2 ? atoi(argv[2]) : 20; const size_t frames = all.size() / kRec; int diffs = 0, over32 = 0; long placedRom = 0, placedPort = 0, frameDiffs = 0;
    size_t start = 0; while (start < frames) { const Frame f = parse(&all[start * kRec]); bool known = true; for (int p = 0; p < 4; p++) if (f.types[3 * p] && !f.spr[p][3] && !f.spr[p][0x1E]) known = false; if (known && f.nt > 0) break; start++; }
    gba::Env e; memset(&e, 0, sizeof e); { const Frame f0 = parse(&all[start * kRec]); state(e, f0); }
    for (size_t i = start; i + 1 < frames; i++) {
        const Frame f = parse(&all[i * kRec]), next = parse(&all[(i + 1) * kRec]);
        inputs(e, f); if (f.nm > 64) over32++;
        gba::frameStep(e); e.nPlaced = 0;
        for (int t = 0; t < f.nt; t++) { e.lcg = f.tl[t]; e.arr[20 * f.tp[t]] = (uint8_t)f.ts[t]; e.arr[20 * f.tp[t] + 1] = (uint8_t)(f.ts[t] >> 8); gba::cpuTask(e, f.tp[t]); }   // the score as the task reads it (other tasks run between the step and each CPU)
        placedRom += f.np; placedPort += e.nPlaced;
        bool same = e.nPlaced == f.np; for (int k = 0; same && k < f.np; k++) same = e.placed[k].p == f.pl[k][0] && e.placed[k].x == f.pl[k][1] && e.placed[k].y == f.pl[k][2] && (e.placed[k].dir & 15) == (f.pl[k][3] & 15);
        std::string what; if (!same) what += " placed";
        gba::Env r = e; state(r, next);
        for (int p = 0; p < 4; p++) { if (!f.types[3 * p]) continue;
            if (r.state[p] != e.state[p]) what += " state" + std::to_string(p); if (r.counter[p] != e.counter[p]) what += " counter" + std::to_string(p); if (r.stall[p] != e.stall[p]) what += " stall" + std::to_string(p);
            if (r.prevScore[p] != e.prevScore[p]) what += " prevScore" + std::to_string(p); if (r.target[p] != e.target[p]) what += " target" + std::to_string(p); if (memcmp(r.rec[p], e.rec[p], 3)) {   /* byte +0xF is the caller's stack byte copied by the queue push 0x08009870; nothing reads it */ char b[64]; snprintf(b, sizeof b, " rec%d[rom %d %d %d %d port %d %d %d %d]", p, r.rec[p][0], r.rec[p][1], r.rec[p][2], r.rec[p][3], e.rec[p][0], e.rec[p][1], e.rec[p][2], e.rec[p][3]); what += b; }
            if (r.spx[p] != e.spx[p] || r.spy[p] != e.spy[p] || r.h8[p] != e.h8[p] || r.hc[p] != e.hc[p]) what += " cursor" + std::to_string(p); }
        if (r.phase != e.phase) what += " phase"; if (memcmp(r.heat, e.heat, 216)) what += " heat"; if (memcmp(r.tabA, e.tabA, 216) || memcmp(r.tabB, e.tabB, 216)) what += " tables"; if (memcmp(r.seed, e.seed, 216)) what += " seed";
        if (memcmp(r.rank, e.rank, 4) || memcmp(r.order, e.order, 4)) what += " rank"; if (r.scanv[0] != e.scanv[0] || r.scanv[1] != e.scanv[1]) what += " scan";
        if (!what.empty()) { frameDiffs++;
            if (diffs++ < maxDiff) { printf("frame %u:%s (rom placed %d port %d)", f.frame, what.c_str(), f.np, e.nPlaced); for (int k = 0; k < f.np; k++) printf(" rom[p%d %d,%d d%d]", f.pl[k][0], f.pl[k][1], f.pl[k][2], f.pl[k][3]); for (int k = 0; k < e.nPlaced; k++) printf(" port[p%d %d,%d d%d]", e.placed[k].p, e.placed[k].x, e.placed[k].y, e.placed[k].dir); printf("\n"); } }
        state(e, next);   // resynchronise, so each frame is checked on its own
    }
    printf("frames %zu (from %zu): %ld differ; arrows placed rom %ld port %ld; frames with more than 64 mice %d\n", frames - start - 1, start, frameDiffs, placedRom, placedPort, over32);
    return frameDiffs ? 1 : 0;
}
