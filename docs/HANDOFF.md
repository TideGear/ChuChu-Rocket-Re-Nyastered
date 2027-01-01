# Handoff — Project Status · 2026-12-31

Keep under 6,000 characters. Read this, then [content_report.md](content_report.md), [next_steps.md](next_steps.md), [full_audit.md](full_audit.md) and [goal.md](goal.md).

## Visual comparison and input

- Gallery: `private/screens/index.html`, 396 sheets (1,662 frames) + 25 wide (140). Every port screen viewed; ledger `inspection.json` holds exactly the 1,734 real screens; audits clean. `frames/` also holds unused files of an older numbering.
- After a visible change: `py -3.12 tools/screen_gallery.py capture "Name"` (or `--refresh` for all, 6 min), `py -3.12 local/content/diff.py` (lists changed frames in `now.json`), `local/content/sheet.py pad 0 out.png`, view, `local/content/led.py local/content/now.json pad` (also `dc`, `phone`), then `build`, `audit`, `wide build`, `wide audit`.
- Puzzle editor disk error is port-only. Physical stylus untested.

## Current state

**Everything is committed and pushed. Content checklist complete.** `py -3.12 tools/content_audit.py --check` exits 0 with **0 open rows** across all 14,007 items (`port 8,347, fixed 508, unused 401, replaced 4,749, declined 2`). Report: [content_report.md](content_report.md).

| List | Rows | Judged |
|---|---|---|
| GBA | 1,625 | all |
| Dreamcast | 1,818 | all |
| iPad | 2,592 | all |
| iPhone | 5,159 | all |
| Android | 2,813 | all |

## Next session

1. **Nothing left to do by itself.** v2027.1.1 is on the Fire HD (same code as the checked trial v2026.12.31.9): Back in both editors, Costumes without the Character Edit number. Character Edit stays locked in the mobile looks until the tutorial is done (tested on PC; the owner's tutorial is done).
2. After layout changes run `tools/tap_audit.py pad` and `phone` (5 min together): it taps buttons where they are drawn.
3. v2027.1.1 is published (owner approved). Every later release needs a new yes. Version suffixes stop at `.9` a day (`android/app/build.gradle`); create the GitHub release before CI uploads, and attach the Windows ZIP by hand (`tools/package-release.ps1`). A push to main cancels a running build: push first, or put `[skip ci]` in a docs commit.
4. Android's file picker ignores `input tap`: scroll its list, then Tab and Enter. Only with the owner's OK.

- Done 12-31: Create a Stage, Character Edit and file lists use the disc's own pictures (owner approved, before/after in `private/disc_editors/`). Tablet playthrough fine (4P, Team, Challenge, Puzzle, Help, Options, online). **The owner's saves are back on the tablet**, and played on since; newest backup `local/tablet_saves_20261231/before_v9`.
- **Screen lists cross-checked**: all GBA callbacks, 23 Dreamcast modes and 46 iOS classes are compared or explained. States inside a screen can still be missing. Not dispatched: GBA 0801b694 (completion loop).
- **Audit finish line**: reached; fix reports only ([layout_review.md](layout_review.md)).
- **Open**: PC top row (376) against Flycast, live multiplayer, device GPU.
- New labels only from original assets and fonts (owner). "Stage Edit" is on Mode Select.
- Do not edit headers while Ninja compiles: one test binary came out inconsistent.

Verified 12-31 (Back and the lock): `bash local/content/full.sh`, 1.5 to 3.5 min, all pass (`42/42`, `17` setup tests, `ccr-server`, `input_regression_test rc 0`).

**Release & devices:** latest release v2027.1.1.
- Fire HD (`GN434J0233240L5B`): `v2027.1.1`.
- Phone (`R5CY11KZTPH`, `SM_S938U`): fresh-installed `v2026.12.28.3` (`202612283`, needs setup or pack).
- **Publishing needs owner approval.** Headless only. No new art without approval.

**Standing facts**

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
- Test: `<py> tools/run_tests.py --assets local/cache/assets`; full: `bash local/content/full.sh` (one at a time)
- Recomp: `<py> tools/recomp/translate.py`; `<py> tools/recomp/rcbackend.py build`
- Flycast: `build/game/flyhost.exe <abs-dll> local/dcsys <save> "local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue" <frames> <prefix> [shots] [keys]`
