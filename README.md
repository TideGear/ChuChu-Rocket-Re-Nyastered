# ChuChu Rocket! Re-Nyastered

Start with your own supported copy of ChuChu Rocket! The tested USA Dreamcast CUE/BIN image alone can supply playable assets; no mobile files or BIOS are required. Supported iOS, Android, GBA and Dreamcast Express files provide other assets and content. Use the containing folder in RecompLauncher's Easy Setup, or follow [Windows build and setup](#build-and-setup-windows) from a checkout. Pre-built releases contain the program and setup tools, with no game files: extract one, run `ccr.exe --prepare` with the folder that holds your originals (or let RecompLauncher do it), then start `ccr.exe`. Setup accepts a folder or a selected `.gdi`/`.cue` descriptor; keep every referenced raw track beside it.

**Latest full release:** [v2027.1.1.1 — Computer players at the original's speed](https://github.com/TideGear/ChuChu-Rocket-Re-Nyastered/releases/tag/v2027.1.1.1), a fix on top of [v2027.1.1](https://github.com/TideGear/ChuChu-Rocket-Re-Nyastered/releases/tag/v2027.1.1). Releases are normal versioned builds, not previews or prereleases; known unfinished work is listed in each release's notes.

**This is a fully human-driven, AI-powered reimplementation of SEGA's ChuChu Rocket!** I direct the project and set the standard for accepting changes. AI assists with reverse engineering, implementation, testing and documentation. When a feature is verified against an original release, the documentation shows how the comparison ran and which cases it covered.

### Work-in-progress screenshots

<img src="docs/screenshots/title-wip.png" width="50%" alt="Title screen with the Dreamcast logo and iPad background">

| Puzzle | Battle |
| --- | --- |
| ![Puzzle stage 25, Gang of cats](docs/screenshots/puzzle-wip.png) | ![Battle against three CPU opponents](docs/screenshots/battle-wip.png) |

**This is very much a work in progress.** These are earlier development captures; current builds prefer native Dreamcast presentation when disc assets are available. Menus, visuals, and gameplay continue to change as more of the original releases are reproduced and verified.

> **Unofficial fan project.** This project has no affiliation with SEGA. The artwork shown in the screenshots, along with the original games’ music, stages and marks, belongs to the respective rights holders. Use your own lawfully obtained game files to generate the assets required to play. See [asset handling and release notes](docs/distribution.md).

The project brings together the strongest parts of the Dreamcast, Game Boy Advance, iOS and Android releases in a portable C++ and SDL2 implementation. The current build prefers Dreamcast models and disc UI where implemented, with version-specific presentation and content still being completed. Each [asset and rule source](docs/provenance.md) is documented separately.

[Build and play](#build-and-setup-windows) · [Original files needed by mode](#which-original-files-do-i-need) · [Status and plan](#status-and-plan) · [Verification results](docs/verification.md)

## Status and plan

**Playable now on Windows:** Puzzle with stage select, Battle and Team Battle with local hotseat and CPU opponents, Stage Challenge, Dreamcast startup and Mode Select, Help & Options with a Settings page (display, log detail, controller button remapping, Battle CPU style), Puzzle Edit, and a portable data mode. The full content audit of all five originals (14,007 items) is complete — see [content_report.md](docs/content_report.md), [verification results](docs/verification.md), and [requirement audit](docs/audit.md).

**Online play:** 2 to 4 players over the internet or the same Wi-Fi, in 4P Battle and Team Battle, between Windows, Linux, macOS and Android, with rollback as in fighting games. Host from inside the game or run your own server: [hosting guide](docs/hosting.md).

**Architecture (confirmed December 2026):** Dreamcast modes run on static recompilation of `1ST_READ.BIN` generated on your machine from your disc during setup, while the portable C++ engine handles mobile, GBA, DLC, Puzzle Edit, mixed rule sets, and online play; see [the recompilation plan](docs/recomp.md).

The goal is a faithful Windows, Android arm64 and web reimplementation. Each phase compares the originals’ code, data, and runtime behavior with the port. The roadmap records verified cases and gaps, including alternate routes, rare events, and asset fallbacks.

| Phase | What’s in place | What’s planned |
| --- | --- | --- |
| **A. Original presentation and UI** | Dreamcast & mobile startup, title, Mode Select, Challenge Select, Puzzle Stage Select, Battle setup (including Dreamcast CPU-type pop-up), split-screen viewports, HUDs, pause, 2D Battle/Team result overlays, The Basics, Help, Options, and 3D models/animations. | Remaining optional polish and external/hardware checks documented in [audit](docs/audit.md). |
| **B. Rule parity** | Puzzle movement (2,548 mobile stages), 26/26 free-for-all & Team Battle real-loop parity, Stage Challenge stages 1–25 (including stage 24 seed 3000), and Puzzle Edit rules, `.VMS`/`.VMI` export, and live Flycast VMU acceptance. | None (all core rule sets verified; Dreamcast modem modes 9, 10, 16 deferred). |
| **C. Version differences** | Dreamcast speed, scoring, roulette, SH-4 whole-battle CPU & heat-map parity, GBA 4P/Team whole-ROM lockstep, GBA roulette/cats/handicap/boards/control schemes, and iOS/Android runs. | Only `User's pick` / deferred items in [combine.md](docs/combine.md). |
| **D. Content and options** | Cross-version stage registry, main 100 (DC/Mobile & GBA variants), 2,500 GBA extras, `DEPuzzle`/`PuzzleP`, Unlock All, Chao/Pian costumes, DLC `.VMS` skins (`Cartoony`, `DEChar`, `UFOCow`), GBA Character Edit and stage creation (own Battle, Team Battle, Challenge and Puzzle stages), the GBA home page in Help, and 6 languages. | GBA link-cable trading (deferred). |
| **E. Audio, animation and assets** | Dreamcast CD music repeat/fade/stop lifecycle, 128/128 Dreamcast SFX waveform & dispatch parity, mobile audio fallback, Jump Pack & mobile vibration events, and Dreamcast 3D models in live play. | Physical controller/Jump Pack hardware rumble output check. |
| **F. Platforms and play** | Windows build, Linux x64 / macOS arm64 / macOS x64 CI builds, `android/` Gradle + `SDLActivity` APK wrapper, iOS-ready WebAssembly PWA, 4-player local hotseat, controller remapping, and online play with rollback for 2 to 4 players, with its own server program (`ccr-server`). | On-device Android `arm64-v8a` & iOS Safari PWA live tests; native Linux/macOS desktop checks. |
| **G. Documentation and setup** | Cross-version matrix, asset provenance, original-file requirements, portable Zig build, RecompLauncher packaging (`package-release.ps1` / CI), and end-to-end throwaway setup-to-play verification. | License file selection before open-source distribution. |

See the [roadmap and dated work log](docs/roadmap.md), [verification results](docs/verification.md), [per-version matrix](docs/version_matrix.md) for the evidence behind each row, and the [requirement audit](docs/audit.md) for the current status of every goal requirement and every claim in the version-comparison document.

## Build and setup (Windows)

1. Put your [original game files](#which-original-files-do-i-need) in `Original Game Files` beside `setup.cmd`, then run `setup.cmd` from the checkout. If that folder is absent, setup asks for the path. To specify both paths directly from PowerShell, run `.\setup.cmd -GameFiles 'D:\My Game Files' -Cache 'D:\ChuChuRocketReNyastered'` (or set `-GameFiles` to a selected `.gdi`/`.cue` descriptor with its raw tracks beside it).
2. Setup uses Python 3.10 or later if it can import Pillow. Otherwise it downloads and verifies private copies of Python 3.12.10 and Pillow 12.2.0 and caches them in `local\tools\windows`. Setup extracts into `%APPDATA%\ChuChuRocketReNyastered\assets` by default and writes `manifest.json` and `setup.log` beside `assets`.
3. Setup builds `build\game\ccr.exe`. The first build downloads and verifies portable Zig 0.14.1, CMake 4.0.3, Ninja 1.12.1, SDL2 2.30.9 and `stb_vorbis.c`. It uses the checkout's `local\tools\windows` and `build\game-zig` folders. Visual Studio C++ Build Tools are unnecessary.
4. Launch `build\game\ccr.exe`. Setup reports which modes are playable from the files in your cache. Pass the `assets` folder as the first argument or set `CCR_ASSETS` if you use a custom cache.

If PuzzleP or DEPuzzle still shows numbered labels, rerun setup with the original [Dreamcast puzzle packs](docs/dlc.md) to refresh the stage names and fonts. The game keeps a numbered label when a title cannot be displayed.

Run `build.cmd --target ccr` to rebuild only the game. For an offline build, set `CCR_TOOL_ARCHIVES` to a folder containing `zig.zip`, `cmake.zip`, `ninja.zip`, `SDL2-2.30.9.tar.gz` and `stb_vorbis.c`. For offline extraction without an existing Python and Pillow installation, include `python-3.12.10-embed-amd64.zip` and `pillow-12.2.0-cp312-cp312-win_amd64.whl` too. The pinned URLs and hashes are in the [build script](tools/build-windows.ps1), [Python setup script](tools/setup-python.ps1), and [CMake configuration](game/CMakeLists.txt).

**Optional Dreamcast BIOS font.** The Dreamcast game draws some text (Challenge select times, Puzzle hints) with its console's built-in ROM font, which is not on the disc and is not distributed here. If you place your own 2 MiB Dreamcast BIOS dump (for example `dc_boot.bin`) in the folder you give to setup, extraction reads those glyphs locally to match the original; if you select a `.gdi` or `.cue` directly, place the BIOS beside that descriptor. Without it the port uses a close substitute.

**Saves, settings and logs.** By default saves (`progress.bin`, `challenge.bin`, `options.bin`), `settings.ini` and `logs/` live in the extracted asset folder. For a portable install put an empty `portable.txt` beside `ccr.exe` (or start with `--portable`, or set `CCR_PORTABLE=1`): everything then lives in a `data` folder beside the program. `settings.ini` is created with comments on first start (fullscreen, vsync, scaling filter, window size, log detail); environment variables and launcher options override it. **Importing Dreamcast puzzle packs.** Put `.VMS` puzzle packs (for example `DEPuzzle.VMS` or `PuzzleP.VMS`; a paired `.VMI` is not needed) in the `imports` folder inside the data folder; they appear as the "Imported Packs" set (Tab in stage select). Character packs and damaged files are skipped.

`logs/ccr.log` rotates by size (`ccr.1.log`, `ccr.2.log`, ...) and records sessions and, at `log_level = 2`, every screen change.

**Unlock all.** Options > Settings has an "Unlock All" row (`unlock_all` in `settings.ini`): it opens everything the original games lock: puzzle groups (each opens after all 25 of the one before), Challenge stage 25 (after stages 1-24), the Chao and Pian costumes (after all 25 Challenge stages, and all 25 Mania puzzles), Puzzle, Challenge and Battle in the mobile look (after the Tutorial) and the Game Boy Advance's Download corner (from the fourth visit to Help). It changes no saved progress, so turning it off brings the locks back. The rules of each version are in [docs/unlockables.md](docs/unlockables.md).

**Controller.** In local Battle, press a button on each controller in player order to claim the next available human slot. If a controller disconnects, press a button on a replacement to reclaim the open slot. Button assignments live in `controls.ini` beside `settings.ini`. Hold Back + Start for two seconds to quit with the default bindings.

Runtime options include `CCR_CPU=gba` for GBA-style battle AI (needs the GBA ROM at setup; also the `cpu_style` setting and a row on the Options Settings page), `CCR_LANG=en|fr|de|es|it`, `CCR_HUMANS=1..4` (quick-start launches only; the Battle setup screen chooses players), `CCR_SIZE=3840x2160` and `CCR_FULLSCREEN=1`. Use `CCR_HEADLESS`, `CCR_SHOT` or `CCR_BENCH` for silent runs without a visible window. The C++ tests are CMake targets in `game/`, including `determinism_test`, `battle_full_test`, `cpu_test` and `netplay_test`.

Other platforms: the `android/` Gradle + `SDLActivity` wrapper (`arm64-v8a`) and iOS-ready WebAssembly PWA (`game/web/shell.html`, `manifest.webmanifest`, `sw.js`) are built by `.github/workflows/build.yml`. Android runs on one tested phone (Samsung SM-S938U) and each release has a signed APK; `gradle assembleDebug` makes a test build that installs beside it. iOS Safari remains to be tested on hardware. See the [platform audit](docs/audit.md#f-platforms-controls-play) for verification status.

**Installing from a release (Windows, Linux, macOS).** `setup.cmd` is only for a source checkout; release users do not need it. Download the file for your system from the [releases page](https://github.com/TideGear/ChuChu-Rocket-Re-Nyastered/releases) (`...-windows-x64.zip`, `...-linux-x64.tar.gz`, `...-macos-arm64.tar.gz` or `...-macos-x64.tar.gz`), extract it, then either use RecompLauncher (Easy Setup: pick the **folder** that holds your original files) or run `ccr --prepare "<that folder or .gdi/.cue file>"` once (a selected file uses its containing folder) and start `ccr`. Setup needs Python 3.10+ with Pillow. On Windows it can download both. On Linux and macOS it installs Pillow into a private environment in the data folder when `--download-python` is given (RecompLauncher's "Download Python and Pillow if needed" option, on by default), which needs `python3-venv` (Debian/Ubuntu: `sudo apt install python3 python3-venv`) and internet; or install your distribution's `python3-pil` / `python-pillow` yourself. The data folder is `~/.config/ChuChuRocketReNyastered` (`~/Library/Application Support/...` on macOS); setup writes `setup.log` there. Linux x64 and macOS builds are produced and tested by CI and the Linux build was run on Ubuntu 24.04, but they have had little testing on real desktops, so please report problems with `setup.log`. Disc images: numbered `.bin` tracks with their `.cue`, or `.gdi`/`.cue` descriptors with their referenced raw tracks. CHD input is currently unsupported; see the setup error for accepted alternatives.

**Slow phone or tablet?** Set the game up on a computer, then choose **Device Pack** in Options > Settings (Dreamcast look: Options > Re-Nyastered Settings), or run `ccr --pack <file>`. That writes `ChuChuRocket.ccrpack`, one file of about 500 MB with the finished game data. Copy it to the Android device and choose it with **Use a Pack** on the app's first screen (later: **Add Game Files** in the same settings, or hold the app's icon). Saves and settings are not in the pack, and those on the device stay. The pack holds data from your own game files: keep it to your own devices.

### Which original files do I need?

**Dreamcast image alone is enough to build and play.** The tested USA CUE/BIN image supplies the 100 main puzzles, all 25 Battle boards, Stage Challenge, Dreamcast models, title/menu art, CD music and sound effects. No mobile release, GBA ROM or BIOS is required. Run setup with the folder containing the image tracks or select its `.gdi` or `.cue` descriptor directly; keep every referenced raw track beside the descriptor. A fresh cache is recommended when checking an isolated input combination.

**Mobile files are optional additions.** iPad HD 1.0, iPhone 1.0, 1.0.2, 1.1, iOS 1.1.2, and Android 1.14 or 1.15 supply alternate gameplay art and menus/HUDs, depending on release. With Dreamcast input present, setup retains Dreamcast models and CD audio while preferring supported mobile graphics. A GBA ROM adds puzzles; `DEPuzzle.VMS` adds the 25 Dreamcast Express puzzles. A user-supplied BIOS is optional and only improves a few built-in font glyphs. CHD input is not currently supported.

Put whichever originals you have under `Original Game Files` beside `setup.cmd`, or pass your own folder to setup. Subfolders are optional. Setup searches recursively and accepts loose files or ZIPs, including an enclosing ZIP around a package. Keep the numbered files of each Dreamcast dump together in their own folder or ZIP. Use a fresh cache if you want to test a different file combination in isolation.

| Original | Accepted input | What it adds |
| --- | --- | --- |
| **iOS 1.1 or 1.1.2** | `.ipa` or unpacked `.app`, loose or in a ZIP | Either release supplies Retina gameplay art, the phone layout, mobile audio and both playable modes on its own. |
| **iPad ChuChu Rocket! HD 1.0** | `.ipa` or unpacked `.app`, loose or in a ZIP | Supplies both playable modes, iPad gameplay art, mobile audio, menus, layouts, fonts and startup artwork. |
| **iPhone iOS 1.0 or 1.0.2** | `.ipa` or unpacked `.app`, loose or in a ZIP | Either release supplies phone gameplay art, mobile audio and both playable modes on its own. |
| **Android 1.14 or 1.15** | `.apk` or unpacked APK folder, loose or in a ZIP | Either release supplies phone gameplay art, title and menu art, mobile audio and both playable modes on its own. |
| **Game Boy Advance** | `.gba`, loose or in a ZIP | 2,500 additional puzzles (rerun setup to refresh older exports) and the GBA versions of the 100 main puzzles, including two board variants. Setup uses the GBA main set when available. Tab in stage select cycles available sets. Also its music and sounds, Character Edit and the pretend home page in Help. |
| **Dreamcast** | `.gdi` or separate-file `.cue` plus every referenced raw track, or numbered `.bin` tracks with their `.cue`, loose or in a ZIP | Provides the original 100 main puzzles, 25 Battle boards, stereo CD music and original Dreamcast art. A direct setup/launcher selection can be the `.gdi` or `.cue` file itself; keep a descriptor's referenced tracks beside it. |
| **Dreamcast VMU DLC** | `.VMS` with its optional paired `.VMI`, loose or in a ZIP | `DEPuzzle` and `PuzzleP` add Dreamcast puzzle packs; `Cartoony`, `DEChar`, and `UFOCow` add selectable in-game character skins. |

For Dreamcast, a dump whose track checksums match the **USA multilingual ChuChu Rocket!** entry in [Redump.org](https://redump.org/) and contains **19 raw tracks and one descriptor** is the tested layout. GDI and separate-file CUE descriptors use the referenced raw files and must keep them beside the descriptor (or under a safe relative path). The tested CUE uses raw BINARY audio and MODE1 tracks; other modes/directives/layouts are reported rather than guessed. Selecting the `.gdi` or `.cue` directly in Windows setup is supported. CHD input is currently unsupported; use GDI/CUE with referenced raw tracks or numbered BIN-CUE tracks instead.

### What if I have fewer releases?

- **Phone-only setups** use the available menu and gameplay art. Some HUD panels and effects still require the iPad assets. In Puzzle, use Space or the controller's Start button to run the puzzle.
- **Dreamcast only** supplies the 100 main puzzles, 25 Battle boards, 25 Challenge boards, and original models, textures and music. A fresh Windows build and setup from the USA CUE/BIN tracks produced playable Puzzle, Battle, Team Battle and Challenge headless runs without mobile files. The disc-only interface uses original Mode Select and Challenge selection art. See the [audit](docs/audit.md) for remaining presentation and platform gaps.
- **Game Boy Advance** is an optional add-on. Include your GBA ROM alongside a supported Dreamcast or Mobile game during setup to add GBA content and rules.
- **All four platforms shipped Battle.** The old Dreamcast requirement came from the stage exporter. Setup now recognizes the byte-identical mobile Battle maps. With the GBA ROM at setup, the GBA's 24 Battle boards can be chosen (Battle Boards setting). `CCR_CPU=gba` enables the port's GBA-style AI with any exported Battle boards. Like the GBA's other rules, boards and Character Edit, it needs the GBA ROM at setup. [Stage format notes](docs/stages.md)
- **Missing optional files** reduce the available art, music or stage sets. The mobile Ogg soundtrack plays if Dreamcast CD tracks are absent. In the mobile look, the port uses the iPad assets when available, then the Android phone art. With neither set, it opens a simple Puzzle and Battle menu.

### Dreamcast look or mobile look

Setup works with a Dreamcast image alone, with mobile releases alone, or with both. When both are set up, these settings choose what you see and hear. Each is a row in Options > Settings (on the Dreamcast look, Options > Re-Nyastered Settings), a line in `settings.ini`, and a RecompLauncher setting:

| Setting | Choices | Default |
|---|---|---|
| Look (`presentation`) | `dreamcast`: the disc's startup, Mode Select, Options, Help, HUDs, cursors and pause screens. `mobile`: the iPad/iPhone/Android screens and HUDs. | `auto`: Dreamcast when its files were set up, otherwise mobile. |
| Mobile Layout (`mobile_layout`) | With the mobile look. `phone`: the iPhone's screens, with larger buttons. `tablet`: the iPad's. The phone layout needs iOS 1.1 or 1.1.2; without either, the tablet layout is used. | `auto`: phone on screens under 7 inches, otherwise tablet. |
| Sound (`sound_source`) | `dreamcast`: CD tracks and the original sound effects. `mobile`: the iOS/Android music and effects. `gba`: the GBA game's own music and effects, from your ROM. | `auto`: Dreamcast first; mobile fills any gaps. |
| 3D characters (`models_3d`) | With the mobile look, draws cats, mice, rockets and boards with the Dreamcast 3D models. The Dreamcast look always uses them. | On, when a Dreamcast image was set up. |

If you choose a look whose files were not set up, the game uses the other one and says so in the setting's label.

### Launching a mode directly

The core gameplay exports are automatic. To refresh your cache, rerun setup with all of your originals; it keeps your saves, settings and puzzles. On Android, choose Add Game Files in Options > Settings (Dreamcast look: Options > Re-Nyastered Settings), or hold the app's icon. To launch a specific mode directly, pass the mode after the asset cache path.

```powershell
$assets = Join-Path $env:APPDATA 'ChuChuRocketReNyastered\assets'
.\build\game\ccr.exe "$assets" puzzle
.\build\game\ccr.exe "$assets" battle
.\build\game\ccr.exe "$assets" challenge 4   # Stage Challenge; the stage number is optional
```

In Puzzle and Battle, aim with the mouse and press **WASD** or the **arrow keys** to place an arrow in the hovered cell. Without the mouse (keyboard only), the **arrow keys** move the cursor cell by cell like the Dreamcast D-pad and **WASD** place an arrow on the cursor's cell, **Q** or **Backspace** removes the newest arrow (the Dreamcast Cancel); this works in Puzzle, Stage Challenge and player 1 of Battle. Mouse dragging also places arrows. On a controller, move with the left stick or D-pad and use the four face buttons in their directional positions, as on Dreamcast (rebind them in `controls.ini` or Options > Settings).

The default launch plays the iPad startup logos when available. Pass `title` to skip the logos. If you supply a Dreamcast disc, setup also exports its title logo and Start prompt for the desktop build.

When setup exports a Dreamcast model pack, the 3D characters and board art are on by default. With the mobile look you can turn them off in Options > Settings or set `models_3d = false` in `settings.ini`.

The [presentation audit](docs/presentation_audit.md) tracks missing startup screens, effects, and animation. Dreamcast-only setup supplies the live board models, character meshes, and disc UI sheets. The [Dreamcast rendering notes](docs/dreamcast_models.md) document the Flycast comparisons and remaining gaps.

## Where each asset and rule comes from
[docs/provenance.md](docs/provenance.md) lists, per asset class and per piece, the version used and the measurements behind the choice (music: Dreamcast CD audio; title logo: Dreamcast; backgrounds and sprites: iPad HD pack; strings: Android resources; rules: each version's own code). [docs/version_matrix.md](docs/version_matrix.md) compares every subsystem across all versions.

## Layout
- `game/` C++ code: portable simulation core (`core/`), the SDL2 app (`app/`), tests (`tests/`), web shell (`web/`)
- `tools/` extractors, the stage registry, and the development-time verification oracles (`tools/oracle/`: your own copies of the original code run in emulators; nothing from them is distributed)
- `docs/` rules specification, verification results, version comparisons, provenance, UI art notes, known gaps
