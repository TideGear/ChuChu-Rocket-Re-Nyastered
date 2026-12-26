/* Runtime core for the translated game (docs/recomp.md): dispatcher, hooks, relocated-code resolver, register-bank and FPU-mode
   helpers, virtual-clock events and the exported API that tools/recomp/rcbackend.py drives through ctypes.
   Harness mode (rc_hw_on = 0): no hardware, any access outside main RAM is an error, as in tools/oracle/sh4.py.
   Machine mode (rc_boot): the device model in rc_hw.c and the BIOS HLE in rc_bios.c are active. */
#include <setjmp.h>
#include <stdlib.h>
#include <setjmp.h>
#include <stdio.h>
#if defined(__SSE__)
#include <xmmintrin.h>
#endif
#include "rc_runtime.h"

extern const uint32_t rc_table_addr[];
extern const RcFn rc_table_fn[];
extern const int rc_table_count;

#define RC_SENTINEL 0x8c0ffff0u
#define RC_MAX_HOOKS 256
#define RC_MAX_DEPTH 4000

uint8_t* rc_ram;
uint32_t rc_expect;
uint64_t rc_ticks, rc_next_event = ~0ull, rc_tick_limit = ~0ull; uint32_t rc_tick_pc[64];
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
static uint32_t trace_log[4096][6]; static int trace_n;
static uint32_t trace_only, trace_scope; static int scope_depth;
RC_EXPORT void rc_set_trace_scope(uint32_t a) { trace_scope = a; scope_depth = 0; }
   /* when set, only calls to this function are recorded (any depth) */
RC_EXPORT void rc_set_trace_only(uint32_t a) { trace_only = a; }
static void trace_rec(uint32_t a, uint32_t pr, int d, uint32_t x, uint32_t y, uint32_t z) { uint32_t* t = trace_log[trace_n & 4095]; t[0] = a; t[1] = pr; t[2] = (uint32_t)d; t[3] = x; t[4] = y; t[5] = z; ++trace_n; }

static uint32_t canon(uint32_t a) { return (a & 0x1fffffffu) | 0x80000000u; }

void rc_bad(RcCtx* c, uint32_t pc, const char* what, uint32_t value) {
    (void)c;
    err.pc = pc; err.value = value;
    snprintf(err.what, sizeof err.what, "%s", what);
    longjmp(bail, 1);
}

/* ---- machine-state helpers used by translated code ---- */
void rc_fpu_mode(uint32_t fpscr) {
#if defined(__SSE__) && !defined(__EMSCRIPTEN__)   /* wasm has no MXCSR: the web build keeps the default rounding and denormals */
    unsigned m = _mm_getcsr() & ~((3u << 13) | (1u << 15) | (1u << 6));
    if ((fpscr & 3) == 1) m |= 3u << 13;                       /* RM=1: round toward zero (interrupt handlers run this way) */
    if (fpscr & 0x40000u) m |= (1u << 15) | (1u << 6);          /* DN=1: denormals flush to zero, as on the SH-4 */
    _mm_setcsr(m);
#else
    (void)fpscr;
#endif
}
void rc_set_fpscr(RcCtx* c, uint32_t v) { c->fpscr = v & 0x003fffffu; if (rc_hw_on) rc_fpu_mode(c->fpscr); }
void rc_set_sr(RcCtx* c, uint32_t v) {
    v &= 0x700083f3u;
    if ((c->sr ^ v) & 0x20000000u) for (int i = 0; i < 8; ++i) { uint32_t t = c->r[i]; c->r[i] = c->rbank[i]; c->rbank[i] = t; }
    c->sr = v;
    if (rc_hw_on && rc_hw_irq_level()) rc_next_event = rc_ticks + 1;   /* unmasking may release a pending interrupt */
}
void rc_rte(RcCtx* c) { rc_set_sr(c, c->ssr); }

