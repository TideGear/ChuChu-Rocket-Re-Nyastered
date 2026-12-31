# Unlockables and secrets

What each original game locks, how the port follows it, and where it is saved. Rules are read from each game's code and saved data. Complete for the five versions, 2026-12-23; community lists could not be fetched (GameFAQs: HTTP 403).

| Locked at first | Opens after | Dreamcast | iOS, Android | GBA | Port |
|---|---|---|---|---|---|
| Hard, Special, Mania puzzles | all 25 puzzles of the group before | yes (`0x8C02C808`) | yes (`getPuzzleMaxStage`) | yes (`0x0801009C`) | both looks, `App::maxStage` |
| Stage Challenge stage 25 | stages 1-24 | yes (`0x8C02B508`) | yes (`isChallengeFinalAvailable`) | yes (`0x0800F230`) | both looks, `finalUnlocked`, `finalAvailable`; the GBA boards count their own clears |
| Chao costume | all 25 Challenge stages | yes (`0x8C02B518`) | yes (`isCostumeAvailable(2)`) | no such costume | both looks, `dcCostumeUnlocked(1)` |
| Pian costume | all 25 Mania puzzles | yes | yes (`isCostumeAvailable(1)`) | no such costume | both looks, `dcCostumeUnlocked(2)` |
| Puzzle, Challenge, Battle | the Tutorial | no | yes (`isTutorialCleared`) | no | mobile look only, `isTutorialCleared` |
| Six ready-made characters | fourth visit to Help | - | - | yes (`0x0801A3EC`, byte `0x030035BC`) | both looks, `downloadCornerOpen`; every opening of Help counts |

Open from the start in the originals and in the port: the mobile versions' extra puzzles (`StageSelectScreen::changeLevel` has no clear test for them), the GBA's 2,500 User puzzles, Puzzle Edit, Character Edit, all battle boards, handicaps and events. Puzzle Edit cannot be reached in Android 1.15 or iOS 1.1.2 ([combine.md](combine.md)). Add-on costumes and puzzle packs were downloads; the port offers them when their files are set up.

Content needs its source files: puzzle sets, GBA boards, GBA roulette events, the GBA's battle rules (CPU, cats, field, random next board, the GBA rule set), the Download corner and Character Edit are closed until setup has read the version they come from (settings rows say "No ROM"); Puzzle Edit needs the Dreamcast disc. Unlock All does not change this. Characters drawn before stay saved. `input_regression_test` checks it with an empty asset folder.

**Unlock All** (Options > Settings, `unlock_all`) opens every row of the table. It writes no progress, so the locks return when it is off, and a costume that is locked again is not worn.

**Saves** (`input_regression_test` earns every unlock through these files and reads them back with a new start):
- `progress.bin`: four words of cleared puzzles, the Tutorial, and visits to Help (new in 2026.12.23.1; a shorter file from an earlier release reads as 0 visits), then four words of puzzles cleared with panels left over, the Dreamcast list's star (new after 2026.12.24).
- `challenge.bin`, `challenge_gba.bin`: the cleared stages and 25 best times. Chao looks at `challenge.bin` only.
- `extra_clears.bin`: cleared puzzles outside the main 100. `gba_char_slot0.bin` to `7.bin`: characters. `settings.ini`: the costume worn.

Files are written beside the old one and then swapped in, and setup keeps all of them.

## Secrets that are not locked

| Secret | Version | Port |
|---|---|---|
| X and Y together during a pause turn the pause menu off and on; Resume and Quit still answer (`0x8c01a3e0`, count at `0x8c0b4564`) | Dreamcast | Dreamcast look, controller or keyboard X and Y (`App::CleanPause`). Checked against the disc in Flycast on 2026-12-31 in Puzzle, Challenge, Battle and Team Battle. The disc wants both presses in one frame; the port also takes the second while the first is held. Not in the mobile looks, whose games lack it. |
| SELECT at the Congratulations sign, hold B for a faster staff roll, the Download corner in Help | GBA | GBA screens |
| The hidden message after the PuzzleP pack | Dreamcast download | Dreamcast look |
| Eight wallpapers, 800x600 and 1280x1024 (`EXTRA/*/KABEGAMI01-08.BMP` in the disc's first data track, for a PC) | Dreamcast | not used: the game never shows them |

# Evidence

## Android 1.15 (decompiled `libccrjni.so`, functions cited)
| Unlockable | Condition (from code) | Function |
|---|---|---|
| Costume 0 (default) | always available | `Data::isCostumeAvailable(0)` @0x3eb7c |
| Costume 1 | `puzzleClearEnum(3)`: all 25 stages of puzzle group 3 (the Mania tier) cleared (25-bit cleared mask, `(mask & 0x1ffffff) + const == 0`) | `isCostumeAvailable(1)`, `puzzleClearEnum` @0x3eaec |
| Costume 2 | `isChallengeClearedAll()`: all 25 Challenge stages cleared (25-bit mask at the challenge save word) | `isChallengeClearedAll` @0x3e940 |
| Puzzle group 1 / 2 / 3 | sequential: group n opens when every stage of group n-1 is cleared (`getPuzzleMaxStage` returns 0..3 from `puzzleClearEnum(0..2)`) | `getPuzzleMaxStage` @0x3eb50 |
| Costume menu | Help/Options screen items (`initCostumeMenuItems`, `handleCostumeMenuItemSelection`, `renderCostumeMenuItems`) | @0x4e618, 0x4b890, 0x4bb20 |
| Achievements | an achievement mask is saved in `AppData::saveAchievementMask` / `initializeAchievementMask` (store achievements; the iOS builds report them to Game Center, `unlockAchievement`, `submitAchievement:percentComplete:`) | @0x6a100 |

This matches the Dreamcast manual as quoted in the research document: unlockable character replacements (Chao after clearing all 25 Stage Challenge stages, Pians after clearing all 25 Mania puzzles).

## iOS 1.0.2, HD 1.0, 1.1.2 (`VMU::isCostumeAvailable(int)`, same code in all three)
Costume 0 always; costume 1 = save word at +0x7c (the cleared mask of puzzle group 3, `(3 + 0x1c) * 4 = 0x7c`) has all 25 bits set; costume 2 = save word at +8 (Challenge cleared mask) has all 25 bits set; any other index unavailable. This is the same rule as Android 1.15 (`Data::isCostumeAvailable`), so **costume unlock conditions are identical on iOS and Android**.

## Dreamcast (`1ST_READ.BIN`, found by the 25-bit mask literal 0x01FFFFFF)
- `0x8C02B518`: save word at 0x8C22D824 `& 0x1FFFFFF == 0x1FFFFFF` -> all 25 Stage Challenge stages cleared (same test as mobile `isChallengeClearedAll`).
- `0x8C02B508`: the same save word tested against **0xFFFFFF (24 bits)** -> a Dreamcast-only check that 24 challenge stages are cleared (use not yet identified: possibly gating the last challenge stage or a character-related unlock).
- `0x8C02C808`: `puzzleClearEnum(group)`: word `0x8C22D8A4 + 4*group` `& 0x1FFFFFF == 0x1FFFFFF` -> all 25 stages of that puzzle group cleared (same test as mobile).
The 24-bit test gates Challenge stage 25; callers are in [combine.md](combine.md). The staff roll holds the messages for each unlock: Hard, Special, Mania, Chao, Pians. It has one more: a downloaded puzzle pack can hide a message in its slots (PuzzleP does), shown in the staff roll when the whole pack is solved (`App::dcPackEnd`).

## GBA
Puzzle groups, the home page counter and the characters: [gba_notes.md](gba_notes.md), Character Edit.
