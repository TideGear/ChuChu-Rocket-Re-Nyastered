# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep under 6,000 characters (`wc -m`).** Evidence: `docs/recomp.md` (one dated line per result), `docs/audit.md`, `docs/combine.md` section 6, `docs/roadmap.md`.

## State (2026-12-16)

- Not ours, leave alone: untracked `.vscode/`, `nul`, the DeepAI Prompt Repeater process.
- Recomp plays headless: all main screens (recomp.md).
- Sound: CD music matches Flycast. Effects run the original ARM7 driver in C (`rc_arm7.c`, `rc_aica.c`, `rc_aica_pcm.c`; default), bus CSV and WAV byte-identical to the Python reference (`RC_SFX_PY=1`). 136-600 fps headless with `--sfx`.
- fps (quiet): menus 250-490 nodraw; 4P battle 1,300-1,500 nodraw.
- Jump Pack: `play.py --rumble-log`, SDL rumble with `--window` (strength level*65535//7). Level 2 unmatched in Flycast (accepted, no more runs).
- Web: `rc_coro.c` fiber backend passes a ping-pong harness; the game itself is not built for web yet.
- Mobile vibration (20989e7): option row and 300 ms are right, **the events are wrong** (Next 1).
- GBA battles run in the title demo: `py -3 tools/oracle/gba_roulette.py analysis/gba/ccr.gba 2800 <index>` forces any of the 12 outcomes.

## Next, in order (per step: recomp.md line, commit, push)

1. **Fix the mobile vibration events** (`libccrjni.so.c`, audit.md "Mobile vibration" row). Android buzzes on: a 50 or ? mouse entering a battle rocket, never a normal mouse (`FUN_00035488`: type 1 or 2); each rocket departure after a battle, with SE 0x15 (`FUN_0003bb18`); the 1P rocket departure (`FUN_0003b8f0`); the congratulations (`FUN_0002a81c`). The port buzzes on every mouse, only in ChallengeMode; BattleMode has just the congratulations, PuzzleMode nothing. Remove the stale "duration is an assumption" comment. Add a test that counts requests per event.
2. **GBA roulette outcomes** (combine.md 6): for each index 0-11 run `gba_roulette.py` with a PNG prefix, read the banner and effect from frames and the handler code, map to the Dreamcast/mobile 8, update combine.md and rules_events.md.
3. **SE per mode vs Flycast**: `<py> tools/recomp/keyons.py <RC_SFX_BUS csv> <FLYCAST_AICA_BUS_TRACE csv>` (checked on the Dec 9 battle pair; do not count register 0 bit 15, it is only a strobe). Stage Challenge Dec 15 traces: 14 common, 2 Flycast-only (sample 0x042e24), states not matched. Same-run shots on both sides, then Stage Challenge, Puzzle, Team Battle, Puzzle Edit, Options SE test.
4. **Recomp web build**: link the generated C with the fiber backend, run it under node to the title, record size and fps.
5. Low priority: drawn fps dip at frames 4600-5000 (46-58 fps).

Before recording "blocked": search docs/, tools/ and analysis/decomp for the subject and name what you searched; view a frame to confirm which screen the run is on.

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
- Flyhost keys are libretro names: `A` = DC B, `B` = DC A (the recomp `play.py` keys are DC names).
- Flycast rumble/AICA frames vary between runs even with `FLYHOST_SYNC=1`; compare within one run.

## Frozen / blocked / backlog

- Puzzle checklist loop frozen (19/59): only playability blockers.
- Blocked on the user: license choice before reusing Flycast (GPL-2) code.
- Backlog: Stage Select RNG reseed; menu mouse picking; mobile Stage Select seam scan; HD Stage Select pixels; Challenge angle Stage 2 tick 367; commit 5ba4847 has a noreply author email (no force push).

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build` (and `gpu`); fuzz `<py> tools/recomp/diff_fuzz.py --cases 3`.
- Run: `<py> tools/recomp/play.py --frames N --press KEY@f1-f2,... [--sfx] [--wav f] [--shot f]`. Shots: `<py> tools/recomp/shots.py <frames> <dir> --at f1,f2 --press ...` (L/R triggers). Env: `RC_VMU`, `RC_BIOS`, `RC_MAPLE_LOG=1`, `RC_NO_PACK`, `RC_SFX_WAV`, `RC_SFX_BUS`, `RC_SFX_PY=1` (Python arm and voices; C is the default), `RC_AICA_LOG=1`.
- Menus (recomp, DC names): Mode Select via `START@1350-1360,START@1510-1520,A@1600-1604` (cursor 4P; order Help, 4P, Team, Challenge, Puzzle, Edit, Network, Homepage, Options; DOWN 40 frames apart). 4P with 3 CPUs: START@1300/1450/1600/1750/1900, A@2100. Jump Pack On: the Dec 11 script shifted +600 (recomp.md).
- Flycast: `build/game/flyhost.exe <core> local/dcsys <save dir> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`; keys `;`-separated, libretro B = DC A. `START@1350-1360;START@1510-1520` = Mode Select. Sound/pack core `local/handoff-check/flycast-reference/flycast_libretro.dll`; `FLYHOST_WAV`, `FLYCAST_AICA_BUS_TRACE`, `FLYHOST_VARS=reicast_device_port1_slot2=Purupuru`.
- Port: `ninja -C build/game-zig ccr input_regression_test`; `<py> tools/run_tests.py --assets local/cache/assets` before a port commit. Port page: `CCR_PRESENTATION=dreamcast CCR_KEYS=DDDDDE CCR_KEY_TICK=120 build/game/ccr.exe local/cache/assets OPTIONS`.
- Disasm: `<py> tools/shdis.py <addr>`; ARM driver `<py> tools/recomp/armd.py local/recomp/drv_image.bin <start> <end>`.
