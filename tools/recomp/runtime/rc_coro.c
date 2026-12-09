#include "rc_coro.h"
#ifdef _WIN32
#include <windows.h>
static RcCo main_co;
RcCo rc_co_self(void) { if (!main_co) main_co = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiber(0); return main_co; }
static VOID CALLBACK co_entry(PVOID fn) { ((void (*)(void))fn)(); for (;;) SwitchToFiber(main_co); }
RcCo rc_co_new(size_t stack_bytes, void (*fn)(void)) { return CreateFiber(stack_bytes, co_entry, (PVOID)fn); }
void rc_co_switch(RcCo from, RcCo to) { (void)from; SwitchToFiber(to); }
#else
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE 1               /* macOS hides ucontext unless asked (it is deprecated there but present on x86-64 and arm64) */
#include <stdlib.h>
#include <ucontext.h>
typedef struct { ucontext_t uc; void* stack; void (*fn)(void); } Co;
static Co main_co_s; static Co* main_co;
RcCo rc_co_self(void) { if (!main_co) main_co = &main_co_s; return main_co; }
static Co* starting;                      /* makecontext passes only ints: hand the entry function over through this slot (single host thread) */
static void co_tramp(void) { void (*fn)(void) = starting->fn; fn(); for (;;) swapcontext(&starting->uc, &main_co->uc); }
RcCo rc_co_new(size_t stack_bytes, void (*fn)(void)) {
    Co* c = (Co*)calloc(1, sizeof *c); if (!c) return NULL;
    c->stack = malloc(stack_bytes); if (!c->stack) { free(c); return NULL; }
    c->fn = fn; getcontext(&c->uc); c->uc.uc_stack.ss_sp = c->stack; c->uc.uc_stack.ss_size = stack_bytes; c->uc.uc_link = NULL;
    makecontext(&c->uc, co_tramp, 0); return c;
}
void rc_co_switch(RcCo from, RcCo to) { starting = (Co*)to; swapcontext(&((Co*)from)->uc, &((Co*)to)->uc); }
#endif
