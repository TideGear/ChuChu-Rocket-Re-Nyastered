# Handoff — Version differences · 2026-12-19

Keep under 6,000 characters. Start with docs/goal.md, docs/audit.md A–F, docs/combine.md §6 and local/next_goal.txt. See docs/recomp.md for addresses and docs/verification.md for test scope.

## Stopping point

Resumed from a926ca7. Populated preview tested 33/33. Leave the user's DeepAI Prompt Repeater, .vscode/, local-empty-structure-before-junction/ and nul alone.

Dreamcast uses static recompilation of 1ST_READ.BIN since Dec 9. The former Puzzle reimplementation checklist (19/59) is frozen and cannot measure overall progress. Recomp sound reached Dec 17. The C ARM7/AICA path matches the Python bus CSV and WAV. Music lifecycle and remaining per-mode checks still belong to the audit.

- 7e928b2 and ba7bfef export and render Japanese phone text. Challenge A1–E1 and End inspected. See local/phone_ja_trace.txt. The label has a deliberate space before the stage ID to avoid overlap.
- 62c6299 aligns phone Puzzle and Challenge boards and aiming. tools/oracle/android_phone_field.py checked 108 centres using GOT vaddr 0x69498. Full-frame comparison remains open.
- 41057f8 resets replay history. Independent 4P and Team runs passed 26/26 each plus 336 boundary queries. Same gameplay across those fixtures is expected. Preserve local/rank_hook.py seed 2024 and no unconditional arrows.
- d81a753 verifies mid-text Y preserves 12|3 and X produces 1|3. See local/night19/midtext and seq1–3 for keyboard and Save sounds. Successful Save row moves queue cue 0 twice. Check Load/Delete separately.
- badac5d moves only the file legend. Save trace local/night19/legend frames 421–428 and 471–478 matches 0x8c0304f8 and 0x8c22f084. Position halves the remaining distance between 140 and 26, then snaps within one unit.

## Resume here

1. Populated preview implemented. See local/night19/pop2 and docs/recomp.md for exact inputs. E01 from vmu_save_A1.bin blocks 196,195,194 loads directly as port/puzzle_edit/CCRE01.VMS. Check cat pose and comment byte 0x60 with refreshed assets (local cache v21 expects v22). Load/Delete cues verified in two1 and two2. Next GBA Options. Haiku completed local/night19/edit_inventory.tsv.
2. `tools/oracle/gba_options_check.py` covers menu writes, 62 audio requests, languages, synthetic character headers and Records reset, Battle and Puzzle placement requests. Port `control_method` (`pro`, `rotate`, `dpad`) wired and tested in `userdata_test`, `padmap_test`, `input_regression_test` (2026-12-21). Physical input remains separate.
3. Battle Field speed verified (DC 4x, Mobile 2x maximum). GBA extras fixed to 2,500 in ROM order. Refresh old exports with setup. Tutorial gate and mobile rumble (virtual SDL controller) verified in 0acea6a..407895c. Jump Pack auto-stop/duration (`365a358`) verified for level-2 (250 ms, 18724) and level-4 (750 ms, 37448); physical pad output untested. GBA field aligned (2026-12-21): ROM active mean 15.92 vs port 17.2–22.8 on boards 2/5/19/23/11 (`0x08002700` matches `Generator`; remaining spread is LCG vs MT19937). Haiku checked `local/gba_options_draft.patch` (`local/night21/gba_options_inv/summary.txt`: 3/7 hunks apply, 4 drifted).
4. Puzzle Edit `de`/`fr`/`es`/`ja`, cat pose/`0x60` (`1f44b19`), exportVmsPair, Rule Set (`7c5730b`), `padArrowPrompt` (`f3b5ba6`), language inv (`bd1290c`), `MusicPlayback` (`f344d97`), `unlock_all` (`b274ce5`), Challenge variants/End (`124a690`), `GbaCharEditMode` + save/load, DC Team 2D result (`0b61fb2`), Ch24 (`8e47f29`), DC CPU pop-up (`dac3a8e`), `?` preview (`0ec4d7d`), Costumes (`e6571ae`), phone (`3950bf1`), DLC skins (`availableDlcSkins`), `BASICS`, HUD pad hints (`5961e96`), split panes, netplay/WASM (`624773c`), 19 effects rows, `inventory.md` (`fd59b84`), and 128-cue SFX sweep (`corr 1.0`) done (2026-12-21). Open: hw pad, SH-4 battle.

## Working rules

- Codex owns analysis, code and verification. Haiku handles prescribed batches only in private scratch folders. Check local/haiku_done.txt and actual output files because bridge replies can lag.
- Read original code first, record addresses and inspect images. Change failed probes and revisit after about 30 minutes. Only external dependencies count as blocked. No Flycast code reuse without a license decision. No publishing or tagging.
- Headless only, dummy audio, private CCR_TEST_SAVE_DIR and CCR_SHOT. Never run ccr concurrently with tests or use --prepare on real data. Keep dumps, assets and generated files out of Git.
- Flyhost A/B/X/Y correspond to DC B/A/Y/X. Recomp play.py uses DC names. Flycast skips the VMU prompt. Compare rumble and AICA within one run.
- Build with ninja -C build/game-zig ccr input_regression_test challenge_controller_test playthrough_test. Run <py> tools/run_tests.py --assets local/cache/assets before each commit. Commit one change at a time as TideGear with matching docs, then push.

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build` (and `gpu`); fuzz `<py> tools/recomp/diff_fuzz.py --cases 3`.
- Run: `<py> tools/recomp/play.py --frames N --press KEY@f1-f2,... [--sfx] [--wav f] [--shot f]`. Shots: `<py> tools/recomp/shots.py <frames> <dir> --at f1,f2 --press ...` (L/R triggers). Env: `RC_VMU`, `RC_BIOS`, `RC_MAPLE_LOG=1`, `RC_NO_PACK`, `RC_SFX_WAV`, `RC_SFX_BUS`, `RC_SFX_PY=1` (Python arm and voices; C is the default), `RC_AICA_LOG=1`.
- Flycast: `build/game/flyhost.exe <core> local/dcsys <save dir> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`; keys `;`-separated, libretro B = DC A. `START@1350-1360;START@1510-1520` = Mode Select. Sound/pack core `local/handoff-check/flycast-reference/flycast_libretro.dll`; `FLYHOST_WAV`, `FLYCAST_AICA_BUS_TRACE`, `FLYHOST_VARS=reicast_device_port1_slot2=Purupuru`.
- Disasm: `<py> tools/shdis.py <addr>`; GBA `py -3 tools/gba_dis.py <start> <end>`.
