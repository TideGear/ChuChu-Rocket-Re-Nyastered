# Next steps (2026-12-28)

For whoever continues. Published release: v2026.12.24; everything after it is on `main`, unpublished. A new release needs the owner's approval.

## Milestone status

1. **Full content audit** ([full_audit.md](full_audit.md), [content_report.md](content_report.md)): **COMPLETE** (2026-12-28). `py -3.12 tools/content_audit.py --check` exits 0 with **14,007 / 14,007** rows closed (`port 8,347, fixed 508, unused 401, replaced 4,749, declined 2`, zero `todo`/`missing`). `fullcheck.sh` passed (`42/42` app tests, `17` setup tests, `ccr-server`, `input_regression_test rc 0`), setup v5 passed (Dreamcast-only, Mobile-only, Full, upgrade with save kept), and `look_leak.py` passed (Mobile `0/21` differ, Dreamcast `22/23` identical plus intentional `Mobile Tutorial` row).
2. **Fire HD tablet**: currently running signed `v2026.12.27` trial (update when owner approves a new APK/release containing `0170d23` Help menu fix and `1a68bef` phone starfield fix).
3. **Faster setup and Device Pack**: done and verified at setup version 5 (no format change needed).

## Owner / hardware follow-ups

- Decide when to publish the next release (and install the updated APK on the Fire HD tablet).
- Real hardware checks: physical controllers, button remapping, Jump Pack and mobile rumble output, multi-touch with people at the tablet, native macOS/Linux desktop runs, WebAssembly PWA in a browser, real-internet online play.
- Owner choices: open-source license before public source distribution, cleaning originals/packs from tablet `Download` folder, and deferred items (original Dreamcast modem play, CHD v5 GD-ROM setup).

## iPad: what is known

HD includes its own `ccrphn` assets. In EAGLView the comparisons at literals 0x8f90 and 0x8f94 recognise iPad1,1 and iPad2,1. An unmatched machine gets -3, below the threshold of 11 for the tablet layout. The resource names at 0x8fe4 and 0x8fe8 are ccrpad and ccrphn. Trace the unmatched case before judging the alternate screen branches. The existing Pad oracle uses device 11 and 885 shared records. The HD phone pack has 564. Text is identical by ordinal across both packs in all six languages, although the records start at 80 and 70 respectively.

Compared with the emulated iPad program, picture by picture: Options, Language, Costumes, Help and Puzzle Select agree. Challenge Select now matches with saved clear marks (verification.md). Its other device branch, cleanup and preview contents still need tracing. The main menu's rows stand closer because it has more of them. Select Players and the battle settings agree except for the header and the board preview, which the port's log does not record. Sounds was compared earlier (`tools/options_diff.py`); its pictures are not in that log either.

- Text row `ccrpad_en/NNNN` is key NNNN + 253. No user in the program: keys 0x158 to 0x15a. 0x157 only with Game Center.
- Unused pictures (records): 306 "Random / None" (id 0x20), 561 floor tiles (0x53), 655 (0x61; its flag is never set). 706 (0x74) has no clear user yet: one loose end in `renderSettingsPane` 0x304c6.
- 809 (0x94) is the canvas the board is written into. 565 and 652 are drawn from the larger retina sheets with the iPad's frame tables (ui_art.md).
- Replaced: 221, 325 and `ccrpad_en` 17 (Game Center, Bluetooth, online icons).
- `renderFourBattleHud`, `renderChallengeHud` and `JudgeWinTeamPriority` have a second branch for non-iPad devices (image 0x68 frames 1 to 4, image 0x6a frames 10 and 11).
- Credits: "$i" pictures occur in no language and the original does not draw them. Nothing to add.
- Replaced by the port's own online play or by the platform: the `game_netfourbattle`, `NetFourBattleGameScreen`, `Comms`, `udpsend`, `delaycheck`, `netgameinfo`, `gamevoice`, `setudancheck` files; `GameCenter*`, `EAGLView`, `CCRAppDelegate`, `ReviewRequest`, `main.m`.

## Closed items (2026-12-28)

- Mobile loading screens (`7ff04a0`), phone Puzzle/Challenge Retina `StarsDraw` (`1a68bef`), add-on costume preview without `dreamcast/` (`App::drawSkinPortrait` / `OptionsMode::drawCells`).
- Captured/tested: mobile-only Title/Player Select/Puzzle (no `dreamcast/`), Japanese online pages on tablet layout (`DC_NET_LOBBY`), last lesson on tablet & Android (tiny bubble tile seam noted as accepted residue), `tools/look_leak.py` (Mobile `0/21` differ, Dreamcast `22/23` identical plus intentional `Mobile Tutorial` row).
- Setup v5 (`tools/extract_all.py`): Dreamcast-only, Mobile-only (fresh `TITLE` boot exit 0), Full (2m10s), and upgrade keeping dummy save SHA-256 all exited 0 with `setup_version.txt == 5`.
- Cleaned stale deleted-probe references in `audio.md`, `audit.md`, and `roadmap.md`, and updated vibration rows in `audit.md`.
- Owner-facing notes (GBA quiet arrow placing/eating, Italian/Japanese wording of port-added rows, English labels kept in Japanese) recorded in [content_report.md](content_report.md).

