/* ARM7 core for the AICA sound CPU, C port of tools/arm7_interp.py (the reference).
   Semantics and error cases mirror that file; differential tests compare the two (docs/recomp.md).
   Memory is the caller's: ram (RC_ARM7_RAM_SIZE bytes) and the register block (RC_ARM7_REG_SIZE bytes). */
#ifndef RC_ARM7_H
#define RC_ARM7_H
#include <stdint.h>
#include <setjmp.h>

#define RC_ARM7_RAM_SIZE 0x200000u
#define RC_ARM7_REG_BASE 0x800000u
#define RC_ARM7_REG_SIZE 0x8000u

enum { RC_ARM7_OK = 0, RC_ARM7_ERR = 1, RC_ARM7_LIMIT = 2 };

typedef struct rc_arm7 {
    uint32_t r[16];
    uint32_t n, z, c, v;             /* each 0 or 1 */
    uint32_t cpsr_low;               /* mode bits, I and F */
    uint32_t bank[32][7];            /* saved per mode: r8..r14 for FIQ, else r13,r14 */
    uint8_t bank_ok[32];
    uint32_t user_hi[5];             /* r8..r12 of the interrupted mode while FIQ is live */
    uint32_t spsr[32];
    uint8_t spsr_ok[32];
    uint64_t steps;
    uint8_t *ram;
    uint8_t *regs;
    int status;                      /* set when a run ends: RC_ARM7_OK, RC_ARM7_ERR or RC_ARM7_LIMIT */
    uint64_t ram_stores;             /* writes below RC_ARM7_RAM_SIZE (the sound driver's idle test) */
    /* Register-block hooks (rc_aica.c), called only for addresses inside the register block. read: return 1 with *value to
       answer the read. write: runs before the store; post: runs after it. */
    void *io_ctx;
    int (*io_read)(void *ctx, uint32_t a, uint32_t size, uint32_t *value);
    void (*io_write)(void *ctx, uint32_t a, uint32_t size, uint32_t v);
    void (*io_post)(void *ctx, uint32_t a, uint32_t size);
    jmp_buf trap;
} rc_arm7;

void rc_arm7_init(rc_arm7 *s, uint8_t *ram, uint8_t *regs);
/* Runs from pc until pc == stop (sets r[15] = pc and returns RC_ARM7_OK), or fails. */
int rc_arm7_run(rc_arm7 *s, uint32_t pc, uint32_t stop, uint64_t limit);
/* Takes an exception: saves CPSR to spsr[mode], banks, sets LR = pc + lr_offset. Returns the vector to continue at. */
uint32_t rc_arm7_enter_exception(rc_arm7 *s, uint32_t mode, uint32_t vector, uint32_t pc, uint32_t lr_offset);
/* Executes one instruction at *pc and updates it. Returns RC_ARM7_OK, or RC_ARM7_ERR when the instruction traps. */
int rc_arm7_step(rc_arm7 *s, uint32_t *pc);

#endif
