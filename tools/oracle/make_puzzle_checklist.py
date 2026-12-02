import os
rows = []
def R(i, k, what, st, ev): rows.append((i, k, what, st, ev))

R('P01','screen','Puzzle stage select (Normal 01 selected), board preview','partial','parity puzzle_select_2050: full frame 1.54; preview crop 2.66 and six dome crops 1.22-3.08 fail the element bar (dome/texture residue), 0 off-edge >8')
R('P02','screen','Placing phase: HUD, arrows, cursor, Available panels','partial','8 parity cases full frame 0.95-1.96; element crops, cat shading and label/model edge sampling open')
R('P03','screen','Run (Start) and Dash','partial','puzzle01_run_2450 1.01, puzzle01_dash_2450 1.28 full frame; Dash cue and 2-pass loop traced')
R('P04','screen','Pause menu: overlay, Resume/Quit selection, accept routes','partial','puzzle_pause_2500 full frame 1.03 after fixes; A/Start only, B/Y ignored (0x8c01a364); 8 original-loop input fixtures pass')
R('P04a','animation','Pause entry (overlay appearing: mascot circle, PAUSED, RESUME/QUIT)','verified','Flycast local/pause-entry-20261201 (flyhost from the unpaused placing state dc_ref/pz/p_02390.state, Start@5-7): pause byte at RAM 6, menu state 0x8c01a308 from 7, counter 0x1af168 = 2/4/6, overlay first visible at shot 8, none before. The port showed it two passes early; now it draws from the fourth pass after the press. Parity cases puzzle_pause_entry_8/9/14/34: full frame 1.06, all six element crops mean 0.39-0.68, shift (0,0), 0 off-edge >8; regression test covers the timing')
R('P04b','animation','Pause exit (overlay leaving)','verified','Flycast local/pause-exit-20261201 (flyhost from pa1/p_02500.state, Start at 30-32): paused flag 1 at frame 30, 0 at 31, and the overlay is absent from frame 31 on, so there is no exit animation; port resume shows no overlay on the next frame (ticks 331, 332, 336). Qualitative frame comparison, no pixel metric because the board phase differs; recorded 2026-12-01')
R('P05','screen','Failure: focus ring, freeze, 120-frame hold, restore','partial','hard05_fail 2780/2840 full frame 1.12/1.14; ring ported from 0x8c02c600; natural cat-hole and mouse-hole paths regression-tested')
R('P06','screen','Clear: arrival, rocket launch, result banner','partial','91/91 launch ages full frame <=3; element survey 2026-12-02: hud_left passes 90/90 (sky clock fixed), rocket_1..6 fail 24-41 of 91 ages (launched-body light ramp is a fit, cause untraced), list_box needs a BIOS cache')
R('P07','screen','Result screen (Next/Back, Save Completed)','partial','1.37 full frame; Save Completed notice element passes (0.145); banner, HUD and rocket elements open')
R('P08','screen','Save and unlock lifecycle (pending 1/0/-1/-2, group clear, stage-25 gate)','partial','17 original-loop fixtures (arrival, clear mask, routes); natural clears of non-Normal-01 stages and persistence on a real VMU open')
R('P09','screen','Replay and staff-roll routing after stage 25','partial','12 original-scheduler fixtures; final-stage natural clear and roll text pixels open')
R('P10','screen','Hint text (BIOS font)','verified','0 differing pixels vs Flycast (needs a user BIOS; the no-BIOS substitute is documented as not exact)')
R('P11','screen','Puzzle stage titles and Japanese titles (Shift-JIS)','partial','ASCII fallback verified headlessly; Japanese glyph parity needs the BIOS font')
R('P12','screen','Hard, Special and Mania groups and the stage sets','partial','parity cases for Hard 01/05, Special 01, Mania 01 under the full-frame bar; element bar open')
R('P13','screen','Costumes (Chao, Pian) in Puzzle','partial','puzzle01_chao 1.15, puzzle01_pian 1.24 full frame; per-element costume parity open')
R('P14','input','Keyboard and mouse in the Dreamcast look (cursor, place, drag, pause, results)','partial','arrow keys move the cursor, WASD place, Q/Backspace/L trigger/Cancel click remove the newest arrow (original 0x8c02bce0 -> 0x8c010b38, L2 confirmed in Flycast), mouse drag and click place: regression-tested; not watched in play')
R('P15','input','Dreamcast pad: D-pad/stick cursor, A/B/X/Y place, Start pause, triggers Go/Cancel','partial','cursor task 0x8c014220 ported; moving-controller parity vs Flycast open')
R('P16','perf','Frame pacing at 60 Hz (1080p and above)','partial','13 ms CPU draw at 1080p in the port benchmark (168 ms at the start); not measured on the user machine; adaptive scale tested as a function only')
R('P17','visual','Texture seams at scaled output','partial','atlas gutters on all but two sheets; seam_check candidates viewed on Challenge Select and Puzzle select are art; the short unviewed ones remain')

