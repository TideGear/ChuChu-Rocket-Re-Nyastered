# Dreamcast recompilation and lockstep oracle

Decided by the user on 2026-12-08. Re-implementing Dreamcast logic by hand meant reading a function, rewriting it, then proving it against Flycast frames. That is manual compilation with a slow verification loop: Puzzle reached 32% of its checklist in two weeks, and Battle, Challenge, the tutorial, the editor and the menus would repeat it. This document holds the plan, the exit criteria and the findings log. goal.md holds the direction.

## Track 1: lockstep oracle (verification for the port, and the test bench for the recompiler)

`tools/oracle/sh4.py` interprets SH-4 code from the user's own `1ST_READ.BIN` (16 MB RAM mirror, integer core, single-precision FPU subset, Python hooks). It already verifies the cursor cell routine (`0x8c016442`, 2,000 cases, 0 mismatches). Extend it in steps:

1. Instruction coverage: every opcode used by the binary decodes and executes. Unknown opcodes fail loudly with the address.
2. Function harness: load the binary at `0x8c010000`, call any function with arguments and a RAM snapshot (Flycast `FLY_DUMP` `.ram`), stub hardware/BIOS calls by address, and return registers plus the RAM diff.
3. Tick harness: run the game's task-server pass (the Puzzle screen task `0x8c02c376` calls it once, twice under Dash) from a Flycast RAM snapshot, and compare the task list and entity state after each pass with the port's.

A logic row is verified when its lockstep run has 0 mismatches over the recorded cases. Pixels still need Flycast frames.

## Track 2: static-recomp spike (time-boxed to 2026-12-15)

Inputs never leave the machine. `1ST_READ.BIN` comes from the user's disc (`local/cache/assets/dreamcast/files/1ST_READ.BIN`, 1,532,256 bytes, loaded at `0x8c010000`). Generated C goes under `local/recomp/` and is never committed. A release would ship only the recompiler and runtime source, and setup would run the recompiler on the user's disc, the same way it extracts assets now. There is no LICENSE file in the repo yet. Flycast is GPL-2, so none of its code is copied until the user chooses a license.

Facts measured on 2026-12-08 (word scan of `1ST_READ.BIN`):

- 3,455 Ghidra functions from `0x8c010080` to `0x8c175368` (`analysis/decomp/dc_1st/1ST_READ.BIN.functions.txt`). Most calls load their target from a literal pool, so they resolve statically. The decompile shows about 3,000 `(*(code *)ptr)` sites to classify.
- Hardware surface: 295 store-queue references (`0xe0000000`), with QACR0 (`0xff000038`) set up 24 times, so TA submission goes through store queues. There are 24 TA FIFO (`0x10000000`) references, 56 PVR register words (`0xa05f8xxx`), 144 AICA words (`0xa07xxxxx`), 8 AICA RAM words, 8 Holly interrupt words and 2 Maple words.
- BIOS vectors: `0x8c0000bc` (GD-ROM) has 13 references, `0x8c0000b8` 4, `0x8c0000b0` (font) 3, `0x8c0000b4` (flash) 3 and `0x8c0000e0` (misc) 1. These need high-level emulation, with no BIOS required (Dreamcast-image-only rule).

Steps and exit criteria:

| step | what | done when |
|---|---|---|
| S1 | Control-flow discovery: functions, literal-pool call targets, jump tables, task callback pointers (`tools/recomp/discover.py`; first pass done 2026-12-08) | every `jsr`/`jmp`/`braf`/`bsrf` target is in the function set or listed as unresolved with its address |
| S2 | Translator SH-4 → C: one C function per original function, a CPU context struct, delay slots, FPSCR SZ/PR modes, a dispatcher for indirect calls | a sample of leaf and non-leaf functions matches `sh4.py` on the same inputs: 0 mismatches |
| S3 | Runtime: memory map (RAM mirrors, VRAM, AICA RAM), BIOS-vector HLE, GD-ROM reads from the extracted disc files, Maple pad from SDL, vblank interrupt and timers, store queues to a TA FIFO capture | the game boots to its main loop and its task server runs frames |
| S4 | Display: parse the captured TA lists (opaque, punch-through, translucent; twiddled/VQ textures from VRAM; `tools/ta_dump` and `tools/pvr2png.py` already decode parts) and draw them with the GPU | the title screen renders and Start reaches Mode Select; compared with a Flycast frame |
| S5 | Sound | out of spike scope; `tools/arm7_interp.py` and the AICA renderer are the starting point after a go |

