/* Runtime interface for C translated from the user's own 1ST_READ.BIN by tools/recomp/translate.py (docs/recomp.md).
   The translated code is generated locally and never committed; this header and rc_runtime.c are the project's own code.
   Semantics mirror tools/oracle/sh4.py, which is the differential-test reference. */
#ifndef RC_RUNTIME_H
#define RC_RUNTIME_H
#include <stdint.h>
#include <setjmp.h>
#include <string.h>
#include <math.h>

typedef struct RcCtx {
    uint32_t r[16];
    uint32_t pr, gbr, vbr, mach, macl, fpul, fpscr, sr;   /* sr: T bit 0, S bit 1, Q bit 8, M bit 9 */
    uint32_t fr[16], xf[16];
    uint32_t ssr, spc, sgr, dbr, rbank[8];
} RcCtx;

typedef void (*RcFn)(RcCtx*);
#ifdef _WIN32
#define RC_EXPORT __declspec(dllexport)
#else
#define RC_EXPORT __attribute__((visibility("default")))
#endif
#define RC_EXPORT_HW RC_EXPORT

extern uint8_t* rc_ram;   /* 16 MiB main RAM at physical 0x0C000000 */
uint32_t rc_mmio_rd(RcCtx* c, uint32_t a, int size);
void rc_mmio_wr(RcCtx* c, uint32_t a, uint32_t v, int size);
void rc_call_addr(RcCtx* c, uint32_t addr);        /* direct call through the hook check */
void rc_dispatch(RcCtx* c, uint32_t addr);          /* indirect call (jsr): the callee must rts to c->pr */
void rc_tail_addr(RcCtx* c, uint32_t addr, uint32_t ret);      /* branch into another function: keeps the caller's expected rts target */
void rc_tail_dispatch(RcCtx* c, uint32_t addr, uint32_t ret);  /* jmp through a register: same */
extern uint32_t rc_expect;                          /* the rts target a callee is entered with */
void rc_bad(RcCtx* c, uint32_t pc, const char* what, uint32_t value);
void rc_pref(RcCtx* c, uint32_t a);                 /* pref: store-queue flush when a is in 0xE0000000-0xE3FFFFFF */
void rc_sleep(RcCtx* c, uint32_t pc);
void rc_check_return(RcCtx* c, uint32_t pc, uint32_t expected);
extern uint64_t rc_ticks, rc_next_event; extern uint32_t rc_tick_pc[64];
void rc_event(RcCtx* c, uint32_t pc);              /* a device event is due, or the tick limit was reached */
/* one tick per branch-target label: the virtual clock, the interrupt check point and the loop guard */
#define RC_TICK(c, pc) do { rc_tick_pc[rc_ticks & 63] = (pc); if (++rc_ticks >= rc_next_event) rc_event(c, (pc)); } while (0)
void rc_set_sr(RcCtx* c, uint32_t v);               /* ldc to SR: swaps r0-r7 with the other bank when RB changes */
void rc_set_fpscr(RcCtx* c, uint32_t v);            /* lds to FPSCR: host flush-to-zero (DN) and rounding mode (RM) follow */
void rc_rte(RcCtx* c);                              /* rte after its delay slot: SR = SSR (bank swap) */
void rc_hw_reset(void);
void rc_sj_note(RcCtx* c, jmp_buf* jb);               /* a guest setjmp is about to run at a call site that owns the host jump buffer jb */
void rc_hw_event(RcCtx* c);                         /* advance devices to rc_ticks, raise interrupts, deliver one if allowed */
void rc_enter(RcCtx* c, uint32_t addr, uint32_t expect);   /* call a translated function (hook, relocated-code and BIOS checks included) */
extern int rc_hw_on;
int rc_hw_irq_level(void);                          /* highest pending interrupt level (0 = none) */
void rc_pref_sq(RcCtx* c, uint32_t a);
int rc_bios_call(RcCtx* c, uint32_t vector);        /* HLE of the BIOS vectors; returns 1 when handled */

