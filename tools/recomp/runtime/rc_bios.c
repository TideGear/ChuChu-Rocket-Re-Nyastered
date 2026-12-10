/* BIOS HLE for the recomp runtime (docs/recomp.md): the game reaches the BIOS only through five vectors (sysinfo, ROM font,
   flash, GD-ROM, system menu). The documented calling conventions are implemented here; the disc is a sector image built by
   tools/recomp/mkdisc.py from the user's extracted files. Nothing from a BIOS image is used. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rc_runtime.h"

#define SECTOR 2048
#define DATA_FAD 45150u                       /* first sector (FAD) of the high-density data track, as on a retail GD-ROM */

static FILE* disc; static uint32_t disc_sectors;
static uint8_t romfont_blank[64];
static struct { uint32_t sel, vec, a4, a5, a6, a7, ret; } log_[512]; static int nlog;
static struct Req { uint32_t cmd, p[4]; int state; uint32_t xfer; } req[16]; static int nreq;
static uint32_t dma_cb, dma_arg; static int dma_pending;
static uint32_t cmd_counts[64];

RC_EXPORT int rc_disc_load(const char* path) {
    if (disc) fclose(disc);
    disc = fopen(path, "rb"); if (!disc) return -1;
    fseek(disc, 0, SEEK_END); disc_sectors = (uint32_t)(ftell(disc) / SECTOR); return (int)disc_sectors;
}
RC_EXPORT int rc_bios_log_get(int i, uint32_t* out) { if (i >= nlog) return 0; out[0] = log_[i].vec; out[1] = log_[i].sel; out[2] = log_[i].a4; out[3] = log_[i].a5; out[4] = log_[i].a6; out[5] = log_[i].a7; out[6] = log_[i].ret; return 1; }
RC_EXPORT uint32_t rc_bios_cmd_count(int c) { return cmd_counts[c & 63]; }

static void w32(uint32_t a, uint32_t v) { rc_mmio_wr(0, a, v, 4); }
static uint32_t r32(uint32_t a) { return rc_mmio_rd(0, a, 4); }

static uint32_t gd_ring[64][4]; static int gd_n;   /* every GD request: cmd, p0, p1, p2 */
RC_EXPORT int rc_gd_ring_get(int i, uint32_t* o) { if (i >= gd_n || i >= 64) return 0; memcpy(o, gd_ring[i], 16); return 1; }
static uint32_t cdda_ev[4096][4]; static int cdda_n;   /* CD audio requests in order: cmd, p0, p1, p2 */
RC_EXPORT int rc_cdda_count(void) { return cdda_n; }
RC_EXPORT int rc_cdda_get(int i, uint32_t* o) { if (i < 0 || i >= cdda_n) return 0; memcpy(o, cdda_ev[i], 16); return 1; }
static uint32_t rd_le32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static int read_sectors(uint32_t fad, uint32_t count, uint32_t dest) {
    if (!disc || fad < DATA_FAD) return -1;
    uint8_t buf[SECTOR];
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t s = fad - DATA_FAD + i; if (s >= disc_sectors) return -1;
        fseek(disc, (long)s * SECTOR, SEEK_SET); if (fread(buf, 1, SECTOR, disc) != SECTOR) return -1;
        uint32_t d = dest + i * SECTOR;
        if (RC_INRAM(d) && RC_INRAM(d + SECTOR - 1)) memcpy(rc_ram + RC_RAMOFF(d), buf, SECTOR);                  /* main RAM: one copy per sector */
        else for (int k = 0; k < SECTOR; k += 4) rc_mmio_wr(0, d + k, rd_le32(buf + k), 4);                      /* VRAM / other: a word at a time */
    }
    return 0;
}

static void gd_toc(uint32_t area, uint32_t dest) {
    uint32_t t[102]; memset(t, 0, sizeof t);
    if (area == 0) {                                               /* low-density area: data track 1, audio track 2 */
        t[0] = 0x41000000u | 150u; t[1] = 0x01000000u | 0x00004650u; t[99] = 0x41010000u; t[100] = 0x01020000u; t[101] = 0x01000000u | 0x00004650u + 6150u;
    } else {                                                       /* high-density area: tracks 3.. ; one data track */
        t[2] = 0x41000000u | DATA_FAD; t[99] = 0x41030000u; t[100] = 0x41030000u; t[101] = 0x01000000u | (DATA_FAD + disc_sectors);
    }
    for (int i = 0; i < 102; ++i) w32(dest + 4 * i, t[i]);
}

