# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep under 6,000 characters (`wc -m`).** Evidence: `docs/recomp.md` (one dated line per result), `docs/audit.md`, `docs/combine.md` section 6, `docs/roadmap.md`.

## State (2026-12-17)

- Not ours, leave alone: untracked `.vscode/`, `nul`, the DeepAI Prompt Repeater process.
- Recomp plays headless: all main screens (recomp.md).
- Sound: CD music matches Flycast. Effects run the original ARM7 driver in C (`rc_arm7.c`, `rc_aica.c`, `rc_aica_pcm.c`; default), bus CSV and WAV byte-identical to the Python reference (`RC_SFX_PY=1`). 136-600 fps headless with `--sfx`.
- Jump Pack and mobile vibration done (recomp.md, audit.md).

## Next, in order (per step: recomp.md line, commit, push)

1. Haiku harness job (write only in local/; not build/ or game/): copy tools/oracle/gba_whole_battle.py to local/gba_mouse_types.py. After boot, poke 0x0300400C = 1. Run a 4P battle (seed 5) for 3000 frames. Every 10 frames read u8 0x03002C61 (type 1 alive) and 0x03002C62 (type 2 alive); save a 2x PNG to local/shots/gbatypes/ the first 6 times only type 1 is alive and the first 6 times only type 2 is alive (name t1_<frame>.png / t2_<frame>.png). View them. Report per type: what the special mouse looks like (colour, any "?" or "50" mark) and whether that matches across its 6 PNGs; list PNGs you could not read.
1b. Android phone layout (audit.md): the board uses the iPad placement on every phone screen; the original sets it up with Render::createPlayfield (ChallengeLoop 0x204ee) and the device camera, to trace (not Haiku). Japanese phone font: slot 1 + widths key 0x122, UTF-16 strings.
2. GBA cats, handicap, battle field and the GBA CPU done (combine.md, gba_notes.md "GBA CPU whole-battle comparison": lockstep 0 differences; harness starts 4P/Team solo). Open: port battles score lower (mice per field 30 vs 15). Taunt phrases ported (audit.md L/R triggers; asset version 19). Next: costume unlocks, mobile Puzzle Edit reach; then DC Puzzle Edit UI.
3. Release: notes in docs/releases/v2026.12.17.md; final check passed (verification.md). Publishing is the user's call.
4. Low: recomp fps dip at frames 4600-5000.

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
- Decisions for the user: (a) "Battle Field" row (GBA speeds, cell moves, 64 mice): keep or fold in; (b) per-CPU GBA Skill in set-up (text only; now Weak); (c) GBA random board per round, or keep the chosen board?
- Backlog (audit.md): Android Mobile Challenge placeholder; challenge_select_diff fails once after a build (exe locked) and with a relative exe path (pass the absolute path); Stage Select RNG reseed; menu mouse picking; mobile Stage Select seam scan; HD Stage Select pixels; Challenge angle Stage 2 tick 367.

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build` (and `gpu`); fuzz `<py> tools/recomp/diff_fuzz.py --cases 3`.
- Run: `<py> tools/recomp/play.py --frames N --press KEY@f1-f2,... [--sfx] [--wav f] [--shot f]`. Shots: `<py> tools/recomp/shots.py <frames> <dir> --at f1,f2 --press ...` (L/R triggers). Env: `RC_VMU`, `RC_BIOS`, `RC_MAPLE_LOG=1`, `RC_NO_PACK`, `RC_SFX_WAV`, `RC_SFX_BUS`, `RC_SFX_PY=1` (Python arm and voices; C is the default), `RC_AICA_LOG=1`.
- Menus (recomp, DC names): Mode Select via `START@1350-1360,START@1510-1520,A@1600-1604` (cursor 4P; order Help, 4P, Team, Challenge, Puzzle, Edit, Network, Homepage, Options; DOWN 40 frames apart). 4P with 3 CPUs: START@1300/1450/1600/1750/1900, A@2100. Jump Pack On: the Dec 11 script shifted +600 (recomp.md).
- Flycast: `build/game/flyhost.exe <core> local/dcsys <save dir> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`; keys `;`-separated, libretro B = DC A. `START@1350-1360;START@1510-1520` = Mode Select. Sound/pack core `local/handoff-check/flycast-reference/flycast_libretro.dll`; `FLYHOST_WAV`, `FLYCAST_AICA_BUS_TRACE`, `FLYHOST_VARS=reicast_device_port1_slot2=Purupuru`.
- Port: `ninja -C build/game-zig ccr input_regression_test`; `<py> tools/run_tests.py --assets local/cache/assets` before a port commit. Port page: `CCR_PRESENTATION=dreamcast CCR_KEYS=DDDDDE CCR_KEY_TICK=120 build/game/ccr.exe local/cache/assets OPTIONS`.
- Disasm: `<py> tools/shdis.py <addr>`; GBA `py -3 tools/gba_dis.py <start> <end>`.
