# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep under 6,000 characters (`wc -m`).** Evidence: `docs/recomp.md` (one dated line per result), `docs/audit.md`, `docs/combine.md` section 6, `docs/roadmap.md`.

## State (2026-12-18)

- Not ours, leave alone: untracked `.vscode/`, `nul`, the DeepAI Prompt Repeater process.
- Sound: CD music matches Flycast. Effects run the original ARM7 driver in C (`rc_arm7.c`, `rc_aica.c`, `rc_aica_pcm.c`; default), bus CSV and WAV byte-identical to the Python reference (`RC_SFX_PY=1`).
- Haiku done signal: Haiku writes local/haiku_done.txt at the end of each job; `sh local/haiku_watch.sh` (background) exits on that file or a changed reply (also on interim replies).
- Jump Pack and mobile vibration done (recomp.md, audit.md).

## Next, in order (per step: recomp.md line, commit, push)

1. Haiku harness: trace Android phone field projection from render code and dataPhone. Record draw node, camera, transforms, viewport and source addresses in local/phone_field_trace.txt. No build/ or game/ edits; signal done.

1a. Puzzle Edit populated preview blocked after two failed captures: local/edcap/populated_board.txt, pe_out/pr_01500.png. Key sounds and X/Y mid-text blocked after two attempts each: local/edcap/se_triggers.txt and kbd_xy.txt. Legend projection blocked: local/edcap/legend_trace.txt and fl_motion.txt.

1b. GBA Options blocked twice: local/gba_options_draft.patch and gba_opts_commit_20261219.log. Check 0x08002784 band and 0x030033CC write.
1c. Rank blocked twice: local/rank_trace.txt; missing calls and differing outcomes.
1d. Android phone layout (audit.md): the board uses the iPad placement on every phone screen; the original sets it up with Render::createPlayfield (ChallengeLoop 0x204ee) and the device camera, to trace (not Haiku). Japanese phone font: slot 1 + widths key 0x122, UTF-16 strings.
2. GBA cats, handicap, battle field and the GBA CPU done (combine.md, gba_notes.md "GBA CPU whole-battle comparison": lockstep 0 differences; harness starts 4P/Team solo). Open: field and scores; alignment unresolved (local/gba_field_alignment.txt).
3. Release v2026.12.17 ready (verification.md); publishing is the user's call.

**No loops:** never repeat an attempt that already failed with the same inputs; a step that fails twice the same way is recorded blocked and you go to the next step. Put key lists in the finding line.

## Rules

- Read the decompile before any capture; record addresses. No guessed constants.
- Translator/runtime claims are checked against `sh4.py` or Flycast frames, never the port.
- Generated C, binaries, RAM dumps, Flycast output stay in `local/`. Never commit BIOS, disc, manual or game files.
- Headless only: never `--window`, never open audio or a visible window unless the user asks.
- **Done signal:** your last action in every job is to write `local/haiku_done.txt` with one line: `<step> PASS|FAIL <short summary>` (overwrite it).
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
- Decisions for the user: none open.
- Backlog (audit.md): Android Mobile Challenge placeholder; challenge_select_diff fails once after a build (exe locked) and with a relative exe path (pass the absolute path); Stage Select RNG reseed; menu mouse picking; mobile Stage Select seam scan; HD Stage Select pixels; Challenge angle Stage 2 tick 367.

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build` (and `gpu`); fuzz `<py> tools/recomp/diff_fuzz.py --cases 3`.
- Run: `<py> tools/recomp/play.py --frames N --press KEY@f1-f2,... [--sfx] [--wav f] [--shot f]`. Shots: `<py> tools/recomp/shots.py <frames> <dir> --at f1,f2 --press ...` (L/R triggers). Env: `RC_VMU`, `RC_BIOS`, `RC_MAPLE_LOG=1`, `RC_NO_PACK`, `RC_SFX_WAV`, `RC_SFX_BUS`, `RC_SFX_PY=1` (Python arm and voices; C is the default), `RC_AICA_LOG=1`.
- Menus (recomp, DC names): Mode Select via `START@1350-1360,START@1510-1520,A@1600-1604` (cursor 4P; order Help, 4P, Team, Challenge, Puzzle, Edit, Network, Homepage, Options; DOWN 40 frames apart). 4P with 3 CPUs: START@1300/1450/1600/1750/1900, A@2100. Jump Pack On: the Dec 11 script shifted +600 (recomp.md).
- Flycast: `build/game/flyhost.exe <core> local/dcsys <save dir> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`; keys `;`-separated, libretro B = DC A. `START@1350-1360;START@1510-1520` = Mode Select. Sound/pack core `local/handoff-check/flycast-reference/flycast_libretro.dll`; `FLYHOST_WAV`, `FLYCAST_AICA_BUS_TRACE`, `FLYHOST_VARS=reicast_device_port1_slot2=Purupuru`.
- Port: `ninja -C build/game-zig ccr input_regression_test`; `<py> tools/run_tests.py --assets local/cache/assets` before a port commit. Port page: `CCR_PRESENTATION=dreamcast CCR_KEYS=DDDDDE CCR_KEY_TICK=120 build/game/ccr.exe local/cache/assets OPTIONS`.
- Disasm: `<py> tools/shdis.py <addr>`; GBA `py -3 tools/gba_dis.py <start> <end>`.
