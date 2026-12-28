# Full Content Audit Report (2026-12-28)

This report summarizes the completed full content audit of all five original releases supported by **ChuChu Rocket! Re-Nyastered**, checked against their own code and data files.

All **14,007** items across the five checklists are closed with zero `todo` and zero `missing` rows (`py -3.12 tools/content_audit.py --check` exits `0`, nothing open).

## Checklist Totals

| Release | Total rows | `port` | `fixed` | `unused` | `replaced` | `declined` | Open |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **GBA** (optional content source) | 1,625 | 429 | 399 | 23 | 774 | 0 | 0 |
| **Dreamcast** | 1,818 | 1,422 | 53 | 140 | 201 | 2 | 0 |
| **iPad HD 1.0** | 2,592 | 1,908 | 19 | 14 | 651 | 0 | 0 |
| **iPhone 1.0.2 / 1.1 / 1.1.2** | 5,159 | 2,225 | 27 | 112 | 2,795 | 0 | 0 |
| **Android 1.14 / 1.15** | 2,813 | 2,363 | 10 | 112 | 328 | 0 | 0 |
| **All** | **14,007** | **8,347** | **508** | **401** | **4,749** | **2** | **0** |

Per-version checklists live in `docs/checklists/content_<version>.tsv`.

## What Was Missing and Added or Fixed

Highlights found and fixed during the audit (in addition to the earlier GBA, Dreamcast, and iPad parity fixes recorded in the checklists and `docs/verification.md`):

- **Animated Mobile Puzzle & Challenge loading screens (`7ff04a0`)**: restored the animated fill, counter/text, cat, and mouse loading screens for both tablet (`ccrpad`) and phone (`ccrret`) layouts across English, Japanese, and costumes 0–2 (`tools/oracle/ios_level_intro.py`).
- **HD audio fidelity (`828ab2a`)**:
  - Cue 6 (`006.ogg`) no longer overlaps itself while playing in Mobile sound mode, matching HD 1.0 `AppData::playSFX` (`0xc74c`), while keeping Dreamcast overlap intact.
  - Match-point cue 4 (`PM_DispReach`) plays every 64 frames when applicable.
  - Help Menu plays song 0 (`HelpScreen::process`), matching HD 1.0, iPhone 1.1.2, and Android 1.15.
- **Dreamcast Help Menu order, art, and clip fix (`0170d23`)**: fixed a clip-rect leak from `DcHelpMode::draw` that cut off the right side of `GBA Homepage`, and placed `Mobile Tutorial` below `The Basics` and `GBA Homepage` below `Homepage` using the Dreamcast BIOS ANSI font (`#101073`).
- **Retina starfield in phone Puzzle & Challenge (`1a68bef`)**: `StarsDraw` (`0xa7`, 322 stars on iPhone Retina / 222 on Android `phone_and`) is now drawn behind phone Puzzle and phone Challenge as well as Battle, matching `CCR_ios_v112.c`.
- **Earlier milestone fixes**: fractional scrolling in Mobile lists (`907de67`), Challenge Select exit music (`ab693aa`), HD Japanese text and clock voices (`5d21958`), GBA roulette events, tunes, Character Edit, stage creator, and Help pages, Dreamcast 3D result camera/parade and `dc_se_verify` 128/128 SFX parity, and Android 480×320 phone screens from Android files alone.

## What Is Replaced or Left Out, and Why

