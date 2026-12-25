# Next steps (2026-12-24, evening)

What was being worked on, for whoever continues. Published release: v2026.12.24. Everything after it is on `main`, unpublished; a new release needs the owner's approval.

## The owner's requests in progress

1. **Nothing missed**: "no graphics, content, features, modes, animation, music, sound from either Dreamcast or Mobile; GBA fully accounted for in terms of exclusive stuff." Compare every version's code and data with the port, add what is missing, record it in `docs/audit.md` ("Content inventory"), then tell the owner plainly what was missing.
2. **Fire HD tablet as a performance test**: setup time against the phone, 60 fps in both looks, loading, layout.
3. **Faster setup, then the Device Pack**: both written; neither timed on the tablet yet.

## Inventory: still to check

- Dreamcast 3D scene behind the battle result: low camera, winner's rocket lift-off, camera circling a tilted board, 3D congratulations rockets (tasks `FB_NazoCam`, `0x8c013580`, `0x8c01368a`, `0x8c013780`). 31 of the 80 tasks in the audit's list were never seen live.
- Dreamcast pictures with no known use: `PUZZLE_nashi`, `ENDING_zura128/256` (check the staff roll), `s128_sad*`, `CHALLENGEMENU_scd/scef` (sprite `0x8c02a2b8`, Challenge panel), small rockets in PLAYERCLEAR / TEAMCLEAR.
- iPad pictures 0x53 (coloured floor tiles, `PuzzleGameScreen`) and 0x99 (coloured wall pieces, `RO_DrawRocketFuta2D`). The other unexported ones are Game Center, Bluetooth or duplicates.
- Mobile: "$i" pictures in the credits, `AR_ArrowDrawGhosts`, cursor trail (Zanzo), Team tag, map crown, loading screens, costume preview with Mobile files only, Japanese on the iPad layout (no `hd_text.tsv` in `loc_ja`, English is shown).
- Battle with Android files only has a bare HUD (plain digits); the Android art 0x68 onward exists.
- GBA exclusives: check `gba_notes.md`, `unlockables.md`, `inventory.md` and `version_matrix.md` against each other and the port; does the GBA have an "Excellent" mark?
- Not captured or tested: the last lesson's congratulations screen on tablet and Android layouts, Team Battle winner's rockets, assets without a `dreamcast` folder, `tools/look_leak.py`, an Android build of the commits after d11bd44.
- Sound and music: every cue in the iPad code is in the port; Dreamcast modes were audited earlier.

## Tablet (Fire HD, connected by USB; the owner does all Android pickers)

- Old setup: 58 min, phone 10-11 min. PC with the new setup: 2:14 (was 17:53). Busy Dreamcast battle, title and menus: 59.1-60.1 fps; Mobile menu 59.6-60.1.
- The pack on it (`Download/ChuChuRocket.ccrpack`) is older than `mobile_tutorial.bin` and the newest pictures: make a new pack and build first (`CcrActivity.SETUP_VERSION` 4). Then hold the icon > Add Game Files > Use a Pack, and read the time from the log; saves must stay. Then Select Game Folder > `Download/ChuChu_Originals` to time the new setup.
- Then Mobile battle speed and the roulette (Unlock All on for the test, restore it). Put Look back from Mobile to Auto.
- Afterwards clear `debug.ccr.perf` and `debug.ccr.norouter`, and ask before removing the originals and the pack from Download.
- With the measured times: `Progress.WEIGHTS` in `tools/extract_all.py`, then the setup tests.

## Documents to update

`verification.md` (setup speed, pack, tablet numbers, frame pacing, effect comparison), `rules_events.md` line 13 (Cat Attack), `presentation_audit.md`, `online.md` "Still to do", release notes when a release is wanted.

## Helpers (`local/setup_speed`, not in the repository; run from the repository root with `py -3.12`)

- `cap.sh <name> <dreamcast|mobile> <tick> <WxH> [ENV=..] -- <mode and arguments>`: headless screenshot; `sheet.py <out> <names>`: contact sheet. **Both write to a session scratch folder named at the top of the file: change it first.** Never run `ccr.exe` without `CCR_SHOT`, `CCR_BENCH` or `CCR_HEADLESS`.
- Assets: `as2` (every original), `as_and` (Android and Dreamcast), `local/cache/assets` (tests). `AS=<folder>` selects one.
- Variables: `CCR_LAYOUT=pad|phone`, `CCR_LANG`, `CCR_FORCE_CLEAR_TICK`, `CCR_NO_INTRO=0`, `CCR_LESSON`, `CCR_TUT_STEP`, `CCR_CLICKS="tick:x,y~x2,y2"`, `CCR_CHARACTER_STYLE`, `CCR_ROULETTE_FORCE`, `CCR_SFX_LOG`. Modes: `UNLOCK_0` to `UNLOCK_4` open the unlock screens.
- Original code: `fn.py hd|p|a|dc|g <lines> <name>` (decompiled), `tdis.py hd|p <from> <to>` (iOS assembly), `dcdis.py`, `dcfn.py` (Dreamcast), `blscan.py` (callers in iOS code the decompiler misses), `lit.py`, `hdcov.py` (iPad pictures without a counterpart). Android addresses are the file's plus 0x10000.
- iPad picture id to iPhone / Android id: +11 up to 0x69, +12 below 0x87, +13 above.
- Build: `build.cmd --target ccr <tests> ccr-server` with `CCR_SKIP_ASSET_REFRESH=1`; tests: `py -3.12 local/perf_continue/partests.py`, then `tools/test_*.py`.
- Trial Android build, nothing published: `gh workflow run build.yml -f version=vYYYY.M.D.N`.