Go if S4 is reached by 2026-12-15, or the remaining gap is clearly bounded (named, with an estimate). No-go signals: indirect control flow that cannot be closed statically, BIOS/GD-ROM HLE growing past a few days, or a TA renderer that would cost more than the port's remaining Dreamcast work.

After the decision:

- **Go:** Dreamcast modes run on the recomp (logic exact by construction; GPU renderer, which also removes the P16 software-raster cost). The port keeps the mobile, GBA and DLC content, the editor, setup/launcher and netplay. Where versions mix (mobile rules in Dreamcast look), the port replaces original functions through the dispatcher. The Puzzle checklist's logic rows close by construction; render rows move to renderer verification.
- **No-go:** keep the port, and close logic rows with Track 1 instead of Flycast captures.

## Exactness checks

Translated code is exact for what the game computes only if each item below is checked. Each one gets a findings line when it is done.

| id | what can differ | check |
|---|---|---|
| X1 | Translator correctness | `tools/recomp/diff_fuzz.py` over every function and the Track 1 oracles under `SH4_BACKEND=recomp`: 0 DIFF, 0 RCERR |
| X2 | Denormals: the game runs with FPSCR.DN=1, the host keeps denormals | the runtime sets flush-to-zero and denormals-are-zero (MXCSR FTZ+DAZ); a fuzz case with denormal inputs matches a Flycast run |
| X3 | Approximate SH-4 instructions: `fsca` (table), `fsrra`, `ftrv`/`fipr` (reduced-precision sums) | values captured from Flycast for every `fsca` angle and sampled `fsrra`/`fipr`/`ftrv` inputs; the runtime uses those tables or formulas. Real-hardware samples when available |
| X4 | Hardware inputs: vblank timing, timers or clocks read as seeds, load times, pad polling | every MMIO read the game makes is listed by address with its HLE value source; seeds and frame counts match a Flycast trace over the same inputs |
| X5 | HLE pieces: BIOS vectors, GD-ROM, Maple/VMU, sound-driver interface, PVR/TA | each has a Flycast comparison (RAM state after boot, saved VMU file, TA list for a frame, AICA command stream) |
| X7 | FPU rounding mode: interrupt handlers run with FPSCR.RM=1 (round toward zero) set by the BIOS entry | the runtime sets the host rounding mode around handler calls; a fuzz case with RM=1 matches sh4.py once sh4.py models RM |
| X6 | Replaced functions (mobile rules in Dreamcast modes) | listed in one table with the version whose rule they apply; not counted as Dreamcast behaviour |

## S3 BIOS calls

Every call into the BIOS area goes through one of 23 wrappers (selector in r7, or r1 for the font; r6=0 for GD-ROM) that `jmp` through a vector. These are the documented Dreamcast system calls; the runtime HLEs them by vector and selector.

| vector | selectors (wrapper) | used by | HLE |
|---|---|---|---|
| `0x8c0000b0` sysinfo | 0 init (`8c10ed74`), 3 id (`8c10ed9c`) | boot `8c10ed0c`; `8c0f27f6`, `8c0f283c`, `8c10f510` | fixed console ID |
| `0x8c0000b4` ROM font | 0 address (`8c0f21cc`), 1 lock (`8c0f21e0`), 2 unlock (`8c0f21f4`) | 8 font loaders and 12 lock/unlock pairs; the shared text routine `8c04e228` has about 60 callers (menus and screens) | address returns a buffer in the ROM-font layout: the user's BIOS font when present, else one generated from the fallback fonts |
| `0x8c0000b8` flash ROM | 0 info, 1 read, 2 write, 3 delete (`8c143354`-`8c143390`) | settings/system area `8c10ed0c`, `8c10eee6`-`8c10f30c` | a local flash file with default partitions |
| `0x8c0000bc` GD-ROM | 0 send, 1 check, 2 exec server, 3 init, 4 check drive, 5 G1 DMA end, 6 req DMA, 7 check DMA, 8 abort, 9 reset (`8c10ec08`-`8c10ecbc`) | the file-system driver `8c1069e0`-`8c106d02`, `8c0eddf6` | commands served from the extracted disc files |
| `0x8c0000e0` system | menu/reset (`8c0f28bc`) | `8c018380`, `8c01e820`, `8c0f2a5a` | quit to the launcher |

