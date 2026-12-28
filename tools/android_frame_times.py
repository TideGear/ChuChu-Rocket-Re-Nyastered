"""Summarize a single Android game surface, without changing device settings.

Capture overlapping dumps less than 127 refreshes apart into one text file.
For example, in an adb shell, set layer to the game's exact SurfaceView name
from dumpsys SurfaceFlinger --list and run

    for i in $(seq 1 42); do dumpsys SurfaceFlinger --latency "$layer"; sleep 1.4; done

Use the same refresh rate throughout. Capture SDL/APP logs separately if
debug.ccr.perf was enabled. The app's intervals include driver waits and
are distinct from the presentation timestamps in column two.
"""
import argparse
from pathlib import Path
import re
import statistics


def read_frames(lines):
    period = None
    frames = {}
    previous = set()
    batch = set()
    dumps = 0
    for line in [*lines, 'end']:
        fields = line.split()
        if not fields:
            continue
        if len(fields) == 1:
            if dumps and not batch:
                raise ValueError('No completed frames in a sample')
            if previous and not previous.intersection(batch):
                raise ValueError('Samples do not overlap. Poll more frequently.')
            if line == 'end':
                break
            if period and period != int(fields[0]):
                raise ValueError('Refresh period changed')
            period = int(fields[0])
            previous, batch = batch, set()
            dumps += 1
        else:
            requested, presented, ready = map(int, fields)
            if 0 < presented < 2**63 - 1:
                # Incomplete fences can resolve between consecutive dumps.
                frames[presented] = (requested, ready)
                batch.add(presented)
    if not period or len(frames) < 3:
        raise ValueError('Need three or more presentation timestamps')
    return period, frames


def display_intervals(period, frames):
    times = sorted(frames)
    gaps = [b - a for a, b in zip(times, times[1:])]
    late = [b for a, b in zip(times, times[1:]) if b - a >= 1.5 * period]
    skipped = sum(max(0, round(dt / period) - 1) for dt in gaps)
    early = sum(0 < frames[t][1] < t - 1.5 * period for t in late)
    return gaps, len(late), skipped, early


def report(path, log):
    period, frames = read_frames(path.read_text().splitlines())
    gaps, late, skipped, early = display_intervals(period, frames)
    print(f'{path.name}   {1e9 / period:.3f} Hz   {len(gaps)} intervals   '
          f'{sum(gaps) / 1e9:.2f} s   {1e9 / statistics.mean(gaps):.3f} fps')
    print(f'{late} long intervals, approximately {skipped} missed refreshes, '
          f'{early} long intervals with a buffer ready over 1.5 periods before display')
    p = statistics.quantiles(gaps, n=100, method='inclusive')
    print(f'Display intervals (ms)   p50 {p[49]/1e6:.2f}   p95 {p[94]/1e6:.2f}   '
          f'p99 {p[98]/1e6:.2f}   max {max(gaps)/1e6:.2f}')
    if log:
        samples = re.findall(r'perf BATTLE_MATCH fps [\d.]+ .*?cpu avg ([\d.]+) p95 [\d.]+ max ([\d.]+) ms', log.read_text())
        if not samples:
            raise ValueError('No Battle frame summaries in log')
        avg = statistics.mean(float(v) for v, _ in samples)
        peak = max(float(v) for _, v in samples)
        print(f'Battle thread CPU (ms)   {len(samples)} blocks   mean {avg:.2f}   largest {peak:.2f}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dump', type=Path)
    parser.add_argument('--log', type=Path)
    args = parser.parse_args()
    report(args.dump, args.log)
