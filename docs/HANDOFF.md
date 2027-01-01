# Handoff — Project Status · 2026-12-31

Keep under 6,000 characters. Read this, then [content_report.md](content_report.md), [next_steps.md](next_steps.md), [full_audit.md](full_audit.md) and [goal.md](goal.md).

## Visual comparison and input

- Base and 72 wide frames are inspected at native size (`private/screens/inspection.html`).

- Partial `private/screens/index.html`, 396 sheets + 25 wide. 63 one-sided classified. ROM traces in inventory.html. Audit both. [PC and mobile plan](layout_review.md). Rebuild via `py -3.12 tools/screen_gallery.py capture --refresh` then `wide capture --refresh build` and `build`. Refs in tools/screen_references.json.
- Puzzle editor disk error is port-only. Open: physical cable and live service.
- Physical stylus untested.

## Current state

**Content checklist complete. Visual coverage remains open.** `py -3.12 tools/content_audit.py --check` exits 0 with **0 open rows** across all 14,007 items (`port 8,347, fixed 508, unused 401, replaced 4,749, declined 2`). Report: [content_report.md](content_report.md).

| List | Rows | Judged |
|---|---|---|
| GBA | 1,625 | all |
| Dreamcast | 1,818 | all |
| iPad | 2,592 | all |
| iPhone | 5,159 | all |
| Android | 2,813 | all |

## Next session

- **First: finish the gallery** after `0d031cb` (Create a Stage, Character Edit and file lists with the disc's pictures; owner has the before/after shots). Run `capture --refresh`, `build`, view every frame whose hash differs from `private/screens/inspection.json` (list: `local/content/changed_new.json`; sheets: `py -3.12 local/content/sheet.py dc 0 out.png`), update those hashes, then `audit` and `wide build audit`.
- **Then**: new trial APK (`gh workflow run build.yml --ref main -f version=...`), install on the Fire HD. v2026.12.31.5 there can crash on exit (fixed). Art version 27 asks for setup again.
- **Owner's tablet saves are NOT restored.** After the playthrough (Battle, Team, Challenge, a puzzle, Help, Options; only with the game in front) stop the app and copy `progress.bin`, `settings.ini`, `online.txt`, `controls.ini` from `local/tablet_saves_20261231/before_v5` to `/sdcard/CCRR/assets/`.
- **Then**: delete own temp files in `local/content` and `/data/local/tmp/walk.mp4`; release only if the owner says so.
- **Screen lists cross-checked**: all GBA callbacks, 23 Dreamcast modes and 46 iOS classes are compared or explained. States inside a screen can still be missing. Not dispatched: GBA 0801b694 (completion loop).
- **Audit finish line**: after the steps above, fix reports only. Tablet against PC online is done (online.md). Details: [layout_review.md](layout_review.md).
- **Open**: PC top row (376) against Flycast, live multiplayer, device GPU.
- New labels only from original assets and fonts (owner). "Stage Edit" is on Mode Select.
- Do not edit headers while Ninja compiles: one test binary came out inconsistent.

Verified 12-31 (`0d031cb`): `bash local/content/full.sh`, 1.5 to 3.5 min, all pass (`42/42`, `17` setup tests, `ccr-server`, `input_regression_test rc 0`).

**Release & devices:** v2026.12.24 published. Trial `v2026.12.28.3` (`dc6d0c4`, Actions `52403338272`) passed all 5 jobs (`android-apk`, `web-pwa`, `linux-x64`, `macos-arm64`, `macos-x64`).
- Fire HD (`GN434J0233240L5B`): updated in place to `v2026.12.28.3` (`202612283`, saves/pack kept).
- Phone (`R5CY11KZTPH`, `SM_S938U`): fresh-installed `v2026.12.28.3` (`202612283`, needs setup or pack).
- **Publishing needs owner approval.** Headless only. No new art without approval.

**Standing facts**

- Recheck Fire HD install status and `c96555f` on the next import (`next_steps.md`).
- Owner clarification (2026-12-27): GBA ROM adds content to Dreamcast or Mobile installs; standalone GBA play is outside scope.
- Leave `.vscode/`, `local-empty-structure-before-junction/`, `nul` and `tools/oracle/cov.pkl` alone; `git add` named paths only. Commits by TideGear, no AI attribution.
- Owner does all Android file pickers. Ask before removing originals/packs from the tablet's Download folder. Never delete saves.
- Dreamcast behaviour comes from static recompilation of `1ST_READ.BIN` (`recomp.md`); mobile from decompiled code and `tools/oracle/ios_screens.py`.
- **CI**: release tags build macOS arm64 on Apple Silicon; other runs cross-compile on Intel. Android release tags sign with `ANDROID_KEYSTORE_BASE64` / `ANDROID_KEYSTORE_PASSWORD` (rehearse with `gh workflow run build.yml -f version=vYYYY.M.D.N`). Debug APK id: `com.renyastered.ccr.debug`.
- **GPU 3D path**: `game/app/gl_raster.hpp` draws `ModelPack` triangles with GL (on by default on Android, `setprop debug.ccr.raster 0` disables; `CCR_GPU_RASTER=1` elsewhere). Call `flushBatch` before any SDL draw inside a batch. Frame times: `CCR_PERF=1` or `debug.ccr.perf 1`.
- **Battle randomness**: one stream seeded from the clock (fixed for headless runs and explicit seeds). Original stage `?` draw is untraced.
- **Online play**: rollback 2–4p (`game/core/net_*.hpp`, `game/app/online.hpp`, `net_pages.hpp`, `dc_net_mode.hpp`, `mobile_net_mode.hpp`, `online_text.hpp`, `game/server`, `docs/hosting.md`). Headless: `CCR_ONLINE`, `CCR_NET_PAGE`, `CCR_NET_NOTICE`.
- **Only with hardware or owner**: real controllers and Jump Pack, macOS/Linux desktops, web build in a browser, modem play, CHD v5, licence choice.
- `local/` holds originals/extracted files/scripts (not in repo).

## Commands (`<py>` = `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe`)

- Build: `local/tools/windows/ninja-1.12.1/ninja.exe -C build/game-zig ccr input_regression_test challenge_controller_test playthrough_test`
- Test: `<py> tools/run_tests.py --assets local/cache/assets`; full: `bash local/content/fullcheck.sh` (one at a time)
- Recomp: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build`
- Flycast: `build/game/flyhost.exe <abs-dll> local/dcsys <save> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`
