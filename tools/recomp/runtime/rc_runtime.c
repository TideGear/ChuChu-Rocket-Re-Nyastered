/* Harness runtime for the S2 differential test (docs/recomp.md): RAM, dispatcher, hooks and error capture.
   Built with the locally generated translation into a DLL that tools/recomp/rcbackend.py drives through ctypes.
   No hardware: any access outside main RAM is an error, as in tools/oracle/sh4.py. */
#include <setjmp.h>
#include <stdlib.h>
#include <stdio.h>
#include "rc_runtime.h"

#ifdef _WIN32
#define RC_EXPORT __declspec(dllexport)
#else
#define RC_EXPORT __attribute__((visibility("default")))
#endif

extern const uint32_t rc_table_addr[];
extern const RcFn rc_table_fn[];
extern const int rc_table_count;

#define RC_SENTINEL 0x8c0ffff0u
#define RC_MAX_HOOKS 256
#define RC_MAX_DEPTH 4000

uint8_t* rc_ram;
uint32_t rc_expect;
uint64_t rc_ticks, rc_tick_limit = ~0ull; uint32_t rc_tick_pc[64];
static RcCtx ctx;
static jmp_buf bail;
static int depth;
static uint32_t hook_addr[RC_MAX_HOOKS];
static int hook_count;
typedef void (*RcHookCb)(uint32_t addr);
static RcHookCb hook_cb;
static struct { uint32_t pc, value; char what[96]; } err;
static uint64_t ncalls;
static int trace_on;
static uint32_t trace_log[64][3]; static int trace_n;

static uint32_t canon(uint32_t a) { return (a & 0x1fffffffu) | 0x80000000u; }

void rc_bad(RcCtx* c, uint32_t pc, const char* what, uint32_t value) {
    (void)c;
    err.pc = pc; err.value = value;
    snprintf(err.what, sizeof err.what, "%s", what);
    longjmp(bail, 1);
}

uint32_t rc_mmio_rd(RcCtx* c, uint32_t a, int size) { (void)size; rc_bad(c, 0, "read outside main RAM", a); return 0; }
void rc_mmio_wr(RcCtx* c, uint32_t a, uint32_t v, int size) { (void)v; (void)size; rc_bad(c, 0, "write outside main RAM", a); }
void rc_pref(RcCtx* c, uint32_t a) { if ((a >> 26) == (0xe0000000u >> 26)) rc_bad(c, 0, "store-queue flush", a); }
void rc_sleep(RcCtx* c, uint32_t pc) { rc_bad(c, pc, "sleep", 0); }

void rc_check_return(RcCtx* c, uint32_t pc, uint32_t expected) {
    if (canon(c->pr) != canon(expected)) {
        char msg[96]; snprintf(msg, sizeof msg, "rts to a different address than the caller's (entry pr %08x)", expected);
        rc_bad(c, pc, msg, c->pr);
    }
}

static RcFn lookup(uint32_t a) {
    int lo = 0, hi = rc_table_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (rc_table_addr[mid] == a) return rc_table_fn[mid];
        if (rc_table_addr[mid] < a) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

static void enter(RcCtx* c, uint32_t addr, uint32_t expect) {
    uint32_t a = canon(addr);
    for (int i = 0; i < hook_count; ++i)
        if (hook_addr[i] == a) { if (hook_cb) hook_cb(a); return; }   /* like sh4.py: the hook runs, then pc = pr */
    if (a == RC_SENTINEL) return;
    RcFn f = lookup(a);
    if (!f) rc_bad(c, 0, "no translated function at address", a);
    if (++depth > RC_MAX_DEPTH) rc_bad(c, a, "call depth limit", depth);
    ++ncalls; rc_expect = expect;
    if (trace_on) { trace_log[trace_n & 63][0] = a; trace_log[trace_n & 63][1] = c->pr; trace_log[trace_n & 63][2] = depth; ++trace_n; }
    f(c);
    --depth;
}

void rc_call_addr(RcCtx* c, uint32_t addr) { enter(c, addr, c->pr); }
void rc_dispatch(RcCtx* c, uint32_t addr) { enter(c, addr, c->pr); }
void rc_tail_addr(RcCtx* c, uint32_t addr, uint32_t ret) { enter(c, addr, ret); }
void rc_tail_dispatch(RcCtx* c, uint32_t addr, uint32_t ret) { enter(c, addr, ret); }

/* ---- exported API ---- */
RC_EXPORT RcCtx* rc_ctx(void) { return &ctx; }
RC_EXPORT uint8_t* rc_ram_ptr(void) {
    if (!rc_ram) rc_ram = (uint8_t*)calloc(1, 0x01000000);
    return rc_ram;
}
RC_EXPORT int rc_fn_count(void) { return rc_table_count; }
RC_EXPORT void rc_set_hook_cb(RcHookCb cb) { hook_cb = cb; }
RC_EXPORT void rc_clear_hooks(void) { hook_count = 0; }
RC_EXPORT int rc_add_hook(uint32_t addr) {
    if (hook_count >= RC_MAX_HOOKS) return -1;
    hook_addr[hook_count++] = canon(addr);
    return 0;
}
RC_EXPORT const char* rc_err_what(void) { return err.what; }
RC_EXPORT uint32_t rc_err_pc(void) { return err.pc; }
RC_EXPORT uint32_t rc_err_value(void) { return err.value; }
RC_EXPORT void rc_set_trace(int on) { trace_on = on; trace_n = 0; }
RC_EXPORT int rc_trace_get(int i, uint32_t* out) { int n = trace_n < 64 ? trace_n : 64; if (i >= n) return 0; int k = (trace_n - n + i) & 63; out[0] = trace_log[k][0]; out[1] = trace_log[k][1]; out[2] = trace_log[k][2]; return 1; }
RC_EXPORT uint64_t rc_calls(void) { return ncalls; }
RC_EXPORT void rc_set_tick_limit(uint64_t n) { rc_tick_limit = n; }
RC_EXPORT uint32_t rc_tick_pc_at(int i) { return rc_tick_pc[(rc_ticks + i) & 63]; }   /* i = 0..63, oldest first */
RC_EXPORT uint64_t rc_tick_count(void) { return rc_ticks; }

/* Call addr the way sh4.py's SH4.call does: r15 near the top of RAM, pr = sentinel. Returns 0 or 1 on error. */
RC_EXPORT int rc_call(uint32_t addr) {
    rc_ram_ptr();
    ctx.r[15] = 0x8cfff000u;
    ctx.pr = RC_SENTINEL;
    depth = 0; err.what[0] = 0; rc_ticks = 0;
    if (setjmp(bail)) return 1;
    rc_call_addr(&ctx, addr);
    return 0;
}
