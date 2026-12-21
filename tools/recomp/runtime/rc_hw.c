/* Recomp S3 hardware model (docs/recomp.md): memory map, Holly interrupt controller, virtual clock, TA parameter capture,
   Maple pad, AICA DMA. Written from the public Dreamcast hardware documentation and from what the game's own code does.
   Time is virtual: one tick = one branch-target label of the translated code; FRAME_TICKS ticks = one 60 Hz frame. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include "rc_runtime.h"

#define FRAME_TICKS 2000000ull
#define VBLANK_TICKS (FRAME_TICKS / 10)
#define RENDER_TICKS 20000ull
#define DMA_TICKS 3000ull

uint8_t* rc_vram; uint8_t* rc_aram;
static uint32_t sb[0x2000 / 4];       /* system bus ASIC, physical 0x005f6000..0x005f7fff */
static uint32_t pvr[0x2000 / 4];      /* PVR registers, 0x005f8000..0x005f9fff (palette RAM at 0x1000) */
static uint8_t aica[0x10000];
static int aica_log;   /* RC_AICA_LOG=1: every SH-4 write to AICA RAM / registers (sound-path survey) */         /* AICA registers, 0x00700000 */
static uint32_t sq[2][8];             /* store queue buffers */
typedef struct { uint32_t a, v; uint32_t n; } Slot;
static Slot oc[2048];                 /* SH-4 on-chip registers and anything not modelled: value + access count */
static Slot seen[32768];               /* address survey for X4 */

uint64_t rc_frames;
int (*rc_frame_cb)(int frame);
static uint64_t next_vbl_in, next_vbl_out;
static struct { uint64_t when; int kind; uint32_t arg; } ev[32]; static int nev;
enum { EV_RENDER_DONE = 1, EV_BIT, EV_MAPLE_DONE, EV_ARM_EXEC };
#define ARM_BOOT_TICKS 300000ull      /* the ARM7 driver's init takes a while; the game polls and takes G2 DMA-end interrupts meanwhile */
static uint32_t pad_btn[4] = { 0xffff, 0xffff, 0xffff, 0xffff }, pad_ax[4] = { 0x80808000u, 0x80808000u, 0x80808000u, 0x80808000u };   /* buttons active low; ltrig rtrig joyx joyy */
int rc_irq_unbalanced; uint32_t rc_irq_first_bad;
static int irq_depth;
uint32_t rc_mmio_log_n[1];

/* ---- TA capture ---- */
static uint8_t* ta_buf; static size_t ta_len, ta_cap; static int ta_cur_list = -1; static uint8_t ta_unit[32]; static int ta_fill;
typedef struct { uint8_t* data; size_t len; uint32_t regs[16]; uint64_t tick; } Frame;
static Frame frames[4]; static int nframes;
uint32_t rc_ta_units, rc_ta_ends[8];
#define PVRREG(a) pvr[((a) - 0x005f8000u) / 4]
#define SBREG(a) sb[((a) - 0x005f6000u) / 4]
#define ISTNRM SBREG(0x005f6900u)
#define ISTEXT SBREG(0x005f6904u)
#define ISTERR SBREG(0x005f6908u)

static void seen_note(uint32_t a, int wr) {
    if (a >= 0xe0000000u && a < 0xe4000000u) return;                                  /* store-queue writes carry the destination in the address: thousands of distinct values would fill the table and every probe would scan it */
    uint32_t p_ = a & 0x1fffffffu; if ((p_ >= 0x04000000u && p_ < 0x06000000u) || (p_ >= 0x11000000u && p_ < 0x12000000u) || (p_ >= 0x00800000u && p_ < 0x00a00000u)) return;   /* texture, VRAM and sound RAM bulk traffic is not hardware-register access */
    uint32_t h = (a * 2654435761u >> 16) & 32767;
    for (int i = 0; i < 32768; ++i) {
        Slot* s = &seen[(h + i) & 32767];
        if (!s->a) { s->a = a; s->n = 1; s->v = wr ? 2 : 1; return; }
        if (s->a == a) { ++s->n; s->v |= wr ? 2 : 1; return; }
    }
}
RC_EXPORT_HW int rc_seen_get(int i, uint32_t* out) { int k = 0; for (int j = 0; j < 32768; ++j) if (seen[j].a) { if (k++ == i) { out[0] = seen[j].a; out[1] = seen[j].n; out[2] = seen[j].v; return 1; } } return 0; }

static Slot* oc_slot(uint32_t a) {
    uint32_t h = (a * 2654435761u >> 21) & 2047;
    for (int i = 0; i < 2048; ++i) { Slot* s = &oc[(h + i) & 2047]; if (!s->a) { s->a = a; return s; } if (s->a == a) return s; }
    return &oc[0];
}

/* ---- interrupts ---- */
static uint32_t iml(int lvl, int kind) { uint32_t b = lvl == 6 ? 0x005f6930u : lvl == 4 ? 0x005f6920u : 0x005f6910u; return SBREG(b + 4 * kind); }
static int level_pending(int lvl) { return (ISTNRM & iml(lvl, 0)) || (ISTEXT & iml(lvl, 1)) || (ISTERR & iml(lvl, 2)); }
int rc_hw_irq_level(void) { return level_pending(6) ? 6 : level_pending(4) ? 4 : level_pending(2) ? 2 : 0; }
static void irq_soon(void) { rc_next_event = rc_ticks + 1; }
static void raise_nrm(uint32_t bits) { ISTNRM |= bits; irq_soon(); }
static void schedule(uint64_t when, int kind, uint32_t arg) { if (nev < 32) { ev[nev].when = when; ev[nev].kind = kind; ev[nev].arg = arg; ++nev; if (when < rc_next_event) rc_next_event = when; } }

