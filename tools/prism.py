"""Rebuild the portable Prism viewer from a fresh nine-flight JSBSim sweep."""
import argparse
import csv
from itertools import combinations
import json
from math import dist, isfinite
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
VIEWER = ROOT/'docs/evidence/prism.html'
OFFSETS = range(-24, 25, 6)
PAIRS = list(combinations(range(9), 2))
HEADER = 'tick,offset_m,east_m,north_m,altitude_m,bank_deg,clearance_m,gap_to_reference_m,spread_m'


def decode(reader, tick):
    positions, gaps, spread = [], [], []
    for offset in OFFSETS:
        row = next(reader, [])
        if len(row) != 9 or row[:2] != [str(tick), str(offset)]:
            raise ValueError(f'Expected tick {tick}, front {offset:+} m')
        east, north, alt, bank, clearance, gap, width = map(float, row[2:])
        if not all(map(isfinite, (east, north, alt, bank, clearance, gap, width))) or clearance < 1:
            raise ValueError(f'Invalid flight at tick {tick}')
        positions.append((east, north, alt, bank))
        gaps.append(gap)
        spread.append(width)

    # Rebuild all 36 distances from local coordinates. The CSV prints 12
    # significant digits, so allow a small rounding error in metres.
    xyz = [p[:3] for p in positions]
    width, pair = max((dist(xyz[a], xyz[b]), (a, b)) for a, b in PAIRS)
    if any(abs(s-width) > 1e-7 for s in spread) or any(
            abs(dist(p, xyz[4])-g) > 1e-7 for p, g in zip(xyz, gaps)):
        raise ValueError(f'Distance mismatch at tick {tick}')
    # Keep millimetre positions, hundredths of a degree and millimetre gaps.
    points = [[round(v*1000) for v in p[:3]] + [round(p[3]*100), round(g*1000)]
              for p, g in zip(positions, gaps)]
    return [tick, round(width*1000), points, pair], width, pair, gaps[8]


def collect(stream):
    reader = csv.reader(stream)
    if next(reader, []) != HEADER.split(','):
        raise ValueError('Unexpected sweep header')
    frames = {}
    peak = first = None
    maximum = -1
    for tick in range(1, 12001):
        frame, width, pair, gap = decode(reader, tick)
        if tick == 1 or tick % 10 == 0:
            frames[tick] = frame
        if gap >= 1 and first is None:
            first = frame
        if width > maximum:
            maximum, peak, endpoints = width, frame, pair
    if next(reader, None) is not None or first is None:
        raise ValueError('Unexpected flight length or missing 1 m crossing')
    frames[peak[0]] = peak
    frames[first[0]] = first
    return dict(peak=peak[0], first=first[0], pair=endpoints, frames=sorted(frames.values()))


def render(data):
    template = Path(__file__).with_suffix('.html').read_text()
    events = {k: data[k] for k in ('peak', 'first', 'pair')}
    # One line per sample keeps the generated file diffable.
    rows = ',\n'.join(json.dumps(f, separators=(',', ':'), allow_nan=False)
                      for f in data['frames'])
    return template.replace('/*EVENTS*/', json.dumps(events)).replace('/*FLIGHTS*/', rows)


def rebuild(exe):
    with tempfile.TemporaryDirectory() as work:
        tape = Path(work)/'ocean.alb'
        subprocess.run([exe, '--record-ocean', tape], check=True, timeout=90)
        with tempfile.TemporaryFile(mode='w+') as stream:
            subprocess.run([exe, '--sweep', tape], stdout=stream, check=True, timeout=180)
            stream.seek(0)
            return collect(stream)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', type=Path, default=ROOT/'build/cloud/albatross')
    parser.add_argument('--output', type=Path, help='Create a new file instead of verifying the archive')
    args = parser.parse_args()
    data = rebuild(args.exe)
    html = render(data)
    if args.output:
        with args.output.open('x') as out:
            out.write(html)
    elif html != VIEWER.read_text():
        raise SystemExit('Prism viewer changed. Review the new sweep before updating evidence.')
    a, b = [OFFSETS[i] for i in data['pair']]
    width = next(f[1] for f in data['frames'] if f[0] == data['peak'])
    print('108,000 positions · 432,000 pair distances checked')
    print(f"Peak at tick {data['peak']} · {data['peak']/200:.3f} s · {width/1000:.3f} m · {a:+} m to {b:+} m")
