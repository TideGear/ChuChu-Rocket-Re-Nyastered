# Handoff — Project Status · 2026-12-22

Keep under 6,000 characters. Start with docs/goal.md, docs/audit.md A–F, docs/combine.md §6. See docs/recomp.md for addresses and docs/verification.md for test scope.

## Current state

All active `/goal` tiers (from `6985998`) are complete and passing **33/33** tests (`tools/run_tests.py --assets local/cache/assets`). Leave `.vscode/`, `local-empty-structure-before-junction/`, and `nul` alone.

Dreamcast uses static recompilation of `1ST_READ.BIN` since Dec 9. The former Puzzle reimplementation checklist (19/59) is frozen and cannot measure overall progress.

- **Dreamcast Network Lobby (`38e9c3a`)**: `DcNetLobbyMode` (`DC_NET_LOBBY` -> `DC_NET_BATTLE_MATCH`) uses `dc_editor_files` `netbackgray` background + 9-slice window frame + `dc_bios_ansi` + `dc_cursors`, explicitly labelled `NETWORK BATTLE [PORT UI]`, with two-peer `UdpSocket` + `Lockstep` handshake verified in `input_regression_test` and `local/night24/dc_net_lobby/lobby.bmp`.
- **Android APK & iOS WebAssembly PWA (`21e0a6d`)**: `game/CMakeLists.txt` adds `if(ANDROID)` `SHARED` `main` target (`libmain.so`); `android/` provides Gradle + `CcrActivity` (`arm64-v8a`, `minSdk 24`, `targetSdk 34`, `INTERNET`/`VIBRATE`, external files dir); `game/web/shell.html` and `sw.js` polished for iOS Safari Home Screen PWA; `.github/workflows/build.yml` adds `android-apk` and `web-pwa` jobs.
- **Live Flycast VMU Acceptance (`6531fbb`)**: Port-exported `port_CCRE01.VMS` (`vms::writeEditFile`, `"PORT TEST 01"`) injected as `CHU_CHU__E01` + `PuzzleP.VMS` as `CHU_CHU__D01` into `vmu_save_A1.bin` (`local/night24/vmu_roundtrip/`); loaded in Flycast Puzzle Edit Load (`p2_02400.bmp`), played & launched (`play_02900.bmp`), and opened in Puzzle Stage Select `Original` (`dl2_02060.bmp`).
- **Dreamcast Music Lifecycle (`66b94b9`)**: Traced `FUN_8c012350`, `FUN_8c012560` (tracks 11, 16, 17, 18 one-shot `puVar1[2]=0`; others `0xf` repeat), `FUN_8c012394`/`241e`/`2460`/`247c`/`24f0` in `1ST_READ.BIN.c`; regression-tested in `input_regression_test`.
- **Dreamcast Visual & Mobile Polish (`9623b4d` + `f435648`)**: Title flying rocket age-352 (`fc2_01437.bmp`, full MAE `0.9555`, `0.000073 px` vertex match) and launch ages `90/90` full-frame `<= 3` accepted as GPU/PowerVR sampling; `DC_DEMO`, Team Battle 2D result overlay, and Japanese Android phone Puzzle/Challenge captures reconciled in `docs/audit.md`; user-approved `docs/combine.md` §6 decisions recorded (keep per-Look, C++ port for mixed rule sets, clean-room, modem/CHD deferred).
- **RecompLauncher Release Check (2026-12-22)**: Unpacked `tools/package-release.ps1` zip (`ccr.exe`, `recomplauncher.json`, `README.md`, `tools/`, `licenses/`) to `local/night24/release_check/`, ran `--prepare` on USA Dreamcast CUE (`exit 0`, `manifest.json` ok, `Puzzle, Battle, Stage Challenge`), and verified headless `--launcher` Title capture (`local/night24/release_check/title.bmp`).
- **External / hardware / user-gated only**: physical controller/Jump Pack hardware, on-device Android arm64, native macOS/Linux desktop, `emcc`/WASM browser, GameFAQs HTTP 403, deferred Dreamcast modem/online (modes 9, 10, 16) and CHD v5, license choice (`v2026.12.22` published).

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `ninja -C build/game-zig ccr input_regression_test challenge_controller_test playthrough_test`
- Test: `<py> tools/run_tests.py --assets local/cache/assets`
- Recomp: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build`
- Flycast: `build/game/flyhost.exe <abs-dll> local/dcsys <save> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`
