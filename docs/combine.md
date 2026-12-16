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

Options > Settings gets a **Rule set** entry: Dreamcast, Mobile, GBA, Custom.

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
| Game speed table | fastest scale 4.0, V (SH-4 run of `GA_OnGameFlag`) | fastest 2.0, V (getters) | ? | choice | difference test on a battle seed; GBA table from ROM |
| CPU players | RNG V; placements 10/10 on one recorded set (partial) | V, identical in Android 1.14/1.15 and all iOS builds (50/50) | code located S; port smoke test scores 170.8 vs 520.8 (not diff-tested) | choice (2-3 values) | SH-4 whole-battle CPU; GBA CPU diff in the harness |
| Puzzle main 100 | V: `PZSTAGE100.DAT` boards = mobile main 100, same order | V | ? | same | GBA board scan |
| Extra puzzles | online downloads (none on disc) | 524 stages / 503 boards in iOS 1.1.2 and Android; 424 iOS 1.1; 324 iOS 1.0.2; 103 HD 1.0, V (stage registry) | 2,500 user stages C; port already has a "GBA extras" set | union (stage-set selector) | count GBA boards against the registry |
| DLC packs | PuzzleP, DEPuzzle (42 boards not in mobile), V | - | ? | union | - |
| Costume unlocks | costume 1 = all 25 Mania, costume 2 = all 25 Challenge, S (`0x8C02B518`, `0x8C02C808`); plus an unexplained 24-stage check `0x8C02B508` | same rule, S (Android `isCostumeAvailable`, iOS `VMU::isCostumeAvailable`) | Character Edit instead C | same; GBA union | callers of `0x8C02B508` in the recomp |
| Puzzle Edit | V in the recomp today (build, Play, Save OK, `CHU_CHU__E01` written) | classes in Android 1.14/1.15 and iOS 1.1.2, absent in 1.0.2 and HD, S; reachability ? | link-cable trading C | union (one editor, all formats) | map Android menu items to screens in the oracle |
| Character Edit | - | - | menu screen seen, C/S | union | harness: open it |
| Tutorial gate | - (Help only) | Android menu blocks items 1-3 until the tutorial is cleared, S (`MenuScreen::handleInput`, `Data::isTutorialCleared`) | ? | choice (gate on/off) or winner | map item indices to labels |
| KapuKapu growth after 50 mice | ? | ? | C | open | GBA harness + ROM search for the 50 compare |
| Handicap | ? | ? | C | open | GBA harness |
| Battle stages | 25, V (port tests use them) | 24-25 C | 24 C | union if boards differ | board scan of all three |
| Challenge | 25 stages; types V in the port, Flycast compared | Android `ChallengeLoop` present, V (oracle traces) | 25 C | same unless boards differ | board comparison |
| Vibration | Jump Pack, Options switch; rumble events seen in Flycast, V | 300 ms buzz on 4 events, option row only on capable devices, S (Android and iOS) | ? (no rumble hardware except special carts) | union | recomp vs Flycast commands; mobile in the port |
| Taunts (L/R messages) | manual p.7 C; voices on disc | ? | ? | open | decompile search for the taunt task |
| Controls | pad/arcade stick/keyboard (manual) | touch swipe/tap | 3 control sets C | union (all schemes; PC adds the port's mouse) | GBA input code |
| Multiplayer | 4 pads; modem network | split-screen and net classes in every build S; Android ships no transport S; Game Center (iOS) | link cable C | union (local + the port's netplay) | reachability per build |
| Options | Character, Sound output, Jump Pack, Music/SE test, battle settings, Records, Language (5), F-keys, V (recomp today) | music/SFX volume sliders, vibration, costumes, V (HD 1.0 Unicorn probe) | ? | union | GBA options screen |
| Languages | ja, en, de, fr, es, V | en, de, fr text files S (others ?) | ja, en, fr, de, es (title) C | union | mobile string tables |

### GBA roulette, decisions (user, 2026-12-16)

- **GBA roulette** (off by default) adds the five GBA-only events and their weights. It needs the GBA ROM, because the four new names exist only there.
- **Roulette Graphics**: 1. Dreamcast labels + GBA (default with Dreamcast files and no HD files); 2. HD labels + GBA (default with HD files, also when both are present); 3. GBA only. "+ GBA" means GBA pictures for the four new names. No free-font labels.
- Japanese labels when the game language is Japanese. No Japanese HD labels were found, so HD falls back to the Dreamcast's, then the GBA's.
- **Blindfold the Winner** on a shared screen is our adaptation: a dark patch around every leader's rocket. With one player per screen, the original rule applies.

### Animations and effects (question from the user, 2026-12-16; not compared yet)

Look is one switch today (Dreamcast or Mobile), so a player cannot get the nicer effect from each version. Compare first; the user then picks per row: winner, choice, or leave it with its look.

Rules for the comparison: same stage, seed and event in both looks; at least 4 frames across the animation, because stills hide motion; record what differs (pieces, length in frames, motion, colour) and never which is nicer. If one look borrows the other's effect or draws none, read that version's decompile and say whether the original has it. "Same" needs a measured difference, not an impression.

| # | Effect | Dreamcast | Mobile | Sheet | User's pick |
|---|---|---|---|---|---|
| 1 | Title intro and idle | | | | |
| 2 | Menu selection marker and screen change | | | | |
| 3 | Arrow placed, worn and removed | | | | |
| 4 | Mouse enters a rocket (plain, 50, ?) | | | | |
| 5 | Mouse eaten; mouse or cat falls in a hole | | | | |
| 6 | Cat enters a rocket | | | | |
| 7 | Rocket lift-off, smoke, puzzle clear | | | | |
| 8 | Puzzle failure | | | | |
| 9 | Challenge start, time up, result | | | | |
| 10 | Battle intro and countdown | | | | |
| 11 | Roulette drum (spin, stop, leave) | | | | |
| 12 | Cat Attack and Mouse Monopoly | | | | |
| 13 | Everybody Move, Speed Up, Slow Down | | | | |
| 14 | Crowns, score boxes, cursors and trails | | | | |
| 15 | Battle result, free-for-all and team | | | | |
| 16 | Pause | | | | |
| 17 | Credits / staff roll | | | | |

## 7. Steps

1. Build the differences table from the decompiles and the manual (rows and code addresses only).
2. Write the difference-test harness once (`game/tests/option_distinct_test.cpp` for rules, reusing the oracles; parity and WAV tools for look and sound) so each new row only adds a scenario.
3. Classify rows; run the gate on every choice row; merge "same" rows.
4. Implement winners and unions, then choices with presets.
5. Verify each preset against its original; record evidence per row.

Progress is counted by `tools/audit_totals.py` from the table, like the other checklists.
