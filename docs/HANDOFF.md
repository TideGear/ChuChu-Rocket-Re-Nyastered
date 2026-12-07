# Handoff — Dreamcast Puzzle milestone

**Keep this file under 6,000 characters.** State, the work loop, blocked items, backlog and commands only. Evidence goes in `docs/roadmap.md` (one line per change); coverage in `docs/checklists/dc_puzzle.md`. Old long-form handoff: `docs/archive/handoff_2026-12-06.md`.

## Work loop (every session, in order)

1. `tools/audit_totals.py --next` names the row. Work on that row only.
2. Read the row's evidence and the decompile at its addresses (`analysis/decomp/dc_1st/1ST_READ.BIN.c`, `tools/shdis.py`) before any capture.
3. Do the row's `next` action. End the row in exactly one state:
   - **closed**: verified / accepted / untestable, with numbers from `tools/parity.py` in the row;
   - **progressed**: tries +1 (never more), `next` rewritten to one new action;
   - **blocked**: only at tries 2 with `DECIDE: <residue numbers>; accept as <cause> or keep open?`, or at any tries with `NEEDS: <file / hardware / decision only the user has>`. Never ask to reset or raise the try cap. A VISIBLE row is never blocked: fix it.
4. Any element crop mean above 5, or a defect you can see in the comparison sheet, is VISIBLE: rewrite `next` to start with `VISIBLE:` and fix it before anything else.
5. Before closing a row, view the comparison sheet (reference | port | heatmap). Check that the full-frame errors of other cases did not rise: a fix that improves one frame and worsens others is a regression.
6. Commit once per row: code + test + checklist row + one roadmap line. Full suite first, then commit and push. The pre-commit hook (`tools/hooks`, `audit_totals.py --check`) rejects multi-row commits, tries jumps, bad blocks and over-cap docs. Never bypass a hook, never edit the hook or the check.
7. Report: row, new status, totals line.

## State (2026-12-07, after review of the first loop run)

- `dc_puzzle.md`: see `audit_totals.py`. The first run closed P08 properly. It also forced the parked dome to 1.20 (reverted in `1d08489`: every Puzzle frame got worse), used the no-BIOS cache against BIOS references, and blocked rows by asking to raise the cap. All of these are now caught by the hook.
- References made with the BIOS must be compared with `local/cache-bios/assets` (v18 + BIOS font, built 2026-12-07; v17 copy kept in `local/cache-bios-v17`). `local/cache/assets` is the no-BIOS cache: use it for tests and no-BIOS checks only.
- NumPy 2.5.5 is installed in the bundled Python, so `tools/parity.py` works. Hand-computed metrics are no longer acceptable.
- P16: stage 92 at 1080p, CPU median 18.2 ms, 428 of 588 frames over budget (2026-12-07, CLEAN).
- Full suite 31/31. Untracked `.vscode/` belongs to the user: leave it.

## Blocked (needs the user)

- none

## Backlog (outside the milestone; touch only if it blocks a row)

- Mobile Stage Select seam scan; HD Stage Select original-loop pixel check (from P17).
- Challenge angle Stage 2 tick 367 needs aligned Flycast evidence.
- Battle/Challenge launch-body and cursor parity follow-ups (roadmap 2026-11-30..12-02).

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`; plain python is not on PATH)

- Build: `ZIG_GLOBAL_CACHE_DIR="C:/Dev/ChuChu Rocket/local/tools/windows/zig-cache" local/tools/windows/ninja-1.12.1/ninja.exe -j 2 -C build/game-zig ccr input_regression_test`.
- Full tests: `<py> tools/run_tests.py --assets local/cache/assets` (31/31 or more before a commit).
- Progress: `<py> tools/audit_totals.py --next`, `--list`, `--check`.
- Parity: `CCR_GPU=1 <py> tools/parity.py local/cache-bios/assets --only <case> --out <dir>`; cases in `tools/parity_manifest.json`; the sheet `<dir>/<case>.png` shows reference | port | heatmap. Pass bar: goal.md.
- Port frame: `CCR_GPU=1 CCR_SIZE=640x480 CCR_MODELS=1 CCR_KEYS=<keys> CCR_KEY_TICK=<n> CCR_TICKS=<n> CCR_GLOBAL_TIME=<Flycast clock, RAM 0x1ae8d8> CCR_SHOT=<bmp> build/game/ccr.exe local/cache-bios/assets puzzle <stage>`; `CCR_KEYS_UP`/`CCR_KEYUP_TICK` release keys.
- Flycast frame: `build/game/flyhost.exe "C:/Users/Tideg/My Drive/RetroArch/Cores/flycast_libretro.dll" <copy of local/ja-capture/sys> <empty save dir> <USA .cue> <frames> <out prefix> [shots] [keys "X@5-7"]`. Keys: A B X Y START UP DOWN LEFT RIGHT L R (R = R2 trigger); X places the north arrow. `FLYHOST_STATE=<.state>` resumes (frames restart at 0); `FLY_DUMP=1` writes `.state` + `.ram`; `FLY_POKE=0:<ram offset>=<u32>` forces RAM each frame (costume 0x1ae8d0: 1 Chao, 2 Pian; Puzzle clear masks 0x22d8a4 + 4*group). Existing references: `local/dc_ref/`, `local/star-trace/`. Full command lines: search the roadmap archive for `flyhost`. Never use a persistent save dir; never launch visibly.
- Frame timing (PowerShell): `$env:CCR_GPU='1'; $env:CCR_SIZE='1920x1080'; .\tools\quiet.ps1 -Run "build\game\playthrough_test.exe local\cache\assets --stages 92 --look dreamcast --device mouse --time" -Wait 600`. Backslash paths. quiet.ps1 prints CLEAN even if the command failed: check that the timing line appeared. Never keep TAINTED runs.
- Audio session (S-* rows): voices are already sample-exact (S-voices), so only the trigger frame is open. Flycast `FLYHOST_WAV=<wav>` (+ `.frames.csv`, see `docs/audio.md`); port `CCR_SFX_LOG=1` prints `sfx cue N at globalTime T` for the same inputs.
