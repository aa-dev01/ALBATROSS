#!/usr/bin/env python3
"""Approved Level 0 gate. No adjustable thresholds. Linux, local processes only."""
from contextlib import ExitStack
from pathlib import Path
import argparse
import hashlib
import json
import math
import os
import re
import select
import struct
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
COUNT = 12_000
HZ = 200
PERIOD_PS = 10**12 // HZ
P99_NS = 5_000_000
CLOCK = time.monotonic_ns
MAX_REPLY = 65_536


class Link:
    def __init__(self, stack, command, log):
        self.p = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=log, bufsize=0)
        stack.callback(self.close)
        os.set_blocking(self.p.stdin.fileno(), False)
        os.set_blocking(self.p.stdout.fileno(), False)

    def receive(self, command=None, timeout=15):
        deadline = time.monotonic() + timeout
        if command is not None:
            msg = (command + '\n').encode('ascii')
            # One request outstanding, always much smaller than PIPE_BUF.
            if self.p.stdin.write(msg) != len(msg):
                raise RuntimeError("peer did not accept the request")
        # A readable fd may have only a partial line. Never block in readline()
        # or restart the deadline when a peer trickles out another byte.
        reply = bytearray()
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0 or not select.select([self.p.stdout], [], [], remaining)[0]:
                raise TimeoutError("peer timeout")
            chunk = os.read(self.p.stdout.fileno(), MAX_REPLY)
            if not chunk:
                raise RuntimeError("peer disconnected or truncated reply")
            reply.extend(chunk)
            if len(reply) > MAX_REPLY:
                raise RuntimeError("oversized peer reply")
            if b'\n' in chunk:
                if not reply.endswith(b'\n') or reply.count(b'\n') != 1:
                    raise RuntimeError("unsolicited extra peer reply")
                return reply[:-1].decode('ascii')

    def close(self):
        try:
            self.p.stdin.close()
        except BrokenPipeError:
            pass
        try:
            self.p.wait(timeout=1)
        except subprocess.TimeoutExpired:
            self.p.terminate()
            try:
                self.p.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait()
        self.p.stdout.close()


    def finish(self):
        self.p.stdin.close()
        if self.p.wait(timeout=10) != 0:
            raise RuntimeError('peer failed at shutdown')
        if os.read(self.p.stdout.fileno(), MAX_REPLY):
            raise RuntimeError('unsolicited trailing reply')


def counters(row):
    for key in ('time_ps', 'start_ps', 'gpio', 'reads', 'writes', 'transactions', 'wall_ns',
                'switches', 'buttons'):
        if type(row[key]) is not int or row[key] < 0:
            raise ValueError(f'invalid board counter {key}')


def validate(row, prev, token, buttons):
    counters(row)
    if row['op'] != 'tick' or row['start_ps'] != prev['time_ps']:
        raise ValueError('out-of-order board reply')
    if row['time_ps'] != prev['time_ps'] + PERIOD_PS:
        raise ValueError('board clock did not reach requested frontier')
    expected = token | (buttons << 8)
    if (row['switches'] != token or row['buttons'] != buttons or row['sample'] != expected
            or any(type(row[k]) is not int for k in ('sample', 'sample_ps', 'change_ps'))
            or not row['start_ps'] < row['sample_ps'] < row['change_ps'] <= row['time_ps']):
        raise ValueError('missing or stale AXI input read or response')
    if (row['gpio'] != expected or row['changes'] != [[row['change_ps'], expected]]
            or row['writes'] != prev['writes'] + 1 or row['reads'] != prev['reads'] + 1
            or row['transactions'] != prev['transactions'] + 2):
        raise ValueError('missing, duplicate, stale or incorrect echo')


def canonical(row):
    # All simulated observations, including transactions and timestamps.
    return json.dumps({k: v for k, v in row.items() if k != 'wall_ns'},
                      separators=(',', ':'), sort_keys=True)


