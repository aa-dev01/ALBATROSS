"""Recompute the nine-flight demonstration and reject damaged evidence."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from prism import OFFSETS, VIEWER, decode, rebuild, render


def check(condition, message):
    if not condition:
        raise ValueError(message)


def damaged(row):
    rows = [['1', str(offset), '0', '0', '350', '0', '300', '0', '0'] for offset in OFFSETS]
    rows[3] = row
    try:
        decode(iter(rows), 1)
    except ValueError:
        return
    raise ValueError(f'Accepted damaged sample {row}')


valid = ['1', '-6', '0', '0', '350', '0', '300', '0', '0']
damaged(valid[:-1])
for field, value in [(0, '2'), (1, '0'), (2, 'nan'), (3, '1'), (4, 'inf'),
                     (5, '-inf'), (6, '0'), (7, '5'), (8, '2')]:
    row = valid.copy()
    row[field] = value
    damaged(row)

study = rebuild(sys.argv[1])
check((study['peak'], study['first'], study['pair']) == (10753, 509, (2, 8)), 'Landmarks moved')
frames = {f[0]: f for f in study['frames']}
check(sorted(frames) == sorted([1, 509, 10753, *range(10, 12001, 10)]), 'Incomplete replay')
check(frames[10753][1] == 89154 and frames[10753][2][6][-1] == 1322, 'Peak distances changed')
check(render(study) == VIEWER.read_text(), 'Review the flight data or viewer template')
