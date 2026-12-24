# Online play: where the work stands

Written 2026-12-24 so that the work can go on in a new session. Design and hosting: `docs/hosting.md`. Checks made: `docs/verification.md`, entries of 2026-12-23 and 2026-12-24.

## The owner's goal

Rock-solid, low-latency online play for 2 to 4 players, with servers anyone can run, and a release ready for the owner's approval. Done when each of these is shown by command output or a capture that was looked at:

1. **Netcode**: rollback; moves go directly between players when possible and always through the server, which has the final say. Your own arrow lands within 3 ticks. Simulated 4-player matches at 200 ms ping, 40 ms jitter and 10% loss finish with no desync and no freeze over half a second.
2. **Same battle everywhere**: Windows, Linux, macOS and Android give identical results from the same inputs, checked by a shared test in the online builds. A real desync is detected and shown.
3. **Players**: 2 to 4 people, computers in empty spots, 4P Battle and Team Battle with a choice of sides, up to 3 players on one device. If someone drops, a computer takes over and they can rejoin.
4. **Rules**: the host's rules reach everyone: board, time, speed, wins, mice, handicap, cats, field, CPU and all 13 GBA roulette events. Blindfold hides mice and cats only on the leader's own screen. GBA content needs every player to have the ROM, and the room says so.
5. **Connecting**: host from inside the game, find games on the same Wi-Fi, or type an address. Room passwords. Try to open the host's router port. Clear messages for connection lost, room full, wrong password and different versions.
6. **Servers**: a small separate program for Windows, Linux and macOS that needs no game files, with a hosting guide. It survives malformed packets, floods and faked addresses; rooms and players can be limited.
7. **Interface**: each look uses its original's network art, wording and fonts; positions from the original code or data. Touch, mouse, keyboard and controller. Each screen checked at 1024x768, 1366x768, 1600x900, 2340x1080 and 2560x1440.
8. **Nothing broken**: offline play matches v2026.12.23.1 exactly, except the GBA roulette: the special Mouse Mania's order of holes and its bubble, and Night Time's dark. All tests pass, with new ones for rollback, the server, dropping, rejoining and bad packets.
9. **Real devices**: a full match between the PC and the phone over Wi-Fi, the phone holding 60 fps with headroom during rollbacks, in the separate test app.
10. **Ready**: docs updated, work pushed, online builds pass, RecompLauncher still works, release notes written.

**Ask the owner first** before publishing the release, making new art, changing the router or firewall, running a public server, or using a paid or outside service. Test without windows or sound. Send no input to the phone unless the game is in front. No personal details or IP addresses in the repo or logs. Say plainly what was only simulated.

Added by the owner on 2026-12-24 and built: a filter for offensive names, bans, block, report, and hiding your address.

## Still to do

The owner unplugged the phone again on 2026-12-24 at 13:46. Its test app has commit d778385: everything planned for the phone was done with it (verification.md, last lines). The roulette pictures changed after it ("Special!" bubble, Night Time's dark) and were only seen on the PC.

- Wanted, not required: a look at those two on the phone with a new test build (`adb install -r`). The test app's data has no `gba/special.bin`: run setup again, or copy the file in.
- Repeat before the release if the game's code changes: tests, setup tests, offline comparison, trial package, GitHub builds. Then ask for the owner's approval.
- Never tested: the real internet.
- Afterwards, on the phone: clear the `debug.ccr.norouter` and `debug.ccr.perf` properties; remove `/sdcard/CCRR-test`, `ccr_end.mp4`, `ccr_m1.mp4` and `ccr_m3.mp4` in its Download folder, and `sums.sh`, `s1.txt` to `s3.txt`, `ccr_before.txt` and `l.txt` in `/data/local/tmp` (all made while testing). Then ask the owner about the release app, which is not on the phone; its earlier saves are in `local/online_tools/phone_backup`.

## Decided by the owner (2026-12-24)

The GBA roulette's eight shared events keep the Dreamcast's lengths and speeds; the GBA's own are in `rules_events.md`, "All 13 events against the ROM". Wanted differences from v2026.12.23.1 in offline play, all in the GBA roulette: the special Mouse Mania follows the ROM's order of holes and shows its "Special!" bubble, and Night Time hides mice and cats in the dark.

## Helpers on the owner's PC (`local/online_tools`, not in the repo; run from the project folder)

- `shot.sh` (phone picture), `tap.sh x y` (taps in a 1200-wide picture), `play.sh seconds` (random arrows), `wifi.sh name ticks [delay,jitter,loss]` (a hidden PC copy joins the phone's game; the address is masked), `pair.sh` / `pair2.sh` (two hidden PC copies), `n/c.sh` (captures of the online pages), `v2026.12.23.1/` (the released build, for the offline comparison).
- `back.sh name look-layout away|back`: a guest leaves in the match, and comes back; with `JOIN=find` it picks the game from the nearby games. `CCR_ONLINE` also takes `find,1` and `back,1`.
- `py -3.12 local/perf_continue/content/same.py <released ccr.exe> <new ccr.exe> <folder>` compares 32 offline frames.
- Test switches: `CCR_NET_ADDRESS`, `CCR_NET_TROUBLE=delay,jitter,loss`, `CCR_NET_NO_ROUTER`, `CCR_NET_PAGE`, `CCR_ONLINE`, `CCR_PERF=1`. Never start `ccr.exe` without `CCR_SHOT`, `CCR_BENCH` or `CCR_HEADLESS`: it opens a window.
- Building fails with "Permission denied" while a hidden copy of `ccr.exe` runs. Run only one copy of `input_regression_test` at a time: copies share a temporary folder.