- **Standalone GBA play**: outside project scope per owner clarification (2026-12-27). The GBA ROM acts as an optional content source for Dreamcast and Mobile installations (boards, roulette, Character Edit, stage creator, tunes, Help pages).
- **Platform wrappers & store services**: UIKit/EAGLView/CCRAppDelegate/CCRViewController, Java lifecycle/GL/JNI/SoundPool bridges, Game Center, AdMob, Flurry analytics, `UpsellScreen` (Lite/Full prompt), and third-party Android APK wrapper `InjectActivity` are replaced by the portable SDL2 layer and clean `android/` app.
- **Legacy online play**: Dreamcast modem modes, iOS Bluetooth/Wi-Fi/`CommsTypeMenu`/`GameCenterScreen`, and 30 Hz network-battle branches (`FB_Exe_GAME@26bb4`/`27504`/`2a3fc`) are replaced by 60 Hz rollback online play for 2–4 players (`game/core/net_*.hpp`, `game/app/online.hpp`, `ccr-server`).
- **Dead / unused code & art**: unreachable `EditorGameScreen` (`case 0x16` in iOS 1.1.2 and Android 1.15), unused `DownloadScreen` in Android 1.15, `AR_DeleteArrowPz`, `AR_ArrowDrawGhosts`, `CA_CatDrawFallExit*`, `CU_ZanzoCursorDrawPriority`, `J024.ogg` (not referenced by any iOS or Android executable), and unreferenced HD/Retina/Android records (`Random / None` sheet, floor tile sheet, blank squares, Editor/DLC strings).
- **Superseded earlier builds**: iPhone 1.0.2, 1.1, and non-Retina 1.1.2 (`ccrphn`) assets and calls are marked `replaced` by iPhone 1.1.2 Retina (`ccrret`) after checking no unique playable content was dropped.
- **iPhone 1.1.2 audio table differences**: iPhone 1.1.2 sets `vol=0.40` on slots 0, 2, 3, 4 and stops-and-restarts playing channels per slot; the port keeps HD 1.0's `vol=1.00` overlap and slot-6 non-overlap guard for Mobile sound.
- **Accepted pixel residue**: tiny horizontal tile seam beneath "ChuChus." on the Android 480×320 tutorial speech bubble.

## Notes for the Owner

- **GBA sound**: placing/refusing an arrow and a mouse being eaten are silent when using GBA sound, matching the original GBA ROM.
- **Port-added wording**: Italian and Japanese translations for rows added by the port itself are our wording (not original Sega text).
- **English labels kept in Japanese**: costume names, `Settings`, `Handicap`, and `GBA Homepage` stay in English when Japanese is selected.
- **Hardware / owner-only items**:
  - Physical controller testing, button remapping on hardware, and physical Jump Pack / mobile rumble output.
  - Native macOS and Linux desktop runs (CI builds pass; WSL Ubuntu userland tested).
  - Running the WebAssembly PWA build in Safari / desktop browsers.
  - Real-internet online play beyond simulated trouble and local Wi-Fi matches.
  - Original Dreamcast modem play (deferred) and CHD v5 GD-ROM setup (deferred by owner decision, 2026-11-30).
  - Choosing an open-source license before distributing source publicly.
  - Publishing a new release and running Android file pickers / cleaning the tablet's `Download` folder.
  - Note: the Fire HD tablet still has the signed `v2026.12.27` trial until a newer APK/release (containing `0170d23` Help menu fix and `1a68bef` phone starfield fix) is installed.

## Verification Summary (2026-12-28)

- `py -3.12 tools/content_audit.py --check`: **0 problems, nothing open** (`14,007` rows).
- `bash local/content/fullcheck.sh`: **42/42** app tests, **17** setup tests, `ccr-server` check OK, `input_regression_test` exit 0.
- `tools/look_leak.py`: Mobile **0/21** differ (`mean 0.00`); Dreamcast **22/23** identical (`mean 0.00`, single diff is the intentional `Mobile Tutorial` row in `DcHelpMode` when mobile tutorial files exist).
- Setup v5 (`tools/extract_all.py`): Dreamcast-only, Mobile-only (fresh `TITLE` boot exit 0), Full (all 4 originals, 2m10s), and upgrade-over-existing-cache with save SHA-256 preserved all exited 0 with `setup_version.txt == 5`.
- Second-pass mobile oracles: `ios_level_intro.py` (16/16), `ios_challenge_exit.py` (4/4), `ios_challenge_scroll.py`, and `ios_text_diff.py` all exited 0.
