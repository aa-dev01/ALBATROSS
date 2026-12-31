"""One real I2C device timer, three simultaneous discrete edges and an IMU conversion."""
from pathlib import Path
import subprocess
import sys

build, lab = map(Path, sys.argv[1:])
board = build/'board'
cmd = [board/'tern-rig', lab/'vzlab_spi_native.so', board/'libtern-imu.so',
       lab/'vzlab_i2c_native.so', board/'libtern-pressure.so', 'shared-boundary']
frames = ['1 0'] + [f'{i} 16 -26 -233 -79 260 10 -2220' for i in range(2, 2001)]
end = 2_000_000_000  # ns, exactly 400 grants
# Synthetic line stress, not a decoded GNSS message or physical tachometer waveform.
edges = [(end-1, 1, 1), (end, 0, 0), (end, 1, 0), (end, 4, 1),
         (end+1, 0, 1), (end+1_500_000, 4, 0)]
events = [f'{ns} {pin} {level}' for ns, pin, level in edges]
run = subprocess.run(cmd, input='\n'.join(frames+events)+'\n', text=True,
                     capture_output=True, timeout=160)
if run.returncode:
    raise RuntimeError(run.stderr)
lines = run.stdout.splitlines()
diag = [s for s in run.stderr.splitlines() if s.startswith(('HOLD ', 'DRAIN ', 'SPI '))]
if diag != [f'HOLD ps={end*1000} seen=1 due={end*1000}',
            f'DRAIN ps={end*1000} seen=4',
            'SPI bursts=2000 min_ps=70000 max_ps=70000']:
    raise ValueError(f'Unexpected grant or CS hold evidence {diag}')
pins = [f'{ns*1000},pin{pin},{level}' for ns, pin, level in edges]
if [s for s in lines if ',pin' in s] != pins:
    raise ValueError('Missing, duplicate or reordered edges')
# No cross-stream ordering assumption inside a SystemC delta. Check that
# the timestamp belongs to the new grant and the held bus actually releases.
before, after = [next(i for i, s in enumerate(lines) if s.startswith(f'SPI {n} '))
                 for n in (399, 400)]
release = f'{end*1000},wire,3'
if (not lines[before].startswith(f'SPI 399 {end*1000} ') or
        not lines[after].startswith(f'SPI 400 {(end+5_000_000)*1000} {end*1000},drdy,1;') or
        lines.index(pins[0]) >= before or lines.count(release) != 1 or
        not all(before < lines.index(row) < after for row in pins[1:]+[release])):
    raise ValueError('Boundary ownership changed')
print(*diag, sep='\n')