/* ---- TA ---- */
static void ta_reset(void) { ta_len = 0; ta_cur_list = -1; ta_fill = 0; }
static void ta_unit_done(const uint8_t* u) {
    uint32_t w0; memcpy(&w0, u, 4); int t = w0 >> 29; ++rc_ta_units;
    if (ta_len + 32 > ta_cap) { ta_cap = ta_cap ? ta_cap * 2 : 1 << 20; ta_buf = (uint8_t*)realloc(ta_buf, ta_cap); }
    memcpy(ta_buf + ta_len, u, 32); ta_len += 32;
    if (t == 4 || t == 5 || t == 6) ta_cur_list = (w0 >> 24) & 7;           /* polygon, sprite, modifier-volume header: list type */
    if (t == 0 && ta_cur_list >= 0) {                                         /* end of list */
        static const int bit[5] = { 7, 8, 9, 10, 21 };   /* ISTNRM: EoD opaque, opaque mod, trans, trans mod, punch-through (bit 21) */
        if (ta_cur_list < 5) { ++rc_ta_ends[ta_cur_list]; raise_nrm(1u << bit[ta_cur_list]); }
        ta_cur_list = -1;
    }
}
static void ta_write(const uint8_t* d, size_t n) {
    for (size_t i = 0; i < n; ++i) { ta_unit[ta_fill++] = d[i]; if (ta_fill == 32) { ta_fill = 0; ta_unit_done(ta_unit); } }
}
static void start_render(void) {
    Frame* f = &frames[nframes & 3]; free(f->data);
    f->data = (uint8_t*)malloc(ta_len ? ta_len : 1); memcpy(f->data, ta_buf, ta_len); f->len = ta_len; f->tick = rc_ticks;
    static const uint32_t regs[16] = { 0x005f8014, 0x005f8020, 0x005f802c, 0x005f8040, 0x005f8044, 0x005f8048, 0x005f804c, 0x005f8050, 0x005f8054, 0x005f805c, 0x005f8060, 0x005f8064, 0x005f8068, 0x005f806c, 0x005f8128, 0x005f8140 };
    for (int i = 0; i < 16; ++i) f->regs[i] = PVRREG(regs[i]);
    ++nframes; ta_reset();
    schedule(rc_ticks + RENDER_TICKS, EV_RENDER_DONE, 0);
}
RC_EXPORT_HW int rc_frame_count(void) { return nframes; }
RC_EXPORT_HW size_t rc_frame_len(int i) { return frames[i & 3].len; }
RC_EXPORT_HW const uint8_t* rc_frame_data(int i) { return frames[i & 3].data; }
RC_EXPORT_HW uint32_t rc_frame_reg(int i, int k) { return frames[i & 3].regs[k]; }

