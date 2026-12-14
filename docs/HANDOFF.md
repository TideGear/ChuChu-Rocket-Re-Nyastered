# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep under 6,000 characters (`wc -m`).** Evidence: `docs/recomp.md` (one dated line per result), `docs/audit.md`, `docs/combine.md` section 6, `docs/roadmap.md`.

## State (2026-12-14)

- Not ours, leave alone: untracked `.vscode/`, `nul`, the DeepAI Prompt Repeater process.
- Recomp plays headless: all main screens (recomp.md).
- Sound: CD music matches Flycast. Effects run the original ARM7 driver in C (`rc_arm7.c`, `rc_aica.c`, `rc_aica_pcm.c`; default), bus CSV and WAV byte-identical to the Python reference (`RC_SFX_PY=1`). 136-600 fps headless with `--sfx`.
- fps (quiet): menus 250-490 nodraw; 4P battle 1,300-1,500 nodraw.
- Jump Pack: level = payload byte 1 high nibble (`FUN_8c10f6e6`); level 2 unmatched in Flycast (partial).
- Corrections (2026-12-14 review): step 2's DOWN script lacked `A@1600-1604` (VMU select), so Mode Select was never active; step 4's NO is wrong (Emscripten fibers fit `rc_coro.c`); the mobile decompile is in `analysis/decomp/android_arm/` and `ios_*`.

## Next, in order (per step: recomp.md line, commit, push)

1. **Jump Pack host rumble**: the level comes from the original code (event table in recomp.md 2026-12-14). Add SDL rumble in `rc_gpu.c`/`play.py` (`--window` only): strength = level*65535/7 (Flycast level 4 = 37448 verified), duration from the payload; test the mapping headless from `rc_vib_get`. No more Flycast runs for level 2.
2. **SE per mode vs Flycast**: Mode Select via HANDOFF Menus (`A@1600-1604` included), shot to confirm, then DOWN 40 frames apart, shot per step. Compare key-on sets (bus trace vs `RC_SFX_BUS`, as Dec 9) for Puzzle, Stage Challenge, Team Battle, Puzzle Edit, Options SE test; list each mode's SE calls from the decompile in audit.md.
3. **Web coroutines**: add an `__EMSCRIPTEN__` backend to `rc_coro.c` with `emscripten_fiber_init`/`emscripten_fiber_swap` (needs `-sASYNCIFY`); link with `local/tools/emsdk` (D: paths, emsdk Python); record size, speed. JSPI only if Asyncify fails.
4. **Mobile vibration in the port**: Android `Core::vibrate` sites and `java_vibrate(300)` in `analysis/decomp/android_arm/libccrjni.so.c` (audit.md line 251), iOS in `analysis/decomp/ios_*`. Port the 4 events, the option row (capable devices only) and SDL rumble; port tests.
5. **GBA roulette (combine.md 6)**: find the menu route to battle in the GBA decompile (`analysis/decomp`, `analysis/gba`) before scripting `gba_oracle.py` (`py -3` has unicorn), then force each index.
6. Open, low priority: drawn fps dip at frames 4600-5000 (46-58 fps, match start).

Done 2026-12-14: drawn fps (battle 140-150, menus 490-1,117), Maple ports 2-4 (`RC_PADS=1`).

**No loops:** never repeat an attempt that already failed with the same inputs; a step that fails twice the same way is recorded blocked and you go to the next step. Shot after each menu step; put the key list in the finding line.

## Rules

- Read the decompile before any capture; record addresses. No guessed constants.
- Translator/runtime claims are checked against `sh4.py` or Flycast frames, never the port.
- Generated C, binaries, RAM dumps, Flycast output stay in `local/`. Never commit BIOS, disc, manual or game files.
- Headless only: never `--window`, never open audio or a visible window unless the user asks.
- Commit as TideGear, no AI attribution (check `git log -1 --format=%an`). goal.md under 9,000 chars; never raise a cap.
- Long runs: run in background, redirect to a file under `local/`, use `python -u`; stop what you start.

## Pitfalls

- Flycast core loads only from PowerShell with an absolute path (`(Resolve-Path ...).Path`).
- In heredocs, `\n` inside Python/C strings breaks: use `chr(10)` or write the file with the Write tool.
- Flyhost keys are libretro names: `A` = DC B, `B` = DC A (the recomp `play.py` keys are DC names).
- Puzzle Edit dialogs swallow presses: wait for the dialog; use L from File to reach Mice.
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
- Port: `ninja -C build/game-zig ccr input_regression_test`; `<py> tools/run_tests.py --assets local/cache/assets` before a port commit.
- Disasm: `<py> tools/shdis.py <addr>`; ARM driver `<py> tools/recomp/armd.py local/recomp/drv_image.bin <start> <end>`.