Also read: IP.BIN at `0x8c008000`-`0x8c0080ff` (`8c0f28bc`, `8c0ee158`), the bootstrap entry `0x8c008300` (soft reset), and system variables `0x8c00fff0`/`0x8c00fff4`/`0x8c00fc00`/`0x8c00c000`/`0x8c00f400` (`8c0ed7d2`, `8c0ed88e`, `8c0da540`). The runtime fills these from the disc's IP.BIN and the values in the RAM dump.

## Findings log

One line per finding, newest first: date, step, address or number, result.

- 2026-12-08 S3 boot (partial): the translated game cold-boots from the disc's IP.BIN (entry `0x8c008300`), runs bootstrap 2, the game entry, GDFS file lookups on a synthetic ISO, flash, Maple, vblank and timer interrupts, and reaches `FUN_8c018380` (main) and its loop, for 400 frames with 0 unbalanced IRQs. Not yet at a main loop that draws: 0 TA units after 400 frames; the game cycles through `0x8c1084d2`/`0x8c0ed600` (GD DMA wait) with every `MANATEE.DRV`/`SEGALOGO.PRS` read now served. Shortcuts that depend on the user's own data: BIOS constants block `0x8c000000`-`0xff` taken from the Flycast dump, `1ST_READ.BIN` preloaded at `0x8c010000`, IP.BIN from the disc, flash image built by `mkflash.py` (the game's flash library rejects an all-0xff flash). Fixes found on the way: seeds for the IP.BIN `bsrf` helper table and the copied interrupt stubs, a `rte; nop` stub at VBR+0 that the 64-byte relocated-code match cannot see, literal-pool slots the stubs overwrite (`volatile.txt`), ISO extents must be absolute (LBA 45000 base) and directory records must not span sectors, G1 DMA-end callback fired from the GD exec-server call. Next: why the DMA wait loop never ends, then the first TA list.
- 2026-12-08 S3 interrupts (read from the game and the BIOS stub in the user's RAM dump): VBR is `0x8c00f400`. The BIOS entry at VBR+0x600 calls `[VBR+0x1c0+(INTEVT>>3)]` with r4=INTEVT, bank 0, FPSCR `0x40001` (round toward zero: a new exactness item, neither sh4.py nor the translator models rounding modes). Installed: INTEVT 0x320 (IRL 6) `8c13e090` = PVR handler (ISTNRM bit 3 vblank-in, bit 5, bits 0-2 render done; reads TMU0 `ffd8000c`); 0x360 (IRL 4) `8c107e16` = Holly normal/external dispatcher: for each set bit 12-18 of ISTNRM & IML4NRM it calls the chain `8c107d82(0xa00+0x20*(bit-12))` (chain table `0x8c2d2d90`, entries {handler, next, arg, prio}). Live chains: 0xa00 Maple DMA end `8c108c28`, 0xa20 Maple vblank `8c108d0a`, 0xa40 GD-ROM DMA end `8c0eddf6`, 0xa60-0xac0 G2 DMA `8c140e3c`, 0x900 `8c108c1c`. Host plan: deliver an interrupt at a tick label by snapshotting the context and calling the installed handler with r4=INTEVT; no BIOS code runs.
- 2026-12-08 S3 hardware surface (static scan of loaded literals, by function count): store queues 265, TA FIFO 256, SH-4 on-chip registers 132, AICA sound RAM 40, system-bus ASIC 24 (Maple DMA `a05f6c00`, G1/G2 DMA), PVR registers 14, PVR VRAM 13, AICA registers 4, AICA RTC 1. No direct GD-ROM register access (all through the BIOS vector). Rendering goes through store queues and the TA FIFO; sound mostly through AICA RAM (the driver's command area).
- 2026-12-08 S3 BIOS call list (table above): 5 vectors, 23 wrappers, no other entry into the BIOS area. The ROM font is used by the shared text routine (about 60 callers), so text needs a font in the ROM layout; HLE can supply one generated from the fallback fonts, so the BIOS stays optional on the recomp path too.
- 2026-12-08 S2 closed: the `f_8c107bd4` RCERR was a harness leak, not a translator bug. Functions at `0x8c1408e2`-`0x8c140c9c` load VBR, and the fuzzer never reset it, so `f_8c107bd4` (writes at VBR+0x1c0) ran with a leftover VBR in the interpreter. `diff_fuzz.py` now resets VBR in both machines and compares it (plus `--from`/`--to` for bisecting). Full sweep, 3 cases per function: 5,132 identical, 0 DIFF, 0 RCERR; 93 BIOS-area calls and 12 non-local returns left for S3. X1 holds for everything sh4.py can run.
- 2026-12-08 decision (user): keep the fallback fonts and do not make the BIOS mandatory for now. S3 lists every BIOS call the game makes and which ones read the ROM font; the BIOS-mandatory question is decided at the 2026-12-15 go/no-go with that list. If it becomes mandatory, only the Dreamcast recomp path requires it; other builds keep the fallbacks.
- 2026-12-08 S2 done for the sweep (`translate.py`, `runtime/rc_runtime.c`, `rcbackend.py`, `diff_fuzz.py`): the whole binary translates to C in 3 s (4,361 functions, 431k instructions, 937k lines) and compiles with zig in about 20 s. Under `SH4_BACKEND=recomp` the cursor (2,000), CPU LCG (40,000) and roulette (3,000) oracles give 0 mismatches. `diff_fuzz.py` runs every function on both machines from the live RAM dump, 3 cases each, and compares all registers and 16 MiB of RAM: 5,129 identical, 0 DIFF, 7,846 skipped (the interpreter cannot finish: MMIO or non-RAM access). Fixed on the way: entry not the lowest address; the rts check now follows real call sites (tail branches pass the expectation on); `adopt_pointers` finds 844 function-pointer targets Ghidra missed; switch tables indexed by any register. Known, S3: 93 calls into the BIOS area, 12 non-local returns (`longjmp` at `0x8c075018`, 3 `setjmp` callers in the library at `0x8c15b8xx`-`0x8c15bbxx`). Open: `f_8c107bd4` (SR/interrupt-mask code) gives 3 RCERR in a full sweep but not alone or with `--from`, so some state leaks between functions in the harness; find it before trusting X1.
- 2026-12-08 Track 1 step 1 done: `tools/recomp/sh4ops.py` (table-driven decoder, whole SH-4 ISA, 59,017 defined encodings) and `discover.py --interp` show `sh4.py` now executes every instruction on the binary's code paths (101 mnemonics). Added fsca, ftrv, fipr, fschg, frchg, fcnvsd/fcnvds, stc/ldc VBR and PR=1 double arithmetic. Fixed a real oracle bug: SZ was tested at FPSCR bit 8 instead of bit 20 (`0x100000`), so paired `fmov` ran as single moves. Existing oracles still agree: cursor 2,000 cases, CPU LCG 40,000 draws, roulette 3,000 cases, 0 mismatches. fsca/ftrv/fipr use float64 maths rounded to float32, not the hardware tables or precision: not exact yet.
- 2026-12-08 S1 first pass (`tools/recomp/discover.py`): 3,514 functions (Ghidra 3,456 + 58 found), 287,159 instructions (37% of the file). No undefined opcode on any code path, no code over literal pools, no branch in a delay slot. 30 of 31 `braf` switch tables resolved statically (745 cases; the remaining one is at `0x8c0f5df4`); 5 `jmp` reach the uncached P2 alias of their own code. Left for a runtime dispatcher: 186 `jsr` and 53 `jmp` through pointers in memory (task callbacks, global hooks, tail calls through tables). 2,535 functions are referenced from data words, so the dispatcher's entry set is mostly known statically. One `jmp` leaves the game (`0x8c008300`, below the load address: boot/BIOS area, needs HLE). Double precision (FPSCR.PR) is switched on only in library code around `0x8c072xxx`–`0x8c075xxx`; the game sets FPSCR `0x40000` (DN=1: denormals flush to zero; round to nearest) at `0x8c140834`, so the FPU mode is runtime state for the translator.
- 2026-12-08 setup: plan recorded; the Puzzle checklist loop runs only VISIBLE rows until the decision.
