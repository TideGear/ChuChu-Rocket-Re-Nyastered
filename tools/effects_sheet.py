"""One sheet per effect: the same moment in the Dreamcast look (top row) and the Mobile look (bottom row).

usage: effects_sheet.py <name> <dc ticks> <mobile ticks> -- <mode> [stage] [seed] [-- <mobile mode> [stage] [seed]]
  a second -- gives the Mobile look its own mode (e.g. DC_STAFFROLL for the Dreamcast, CREDITS for Mobile)
  ticks: comma list (270,285,300) or start:end:step (240:400:20); both looks need the same count, at most 8
  other settings are ordinary environment variables, e.g. CCR_ROULETTE_FORCE=6 CCR_KEYS=E CCR_KEY_TICK=60
Writes local/effects/<name>.png. Headless: every frame is a CCR_SHOT run of build/game/ccr.exe.
"""
import os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
W, H, BAR = 480, 360, 16


def ticks(text):
    if ":" in text:
        a, b, step = map(int, text.split(":"))
        return list(range(a, b + 1, step))
    return [int(t) for t in text.split(",")]


def shot(look, tick, mode, folder):
    out = Path(folder) / f"{look}_{tick}.bmp"
    env = dict(os.environ, CCR_PRESENTATION=look, CCR_SHOT=str(out), CCR_TICKS=str(tick))
    run = subprocess.run([str(ROOT / "build/game/ccr.exe"), str(ROOT / "local/cache/assets"), *mode], env=env,
                         stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)
    if run.returncode or not out.is_file():
        raise SystemExit(f"FAIL {look} tick {tick}: exit {run.returncode} {run.stdout[-300:]!r}")
    return Image.open(out).convert("RGB").resize((W, H), Image.LANCZOS)


def main():
    args = sys.argv[1:]
    if "--" not in args or args.index("--") != 3 or len(args) < 5:
        raise SystemExit(__doc__)
    name, mode = args[0], args[4:]
    modes = {"dreamcast": mode, "mobile": mode}
    if "--" in mode:
        cut = mode.index("--")
        modes = {"dreamcast": mode[:cut], "mobile": mode[cut + 1:]}
    rows = [("dreamcast", ticks(args[1])), ("mobile", ticks(args[2]))]
    if len(rows[0][1]) != len(rows[1][1]) or not 1 <= len(rows[0][1]) <= 8:
        raise SystemExit("both looks need the same number of ticks, 1 to 8")
    sheet = Image.new("RGB", (W * len(rows[0][1]), (H + BAR) * 2))
    draw = ImageDraw.Draw(sheet)
    with tempfile.TemporaryDirectory() as folder, ThreadPoolExecutor(4) as pool:
        for r, (look, times) in enumerate(rows):
            images = list(pool.map(lambda t: shot(look, t, modes[look], folder), times))
            for i, (tick, image) in enumerate(zip(times, images)):
                sheet.paste(image, (W * i, (H + BAR) * r + BAR))
                draw.text((W * i + 4, (H + BAR) * r + 2), f"{look} tick {tick}", fill="white")
    out = ROOT / "local/effects" / f"{name}.png"
    out.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(out)
    print(f"PASS {out.relative_to(ROOT).as_posix()}")


if __name__ == "__main__":
    main()