/* ---- Maple ---- */
static void put32(uint32_t phys, uint32_t v) { if (RC_INRAM(phys)) memcpy(rc_ram + RC_RAMOFF(phys), &v, 4); }
static uint32_t get32(uint32_t phys) { uint32_t v = 0; if (RC_INRAM(phys)) memcpy(&v, rc_ram + RC_RAMOFF(phys), 4); return v; }
/* ---- VMU on port A unit 1: a 128 KB image in local/recomp/vmu.bin (256 blocks of 512 bytes) ---- */
static uint8_t vmu_img[256 * 512]; static int vmu_loaded;
static const char* vmu_path(void) { const char* e = getenv("RC_VMU"); return e ? e : "local/recomp/vmu.bin"; }
/* Media info / root block fields (little-endian u16): total, partition, root, FAT, FAT size, directory, directory size, icon + reserved, user blocks, hidden blocks, reserved, 0x80. */
static const uint16_t vmu_media[12] = { 255, 0, 255, 254, 1, 253, 13, 5, 200, 31, 0, 128 };
static void vmu_format(void) {                          /* a freshly formatted VMU: root block 255, FAT block 254, directory blocks 241-253 */
    memset(vmu_img, 0, sizeof vmu_img);
    uint8_t* root = vmu_img + 255 * 512; memset(root, 0x55, 16);
    static const uint8_t col[5] = { 0x01, 0xff, 0xff, 0xff, 0x64 }; memcpy(root + 0x10, col, 5);                    /* custom colour flag + RGBA, as a retail-formatted VMU */
    static const uint8_t bcd[8] = { 0x19, 0x98, 0x11, 0x27, 0x00, 0x00, 0x59, 0x04 }; memcpy(root + 0x30, bcd, 8);
    memcpy(root + 0x40, vmu_media, sizeof vmu_media);                                                            /* the same 24 bytes the media info reply carries */
    uint16_t* fat = (uint16_t*)(vmu_img + 254 * 512);
    for (int b = 0; b < 256; ++b) fat[b] = 0xfffc;
    fat[255] = 0xfffa; fat[254] = 0xfffa; fat[241] = 0xfffa;
    for (int b = 253; b > 241; --b) fat[b] = (uint16_t)(b - 1);
}
static void vmu_load(void) {
    if (vmu_loaded) return; vmu_loaded = 1;
    FILE* f = fopen(vmu_path(), "rb"); size_t n = 0;
    if (f) { n = fread(vmu_img, 1, sizeof vmu_img, f); fclose(f); }
    if (n != sizeof vmu_img) vmu_format();
}
static void vmu_save(void) { FILE* f = fopen(vmu_path(), "wb"); if (f) { fwrite(vmu_img, 1, sizeof vmu_img, f); fclose(f); } }
/* Replies: cmd 8 = data transfer (function word first), cmd 7 = acknowledge. Block location word: partition (byte 0), phase (byte 1), block number (bytes 2-3, big endian). */
static void vmu_cmd(int cmd, int src, uint32_t addr, uint32_t rx, uint32_t pl, int words) {
    vmu_load();
    uint32_t hd = ((uint32_t)src << 8) | (addr << 16);
    if ((cmd == 12 || cmd == 11) && words >= 1 && get32(pl) != 0x02000000u) { put32(rx, (get32(pl) == 0x04000000u && cmd == 12 ? 7u : 0xfffffffeu) | (get32(pl) == 0x04000000u && cmd == 12 ? hd : 0)); return; }   /* LCD bitmap write: accepted, not displayed; other functions: function not supported (-2) */
    uint32_t loc = words > 1 ? get32(pl + 4) : 0;
    int phase = (loc >> 8) & 0xff, blk = (int)(((loc >> 16) & 0xff) << 8 | (loc >> 24));
    if (getenv("RC_MAPLE_LOG")) { fprintf(stderr, "vmu: cmd=%d words=%d payload:", cmd, words); for (int i = 0; i < words && i < 4; ++i) fprintf(stderr, " %08x", get32(pl + 4 * i)); fprintf(stderr, "\n"); }
    if (cmd == 10) {                                                                 /* get media info */
        const uint16_t* mi = vmu_media;
        put32(rx, 8u | hd | (7u << 24)); put32(rx + 4, 0x02000000u);
        for (int k = 0; k < 6; ++k) put32(rx + 8 + 4 * k, mi[2 * k] | ((uint32_t)mi[2 * k + 1] << 16));
    } else if (cmd == 11 && blk < 256) {                                           /* block read: the whole 512-byte block in one phase */
        put32(rx, 8u | hd | (130u << 24)); put32(rx + 4, 0x02000000u); put32(rx + 8, loc);
        for (int k = 0; k < 128; ++k) { uint32_t w; memcpy(&w, vmu_img + blk * 512 + 4 * k, 4); put32(rx + 12 + 4 * k, w); }
    } else if (cmd == 12 && blk < 256 && phase < 4 && words >= 34) {               /* block write: 128 bytes per phase, saved after the last */
        for (int k = 0; k < 32; ++k) { uint32_t w = get32(pl + 8 + 4 * k); memcpy(vmu_img + blk * 512 + phase * 128 + 4 * k, &w, 4); }
        if (phase == 3) vmu_save();
        put32(rx, 7u | hd);
    } else if (cmd == 13) { put32(rx, 7u | hd); }                                   /* get last error / sync: ok */
    else put32(rx, 0xffffffffu);
}
/* Jump Pack (vibration pack) in controller expansion socket 2 of port A (RC_NO_PACK=1: not inserted). Its identity is Flycast's reply as the game stored it.
   Every command the game sends to it is recorded as {video frame, command, first word, second word}; the host turns them into rumble (rc_vib_get). */