uint64_t rc_wr_count, rc_mmio_rds, rc_idle_skipped;
RC_EXPORT uint64_t rc_idle_skipped_ticks(void) { return rc_idle_skipped; }
/* Idle-loop skip. At a registered loop head (idle.txt) a visit that finds the whole context, the store count and the MMIO read count equal to the
   previous visit proves the loop is waiting for an event (RAM only changes by stores or by events). Time then jumps by a whole number of loop
   periods to just before the next event, so the event lands at the same loop position as in a run without the skip. RC_NO_IDLE=1 turns it off. */
static struct { uint32_t pc; RcCtx ctx; uint64_t wr, rd, tick; int quiet; int used; } idle_site[8];
void rc_idle_check(RcCtx* c, uint32_t pc) {
    static int off = -1; if (off < 0) off = getenv("RC_NO_IDLE") != 0;
    if (off || !rc_hw_on) return;
    int k = 0; while (k < 8 && idle_site[k].used && idle_site[k].pc != pc) ++k;
    if (k == 8) return;
    if (!idle_site[k].used) { idle_site[k].used = 1; idle_site[k].pc = pc; }
    uint64_t period = rc_ticks - idle_site[k].tick;
    int same = idle_site[k].tick && !memcmp(c, &idle_site[k].ctx, sizeof *c) && idle_site[k].wr == rc_wr_count && idle_site[k].rd == rc_mmio_rds;
    if (same) ++idle_site[k].quiet; else idle_site[k].quiet = 0;
    idle_site[k].ctx = *c; idle_site[k].wr = rc_wr_count; idle_site[k].rd = rc_mmio_rds; idle_site[k].tick = rc_ticks;
    if (idle_site[k].quiet >= 2 && period > 0) {
        uint64_t limit = rc_next_event < rc_tick_limit ? rc_next_event : rc_tick_limit;
        if (limit > rc_ticks + period + 1) { uint64_t n = (limit - 1 - rc_ticks) / period; rc_ticks += n * period; rc_idle_skipped += n * period; idle_site[k].tick = rc_ticks; }
    }
}

void rc_event(RcCtx* c, uint32_t pc) {
    if (rc_ticks >= rc_tick_limit) rc_bad(c, pc, "tick limit", 0);
    if (rc_hw_on) rc_hw_event(c);
    else rc_next_event = rc_tick_limit;
    if (rc_next_event > rc_tick_limit) rc_next_event = rc_tick_limit;
}

void rc_pref(RcCtx* c, uint32_t a) {
    if ((a >> 26) != (0xe0000000u >> 26)) return;
    if (rc_hw_on) rc_pref_sq(c, a); else rc_bad(c, 0, "store-queue flush", a);
}
void rc_sleep(RcCtx* c, uint32_t pc) {
    if (!rc_hw_on) rc_bad(c, pc, "sleep", 0);
    if (rc_next_event > rc_ticks) rc_ticks = rc_next_event - 1;   /* idle until the next device event */
    RC_TICK(c, pc);
}

/* ---- guest setjmp/longjmp (the cooperative scheduler at 0x8c15b8xx-0x8c15bbxx and the Maple/library threads) ----
   The guest saves its whole context in a RAM buffer (setjmp 0x8c07508c) and a longjmp (0x8c075018) restores it and `rts`es to the saved PR.
   Each setjmp call site in the translated code owns a host jump buffer (host setjmp), so returning to a context that is still on the
   current host stack is a host longjmp. A context that lives on another guest stack is a different host coroutine (rc_coro.h: Win32 fibers on
   Windows, ucontext elsewhere); a buffer that was never setjmp'ed is a new thread: its saved PR is the entry function, run on a fresh coroutine. */
