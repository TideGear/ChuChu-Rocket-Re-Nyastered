# Handoff — Dreamcast recomp spike and lockstep oracle

**Keep this file under 6,000 characters.** State, work loops, blocked items, backlog and commands only. Evidence goes in `docs/roadmap.md`; the recomp plan, exit criteria and findings log are in `docs/recomp.md`; Puzzle coverage is in `docs/checklists/dc_puzzle.md`. Old long-form handoff: `docs/archive/handoff_2026-12-06.md`.

## Direction (user, 2026-12-08)

No more hand re-implementation of Dreamcast logic. Track 1 extends `tools/oracle/sh4.py` into a lockstep oracle. Track 2 is a static-recomp spike of `1ST_READ.BIN`, time-boxed to 2026-12-15, ending in a go/no-go recorded in `docs/recomp.md`. New Dreamcast modes wait for that decision. The Puzzle checklist is frozen except for VISIBLE rows.

## Recomp/oracle loop (main work)

1. Milestone "Recomp sound" (goal.md). Reached: Flycast compare (`fly_compare.py`), GPU renderer, SDL host (`play.py`, headless default, keyboard/mouse as pad, `--events`), CD music (`--wav`), sound effects through the original ARM7 driver (`arm7_aica.py`, `aica_voices.py`, `play.py --sfx`; title cue = Flycast register for register), Jump Pack device (`rc_hw.c`, `rc_vib_get`), all modes but Help/Network/Homepage headless. Next: ARM core + voices in C (Python runs 3 fps), Jump Pack vs Flycast (`local/recomp/pack/rumble.log`) and host rumble, fps via quiet.ps1 (`play.py --report 100 [--nodraw]`). Versions: `docs/combine.md`.
2. Every translator or runtime claim is tested against `sh4.py` (0 mismatches) or a Flycast frame, never against the port.
3. Generated C, binaries and RAM dumps stay under `local/`; commit only tools, runtime source, tests and docs.
4. One finding line in `docs/recomp.md` per result (including negatives); commit and push per working step.

## Checklist loop (FROZEN 2026-12-09: only fixes that block playability; Dreamcast parity moves to the recomp)

1. `tools/audit_totals.py --next --visible` names the row; stop when it prints `NO VISIBLE ROW`.
2. Read the row's evidence and decompile addresses; fix the defect; measure with `tools/parity.py` on `local/cache-bios/assets` for BIOS references; view the sheet; confirm `puzzle01_run_2450` full error did not rise above 0.5.
3. End the row closed, or progressed (tries +1) with a new `VISIBLE:` next. A VISIBLE row is never blocked.
4. One commit per row (code + test + row + one roadmap line). The pre-commit hook enforces the rules; never bypass or edit it.

## State (2026-12-09)

- `main` = `origin/main`. Puzzle checklist: 19 of 59 closed (frozen).
- Recomp tools in `tools/recomp/` (translate, rcbackend build/gpu, boot, play, shots, fly_compare, sound, arm7_aica, armd); runtime in `tools/recomp/runtime/`. Findings: `docs/recomp.md`.
- Flycast sound reference: `FLYHOST_SYNC=1 FLYHOST_WAV=x.wav FLYCAST_AICA_BUS_TRACE=x.bus.raw` with `local/handoff-check/flycast-reference/flycast_libretro.dll` (absolute path); `FLYHOST_VARS=reicast_device_port1_slot2=Purupuru` adds a Jump Pack (rumble.log in the save dir).
- Caches: `local/cache-bios/assets` (BIOS font) for references; `local/cache/assets` (no BIOS) for tests.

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