static uint32_t vib_ev[4096][4]; static int vib_n;
/* Keep the original four-word getter ABI. BlockWrite carries auto-stop in byte 10. */
static uint32_t vib_word2[4096];
RC_EXPORT_HW uint32_t rc_vib_word2(int i) {
    if (i < 0 || i >= vib_n || i < vib_n - 4096) return 0;
    return vib_word2[i & 4095];
}
RC_EXPORT_HW int rc_vib_count(void) { return vib_n; }
RC_EXPORT_HW int rc_vib_get(int i, uint32_t* o) { if (i < 0 || i >= vib_n || i < vib_n - 4096) return 0; memcpy(o, vib_ev[i & 4095], 16); return 1; }
static void pack_cmd(int cmd, int src, uint32_t sender, uint32_t rx, uint32_t data, int words) {
    if (cmd == 1 || cmd == 2) {                                                /* device info: function 0x100 (vibration), function data 01 01, region ff */
        uint32_t out[29] = { 0 };
        out[0] = 5u | ((uint32_t)src << 8) | (sender << 16) | (28u << 24);
        out[1] = 0x00010000u; out[2] = 0x00000101u;
        uint8_t* b8 = (uint8_t*)out;
        b8[20] = 0xff; b8[21] = 0;
        memset(b8 + 22, ' ', 30); memcpy(b8 + 22, "Puru Puru Pack", 14);
        memset(b8 + 52, ' ', 60); memcpy(b8 + 52, "Produced By or Under License From SEGA ENTERPRISES,LTD.", 55);
        b8[112] = 0xc8; b8[113] = 0x00; b8[114] = 0x40; b8[115] = 0x06;        /* standby 200, max 1600 (0.1 mA units) */
        for (int i = 0; i < 29; ++i) put32(rx + 4 * i, out[i]);
        return;
    }
    uint32_t* e = vib_ev[vib_n & 4095];
    vib_word2[vib_n & 4095] = words > 2 ? get32(data + 8) : 0;
    e[0] = (uint32_t)(rc_ticks / FRAME_TICKS); e[1] = (uint32_t)cmd; e[2] = words > 0 ? get32(data) : 0; e[3] = words > 1 ? get32(data + 4) : 0; ++vib_n;
    if (getenv("RC_MAPLE_LOG")) fprintf(stderr, "pack: frame %u cmd %d words %d data %08x %08x\n", e[0], cmd, words, e[2], e[3]);
    put32(rx, 7u | ((uint32_t)src << 8) | (sender << 16));                     /* acknowledge */
}
/* Controllers in ports B-D (Maple ports 2-4): RC_PADS=1 answers them like port A (Flycast with FLYHOST_PADS=1 does the same). */
static int port_pad(int port) { static int on = -1; if (on < 0) on = getenv("RC_PADS") != NULL; return on && port >= 1 && port <= 3; }
static void maple_run(void) {
    uint32_t p = SBREG(0x005f6c04u) & 0x1fffffff;
    if (getenv("RC_MAPLE_DUMP")) { static int nd; if (nd++ < 12) { fprintf(stderr, "maple list @%08x:", p); for (int i = 0; i < 28; ++i) fprintf(stderr, " %08x", get32(p + 4 * i)); fprintf(stderr, "\n"); } }
    for (int guard = 0; guard < 64; ++guard) {
        uint32_t h = get32(p);
        if (((h >> 8) & 7) == 7) { if (h & 0x80000000u) break; p += 4; continue; }     /* pattern 7: a one-word no-op entry (the game blanks absent units this way) */
        uint32_t rx = get32(p + 4) & 0x1fffffff, fr = get32(p + 8);
        int words = h & 0xff, port = (h >> 16) & 3, cmd = fr & 0xff, dst = (fr >> 8) & 0xff, src = (fr >> 16) & 0xff;
        (void)dst; int unit = port;   /* the main peripheral of each port answers; sub-units (memory cards) are absent */
        { static int nlog; if (nlog < 400 && getenv("RC_MAPLE_LOG")) { fprintf(stderr, "maple: p=%08x hdr=%08x rx=%08x frame=%08x words=%d\n", p, h, rx, fr, words); ++nlog; } }
        /* Reply frame header: command | recipient (the requester) << 8 | sender (device address) << 16 | payload words << 24. The device address is
           the requested one (port in bits 6-7, main peripheral 0x20). Ports 1-3 have no peripheral (0xffffffff), sub-units are absent. */
        uint32_t devaddr = (uint32_t)((port << 6) | 0x20);
        uint32_t sub = dst & 0x1f;                                                 /* addressed sub-unit: 0 main, bit 0 = unit 1 (the VMU) */
        int has_vmu = !getenv("RC_NO_VMU");                                       /* RC_NO_VMU=1: no memory card in slot A (shows the game's no-VMU message box) */
        int has_pack = !getenv("RC_NO_PACK");
        uint32_t units = (has_vmu ? 1u : 0u) | (has_pack ? 2u : 0u);                /* sub-units the controller reports in its sender address */
        if (port == 0 && sub == 2 && has_pack) pack_cmd(cmd, src, (uint32_t)((port << 6) | 2), rx, p + 12, words);
        else if (port == 0 && sub == 1 && !has_vmu) put32(rx, 0xffffffffu);
        else if (port == 0 && sub == 1 && !(cmd == 1 || cmd == 2)) vmu_cmd(cmd, src, (uint32_t)((port << 6) | 1), rx, p + 12, words);
        else if (port == 0 && sub == 1) {                                        /* VMU device info: storage + LCD + clock */
            uint32_t out[29] = { 0 };
            out[0] = 5u | ((uint32_t)src << 8) | ((uint32_t)((port << 6) | 1) << 16) | (28u << 24);
            out[1] = 0x0e000000u; out[2] = 0x403f7e7eu; out[3] = 0x00100500u; out[4] = 0x00410f00u;   /* function data in descending function-bit order (clock, LCD, storage): the game's decoder 8c1097ac reads the storage word as 1 partition, 512-byte blocks, 1 read phase, 4 write phases */
            uint8_t* b8 = (uint8_t*)out;
            b8[20] = 0xff; b8[21] = 0;
            memset(b8 + 22, ' ', 30); memcpy(b8 + 22, "Visual Memory", 13);
            memset(b8 + 52, ' ', 60); memcpy(b8 + 52, "Produced By or Under License From SEGA ENTERPRISES,LTD.", 55);
            b8[112] = 0x7c; b8[113] = 0x00; b8[114] = 0x82; b8[115] = 0x00;
            for (int i = 0; i < 29; ++i) put32(rx + 4 * i, out[i]);
        } else if ((sub & ~1u) || (port != 0 && !port_pad(port))) { put32(rx, 0xffffffffu); }
        else if (cmd == 1 || cmd == 2) {                                           /* device info request -> device status (5), 28 payload words */
            uint32_t out[29] = { 0 };
            out[0] = 5u | ((uint32_t)src << 8) | ((devaddr | units) << 16) | (28u << 24);
            out[1] = 0x01000000u;                                                  /* function types: controller */
            out[2] = 0xfe060f00u;                                                  /* controller function data: C B A Start, D-pad, Y X, trigger and stick axes */
            out[3] = 0; out[4] = 0;
            uint8_t* b8 = (uint8_t*)out;
            b8[20] = 0xff; b8[21] = 0;                                             /* all regions, connection direction */
            memset(b8 + 22, ' ', 30); memcpy(b8 + 22, "Dreamcast Controller", 20);
            memset(b8 + 52, ' ', 60); memcpy(b8 + 52, "Produced By or Under License From SEGA ENTERPRISES,LTD.", 55);
            b8[112] = 0xae; b8[113] = 0x01; b8[114] = 0xf4; b8[115] = 0x01;        /* standby 430, max 500 (0.1 mA units) */
            for (int i = 0; i < 29; ++i) put32(rx + 4 * i, out[i]);
        } else if (cmd == 9) {                                                     /* get condition -> data transfer (8): function, buttons, triggers, stick */
            put32(rx, 8u | ((uint32_t)src << 8) | ((devaddr | units) << 16) | (3u << 24)); put32(rx + 4, 0x01000000u);
            put32(rx + 8, (pad_btn[port] & 0xffff) | (((pad_ax[port] >> 16) & 0xff) << 16) | (((pad_ax[port] >> 24) & 0xff) << 24));      /* buttons (active low), right trigger, left trigger */
            put32(rx + 12, ((pad_ax[port] >> 8) & 0xff) | ((pad_ax[port] & 0xff) << 8) | 0x80800000u);                                 /* stick X, stick Y, second stick centred */
        } else put32(rx, 0xffffffffu);                                             /* unsupported command: unknown-command response */
        if (h & 0x80000000u) break;
        p += 12 + 4 * words;                                                       /* descriptor: header, receive address, then the command frame (header + data words) */
    }
    SBREG(0x005f6c18u) = 0;                                                         /* SB_MDST: transfer finished (the game polls it) */
    schedule(rc_ticks + DMA_TICKS, EV_BIT, 1u << 12);
}
RC_EXPORT_HW void rc_set_pad(int port, uint32_t buttons, uint32_t ltrig, uint32_t rtrig, uint32_t jx, uint32_t jy) {
    pad_btn[port & 3] = buttons & 0xffff; pad_ax[port & 3] = ((ltrig & 255) << 24) | ((rtrig & 255) << 16) | ((jx & 255) << 8) | (jy & 255);
}

