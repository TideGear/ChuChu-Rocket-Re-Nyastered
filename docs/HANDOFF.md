# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep under 6,000 characters (`wc -m`).** Evidence: `docs/recomp.md` (one dated line per result), `docs/audit.md`, `docs/combine.md` section 6, `docs/roadmap.md`.

## State (2026-12-17)

- Not ours, leave alone: untracked `.vscode/`, `nul`, the DeepAI Prompt Repeater process.
- Recomp plays headless: all main screens (recomp.md).
- Sound: CD music matches Flycast. Effects run the original ARM7 driver in C (`rc_arm7.c`, `rc_aica.c`, `rc_aica_pcm.c`; default), bus CSV and WAV byte-identical to the Python reference (`RC_SFX_PY=1`). 136-600 fps headless with `--sfx`.
- Jump Pack: `play.py --rumble-log`, SDL rumble with `--window` (strength level*65535//7). Level 2 unmatched in Flycast (accepted).
- Mobile vibration matches the Android sites (audit.md).

## Next, in order (per step: recomp.md line, commit, push)

1. Haiku harness job (no build): `gba_cat_growth_probe.py` crashes (UC_ERR_READ_UNMAPPED, gba_oracle.py:139) somewhere between N=20000 (ok) and 60000. Bisect N to within 500 frames (each run under a minute), then for the last good N and the first bad N report the output lines and the traceback's last 6 lines, plus `sed -n 125,145p tools/oracle/gba_oracle.py`. Files to `local/shots/haiku/bisect_N.txt`. Reply verbatim; change nothing.
1b. Android phone layout (audit.md): the board uses the iPad placement on every phone screen; the original sets it up with Render::createPlayfield (ChallengeLoop 0x204ee) and the device camera, to trace (not Haiku). Japanese phone font: slot 1 + widths key 0x122, UTF-16 strings.
2. GBA cats/handicap decoded (gba_notes.md "GBA cats"); engine flags done. Decisions for the user: (a) offer the GBA cat rules (growth after 50, half loss, leaving over 99) as a Battle setting, and how to show a big cat without new art (scale the model?); (b) offer the GBA handicap (needs a per-player setup control). Next: GBA CPU whole-battle diff, then goal step 3.
2b. GBA sets: Puzzle 100, Battle Boards and Challenge settings done (gba_notes.md); open: diff the port's GBA Challenge against `gba_challenge_survey.py` output.
3. Release: notes drafted in docs/releases/v2026.12.17.md; final check passed 2026-12-17 (verification.md). Publishing is the user's call.
4. Low: recomp drawn fps dip at frames 4600-5000 (battle start).

**No loops:** never repeat an attempt that already failed with the same inputs; a step that fails twice the same way is recorded blocked and you go to the next step. Put key lists in the finding line.

## Rules

- Read the decompile before any capture; record addresses. No guessed constants.
- Translator/runtime claims are checked against `sh4.py` or Flycast frames, never the port.
- Generated C, binaries, RAM dumps, Flycast output stay in `local/`. Never commit BIOS, disc, manual or game files.
- Headless only: never `--window`, never open audio or a visible window unless the user asks.
- Commit as TideGear, no AI attribution (check `git log -1 --format=%an`). goal.md under 9,000 chars; never raise a cap.
- Long runs: run in background, redirect to a file under `local/`, use `python -u`; stop what you start.

## Pitfalls

- Never run tests and `ccr.exe` captures at the same time.
- `ccr --prepare` writes the user's real data folder: never run it in checks; use `setup.cmd -GameFiles <x> -Cache <empty folder>`.

- Flycast core loads only from PowerShell with an absolute path (`(Resolve-Path ...).Path`).
- Flyhost keys are libretro names: `A` = DC B, `B` = DC A (the recomp `play.py` keys are DC names). Flycast has no VMU prompt, so it needs one confirm fewer. Recomp: press START by frame 730, or the attract demo starts and adds its sounds.
- Flycast rumble/AICA frames vary between runs even with `FLYHOST_SYNC=1`; compare within one run.

## Frozen / blocked / backlog

- Puzzle checklist loop frozen (19/59): only playability blockers.
- Blocked on the user: license choice before reusing Flycast (GPL-2) code.
- Backlog: Android-only Mobile Challenge placeholder (audit.md, needs an Android libccrjni trace); challenge_select_diff's first run after a build fails with Access is denied (exe still locked), rerun passes; Stage Select RNG reseed; menu mouse picking; mobile Stage Select seam scan; HD Stage Select pixels; Challenge angle Stage 2 tick 367.

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build` (and `gpu`); fuzz `<py> tools/recomp/diff_fuzz.py --cases 3`.
- Run: `<py> tools/recomp/play.py --frames N --press KEY@f1-f2,... [--sfx] [--wav f] [--shot f]`. Shots: `<py> tools/recomp/shots.py <frames> <dir> --at f1,f2 --press ...` (L/R triggers). Env: `RC_VMU`, `RC_BIOS`, `RC_MAPLE_LOG=1`, `RC_NO_PACK`, `RC_SFX_WAV`, `RC_SFX_BUS`, `RC_SFX_PY=1` (Python arm and voices; C is the default), `RC_AICA_LOG=1`.
- Menus (recomp, DC names): Mode Select via `START@1350-1360,START@1510-1520,A@1600-1604` (cursor 4P; order Help, 4P, Team, Challenge, Puzzle, Edit, Network, Homepage, Options; DOWN 40 frames apart). 4P with 3 CPUs: START@1300/1450/1600/1750/1900, A@2100. Jump Pack On: the Dec 11 script shifted +600 (recomp.md).
- Flycast: `build/game/flyhost.exe <core> local/dcsys <save dir> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`; keys `;`-separated, libretro B = DC A. `START@1350-1360;START@1510-1520` = Mode Select. Sound/pack core `local/handoff-check/flycast-reference/flycast_libretro.dll`; `FLYHOST_WAV`, `FLYCAST_AICA_BUS_TRACE`, `FLYHOST_VARS=reicast_device_port1_slot2=Purupuru`.
- Port: `ninja -C build/game-zig ccr input_regression_test`; `<py> tools/run_tests.py --assets local/cache/assets` before a port commit. Port page: `CCR_PRESENTATION=dreamcast CCR_KEYS=DDDDDE CCR_KEY_TICK=120 build/game/ccr.exe local/cache/assets OPTIONS`.
- Disasm: `<py> tools/shdis.py <addr>`; ARM driver `<py> tools/recomp/armd.py local/recomp/drv_image.bin <start> <end>`.
