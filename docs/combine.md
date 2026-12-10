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

## 6. Candidate rows already known (all unconfirmed until they pass section 3)

| Row | Known so far | Likely class |
|---|---|---|
| Game speed table | fastest scale 4.0 on Dreamcast (`GA_OnGameFlag` 0x8C016AD4), 2.0 on Android/iOS | choice |
| CPU players | Dreamcast, mobile and GBA CPU code differ; iOS builds share one | choice (3 values or fewer) |
| Roulette events and weights | mobile table checked; Dreamcast and GBA not yet | open |
| GBA battle rules (KapuKapu growth, handicaps) | GBA only | union or choice |
| Puzzle sets and stages | Dreamcast, mobile (2,548 incl. DLC), GBA | union (stage-set selector) |
| Costumes, characters | Dreamcast Chao/Pian, mobile DLC skins, GBA Character Edit | union |
| Vibration | Dreamcast Jump Pack (Options switch), mobile 300 ms buzz on 4 events (option shown only if the device vibrates) | union: both, each with its own switch |
| Controls | Dreamcast pad and keyboard, mobile touch, GBA buttons | union, with the PC mouse scheme as the port's |
| Options menu entries | each version's own list | union, every entry gets a menu item |

## 7. Steps

1. Build the differences table from the decompiles and the manual (rows and code addresses only).
2. Write the difference-test harness once (`game/tests/option_distinct_test.cpp` for rules, reusing the oracles; parity and WAV tools for look and sound) so each new row only adds a scenario.
3. Classify rows; run the gate on every choice row; merge "same" rows.
4. Implement winners and unions, then choices with presets.
5. Verify each preset against its original; record evidence per row.

Progress is counted by `tools/audit_totals.py` from the table, like the other checklists.
