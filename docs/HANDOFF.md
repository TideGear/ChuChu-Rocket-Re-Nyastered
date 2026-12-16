# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep under 6,000 characters (`wc -m`).** Evidence: `docs/recomp.md` (one dated line per result), `docs/audit.md`, `docs/combine.md` section 6, `docs/roadmap.md`.

## State (2026-12-16)

- Not ours, leave alone: untracked `.vscode/`, `nul`, the DeepAI Prompt Repeater process.
- Recomp plays headless: all main screens (recomp.md).
- Sound: CD music matches Flycast. Effects run the original ARM7 driver in C (`rc_arm7.c`, `rc_aica.c`, `rc_aica_pcm.c`; default), bus CSV and WAV byte-identical to the Python reference (`RC_SFX_PY=1`). 136-600 fps headless with `--sfx`.
- fps (quiet, nodraw): menus 250-490; 4P battle 1,300-1,500.
- Jump Pack: `play.py --rumble-log`, SDL rumble with `--window` (strength level*65535//7). Level 2 unmatched in Flycast (accepted).
- Web: `tools/recomp/web/` builds and boots under node; frame 600 byte-identical to native (rebuilt and checked twice).
- Mobile vibration matches the Android sites (audit.md).
- GBA battles run in the title demo: `py -3 tools/oracle/gba_roulette.py analysis/gba/ccr.gba 2700 <index>` forces an outcome.

## Next, in order (per step: recomp.md line, commit, push)

1. **GBA roulette labels in setup (Haiku)**: `do_gba` in `tools/extract_all.py` also writes `<assets>/gba/roulette_labels.tex.bin`. Put the code in a new `tools/export_gba_roulette.py`. Layout: u32 width 128, u32 height 576 (little endian), then RGBA rows, alpha 255; 24 labels of 128x24 stacked, first the 12 Japanese, then the 12 English, in ROM order.
   ROM (file offset = address - 0x08000000): pointers at 0x90ad4 (u32: Japanese, English) to GBA LZ77 data (type 0x10) of 0x4800 bytes = 12 x 0x600. A label is 16x3 tiles, 8x8, 4 bits per pixel, low nibble = left pixel. Palettes: 48 u16 at 0x90adc (3 x 16, BGR555; channel = c*255//31). Palette of label i = (u16 at 0x90cbc + 2*i) >> 12.
   Pass: SHA-256 of the file from `analysis/gba/ccr.gba` is `32dd527d8040804fa0cd1a976c681b83abedde009b715c494bb00f08a0de337a` (294,920 bytes). A ROM that does not fit (pointer outside, wrong type or size) writes no file, adds a note to `entry`, and setup goes on; a stale file is removed.
   Do not touch `game/`: the five GBA events and the Roulette Graphics option are being ported there by Opus.
2. Web build, SE per mode, GBA rules: done (recomp.md, rules_events.md).
3. Vibration leftover: the variable gating `FUN_0003b8f0` (iOS `RO_PuzzleRocketExec`).
4. Low: drawn fps dip at frames 4600-5000.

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
- Flyhost keys are libretro names: `A` = DC B, `B` = DC A (the recomp `play.py` keys are DC names). Flycast has no VMU prompt, so it needs one confirm fewer. Recomp: press START by frame 730, or the attract demo starts and adds its sounds.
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