#include "rc_coro.h"
#define RC_LONGJMP 0x8c075018u
typedef struct { uint32_t buf, ret; jmp_buf* jb; RcCo fiber; int depth; } SjEnt;
static SjEnt sj[64]; static int nsj;
static RcCo cur_fiber; static uint32_t lj_buf; static SjEnt* resume_ent; static int new_thread_busy;
static RcCtx* fiber_ctx; static uint32_t fiber_pc;
static void ensure_fibers(void) { if (!cur_fiber) cur_fiber = rc_co_self(); }
void rc_sj_note(RcCtx* c, jmp_buf* jb) {
    if (getenv("RC_SJ_LOG")) fprintf(stderr, "setjmp buf=%08x pr=%08x\n", c->r[4], c->pr);
    ensure_fibers();
    SjEnt* e = 0;
    for (int i = 0; i < nsj; ++i) if (sj[i].buf == c->r[4] && sj[i].ret == c->pr) e = &sj[i];
    if (!e) { if (nsj >= 64) { rc_bad(c, c->pr, "too many setjmp contexts", nsj); return; } e = &sj[nsj++]; }
    e->buf = c->r[4]; e->ret = c->pr; e->jb = jb; e->fiber = cur_fiber; e->depth = depth;
}
static void thread_start(void) {
    depth = 1; rc_enter(fiber_ctx, fiber_pc, RC_SENTINEL);
    rc_bad(fiber_ctx, fiber_pc, "guest thread function returned", 0);
}
static void resume_here(void) {      /* we were switched back to: continue at the setjmp point recorded in resume_ent */
    SjEnt* e = resume_ent; resume_ent = 0; if (getenv("RC_SJ_LOG")) fprintf(stderr, " resume buf=%08x fiber=%p cur=%p\n", e->buf, e->fiber, cur_fiber); depth = e->depth;
    if (getenv("RC_SJ_LOG")) fprintf(stderr, " jb %p %p %p sp %p\n", 0,0,0, __builtin_frame_address(0));
    longjmp(*e->jb, 1);
}
static void rc_longjmp(RcCtx* c, uint32_t buf) {
    if (getenv("RC_SJ_LOG")) fprintf(stderr, "longjmp buf=%08x pr=%08x nsj=%d\n", buf, c->pr, nsj);
    ensure_fibers();
    SjEnt* e = 0;
    for (int i = 0; i < nsj; ++i) if (sj[i].buf == buf && sj[i].ret == c->pr) e = &sj[i];
    if (getenv("RC_SJ_LOG")) fprintf(stderr, " target %p cur %p\n", e?e->fiber:0, cur_fiber);
    if (e && e->fiber == cur_fiber) { depth = e->depth; longjmp(*e->jb, 1); }
    RcCo me = cur_fiber;
    if (e) { resume_ent = e; cur_fiber = e->fiber; rc_co_switch(me, e->fiber); cur_fiber = me; if (resume_ent) resume_here(); return; }
    /* a context that was never setjmp'ed: a new thread starting at the saved PR on its own host stack */
    fiber_ctx = c; fiber_pc = c->pr;
    RcCo f = rc_co_new(16 << 20, thread_start);
    if (!f) { rc_bad(c, c->pr, "cannot create a coroutine for a guest thread", 0); return; }
    cur_fiber = f; rc_co_switch(me, f); cur_fiber = me;
    if (resume_ent) resume_here();
}

