#!/usr/bin/env python3
"""Cold-boot timing experiments on the stock lab firmware. No flight/Level 1 logic."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
from hashlib import sha256
import json
from math import gcd
import os
from pathlib import Path
import re
import runpy
import socket
from statistics import median
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from board.probe import start
from tools.level0 import busy_workers, cpu_snapshot, load_report

BUILD = Path(os.environ.get('ALBATROSS_CLOCK_BUILD', ROOT / 'build/native')).resolve()
QEMU = ROOT / 'build/clock-qemu/current'
FIXTURE = runpy.run_path(str(ROOT / 'tools/cpu-observe.py'))
# Help and offline verification also work on machines without a lab build.
if (BUILD / 'CMakeCache.txt').is_file():
    LAB = FIXTURE['cache'](BUILD, 'ALBATROSS_LAB')
    OUT = FIXTURE['cache'](BUILD, 'ALBATROSS_LAB_BUILD')
else:
    LAB, OUT = ROOT.parent / 'Virtual_ZedBoard_Lab', ROOT / 'build/zedboard'
DTB = OUT / 'arm_generated/hardware.dtb'
FW = OUT / 'arm_generated/firmware.elf'
RTL = OUT / 'vzlab_arm_native.so'
ENTRY = BUILD / 'board/clock-entry'
INSTALLED = LAB / '.deps/phase2a/install/qemu/bin/qemu-system-aarch64'
PASS = b'VZLAB PASS ARM-RP-AXIL-RTL GPIO COUNTER IRQ compute poll WFI'
IRQ_LINES = re.compile(r'^VZLAB_IRQ_.*$', re.M)


def check(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    h = sha256()
    with path.open('rb') as f:
        for buf in iter(lambda: f.read(1024 * 1024), b''):
            h.update(buf)
    return h.hexdigest()


def hardware(folder, quantum):
    if quantum == 1000:
        return DTB
    path = folder / f'interval-{quantum}.dtb'
    if not path.exists():
        path.write_bytes(DTB.read_bytes())
        subprocess.run(['fdtput', '-t', 'i', path, '/amba/cosim@0', 'sync-quantum', str(quantum)], check=True)
    return path


def release_cpu(stack, monitor, sim, deadline, *, stepped=False):
    # Remote-Port starts its timer from a first main-loop poll notifier.
    # A QMP round trip after machine init ensures that poll has happened.
    stream = FIXTURE['connect_qmp'](stack, monitor, sim, deadline)
    check('QMP' in json.loads(stream.readline(65536)), 'Missing QMP greeting')
    qmp = FIXTURE['qmp']
    qmp(stream, 'qmp_capabilities')
    cpus = qmp(stream, 'query-cpus-fast')
    check(len(cpus) == 1 and cpus[0]['qom-type'] == 'cortex-a9-arm-cpu', 'Wrong CPU configuration')
    check(not qmp(stream, 'query-status')['running'] and qmp(stream, 'query-replay')['icount'] == 0,
          'The ARM ran before clock setup')
    def resume():
        try:
            qmp(stream, 'cont')
        except ConnectionError as error:
            # A rejected horizon can terminate the driver before the reply.
            # Report a failed run, just as for nonzero worker exit.
            raise ValueError('Emulator disconnected during cont') from error

    if stepped:
        # A tiny first window can block the vCPU before QMP delivers the
        # cont reply. Service the window channel while the sole QMP reader
        # awaits that reply. All pre-start checks above remain synchronous.
        reader = stack.enter_context(ThreadPoolExecutor(max_workers=1))
        return reader.submit(resume)
    resume()


def invoke(folder, binary, dtb, quantum=1000, horizon=25_000, *, stock=False,
           stretch=False, work='irq', loop=None, period=0, step=None, pins=False, direct=None,
           all_edges=False, profile=False, shared_cpu=None, entry=None, rtl_lto=False):
    """The stock entry runs indefinitely. The new one ends on a blocked request."""
    # A slow host can spend over 45 s servicing a 20 ms continuous polling run.
    # Extend host waits only. The guest horizon and every window stay fixed.
    host_wait = int(os.environ.get('ALBATROSS_CLOCK_TIMEOUT', '0'))
    check(host_wait >= 0, 'ALBATROSS_CLOCK_TIMEOUT must be nonnegative seconds')
    check(not rtl_lto or direct, "LTO comparison requires direct mode")
    launcher = []
    if shared_cpu is not None:
        check(not stock and shared_cpu in os.sched_getaffinity(0), 'Invalid board CPU')
        # Pin the board processes, including direct QEMU threads. The coordinator and world keep their affinity.
        launcher = ['taskset', '--cpu-list', str(shared_cpu)]
    folder.mkdir()
    uart = folder / 'uart.log'
    with tempfile.TemporaryDirectory(prefix='alc-', dir='/tmp') as tmp, ExitStack() as stack:
        def log(name):
            return stack.enter_context((folder / name).open('xb'))

        endpoint = Path(tmp) / 'qemu-rport-_amba_cosim@0'
        env = {k: v for k, v in os.environ.items() if not k.startswith(('VZLAB_', 'ALB_'))}
        env.update(VZLAB_IRQ_TRACE='1', ALB_TRACE='1')
        if not stock:
            env['ALB_AXI_CLOCK'] = '1'
            env['ALB_STOP_NS'] = str(horizon)
        if stretch:
            env['ALB_STRETCH_WFI'] = '1'
        if pins:
            env['ALB_COUNT_PINS'] = '1'
        if all_edges:
            check(direct, 'Edge control needs the direct driver')
            env['ALB_ALL_EDGES'] = '1'
        if profile:
            check(work == 'poll' and not period and not stock, 'Profile only uninterrupted polling')
            env['ALB_PROFILE_GP0'] = '1'
        channel = subprocess.DEVNULL
        if period:
            check(not stock and period > 0 and horizon % period == 0 and step is not None, 'Invalid windows')
            env['ALB_WINDOW_NS'] = str(period)
            host, channel = socket.socketpair(type=socket.SOCK_SEQPACKET)
            stack.enter_context(host)
            stack.enter_context(channel)
            host.settimeout(max(30, host_wait))
        cmd = launcher + [binary, '-M', 'arm-generic-fdt,linux=off,ignore-mem-tx-failures=off',
               '-smp', '1', '-m', '128M', '-hw-dtb', dtb, '-display', 'none',
               '-serial', f'file:{uart}', '-monitor', 'none', '-nic', 'none',
               '-machine-path', tmp, '-sync-quantum', str(quantum), '-icount',
               'shift=0,align=off,sleep=off', '-global', 'xilinx-zynq_slcr.vzlab-fixed-fclk=on']
        if work == 'spin':
            cmd += ['-device', f'loader,file={loop}', '-device',
                    f"loader,addr={FIXTURE['NOP_PC']},cpu-num=0"]
        else:
            cmd += ['-kernel', FW if work == 'irq' else BUILD / 'board/blink.elf']
        if not stock:
            monitor = Path(tmp) / 'qmp.sock'
            cmd += ['-S', '-qmp', f'unix:{monitor},server=on,wait=off']
        qlog = log('qemu.log')
        if direct:
            check(not stock and not stretch and pins, 'Unsupported direct run')
            model = BUILD / "board/libclock-rtl-lto.so" if rtl_lto else RTL
            env.update(ALB_DIRECT_PATH=str(direct.resolve()), ALB_MODEL=str(model),
                       ALB_LOG_DIR=str(folder.resolve()))
        pinned = direct and shared_cpu is not None
        if pinned:
            # Only the emulator is reaped during this interval. The world
            # process stays alive until SAVE, after invoke returns.
            import resource
            check(period, 'Pinned direct comparison needs stepped execution')
            before = resource.getrusage(resource.RUSAGE_CHILDREN)
        sim = start(stack, cmd, stdout=qlog, stderr=qlog, env=env,
                    stdin=channel if direct else subprocess.DEVNULL)
        deadline = time.monotonic() + 8
        if direct:
            worker = sim
        else:
            while not endpoint.is_socket():
                check(sim.poll() is None and time.monotonic() < deadline, 'QEMU startup failed')
                time.sleep(.001)
            wlog = log('worker.log')
            worker = start(stack, launcher + [OUT / 'vzlab-arm-entry' if stock else (entry or ENTRY), RTL, endpoint,
                                   folder / 'bus.log'] + ([] if stock else [str(horizon)]),
                           stdout=wlog, stderr=wlog, env=env, stdin=channel)
        if period:
            channel.close()
        if stock:
            while not (uart.exists() and PASS in uart.read_bytes()):
                check(sim.poll() is None and worker.poll() is None and time.monotonic() < deadline,
                      'Original diagnostic failed to finish')
                time.sleep(.001)
        else:
            started = release_cpu(stack, monitor, sim, deadline, stepped=bool(period))
            if period:
                for i in range(1, horizon // period + 1):
                    key = f'{i} {i*period}'
                    event = host.recv(1024).decode('ascii')
                    check(event.startswith(f'WINDOW {key} '), f'Wrong window {event!r}, expected {key}')
                    if pinned and i == 1:
                        # The guest is blocked at its first hold. Check every
                        # live emulator thread, including the TCG vCPU.
                        tasks = Path(f'/proc/{sim.pid}/task')
                        masks = [sorted(os.sched_getaffinity(int(t.name))) for t in tasks.iterdir()]
                        check(len(masks) >= 2 and all(m == [shared_cpu] for m in masks),
                              'QEMU affinity mismatch')
                    step(i, i*period, event)
                    host.sendall(f'RESUME {key}'.encode('ascii'))
                started.result()  # A QMP error or timeout still fails the run.
            check(worker.wait(timeout=max(45, horizon / 1e6, host_wait)) == 0 and
                  (direct or sim.wait(timeout=5) == 0), 'Unclean clock exit')
            if pinned:
                after = resource.getrusage(resource.RUSAGE_CHILDREN)
                usage = dict(masks=masks, user_us=round((after.ru_utime-before.ru_utime)*1e6),
                             system_us=round((after.ru_stime-before.ru_stime)*1e6))
                (folder/'host.json').write_text(json.dumps(usage)+'\n')


def guest(folder):
    uart = (folder / 'uart.log').read_bytes()
    check(uart.count(PASS) == 1 and b'FAIL' not in uart, 'Guest self-test failed')
    modes = re.findall(rb'IRQ mode=(\w+) isr_observed_tick=(\w+) gic_id=(\w+)', uart)
    check([int(m, 16) for m, _, _ in modes] == [0, 1, 2] and
          all(int(g, 16) == 61 for _, _, g in modes), 'Missing mode or unexpected GIC ID')
    return [int(value, 16) for _, value, _ in modes]


def counters(folder):
    raw = (folder / 'qemu.log').read_text()
    end = re.findall(r'^ALB STOP ns=(\d+) insns=(\d+)$', raw, re.M)
    check(len(end) == 1, 'Expected one QEMU stop record')
    ns, insns = map(int, end[0])
    report = (folder / 'worker.log').read_text().splitlines()[-1]
    check(report.startswith('STOP '), 'Missing kernel stop')
    stats = {k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', report)}
    clocks = [stats[key] for key in ('systemc_ps', 'rtl_ps') if key in stats]
    check(ns == stats['peer_ns'] and clocks == [ns * 1000], 'Terminal clock mismatch')
    idle = ns - insns - stats['wait_ns']
    check(insns > 0 and idle >= 0 and stats['wall_ns'] > 0, 'Invalid clock budget')
    return dict(**stats, insns=insns, idle_ns=idle)


def verify_clock(folder, stats, quantum, horizon, period=0):
    previous = wait = count = syncs = 0
    due = quantum
    stops = []
    with (folder / 'bus.log.clock').open() as stream:
        for line in stream:
            kind, peer, ps = line.split()
            peer, ps = int(peer), int(ps)
            check(ps % 1000 == 0 and previous <= peer <= due,
                  f'Gap or time reversal at {line.strip()}')
            if kind == 'GP0':
                delay = ps // 1000 - peer
                check(0 < delay <= 1000 and ps <= horizon * 1000, 'Invalid AXI completion')
                wait += delay
                count += 1
                due = ps // 1000 + quantum
                yield ps
            else:
                check(kind == 'SYNC' and ps == peer * 1000, 'Unsettled boundary')
                if peer == min(due, horizon):
                    due = peer + quantum
                else:
                    check(period and peer > previous and peer % period == 0 and peer < horizon,
                          'Wrong effective synchronization quantum')
                syncs += 1
            if peer >= horizon:
                stops.append(kind)
            previous = ps // 1000
    check(count == stats['transactions'] and wait == stats['wait_ns'] and syncs == stats['syncs'],
          'Transfer or wait totals differ')
    check(stops == ['SYNC'] and previous == stats['peer_ns'] == horizon, 'Wrong stop boundary')


def bus_segments(folder):
    parts = sorted(folder.glob('bus.log.[0-9]*'), key=lambda p: int(p.suffix[1:]))
    for i, part in enumerate(parts, 1):
        check(part.suffix == f'.{12000*i}', 'Missing bus segment')
    return [folder / 'bus.log', *parts]


def bus_rows(folder):
    for part in bus_segments(folder):
        yield from part.read_text().splitlines()


def bus_fields(line):
    return dict(re.findall(r'(\w+)=(\S+)', line))


def check_probes(folder, raw, stats):
    # The probes log periodic requests before 23 us and warps starting
    # below 18 us of bias. Both WFI episodes fit inside these limits.
    check(stats['peer_ns'] - stats['insns'] < 18_000, 'Idle probe range exceeded')
    commits = re.findall(r'^ALB COMMIT insns=(\d+) delta=\d+ bias=(\d+)$', raw, re.M)
    warps = re.findall(r'^ALB WARP insns=(\d+) bias=(\d+) skip=(\d+)$', raw, re.M)
    check(len(commits) == 2 and warps and warps[0][:2] == commits[0] and
          raw.index('ALB COMMIT') < raw.index('ALB WARP') and
          sum(int(skip) for _, _, skip in warps) == stats['idle_ns'],
          'Early warp or wrong idle-time total')
    syncs = re.findall(r'^ALB SYNC id=(\d+) ns=(\d+)$', raw, re.M)
    acks = re.findall(r'^ALB ACK id=(\d+) ns=(\d+) peer=(\d+)$', raw, re.M)
    with (folder / 'bus.log.clock').open() as f:
        expected = [s.split()[1] for s in f if s.startswith('SYNC ') and int(s.split()[1]) < 23_000]
    check([ns for _, ns in syncs] == expected and [(i, ns, ns) for i, ns in syncs] == acks,
          'Missing or skewed synchronization reply')
    for irq in stats['interrupts'][::2]:  # compute and WFI, outside a blocking access
        ns = irq['receipt_ns']
        check(re.search(rf'^ALB SYNC id=(\d+) ns={ns}\nVZLAB_IRQ_RECEIPT qemu_ns={ns} .*level=1\n'
                        rf'ALB ACK id=\1 ns={ns} peer={ns}$', raw, re.M), 'IRQ did not precede the ACK')


def audit(folder, quantum, horizon, work='irq', *, probes=False, read_only=False, period=0):
    stats = counters(folder)
    edges = []
    ticks = []
    reads = []
    records = verify_clock(folder, stats, quantum, horizon, period)
    last = transactions = 0
    for line in bus_rows(folder):
        fields = bus_fields(line)
        ps = int(fields['ps'])
        check(last <= ps <= stats['peer_ns'] * 1000, 'Out-of-order bus event')
        last = ps
        if line.startswith('BUS '):
            transactions += 1
            check(int(fields['n']) == transactions and fields['status'] == '1' and
                  next(records, None) == ps, 'Bus sequence, status or completion mismatch')
            if fields['addr'] == '43c00024':
                check(fields['op'] == 'R' and fields['size'] == '4', 'Bad counter access')
                ticks.append(int(fields['data'], 16))
                reads.append((transactions, ps // 1000))
        elif line.startswith('IRQ ') and ps:
            edges.append((ps, int(fields['level']), int(fields['rtl_ticks'])))
        else:
            check(line.startswith('RESET ') or (line.startswith('IRQ ') and ps == 0), 'Unknown bus row')
    check(next(records, None) is None and stats['transactions'] == transactions, 'Incomplete bus log')
    raw = (folder / 'qemu.log').read_text()
    events = IRQ_LINES.findall(raw)
    extracted = ''.join(f'{s}\n' for s in events).encode()
    if read_only:
        check((folder / 'irq.txt').read_bytes() == extracted, 'IRQ evidence changed')
    else:
        (folder / 'irq.txt').write_bytes(extracted)
    if work != 'irq':
        check(not edges and not events and not stats['idle_ns'], 'Unexpected sleep or IRQ')
        if work == 'spin':
            check(not transactions and stats['insns'] == horizon, 'Spin budget mismatch')
        else:
            check(transactions > 0 and b'EXAMPLE BLINK READY' in (folder / 'uart.log').read_bytes(),
                  'Polling loop did not start')
        return stats
    check(guest(folder) == ticks and len(events) == 9, 'Guest, IRQ and AXI disagree')
    check([level for _, level, _ in edges] == [1, 0] * 3, 'Wrong IRQ edge sequence')
    stats['interrupts'] = []
    for i, (ps, level, rtl_tick) in enumerate(edges):
        row = events[(i // 2) * 3 + 2 * (i % 2)]
        packet = re.fullmatch(r'VZLAB_IRQ_RECEIPT qemu_ns=(\d+) raw_qemu_ns=(\d+) pl_ns=(\d+) '
                              r'dev=9 line=0 level=(\d)', row)
        check(packet is not None, 'Bad IRQ packet')
        receipt, raw_ns, pl, bit = map(int, packet.groups())
        check((pl * 1000, bit) == (ps, level) and raw_ns == receipt and
              0 <= receipt - pl <= quantum, 'IRQ timestamp or delivery violation')
        if level:
            entry = re.fullmatch(r'VZLAB_IRQ_ENTRY qemu_ns=(\d+) cpu=0 interrupted_pc=(\w+)',
                                 events[i // 2 * 3 + 1])
            ordinal, read_ns = reads[i//2]
            check(entry and receipt <= int(entry[1]) <= read_ns <= edges[i+1][0]//1000,
                  'IRQ entry or read outside pulse')
            stats['interrupts'].append(dict(mode=('compute', 'poll', 'WFI')[i//2], edge_ns=pl,
                                            receipt_ns=receipt, entry_ns=int(entry[1]), pc=entry[2],
                                            edge_tick=rtl_tick, read_ns=read_ns, bus_row=ordinal,
                                            tick=ticks[i//2], clear_ns=edges[i+1][0]//1000))
    if probes:
        check_probes(folder, raw, stats)
    return stats


QUANTA = (1, 10, 20, 50, 100, 125, 200, 250, 257, 500, 1000)
IRQ_STOP = 25_000
WINDOW = 5_000_000


def observations(folder):
    """Files compared byte for byte, including raw UART, every transaction and its time."""
    return sorted(p.name for p in folder.iterdir()
                  if p.name.startswith('bus.log') or p.name in ('irq.txt', 'uart.log'))


def compare(first, other):
    names = observations(first)
    check(names == observations(other), f'Different files in {first} and {other}')
    for name in names:
        a, b = (first / name).read_bytes(), (other / name).read_bytes()
        if a != b:
            diff = next((i for i, pair in enumerate(zip(a, b)) if pair[0] != pair[1]), min(len(a), len(b)))
            raise ValueError(f'{first.name} vs {other.name} in {name}, byte {diff}, line {a.count(10, 0, diff)+1}')


def simulated(stats):
    return {k: v for k, v in stats.items() if k != 'wall_ns'}


def timing(samples, stats):
    wall = median(samples)
    return dict(n=len(samples), median_wall_ns=wall, speed=stats['peer_ns']/wall,
                instructions_per_wall_second=stats['insns'] * 1e9/wall)


def transfer_lines(folder):
    with (folder / 'bus.log.clock').open('rb') as lines:
        yield from (row for row in lines if row.startswith(b'GP0 '))


def propose_interval(folder, stats):
    # GP0 restarts the sync timer on completion. When the edge itself
    # occurs during a transfer, the wire is already ordered by that reply.
    transfers = [(int(start), int(end)//1000) for _, start, end in
                 (row.split() for row in transfer_lines(folder))]
    gaps = []
    for irq in stats['interrupts']:
        edge = irq['edge_ns']
        if not any(start <= edge <= end for start, end in transfers):
            previous = max((end for _, end in transfers if end < edge), default=0)
            gaps.append(edge - previous)
    check(gaps, 'No independent IRQ edges for interval selection')
    return dict(gaps_ns=gaps, candidate_ns=gcd(*gaps))


def reference_match(first, other, reference, stats):
    # Cross-interval comparison only. SYNC messages intentionally differ.
    # Within each interval compare() also compares every SYNC byte.
    for name in ('bus.log', 'irq.txt', 'uart.log'):
        if (first / name).read_bytes() != (other / name).read_bytes():
            return False
    return (list(transfer_lines(first)) == list(transfer_lines(other)) and
            {k: v for k, v in reference.items() if k != 'syncs'} ==
            {k: v for k, v in stats.items() if k != 'syncs'})


def artifacts(output):
    loop = output / 'spin.elf'
    FIXTURE['build_vga'](LAB, OUT, loop)
    blink = BUILD / 'board/blink.elf'
    FIXTURE['check_elf'](blink, FIXTURE['BLINK_SHA'])
    files = [FW, RTL, ENTRY, INSTALLED, OUT / 'vzlab-arm-entry', loop, blink, DTB,
             QEMU / 'qemu-clock', QEMU / 'qemu-clock-trace', QEMU / 'qemu-original-trace',
             ROOT / 'board/clock/clock.patch', ROOT / 'board/clock/probes.patch']
    return {f.name: digest(f) for f in files}


def study(output, repeats, windows):
    output.mkdir(parents=True)
    identity = artifacts(output)
    cases = {}
    controls = {}
    load = {}
    with (output / 'runs.jsonl').open('x') as rows:
        def save(data):
            print(json.dumps(data, separators=(',', ':')), file=rows, flush=True)

        def control(name, binary, stretch, host, i):
            folder = output / f'{host}-{name}-{i:03}'
            invoke(folder, binary, DTB, stock=True, stretch=stretch)
            ticks = ','.join(hex(t) for t in guest(folder))
            controls.setdefault(name, Counter())[ticks] += 1
            save(dict(run=folder.name, ticks=ticks, uart=digest(folder / 'uart.log')))

        def paired(work, q, stretch, host, i):
            label = f'irq-{q}' if work == 'irq' else work
            variant = 'stretch' if stretch else 'clean'
            folder = output / f'{host}-{label}-{variant}-{i:03}'
            binary = QEMU / ('qemu-clock-trace' if stretch else 'qemu-clock')
            stop = IRQ_STOP if work == 'irq' else WINDOW
            invoke(folder, binary, hardware(output, q), q, stop, stretch=stretch,
                   work=work, loop=output / 'spin.elf')
            stats = audit(folder, q, stop, work, probes=stretch)
            save(dict(run=folder.name, **stats))
            if label not in cases:
                cases[label] = dict(reference=folder.name, quantum_ns=q, stats=simulated(stats),
                                    sha256={s: digest(folder / s) for s in observations(folder)},
                                    samples={})
            case = cases[label]
            if folder.name != case['reference']:
                compare(output / case['reference'], folder)
                check(case['stats'] == simulated(stats), f'Different simulation totals at {folder}')
            case['samples'].setdefault(f'{host}-{variant}', []).append(stats['wall_ns'])

        # Train on one separate fine-grained boot. It never counts as a
        # replicate. Derive a candidate from timing only, never inject IRQs.
        calibration = output / 'calibration'
        invoke(calibration, QEMU / 'qemu-clock', hardware(output, 1), 1, IRQ_STOP)
        reference = simulated(audit(calibration, 1, IRQ_STOP))
        proposal = propose_interval(calibration, reference)
        candidate = proposal['candidate_ns']
        quanta = sorted(set(QUANTA) | {candidate, candidate + 1})
        for q in quanta:
            path = hardware(output, q)
            identity[path.name] = digest(path)
        for host in ('baseline', 'loaded'):
            with ExitStack() as stack:
                workers = busy_workers(stack) if host == 'loaded' else []
                before = cpu_snapshot(workers)
                for i in range(repeats):
                    control('installed', INSTALLED, False, host, i)
                    control('probed', QEMU / 'qemu-original-trace', False, host, i)
                    control('perturbed', QEMU / 'qemu-original-trace', True, host, i)
                    for q in quanta if i % 2 == 0 else reversed(quanta):
                        for stretch in (False, True):
                            paired('irq', q, stretch, host, i)
                    print(f'{host}: IRQ sweep {i+1}/{repeats}', flush=True)
                for i in range(windows):
                    for work in ('spin', 'poll'):
                        paired(work, 1000, False, host, i)
                    print(f'{host}: 5 ms window pair {i+1}/{windows}', flush=True)
                load[host] = load_report(before, cpu_snapshot(workers))
                check(all(s > 0 for s in load[host]['worker_cpu_seconds']), 'Inactive load worker')
    for q in quanta:
        case = cases[f'irq-{q}']
        case['matches_1ns'] = reference_match(calibration, output / case['reference'], reference, case['stats'])
    compare(calibration, output / cases['irq-1']['reference'])
    check(cases['irq-1']['matches_1ns'], 'Calibration changed')
    for case in cases.values():
        case['timing'] = {key: timing(sample, case['stats']) for key, sample in case.pop('samples').items()}
    report = dict(sha256=identity, load=load, controls=controls, proposal=proposal, cases=cases)
    (output / 'summary.json').write_text(json.dumps(report, indent=2) + '\n')
    print(f'Control ticks (compute, poll, WFI): {json.dumps(controls)}')
    for label, case in cases.items():
        stats = case['stats']
        n = sum(t['n'] for t in case['timing'].values())
        speed = ' / '.join(f"{case['timing'][k+'-clean']['speed']:.5f}x" for k in load)
        print(f"{label:10}  {n:4} matched boots   {stats['peer_ns']:7} ns   {speed} baseline / loaded")
    return report


def verify_study(output):
    """Recheck the raw evidence without starting QEMU or changing any log."""
    report = json.loads((output / 'summary.json').read_text())
    lines = (output / 'runs.jsonl').read_text().splitlines()
    inventory = {row['run']: row for row in map(json.loads, lines)}
    check(len(inventory) == len(lines), 'Duplicate run names')
    calibration = output / 'calibration'
    reference = simulated(audit(calibration, 1, IRQ_STOP, read_only=True))
    check(report['proposal'] == propose_interval(calibration, reference), 'Wrong calibration')
    compare(calibration, output / report['cases']['irq-1']['reference'])
    total = 0
    for label, case in report['cases'].items():
        work = label.split('-')[0]
        stop = IRQ_STOP if work == 'irq' else WINDOW
        folder = output / case['reference']
        hashes = {s: digest(folder / s) for s in observations(folder)}
        check(hashes == case['sha256'], f'Changed reference for {label}')
        if work == 'irq':
            match = reference_match(calibration, folder, reference, case['stats'])
            check(match == case['matches_1ns'], f'Wrong reference comparison for {label}')
        for variant, record in case['timing'].items():
            host, instrumentation = variant.split('-')
            samples = []
            for i in range(record['n']):
                path = output / f'{host}-{label}-{instrumentation}-{i:03}'
                stats = audit(path, case['quantum_ns'], stop, work,
                              probes=instrumentation == 'stretch', read_only=True)
                check(inventory.pop(path.name) == dict(run=path.name, **stats) and
                      simulated(stats) == case['stats'], f'Changed totals in {path.name}')
                compare(folder, path)
                samples.append(stats['wall_ns'])
                total += 1
            check(timing(samples, case['stats']) == record, f'Changed timing for {label}')
    controls = {}
    for name, row in inventory.items():
        path = output / name
        ticks = ','.join(hex(t) for t in guest(path))
        check(row['uart'] == digest(path / 'uart.log') and row['ticks'] == ticks, 'Changed control')
        controls.setdefault(name.split('-')[1], Counter())[ticks] += 1
    check(controls == report['controls'], 'Changed control distribution')
    print(f'Verified {total} paired runs, {len(inventory)} controls and one calibration')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--output', type=Path, help='New directory for all raw logs')
    action.add_argument('--verify', type=Path, help='Read-only inspection of a completed study')
    parser.add_argument('--repeats', type=int, default=10, help='Sweeps per host condition')
    parser.add_argument('--windows', type=int, default=3, help='5 ms windows per workload and host condition')
    args = parser.parse_args()
    if args.verify:
        verify_study(args.verify.resolve())
        return
    if min(args.windows, args.repeats) < 1:
        parser.error('Choose at least one sweep and one 5 ms pair')
    output = args.output.resolve()
    if output.exists():
        parser.error(f'Output already exists: {output}')
    if not (QEMU / 'qemu-clock').exists():
        parser.error('Build the private emulator first with tools/build-clock.sh')
    study(output, args.repeats, args.windows)


if __name__ == '__main__':
    main()