/* ---- memory ---- */
static uint32_t rd_bytes(const uint8_t* b, int size) { uint32_t v = 0; memcpy(&v, b, size); return v; }
static void ensure_mem(void) {                                                  /* runs on every MMIO access: read the environment once */
    static int inited;
    if (inited) return; inited = 1;
    aica_log = getenv("RC_AICA_LOG") != NULL;
    if (!rc_vram) { rc_vram = (uint8_t*)calloc(1, 0x800000); rc_aram = (uint8_t*)calloc(1, 0x200000); }
}
static uint32_t spg_status(void) {
    uint64_t in = rc_ticks % FRAME_TICKS; uint32_t line = (uint32_t)(in * 525 / FRAME_TICKS);
    return (line & 0x3ff) | (in < VBLANK_TICKS ? 0x1000u : 0) | ((in * 1000 / FRAME_TICKS & 1) ? 0x2000u : 0);
}
static uint64_t cycles_tmu(void) { return rc_ticks * 5 / 12; }   /* TMU counts at 50 MHz: 833,333 per frame */
static uint32_t tmu_cnt(uint32_t a) {
    int ch = (a - 0xffd8000cu) / 12; uint32_t tstr = oc_slot(0xffd80004u)->v, cor = oc_slot(0xffd80008u + 12 * ch)->v;
    if (!(tstr & (1u << ch))) return oc_slot(a)->v;
    uint64_t n = (uint64_t)cor + 1; uint64_t el = cycles_tmu() >> (2 * (oc_slot(0xffd80010u + 12 * ch)->v & 3) * 0);   /* prescaler 4 is the BIOS default and the source's clock */
    return (uint32_t)(cor - (el % n));
}

/* The user's own 2 MB BIOS image (optional): only the ROM font at 0x00100000 is read from it. Without it ROM reads return 0 and fallback text is used. */
static uint8_t rc_bios_rom[0x200000]; static int rc_bios_on;
RC_EXPORT_HW void rc_set_bios(const uint8_t* d, size_t n) { if (n > sizeof rc_bios_rom) n = sizeof rc_bios_rom; memcpy(rc_bios_rom, d, n); rc_bios_on = 1; }
uint32_t rc_mmio_rd(RcCtx* c, uint32_t a, int size) {
    ++rc_mmio_rds; (void)c; ensure_mem(); seen_note(a, 0);
    if ((a >> 29) == 7) {                                                       /* P4: store queues, cache arrays, on-chip registers */
        if (a >= 0xe0000000u && a < 0xe4000000u) return sq[(a >> 5) & 1][(a >> 2) & 7];
        if (a >= 0xf0000000u && a < 0xf8000000u) return 0;
        if (a >= 0xffd8000cu && a <= 0xffd8002cu && ((a - 0xffd8000cu) % 12) == 0) return tmu_cnt(a);
        if (a == 0xffd8002cu) return 0;
        return oc_slot(a & ~3u)->v >> (8 * (a & 3)) & (size == 4 ? 0xffffffffu : (1u << (8 * size)) - 1);
    }
    uint32_t p = a & 0x1fffffffu;
    if (p >= 0x0c000000u && p < 0x10000000u) return rd_bytes(rc_ram + (p & 0xffffff), size);
    if (p < 0x00200000u && rc_bios_on) return rd_bytes(rc_bios_rom + p, size);
    if (p >= 0x04000000u && p < 0x06000000u) return rd_bytes(rc_vram + (p & 0x7fffff), size);
    if (p >= 0x00800000u && p < 0x00a00000u) { if (aica_log) { static int nr; if (nr++ < 40 || nr % 2000 == 0) fprintf(stderr, "aram r%u %06x = %08x  t=%llu\n", size, p - 0x00800000u, rd_bytes(rc_aram + (p - 0x00800000u), size), (unsigned long long)rc_ticks); } return rd_bytes(rc_aram + (p - 0x00800000u), size); }
    if (p >= 0x00700000u && p < 0x00710000u) return rd_bytes(aica + (p - 0x00700000u), size);
    if (p >= 0x005f6000u && p < 0x005f8000u) {
        if (p == 0x005f689cu) return 0x0b;                      /* SB_SBREV: Holly bus revision of a retail console */
        if (p == 0x005f6878u) return 0x12;                      /* SB_G2ID */
        if (p == 0x005f6900u) return ISTNRM | (ISTEXT ? 0x40000000u : 0) | (ISTERR ? 0x80000000u : 0);
        return rd_bytes((uint8_t*)sb + (p - 0x005f6000u), size);
    }
    if (p >= 0x005f8000u && p < 0x005fa000u) {
        if (p == 0x005f8000u) return 0x17fd11dbu;
        if (p == 0x005f8004u) return 0x00000011u;
        if (p == 0x005f810cu) return spg_status();
        return rd_bytes((uint8_t*)pvr + (p - 0x005f8000u), size);
    }
    if (p >= 0x10000000u && p < 0x14000000u) return 0;
    return oc_slot(p & ~3u)->v >> (8 * (p & 3)) & (size == 4 ? 0xffffffffu : (1u << (8 * size)) - 1);
}

