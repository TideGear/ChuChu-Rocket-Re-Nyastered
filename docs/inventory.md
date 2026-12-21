# Unified Version, Address, Asset ID & Gate Inventory

Consolidated index of verified addresses, asset IDs, gates, and tests across Dreamcast (`1ST_READ.BIN`), Mobile (iOS/Android), and GBA (`ccr.gba`). Parity details live in [audit.md](audit.md), [combine.md](combine.md), and [verification.md](verification.md).

## 1. Modes & Screens

| Screen / Mode | Dreamcast (`1ST_READ.BIN`) | Mobile (iOS / Android) | GBA (`ccr.gba`) | Port Route / Test |
|---|---|---|---|---|
| Startup / Title | `DC_TITLE`, `0x8c019088` mode table | `STARTUP` (Binary Hammer + Sonic Team) | Boot -> Mode Select (`ms_00_boot`) | `startup_diff.py`, `CCR_AUDIO_TEST` (track 4) |
| Mode Select / Menu | `0x8c02309e`, rows `0x8c07f2b4`, pad `0x8c022fbc` | `MenuScreen` `0xf410` / `0xf584` / `0xf640` | Fresh save opens all modes | `input_regression_test`, `tutorial_test` |
| The Basics / Tutorial | Help menu `0x8c02309e` | `BASICS`, stage 0 + `tut.enabled`, gate `0x51814`/`0xf584` | No gate (`gba_combine_q`) | `tutorial_test`, `basics_t150.bmp` |
| Puzzle (1P) | Mode `15`, setup `0x8c02baf2`/`0x8c02bba0`, clear `0x8c02bd2e` | `PuzzleGameScreen` `0x13050`/`0x13620`, stage groups `maxStage` | `0x080B6790` (2,500 stages / 2,496 boards) | `stage_valid_test`, `solve_test`, `puzzle_audio_test` |
| Stage Challenge | Mode `14`, `0x8c02ad1e`, 25 stages, Chao `0x8c02b518` | `ChallengeSelectScreen` `0x39090`, `ChallengeLoop` `0x2f95c` | `0xa7778` (25 stages, Final 30s) | `challenge_game_test`, `challenge_controller_test`, `challenge_battle_game_test` |
| 4P / Team Battle | Modes `12`/`13` (`0x8c0272a0`), Team result `0x8c028560` | `FourBattleLoop` `0x1c2b8`, `JudgeWinTeamPriority` `0x1ce64` | `0x92f50` (24 boards), `gba_whole_battle` | `battle_full_test`, `score_test`, `roulette_test`, `gba_battle_test` |
| Battle Setup | `DcBattleSetupMode`, CPU pop-up (`Weak`..`None`) | `BattleSetupMode`, `playersFlowStep` (`0xf`/`0x10`/`0x13`/`0x14`) | Start Immediately (`0x080213B4`) / Set up | `input_regression_test`, `battle_setup_route_test.py` |
| Puzzle Edit | `0x8c02dcc6` (track 15), limits `0x8c0bff52`, VMS `CHU_CHU__E01..25` | `EditorGameScreen` (dead branch `0xe1128` in retail) | Not present | `editor_test`, `vms_test`, `input_regression_test` |
| Character Edit | — | — | `0x080173AA` (`0xFFFF` empty header), `GbaCharSlot` | `GBA_CHAR_EDIT`, `editor_test`, `input_regression_test` |
| Options / Settings | `0x8c051b9a`, Jump Pack `rc_vib_word2` | `OptionsMode` (`Sounds`, `Language`, `Settings`, `Costumes`, `Credits`) | `0x08004D48`/`0x08017BF6` (`pro`/`rotate`/`dpad`), `0x03003D80` | `userdata_test`, `padmap_test`, `vibration_test`, `gba_options_check.py` |
| Staff Roll | Mode `17` (`0x8c0507e0`), `STUFFROLL1-3.PRS` | `CreditsMode` | — | `input_regression_test` |
| Attract Demo | `0x8c0154c2`, `KEY_STAGE000.BIN` (1,678 frames) | — | — | `DC_DEMO`, `demo_v22.bmp` |

## 2. Rule & Content Gates

- **Rule Set presets** (`rule_set` = `dreamcast` / `mobile` / `gba` / `custom`): `battle_speed` (`0x8C075D6C` 4x / HD `0x15A70` 2x / GBA `0x08087BFE`), `battle_field`, `battle_cats` (`0x0800317e` big cat >= 50), `battle_next_board` (`0x080213B4`), `battle_boards`, `challenge_boards`, `gba_roulette`, `gba_roulette_art`, `blindfold_winner`.
- **Unlock gates**: Tutorial gate (`0x51814`/`0xf584`, Mobile only); Puzzle groups 1–4 (`clr[0..2]` 25-bit masks); Chao costume (`challengeMask == 0x1ffffff`); Pian costume (`clr[3] == 0x1ffffff`); Challenge End stage 24 (`challengeMask & 0xffffff`); `unlock_all` bypasses all gates (`input_regression_test`).
- **DLC packs & skins**: `DEPuzzle.VMS` (`stageSet 2`), `PuzzleP.VMS` (`stageSet 4`, 25 slots), and character packs `Cartoony.VMS` (`0x6f22..0x6f68`), `DEChar.VMS` (`0x6f22..0x6f68`), `UFOCow.VMS` (`0x73d2..0x73d9`) via `vms::listSkinTextures` (`vms_test`) and `tools/vms_skin.py`.
- **Languages**: Dreamcast `ja/en/de/fr/es` (`0x8c0c8510`..`0x8c0ccf38` Puzzle Edit keyboards); iOS `ccrpad`/`ccrphn`/`ccrret` 6 languages (`loc_*` 538–544 lines); Android `strings/{de,en,es,fr,it}.tsv` (287 lines) + `strings.json` (324 keys) + Japanese glyph records (289); GBA `ja/en/de/fr/es` (`0x03003D80`).
