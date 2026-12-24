# Handoff — Project Status · 2026-12-23

Keep under 6,000 characters. Start with docs/goal.md, docs/audit.md A–F, docs/combine.md §6. See docs/recomp.md for addresses and docs/verification.md for test scope.

## Current state

All active `/goal` tiers (from `6985998`) are complete and passing **33/33** tests (`tools/run_tests.py --assets local/cache/assets`). Leave `.vscode/`, `local-empty-structure-before-junction/`, and `nul` alone.

Dreamcast uses static recompilation of `1ST_READ.BIN` since Dec 9. The former Puzzle reimplementation checklist (19/59) is frozen and cannot measure overall progress.

- **Content in both looks (2026-12-23)**: every puzzle set is on both Stage Select screens (Tab, controller X or the button under the board), 2,500 GBA titles included; Puzzle Edit in Mobile, Tutorial and add-on costumes in Dreamcast, Character Edit (`game/app/gba_char_edit_mode.hpp`, from the GBA ROM, 8 files: a mouse and a cat each) in both. Dreamcast art version 23: installs must run setup again for the titles and `mobile_extra.bin`.
- **Phone layout (2026-12-23)**: every Mobile screen, from the iPhone Retina art; setting `mobile_layout` (ui_art.md, last section; gaps in audit.md). Phone (`.debug` app): 60 fps on the screens measured, CPU 0.3-5 ms a frame; the setup offer shows and Not Now works. Open: a setup run through Android's file picker, then the owner's approval of the release notes in `docs/releases/v2026.12.23.1.md`. Installs must run setup again.
- **CI**: only a release tag builds macOS arm64 on GitHub's Apple Silicon machines, which are often unavailable; other runs cross-compile it on Intel.
- **GPU 3D path (2026-12-22)**: `game/app/gl_raster.hpp` draws the `ModelPack` triangles with GL between SDL's own draws; on by default on Android (`setprop debug.ccr.raster 0` turns it off), `CCR_GPU_RASTER=1` elsewhere. The software rasteriser stays the parity reference. Inside a `ModelPack::Batch`, call `flushBatch` before any SDL draw. It also draws into render-target textures (board previews, Mobile roulette drum), prepared at start-up. Frame times: `CCR_PERF=1`, or `setprop debug.ccr.perf 1` and `adb logcat -s SDL/APP`. Phone (SM-S938U): 60 fps in every mode measured, CPU 1-5 ms a frame on average.
- **Android releases**: a `v*` tag builds, signs and attaches the APK (secrets `ANDROID_KEYSTORE_BASE64` / `ANDROID_KEYSTORE_PASSWORD`; the owner keeps the key, never in the repo). Rehearse with `gh workflow run build.yml -f version=vYYYY.M.D`. Debug APKs use id `com.renyastered.ccr.debug`.
- **Battle randomness (2026-12-22)**: matches and rounds continue one stream seeded from the clock (Dreamcast Title `0x8c0264d2`, mobile launch); headless runs and a seed on the command line stay fixed. The original's draw for stage "?" is not traced.
- **Online play (2026-12-23)**: rollback for 2-4 players: `game/core/net_*.hpp` (match, proto, client, server, socket, port mapping), `game/app/online.hpp` (controller), `net_pages.hpp` (what the screens do), `dc_net_mode.hpp` / `mobile_net_mode.hpp` (drawing), `online_text.hpp` (words), `game/server` (`ccr-server`), docs/hosting.md. Headless: `CCR_ONLINE`, `CCR_NET_PAGE`, `CCR_NET_NOTICE`. Dreamcast art version 24.
- **Android APK & iOS WebAssembly PWA (`21e0a6d`)**: `game/CMakeLists.txt` adds `if(ANDROID)` `SHARED` `main` target (`libmain.so`); `android/` provides Gradle + `CcrActivity` (`arm64-v8a`, `minSdk 24`, `targetSdk 34`, data in `/sdcard/CCRR` if allowed (`Storage.java`, `FolderMove.java`)); `game/web/shell.html` and `sw.js` polished for iOS Safari Home Screen PWA; `.github/workflows/build.yml` adds `android-apk` and `web-pwa` jobs.
- **Live Flycast VMU Acceptance (`6531fbb`)**: Port-exported `port_CCRE01.VMS` (`vms::writeEditFile`, `"PORT TEST 01"`) injected as `CHU_CHU__E01` + `PuzzleP.VMS` as `CHU_CHU__D01` into `vmu_save_A1.bin` (`local/night24/vmu_roundtrip/`); loaded in Flycast Puzzle Edit Load (`p2_02400.bmp`), played & launched (`play_02900.bmp`), and opened in Puzzle Stage Select `Original` (`dl2_02060.bmp`).
- **Dreamcast Music Lifecycle (`66b94b9`)**: Traced `FUN_8c012350`, `FUN_8c012560` (tracks 11, 16, 17, 18 one-shot `puVar1[2]=0`; others `0xf` repeat), `FUN_8c012394`/`241e`/`2460`/`247c`/`24f0` in `1ST_READ.BIN.c`; regression-tested in `input_regression_test`.
- **Dreamcast Visual & Mobile Polish (`9623b4d` + `f435648`)**: Title flying rocket age-352 (`fc2_01437.bmp`, full MAE `0.9555`, `0.000073 px` vertex match) and launch ages `90/90` full-frame `<= 3` accepted as GPU/PowerVR sampling; `DC_DEMO`, Team Battle 2D result overlay, and Japanese Android phone Puzzle/Challenge captures reconciled in `docs/audit.md`; user-approved `docs/combine.md` §6 decisions recorded (keep per-Look, C++ port for mixed rule sets, clean-room, modem/CHD deferred).
- **RecompLauncher Release Check (2026-12-22)**: Unpacked `tools/package-release.ps1` zip (`ccr.exe`, `recomplauncher.json`, `README.md`, `tools/`, `licenses/`) to `local/night24/release_check/`, ran `--prepare` on USA Dreamcast CUE (`exit 0`, `manifest.json` ok, `Puzzle, Battle, Stage Challenge`), and verified headless `--launcher` Title capture (`local/night24/release_check/title.bmp`).
- **External / hardware / user-gated only**: physical controller/Jump Pack hardware, native macOS/Linux desktop, `emcc`/WASM browser, GameFAQs HTTP 403, deferred Dreamcast modem/online (modes 9, 10, 16) and CHD v5, license choice (`v2026.12.22` published).

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `ninja -C build/game-zig ccr input_regression_test challenge_controller_test playthrough_test`
- Test: `<py> tools/run_tests.py --assets local/cache/assets`
- Recomp: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build`
- Flycast: `build/game/flyhost.exe <abs-dll> local/dcsys <save> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`
