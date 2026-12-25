# Next steps (2026-12-24, evening)

What was being worked on, for whoever continues. Published release: v2026.12.24. Everything after it is on `main`, unpublished; a new release needs the owner's approval.

## The owner's requests in progress

1. **Nothing missed**: "no graphics, content, features, modes, animation, music, sound from either Dreamcast or Mobile; GBA fully accounted for in terms of exclusive stuff." Compare every version's code and data with the port, add what is missing, record it in `docs/audit.md` ("Content inventory"), then tell the owner plainly what was missing.
2. **Fire HD tablet as a performance test**: setup time against the phone, 60 fps in both looks, loading, layout.
3. **Faster setup, then the Device Pack**: timed on the tablet 2026-12-25: setup about 5 minutes (was 58), pack 3:15, settings kept. Done but for a look at the new messages and progress bar (trial build 2026.12.24.6).
4. **Full content audit** (2026-12-25): the current milestone, [full_audit.md](full_audit.md). It replaces the inventory in request 1.

## Inventory: still to check

- 29 of the 80 Dreamcast tasks in the audit's list were never seen live.
- Dreamcast pictures with no known use: `PUZZLE_nashi`, `ENDING_zura128/256` (check the staff roll), `s128_sad*`, `CHALLENGEMENU_scd/scef` (sprite `0x8c02a2b8`, Challenge panel), small rockets in PLAYERCLEAR / TEAMCLEAR.
- iPad pictures 0x53 (coloured floor tiles, `PuzzleGameScreen`) and 0x99 (iPhone 0xa6): the wall piece `RO_DrawRocketFuta2D` redraws over a dome when the cell has wall bit 3 and lies above row 6; frame = wall colour, offset at layout 0x454/0x458 (iPhone 0x468/0x46c). 0x99 is not in `tools/hd_image_ids.txt` yet. The other unexported ones are Game Center, Bluetooth or duplicates.
- Mobile: "$i" pictures in the credits, `AR_ArrowDrawGhosts`, cursor trail (Zanzo), Team tag, map crown, loading screens, costume preview with Mobile files only, Japanese on the iPad layout (no `hd_text.tsv` in `loc_ja`, English is shown).
- Battle with Android files only has a bare HUD (plain digits); the Android art 0x68 onward exists.
- GBA exclusives: check `gba_notes.md`, `unlockables.md`, `inventory.md` and `version_matrix.md` against each other and the port; does the GBA have an "Excellent" mark?
- Not captured or tested: the last lesson's congratulations screen on tablet and Android layouts, assets without a `dreamcast` folder, `tools/look_leak.py`, an Android build of the commits after d11bd44.
- Sound and music: every cue in the iPad code is in the port; Dreamcast modes were audited earlier.

## Tablet (Fire HD, connected by USB; the owner does all Android pickers)

- Old setup: 58 min, phone 10-11 min. PC with the new setup: 2:14 (was 17:53). Busy Dreamcast battle, title and menus: 59.1-60.1 fps; Mobile menu 59.6-60.1.
- On it now: trial build 2026.12.24.5 and the new pack `Download/ChuChuRocket-new.ccrpack`; `ChuChuRocket.ccrpack` beside it is the old one. New setup, 2026-12-25: 4:40-4:50 from the first log line to Done (conversion 2:37, the rest is the copy to the shared folder), all 17 files used, settings kept (there were no saves), old files deleted by the game within about a minute.
- With no iOS art the Mobile menu refused Options, which also hid Add Game Files. It now opens the Dreamcast Options, or setup itself on Android when there is none (not in build .5; only the Dreamcast Options case is checked, on the PC).
- Then Mobile battle speed and the roulette (Unlock All on for the test, restore it). Look is Auto again.
- Afterwards clear `debug.ccr.perf` and `debug.ccr.norouter`, and ask before removing the originals and the pack from Download.
- `Progress.WEIGHTS` has the tablet's times and the bar now also covers the copy (it stood at 99% for two minutes); not in build .5, checked on the PC only.

## Documents to update

`verification.md` (setup speed, pack, tablet numbers, frame pacing, effect comparison), `rules_events.md` line 13 (Cat Attack), `presentation_audit.md`, `online.md` "Still to do", release notes when a release is wanted.

## Helpers (`local/setup_speed`, not in the repository; run from the repository root with `py -3.12`)

- `cap.sh <name> <dreamcast|mobile> <tick> <WxH> [ENV=..] -- <mode and arguments>`: headless screenshot; `sheet.py <out> <names>`: contact sheet. **Both write to a session scratch folder named at the top of the file: change it first.** Never run `ccr.exe` without `CCR_SHOT`, `CCR_BENCH` or `CCR_HEADLESS`.
- Assets: `as2` (every original), `as_and` (Android and Dreamcast), `local/cache/assets` (tests). `AS=<folder>` selects one.
- Variables: `CCR_LAYOUT=pad|phone`, `CCR_LANG`, `CCR_FORCE_CLEAR_TICK`, `CCR_NO_INTRO=0`, `CCR_LESSON`, `CCR_TUT_STEP`, `CCR_CLICKS="tick:x,y~x2,y2"`, `CCR_CHARACTER_STYLE`, `CCR_ROULETTE_FORCE`, `CCR_SFX_LOG`. Modes: `UNLOCK_0` to `UNLOCK_4` open the unlock screens.
- Original code: `fn.py hd|p|a|dc|g <lines> <name>` (decompiled), `tdis.py hd|p <from> <to>` (iOS assembly), `dcdis.py`, `dcfn.py` (Dreamcast), `blscan.py` (callers in iOS code the decompiler misses), `lit.py`, `hdcov.py` (iPad pictures without a counterpart). Android addresses are the file's plus 0x10000.
- iPad picture id to iPhone / Android id: +11 up to 0x69, +12 below 0x7a, +13 above.
- Build: `build.cmd --target ccr <tests> ccr-server` with `CCR_SKIP_ASSET_REFRESH=1`; tests: `py -3.12 local/perf_continue/partests.py`, then `tools/test_*.py`.
- Trial Android build, nothing published: `gh workflow run build.yml -f version=vYYYY.M.D.N`.
