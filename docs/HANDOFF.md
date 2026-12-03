# Handoff — Dreamcast Puzzle fidelity

**Keep this file under 9,000 characters.** Status/next steps only; evidence history belongs in `docs/roadmap.md`, coverage in `docs/audit.md` and `docs/checklists/`.

## Current state

- Goal: see `docs/goal.md`; current milestone remains Dreamcast Puzzle end to end. Work code-first, source/decompile-backed, preserve Dreamcast-only setup and user-supplied BIOS rules. Do not claim verification from port-vs-port tests.
- Branch `main` was clean at session start except pre-existing untracked `--help/` and `.vscode/`; leave those alone. User authorized commits and pushes. No AI attribution.
- Puzzle pause seam fixed in `game/app/main.cpp`: pause-board sprites have a transparent final row; dropping that row from both resume-selected and quit-selected board quads prevents filtering from tinting the HUD at non-integer output sizes. At 1920x1080, y=899 now stays `(255,230,156)` across the old dark strip; at 640x480 the original pause layout is unchanged. `puzzle_pause_2500`: full-frame mean 0.783; title, Resume, Quit, cat, R-trigger panel and mice crops all pass at shift (0,0), no off-edge pixels >8. `puzzle_pause_test` passes.
- Build verified with pinned Zig/Ninja (`ccr`). Full suite on `local/cache/assets`: 29 passed, 1 failed at Challenge assertion “drawn mouse facing stays within a right angle of the simulation heading on all 25 Challenge stages”; this remains unresolved and is not attributed to the Puzzle pause-seam fix. Stage 2 tick 367 reaches a 157.5° offset during an active turn; Flycast timing parity is still needed before changing behavior or threshold.

## Next work

1. Continue Puzzle milestone work, prioritizing visible gaps. BIOS-backed `local/cache-bios/assets` launch sweep: 90/90 full frames <=3, HUD/list-box crops pass 90/90, rocket crops pass 527/540. Age -9 has all six dome crops over threshold; rocket 4 ages -8..-2 are overlap-confounded by the arriving mouse crossing its crop. Source callback `0x8c01c26e` and 90-case A/B rule out prelaunch pulse ordering; the source-value 1.088 scale worsens age -9, so no change was kept. Original-loop clear fixtures remain unchanged; see `docs/roadmap.md`.
2. Puzzle placement cue 1 and reject cue 19 are source-identified (`0x8c010668` / `0x8c010618`). Re-ran `dc_se_verify.py` on isolated Dreamcast Options captures (`local/se-cap`): writes match for both and captured-history PCM is sample-exact (cue 1: 11,495 active; cue 19: 33,597). Natural X placement from `p_02390.state`, captured with a locally trace-patched Flycast: voices key on at samples 133864/137209 (frames 182/186), and the trace-driven AICA renderer matches action-minus-control PCM exactly over 133400-150000 (zero error, including recorded pre-action LFO/channel state). Evidence is in `local/aica-puzzle-action`; cue 19 natural dispatch, blocked cue 0, and port-vs-original trigger alignment remain open, so the checklist stays partial.
3. Remaining Puzzle visual residue includes cat texture/filter/pose, selector dome/grid, run/result screens, and P17 scaled seams. Pause seam is fixed; run/result and the two sheets without gutters still need scanning. Compare matched original-loop state/frame; don’t fit by eye.
4. Finish natural Puzzle result/progression/save routes and collect live-play coverage. Challenge and Battle gaps are backlog while Puzzle remains the active milestone unless they block it.

## Evidence and repeatable checks

- Original code: `analysis/decomp/dc_1st/1ST_READ.BIN.c`; pause controller `0x8c01a174` freezes the task pass on Start. Use `tools/shdis.py` for SH-4 listings; original capture protocol and safety cautions are in roadmap/HANDOFF history in Git (roadmap owns evidence).
- Pause render: `CCR_GPU=1 CCR_SIZE=1920x1080 CCR_MODELS=1 CCR_KEYS=p CCR_KEY_TICK=110 CCR_TICKS=310 CCR_GLOBAL_TIME=1626 CCR_SHOT=<bmp> build/game/ccr.exe local/cache/assets puzzle 0`. Also compare 640x480. Flycast reference: `local/dc_ref/pa1/p__02500.bmp`; reference capture data stays local.
- Build: `ZIG_GLOBAL_CACHE_DIR=C:/Dev/ChuChu Rocket/local/tools/windows/zig-cache local/tools/windows/ninja-1.12.1/ninja.exe -j 2 -C build/game-zig ccr input_regression_test` (PowerShell syntax may use `$env:ZIG_GLOBAL_CACHE_DIR`). Focused pause test: `build/game/puzzle_pause_test.exe`; input regression requires the assets path.
- Full tests: `python tools/run_tests.py --assets local/cache/assets`. GPU/timing benchmarks must go through `tools/quiet.ps1`; never keep TAINTED timing results. Headless captures only; never launch Flycast visibly unless requested. Flycast must use a disposable system/BIOS directory to protect persistent saves.
- Fresh Dreamcast-image-only setup and RecompLauncher checks are recorded in `docs/roadmap.md` / `docs/verification.md`; BIOS is optional and user-supplied only.