static void wr_bytes(uint8_t* b, uint32_t v, int size) { memcpy(b, &v, size); }
static int aica_reset_bit(void) { uint32_t v; memcpy(&v, aica + 0x2c00, 4); return (int)(v & 1); }
static void sb_write(uint32_t p, uint32_t v, int size) {
    uint32_t* r = &SBREG(p);
    if (p == 0x005f6900u) { ISTNRM &= ~v; return; }
    if (p == 0x005f6908u) { ISTERR &= ~v; return; }
    wr_bytes((uint8_t*)sb + (p - 0x005f6000u), v, size);
    (void)r;
    if ((p >= 0x005f6910u && p < 0x005f6940u) || p == 0x005f6900u) irq_soon();
    if (p == 0x005f6c18u && (v & 1) && SBREG(0x005f6c14u)) maple_run();         /* Maple DMA start */
    if (p == 0x005f6808u && (v & 1)) {                                               /* SB_C2DST: ch2 DMA, SH-4 DMAC SAR2 -> SB_C2DSTAT (TA FIFO or texture memory) */
        uint32_t src = oc_slot(0xffa00020u)->v & 0x1fffffffu, dst = SBREG(0x005f6800u) & 0x1fffffffu, len = SBREG(0x005f6804u) & 0x00ffffffu;
        for (uint32_t i = 0; i + 4 <= len; i += 4) { uint32_t w = RC_INRAM(src + i) ? get32(src + i) : 0; if (dst >= 0x10000000u && dst < 0x10800000u) { uint8_t t[4]; memcpy(t, &w, 4); ta_write(t, 4); } else if (dst >= 0x11000000u && dst < 0x12000000u) memcpy(rc_vram + ((dst + i) & 0x7ffffc), &w, 4); else if (RC_INRAM(dst + i)) memcpy(rc_ram + RC_RAMOFF(dst + i), &w, 4); }
        SBREG(0x005f6808u) = 0; SBREG(0x005f680cu) = 0;
        schedule(rc_ticks + DMA_TICKS, EV_BIT, 1u << 19);                           /* ISTNRM bit 19: PVR (ch2) DMA end */
    }
    if (p == 0x005f7818u && (v & 1) && SBREG(0x005f7814u)) {                      /* G2 AICA DMA start */
        uint32_t aaddr = SBREG(0x005f7800u) & 0x001ffffcu, saddr = SBREG(0x005f7804u) & 0x1fffffffu, len = SBREG(0x005f7808u) & 0x7fffffffu;
        if (aica_log) fprintf(stderr, "g2dma %s aram %06x ram %08x len %u  t=%llu\n", (SBREG(0x005f780cu) & 1) ? "read" : "write", aaddr, saddr, len, (unsigned long long)rc_ticks);
        if (SBREG(0x005f780cu) & 1) { for (uint32_t i = 0; i < len; ++i) if (RC_INRAM(saddr + i)) rc_ram[RC_RAMOFF(saddr + i)] = rc_aram[(aaddr + i) & 0x1fffff]; }
        else { for (uint32_t i = 0; i < len; ++i) if (RC_INRAM(saddr + i)) rc_aram[(aaddr + i) & 0x1fffff] = rc_ram[RC_RAMOFF(saddr + i)]; }
        SBREG(0x005f7818u) = 0; if (SBREG(0x005f7808u) & 0x80000000u) SBREG(0x005f7814u) = 0;
        schedule(rc_ticks + DMA_TICKS, EV_BIT, 1u << 15);
    }
}
static void pvr_write(uint32_t p, uint32_t v, int size) {
    wr_bytes((uint8_t*)pvr + (p - 0x005f8000u), v, size);
    if (p == 0x005f8014u) start_render();                                          /* STARTRENDER */
    if (p == 0x005f8144u && (v & 0x80000000u)) ta_reset();                          /* TA_LIST_INIT */
    if (p == 0x005f8160u) ta_cur_list = -1;                                         /* TA_LIST_CONT */
}