static void gd_exec(struct Req* q) {
    cmd_counts[q->cmd & 63]++;
    if (getenv("RC_GD_LOG")) fprintf(stderr, "gd: cmd=%u p0=%u p1=%u p2=%08x\n", q->cmd, q->p[0], q->p[1], q->p[2]);
    if (gd_n < 64) { gd_ring[gd_n][0] = q->cmd; gd_ring[gd_n][1] = q->p[0]; gd_ring[gd_n][2] = q->p[1]; gd_ring[gd_n++][3] = q->p[2]; }
    if ((q->cmd == 20 || q->cmd == 21 || q->cmd == 22 || q->cmd == 23 || q->cmd == 33) && cdda_n < 4096) { cdda_ev[cdda_n][0] = q->cmd; cdda_ev[cdda_n][1] = q->p[0]; cdda_ev[cdda_n][2] = q->p[1]; cdda_ev[cdda_n++][3] = q->p[2]; }   /* CD audio: play (20/21), pause (22), release (23), stop (33): the host plays the disc's audio tracks */
    switch (q->cmd) {
    case 16: case 17: q->state = read_sectors(q->p[0], q->p[1], q->p[2]) ? -1 : 2; q->xfer = q->p[1] * SECTOR; break;   /* PIO/DMA read: LBA(FAD), count, dest */
    case 18: gd_toc(q->p[0], q->p[1]); q->state = 2; break;       /* GETTOC */
    case 19: gd_toc(q->p[0], q->p[1]); q->state = 2; break;       /* GETTOC2 */
    case 35: {                                                      /* GETSES: session info */
        uint32_t d = q->p[1], ses = q->p[0];
        w32(d, ses == 0 ? 0x00000002u : 0x00000002u);               /* placeholder status; refined if the game uses it */
        w32(d + 0, 0x02000000u | (ses ? 3u : 1u) << 8 | (DATA_FAD >> 16 & 0xff)); q->state = 2; break; }
    case 24: case 22: case 23: case 27: case 33: case 28: case 20: case 21: q->state = 2; break;   /* init, pause, release, seek, stop, read, play */
    default: q->state = 2; break;
    }
}

/* Flash ROM: a 128 KiB blank image (0xff) with the five standard partitions {start, size}; reads/writes/deletes act on it in memory. */
static uint8_t flash_img[0x20000]; static int flash_init;
static const uint32_t flash_part[5][2] = {{0x1a000, 0x2000}, {0x18000, 0x2000}, {0x1c000, 0x4000}, {0x10000, 0x8000}, {0x00000, 0x10000}};   /* the chip's five erase sectors */
RC_EXPORT int rc_flash_load(const char* path) { FILE* f = fopen(path, "rb"); if (!f) return -1; size_t n = fread(flash_img, 1, sizeof flash_img, f); fclose(f); flash_init = 1; return (int)n; }
static uint32_t flash_call(RcCtx* c, uint32_t sel) {
    if (!flash_init) { memset(flash_img, 0xff, sizeof flash_img); flash_init = 1; }
    uint32_t a = c->r[4], b = c->r[5], n = c->r[6];
    switch (sel) {
    case 0: if (a > 4) return (uint32_t)-1; w32(b, flash_part[a][0]); w32(b + 4, flash_part[a][1]); return 0;
    case 1: if (a >= sizeof flash_img || n > sizeof flash_img - a) return (uint32_t)-1; for (uint32_t i = 0; i < n; ++i) rc_mmio_wr(0, b + i, flash_img[a + i], 1); return 0;
    case 2: if (a >= sizeof flash_img || n > sizeof flash_img - a) return (uint32_t)-1; for (uint32_t i = 0; i < n; ++i) flash_img[a + i] &= (uint8_t)rc_mmio_rd(0, b + i, 1); return 0;   /* flash can only clear bits */
    case 3: if (a >= sizeof flash_img) return (uint32_t)-1; for (int p = 0; p < 5; ++p) if (a >= flash_part[p][0] && a < flash_part[p][0] + flash_part[p][1]) memset(flash_img + flash_part[p][0], 0xff, flash_part[p][1]); return 0;   /* erase the whole sector */
    }
    return (uint32_t)-1;
}

