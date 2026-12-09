/* Host stack switch for the guest threads (see rc_runtime.c, "guest setjmp/longjmp"). One tiny API, one backend per platform:
     Windows (x86-64 and arm64)  Win32 fibers: the OS keeps the TEB stack bounds right for each stack, which is why they stay here;
     POSIX (Linux, macOS, BSD; x86-64 and arm64)  ucontext (makecontext/swapcontext): the C library saves the callee-saved registers and
                                                    the stack pointer of either CPU, so no assembly is carried here.
   RcCo is opaque. rc_co_self() is the coroutine of the running host thread (created on first use); rc_co_new() makes one that starts in fn;
   rc_co_switch(from, to) suspends `from` (the caller) and runs `to`, and returns when something switches back to `from`. */
#ifndef RC_CORO_H
#define RC_CORO_H
#include <stddef.h>
typedef void* RcCo;
RcCo rc_co_self(void);
RcCo rc_co_new(size_t stack_bytes, void (*fn)(void));
void rc_co_switch(RcCo from, RcCo to);
#endif
