# Combining the versions (plan, 2026-12-09)

The goal: one game holding every feature of the Dreamcast, mobile (Android/iOS) and GBA versions. Where it is unclear which version is better, the player chooses. A choice only ships if its values really behave differently. This file is the method; `docs/audit.md` holds the per-row status.

## 1. One table of differences

`docs/audit.md` gets a **Version differences** table, one row per thing that can differ: a rule, constant, table, mode, screen, input, sound, piece of content or option. Each row has:

| Column | Content |
|---|---|
| What | e.g. "fastest game speed" |
| Dreamcast / Mobile / GBA | each version's behaviour, with its code address (decompile) or "absent" |
| Distinct behaviours | how many really differ (see 3), with the test that proved it |
| Class | union, winner, choice or same (see 2) |
| Default | the value used when the player changes nothing |
| Setting | the menu entry and its values, or "none" |
| Evidence | verified against each source version, or partial with what is missing |

Rows come from the code, not from memory: every mode, task, rule table and option in the decompiles (already listed per version in audit.md), and the manual (`Original Game Files/Manual`). A row is closed only when every version's column is filled from code.

## 2. Four classes

1. **Union**: the feature exists in only one version and does not conflict with anything. Include it with no option. Examples to confirm: GBA Character Edit, mobile puzzle sets and DLC, Dreamcast VMU files, Jump Pack and keyboard F-keys, mobile vibration.
2. **Winner**: the versions conflict and one is clearly better for a stated reason: a later version fixed a bug, the other's behaviour was forced by its hardware (a touch-only control scheme, a smaller screen) or it is missing content. Use the winner, no option; record the reason. "Better" needs a reason written in the row, never just a preference.
3. **Choice**: the versions conflict and neither is clearly better (feel, difficulty, balance, look). Add a setting, but only after it passes the gate in section 3.
4. **Same**: the versions do the same thing (identical tables, renamed functions, the idle-target marker 0xFF vs 0x10). No option; merge them.

Default for a choice: the Dreamcast behaviour (project priority since 2026-11-17), unless the row records a reason otherwise.

## 3. The meaningfulness gate (no fake options)

An option exists only if its values produce different things a player can notice. Each choice row needs a **difference test** that runs automatically, and the build fails when it stops showing a difference:

- **Rules and constants.** Run one fixed scenario (same seed, same scripted inputs, same stage) once per value through the simulation. Pass if the outcome traces differ: scores, mouse/cat positions, arrows placed, round result. Also record *where* and *how much* (first diverging frame, final score spread). As a control, two runs with the same value must be identical, so the difference is not noise.
- **Reach the player.** The difference must show up in something the player sees or hears within a normal round, not just an internal number. A table entry that only matters in an unreachable state is "same".
- **CPU players.** Values differ if their arrow placements differ on the recorded battles (the existing CPU diff harness), and their win rates against a fixed opponent are reported so the option label can say what it means.
- **Presentation.** Screens differ if `tools/parity.py` reports element errors above the rounding rule (crop mean over 5) on named screens. Smaller differences are "same".
- **Sound.** Differ if the cue or sample differs, or the WAV correlation is under 0.95 after alignment.
- **One value per behaviour.** If two versions turn out identical (iOS 1.1.2, 1.0.2 and HD share CPU code), they become one value, labelled with both names. The number of values equals the number of distinct behaviours, not the number of versions.
- **Each value is faithful.** Every value is verified against the version it came from, by the existing standard (the original code run in its emulator or oracle, compared with the port). Until then the value is marked partial in the table and in the menu's help text.

The test output (diverging frame, magnitude) goes into the row, and the option's help text says in plain words what changes, e.g. "Dreamcast: fastest speed is 4x; Mobile: 2x".

## 4. Presets and custom

Options > Settings gets a **Rule set** entry (`PortRuleSet`, `ruleSetName`, `applyRuleSet` in `userdata.hpp` / `main.cpp`): Dreamcast, Mobile, GBA, Custom (`userdata_test`, `input_regression_test`, 2026-12-21).