T = [
 ('0x8c010494','placed arrows','partial','ported; half-width flag is Battle only and unchecked'),
 ('0x8c0113f0','cat (walk, pose, light)','partial','walk and pose ported; cat shading open'),
 ('0x8c014054','cursor trail task','partial','24-tick trail traced (0x8c014100); matched crops open'),
 ('0x8c0145ee','cursor pointer and bracket','partial','ported; pulse tied to task passes'),
 ('0x8c0191d4','eaten-mouse ghost','partial','ported (shared ghost)'),
 ('0x8c019880','mouse run and entry','partial','run and entry ported; hole fall is its own row'),
 ('0x8c01b8a0','rocket launch body, lid, flame','partial','91/91 launch ages full-frame; body light 0.3 + diffuse x t fixed and ramp 1-1.63 over ages 6-33 fitted to the Flycast TA stream; lid light formula verified; remaining crops open'),
 ('0x8c01c26e','parked dome','partial','age -1 crops 0.30-0.43 shift (0,0) pass at that age only; other ages open'),
 ('0x8c01c380','dome pulse decay plus add 0x8c01cbc8','partial','source and Flycast RAM (dome2 232/262) match; regression test; not watched in play'),
 ('0x8c01cbfa','launch smoke puff','partial','ported (smokeBirths)'),
 ('0x8c01f272','background sky','partial','ported; pause phase open'),
 ('0x8c02b73a','Puzzle screen task (HUD texture lists)','partial','HUD ported; contents unchecked'),
 ('0x8c02c4e0','failure focus ring','partial','ported 2026-11-25; crops open'),
 ('0x8c02ccc0','Save Completed banner','partial','notice element passes; surrounding result elements open'),
 ('0x8c01ac72','15-pass sprite effect (update 0x8c01ac72 counts +44 to 15 then deletes; draw 0x8c01ac88 calls the sprite routine 0x8c0e4268)','open','created by 0x8c01acec from 0x8c01a7c0, whose only static callers are Battle congratulations code (0x8c028360, 0x8c0286b0, 0x8c058ff2, 0x8c059350); probably not Puzzle, unconfirmed. Corrects an earlier wrong reading as the pause overlay (a caller search through an incomplete function list)'),
 ('0x8c01c140','task created 4 times by 0x8c01c77e (shares draw 0x8c01b97a with the launch lid)','open','creator has no static caller (reached through a table); trigger and mode unknown Flycast 2026-12-02: no task with this callback in RAM dumps every 3 frames through mouse entry, rocket launch and smoke (frames 1500-1659, where the mouse, lid, body and smoke tasks are all seen) nor through the clear banner and the Next/Stage-select leave paths, so it is not created by a plain Puzzle clear'),
 ('0x8c01c258','task created 4 times by 0x8c01c77e (draw 0x8c01b97a)','open','same creator as 0x8c01c140; trigger and mode unknown Flycast 2026-12-02: no task with this callback in RAM dumps every 3 frames through mouse entry, rocket launch and smoke (frames 1500-1659, where the mouse, lid, body and smoke tasks are all seen) nor through the clear banner and the Next/Stage-select leave paths, so it is not created by a plain Puzzle clear'),
 ('0x8c01d280','task created by 0x8c01d3a0 (draw 0x8c01d340)','open','creator has no static caller; cues 10-12 sit in this family; trigger unknown Flycast 2026-12-02: no task with this callback in RAM dumps every 3 frames through mouse entry, rocket launch and smoke (frames 1500-1659, where the mouse, lid, body and smoke tasks are all seen) nor through the clear banner and the Next/Stage-select leave paths, so it is not created by a plain Puzzle clear'),
 ('0x8c02c9e0','Puzzle stage intro banner: big "Stage NN" with the group plate above and the stage-name plate below (created by 0x8c02cb36)','partial','PORTED 2026-12-02 from the raw TA stream (Flycast Normal 02 after Next, frames 2423-2541 = 119 frames, static quads): plate (255.3, 69) 358.4 x 64, group label (282, 75), banner = left 254 texels of the 512 x 64 sheet at 1.5 x (161, 155.5), digits 96 x 96 at x 443.5 / 503.5, name plate (229, 329) with the title text at (249, 338); the HUD stage label, digits and group plate wait until pass 120, Go is ignored meanwhile. Parity puzzle_intro_2490 / 2520: full frame 1.10 / 1.21, banner 0.84 pass, digits 0.61 pass, name plate 0.77 pass (BIOS cache); top plate 1.01-1.24 just over the element bar. Stage select entry checked 2026-12-02 (Flycast: A at the result banner, then B on Stage 01): the same static banner from the first frame (shot 2570) to about frame 2680 = 120 passes, name plate `Where to go?`; no entry animation. Input during the intro (Flycast, X at frame 2440 on Normal 02 after Next): the arrow count stays 0 at 2446, 2455, 2500 and 2560 (also after the intro), and no cursor is drawn until it ends; the port now ignores placement and hides the cursor while the intro runs (putAt, showCursor). Cursor movement during the intro: LEFT at frame 2450 leaves the whole RAM data region identical at 2560, so the port ignores direction input then too. Open: sky and cue timing'),
 ('0x8c0125a4','audio-level fade task (created by 0x8c01247c; its body 0x8c0125ae ends by requesting music 127 at 0x8c012656)','not-in-mode','linked 2026-12-02: the creator 0x8c01247c is called through pointers from 0x8c01dca2, 0x8c01dd42, 0x8c0278cc, 0x8c028066 and 0x8c057f20 (final win, documented in HANDOFF); which of them runs in Puzzle (the 0x8c01d280 family at 0x8c01dca2/0x8c01dd42 is the candidate) is not traced; Flycast Normal 01 run to the result banner (RAM dumps at frames 1540-2400, mode 15 throughout, banner Stage 01 CLEARED at 2400) never holds a task with callback 0x8c0125a4, so it is not created by a plain clear (Flycast 2026-12-02: also absent 5-50 frames after Next (A) and after Stage select (B) at the result banner, where the fade lasts up to 120 ticks; the creators 0x8c0278cc / 0x8c028066 / 0x8c057f20 are Battle and final-win paths)'),
 ('0x8c01322e','task creator in the Puzzle reach, owner unidentified','open','static reach only Flycast 2026-12-02: no task with this callback in RAM dumps every 3 frames through mouse entry, rocket launch and smoke (frames 1500-1659, where the mouse, lid, body and smoke tasks are all seen) nor through the clear banner and the Next/Stage-select leave paths, so it is not created by a plain Puzzle clear'),
 ('0x8c013e5e','Battle player tag','not-in-mode','Battle and Team only (constructor 0x8c013e20)'),
 ('0x8c056ba4','phrase/result task family (0x8c056xxx to 0x8c057xxx)','open','statically reachable; Battle result and phrase tasks, confirm absent from Puzzle Flycast 2026-12-02: no task with this callback in RAM dumps every 3 frames through mouse entry, rocket launch and smoke (frames 1500-1659, where the mouse, lid, body and smoke tasks are all seen) nor through the clear banner and the Next/Stage-select leave paths, so it is not created by a plain Puzzle clear'),
]
for a, w, st, ev in T: R('T' + a[2:], 'task', a + ' ' + w, st, ev)
R('T-hole','animation','Mouse hole fall (state 0x8c01952e: spin +0x1000, scale -0.00667 per pass, pose frozen)','verified','verified 2026-11-25 vs Flycast local/hole RAM; crop parity recorded in the audit')
R('T-entry','animation','Mouse rocket entry (state 0x8c0195d4, held pose, shrink)','partial','source-traced, pose and scale ported; Puzzle clear frames measured; a dedicated Flycast entry crop is open')

