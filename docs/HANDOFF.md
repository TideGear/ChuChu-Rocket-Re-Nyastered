# Handoff — Dreamcast recomp spike and lockstep oracle

**Keep this file under 6,000 characters.** State, work loops, blocked items, backlog and commands only. Evidence goes in `docs/roadmap.md`; the recomp plan, exit criteria and findings log are in `docs/recomp.md`; Puzzle coverage is in `docs/checklists/dc_puzzle.md`. Old long-form handoff: `docs/archive/handoff_2026-12-06.md`.

## Direction (user, 2026-12-08)

No more hand re-implementation of Dreamcast logic. Track 1 extends `tools/oracle/sh4.py` into a lockstep oracle. Track 2 is a static-recomp spike of `1ST_READ.BIN`, time-boxed to 2026-12-15, ending in a go/no-go recorded in `docs/recomp.md`. New Dreamcast modes wait for that decision. The Puzzle checklist is frozen except for VISIBLE rows.

## Recomp/oracle loop (main work)

1. GO confirmed by the user 2026-12-09; milestone "Recomp playable" in goal.md. The translated game reaches Mode Select (VMU done). Done: Flycast compare (`tools/recomp/fly_compare.py`; title, VMU, Mode Select pass), the idle-loop skip (415 frames/s without rendering) and the no-BIOS fallback (generated constants block, substitute ROM font; `RC_BIOS` optional for the real glyphs). Portable context switch done (`rc_coro.c`; the POSIX backend only cross-compiles, not run). A Puzzle stage (Challenge A1 intro card) plays and matches Flycast (mean 0.94). The stage itself (A on the intro card, running mice, 3 fps host bug fixed: 1,000+ fps) matches Flycast (mean 0.9-1.3). Next: the GPU renderer, then the SDL host loop. S1-S3 are done; S4 draws via the CPU reference `ta_render.py`. Run: `<py> tools/recomp/shots.py 1300 local/recomp/shots --every 100 --press START@720-760,DOWN@900-930,A@1000-1030` (one comma list). Setup: `mkdisc.py`, `mkflash.py` (output in `local/recomp/`).
2. Every translator or runtime claim is tested against `sh4.py` (0 mismatches) or a Flycast frame, never against the port.
3. Generated C, binaries and RAM dumps stay under `local/`; commit only tools, runtime source, tests and docs.
4. One finding line in `docs/recomp.md` per result (including negatives); commit and push per working step.

## Checklist loop (FROZEN 2026-12-09: only fixes that block playability; Dreamcast parity moves to the recomp)

1. `tools/audit_totals.py --next --visible` names the row; stop when it prints `NO VISIBLE ROW`.
2. Read the row's evidence and decompile addresses; fix the defect; measure with `tools/parity.py` on `local/cache-bios/assets` for BIOS references; view the sheet; confirm `puzzle01_run_2450` full error did not rise above 0.5.
3. End the row closed, or progressed (tries +1) with a new `VISIBLE:` next. A VISIBLE row is never blocked.
4. One commit per row (code + test + row + one roadmap line). The pre-commit hook enforces the rules; never bypass or edit it.

## State (2026-12-08)

- `main` = `origin/main`, full suite 31/31. Puzzle checklist: 19 of 59 closed; VISIBLE rows T8c0145ee (cursor), P04 (pause buttons), P16 (frame pacing), T8c01c26e (parked dome scale table writer).
- Recomp: `tools/recomp/` has `discover.py` (4,467 functions incl. IP.BIN), `boot.py`/`mkdisc.py`/`mkflash.py`, `runtime/rc_hw.c`+`rc_bios.c` (hardware and BIOS HLE), `seeds.txt`/`volatile.txt`, `translate.py` (C into `local/recomp/gen`), `runtime/rc_runtime.c`, `rcbackend.py` (`SH4_BACKEND=recomp` runs the oracles on the C), `diff_fuzz.py`. Whole-binary fuzz: 0 DIFF, 0 RCERR (S2 closed). Known for S3: 93 BIOS-area calls, `longjmp` at `0x8c075018`. `sh4.py` runs every instruction on the binary's code paths. Since 2026-12-09: ch2 DMA, Maple pad, setjmp/longjmp on fibers, `shots.py`, `ta_render.py`; the game reaches the VMU select screen.
- Decision: fallback fonts stay and the BIOS is not mandatory; revisit at the 12-15 go/no-go with the S3 BIOS call list.
- Caches: `local/cache-bios/assets` (v18 + BIOS font) for BIOS references; `local/cache/assets` (no BIOS) for tests. NumPy is in the bundled Python.

## Blocked (needs the user)

- License choice before any Flycast (GPL-2) code is reused in the runtime or renderer.

## Backlog (touch only if it blocks the current step)

- Mobile Stage Select seam scan; HD Stage Select original-loop pixel check.
- Challenge angle Stage 2 tick 367 needs aligned Flycast evidence.
- Puzzle parity residue rows (non-VISIBLE): wait for the recomp decision.

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `ZIG_GLOBAL_CACHE_DIR="C:/Dev/ChuChu Rocket/local/tools/windows/zig-cache" local/tools/windows/ninja-1.12.1/ninja.exe -j 2 -C build/game-zig ccr input_regression_test`.
- Full tests: `<py> tools/run_tests.py --assets local/cache/assets` (31/31 or more before a commit).
- Disassembly: `<py> tools/shdis.py <addr>`; decompile `analysis/decomp/dc_1st/1ST_READ.BIN.c`; function list `.functions.txt` (address, size, name).
- Recomp: `<py> tools/recomp/translate.py` then `<py> tools/recomp/rcbackend.py build`, then `<py> tools/recomp/diff_fuzz.py --cases 3` (`--only`, `--from`) or `SH4_BACKEND=recomp <py> tools/oracle/dc_cpu_lcg.py`.
- Oracle: `from tools.oracle.sh4 import SH4` (`m.load(0x8c010000, bytes)`, `m.call(addr, r4, ...)`, `m.hooks[addr] = fn`).
- Parity: `CCR_GPU=1 <py> tools/parity.py local/cache-bios/assets --only <case> --out <dir>`; sheet `<dir>/<case>.png`.
- Flycast frame: `build/game/flyhost.exe "C:/Users/Tideg/My Drive/RetroArch/Cores/flycast_libretro.dll" <copy of local/ja-capture/sys> <empty save dir> <USA .cue> <frames> <out prefix> [shots] [keys "X@5-7"]`. `FLYHOST_STATE=<.state>` resumes; `FLY_DUMP=1` writes `.state` + `.ram`; `FLY_POKE=0:<offset>=<u32>` forces RAM. Never use a persistent save dir; never launch visibly.
- Frame timing (PowerShell): `$env:CCR_GPU='1'; $env:CCR_SIZE='1920x1080'; .\tools\quiet.ps1 -Run "build\game\playthrough_test.exe local\cache\assets --stages 92 --look dreamcast --device mouse --time" -Wait 600`. Backslash paths; check the timing line appeared; never keep TAINTED runs.