- A preset sets every choice row to that version's value. Each preset is tested as a whole: a full battle and puzzle run under the preset must match that version's original (whole-battle diffs: SH-4 for Dreamcast, the Android/iOS oracles, the GBA ROM harness).
- Changing any single row switches the label to Custom. Custom mixes are not compared with any original (none exists). They are checked for determinism, no crash, and netplay sync (both sides must use the same settings; the settings go into the netplay handshake).
- Look and Sound stay separate settings, independent of the rule set.

## 5. Which engine runs what

- Pure Dreamcast rule set with the Dreamcast look: the static recomp, the original code itself.
- Any rule that comes from another version: the recomp calls the port's version of that one function in place of the original (function replacement), checked with the `sh4.py` lockstep oracle so everything else stays the original.
- Mobile and GBA modes that have no Dreamcast counterpart: the port's own simulation, which already matches Android/iOS exactly on puzzles, scoring, CPU and roulette (`docs/version_matrix.md`).

Open decision for the user: if function replacement turns out costly for a row, that row runs in the port's simulation instead; the choice is recorded per row.

## 6. Known differences (collected 2026-12-09 from the docs and audit; status per version)

V = verified against that version's own code or run (the source is named), S = read statically from its code, not run, C = claim from the research document or manual only, - = absent (checked), ? = not examined.