int rc_bios_call(RcCtx* c, uint32_t a) {
    uint32_t sel = 0, vec = a;
    switch (a) {
    case 0x8c003c00u:                                              /* sysinfo: r7 = 0 init, 3 id */
        sel = c->r[7];
        if (sel == 3) c->r[0] = 0x8c000068u; else c->r[0] = 0;
        break;
    case 0x8c003b80u:                                              /* ROM font: r1 = 0 address, 1 lock, 2 unlock */
        sel = c->r[1];
        c->r[0] = sel == 0 ? 0xa0100020u : 0;
        break;
    case 0x8c003d00u:                                              /* flash: r7 = 0 info, 1 read, 2 write, 3 delete */
        sel = c->r[7]; c->r[0] = flash_call(c, sel); break;
    case 0x8c001000u: {                                            /* GD-ROM: r7 = function */
        sel = c->r[7];
        switch (sel) {
        case 0: { /* send command */
            int id = 0; for (int i = 0; i < 16; ++i) if (!req[i].cmd) { id = i + 1; break; }
            if (!id) { c->r[0] = 0; break; }
            struct Req* q = &req[id - 1]; memset(q, 0, sizeof *q); q->cmd = c->r[4];
            for (int i = 0; i < 4; ++i) q->p[i] = c->r[5] ? r32(c->r[5] + 4 * i) : 0;
            gd_exec(q); c->r[0] = (uint32_t)id; break; }
        case 1: { /* check command: r4 = id, r5 = status[4] */
            int id = (int)c->r[4]; struct Req* q = (id >= 1 && id <= 16) ? &req[id - 1] : 0;
            if (!q || !q->cmd) { c->r[0] = 0; break; }
            if (c->r[5]) { w32(c->r[5], q->state < 0 ? 1 : 0); w32(c->r[5] + 4, q->xfer); w32(c->r[5] + 8, 0); w32(c->r[5] + 12, 0); }
            c->r[0] = (uint32_t)(q->state < 0 ? -1 : 2); if (q->state != 0) q->cmd = 0; break; }
        case 2:                                                      /* exec server: a finished DMA transfer calls the game's G1 DMA-end callback */
            if (dma_pending && dma_cb) { dma_pending = 0; RcCtx save = *c; c->r[4] = dma_arg; rc_enter(c, dma_cb, c->pr); *c = save; }
            c->r[0] = 0; break;
        case 3: memset(req, 0, sizeof req); c->r[0] = 0; break;     /* init */
        case 4: if (c->r[4]) { w32(c->r[4], 2); w32(c->r[4] + 4, 0x80); } c->r[0] = 0; break;   /* check drive: standby, GD-ROM */
        case 5: dma_cb = c->r[4]; dma_arg = c->r[5]; c->r[0] = 0; break;   /* G1 DMA end callback */
        case 6: dma_pending = 1; c->r[0] = 0; break;                 /* request DMA transfer: data already delivered; the callback fires at the next exec server */
        case 7: if (c->r[5]) w32(c->r[5], 0); c->r[0] = 0; break;    /* check DMA transfer: nothing left */
        case 8: case 9: c->r[0] = 0; break;                          /* abort, reset */
        default: c->r[0] = 0; break;
        }
        break; }
    case 0x8c000800u:                                              /* system vector: r4 = 0 continue, 1 start the loaded program */
        sel = c->r[4];
        if (sel == 0) { c->r[0] = 0; break; }
        if (sel == 1) { rc_enter(c, 0x8c00e000u, c->pr); return 1; }   /* IP.BIN bootstrap 2: sets SP/VBR/FPSCR, then calls the 1ST_READ.BIN entry */
        rc_bad(c, 0, "BIOS system function not implemented", sel);
        break;
    default: return 0;
    }
    if (nlog < 512) { log_[nlog].vec = vec; log_[nlog].sel = sel; log_[nlog].a4 = c->r[4]; log_[nlog].a5 = c->r[5]; log_[nlog].a6 = c->r[6]; log_[nlog].a7 = c->r[7]; log_[nlog].ret = c->r[0]; ++nlog; }
    return 1;
}