void rc_mmio_wr(RcCtx* c, uint32_t a, uint32_t v, int size) {
    (void)c; ensure_mem(); seen_note(a, 1);
    if ((a >> 29) == 7) {
        if (a >= 0xe0000000u && a < 0xe4000000u) { sq[(a >> 5) & 1][(a >> 2) & 7] = v; return; }
        if (a >= 0xf0000000u && a < 0xf8000000u) return;                            /* cache address/data arrays */
        Slot* s = oc_slot(a & ~3u); s->n++;
        if (size == 4) s->v = v; else { int sh = 8 * (a & 3); uint32_t m = ((1u << (8 * size)) - 1) << sh; s->v = (s->v & ~m) | ((v << sh) & m); }
        if (a == 0xffd80004u) { /* TSTR: counters restart from TCOR */ }
        return;
    }
    uint32_t p = a & 0x1fffffffu;
    if (p >= 0x0c000000u && p < 0x10000000u) { wr_bytes(rc_ram + (p & 0xffffff), v, size); return; }
    if (p >= 0x04000000u && p < 0x06000000u) { wr_bytes(rc_vram + (p & 0x7fffff), v, size); return; }
    if (p >= 0x00800000u && p < 0x00a00000u) { if (aica_log) fprintf(stderr, "aram w%u %06x = %08x  t=%llu\n", size, p - 0x00800000u, v, (unsigned long long)rc_ticks); wr_bytes(rc_aram + (p - 0x00800000u), v, size); return; }
    if (p >= 0x00700000u && p < 0x00710000u) {
        if (aica_log) fprintf(stderr, "aica w%u %04x = %08x  t=%llu\n", size, p - 0x00700000u, v, (unsigned long long)rc_ticks);
        uint32_t old; memcpy(&old, aica + 0x2c00, 4);
        wr_bytes(aica + (p - 0x00700000u), v, size);
        if (p == 0x00702c00u) {                                                 /* AICA ARM reset: bit 0 set holds the ARM7 in reset */
            uint32_t now; memcpy(&now, aica + 0x2c00, 4);
            uint32_t mb = 0;
            if (now & 1) mb = 0xffu;                                            /* held in reset: not started (driver entry sets *0xf8 = 0xff) */
            else if (old & 1) schedule(rc_ticks + ARM_BOOT_TICKS, EV_ARM_EXEC, 0);   /* released: driver init ends with *0xf8 = 'EXEC' (MANATEE.DRV FUN_00000100) */
            if (mb) memcpy(rc_aram + 0xf8, &mb, 4);
        }
        return;
    }
    if (p >= 0x005f6000u && p < 0x005f8000u) { sb_write(p, v, size); return; }
    if (p >= 0x005f8000u && p < 0x005fa000u) { pvr_write(p, v, size); return; }
    if (p >= 0x10000000u && p < 0x10800000u) { uint8_t t[4]; memcpy(t, &v, 4); ta_write(t, size == 4 ? 4 : 0); return; }   /* TA polygon FIFO */
    if (p >= 0x11000000u && p < 0x12000000u) { wr_bytes(rc_vram + (p & 0x7fffff), v, size); return; }                 /* texture memory */
    Slot* s = oc_slot(p & ~3u); s->n++; s->v = v;
}

void rc_pref_sq(RcCtx* c, uint32_t a) {
    ensure_mem();
    int bank = (a >> 5) & 1; uint32_t qacr = oc_slot(bank ? 0xff00003cu : 0xff000038u)->v;
    uint32_t dest = ((qacr & 0x1c) << 24) | (a & 0x03ffffe0u);
    uint8_t b[32]; memcpy(b, sq[bank], 32);
    if (dest >= 0x10000000u && dest < 0x10800000u) { ta_write(b, 32); return; }
    if (dest >= 0x11000000u && dest < 0x12000000u) { memcpy(rc_vram + (dest & 0x7fffe0), b, 32); return; }
    if (dest >= 0x10800000u && dest < 0x11000000u) return;                           /* YUV converter: unused by this game */
    if (dest >= 0x0c000000u && dest < 0x10000000u) { memcpy(rc_ram + (dest & 0xffffe0), b, 32); return; }
    if (dest >= 0x04000000u && dest < 0x06000000u) { memcpy(rc_vram + (dest & 0x7fffe0), b, 32); return; }
    if (dest >= 0x00800000u && dest < 0x00a00000u) { if (aica_log) { uint32_t w[8]; memcpy(w, b, 32); fprintf(stderr, "sqaram %06x = %08x %08x %08x %08x %08x %08x %08x %08x  t=%llu\n", dest - 0x00800000u, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], (unsigned long long)rc_ticks); fflush(stderr); } memcpy(rc_aram + (dest - 0x00800000u), b, 32); return; }
    for (int i = 0; i < 8; ++i) rc_mmio_wr(c, dest + 4 * i, sq[bank][i], 4);
}

/* ---- time, events, delivery ---- */
int rc_hw_on;
void rc_hw_reset(void) {
    ensure_mem(); memset(sb, 0, sizeof sb); memset(pvr, 0, sizeof pvr); memset(aica, 0, sizeof aica); memset(oc, 0, sizeof oc); memset(seen, 0, sizeof seen);
    nev = 0; rc_frames = 0; nframes = 0; ta_reset(); next_vbl_in = FRAME_TICKS; next_vbl_out = FRAME_TICKS + VBLANK_TICKS; irq_depth = 0; rc_irq_unbalanced = 0;
    memset(rc_ta_ends, 0, sizeof rc_ta_ends); rc_ta_units = 0; rc_hw_on = 1;
}