S = [
 ('S-music13','music 13 on the Puzzle screen (0x8c02b9d8)','partial','track selected at tick 0 in the real pump; Flycast WAV loop and fade comparison open'),
 ('S-cue2','cue 2 run start and pause accept (0x8c02bd04, 0x8c01a36a)','partial','requested at the traced boundary; audio vs Flycast open'),
 ('S-cue21-28','cues 21 and 28: all mice in, each launch (0x8c02bd5c, 0x8c01bd52)','partial','requested; timing vs Flycast WAV open'),
 ('S-cue4','cue 4 pause (0x8c01a262)','partial','requested on the press; audio open'),
 ('S-cue0','cue 0 pause-menu move (0x8c01a32c, 0x8c01a34c)','partial','one per press, wraps'),
 ('S-cue6','cue 6 mouse arrival (0x8c019678), 5-request cap per frame','partial','Flycast burst at 223 matches; cap regression-tested'),
 ('S-cue7','cue 7 cat enters a rocket (0x8c011532)','partial','added 2026-11-25; puzzle_audio_test'),
 ('S-cue27','cue 27 failure (0x8c02be24)','partial','queued on the detection tick; audio timing open'),
 ('S-cue1-19','cues 1 and 19 arrow place and reject (0x8c010668, 0x8c010618)','partial','requested; audio open'),
 ('S-cue3','cue 3 Cancel pops the newest arrow (0x8c010b72 via 0x8c02bd14; 0x8c010722 is Battle game type 3 only)','partial','traced 2026-12-02 from the Puzzle screen task: L trigger or button 0x1 in the placing phase; ported (Q/Backspace, L, left trigger, Cancel click) with a regression test; audio vs Flycast and pad-bit mapping unverified'),
 ('S-cue10-12','cues 10, 11, 12 (0x8c01d7aa, 0x8c01d85c, 0x8c01d932, 0x8c01d1c4)','open','task 0x8c01d280 family never seen live'),
 ('S-cue8','cue 8 arrival of a mouse whose task +8 is 1','not-in-mode','Puzzle mice read 0 (hd5, tip2, puzzle-clear)'),
 ('S-cue22','cue 22 (0x8c056ab4)','not-in-mode','Battle phrase task family'),
 ('S-music127','music request 127 (0x8c012656, end of the fade task 0x8c0125a4)','not-in-mode','same task as row T0x8c0125a4: the Puzzle trigger (0x8c01dca2/0x8c01dd42 path) is not traced; not created during a Flycast Normal 01 run through launch and the result banner (dumps 1540-2400), so a plain clear does not request it; also absent after Next and Stage select (2026-12-02)'),
 ('S-voices','SFX voice rendering of all 128 CHU2_SE cues','verified','sample-exact vs isolated Flycast capture for 128/128 cues (not Puzzle-specific)'),
]
for i, w, st, ev in S: R(i, 'sound', w, st, ev)

out = ['# Dreamcast Puzzle checklist (current milestone, generated 2026-12-01)', '',
 'Done = every row is verified, accepted, untestable or not-in-mode, each with its reason (goal.md). Rows come from the code inventory (`tools/oracle/mode_inventory.py --json`, mode 15 reach: 32 task callbacks, 17 distinct SE cues, 2 music requests) plus the screens and phases of Puzzle play. Static reach is an upper bound: a row stays open until it is traced or exercised. Statuses: verified (within the parity bar, evidence named), accepted (residue with a named cause), partial, open, untestable, not-in-mode. `py -3.12 tools/audit_totals.py` prints the totals.', '',
 '| id | kind | what | status | evidence |', '|---|---|---|---|---|']
for r in rows: out.append('| ' + ' | '.join(x.replace('|', '/') for x in r) + ' |')
root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
os.makedirs(os.path.join(root, 'docs', 'checklists'), exist_ok=True)
open(os.path.join(root, 'docs', 'checklists', 'dc_puzzle.md'), 'w', encoding='utf-8', newline='\n').write('\n'.join(out) + '\n')
print(len(rows))