#define RC_RAMOFF(a) (((a) & 0x1fffffffu) - 0x0c000000u)
extern uint64_t rc_wr_count, rc_mmio_rds;                /* stores and MMIO reads so far: the idle-loop detector compares them between visits */
void rc_idle_check(RcCtx* c, uint32_t pc);
#define RC_IDLE(c, pc) rc_idle_check((c), (pc))
#define RC_INRAM(a) (RC_RAMOFF(a) < 0x01000000u)
static inline uint32_t rd8(RcCtx* c, uint32_t a) { return RC_INRAM(a) ? rc_ram[RC_RAMOFF(a)] : rc_mmio_rd(c, a, 1); }
static inline uint32_t rd16(RcCtx* c, uint32_t a) { if (RC_INRAM(a)) { uint16_t v; memcpy(&v, rc_ram + RC_RAMOFF(a), 2); return v; } return rc_mmio_rd(c, a, 2); }
static inline uint32_t rd32(RcCtx* c, uint32_t a) { if (RC_INRAM(a)) { uint32_t v; memcpy(&v, rc_ram + RC_RAMOFF(a), 4); return v; } return rc_mmio_rd(c, a, 4); }
static inline void wr8(RcCtx* c, uint32_t a, uint32_t v) { ++rc_wr_count; if (RC_INRAM(a)) rc_ram[RC_RAMOFF(a)] = (uint8_t)v; else rc_mmio_wr(c, a, v & 0xff, 1); }
static inline void wr16(RcCtx* c, uint32_t a, uint32_t v) { ++rc_wr_count; if (RC_INRAM(a)) { uint16_t x = (uint16_t)v; memcpy(rc_ram + RC_RAMOFF(a), &x, 2); } else rc_mmio_wr(c, a, v & 0xffff, 2); }
static inline void wr32(RcCtx* c, uint32_t a, uint32_t v) { ++rc_wr_count; if (RC_INRAM(a)) memcpy(rc_ram + RC_RAMOFF(a), &v, 4); else rc_mmio_wr(c, a, v, 4); }

#define R(n) c->r[n]
#define T (c->sr & 1u)
#define SETT(x) (c->sr = (c->sr & ~1u) | ((x) ? 1u : 0u))
#define S8(v) ((uint32_t)(int32_t)(int8_t)(v))
#define S16(v) ((uint32_t)(int32_t)(int16_t)(v))
#define FRB(c) (((c)->fpscr & 0x200000u) ? (c)->xf : (c)->fr)     /* current bank */
#define XFB(c) (((c)->fpscr & 0x200000u) ? (c)->fr : (c)->xf)     /* other bank */
#define SZ (c->fpscr & 0x100000u)
#define PR_ (c->fpscr & 0x80000u)

static inline float u2f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline uint32_t f2u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline float FGET(RcCtx* c, int n) { return u2f(FRB(c)[n]); }
static inline void FSET(RcCtx* c, int n, float v) { FRB(c)[n] = f2u(v); }
static inline double DGET(RcCtx* c, int n) { uint64_t u = ((uint64_t)FRB(c)[n & ~1] << 32) | FRB(c)[n | 1]; double d; memcpy(&d, &u, 8); return d; }
static inline void DSET(RcCtx* c, int n, double d) { uint64_t u; memcpy(&u, &d, 8); FRB(c)[n & ~1] = (uint32_t)(u >> 32); FRB(c)[n | 1] = (uint32_t)u; }
static inline uint32_t* PAIRB(RcCtx* c, int k) { return (k & 1) ? XFB(c) : FRB(c); }   /* SZ=1 operand: odd = XD (other bank) */
static inline uint32_t FTRC(double v) {
    if (v != v) return 0x80000000u;
    if (v >= 2147483648.0) return 0x7fffffffu;
    if (v <= -2147483648.0) return 0x80000000u;
    return (uint32_t)(int32_t)v;
}
static inline void DIV1(RcCtx* c, int n, int m) {   /* mirrors sh4.py div1 */
    uint32_t old_q = (c->sr >> 8) & 1, M = (c->sr >> 9) & 1, Tb = c->sr & 1;
    uint32_t q = (c->r[n] >> 31) & 1; c->r[n] = (c->r[n] << 1) | Tb; uint32_t tmp0 = c->r[n], tmp1;
    if (old_q == M) { c->r[n] -= c->r[m]; tmp1 = c->r[n] > tmp0; } else { c->r[n] += c->r[m]; tmp1 = c->r[n] < tmp0; }
    q = M == 0 ? (q ? 1 - tmp1 : tmp1) : (q ? tmp1 : 1 - tmp1);
    c->sr = (c->sr & ~0x100u) | (q << 8); SETT(q == M);
}
#endif
