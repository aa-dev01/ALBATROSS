"""Reproduce the bind/listen gap without probing QEMU's single-use connection."""
import os
from pathlib import Path
import select
import socket
import subprocess
import sys
import tempfile
import time

entry, model = sys.argv[1:]


def check(value, why):
    if not value:
        raise RuntimeError(why)


def refused(process):
    deadline = time.monotonic()+3
    output = b''
    while b'waiting for Remote-Port listener' not in output:
        timeout = deadline-time.monotonic()
        check(timeout > 0 and select.select([process.stderr],[],[],timeout)[0],
              'Expected a refused initial connection')
        block = os.read(process.stderr.fileno(),4096)
        check(block, f'Worker exited before listen: {output!r}')
        output += block


def trial(root, recover):
    path = root/'port'
    with socket.socket(socket.AF_UNIX) as server:
        server.bind(str(path))
        check(path.is_socket(),'Bound socket invisible to launcher')
        env = {k:v for k,v in os.environ.items() if not k.startswith(('VZLAB_', 'ALB_'))}
        env['ALB_AXI_CLOCK'] = '1'
        with subprocess.Popen([entry,model,path,root/'bus.log'],env=env,stderr=subprocess.PIPE) as worker:
            try:
                # The pathname already exists. Wait for an actual refusal
                # before calling listen, regardless of scheduler latency.
                refused(worker)
                check(not (root/'bus.log').exists(), 'Simulation started before connect')
                if recover:
                    server.listen(1)
                    server.settimeout(3)
                    peer,_ = server.accept()
                    with peer:
                        peer.settimeout(3)
                        check(peer.recv(1), 'Missing initial Remote-Port traffic')
                    # A dropped established session is fatal. Never replay it.
                    check(worker.wait(timeout=3)==1,'Unexpected exit after disconnect')
                    reason = worker.stderr.read()
                    check(b'Remote-Port' in reason and b'startup timed out' not in reason,
                          f'Unexpected disconnect diagnostic: {reason!r}')
                    check(not select.select([server],[],[],0)[0],'Reconnected after disconnect')
                else:
                    check(worker.wait(timeout=3)==1 and b'Remote-Port startup timed out' in
                          worker.stderr.read(), 'Expected bounded failure on unready socket')
                    check(not (root/'bus.log').exists(),'Trace after failed startup')
            finally:
                if worker.poll() is None:
                    worker.kill()


for recover in (True,False):
    with tempfile.TemporaryDirectory(prefix='clock-start-') as name:
        trial(Path(name),recover)

# No socket at all is a launch error, outside the bind/listen race.
with tempfile.TemporaryDirectory(prefix='clock-absent-') as name:
    root = Path(name)
    result = subprocess.run([entry,model,root/'missing',root/'bus.log'],
                            stderr=subprocess.PIPE,timeout=3)
    check(result.returncode == 1 and b'waiting for Remote-Port' not in result.stderr
          and not (root/'bus.log').exists(), 'Unexpected retry without a bound socket')
