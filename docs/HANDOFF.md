# Handoff — Dreamcast recomp (milestone "Recomp sound")

**Keep under 6,000 characters (`wc -m`).** State, next steps, rules, blocked, backlog, commands. Evidence: `docs/recomp.md` (one dated line per result), `docs/audit.md`, `docs/combine.md` section 6, `docs/roadmap.md`.

## State (2026-12-12, latest)

- Pushed: `main` = `origin/main` after the step 2a commit. Untracked `.vscode/` and `nul` are not ours: leave them.
- Step 4 fps fixed (recomp.md). Recomp plays headless: title, VMU, Mode Select, 4P/Team Battle, Challenge, Puzzle, Puzzle Edit, Options, Help, Network, Homepage.
- Music (CD audio, `sound.py`) matches Flycast. Effects: the original ARM7 driver runs in Python (`tools/arm7_interp.py`, `tools/recomp/arm7_aica.py`, `aica_voices.py` over `tools/aica_pcm.py`); title cue key-ons equal Flycast's, all 24 battle key-on settings appear. ARM7 core in C (`rc_arm7.c`, step 2a) matches the Python on 3,400 seeds; not called yet. About 3 fps, so `--window` has no real-time effects.
- Jump Pack: `rc_hw.c` answers as a pack in socket 2 and logs commands (`rc_vib_count`, `rc_vib_get` = frame, cmd, word0, word1). Options sends cmd 14 `00010000 00000010`; the writer is `FUN_8c141d0c` (slot 0xe, via `FUN_8c142c38`, `1ST_READ.BIN.c` 166717), not yet checked against Flycast. 4P battle `00142011`/`00144011` not reproduced (byte 2 0x20/0x40 = 18724/37448, unverified). No host rumble yet. Dec 12 (2nd session): recomp level-2 `00142011` at 5417 is deterministic, Flycast with the same keys does not reproduce it (recomp.md).

## Next, in order (one finding line in recomp.md + commit + push per step)

1. **Jump Pack (Dec 12: writer found, see recomp.md).** Dec 12: Flycast levels 37448 and 18724 match the recomp level formula; recomp sent `00144011` (37448) at 7616; recomp level-2 `00142011` reproduces at 5417 with the 4P battle keys, but Flycast with the same keys does not (blocked, recomp.md). Next: find a Flycast input path that logs level 2, or record it as not reproducible; then replay in `play.py`. SDL rumble in `play.py` only with `--window`.
2. **ARM7 + AICA voices in C (2a done Dec 12: `rc_arm7.c`, recomp.md).** 2b: AicaArm glue from `arm7_aica.py` (FIQ banking of r8-r12; keep the bank table save/restore around driver init at `ram[0x14000:0x14300]`). 2c: `aica_voices.py` over `tools/aica_pcm.py`. Pass: `RC_SFX_BUS` output identical to the Python path on the same run, then WAV
3. **Help, Network, Homepage**: done Dec 11 (findings in recomp.md).
4. **fps per mode (done Dec 12).** `RC_AICA_LOG` getenv per MMIO access (`rc_hw.c` `ensure_mem`) fixed. Battle (4P script, recomp.md) 1,300–1,500 fps nodraw, 143 fps drawn; menus 250–490 fps. Drawn path not CLEAN-sampled.
5. Controllers 2-4 in the Maple model (only port A answers; manual: up to 4).
6. Then `docs/combine.md` section 6 checks (start with `gba_oracle.py`) and mobile vibration (audit.md claims table).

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
- Puzzle Edit dialogs swallow presses: wait for the dialog; use L from File to reach Mice.
- Flycast rumble/AICA frames vary between runs even with `FLYHOST_SYNC=1`; compare within one run.

## Frozen / blocked / backlog

- Puzzle checklist loop frozen (19/59): only playability blockers.
- Blocked on the user: license choice before reusing Flycast (GPL-2) code.
- Backlog: Stage Select RNG reseed source; menu mouse picking; mobile Stage Select seam scan; HD Stage Select pixel check; Challenge angle Stage 2 tick 367.

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build` (and `gpu`); fuzz `<py> tools/recomp/diff_fuzz.py --cases 3`.
- Run: `<py> tools/recomp/play.py --frames N --press START@720-730,START@900-910[,...] [--sfx] [--wav f] [--shot f]`. Shots: `<py> tools/recomp/shots.py <frames> <dir> --at f1,f2 --press ...` (L/R triggers). Env: `RC_VMU`, `RC_BIOS`, `RC_MAPLE_LOG=1`, `RC_NO_PACK`, `RC_SFX_WAV`, `RC_SFX_BUS`, `RC_AICA_LOG=1`.
- Menus: Mode Select ready ~1215 (order Help, 4P [cursor], Team, Challenge, Puzzle, Edit, Network, Homepage, Options; DOWN 40 frames apart). 4P with 3 CPUs: START@1300/1450/1600/1750/1900. Edit: 4×DOWN from 1300, START@1500, A@2500+A@2580. Jump Pack On: 7×DOWN, A@1620, A@1800, DOWN@1950, DOWN@1990, RIGHT@2030, B@2120, B@2220.
- Flycast: `build/game/flyhost.exe <core> local/dcsys <save dir> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`; keys `;`-separated, libretro B = DC A. `START@1350-1360;START@1510-1520` = Mode Select. Sound/pack core `local/handoff-check/flycast-reference/flycast_libretro.dll`; `FLYHOST_WAV`, `FLYCAST_AICA_BUS_TRACE`, `FLYHOST_VARS=reicast_device_port1_slot2=Purupuru`.
- Port: `ninja -C build/game-zig ccr input_regression_test` (zig cache in `local/tools/windows`); `<py> tools/run_tests.py --assets local/cache/assets` before a port commit.
- Disasm: `<py> tools/shdis.py <addr>`; ARM driver `<py> tools/recomp/armd.py local/recomp/drv_image.bin <start> <end>`.
