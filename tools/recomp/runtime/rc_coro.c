#include "rc_coro.h"
#ifdef _WIN32
#include <windows.h>
static RcCo main_co;
RcCo rc_co_self(void) { if (!main_co) main_co = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiber(0); return main_co; }
static VOID CALLBACK co_entry(PVOID fn) { ((void (*)(void))fn)(); for (;;) SwitchToFiber(main_co); }
RcCo rc_co_new(size_t stack_bytes, void (*fn)(void)) { return CreateFiber(stack_bytes, co_entry, (PVOID)fn); }
void rc_co_switch(RcCo from, RcCo to) { (void)from; SwitchToFiber(to); }
#elif defined(__EMSCRIPTEN__)
/* Emscripten: emscripten_fiber (Asyncify). Each coroutine has its own C stack and an Asyncify save area; build with -sASYNCIFY=1. */
#include <stdlib.h>
#include <emscripten/fiber.h>
#define RC_CO_ASYNC_BYTES (64 * 1024)
typedef struct { emscripten_fiber_t fib; void* cstack; void* astack; void (*fn)(void); } Co;
static Co main_co_s; static Co* main_co;
RcCo rc_co_self(void) {
    if (!main_co) {
        main_co = &main_co_s; main_co->astack = malloc(RC_CO_ASYNC_BYTES); if (!main_co->astack) return NULL;
        emscripten_fiber_init_from_current_context(&main_co->fib, main_co->astack, RC_CO_ASYNC_BYTES);
    }
    return main_co;
}
static void co_entry(void* arg) { Co* c = (Co*)arg; c->fn(); for (;;) emscripten_fiber_swap(&c->fib, &main_co->fib); }
RcCo rc_co_new(size_t stack_bytes, void (*fn)(void)) {
    Co* c = (Co*)calloc(1, sizeof *c); if (!c) return NULL;
    c->cstack = malloc(stack_bytes); c->astack = malloc(RC_CO_ASYNC_BYTES);
    if (!c->cstack || !c->astack) { free(c->cstack); free(c->astack); free(c); return NULL; }
    c->fn = fn; emscripten_fiber_init(&c->fib, co_entry, c, c->cstack, stack_bytes, c->astack, RC_CO_ASYNC_BYTES);
    return c;
}
void rc_co_switch(RcCo from, RcCo to) { emscripten_fiber_swap(&((Co*)from)->fib, &((Co*)to)->fib); }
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
