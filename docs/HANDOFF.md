# Handoff — Dreamcast Puzzle fidelity

**Keep this file under 9,000 characters.** Status/next steps only; evidence history belongs in `docs/roadmap.md`, coverage in `docs/audit.md` and `docs/checklists/`.

## Current state

- Goal: see `docs/goal.md`; current milestone remains Dreamcast Puzzle end to end. Work code-first, source/decompile-backed, preserve Dreamcast-only setup and user-supplied BIOS rules. Do not claim verification from port-vs-port tests.
- Branch `main` was clean at session start except pre-existing untracked `--help/` and `.vscode/`; leave those alone. User authorized commits and pushes. No AI attribution.
- Puzzle pause seam fixed in `game/app/main.cpp`: pause-board sprites have a transparent final row; dropping that row from both resume-selected and quit-selected board quads prevents filtering from tinting the HUD at non-integer output sizes. At 1920x1080, y=899 now stays `(255,230,156)` across the old dark strip; at 640x480 the original pause layout is unchanged. `puzzle_pause_2500`: full-frame mean 0.783; title, Resume, Quit, cat, R-trigger panel and mice crops all pass at shift (0,0), no off-edge pixels >8. `puzzle_pause_test` passes.
- Build verified with pinned Zig/Ninja (`ccr`). Full suite on `local/cache/assets`: 29 passed, 1 failed at the unrelated Challenge assertion “drawn mouse facing stays within a right angle of the simulation heading on all 25 Challenge stages”; investigate separately before claiming full suite.

## Next work

1. Continue the Puzzle milestone, closing visible/code-backed gaps before polishing residue. For launch, 13/540 element crops remain over threshold with BIOS cache: all six rockets at age -9 and rocket 4 ages -8..-2. Do not change clear timing without rerunning the five original-loop clear fixtures (`dc_puzzle_clear_pending.py`). Existing mouse-arrival timing lead and launch crop evidence are in `docs/roadmap.md` (2026-12-02).
2. Puzzle cue 1 waveform is identified by envelope but not sample-exact; compare `dc_se_verify.py --cue 1` against `local/pz-snd/`. Cue 19 reject now matches exactly. Keep audio rows partial until an original-loop waveform comparison.
3. Remaining Puzzle visual residue includes cat texture/filter/pose, selector dome/grid, run/result screens, and P17 scaled seams. Pause seam is fixed; run/result and the two sheets without gutters still need scanning. Compare matched original-loop state/frame; don’t fit by eye.
4. Finish natural Puzzle result/progression/save routes and collect live-play coverage. Challenge and Battle gaps are backlog while Puzzle remains the active milestone unless they block it.

## Evidence and repeatable checks

- Original code: `analysis/decomp/dc_1st/1ST_READ.BIN.c`; pause controller `0x8c01a174` freezes the task pass on Start. Use `tools/shdis.py` for SH-4 listings; original capture protocol and safety cautions are in roadmap/HANDOFF history in Git (roadmap owns evidence).
- Pause render: `CCR_GPU=1 CCR_SIZE=1920x1080 CCR_MODELS=1 CCR_KEYS=p CCR_KEY_TICK=110 CCR_TICKS=310 CCR_GLOBAL_TIME=1626 CCR_SHOT=<bmp> build/game/ccr.exe local/cache/assets puzzle 0`. Also compare 640x480. Flycast reference: `local/dc_ref/pa1/p__02500.bmp`; reference capture data stays local.
- Build: `ZIG_GLOBAL_CACHE_DIR=C:/Dev/ChuChu Rocket/local/tools/windows/zig-cache local/tools/windows/ninja-1.12.1/ninja.exe -j 2 -C build/game-zig ccr input_regression_test` (PowerShell syntax may use `$env:ZIG_GLOBAL_CACHE_DIR`). Focused pause test: `build/game/puzzle_pause_test.exe`; input regression requires the assets path.
- Full tests: `python tools/run_tests.py --assets local/cache/assets`. GPU/timing benchmarks must go through `tools/quiet.ps1`; never keep TAINTED timing results. Headless captures only; never launch Flycast visibly unless requested. Flycast must use a disposable system/BIOS directory to protect persistent saves.
- Fresh Dreamcast-image-only setup and RecompLauncher checks are recorded in `docs/roadmap.md` / `docs/verification.md`; BIOS is optional and user-supplied only.
