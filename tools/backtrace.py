"""Reproduce the five-seed PCM experiment and measure the errors after fitting."""
import argparse
import csv
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile


def number(field):
    return struct.unpack('>d', int(field, 16).to_bytes(8, 'big'))[0]


def score(tape, result):
    rows = tape.read_text().splitlines()[1:-1]
    for i, line in enumerate(rows[:-1]):
        row = line.split()
        if (number(row[30]) == 0 and number(row[33]) > 0 and
                number(rows[i+1].split()[33]) == 0):
            break
    else:
        raise ValueError('Reference tape contains no depletion boundary')
    lat, lon, alt = map(number, row[10:13])
    east, north = (lon-13.402)*67810, (lat-52.473)*111320
    truth = [east, north, alt]
    xyz = [result[k] for k in ('east_m', 'north_m', 'altitude_m')]
    return dict(fit=result, recorded_xyz_m=truth, cutoff_tick=int(row[0]),
                error_m=math.dist(xyz, truth), vertical_error_m=xyz[2]-alt,
                time_error_ms=1000*(result['emission_s']-int(row[0])/200))


def measure(app, seed):
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        tape = folder/'source.alb'
        wavs = [folder/f'{i}.wav' for i in range(1, 6)]

        def run(*args):
            return subprocess.check_output([app, *args], cwd=folder, text=True, timeout=30)

        run('--record-tempest', tape, str(seed))
        for i, wav in enumerate(wavs, 1):
            run('--render-mic', tape, str(i), wav)

        def estimate():
            output = run('--locate-wav', *wavs)
            return {k: float(v) for k, v in next(csv.DictReader(output.splitlines())).items()}

        baseline = estimate()
        data = wavs[1].read_bytes()
        shift = 960*4  # 20 ms of stereo, 16-bit, 48 kHz audio
        wavs[1].write_bytes(data[:44]+bytes(shift)+data[44:-shift])
        late = estimate()
        return dict(seed=seed, synchronized=score(tape, baseline), infield_late=score(tape, late))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--app', type=Path, default=Path('build/native/albatross'))
    args = parser.parse_args()
    cases = [measure(args.app.resolve(), seed) for seed in (26061948, 0, 17, 42, 123456)]
    print(json.dumps(cases, indent=2, allow_nan=False))
