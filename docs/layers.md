# Draw layers of the Dreamcast original (from real Flycast streams)

Tool: `tools/oracle/dc_layers.py <state> [--list opaque|2d|all]` lists every PowerVR primitive of a `FLY_DUMP` state in submission order with texture word, TSP blend, 1/w depth and screen box. Submission order inside a list is the game's own draw order; depth (1/w, larger = nearer) decides overlap between lists. `dc_match_packets.py` names the 2D textures.

Frames used (all local, never committed): Puzzle `local/star-trace/star02390.state`, Challenge play `local/dc_ref/ch1/p_02500.state`, Challenge pause `cp1`, Team Battle `tb1/t_03600.state`, Battle `hud/live_03100.state`, Team pause `tp1`.

## Findings so far (2026-11-19)

| Element | List / order | Depth 1/w | Blend | Notes |
|---|---|---|---|---|
| Floor quad | opaque, first (0x253e10) | 0.0046 | opaque | one 12 x 9 quad, texture word `080af?f8` (yuka01..06 per mode) |
| Wall pieces | opaque, right after the floor | 0.0046-0.0047 | opaque | texture `080b0?f8`; share the depth buffer with floor, holes, domes and mice |
| Holes, arrow icons | opaque | 0.0046-0.0051 | opaque | Puzzle arrow-stock icon `080b0bf8` sits at z 0.0051 |
| Rocket domes | opaque, after walls | 0.0046 | opaque | see below: two stacked pieces per dome in Challenge and Team Battle |
| Mice, cats | opaque, after domes | 0.0045-0.0048 | opaque | per-mouse pieces (`0804a900`, `0804aa00` in Puzzle; `08073530`/`08073630` in Challenge) |
| Cell corner bracket | 2D list, translucent poly `000adcf8` | 0.0046 | srcA -> 1-srcA | depth-tested at floor depth, so walls (nearer) hide parts of it: fixed in the port 2026-11-19 (App::queueBracket, drawn between floor and walls). On a cell with any of 0xF00 set the Battle bracket uses vertex colour alpha `0xc0` and pulsing grey `0x80 +/- 16` (draw `0x8c0146e6`), ported 2026-11-24. TA capture `local/dc_ref/cursor/move_03130.state` confirms the bracket texture/TSP and packed vertex colours `0xc08f8f8f` / `0xc08d8d8d` at `0x19d34a3` / `0x19d3723`; the current SDL color/alpha modulation matches that mechanism. Full matched-pixel parity remains open.
| Arrow cursor | 2D list, `100ad4f8` | 0.0055 | srcA -> 1-srcA | nearer than everything on the board: always on top |
| HUD sprites | 2D list | 0.005 (panels) to 0.2 (overlays) | mostly srcA -> 1-srcA | the START word is 0.1 |

## Rocket domes: two pieces, two colours

Dome textures are one per player colour: `080ac4f8` (player 1, blue), `080ac8f8`, `080accf8` (red), `080ad0f8`.

* Battle (live_03100): four domes, one piece each, each in its player's colour.
* Team Battle (tb1): eight pieces, two per colour texture: every dome is an upper hemisphere in one team member's colour over a lower hemisphere in the other's (team 1 blue over red, team 2 green/orange).
* Challenge A1 (ch1): the goal dome is `080ac4f8` (blue, y 135-156) over `080accf8` (red, y 152-177).
* Puzzle: a single piece (blue `080ac4f8`) per dome.

Both pieces in the Challenge stream have the same geometry (6 strips, 40 vertices = the 21-vertex, 28-triangle `lid` model, one per colour texture); the port's `drawDcRocketDome` already built a dome from two lid copies (yaw 90 and 270, Battle task 0x8c01b4e0) but both used the same lid. Fixed 2026-11-19: `drawFieldObjects` takes a partner-lid table: Challenge's solo rocket pairs lid 1 (blue) with lid 3 (red), Team Battle pairs 1<->3 and 2<->4, other modes stay single-colour. The Challenge A1 dome now matches Flycast pixel for pixel in a zoomed crop (blue upper, red lower; play frame 1.93 -> 1.82). Challenge's Team Battle stages (types 4 and 5) now use the same two-team pairing; `input_regression_test` checks the solo/team mapping and loaded stage mode, but no new Challenge frame diff was made. Which player's rocket sits where in Team Battle (the Flycast frame has blue/red at top-right and bottom-right, green/orange on the left) is not yet compared; the port's sim assigns its own layout.

## Open in the layer audit

* Port draw order per mode versus these tables: Puzzle, Challenge and Battle brackets fixed; arrows, holes, domes, mice, cat, effects (smoke, flames, hit stars), result banner and pause overlays still to compare mode by mode, including Team Battle and the Puzzle launch and pause states.
* Dome pieces: find the lower-hemisphere model in the object table and the rule that picks the two colours per mode (the Ghidra side: the rocket draw task that submits both pieces).
* The Ghidra decompile only reaches these tasks through indirect calls (`PTR_FUN_...`), so the stream is the reliable source; each fix is checked with `tools/parity.py` heatmaps.

## Team Battle submission order (tb1/t_03600.state, 2026-11-19)

Opaque list: floor (`080af0f8`), wall pieces (`080b08f8`), the centre piece `080a7d58`, the eight dome pieces (4 colour textures x 2 halves), then mice and the cat (`08065030..08065430`), all at 1/w 0.0045-0.0049.
Translucent / 2D list, in order: HUD panels and score plates (z 0.0050-0.0053), then per player the pad cursor (`100ad4f8`, `100ad6f8`, `100ad8f8`, `100adaf8`, z 0.0055) immediately followed by its corner bracket (`000adcf8`, z 0.0046), then the arrow tiles (`080b0ff8`, `080b13f8`, `080b17f8`, z 0.0046), then mouse/cat shadows and small effects.
Consequences checked against the port: the bracket and the arrows share the floor depth, so walls and opaque pieces hide them where nearer, and an arrow draws over a bracket on the same cell (equal depth, later submission); mice and domes (opaque, nearer than the floor plane) hide both. The port's order (floor, queued brackets, walls, arrows, domes and mice sorted by depth, cursor arrow last) matches this except that the port draws arrows over wall tops (arrow tiles are 34 px in 38 px cells, so only a wall post can overlap them; not measured).
