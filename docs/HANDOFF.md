# Handoff — Project Status · 2026-12-27

Keep under 6,000 characters. Read this, then [next_steps.md](next_steps.md) (what to do next, findings, helpers), [full_audit.md](full_audit.md) (the milestone) and [goal.md](goal.md) (rules).

## Current state

**Milestone: the full content audit, not finished.** Lists of everything in each original: `docs/checklists/content_<version>.tsv`, checked by `py -3.12 tools/content_audit.py --check`.

| List | Rows | Judged |
|---|---|---|
| GBA | 1,625 | all |
| Dreamcast | 1,818 | all |
| iPad | 2,577 | 134 (startup, services, Costumes, Challenge Select, language selection, timer voices) |
| iPhone | 5,129 | none |
| Android | 2,789 | none |

So `--check` fails with 10,361 open rows. `tools/ios_pack_ranges.py` maps the 49 iOS packs. After the lists come the milestone's "Finish" points.

Latest audit work. Mobile timer voices restored in 5d21958. tools/oracle/hd_clock_audio_diff.py checks the local HD timer and sound banks. Check online timing separately. `tools/oracle/ios_text_diff.py local/setup_speed/as2/ret_all` checks the HD text export, four ARM resource tables and language selection. Corrected the extra HD key 843 and the recorder's language IDs and pack boundaries. Live switches, portable restarts and the iPod row substitution checked in tools/oracle/hd_locale_switch_diff.py. Next check the alternate scrolling screens under `-hd-unknown` (next_steps.md). Data checks alone leave text use open.

**Release:** v2026.12.24 (setup version 2) is published. The v2026.12.27 trial at `9e138c2` passed (Actions 52202497932, Android retried after HTTP 503). Setup version 5 requires one rerun. Signed trial installed on Fire HD. **Publishing needs the owner's approval.** See next_steps.md for tablet status and verification.md for setup tests.

**Newest work (2026-12-25/26):** the board seen from the side when a round ends; four-player split screen on one tablet; every phone screen from Android files alone; all iPad texts in Japanese (`App::hdJa`); the iPad's Costumes page (`OptionsMode::drawCells`); menu bars at the iPad's exact size.

**Standing facts**

- Fire HD setup 5, Mobile Battle, roulette and four seats tested. Settings restored. Recheck c96555f on the next import (next_steps.md).

- Owner clarification (2026-12-27). The GBA ROM adds content to Dreamcast or Mobile installations. Standalone GBA play is outside scope.

- Leave `.vscode/`, `local-empty-structure-before-junction/`, `nul` and `tools/oracle/cov.pkl` alone; `git add` named paths only. Commits by TideGear, no AI attribution.
- The owner does all Android file pickers. Ask before removing the originals and packs from the tablet's Download folder. Never delete saves.
- Dreamcast behaviour comes from static recompilation of `1ST_READ.BIN` (recomp.md); mobile behaviour from the decompiled programs and `tools/oracle/ios_screens.py`, which runs whole iPad and iPhone screens.
- **CI**: only a release tag builds macOS arm64 on GitHub's Apple Silicon machines, which are often unavailable; other runs cross-compile it on Intel.
- **GPU 3D path (2026-12-22)**: `game/app/gl_raster.hpp` draws the `ModelPack` triangles with GL between SDL's own draws; on by default on Android (`setprop debug.ccr.raster 0` turns it off), `CCR_GPU_RASTER=1` elsewhere. The software rasteriser stays the parity reference. Inside a `ModelPack::Batch`, call `flushBatch` before any SDL draw. It also draws into render-target textures (board previews, Mobile roulette drum), prepared at start-up. Frame times: `CCR_PERF=1`, or `setprop debug.ccr.perf 1` and `adb logcat -s SDL/APP`. Phone (SM-S938U): 60 fps in every mode measured, CPU 1-5 ms a frame on average.
- **Android releases**: a `v*` tag builds, signs and attaches the APK (secrets `ANDROID_KEYSTORE_BASE64` / `ANDROID_KEYSTORE_PASSWORD`; the owner keeps the key, never in the repo). Rehearse with `gh workflow run build.yml -f version=vYYYY.M.D`. Debug APKs use id `com.renyastered.ccr.debug`.
- **Battle randomness (2026-12-22)**: matches and rounds continue one stream seeded from the clock (Dreamcast Title `0x8c0264d2`, mobile launch); headless runs and a seed on the command line stay fixed. The original's draw for stage "?" is not traced.
- **Online play (2026-12-24)**: rollback for 2-4 players: `game/core/net_*.hpp` (also bans, reports, name filter), `game/app/online.hpp` (controller), `net_pages.hpp` (what the screens do), `dc_net_mode.hpp` / `mobile_net_mode.hpp` (drawing), `online_text.hpp` (words), `game/server` (`ccr-server`), docs/hosting.md. Headless: `CCR_ONLINE`, `CCR_NET_PAGE`, `CCR_NET_NOTICE`.
- **Android APK & iOS WebAssembly PWA (`21e0a6d`)**: `game/CMakeLists.txt` adds `if(ANDROID)` `SHARED` `main` target (`libmain.so`); `android/` provides Gradle + `CcrActivity` (`arm64-v8a`, `minSdk 24`, `targetSdk 34`, data in `/sdcard/CCRR` if allowed (`Storage.java`, `FolderMove.java`)); `game/web/shell.html` and `sw.js` polished for iOS Safari Home Screen PWA; `.github/workflows/build.yml` adds `android-apk` and `web-pwa` jobs.
- **Only with hardware or the owner**: real controllers and Jump Pack, macOS and Linux desktops, the web build in a browser, the original's modem play, CHD v5, the choice of licence.
- `local/` holds the originals, extracted files and helper scripts and is not in the repository: a fresh clone has none of the audit's helpers.

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `ninja -C build/game-zig ccr input_regression_test challenge_controller_test playthrough_test`
- Test: `<py> tools/run_tests.py --assets local/cache/assets`; everything at once: `bash local/content/fullcheck.sh` (one at a time)
- Recomp: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build`
- Flycast: `build/game/flyhost.exe <abs-dll> local/dcsys <save> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`