| Row | Dreamcast | Mobile (Android / iOS) | GBA | Class so far | Next check |
|---|---|---|---|---|---|
| Roulette outcomes | 8, selector V (`dc_roulette.py`, 3,000 cases), weights byte-identical to mobile | 8, V (26/26 whole battles per outcome); all builds same 12 weight rows (Android rotated) | 12 effect handlers S (`0x08007840`); "Night Time!" seen in the demo; 13 outcomes V (12 handlers + special Mouse Mania, 2026-12-16) | DC = mobile: same; GBA: union or choice | names and sound IDs per GBA index done (`rules_events.md`, 2026-12-16): the 8 shared events plus 5 GBA-only ones, rules read and seen running; ported as the GBA roulette option (off by default), `gba_roulette_test` (`rules_events.md`) |
| Game speed table | fastest scale 4.0, V (SH-4 run of `GA_OnGameFlag`) | fastest 2.0, V (getters) | V 2026-12-17: Options > Set 4Player Battle / Team Battle "Game Speed slow 1-5 fast" writes 0x030042A0 (0-4, default 3), table 0x08087BFE (gba_notes.md) | choice via Battle Field | input_regression_test, board 0 seed 1, highest setting. First active tick mouse travel DC 6, Mobile 3, GBA 3.75366 units. battle_settings_rules_diff.py checks 300 Mobile combinations |
| CPU players | RNG, levels, decisions, cursor stage and heat map V against the Android/iOS CPU (SH-4 runs, 2026-12-16): the same CPU as Mobile | V, identical in Android 1.14/1.15 and all iOS builds (50/50) | V 2026-12-17: whole ROM battles in lockstep, 4P and Team, 0 differences (`gba_cpu_lockstep`); default skill Weak (type 1) for every CPU, the set-up menu offers Weak/HatesCats/LovesMice/Tough/Random/None per CPU | choice, 2 values (user, 2026-12-16): Dreamcast/Mobile or GBA, Options > Settings > Battle CPU; GBA CPUs take the set-up's per-CPU choice as the ROM's Skill (Weak 1, Hates Cats 2, Loves Mice 3, Tough 4, Random 5; user, 2026-12-17); the Dreamcast set-up defaults to Weak like the ROM | aligned ROM/port 4P check (2026-12-21, boards 2/8/23/5/19): spawn gate `0x08002700` matches `Generator`, active-play mice 15.92 ROM vs 17.2–22.8 port (board 8 39.7); remaining score spread is RNG stream (ROM LCG vs port MT19937) |
| Puzzle main 100 | V: `PZSTAGE100.DAT` boards = mobile main 100, same order | V | V (2026-12-17, `docs/stage_registry.json`): 98 of 100 boards identical in the same slot; stage 4 "Bus" (index 3; Dreamcast/mobile "SEGA Bus": different tiles in rows 2-3 and 18 wall bytes) and stage 13 "Dream catch!" (index 12; a mouse moved from (6,5) to (6,7), 22 wall bytes) differ | choice, 2 values (user, 2026-12-17): Options > Settings "Puzzle 100: DC/Mobile | GBA", settings.ini `puzzle_boards` | `input_regression_test` "puzzle_boards = gba": the two values load sets differing in exactly stages 4 and 13; `userdata_test` round trip |
| Extra puzzles | online downloads (none on disc) | 524 stages / 503 boards in iOS 1.1.2 and Android; 424 iOS 1.1; 324 iOS 1.0.2; 103 HD 1.0, V (stage registry) | 2,500 records / 2,496 distinct boards | union (stage-set selector) | tools/oracle/gba_puzzle_table_check.py matches all ROM lookup offsets. stage_valid_test passes all 2,600 including the main set |
| DLC packs | PuzzleP, DEPuzzle (42 boards not in mobile), V | - | ? | union | - |
| Costume unlocks | S 2026-12-17: Chao = all 25 Challenge (`0x8C02B518`; the Challenge clear queues "You can now select Chao", `0x8c02abb0`), Pians = all 25 of Puzzle group 3, Mania (`0x8C02C808`, staff roll text); Options slot 1 is Chao when Challenge is complete, else Pians (`0x8c051c40`). `0x8C02B508` (stages 1-24) is not a costume test: it hides Challenge stage 25 on the select (`0x8c023a3c`) and wraps Next to stage 1 (`0x8c02ace8`) | same rule, S (Android `isCostumeAvailable`, iOS `VMU::isCostumeAvailable`; `isChallengeFinalAvailable`) | Character Edit instead C | same; GBA union | done: port `dcCharacterChoices`, Next wrap, `finalAvailable` |
| Puzzle Edit | V in the recomp today (build, Play, Save OK, `CHU_CHU__E01` written) | classes in Android 1.14/1.15 and iOS 1.1.2, absent in 1.0.2 and HD, S. Not reachable in Android 1.15, S 2026-12-17: `EditorGameScreen` is screen 23 (`ccr_step` table); only `StageSelectScreen::process` sets 23, when its category `+0xa20` is 2; touch item 6 toggles it only if `Core::is_editor_available` (BSS 0xe1128, never written; read at 0x3ee42 and 0x62a78); the item-0x1e branch is dead (Stage Select creates items 0-7). Main menu: items 0-4 -> screens 16, 11, 13, 12, 7. Not reachable in iOS 1.1.2, S 2026-12-17: editor is screen 0x16 (AppData+0x6d48); no constant write of 0x16; the variable writes store BH 2/3, Sega 1/3, Menu 15/10/12/11/6, HelpOptions 7, ChallengeSelect 0x13/5, and EndScreen restores +0x478, set only by `setEndingMode` from the Puzzle (10) and Challenge (12) games. Not reachable in iOS 1.1 either, S 2026-12-17: editor is drawView case 0x16 (AppData+0x958); writes store 0/0xb (Game Center), BH 2/3, Sega 1/3, SonicTeam 3, Title 5, Menu 6, StageSelect 5/0xf, HelpOptions 7/5, PlayerSelect 0x10/0x11/0x12/0x14/0x15, ChallengeSelect 0x13, setEndingMode 0xd, EndScreen restores +0x488 (Puzzle 10, Challenge 12). Android 1.14 = 1.15: `is_editor_available` (0xe1128) read only in `Data::countDownloadedPacks` and `StageSelectScreen::handleInput`, never written. No shipped mobile build opens the editor; iPhone 1.0, iOS 1.0.2 and HD have no editor code | link-cable trading C | union (one editor, all formats) | - |
| Character Edit | - | - | opens in the harness (Mode Select R, D, A; Haiku 2026-12-17): a pixel editor with File/Write/Color/Animation/Copy, Box 1, walk direction, RGB bars | union | `GbaCharSlot` (`game/core/gba_char_edit.hpp`, `editor_test`) and `GbaCharEditMode` (`GBA_CHAR_EDIT`, `input_regression_test`, 2026-12-21); link-cable trading open |
| Battle field (speeds, moves, mouse cap) | speed option x 1.5/1.0 units a frame (`GA_GetMouseSpeed`), moves carry the overshoot, cap 100 | same movement and cap, 2x maximum | S+V 2026-12-17: speed table 0x08087BFE (default 303/202 = 14 and 21 frames a cell, measured), whole-cell moves, cap 64, generator otherwise the same algorithm and rates | choice, Options > Settings > Battle Field (`battle_field` = dreamcast, mobile or gba) | `gba_whole_battle` with and without it; mobile Settings capture (18 rows); aligned 4P field-count check done (`gba_notes.md`, 2026-12-21) |
| Battle board choice | chosen in set-up | chosen | Start Immediately draws a random board every round, never the last one (0x080213B4) | choice, 2 values (user, 2026-12-17): Options > Settings "Next Board: Next / Random (GBA)" (`battle_next_board`); Next = GA_SetStageNumber(stage + 1), Random = a draw mod the board count, redrawn up to 5 times while equal to the last (the port's own generator) | `input_regression_test` (200 draws: in range, not in order, never the last; Next = stage + 1), `userdata_test`; mobile Settings capture (19 rows) |
| Tutorial gate | Help only | S Android `MenuScreen::handleInput` 0x51814 and HD 0xf584 lock 1 Puzzle, 2 Stage Challenge, 3 Battle (cue 3). See `ui_art.md` for labels. | No gate identified | Mobile gate with existing Unlock All bypass. Skip when Basics assets are unavailable or using the minimal two-item menu. | `input_regression_test` covers both menus, bypass, missing assets and saved third-lesson unlock. Phone fallback uses HD lessons. |
| KapuKapu growth after 50 mice | - (no eat counter; the cat-in-rocket loss is a third rounded up, `SC_CatHasCome`) | - (same scoreboard) | S+V 2026-12-17 (gba_notes.md "GBA cats"): count +1 per frame a cat eats, +50 for a golden mouse (ROM type 2) (`0x0800317e`, collision IWRAM `0x03003868`), 4P/Team only; crossing 50 plays SE 0x2a and switches to the big-cat sprites; over 99 the cat leaves (`0x08004698`); the rocket loss is a third rounded down, a half from a big cat, at least 1 (`0x08003408`) | choice, 2 values (user, 2026-12-17): Options > Settings "Battle Cats: DC/Mobile | GBA", settings.ini `battle_cats`; a big cat draws the cat model 256/170 = 1.506x larger, the GBA's affine scale (slot 12, ObjAffineSet source `0x08082518`); the GBA SE 0x2a/0x2b are not played | `gba_battle_test`: loss table, counter steps, 25 whole battles (163 grew, 74 left); ROM demo rate via `gba_cat_growth_probe.py`. The GBA Challenge stages now use the GBA loss |
| Handicap | - (the manual's "give the computer a handicap" means the CPU level) | - | S 2026-12-17: per human, levels 1-4 cut the rocket loss by level x (loss/5), at least 1, level 5 = no loss; 4P/Team only, not the final (`0x08003466`); records `0x03003D90` (3 bytes: CPU type, handicap, colour), zeroed at setup (`0x0800DE9C`); set only in "Start after set up" (whether one cartridge reaches it is unverified: the harness has no link emulation) | union (user, 2026-12-17): settings.ini `battle_handicap` (four values 0-5), a Handicap plate per player in the 4P/Team setup of both looks (Dreamcast: a fourth row; mobile: under the level plate, tap cycles 0-5); applies to humans with either cat rule | `gba_battle_test` (levels), `userdata_test` (round trip); headless capture of the setup row |
| Battle stages | 25, V | 25, V: Android 1.15 and iOS 1.1.2 identical to Dreamcast in the same order (2026-12-17, stage registry) | 24 at ROM 0x92f50 (216-byte records, no titles), V 2026-12-17: 18 are identical to the Dreamcast board of the same index, tiles and walls (0-2, 5-12, 15-19, 21, 23; tile codes mapped one-to-one in `tools/gba_stages.py`); 3, 4, 13, 14, 20, 22 are GBA-only boards; the Dreamcast's 3, 4, 13, 14, 20, 22 and 24 are not on the GBA | choice, 2 values (user, 2026-12-17): Options > Settings "Battle Boards: DC/Mobile | GBA", settings.ini `battle_boards`; every battle menu offers boards 0..23 plus Random, so the GBA 24 fill it (setup exports `gba/gba_battle.bin`) | `input_regression_test` "battle_boards = gba": 24 boards, 18 equal to the Dreamcast board of the same index, 6 GBA-only; headless captures of board 4 in both looks (2026-12-17) |
| Challenge | 25 stages; types V in the port, Flycast compared | 25 boards identical to Dreamcast in the same order (Android 1.15, iOS 1.1.2; 2026-12-17 stage registry); `ChallengeLoop` V (oracle traces) | 25 at ROM 0xa7778 (296-byte records with titles, types in the same 5-cycle order, Final battle last), V 2026-12-17: a different set: only 5 and 14 are close to a Dreamcast board (4 and 6 wall bytes) | choice, 2 values (user, 2026-12-17): Options > Settings "Challenge: DC/Mobile | GBA", settings.ini `challenge_boards`; GBA records in `challenge_gba.bin` (costumes read the Dreamcast records); rules decoded from the GBA loop (docs/gba_notes.md "GBA Stage Challenge rules") | `input_regression_test` "challenge_boards = gba" (boards, final 30 s, one GBA CPU); headless captures of stages 5 and 25 in both looks; partial: GBA cat spawning in Cat soccer and the final roulette run on the port's battle engine, not diffed against the harness (`tools/oracle/gba_challenge_survey.py` records the original per stage) |
| Vibration | Jump Pack, Options switch; recomp captures BlockWrite word 2 auto-stop (`rc_vib_word2`), decodes strength and duration (`play.py`), and `jump_pack_check.py` matches level-2 (5417, `0x00142011`, 18724, 250 ms) and level-4 (5743, `0x00144011`, 37448, 750 ms) commands; Flycast level 4 (`37448`, `2529..2777`) observed, physical pad output untested | 300 ms buzz on 4 events, option row only on capable devices, S (Android and iOS); port option and requests implemented, arrivals, departures, banner and virtual SDL motors tested | ? (no rumble hardware except special carts) | union | partial: physical pad output untested; `input_regression_test`, `vibration_test`, `jump_pack_check.py`, `recomp.md` |
| Taunts (L/R messages) | S+V 2026-12-17: hold L/R to pick one of 11 phrases each (30 frames a phrase), release to say it: cue 29 + phrase + 22 x player and a fading balloon (`0x8c0565e0`, audit.md) | ? | ? | Dreamcast | ported (Dreamcast look) |
| Controls | pad/arcade stick/keyboard (manual) | touch swipe/tap | 3 control sets V (`0x08004D48`/`0x08017BF6`: Rotate A/B, A+D-pad, Pro) | union (`control_method`: `pro`, `rotate`, `dpad`; PC adds mouse) | `padmap_test`, `userdata_test`, `input_regression_test` (2026-12-21) |
| Multiplayer | 4 pads; modem network | split-screen and net classes in every build S; Android ships no transport S; Game Center (iOS) | link cable C | union (local + the port's netplay) | [Battle settings paths](modes.md) checked. Android phone/A800 omit split, iOS type 1 exposes it. Shared-screen input and port split launch remain open |
| Options | Character, Sound output, Jump Pack, Music/SE test, battle settings, Records, Language (5), F-keys, V (recomp today) | music/SFX volume sliders, vibration, costumes, V (HD 1.0 Unicorn probe) | V (ROM) Set all modes, Battle, Control Method, Records, Language and reset. Battle and Control Method edits checked with tools/oracle/gba_options_check.py | union | ROM checked for 62 sound requests, 5 languages, character headers, Records, Battle/Puzzle placements; port covers `PortRuleSet`, `control_method`, `OptionsMode` Costumes (`sub == 4`), `DcOptionsMode` (`userdata_test`, `input_regression_test`, 2026-12-21) |
| Languages | ja, en, de, fr, es, V | Android 1.14/1.15: de, en, es, fr, it, ja (413 records each, byte-identical); iOS: all 6 `ccrpad`/`ccrphn`/`ccrret` packs (`loc_*` 538–544 lines) | ja, en, fr, de, es V (`0x03003D80`, `gba_options_check.py`) | union | partial: 287 Latin TSV entries + 289 Japanese glyph-code records, `loc_*` 538–544 lines, GBA 5-language reopen verified; remaining phone runtime use open |

### GBA roulette, decisions (user, 2026-12-16)

- **GBA roulette** (off by default) adds the five GBA-only events and their weights. It needs the GBA ROM, because the four new names exist only there.
- **Roulette Graphics** (on screen "Roulette art", so every settings label fits at one size): 1. Dreamcast labels + GBA (default with Dreamcast files and no HD files); 2. HD labels + GBA (default with HD files, also when both are present); 3. GBA only. "+ GBA" means GBA pictures for the four new names. No free-font labels.
- Japanese labels when the game language is Japanese. All three sources have them (HD 1.0 `ccrpad_ja`; an earlier note here said HD had none, which was wrong).
- **Blindfold the Winner** on a shared screen is our adaptation: a dark patch around every leader's rocket. With one player per screen, the original rule applies.

### Animations and effects (question from the user, 2026-12-16; not compared yet)

Look is one switch today (Dreamcast or Mobile), so a player cannot get the nicer effect from each version. Compare first; the user then picks per row: winner, choice, or leave it with its look.

Two separate jobs:

**Capture (pass/fail).** One command per sheet, Dreamcast on top, Mobile below:

`<py> tools/effects_sheet.py <name> <dc ticks> <mobile ticks> -- <mode> [stage] [seed]` (settings go in front as environment variables; ticks are `270,285,300` or `start:end:step`, at most 8). Tested example: `CCR_ROULETTE_FORCE=6 <py> tools/effects_sheet.py 12a_cat_attack 360:500:20 360:500:20 -- battle 0 1`.

A row passes when `local/effects/<name>.png` exists, was opened, and both rows of pictures show the named effect from before it starts to after it ends. If it does not show, widen or shift the ticks; the two looks may need different ticks. After 4 tries write "not found" with the commands tried and go on. Record only the working command in "Command used". No descriptions, causes or opinions.

**Compare (not part of the capture job).** For each captured row: what differs (pieces, length, motion), and where one look borrows or lacks an effect, what that version's own code does. Then the user picks: winner, choice, or leave it with its look.

| Sheet | Effect | Start from | Command used | Difference | User's pick |
|---|---|---|---|---|---|
| 01_title | Title intro and idle | `STARTUP`, 30:590:80 and later | `<py> tools/effects_sheet.py 01_title 30:1150:160 30:1150:160 -- STARTUP` | | |
| 02a_mode_select | Main menu: opening, moving mascot and background | `menu`, 5:60:8 then 60:480:60 | `<py> tools/effects_sheet.py 02a_mode_select 0:28:4 0:28:4 -- menu` | | |
| 02b_menu_move | Main menu: selection moving, marker animation | `menu`, `CCR_KEYS=D CCR_KEY_TICK=120`, 116:148:4 | `CCR_KEYS=D CCR_KEY_TICK=120 <py> tools/effects_sheet.py 02b_menu_move 116:144:4 116:144:4 -- menu` | | |
| 02c_menu_enter | Main menu: choosing an entry, change to the next screen | `menu`, `CCR_KEYS=E CCR_KEY_TICK=120`, 116:172:8 | `CCR_KEYS=E CCR_KEY_TICK=120 <py> tools/effects_sheet.py 02c_menu_enter 116:172:8 116:172:8 -- menu` | | |
| 02d_battle_setup | Battle setup: opening, cursor, changing a player | `BATTLE`, 5:60:8; `CCR_KEYS=D` | `CCR_KEYS=D <py> tools/effects_sheet.py 02d_battle_setup 0:56:8 0:56:8 -- BATTLE` | | |
| 02e_stage_select | Puzzle stage select: opening, cursor, preview, tick marks | `STAGES`, 5:60:8; `CCR_KEYS=R` | `CCR_KEYS=R CCR_KEY_TICK=60 <py> tools/effects_sheet.py 02e_stage_select 0:70:10 0:70:10 -- STAGES` | | |
| 02f_challenge_select | Challenge stage select | `CHALLENGE_SELECT` (Dreamcast); on Mobile the direct entry skips to play, so reach it from `menu` | not found: `CCR_CLEAR_ALL=1 CCR_CLICKS='100:512,384;150:512,384' <py> tools/effects_sheet.py 02f_challenge_select 0:70:10 100:240:20 -- CHALLENGE_SELECT -- menu` (Dreamcast static 0-70); `... 90:160:10 100:240:20 ...` (Dreamcast static 90-160); `CCR_KEYS=D CCR_KEY_TICK=40 CCR_CLEAR_ALL=1 ... 0:140:20 100:240:20 ...` (Dreamcast static, one 3.3 diff) | | |
| 02g_help | Help menu and a help page | `HELP`, 5:60:8; `CCR_KEYS=E CCR_KEY_TICK=120` | `CCR_KEYS=E CCR_KEY_TICK=60 CCR_CLICKS=60:296,222 <py> tools/effects_sheet.py 02g_help 0:280:40 0:280:40 -- HELP` | | |
| 02h_options | Options and a sub-page | `OPTIONS`, 5:60:8; `CCR_KEYS=E CCR_KEY_TICK=120` | `CCR_KEYS=E CCR_KEY_TICK=60 CCR_CLICKS=120:550,461 <py> tools/effects_sheet.py 02h_options 40:390:50 40:390:50 -- OPTIONS` | | |
| 02i_back | Going back one screen | `OPTIONS`, `CCR_CLICKS=120:25,735` on Mobile | `CCR_KEYS=E CCR_KEY_TICK=60 CCR_KEYS2=$'\x1b' CCR_KEY_TICK2=120 CCR_CLICKS=120:25,735 <py> tools/effects_sheet.py 02i_back 0:280:40 0:280:40 -- OPTIONS` | | |
| 03_arrow | Arrow placed, worn, removed | `battle 0 1`, ticks 160-600 | `<py> tools/effects_sheet.py 03_arrow 160:600:60 160:600:60 -- battle 0 1` | | |
| 04_rocket_in | Mouse enters a rocket (plain, 50, ?) | `battle 0 1`; `CCR_GBA_ROULETTE=1 CCR_ROULETTE_FORCE=8` gives 50s | `CCR_GBA_ROULETTE=1 CCR_ROULETTE_FORCE=8 <py> tools/effects_sheet.py 04_rocket_in 240:380:20 240:380:20 -- battle 0 1` | | |
| 05_mouse_dies | Mouse eaten; falls in a hole | `battle 0 1` (cat); `battle 1 1` and `battle 5 1` have holes | `<py> tools/effects_sheet.py 05_mouse_dies 320:460:20 320:460:20 -- battle 1 1` | | |
| 06_cat_in | Cat enters a rocket | `battle 0 1` with `CCR_ROULETTE_FORCE=0` (Cat Mania) | not found: `CCR_GBA_ROULETTE=1 CCR_ROULETTE_FORCE=0 <py> tools/effects_sheet.py 06_cat_in 400:1800:200 400:1800:200 -- battle 0 1`; `... 840:980:20 840:980:20 ...`; `... 868:910:6 868:910:6 ...`; `... 880:985:15 880:985:15 ...` (cat still entering the rocket at the last tick on both rows) | | |
| 07_liftoff | Rocket lift-off and puzzle clear | `puzzle <n> 1`, `CCR_KEYS=' ' CCR_KEY_TICK=60`; needs a stage that clears, see `tools/parity.py` cases | not found: `CCR_FORCE_CLEAR_TICK=200 <py> tools/effects_sheet.py 07_liftoff 560:840:40 560:840:40 -- challenge 0 1` (Dreamcast changes only at 840-920, Mobile static); `... 840:1400:80 ...` (Mobile static, Dreamcast one change at 840-920); `... 830:1060:30 ...` (Mobile 1.54 diff only); `... 1100:1800:100 ...` (both static) | | |
| 08_fail | Puzzle failure | as 07 on a stage with a hole or cat; stage 0 never fails | not found: `<py> tools/effects_sheet.py 08_fail 300,600,900 300,600,900 -- puzzle n 1` scanned for n = 2..24 (no failure screen confirmed; scan went past the 4-try cap) | | |
| 09_challenge | Challenge start, time up, result | `challenge 0 1` | `<py> tools/effects_sheet.py 09_challenge 2150:2300:25 2150:2300:25 -- challenge 0 1` | | |
| 10_intro | Battle intro and countdown | `battle 0 1`, 10:220:30; countdown: `CCR_MINUTES=1`, 4150:4400:35 | `CCR_MINUTES=1 <py> tools/effects_sheet.py 10_intro 4150:4400:35 4150:4400:35 -- battle 0 1` | | |
| 11_drum | Roulette drum: spin, stop, leave | `battle 0 1`, `CCR_ROULETTE_FORCE=2`, 235:375:20 | `CCR_ROULETTE_FORCE=2 <py> tools/effects_sheet.py 11_drum 235:375:20 235:375:20 -- battle 0 1` | | |
| 12a_cat_attack | Cat Attack | `battle 0 1`, `CCR_ROULETTE_FORCE=6`, 360:500:20 | `CCR_ROULETTE_FORCE=6 <py> tools/effects_sheet.py 12a_cat_attack 260:380:20 260:380:20 -- battle 0 1` | | |
| 12b_monopoly | Mouse Monopoly | `battle 0 1`, `CCR_ROULETTE_FORCE=7`, 360:640:40 | `CCR_ROULETTE_FORCE=7 <py> tools/effects_sheet.py 12b_monopoly 240:310:10 240:310:10 -- battle 0 1` | | |
| 13a_move | Everybody Move | `battle 0 1`, `CCR_ROULETTE_FORCE=5`, 360:500:20 | `CCR_ROULETTE_FORCE=5 <py> tools/effects_sheet.py 13a_move 240:310:10 240:310:10 -- battle 0 1` | | |
| 13b_speed_up | Speed Up | `battle 0 1`, `CCR_ROULETTE_FORCE=2`, 360:500:20 | `CCR_ROULETTE_FORCE=2 <py> tools/effects_sheet.py 13b_speed_up 260:380:20 260:380:20 -- battle 0 1` | | |
| 13c_slow_down | Slow Down | `battle 0 1`, `CCR_ROULETTE_FORCE=3`, 360:500:20 | `CCR_ROULETTE_FORCE=3 <py> tools/effects_sheet.py 13c_slow_down 260:380:20 260:380:20 -- battle 0 1` | | |
| 14_crowns | Crowns, score boxes, cursors, trails | `battle 0 1`, 600:1300:100 | `<py> tools/effects_sheet.py 14_crowns 600:1300:100 600:1300:100 -- battle 0 1` | | |
| 15_result | Battle result, free-for-all | `battle 0 1`, `CCR_MINUTES=1 CCR_WINPOINT=0`, 4400 and later | `CCR_MINUTES=1 CCR_WINPOINT=0 <py> tools/effects_sheet.py 15_result 4370:4650:40 4370:4650:40 -- battle 0 1` | | |
| 16_pause | Pause | `battle 0 1`, `CCR_KEY_TICK=200`, key from main.cpp | not found: `CCR_PAUSE_TICK=200 <py> tools/effects_sheet.py 16_pause 400:540:20 400:540:20 -- battle 0 1` (both looks static 400-540); `... 560:700:20 560:700:20 ...` (both static 560-700) | | |
| 17a_credits_start | Credits: opening | Dreamcast `DC_STAFFROLL`, Mobile `CREDITS`: run the tool once per mode; only the matching row counts | `<py> tools/effects_sheet.py 17a_credits_start 0:70:10 0:70:10 -- DC_STAFFROLL -- CREDITS` | | |
| 17b_credits_middle | Credits: characters and text moving | as 17a, 8 ticks spread over the whole sequence | `<py> tools/effects_sheet.py 17b_credits_middle 100:1500:200 100:1500:200 -- DC_STAFFROLL -- CREDITS` | | |
| 17c_credits_end | Credits: ending and return | as 17a, the last 120 ticks | `<py> tools/effects_sheet.py 17c_credits_end 3800:5200:200 3800:5200:200 -- DC_STAFFROLL -- CREDITS` | | |

## 7. Steps

1. Build the differences table from the decompiles and the manual (rows and code addresses only).
2. Write the difference-test harness once (`game/tests/option_distinct_test.cpp` for rules, reusing the oracles; parity and WAV tools for look and sound) so each new row only adds a scenario.
3. Classify rows; run the gate on every choice row; merge "same" rows.
4. Implement winners and unions, then choices with presets.
5. Verify each preset against its original; record evidence per row.

Progress is counted by `tools/audit_totals.py` from the table, like the other checklists.
