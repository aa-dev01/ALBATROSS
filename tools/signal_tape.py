"""Private host recorder for world-side pin transitions over a ten-second flight."""
from hashlib import sha256
import subprocess

from avionics import STEP

END = 2000*STEP


def check(ok,why):
    if not ok:
        raise ValueError(why)


def encode(events):
    return ''.join(f'{ns} {pin} {level}\n' for ns,pin,level in events).encode('ascii')


def observe(events,bench=None,out=None):
    levels = [1,0]
    prev = (-1,-1)
    for ns,pin,level in events:
        check(type(ns) is int and 0<=ns<END and (ns,pin)>prev,'Invalid edge timing')
        check(pin in (0,1) and level in (0,1) and levels[pin]!=level,'Invalid transition')
        levels[pin] = level
        prev = (ns,pin)
    raw = encode(events)
    if out:
        out.mkdir()
        (out/'stimulus.txt').write_bytes(raw)
    if bench:
        for mode in ('full','stepped'):
            result = subprocess.run([bench,mode],input=raw,capture_output=True,timeout=20,check=True)
            if out:
                (out/(mode+'.txt')).write_bytes(result.stdout)
            check(result.stdout==raw,mode+' trace mismatch')
        events = [tuple(map(int,line.split())) for line in result.stdout.splitlines()]
    return events,sha256(raw).hexdigest()
