"""Black box checks for deterministic, safely published recordings."""
from pathlib import Path
import csv
import math
import struct
import subprocess
import sys
import tempfile
import wave

exe = Path(sys.argv[1]).resolve()


def invoke(*args, success=True):
    result = subprocess.run([exe, *args], capture_output=True, timeout=15)
    if (result.returncode == 0) != success or result.returncode < 0:
        raise RuntimeError(f'{args} returned {result.returncode}: {result.stderr!r}')


for messages in (b'advance 200\n', b'sample\n', b'sample\nsample\n', b'sample\nadvance 199\n'):
    result = subprocess.run([exe, '--diagnostic-world'], input=messages, capture_output=True, timeout=5)
    if result.returncode != 1 or len(result.stdout.splitlines()) > 2:
        raise RuntimeError(f'World advanced without a matching echo for {messages!r}')
result = subprocess.run([exe, '--diagnostic-world'], input=b'sample\nadvance 200\nsample\nadvance 328\n',
                        capture_output=True, timeout=5, check=True)
if len(result.stdout.splitlines()) != 5:
    raise RuntimeError('Expected exactly two world advances')


with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    saved = path / 'flight.alb'
    second = path / 'copy.alb'
    invoke('--record', saved)
    invoke('--check', saved)
    data = saved.read_bytes()
    segment = path / 'prefix.alb'
    step = b'STEP 1 5000000\n'
    second_step = b'STEP 2 10000000\n'
    cmd = [exe, '--window-world', saved, segment, '2']
    for msg in (b'', second_step, step+step, step+b'STEP 2 9999999\n', step+second_step, step+b'SAVE\n'):
        result = subprocess.run(cmd, input=msg, capture_output=True, timeout=5)
        if result.returncode != 1 or segment.exists():
            raise RuntimeError(f'Accepted missing or invalid board boundary {msg!r}')
    result = subprocess.run(cmd, input=step+second_step+b'SAVE\n', capture_output=True, timeout=5, check=True)
    if (result.stdout != b'READY 2 5000000\nDONE 1 5000000\nDONE 2 10000000\nSAVED 2\n' or
            segment.read_bytes() != b'\n'.join(data.split(b'\n')[:3])+b'\nEND 2\n'):
        raise RuntimeError('World prefix or completion protocol changed')
    invoke('--record', second)
    if second.read_bytes() != data or data.count(b'\n') != 12002:
        raise RuntimeError('Unexpected flight length or nondeterministic world')
    invoke('--record', saved, '42', success=False)
    if saved.read_bytes() != data:
        raise RuntimeError('Existing tape overwritten')
    link = path / 'symlink'
    link.symlink_to(path / 'absent')
    invoke('--record', link, success=False)
    if link.exists() or not link.is_symlink() or list(path.glob('.albatross-*')):
        raise RuntimeError('Publication left artifacts')
    bad = path / 'corrupt.alb'
    prefix, row, _ = data.split(b'\n', 2)
    for payload in [b'', data[:-1], data[:-20], data+b'\n', data+b'garbage',
                    data.replace(b'200 26061948', b'201 26061948', 1),
                    data.replace(row, row.replace(b'1 14 ', b'1 255 ', 1), 1),
                    data.replace(row, row[:-1]+b'0', 1), prefix+b'\n1 0 7ff8000000000000 0 0 0\n']:
        bad.write_bytes(payload)
        invoke('--check', bad, success=False)
    city = path / 'berlin.alb'
    invoke('--record-berlin', city)
    invoke('--check', city)
    city_data = city.read_bytes()
    city_row = city_data.splitlines()[1]
    if not city_row.startswith(b'1 768 ') or len(city_row.split()) != 32:
        raise RuntimeError('Missing terrain or weather evidence')
    fields = city_row.split()
    fields[-3] = b'0'
    bad.write_bytes(city_data.replace(city_row, b' '.join(fields), 1))
    invoke('--check', bad, success=False)
    bad.write_bytes(city_data.replace(b'1 768 ', b'1 16384 ', 1))
    invoke('--check', bad, success=False)
    ocean = path / 'ocean.alb'
    invoke('--record-ocean', ocean)
    invoke('--check', ocean)
    wind = ocean.read_bytes()
    invoke('--sweep', city, success=False)
    sample = path / 'front-prefix.alb'
    prefix = wind.splitlines()
    sample.write_bytes(b'\n'.join(prefix[:4]+[b'END 3', b'']))
    sweep = subprocess.check_output([exe, '--sweep', sample], timeout=10).splitlines()
    if len(sweep)!=28 or [int(r.split(b',')[1]) for r in sweep[1:10]]!=list(range(-24,25,6)):
        raise RuntimeError('Missing sweep members')
    for suffix in (b' FRONT 0',b' FRONT 99',b' FRONT -6',b' FRONT 6 extra',b' FRONT'):
        bad.write_bytes(sample.read_bytes().replace(prefix[0],prefix[0]+suffix,1))
        invoke('--check', bad, success=False)
    # With no front switch, the header survives timing replay while the
    # shifts have no effect on recorded samples.
    for raw, name in ((data, 'piston'), (city_data, 'terrain')):
        lines = raw.splitlines()
        lines[0] += b' FRONT -12'
        sample.write_bytes(b'\n'.join(lines[:3]+[b'END 2',b'']))
        shifted = path / f'shifted-{name}.alb'
        subprocess.run([exe,'--window-world', sample, shifted,'2'],input=step+second_step+b'SAVE\n',
                       capture_output=True,timeout=5,check=True)
        if sample.read_bytes()!=shifted.read_bytes():
            raise RuntimeError('Board window lost the front shift')
    row = wind.splitlines()[717]
    fields = row.split()
    if fields[:2] != [b'717', b'15104'] or len(fields) != 42:
        raise RuntimeError('Missing nine wind samples or fitted roll')
    for index in (30, 34, 38, 39):
        altered = fields.copy()
        altered[index] = b'0'
        bad.write_bytes(wind.replace(row, b' '.join(altered), 1))
        invoke('--check', bad, success=False)
    electric = path / 'tempest.alb'
    invoke('--record-tempest', electric)
    invoke('--check', electric)
    mic = path / 'mic.wav'
    invoke('--render-mic', electric, '2', mic)
    invoke('--render-mic', electric, '2', mic, success=False)
    for bad_mic in ['0', '6', '100', 'west']:
        invoke('--render-mic', electric, bad_mic, path/'invalid.wav', success=False)
    with wave.open(str(mic), 'rb') as wav:
        if wav.getparams()[:4] != (2, 2, 48000, 60*48000) or any(wav.readframes(40000)):
            raise RuntimeError('Invalid receiver length or premature signal')
        wav.setpos(43*48000)
        if not any(wav.readframes(48000)):
            raise RuntimeError('Silent receiver')
        # An independent DFT of the infield WAV. Look for an electric
        # harmonic before arrival, then a windmilling blade tone after it.
        def magnitude(centre, hz):
            wav.setpos(round(48000*centre)-2400)
            samples = struct.unpack('<9600h',wav.readframes(4800))[::2]
            angle = 2*math.pi*hz/48000
            re = sum(v*math.cos(angle*i) for i,v in enumerate(samples))
            im = sum(v*math.sin(angle*i) for i,v in enumerate(samples))
            return 2*math.hypot(re,im)/(4800*32768)

        before, after = magnitude(45.54,402), magnitude(45.94,402)
        if before < .06 or after > before/10 or magnitude(45.94,53)<.05:
            raise RuntimeError('Missing delayed motor cutoff or windmilling blade tone')
    storm = electric.read_bytes()
    # Run the inverse instrument from PCM, with the original tape absent.
    stations = [path / f'm{i}.wav' for i in range(1, 6)]
    stations[1] = mic
    for i, channel in enumerate(stations, 1):
        if i != 2:
            invoke('--render-mic', electric, str(i), channel)
    electric.unlink()
    def locate():
        result = subprocess.run([exe, '--locate-wav', *stations], cwd=path, capture_output=True,
                                text=True, timeout=15, check=True)
        return {k: float(v) for k, v in next(csv.DictReader(result.stdout.splitlines())).items()}

    estimate = locate()
    if (abs(estimate['emission_s']-44.725) > .0002 or estimate['rms_s'] > .0001 or
            math.dist([estimate[k] for k in ('east_m','north_m','altitude_m')],
                      [181.52226,-261.55633,364.69411]) > .1):
        raise RuntimeError('WAV-only source reconstruction diverged')
    original = mic.read_bytes()
    delay_bytes = 960*4
    mic.write_bytes(original[:44]+bytes(delay_bytes)+original[44:-delay_bytes])
    delayed = locate()
    if (abs(delayed['m2_s']-estimate['m2_s']-.020) > 1e-8 or
            delayed['altitude_m']-estimate['altitude_m'] < 10):
        raise RuntimeError('Infield clock skew failed to propagate')
    for invalid in [original[:-4], original[:44]+bytes(len(original)-44),
                    original[:44]+bytes([1])+original[45:]]:
        mic.write_bytes(invalid)
        invoke('--locate-wav', *stations, success=False)
    mic.write_bytes(original)
    electric.write_bytes(storm)
    header, row, following, _ = storm.split(b'\n', 3)
    fields = row.split()
    if (not header.startswith(b'ALBATROSS-2 ') or b'/E48-reserve-v1 ' not in header
            or fields[:2] != [b'1', b'1792'] or len(fields) != 45):
        raise RuntimeError('Missing storm or battery evidence')
    for index in (30, 33, 38, 42):
        altered = fields.copy()
        altered[index] = b'1'
        bad.write_bytes(storm.replace(row, b' '.join(altered), 1))
        invoke('--check', bad, success=False)
    bad.write_bytes(storm.replace(b'/E48-reserve-v1 ', b'/E48-full-v1 ', 1))
    invoke('--check', bad, success=False)
    short = path / 'storm-prefix.alb'
    subprocess.run([exe, '--window-world', electric, short, '2'], input=step+second_step+b'SAVE\n',
                   capture_output=True, timeout=5, check=True)
    if short.read_bytes() != b'\n'.join([header, row, following, b'END 2', b'']):
        raise RuntimeError('Board window lost the reserve drive')
    starts = ['1','2','3','4','5','6','7','8']
    def iron_csv(*args):
        return subprocess.check_output([exe, '--iron-csv', short, *args], timeout=5)
    report = iron_csv('3', *starts)
    bench = list(csv.DictReader(report.decode().splitlines()))
    if (len(bench) != 16 or [r['injection'] for r in bench] != list('1000000011000000')
            or report != iron_csv(bench[0]['mask'], *(r['begin_tick'] for r in bench[:8]))):
        raise RuntimeError('Iron Bird lost the custom schedule')
    for args in [['256'], ['1','2'], ['1','0',*starts[1:]], ['1',str(2**64-1),*starts[1:]]]:
        invoke('--iron-csv', short, *args, success=False)
    sound, copy = path / 'sound.wav', path / 'copy.wav'
    invoke('--render-audio', short, sound)
    invoke('--render-audio', short, copy)
    invoke('--render-audio', electric, sound, success=False)
    if sound.read_bytes() != copy.read_bytes():
        raise RuntimeError('Audio export changed or overwrote an existing file')
    with wave.open(str(sound), 'rb') as wav:
        if wav.getparams()[:4] != (2, 2, 48000, 480) or not any(wav.readframes(480)):
            raise RuntimeError('Invalid stereo PCM or duration')
    if '--display' in sys.argv:
        raw = subprocess.run([exe, '--render-frames', short], capture_output=True, timeout=15, check=True)
        if len(raw.stdout) != 1440*900*4 or not any(raw.stdout):
            raise RuntimeError('Expected one RGBA frame for the final partial interval')
        screenshot = path / 'view.bmp'
        invoke('--replay', saved, '--snapshot', screenshot)
        if screenshot.read_bytes()[:2] != b'BM':
            raise RuntimeError('Failed to render flight display')
