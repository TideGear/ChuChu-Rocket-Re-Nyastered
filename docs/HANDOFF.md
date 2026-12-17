# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep under 6,000 characters (`wc -m`).** Evidence: `docs/recomp.md` (one dated line per result), `docs/audit.md`, `docs/combine.md` section 6, `docs/roadmap.md`.

## State (2026-12-16)

- Not ours, leave alone: untracked `.vscode/`, `nul`, the DeepAI Prompt Repeater process.
- Recomp plays headless: all main screens (recomp.md).
- Sound: CD music matches Flycast. Effects run the original ARM7 driver in C (`rc_arm7.c`, `rc_aica.c`, `rc_aica_pcm.c`; default), bus CSV and WAV byte-identical to the Python reference (`RC_SFX_PY=1`). 136-600 fps headless with `--sfx`.
- Jump Pack: `play.py --rumble-log`, SDL rumble with `--window` (strength level*65535//7). Level 2 unmatched in Flycast (accepted).
- Mobile vibration matches the Android sites (audit.md).

## Next, in order (per step: recomp.md line, commit, push)

1. Effect pictures, second pass (capture only, same rules as `docs/combine.md` "Capture"). First `ninja -C build/game-zig ccr` (the result screen changed). Then, one row each, replacing the old "Command used" (facts checked; widen ticks if cut off, 4 tries; commit every 5 rows; delete scan_* sheets after):
   - 15_result: `CCR_MINUTES=1 CCR_WINPOINT=0`, ticks `4370:4650:40` both.
   - 02a_mode_select: `0:28:4` both, `-- menu`.
   - 02e_stage_select: `CCR_KEYS=R CCR_KEY_TICK=60`, `40:110:10` both, `-- STAGES`.
   - 02f_challenge_select: `CCR_CLEAR_ALL=1 CCR_CLICKS='100:512,384;150:512,384'`, Dreamcast `0:70:10`, Mobile `100:240:20`, `-- CHALLENGE_SELECT -- menu`.
   - 02h_options: `CCR_KEYS=E CCR_KEY_TICK=60 CCR_CLICKS=120:550,461`, `40:390:50` both, `-- OPTIONS`.
   - 16_pause: `CCR_PAUSE_TICK=200` (battle frames, counted after the intro), `400:540:20` both, `-- battle 0 1`.
   - 17a/b/c credits: redo with `-- DC_STAFFROLL -- CREDITS` so both rows come from one run.
   - 07_liftoff: `CCR_FORCE_CLEAR_TICK=200` (play ticks; play starts near tick 400), try `560:840:40`, `-- challenge 0 1`.
   - 08_fail: Puzzle mice start on `CCR_KEYS=' ' CCR_KEY_TICK=60`; stages 0 and 1 never fail (mice circle). Scan `puzzle <n> 1` for n = 2..24 at ticks 300,600,900 (Dreamcast only: `effects_sheet.py scan_<n> 300,600,900 300,600,900 -- puzzle <n> 1`); use the first stage whose pictures show the failure screen.
   - 06_cat_in: `CCR_GBA_ROULETTE=1 CCR_ROULETTE_FORCE=0` gives cats. Scan `400:1800:200`, then narrow to the 8 ticks around the first score drop.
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