void rc_check_return(RcCtx* c, uint32_t pc, uint32_t expected) {
    if (canon(c->pr) == canon(expected)) return;
    if (lj_buf) { uint32_t b = lj_buf; lj_buf = 0; rc_longjmp(c, b); return; }
    /* An rts to somewhere other than the caller is a jump through PR (continuation style: PR was loaded with the next stage before
       entering this function). In machine mode continue there; in harness mode it is a finding. */
    if (rc_hw_on && canon(c->pr) != RC_SENTINEL) { rc_enter(c, c->pr, expected); return; }
    char msg[96]; snprintf(msg, sizeof msg, "rts to a different address than the caller's (entry pr %08x)", expected);
    rc_bad(c, pc, msg, c->pr);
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

/* Code the game copies into RAM (the interrupt entry stubs at VBR+0x100/0x400/0x600): find the translated function whose
   original bytes equal the RAM bytes at the target, once, and remember the match. */
static struct { uint32_t a; RcFn f; } reloc[64]; static int nreloc;
static RcFn reloc_lookup(uint32_t a) {
    for (int i = 0; i < nreloc; ++i) if (reloc[i].a == a) return reloc[i].f;
    if (!RC_INRAM(a) || RC_RAMOFF(a) + 64 > 0x01000000u) return 0;
    uint8_t* here = rc_ram + RC_RAMOFF(a);
    /* The reset/rte stub copied to VBR+0 is only `rte; nop` (4 bytes), too short for the 64-byte match: it is the function at 0x8c1409a8. */
    if (here[0] == 0x2b && here[1] == 0x00 && here[2] == 0x09 && here[3] == 0x00) {
        RcFn f = lookup(0x8c1409a8u);
        if (f) { if (nreloc < 64) { reloc[nreloc].a = a; reloc[nreloc++].f = f; } return f; }
    }
    for (int i = 0; i < rc_table_count; ++i) {
        uint32_t s = rc_table_addr[i]; if (s == a || !RC_INRAM(s) || RC_RAMOFF(s) + 64 > 0x01000000u) continue;
        if (!memcmp(rc_ram + RC_RAMOFF(s), here, 64)) { if (nreloc < 64) { reloc[nreloc].a = a; reloc[nreloc++].f = rc_table_fn[i]; } return rc_table_fn[i]; }
    }
    return 0;
}

static uint32_t calllog[16]; static int calllog_n = -1;                      /* RC_CALL_LOG=8c0ed744,8c13f4cc: print the first calls of these functions (sound-path survey) */
RC_EXPORT uint64_t rc_call_count[16];
/* content log (content_log.py): which functions ran, and the different (function, r4, r5, caller) of the watched ones */
static uint8_t cover[1u << 23]; static uint32_t watch[16], calls[1 << 16][4]; static int watch_n, calls_n;
RC_EXPORT uint8_t* rc_cover(void) { return cover; }          /* one byte per halfword of RAM */
RC_EXPORT int rc_watch(uint32_t a) { return watch_n < 16 ? (watch[watch_n++] = canon(a), 0) : -1; }
RC_EXPORT int rc_watched(uint32_t** out) { *out = calls[0]; return calls_n; }
static void watch_call(RcCtx* c, uint32_t a) {
    uint32_t v[4] = {a, c->r[4], c->r[5], c->pr};
    for (int i = calls_n - 1; i >= 0; --i) if (!memcmp(calls[i], v, sizeof v)) return;
    if (calls_n < 1 << 16) memcpy(calls[calls_n++], v, sizeof v);
}
void rc_enter(RcCtx* c, uint32_t addr, uint32_t expect) {
    uint32_t a = canon(addr);
    cover[(a & 0xffffff) >> 1] = 1; for (int i = 0; i < watch_n; ++i) if (watch[i] == a) watch_call(c, a);
    if (calllog_n < 0) { calllog_n = 0; const char* e = getenv("RC_CALL_LOG"); while (e && *e && calllog_n < 16) { calllog[calllog_n++] = (uint32_t)strtoul(e, (char**)&e, 16); if (*e == ',') ++e; } }
    for (int i = 0; i < calllog_n; ++i) if (calllog[i] == a) { if (++rc_call_count[i] <= 3 || rc_call_count[i] % 500 == 0) fprintf(stderr, "call %08x #%llu t=%llu\n", a, (unsigned long long)rc_call_count[i], (unsigned long long)rc_ticks); }
    for (int i = 0; i < hook_count; ++i)
        if (hook_addr[i] == a) { if (hook_cb) hook_cb(a); return; }   /* like sh4.py: the hook runs, then pc = pr */
    if (a == RC_SENTINEL) return;
    if (a == RC_LONGJMP) lj_buf = c->r[4];
    if (rc_hw_on && a < 0x8c010000u && rc_bios_call(c, a)) return;
    RcFn f = lookup(a);
    if (!f && rc_hw_on) f = reloc_lookup(a);
    if (!f) rc_bad(c, 0, "no translated function at address", a);
    if (++depth > RC_MAX_DEPTH) rc_bad(c, a, "call depth limit", depth);
    ++ncalls; rc_expect = expect;
    int logged = trace_only ? a == trace_only : trace_on && a != 0x8c1088a0u && a != 0x8c108896u && (trace_on == 1 || depth <= trace_on);
    int scope = 0;
    if (trace_scope) {                                  /* record everything (calls and returns) inside the first call of trace_scope */
        if (!scope_depth && a == trace_scope) { scope_depth = depth; scope = 1; }
        logged = scope_depth != 0 && depth <= scope_depth + 2;
    }   /* trace_on > 1: only calls up to that depth, with returns */
    if (logged) trace_rec(a, c->pr, depth, c->r[4], c->r[5], c->r[6]);
    f(c);
    if (logged && (trace_on > 1 || trace_only || trace_scope)) trace_rec(a | 1u, c->pr, depth, c->r[0], c->r[4], c->r[5]);   /* odd address = return; r0 */
    if (scope) { scope_depth = 0; trace_scope = 0; }
    --depth;
}
void rc_call_addr(RcCtx* c, uint32_t addr) { rc_enter(c, addr, c->pr); }
void rc_dispatch(RcCtx* c, uint32_t addr) { rc_enter(c, addr, c->pr); }
void rc_tail_addr(RcCtx* c, uint32_t addr, uint32_t ret) { rc_enter(c, addr, ret); }
void rc_tail_dispatch(RcCtx* c, uint32_t addr, uint32_t ret) { rc_enter(c, addr, ret); }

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
RC_EXPORT int rc_trace_get(int i, uint32_t* out) { int n = trace_n < 4096 ? trace_n : 4096; if (i >= n) return 0; int k = (trace_n - n + i) & 4095; out[0] = trace_log[k][0]; out[1] = trace_log[k][1]; out[2] = trace_log[k][2]; out[3] = trace_log[k][3]; out[4] = trace_log[k][4]; out[5] = trace_log[k][5]; return 1; }
RC_EXPORT uint32_t rc_tick_pc_at(int i) { return rc_tick_pc[(rc_ticks + i) & 63]; }   /* i = 0..63, oldest first */
RC_EXPORT uint64_t rc_calls(void) { return ncalls; }
RC_EXPORT void rc_set_tick_limit(uint64_t n) { rc_tick_limit = n; }
RC_EXPORT uint64_t rc_tick_count(void) { return rc_ticks; }

/* Harness: call addr the way sh4.py's SH4.call does: r15 near the top of RAM, pr = sentinel. Returns 0 or 1 on error. */
RC_EXPORT int rc_call(uint32_t addr) {
    rc_ram_ptr(); rc_hw_on = 0; rc_fpu_mode(0);
    ctx.r[15] = 0x8cfff000u;
    ctx.pr = RC_SENTINEL;
    depth = 0; err.what[0] = 0; rc_ticks = 0; rc_next_event = rc_tick_limit;
    if (setjmp(bail)) return 1;
    rc_call_addr(&ctx, addr);
    return 0;
}

/* Machine: run the program from `entry` with devices and BIOS HLE; the host's frame callback runs at each vblank and may stop the run. */
RC_EXPORT int rc_boot(uint32_t entry, uint32_t sp) {
    rc_ram_ptr(); rc_hw_reset(); nreloc = 0;
    memset(&ctx, 0, sizeof ctx);
    ctx.sr = 0x400000f0u; ctx.r[15] = sp; ctx.pr = RC_SENTINEL; ctx.vbr = 0x8c000000u;
    rc_set_fpscr(&ctx, 0x40001u);
    depth = 0; err.what[0] = 0; rc_ticks = 0; rc_next_event = 1;
    if (setjmp(bail)) return 1;
    rc_call_addr(&ctx, entry);
    return 0;
}

#ifdef _WIN32
#include <windows.h>
static LONG WINAPI crash_filter(EXCEPTION_POINTERS* ep) {
    fprintf(stderr, "CRASH code %08lx at %p (dll rip) addr %p; last guest labels:", ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress,
            ep->ExceptionRecord->NumberParameters > 1 ? (void*)ep->ExceptionRecord->ExceptionInformation[1] : 0);
    for (int i = 0; i < 8; ++i) fprintf(stderr, " %08x", rc_tick_pc[(rc_ticks - 8 + i) & 63]);
    fprintf(stderr, "\n"); fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}
RC_EXPORT void rc_install_crash_filter(void) { SetUnhandledExceptionFilter(crash_filter); }
#endif
