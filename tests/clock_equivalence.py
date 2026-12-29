"""Check the special stalled-clock shortcut against the continuously clocked RTL."""
import json
import argparse
from pathlib import Path
from statistics import median
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def capture(build, mode, commands, full_steps):
    result = subprocess.run([sys.executable, ROOT / 'board/probe.py', '--mode', mode,
                             '--build', build], input=commands, text=True,
                            stdout=subprocess.PIPE, timeout=60, check=True)
    rows = [json.loads(line) for line in result.stdout.splitlines()]
    times = [r['wall_ns'] for r in rows[1:full_steps+1]]
    for row in rows:
        del row['wall_ns']
    if len(rows) != len(commands.splitlines()) + 1:
        raise RuntimeError(f'{mode} returned {len(rows)} replies')
    return rows, dict(board_wall_ns=times, median_board_ns=median(times),
                      pl_seconds_per_board_second=full_steps * 5_000_000 / sum(times))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('--profile', action='store_true', help='measure 20 full steps on each clock')
    args = parser.parse_args()
    full_steps = 20 if args.profile else 3
    end = 50_000_000
    commands = []
    # All low bytes, all button patterns, same-tag non-request, long stall,
    # full 5 ms frames, off-grid frontiers and multiple QEMU sync quanta.
    for i in range(512):
        word = i % 128 | (128 if i % 2 == 0 else 0)
        if i >= 256:
            word ^= 1
        end += 5_000_000_000 if i < full_steps else 1_000_003
        commands.append(f'tick {word} {i % 32} {end}\n')
    commands.append(f'tick {word} 0 {end + 11_000_000_000}\n')
    commands.append(f'tick 255 31 {end + 11_001_000_000}\n')
    (fast, cost), (reference, baseline) = (capture(args.build, mode, ''.join(commands), full_steps)
                                          for mode in ('echo', 'continuous'))
    for i, (a, b) in enumerate(zip(fast, reference, strict=True)):
        if a != b:
            raise RuntimeError(f'Clock disagreement at {i}\n{a}\n{b}')
        if i == 0:
            continue
        if i == len(commands) - 1:
            if a['changes'] or a['sample_ps'] is not None or a['reads'] != fast[i-1]['reads']:
                raise RuntimeError('A held tag must block the next read')
        else:
            _, sw, btn, stop = commands[i - 1].split()
            expected = int(sw) | (int(btn) << 8)
            if (a['sample'] != expected or a['gpio'] != expected or
                    a['time_ps'] != int(stop) or len(a['changes']) != 1):
                raise RuntimeError(f'Incorrect exchange at {i}')
    print(json.dumps(dict(matching_observations=len(fast), full_steps=full_steps,
                          echo=cost, continuous=baseline), indent=2))


if __name__ == '__main__':
    main()
