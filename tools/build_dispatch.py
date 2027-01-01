"""Relink private diagnostic variants from a verified build-clock.sh --direct tree."""
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

from clock_study import ROOT, check, digest

BASE = (ROOT/'build/direct-qemu/current').resolve()
OUT = BASE/'out'
PATCH = ROOT/'board/clock/dispatch'
TARGET = ROOT/'build/dispatch-qemu'
MASTER = 'hw/core/remote-port-memory-master.c'
PORT = 'hw/core/remote-port.c'
RR = 'accel/tcg/tcg-accel-ops-rr.c'
# Hash the post-direct sources, not the unmodified upstream versions.
PIN = {
    MASTER: '04cceb0dbf7c1ca956625966c9f68a0da99aa29135ec20f63296222cd6f3da1d',
    PORT: '1261a84316b1f6151526041561b3c313f11828157c6763096dd40ef4bf101fd5',
    RR: '32359dc7d8c647bd8b669815d0616aa1ebeb9e48df07e258a20ccca389b2f013',
}


def link_command():
    rules = subprocess.check_output(['ninja', '-t', 'compdb', '-x', 'c_LINKER_RSP', 'c_LINKER'], cwd=OUT)
    row, = [r for r in json.loads(rules) if r['output'] == 'qemu-system-aarch64']
    return shlex.split(row['command'])


def build(root, name, files, link, commands):
    folder = root/name
    folder.mkdir()
    for path in files:
        dest = folder/path
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(BASE/'src'/path, dest)
    if files:
        subprocess.run(['patch', '--batch', '--fuzz=0', '-p1', '-i', PATCH/(name+'.patch')],
                       cwd=folder, check=True)
    args = link.copy()
    # Rewrite every output including the compiler's dependency file. Keep
    # Ninja's original relative include and link paths anchored at OUT.
    for path in files:
        row, = [c for c in commands if (OUT/c['file']).resolve() == BASE/'src'/path]
        cmd = shlex.split(row['command'])
        obj = folder/(Path(path).name+'.o')
        cmd[cmd.index('-o')+1] = str(obj)
        cmd[cmd.index('-MF')+1] = str(obj)+'.d'
        cmd[cmd.index('-c')+1] = str(folder/path)
        cmd.extend(['-iquote', str(PATCH), '-iquote', str((BASE/'src'/path).parent)])
        subprocess.run(cmd, cwd=OUT, check=True)
        args[args.index(row['output'])] = str(obj)
    exe = root/('qemu-'+name)
    args[args.index('-o')+1] = str(exe)
    subprocess.run(args, cwd=OUT, check=True)
    return digest(exe)


def main():
    subprocess.run(['sha256sum', '--check', 'binaries.sha256'], cwd=BASE, check=True)
    check(digest(BASE/'src/hw/core/remote-port-proto.c') ==
          '01ea4761ceb8ada127ddd30e515895cb89f6322f5de4db441d45ddd25eac2734',
          'Check packet encoder invariants against this QEMU revision')
    for path, sha in PIN.items():
        check(digest(BASE/'src'/path) == sha, f'Unexpected direct source {path}')
    TARGET.mkdir(parents=True, exist_ok=True)
    root = Path(tempfile.mkdtemp(dir=TARGET, prefix='build.'))
    link = link_command()
    commands = json.loads((OUT/'compile_commands.json').read_text())
    baseline = build(root, 'control', [], link, commands)
    check(baseline == digest(BASE/'qemu-direct'), 'Clean relink differs from direct binary')
    hashes = {'control': baseline}
    for name in ('profile', 'cache', 'packet'):
        files = list(PIN) if name == 'profile' else [MASTER]
        hashes[name] = build(root, name, files, link, commands)
    (root/'hashes.json').write_text(json.dumps(hashes, indent=2)+'\n')
    temp = root.with_name(root.name+'.link')
    temp.symlink_to(root.name)
    os.replace(temp, TARGET/'current')
    print('Ready at', root)


if __name__ == '__main__':
    main()
