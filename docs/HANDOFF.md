# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep under 6,000 characters (`wc -m`).** Evidence: `docs/recomp.md` (one dated line per result), `docs/audit.md`, `docs/combine.md` section 6, `docs/roadmap.md`.

## State (2026-12-16)

- Not ours, leave alone: untracked `.vscode/`, `nul`, the DeepAI Prompt Repeater process.
- Recomp plays headless: all main screens (recomp.md).
- Sound: CD music matches Flycast. Effects run the original ARM7 driver in C (`rc_arm7.c`, `rc_aica.c`, `rc_aica_pcm.c`; default), bus CSV and WAV byte-identical to the Python reference (`RC_SFX_PY=1`). 136-600 fps headless with `--sfx`.
- Jump Pack: `play.py --rumble-log`, SDL rumble with `--window` (strength level*65535//7). Level 2 unmatched in Flycast (accepted).
- Mobile vibration matches the Android sites (audit.md).

## Next, in order (per step: recomp.md line, commit, push)

1. Release checks c and d, third run (2026-12-16 reruns: c's diffs were the BIOS font and Android-vs-iPad layouts, not leaks; d's were checks needing other platforms' files, now skipped). Pass/fail only; no code changes; one dated line per check in `docs/verification.md`; commit as TideGear; push. `R` = `local/release_check` (never committed). First `ninja -C build/game-zig ccr input_regression_test challenge_controller_test playthrough_test`. Use the absolute exe path `C:/Dev/ChuChu Rocket/build/game/ccr.exe`.
   c1. Disc + BIOS cache: new folder `R/dcb_files` with the disc zip from `Original Game Files/Dreamcast/` (zip only) and `local/dcsys/dc/dc_boot.bin`; `<py> tools/extract_all.py --game-files R/dcb_files --cache R/dcb_cache` (log must show `[bios]`). Then `<py> tools/look_leak.py <exe> R/dcb_cache/assets local/cache/assets R/leak_dcb --look dreamcast`. Pass: 0 differ.
   c2. All-mobile cache: new folder `R/mall_files` with copies of `Original Game Files/Android` and `Original Game Files/iOS` as subfolders; `<py> tools/extract_all.py --game-files R/mall_files --cache R/mall_cache`. Then `<py> tools/look_leak.py <exe> R/mall_cache/assets local/cache/assets R/leak_mall --look mobile`. Pass: 0 differ.
   For any differing screen, keep `R/leak_*/<name>_pair.png` (left: single cache, right: full) and list the names; do not delete the folders.
   d. `<py> tools/run_tests.py --assets X` for X in `R/dc_cache/assets`, `R/mob_cache/assets`, `R/dcb_cache/assets`, `R/mall_cache/assets`, `local/cache/assets`. Record pass/fail counts and failing test names per cache.
   Stop after step 1 and report.
2. Vibration leftover: the variable gating `FUN_0003b8f0` (iOS `RO_PuzzleRocketExec`).
3. Low: drawn fps dip at frames 4600-5000.

**No loops:** never repeat an attempt that already failed with the same inputs; a step that fails twice the same way is recorded blocked and you go to the next step. Put key lists in the finding line.

## Rules

- Read the decompile before any capture; record addresses. No guessed constants.
- Translator/runtime claims are checked against `sh4.py` or Flycast frames, never the port.
- Generated C, binaries, RAM dumps, Flycast output stay in `local/`. Never commit BIOS, disc, manual or game files.
- Headless only: never `--window`, never open audio or a visible window unless the user asks.
- Commit as TideGear, no AI attribution (check `git log -1 --format=%an`). goal.md under 9,000 chars; never raise a cap.
- Long runs: run in background, redirect to a file under `local/`, use `python -u`; stop what you start.

## Pitfalls

- Flycast core loads only from PowerShell with an absolute path (`(Resolve-Path ...).Path`).
- Flyhost keys are libretro names: `A` = DC B, `B` = DC A (the recomp `play.py` keys are DC names). Flycast has no VMU prompt, so it needs one confirm fewer. Recomp: press START by frame 730, or the attract demo starts and adds its sounds.
- Flycast rumble/AICA frames vary between runs even with `FLYHOST_SYNC=1`; compare within one run.

## Frozen / blocked / backlog

- Puzzle checklist loop frozen (19/59): only playability blockers.
- Blocked on the user: license choice before reusing Flycast (GPL-2) code.
- Backlog: Stage Select RNG reseed; menu mouse picking; mobile Stage Select seam scan; HD Stage Select pixels; Challenge angle Stage 2 tick 367.

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build` (and `gpu`); fuzz `<py> tools/recomp/diff_fuzz.py --cases 3`.
- Run: `<py> tools/recomp/play.py --frames N --press KEY@f1-f2,... [--sfx] [--wav f] [--shot f]`. Shots: `<py> tools/recomp/shots.py <frames> <dir> --at f1,f2 --press ...` (L/R triggers). Env: `RC_VMU`, `RC_BIOS`, `RC_MAPLE_LOG=1`, `RC_NO_PACK`, `RC_SFX_WAV`, `RC_SFX_BUS`, `RC_SFX_PY=1` (Python arm and voices; C is the default), `RC_AICA_LOG=1`.
- Menus (recomp, DC names): Mode Select via `START@1350-1360,START@1510-1520,A@1600-1604` (cursor 4P; order Help, 4P, Team, Challenge, Puzzle, Edit, Network, Homepage, Options; DOWN 40 frames apart). 4P with 3 CPUs: START@1300/1450/1600/1750/1900, A@2100. Jump Pack On: the Dec 11 script shifted +600 (recomp.md).
- Flycast: `build/game/flyhost.exe <core> local/dcsys <save dir> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`; keys `;`-separated, libretro B = DC A. `START@1350-1360;START@1510-1520` = Mode Select. Sound/pack core `local/handoff-check/flycast-reference/flycast_libretro.dll`; `FLYHOST_WAV`, `FLYCAST_AICA_BUS_TRACE`, `FLYHOST_VARS=reicast_device_port1_slot2=Purupuru`.
- Port: `ninja -C build/game-zig ccr input_regression_test`; `<py> tools/run_tests.py --assets local/cache/assets` before a port commit. Port page: `CCR_PRESENTATION=dreamcast CCR_KEYS=DDDDDE CCR_KEY_TICK=120 build/game/ccr.exe local/cache/assets OPTIONS`.
- Disasm: `<py> tools/shdis.py <addr>`; ARM driver `<py> tools/recomp/armd.py local/recomp/drv_image.bin <start> <end>`.
