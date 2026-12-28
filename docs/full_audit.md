# Milestone: full content audit

Owner's request (2026-12-25): list everything the originals contain from their own code and data, not from our notes; close every gap; finish what is open. Under 8,000 characters; results go in the checklists, not here.

## Done means

`python tools/content_audit.py --check` exits 0 and prints, per version and kind, the rows and how many have each status, with **no `todo` and no `missing`**, and the "Finish" section below holds.

## 1. The lists

The owner confirmed on 2026-12-27 that GBA is an optional content source for Dreamcast and Mobile installations. Audit the ROM and verify its additions in both looks. Standalone GBA play is outside scope.

`tools/content_audit.py` reads the originals (`analysis/`, `Original Game Files/`) and writes one checklist per version, `docs/checklists/content_<version>.tsv`: id, kind, name, address or file, status, evidence. Generated rows are never removed or merged by hand; running the tool again keeps status and evidence and adds what is new. `--check` also fails when a source has an item without a row, a row has no evidence, or cited port code or a test no longer exists. Commit ids, addresses and our own descriptions only: no game pictures, sound or long text.

| Version | Source | Kinds |
|---|---|---|
| GBA | the ROM; `tools/oracle/gba_*.py` | screens and menu entries, help pages, compressed and plain graphics blocks, sprites and animations, songs and sounds (tables at file offsets `0x298a0` to `0x29aa8`, check for gaps between them), roulette events, options, saved values and unlocks, boards |
| Dreamcast | `1ST_READ.BIN`, every disc file, five languages | modes, tasks with their update and draw callbacks, pictures, models and motions, sounds, CD tracks, texts, options, save fields, downloads |
| iPad HD 1.0, iPhone 1.0.2, 1.1, 1.1.2 | binaries, `ccrpad` / `ccrphn` / `ccrret` packs | screens, render nodes, picture ids and each place that draws them, animations, songs, sounds, texts, settings, unlocks |
| Android 1.14, 1.15 | `libccrjni.so`, packs, Java code | the same, plus vibration |

Prove that each list is complete: functions reachable from the entry points and callback tables are all visited, and every byte range of the data files is assigned to an item or to a named kind of filler. Functions the decompiler missed count (`local/setup_speed/blscan.py`). The GBA decompile covers only 218 functions: find the rest first.

The mobile versions share code. A row may point to another version's row only when the function or picture was compared and is the same; where they differ, each has its own row.

## 2. Statuses

- `port`: present and behaves the same. Evidence: port code, plus a test or a compared capture. For animations, effects and timing the original's update code was read, or the same frames were compared; the right picture alone is not enough.
- `fixed`: was missing or wrong, now `port`. Name the commit.
- `unused`: the original never shows or plays it. Evidence: no caller, or the condition that can never hold.
- `replaced`: the port does it another way for a stated reason (modem, Game Center, link cable, VMU screens, languages an original lacks).
- `declined`: the owner decided against it. Quote the date.
- `owner`: only the owner can settle it: hardware, a question of taste, new art. One plain question each.
- `missing`, `todo`: still open.

`unused`, `replaced` and `owner` are never a way out of hard work: when the original can show it, the port must too.

GBA scope: everything only the GBA has (screens, help pages, music, sounds, pictures, events, rules, options), offered in both looks from the player's own ROM. A whole GBA look is not part of this; its shared screens are `replaced`. If music or pictures need a choice of where to offer them, use the GBA's own place for them and tell the owner.

## 3. Order

1. GBA list, then Dreamcast, iPad, iPhone, Android. Commit each list before fixing from it.
2. Fix what a player sees or hears first. Known gaps to start with: `docs/next_steps.md` "Inventory"; the GBA's own tunes (`core/battle.hpp` plays Mouse Mania's in place of `0x14`) and its later Help pages (own puzzles, Battle technique, Puzzle technique).
3. Changes that need new files from setup go together, so that players run setup once: raise the setup version, keep saves, make a new Device Pack.
4. After each group: build, all app and setup tests, captures of the changed screens in every look and layout that has them, viewed. Then commit and push.

## 4. Finish

- Every row marked partial or open in `audit.md`, `combine.md`, `online.md` and `next_steps.md` is closed, or listed once as `owner`, or named as accepted pixel residue (goal.md's rule; no new pixel chases).
- Tablet: Mobile battle speed and roulette measured, the new setup messages and progress bar seen, test settings cleared. The owner does all file pickers.
- Setup run from the start for Dreamcast alone, mobile alone, everything; an old install updated with its saves kept.
- A second pass by another route finds nothing new: play every mode headlessly in the recompiled Dreamcast game, the GBA harness and the mobile oracles, log every picture, task, song and sound used, and compare with the lists.
- `docs/content_report.md`: for the owner, in plain words: what was missing, what was added, what is left out and why, open questions. README, HANDOFF, `verification.md`, `next_steps.md` updated.
- A trial Android build passes. **Publishing waits for the owner's approval.**

## Rules

`docs/goal.md` applies: original code before any change, headless only, no new art, no eyeballed numbers, saves never deleted, no AI attribution in commits, never bypass the hook. Do not stop to report; put questions in the checklist as `owner` and go on. A problem that resists for an hour stays `missing` with notes; come back to it after the others.
