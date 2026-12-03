#!/usr/bin/env python3
"""Scan BMP frames from playthrough_test for candidate one-pixel seams.

usage: py -3 tools/playthrough.py <frames-dir> [--min-run 24] [--delta 40]
Candidates need visual inspection; art edges and glyph strokes can match the detector.
Exit 0 when no candidates are found, 1 when candidates exist, 2 on invalid input or scan errors.
"""
import argparse
from pathlib import Path
import struct
import sys

try:
    from .seam_check import find_seams, load
except ImportError:  # direct execution as tools/playthrough.py
    from seam_check import find_seams, load


def main():
    parser = argparse.ArgumentParser(description="Scan saved playthrough BMPs for candidate one-pixel seams.")
    parser.add_argument("frames", type=Path, help="directory of playthrough BMP frames")
    parser.add_argument("--min-run", type=int, default=24)
    parser.add_argument("--delta", type=int, default=40)
    args = parser.parse_args()

    if args.min_run < 1 or args.delta < 0:
        parser.error("--min-run must be positive and --delta must be nonnegative")
    if not args.frames.is_dir():
        parser.error(f"not a directory: {args.frames}")

    frames = sorted(p for p in args.frames.rglob("*") if p.is_file() and p.suffix.lower() == ".bmp")
    if not frames:
        parser.error(f"no BMP frames found in {args.frames}")

    candidates = 0
    errors = 0
    for frame in frames:
        try:
            w, h, bpp, rows = load(str(frame))
            hits = find_seams(w, h, bpp, rows, min_run=args.min_run, delta=args.delta)
        except (OSError, ValueError, IndexError, struct.error) as exc:
            print(f"ERROR {frame}: {exc}", file=sys.stderr)
            errors += 1
            continue
        candidates += len(hits)
        print(f"{len(hits)} candidate(s) in {frame} ({w}x{h})")
        for kind, pos, start, run in hits:
            axis = "x" if kind == "vertical" else "y"
            span = "y" if kind == "vertical" else "x"
            print(f"  {kind} at {axis}={pos}, {span} {start}..{start + run - 1} ({run} px)")

    print(f"Scanned {len(frames)} frame(s): {candidates} candidate seam(s), {errors} error(s). Inspect candidates visually; hits are not confirmed seams.")
    if errors:
        return 2
    return 1 if candidates else 0


if __name__ == "__main__":
    sys.exit(main())