## Tablet (Fire HD, connected by USB; the owner does all Android pickers)

- 2026-12-27 signed trial at 9e138c2 installed over .5. With owner permission for this test, ADB selected `Download/ChuChuRocket-2026.12.27.ccrpack` via directional keys and Enter. Setup version 5 confirmed. Mobile Battle 59.88 fps, split screen 59.76 fps. Roulette, side view, pause and all four seats checked (verification.md). Look and layout Auto, Unlock All off, settings hashes restored, debug properties cleared, Downloads untouched after import. Backup in local/trial1227/fire-before.

- Old setup: 58 min, phone 10-11 min. PC with the new setup: 2:14 (was 17:53). Busy Dreamcast battle, title and menus: 59.1-60.1 fps; Mobile menu 59.6-60.1.
- Last recorded state (2026-12-25): trial build 2026.12.24.5 and the new pack `Download/ChuChuRocket-new.ccrpack`; `ChuChuRocket.ccrpack` beside it is the old one. New setup, 2026-12-25: 4:40-4:50 from the first log line to Done (conversion 2:37, the rest is the copy to the shared folder), all 17 files used, settings kept (there were no saves), old files deleted by the game within about a minute.
- With no iOS art the Mobile menu refused Options, which also hid Add Game Files. It now opens the Dreamcast Options, or setup itself on Android when there is none (not in build .5; only the Dreamcast Options case is checked, on the PC).
- Updated to signed trial 15047a0 over setup 5. See verification.md for the SurfaceFlinger timing comparison. For remaining missed refreshes, trace buffer submission, latch and presentation together before changing pacing. Recheck the final pack message from c96555f on a future device import. Also check simultaneous multi-touch with people at the tablet. Ask before removing originals or packs from Download.
- `Progress.WEIGHTS` has the tablet's times and the bar now also covers the copy (it stood at 99% for two minutes); not in build .5, checked on the PC only.

## Documents updated (2026-12-28)

Updated `content_report.md`, `verification.md`, `audit.md`, `audio.md`, `roadmap.md`, `rules_events.md`, `presentation_audit.md`, `online.md`, `next_steps.md`, `README.md`, and `HANDOFF.md`. Release notes remain to be written when the owner approves a release.

## Helpers (`local/setup_speed`, not in the repository; run from the repository root with `py -3.12`)

- `cap.sh <name> <dreamcast|mobile> <tick> <WxH> [ENV=..] -- <mode and arguments>`: headless screenshot; `sheet.py <out> <names>`: contact sheet. **Both write to a session scratch folder named at the top of the file: change it first.** Never run `ccr.exe` without `CCR_SHOT`, `CCR_BENCH` or `CCR_HEADLESS`.
- Assets: `as2` (every original), `as_and` (Android and Dreamcast), `local/cache/assets` (tests). `AS=<folder>` selects one.
- Variables: `CCR_LAYOUT=pad|phone`, `CCR_LANG`, `CCR_FORCE_CLEAR_TICK`, `CCR_NO_INTRO=0`, `CCR_LESSON`, `CCR_TUT_STEP`, `CCR_CLICKS="tick:x,y~x2,y2"`, `CCR_CHARACTER_STYLE`, `CCR_ROULETTE_FORCE`, `CCR_SFX_LOG`. Modes: `UNLOCK_0` to `UNLOCK_4` open the unlock screens.
- Original code: `fn.py hd|p|a|dc|g <lines> <name>` (decompiled), `tdis.py hd|p <from> <to>` (iOS assembly), `dcdis.py`, `dcfn.py` (Dreamcast), `blscan.py` (callers in iOS code the decompiler misses), `lit.py`, `hdcov.py` (iPad pictures without a counterpart). Android addresses are the file's plus 0x10000.
- iPad picture id to iPhone / Android id: +11 up to 0x69, +12 below 0x7a, +13 above.
- Build: `build.cmd --target ccr <tests> ccr-server` with `CCR_SKIP_ASSET_REFRESH=1`; tests: `py -3.12 local/perf_continue/partests.py`, then `tools/test_*.py`.
- Trial Android build, nothing published: `gh workflow run build.yml -f version=vYYYY.M.D.N`.

## Helpers (`local/content`, not in the repository)

- `fullcheck.sh`: build, 42 tests, setup tests, input regression, server test. Do not edit sources while it runs, and never run two at once.
- `cap2.sh` (many captures at once, `name|look|layout|size|ticks|mode|ENV` lines on stdin, `OUT=folder`), `grid.py` (contact sheet), `recs.py <pack folder> <out> <records>` (original pictures).
- `py -3.12 tools/oracle/ios_screens.py <Screen> 30 -hd [-ja] [-clear] "do=w90 t400,300 w2 u400,300 w30 r"`: an iPad screen's text and picture calls after taps. `CCR_UILOG=1` prints the port's. `qcmp.py <names>` compares the two from `local/content/q` (`o_<name>.txt`, `<name>.log`).
- `fnq.py ipad|and|i112 Class::name`, `dimg.py ver regex`, `dr.py ver id`, `useid.py id`, `picmap.py miss|all ios_hd10/ccrpad`: original code and where its pictures go.