def busy_workers(stack):
    # Local arithmetic only. EOF stops each worker even if the runner dies.
    code = """
import select, sys
while not select.select([sys.stdin], [], [], 0)[0]:
    sum(i*i for i in range(12000))
"""
    workers = []
    for _ in range(max(1, len(os.sched_getaffinity(0)) // 2)):
        worker = stack.enter_context(subprocess.Popen([sys.executable, '-c', code],
                                                     stdin=subprocess.PIPE))
        workers.append(worker)
    time.sleep(.25)
    return workers


def cpu_snapshot(workers):
    with open('/proc/stat') as stats:
        cpu = [int(x) for x in stats.readline().split()[1:9]]
    work = []
    for worker in workers:
        if worker.poll() is not None:
            raise RuntimeError('background load stopped early')
        fields = Path(f'/proc/{worker.pid}/stat').read_text().rsplit(')', 1)[1].split()
        work.append(int(fields[11]) + int(fields[12]))  # user + system ticks
    return sum(cpu), cpu[3] + cpu[4], work


def load_report(before, after):
    total = after[0] - before[0]
    worker_s = [(b-a)/os.sysconf('SC_CLK_TCK') for a, b in zip(before[2], after[2], strict=True)]
    return dict(host_busy_fraction=1-(after[1]-before[1])/total if total else None,
                load_workers=len(worker_s), worker_cpu_seconds=worker_s)


def run(args, folder, busy):
    folder.mkdir()
    dt = []
    latencies = []
    elapsed = simulated = 0
    error = start = load = None
    with ExitStack() as stack:
        def file(name):
            return stack.enter_context((folder / name).open('x', encoding='ascii'))
        trace, timing = file('trace.txt'), file('timing.csv')
        timing.write('tick,total_ns,board_ns\n')
        workers = busy_workers(stack) if busy else []
        world = Link(stack, [args.build / 'albatross', '--diagnostic-world'], file('world.log'))
        board = Link(stack, [sys.executable, ROOT / 'board/probe.py', '--build', args.board_build,
                             '--mode', args.clock], file('board.log'))
        try:
            hello = world.receive()
            initial = prev = json.loads(board.receive())
            counters(initial)
            if (hello != 'READY JSBSim-1.3.3-66f7fafc/J3Cub/EDDI-airborne-v1 200 26061948'
                    or prev['op'] != 'ready' or prev['time_ps'] != 50_000_000
                    or any(prev[k] for k in ('gpio', 'reads', 'writes', 'transactions', 'changes'))):
                raise ValueError('unexpected boot state')
            print(hello, canonical(prev), file=trace)
            expected_speed = 72  # warm probe at the 36 m/s spawn
            before = cpu_snapshot(workers)
            start = CLOCK()
            for index in range(COUNT):
                begin = CLOCK()
                sample = world.receive('sample')
                tick, token = map(int, sample.split())
                if tick != index or token >> 7 != (1 - index % 2):
                    raise ValueError('sample sequence mismatch')
                if (token & 127) != expected_speed:
                    raise ValueError('sample disagrees with recorded sensor')
                buttons = index % 32
                cmd = f'tick {token} {buttons} {prev["time_ps"] + PERIOD_PS}'
                row = json.loads(board.receive(cmd, timeout=65))
                validate(row, prev, token, buttons)
                # Exactly one verified reply releases exactly one world step.
                frame = world.receive(f'advance {row["gpio"]}')
                fields = frame.split(' ')
                if len(fields) != 31 or fields[0] != str(index + 1) or fields[1] != '15':
                    raise ValueError('wrong world step')
                speed = struct.unpack('>d', int(fields[-3], 16).to_bytes(8, 'big'))[0]
                if (fields[-1] != '1' or not math.isfinite(speed) or speed < 0
                        or int(fields[-2]) != max(0, index + 1 - 8)):
                    raise ValueError('invalid diagnostic sensor')
                expected_speed = int(min(127, speed * 2))
                print(sample, canonical(row), frame, file=trace)
                latencies.append(row['change_ps'] - row['start_ps'])
                dt.append(CLOCK() - begin)
                timing.write(f'{index + 1},{dt[-1]},{row["wall_ns"]}\n')
                prev = row
            elapsed = CLOCK() - start
            load = load_report(before, cpu_snapshot(workers))
            world.finish()
            board.finish()
        except (RuntimeError, ValueError, OSError, KeyError, TypeError, OverflowError,
                subprocess.TimeoutExpired) as exc:
            error = str(exc)
            if start is not None and not elapsed:
                elapsed = CLOCK() - start
        if start is not None:
            simulated = prev['time_ps'] - initial['time_ps']
    clock = re.search(rb'Disconnected clk=(\d+) ns', (folder / 'board.log').read_bytes())
    if not clock and not error:
        error = 'Missing QEMU clock at disconnect'
    p99 = sorted(dt)[math.ceil(len(dt)*.99)-1] if dt else None
    speed = len(dt)/HZ * 1e9/elapsed if elapsed else None
    return dict(completed=len(dt), error=error, wall_ns=elapsed, load=load,
                pl_elapsed_ps=simulated, observed_p99_ns=p99, speed_x=speed,
                qemu_disconnect_ns=int(clock[1]) if clock else None,
                echo_min_ps=min(latencies, default=None), echo_max_ps=max(latencies, default=None),
                speed_target_met=speed >= 1 if speed else None,
                p99_target_met=p99 <= P99_NS if p99 else None,
                trace_sha256=hashlib.sha256((folder / 'trace.txt').read_bytes()).hexdigest())


def verdict(runs, traces):
    if (len(runs) != 2 or len(traces) != 2 or traces[0] != traces[1]
            or runs[0]['qemu_disconnect_ns'] != runs[1]['qemu_disconnect_ns']
            or any(t.count(b'\n') != COUNT + 1 for t in traces)
            or any(r['completed'] != COUNT or r['error'] is not None
                   or r['pl_elapsed_ps'] != COUNT * PERIOD_PS for r in runs)):
        return 'FAIL'
    load = runs[1]['load']
    if not load or not load['worker_cpu_seconds'] or min(load['worker_cpu_seconds']) <= 0:
        return 'INVALID (no evidence of load)'
    return 'PASS'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT / 'build/native')
    parser.add_argument('--board-build', type=Path, help='defaults to --build')
    parser.add_argument('--clock', choices=('echo', 'continuous'), default='echo',
                        help='echo skips idle edges of the stalled read. Continuous is much slower.')
    parser.add_argument('--output', type=Path, required=True, help='new directory')
    args = parser.parse_args()
    args.board_build = args.board_build or args.build
    artifacts = [args.build / 'albatross', args.board_build / 'board/albatross-board',
                 args.board_build / 'board/level0/echo.elf', args.board_build / 'board/liblevel0-rtl.so']
    hashes = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in artifacts}
    args.output.mkdir(parents=True, exist_ok=False)
    runs, traces = [], []
    for i in (1, 2):
        folder = args.output / str(i)
        runs.append(run(args, folder, busy=i == 2))
        traces.append((folder / 'trace.txt').read_bytes())
        print(json.dumps(runs[-1]), flush=True)
    status = verdict(runs, traces)
    complete = all(r['completed'] == COUNT and not r['error'] for r in runs)
    first = next((i for i, pair in enumerate(zip(*(t.splitlines() for t in traces)))
                  if pair[0] != pair[1]), None)
    result = dict(level0=status, fixture='blocking echo', idle_fclk_elision=args.clock=='echo', hz=HZ,
                  requested_steps=COUNT, targets=dict(speed_x=1.0, p99_ns=P99_NS),
                  artifacts_sha256=hashes, runs=runs,
                  full_traces_identical=traces[0] == traces[1] if complete else None,
                  first_difference_in_common_prefix=first)
    (args.output / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
    print(status, '—', args.output / 'result.json')
    return 0 if status == 'PASS' else 1


if __name__ == '__main__':
    sys.exit(main())
