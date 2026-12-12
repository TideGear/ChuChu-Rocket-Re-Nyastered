/* AICA sound CPU glue, C port of AicaArm in tools/recomp/arm7_aica.py (the reference; semantics mirror it).
   The ARM7 driver runs on rc_arm7 over the recomp's sound RAM. Register-block hooks: SCIRE and voice writes are recorded
   and not stored (as in the reference), TIMA reloads Timer A, reads of 0x2d00 / SCIPD / TIMA answer from the chip state.
   Voice writes go to `voices` for the voice renderer. Built into rc.dll with the other runtime files. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rc_runtime.h"
#include "rc_arm7.h"

uint8_t* rc_aram_ptr(void);       /* rc_hw.c */
uint8_t* rc_aica_regs_ptr(void);  /* rc_hw.c */

#define LOOP 0x194u
#define TIMA 0x2890u
#define SCIEB 0x289cu
#define SCIPD 0x28a0u
#define SCIRE 0x28a4u
#define SCILV0 0x28a8u
#define SCILV1 0x28acu
#define SCILV2 0x28b0u
#define LEVEL 0x2d00u
#define BANK_TABLE 0x14000u
#define BANK_LEN 0x300u

typedef struct rc_aica_voice {
    uint32_t clock, channel, offset, size, value;   /* sample clock, channel, offset within the channel, access size, value */
} rc_aica_voice;

typedef struct rc_aica_state {
    rc_arm7 cpu;
    uint8_t regs[RC_ARM7_REG_SIZE];
    uint32_t pc;
    int64_t clock;                   /* samples run so far */
    uint32_t pend;                   /* SCIPD */
    uint32_t level;                  /* the interrupt number the FIQ handler reads at 0x2d00 */
    int64_t tim_cnt, tim_sub;
    rc_aica_voice *voices;
    uint32_t nvoices, capv;
} rc_aica_state;

static rc_aica_state A;

static uint32_t reg16(uint32_t off) { return A.regs[off] | (uint32_t)A.regs[off + 1] << 8; }

static void push_voice(uint32_t off, uint32_t size, uint32_t value) {
    rc_aica_voice *v;
    if (A.nvoices == A.capv) {
        uint32_t cap = A.capv ? A.capv * 2 : 1024;
        rc_aica_voice *p = (rc_aica_voice *)realloc(A.voices, cap * sizeof *p);
        if (!p) { fprintf(stderr, "rc_aica: out of memory\n"); abort(); }
        A.voices = p; A.capv = cap;
    }
    v = &A.voices[A.nvoices++];
    v->clock = (uint32_t)A.clock; v->channel = off / 128; v->offset = off % 128;
    v->size = size < 2 ? size : 2; v->value = value & (size >= 2 ? 0xffffu : 0xffu);
}

/* Register-block reads that the chip answers itself (AicaArm.read). */
static int io_read(void *ctx, uint32_t a, uint32_t size, uint32_t *value) {
    uint32_t off = ((a - RC_ARM7_REG_BASE) & ~3u);
    (void)ctx; (void)size;
    if (off == LEVEL) { *value = A.level; return 1; }
    if (off == SCIPD) { *value = A.pend; return 1; }
    if (off == TIMA) { *value = (uint32_t)(A.tim_cnt | (reg16(TIMA) & 0xff00)); return 1; }
    return 0;
}

/* Register-block writes, before the store (AicaArm.write): voice writes are recorded and SCIRE acks the pending bits;
   both are then stored like any other register write. */
static void io_write(void *ctx, uint32_t a, uint32_t size, uint32_t v) {
    uint32_t off = (a - RC_ARM7_REG_BASE) & ~((size < 4 ? size : 4) - 1);
    (void)ctx;
    if (off < 0x2000) push_voice(off, size, v);
    else if (off == SCIRE) A.pend &= ~(v & 0xffffu) & 0xffffu;
}

/* After a stored write: a TIMA write restarts Timer A's prescaler and counter. */
static void io_post(void *ctx, uint32_t a, uint32_t size) {
    uint32_t off = (a - RC_ARM7_REG_BASE) & ~((size < 4 ? size : 4) - 1);
    (void)ctx;
    if (off == TIMA || off == TIMA + 1) { A.tim_cnt = reg16(TIMA) & 0xff; A.tim_sub = 0; }
}

