# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep under 6,000 characters (`wc -m`).** Evidence: `docs/recomp.md` (one dated line per result), `docs/audit.md`, `docs/combine.md` section 6, `docs/roadmap.md`.

## State (2026-12-14)

- Untracked `.vscode/` and `nul` are not ours: leave them. A `python.exe` running `DeepAI Prompt Repeater` is not ours either.
- Recomp plays headless: all main screens (recomp.md).
- Sound: CD music matches Flycast. Effects run the original ARM7 driver in C (`rc_arm7.c`, `rc_aica.c`, `rc_aica_pcm.c`; default), bus CSV and WAV byte-identical to the Python reference (`RC_SFX_PY=1`). 136-600 fps headless with `--sfx`.
- fps (Dec 12, quiet): menus 250-490 nodraw; 4P battle 1,300-1,500 nodraw, 143 drawn.
- Jump Pack (step 1, partial): level = payload byte 1 high nibble (`FUN_8c10f6e6`, `FUN_8c141d0c`); recomp level 2 at frame 5417, Flycast only level 4.
- Steps 1-5 settled (recomp.md 2026-12-14). Step 6 partly blocked (Next 6).
- Mode Select DOWN does not move the recomp cursor (step 2, negative).

## Next, in order (one finding line in recomp.md + commit + push per step)

1. **Jump Pack, event match (partial, 2026-12-14)**: level 2 is set by `f_8c01faba` callers `f_8c0195d4`, `f_8c01bb5a`, `f_8c01c26e`, `f_8c013580` (recomp.md). Still open: name the event that runs at recomp frame 5417 and find a Flycast run with level 2. Flycast gave level 4 only (about 12 runs). Two more Flycast runs, then block with evidence.
2. **SE per mode vs Flycast (negative 2026-12-14)**: Mode Select DOWN does not move the recomp cursor. Next: find the DOWN input the menu reads (`dreamcast_models.md` line 77 script reached 4P Select Players, not Puzzle), then compare key-on sets (`FLYCAST_AICA_BUS_TRACE` vs `RC_SFX_BUS`) for Puzzle, Stage Challenge, Puzzle Edit, Options SE test. Team Battle is not done.
3. **Drawn fps (pass 2026-12-14)**: menus 490-1,117 drawn; 4P battle 140-150 drawn from frame 6800. Open: the 4600-5000 dip (46-58 fps at match start).
4. **Web (NO 2026-12-14)**: `rc_coro.c` ucontext (getcontext/makecontext/swapcontext) fails at wasm link. Next: a new coroutine design, not a flag.
5. **Maple ports 2-4 (pass 2026-12-14)**: `RC_PADS=1` answers ports B-D; `RC_RAM_DUMP` matches Flycast's records.
6. **combine.md section 6 (blocked 2026-12-14)**: no caller of dispatcher `0x08007840`; scripted presses reached PC `0x8025c79` but no battle (recomp.md, 2 sessions). Next: find the GBA menu route to battle in the ROM code, then read the record base. Mobile vibration: Android/iOS decompile paths not found.

**No loops:** never repeat an attempt that already failed with the same inputs; a step that fails twice the same way is recorded blocked and you go to the next step. Flycast: shot after each menu step before a long run; put the key list in the finding line.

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
