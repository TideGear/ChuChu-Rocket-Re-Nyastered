# Handoff — Version differences · 2026-12-21

Keep under 6,000 characters. Start with docs/goal.md, docs/audit.md A–F, docs/combine.md §6 and local/next_goal.txt. See docs/recomp.md for addresses and docs/verification.md for test scope.

## Stopping point

Completed Tiers 1–4 from commit `33e94ec` and verified 33/33 tests. Leave the user's DeepAI Prompt Repeater, `.vscode/`, `local-empty-structure-before-junction/`, and `nul` alone.

Dreamcast uses static recompilation of `1ST_READ.BIN` since Dec 9. The former Puzzle reimplementation checklist (19/59) is frozen and cannot measure overall progress.

- **Tier 1 (In-game rendering & netplay)**: `vms::decodeSkinTextureRgba` + `App::ensureDlcSkinTextures` render `Cartoony.VMS` / `DEChar.VMS` / `UFOCow.VMS` 32x32 ARGB4444 textures in-game (`07a90ce`, `local/night23/dlc_render/cartoony.bmp`); `App::ensureGbaCharTexture` renders `gba_char_slot0.bin` (`GBA_CUSTOM`) 4-direction 16x16 sprites on gameplay mice (`d634f1d`, `local/night23/gba_char_render/custom.bmp`); `BattleSetupMode` Host/Join UDP lockstep lobby + `BattleMode::netActive` `Lockstep` verified end-to-end (`5d3298a`).
- **Tier 2 (Simulation & audio parity)**: Challenge 24 seed 3000 `clock++` frozen on `m1 || m2` (`3d40a36`: 0-diff vs `challenge_probe.py` through `f5500`: `f4850 w8=8`, `f4860 phase 4`, `f5070 phase 5`); `dc_se_verify.py` 128/128 cues pass both waveform (`corr 1.0`, `max_abs_error 0`) and dispatch (`equal: true`, matching `key_on`/`key_off`, `4cbc3d2`); SH-4 whole-battle 4P parity verified (`dc_battle_probe` `DC_BATTLE_CPU=0,0,0` matches 464/464 Flycast frames `0x0002b0f5 -> 0xdcc0a294`, `a5ad1cc`).
- **Tier 3 (UI & split-screen)**: `ChallengeSelectMode` 24-clear End capsule + pink slash clear marks verified vs Flycast (`local/night23/dc_ui_caps/chal24__01990.bmp`); `DcBattleSetupMode` Stage Select cursor + `playSfx(0)`, `BattleMode::splitScreen` independent left/right pane input (`5565ffe`); `DcOptionsMode` `de`/`ja`, `DcHelpMode` `de`, `DC_DEMO`, Japanese phone Puzzle/Challenge, and Mobile Costumes captured & inspected (`local/night23/`).
- **External / hardware / user-gated only**: physical controller/Jump Pack hardware, on-device Android arm64, native macOS/Linux desktop, `emcc`/WASM browser, `combine.md` §6 `User's pick`, GameFAQs HTTP 403, deferred Dreamcast modem/CHD v5, release publishing/licensing.

## Working rules

- Codex owns analysis, code and verification. Haiku handles prescribed batches only in private scratch folders. Check `local/haiku_done.txt` and actual output files because bridge replies can lag.
- Read original code first, record addresses and inspect images. Only external dependencies count as blocked. No Flycast code reuse without a license decision. No publishing or tagging.
- Headless only (`CCR_SHOT`, `CCR_TEST_SAVE_DIR`). Never run `ccr --prepare` on real data. Keep dumps, assets and generated files out of Git.
- Build with `ninja -C build/game-zig ccr input_regression_test challenge_controller_test playthrough_test`. Run `<py> tools/run_tests.py --assets local/cache/assets` before each commit. Commit one change at a time as `TideGear` without AI attribution, then push.

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build` (and `gpu`); fuzz `<py> tools/recomp/diff_fuzz.py --cases 3`.
- Run: `<py> tools/recomp/play.py --frames N --press KEY@f1-f2,... [--sfx] [--wav f] [--shot f]`. Shots: `<py> tools/recomp/shots.py <frames> <dir> --at f1,f2 --press ...`.
- Flycast: `build/game/flyhost.exe <core> local/dcsys <save dir> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`.
- Disasm: `<py> tools/shdis.py <addr>`; GBA `py -3 tools/gba_dis.py <start> <end>`.