static int64_t timer_event_in(void) {
    int64_t step = (int64_t)1 << ((reg16(TIMA) >> 8) & 7);
    return (256 - A.tim_cnt) * step - A.tim_sub;
}

static void advance_clock(int64_t n) {
    uint32_t w = reg16(TIMA);
    int64_t step = (int64_t)1 << ((w >> 8) & 7), reload = w & 0xff, total, ticks;
    A.clock += n;
    total = A.tim_sub + n; ticks = total / step; A.tim_sub = total % step;
    while (ticks) {
        int64_t room = 256 - A.tim_cnt;
        if (ticks >= room) { ticks -= room; A.tim_cnt = reload; A.pend |= 1u << 6; }
        else { A.tim_cnt += ticks; ticks = 0; }
    }
}

static uint32_t fiq_level(void) {
    uint32_t p = A.pend & reg16(SCIEB);
    if (!p) return 0;
    return ((reg16(SCILV0) & p) ? 1u : 0u) | ((reg16(SCILV1) & p) ? 2u : 0u) | ((reg16(SCILV2) & p) ? 4u : 0u);
}

/* Takes the FIQ when it is unmasked; returns the pc to continue at. */
static uint32_t take_fiq(uint32_t pc) {
    uint32_t lvl = fiq_level();
    if (lvl && !(A.cpu.cpsr_low & 0x40)) {
        A.level = lvl;
        return rc_arm7_enter_exception(&A.cpu, 0x11, 0x1c, pc, 4);
    }
    return pc;
}

RC_EXPORT void rc_aica_init(void) {
    memset(&A, 0, sizeof A);
    memcpy(A.regs, rc_aica_regs_ptr(), sizeof A.regs);
    rc_arm7_init(&A.cpu, rc_aram_ptr(), A.regs);
    A.cpu.io_ctx = &A; A.cpu.io_read = io_read; A.cpu.io_write = io_write; A.cpu.io_post = io_post;
    free(A.voices); A.voices = NULL; A.nvoices = A.capv = 0;
}

/* The driver's own startup, from reset to the main loop; the game's bank table (pointer, length pairs) is kept across it. */
RC_EXPORT int rc_aica_start(void) {
    uint8_t table[BANK_LEN];
    uint8_t *ram = rc_aram_ptr();
    int st;
    memcpy(table, ram + BANK_TABLE, BANK_LEN);
    st = rc_arm7_run(&A.cpu, 0, LOOP, 2000000);
    memcpy(ram + BANK_TABLE, table, BANK_LEN);
    if (st != RC_ARM7_OK) return st;
    A.pc = LOOP;
    return RC_ARM7_OK;
}

/* Runs the chip for `samples` samples of 44.1 kHz time. Idle main-loop passes are skipped to the next timer event. */
RC_EXPORT int rc_aica_advance(uint32_t samples) {
    int64_t end = A.clock + samples;
    uint32_t pc = A.pc;
    uint64_t last_stores = ~(uint64_t)0;
    uint32_t budget = 0;
    while (A.clock < end) {
        if (pc == LOOP) {
            if (A.cpu.ram_stores == last_stores && !(A.pend & reg16(SCIEB))) {
                int64_t nxt = timer_event_in(), left = end - A.clock;
                if (nxt > left) nxt = left;
                if (nxt < 1) nxt = 1;
                advance_clock(nxt);
                last_stores = A.cpu.ram_stores;
                pc = take_fiq(pc);
                continue;
            }
            last_stores = A.cpu.ram_stores;
        }
        if (rc_arm7_step(&A.cpu, &pc) != RC_ARM7_OK) { A.pc = pc; return RC_ARM7_ERR; }
        if (++budget >= 400) {                       /* 45 MHz / 44.1 kHz, about 2.5 cycles per instruction */
            advance_clock(1); budget = 0;
            pc = take_fiq(pc);
        }
    }
    A.pc = pc;
    return RC_ARM7_OK;
}

RC_EXPORT int64_t rc_aica_clock(void) { return A.clock; }
RC_EXPORT uint32_t rc_aica_voice_count(void) { return A.nvoices; }
RC_EXPORT rc_aica_voice *rc_aica_voices(void) { return A.voices; }
