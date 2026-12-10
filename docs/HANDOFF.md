# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep this file under 6,000 characters.** State, next steps, blocked items, backlog and commands only. Evidence: `docs/recomp.md` (recomp findings), `docs/roadmap.md`, `docs/audit.md` (coverage), `docs/combine.md` (version differences). Old long-form handoff: `docs/archive/handoff_2026-12-06.md`.

## State (2026-12-09, stopped here on request)

- `main` = `origin/main`. Only untracked: `.vscode/`, a stray `nul` file (not ours to commit).
- Goal.md milestone: "Recomp playable" reached; now "Recomp sound".
- Plays headless: title, VMU, Mode Select, 4P Battle, Team Battle (to Winner), Stage Challenge (to result), Puzzle, Puzzle Edit (build, play, save to VMU), all Options pages. Not tried: Help, Network, Homepage.
- Music (CD) matches Flycast. Sound effects run through the original ARM7 driver; the title cue matches Flycast register for register and all 24 battle key-on settings appear. Python speed: about 3 fps with `--sfx`.
- Jump Pack: the recomp reports it (socket 2) and logs the game's commands; no host rumble yet. Flycast rumbles when a cat enters the human player's rocket (seen: strength 37448 and 18724).
- `game/` was not changed this session (full suite not re-run; last recorded 31/31).

## Next, in order

1. Jump Pack: decode command 14's condition word (second word; `00000010` = zero power, sent when the option is switched and at match start), check the recomp sends power when a cat enters player 1's rocket (probe: scores = 4 u32 at RAM `0x1af500`; `rc_vib_get`), compare with Flycast `rumble.log`, then SDL rumble in `play.py`.
2. ARM7 core and AICA voices in C (port of `arm7_interp.py` + `arm7_aica.py` + `aica_voices.py`; verify against `FLYCAST_AICA_BUS_TRACE` as in recomp.md), so `--window` has sound in real time. Also start the driver when the game releases ARM reset instead of at frame 300 (`play.py SFX_START`).
3. fps per mode through `tools/quiet.ps1` (`play.py --report 100 [--nodraw]`; targets 60+ drawing, 200+ without; CLEAN runs only). Not measured this session.
4. Controllers 2-4 in the recomp's Maple model (only port A answers).
5. Version differences (`docs/combine.md` section 6): GBA roulette outcomes in `gba_oracle.py` first, then Android menu reachability, board scans. Mobile vibration in the port (4 events, 300 ms, option row; audit.md claims table).

## Rules for the recomp

- Every translator or runtime claim is tested against `sh4.py` (0 mismatches) or a Flycast frame, never against the port.
- Generated C, binaries and RAM dumps stay under `local/`; commit only tools, runtime source, tests and docs.
- One finding line in `docs/recomp.md` per result (including negatives); commit and push per step.
- Never open a window or audio device unless the user asks.

## Frozen / blocked / backlog

- Puzzle checklist loop is frozen (19 of 59 closed): only fixes that block playability (`tools/audit_totals.py --next --visible`).
- Blocked on the user: license choice before any Flycast (GPL-2) code is reused.
- Backlog: mobile Stage Select seam scan; HD Stage Select pixel check; Challenge angle Stage 2 tick 367.

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Recomp build: `<py> tools/recomp/translate.py`, `<py> tools/recomp/rcbackend.py build` (and `gpu`); fuzz: `<py> tools/recomp/diff_fuzz.py --cases 3`.
- Run: `<py> tools/recomp/play.py --frames N --press START@720-730,START@900-910[,...] [--sfx] [--wav out.wav] [--shot out.png]` (`--window` only on request). Screens: `<py> tools/recomp/shots.py <frames> <dir> --at f1,f2 --press ...` (L, R = triggers; one comma list). Mode Select is ready about frame 1215; `RC_VMU=file`, `RC_BIOS=dc_boot.bin`, `RC_MAPLE_LOG=1`, `RC_SFX_WAV=`, `RC_SFX_BUS=`.
- Mode Select order (cursor starts on 4P Battle): Help, 4P, Team, Challenge, Puzzle, Edit, Network, Homepage, Options.
- Flycast: `build/game/flyhost.exe <core> local/dcsys <save dir> "local/dc_ref/disc/<USA>.cue" <frames> <out prefix> [shots] [keys]`; keys separated by `;`, libretro B = DC A and A = DC B. Flow: `START@1350-1360;START@1510-1520` reaches Mode Select. `FLYHOST_SYNC=1`; rumble/AICA frames still vary between runs, so take shots in the same run.
- Flycast sound/pack: core `local/handoff-check/flycast-reference/flycast_libretro.dll` (absolute path, from PowerShell); `FLYHOST_WAV`, `FLYCAST_AICA_BUS_TRACE`; `FLYHOST_VARS=reicast_device_port1_slot2=Purupuru` (rumble.log in the save dir). `FLY_DUMP=1`, `FLY_POKE=0:<offset>=<u32>`, `FLYHOST_STATE=<.state>`.
- Port build/tests: `ZIG_GLOBAL_CACHE_DIR=".../local/tools/windows/zig-cache" local/tools/windows/ninja-1.12.1/ninja.exe -j 2 -C build/game-zig ccr input_regression_test`; `<py> tools/run_tests.py --assets local/cache/assets` before a port commit.
- Parity: `CCR_GPU=1 <py> tools/parity.py local/cache-bios/assets --only <case> --out <dir>`.
- Decompile: `analysis/decomp/dc_1st/1ST_READ.BIN.c`; `<py> tools/shdis.py <addr>`; ARM7 driver: `<py> tools/recomp/armd.py local/recomp/drv_image.bin <start> <end>`.