extern uint32_t rc_irq_first_off, rc_irq_first_was, rc_irq_first_now;
static void deliver(RcCtx* c, uint32_t pc, int lvl) {
    RcCtx before = *c;
    c->ssr = c->sr; c->spc = pc;
    rc_set_sr(c, c->sr | 0x70000000u);                       /* hardware entry: MD, RB, BL set; IMASK unchanged */
    oc_slot(0xff000028u)->v = 0x200u + 0x20u * (15 - lvl);   /* INTEVT */
    ++irq_depth;
    rc_enter(c, c->vbr + 0x600u, c->pr);                      /* the game's own copy of the entry stub: ends in rte */
    --irq_depth;
    if (memcmp(&before, c, offsetof(RcCtx, ssr)) != 0) {      /* an unbalanced stub would corrupt the interrupted code */
        if (!rc_irq_unbalanced++) { rc_irq_first_bad = pc; const uint32_t* x = (const uint32_t*)&before; const uint32_t* y = (const uint32_t*)c;
            for (size_t k = 0; k < offsetof(RcCtx, ssr) / 4; ++k) if (x[k] != y[k]) { rc_irq_first_off = (uint32_t)k; rc_irq_first_was = x[k]; rc_irq_first_now = y[k]; break; } }
        *c = before;
    }
}

void rc_hw_event(RcCtx* c) {
    uint32_t pc = rc_tick_pc[(rc_ticks - 1) & 63]; uint64_t now = rc_ticks;
    while (next_vbl_in <= now) {
        next_vbl_in += FRAME_TICKS; ++rc_frames; raise_nrm(1u << 3);
        if ((SBREG(0x005f6c10u) & 1) && SBREG(0x005f6c14u)) maple_run();                       /* vblank-triggered Maple DMA */
        if (rc_frame_cb && rc_frame_cb((int)rc_frames)) rc_bad(c, pc, "stopped by the host", (uint32_t)rc_frames);
    }
    while (next_vbl_out <= now) { next_vbl_out += FRAME_TICKS; raise_nrm(1u << 4); }
    for (int i = 0; i < nev; ) {
        if (ev[i].when > now) { ++i; continue; }
        int k = ev[i].kind; uint32_t a = ev[i].arg; ev[i] = ev[--nev];
        if (k == EV_RENDER_DONE) raise_nrm(7u);                                                 /* end of render: video, ISP, TSP */
        else if (k == EV_BIT) raise_nrm(a);
        else if (k == EV_ARM_EXEC) { uint32_t e = 0x43455845u; if (!(aica_reset_bit())) memcpy(rc_aram + 0xf8, &e, 4); }
    }
    int lvl = rc_hw_irq_level();
    if (lvl && !(c->sr & 0x10000000u) && lvl > (int)((c->sr >> 4) & 15)) deliver(c, pc, lvl);
    uint64_t nx = next_vbl_in < next_vbl_out ? next_vbl_in : next_vbl_out;
    for (int i = 0; i < nev; ++i) if (ev[i].when < nx) nx = ev[i].when;
    if (rc_hw_irq_level() && !(c->sr & 0x10000000u) && rc_hw_irq_level() > (int)((c->sr >> 4) & 15)) nx = rc_ticks + 1;   /* a second source is pending */
    rc_next_event = nx > rc_ticks ? nx : rc_ticks + 1;
}
RC_EXPORT_HW uint64_t rc_frame_no(void) { return rc_frames; }
RC_EXPORT_HW uint32_t rc_ta_end_count(int l) { return rc_ta_ends[l & 7]; }
RC_EXPORT_HW uint32_t rc_ta_unit_count(void) { return rc_ta_units; }
RC_EXPORT_HW int rc_irq_bad(void) { return rc_irq_unbalanced; }
uint32_t rc_irq_first_off, rc_irq_first_was, rc_irq_first_now;
RC_EXPORT_HW uint32_t rc_irq_bad_info(int i) { return i == 0 ? rc_irq_first_off : i == 1 ? rc_irq_first_was : rc_irq_first_now; }
RC_EXPORT_HW uint32_t rc_irq_bad_pc(void) { return rc_irq_first_bad; }
RC_EXPORT_HW uint32_t rc_hw_reg(uint32_t phys) { if (phys >= 0x005f6000u && phys < 0x005f8000u) return SBREG(phys); if (phys >= 0x005f8000u && phys < 0x005fa000u) return PVRREG(phys); return 0; }
RC_EXPORT_HW void rc_set_frame_cb(int (*cb)(int)) { rc_frame_cb = cb; }

RC_EXPORT_HW const uint8_t* rc_vram_ptr(void) { ensure_mem(); return rc_vram; }
RC_EXPORT_HW uint32_t rc_pvr_word(uint32_t phys) { ensure_mem(); return phys >= 0x005f8000u && phys < 0x005fa000u ? PVRREG(phys) : 0; }

/* Host access to the AICA memories (the sound path: tools/recomp/sound.py runs the ARM7 driver on them). */
RC_EXPORT uint8_t* rc_aram_ptr(void) { if (!rc_aram) rc_aram = (uint8_t*)calloc(1, 0x200000); return rc_aram; }
RC_EXPORT uint8_t* rc_aica_regs_ptr(void) { return aica; }
