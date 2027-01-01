"""Fresh clock-flag pairs with adjacent identical-binary controls."""
import argparse
import json
from math import ceil
import os
from pathlib import Path
import shutil
from statistics import median
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import dispatch as study
from tools.clock_study import check, digest

ARMS = ('control','cache')
MODES = ('idle', 'loaded')


def schedule(loaded):
    # Within each block repeat the same order with the clock change absent.
    # Rotate which pair runs first separately from the arm order.
    for i in range(4 if loaded else 6):
        kinds = ('cache','same') if i % 4 in (0, 3) else ('same','cache')
        for kind in kinds:
            pair = ('control',kind)
            yield f'{i+1}-{kind}', pair[::-1] if i%2 else pair


def prepare(root, reference, cpu):
    hashes = study.identities()
    if reference:
        # Reuse only raw controls. Decode them again before taking any timings.
        old = json.loads((reference/'inputs.json').read_text())
        for name in ('albatross','qemu-clock','clock-entry','vzlab_arm_native.so',
                     'hardware.dtb','blink.elf','firmware.elf'):
            check(hashes[name] == old[name], f'Changed control input {name}')
        root.mkdir(parents=True)
        for name in ('source.alb','interval-1.dtb'):
            shutil.copyfile(reference/name,root/name)
        for label in (*study.IRQ,'poll'):
            for tag in ('continuous','stepped'):
                shutil.copytree(reference/label/tag, root/label/tag)
    else:
        study.references(root,cpu)
    (root/'inputs.json').write_text(json.dumps(hashes,indent=2)+'\n')


def select(name):
    return study.options('control' if name == 'same' else name)


def changes(result,mode,kind,metric):
    return [100*(metric(p[kind])/metric(p['control'])-1)
            for key,p in result['cases'].items() if key.startswith(mode+'-') and key.endswith('-'+kind)]


def report(result):
    for mode in MODES:
        for label,metric in [('wall',lambda b:b['host_ns']),
                             ('CPU',study.process_cpu),
                             ('p99',lambda b:b['p99_ns'])]:
            cache, same = (changes(result,mode,k,metric) for k in ('cache','same'))
            print(f'{mode:6} {label:4} cache {median(cache):+.2f}%  lower {sum(x<0 for x in cache)}/{len(cache)}'
                  f'  identical {median(same):+.2f}%  median absolute change {median(map(abs,same)):.2f}%')


def plot(result):
    """Render one row per adjacent pair of trials. No drawing dependencies."""
    groups = []
    for mode in MODES:
        groups.append(list(zip(*(changes(result,mode,k,lambda b:b['host_ns'])
                                 for k in ('cache','same')), strict=True)))
    extent = max(10,10*ceil(max(abs(v) for group in groups for row in group for v in row)/10))
    def x(v):
        return 428+260*v/extent

    ink, muted, teal, amber = '#e5ecf4', '#a8bbce', '#57e1ca', '#ffc376'
    svg = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 960 598" role="img">',
           '<title>Elapsed time changes for cached clock settings and identical binaries</title>',
           '<rect width="960" height="598" rx="14" fill="#101b29"/>',
           '<g font-family="DejaVu Sans, sans-serif">']

    def label(px,py,value,color=ink,size=15,anchor='start'):
        svg.append(f'<text x="{px}" y="{py}" text-anchor="{anchor}" font-size="{size}"'
                   f' fill="{color}">{value}</text>')

    label(30,43,'Does caching the clock flag save time?',size=25)
    label(30,72,'Wall time relative to the paired control     /     Left is faster     /     One row per four boots',muted)
    for v in (-extent,-extent/2,0,extent/2,extent):
        px = x(v)
        color = muted if v == 0 else '#304053'
        label(px,111,f'{v:+g}%' if v else '0%',muted,14,'middle')
        svg.append(f'<path d="M {px} 123 V 554" stroke="{color}" stroke-dasharray="4 4"/>')
    label(798,111,'Cached',teal,15,'end')
    label(926,111,'Identical',amber,15,'end')
    for index,group in enumerate(groups):
        top = (149,419)[index]
        for j,(cache,same) in enumerate(group):
            y = top+39*j
            if j == 0:
                label(30,y+5,('Idle','Loaded')[index])
            label(132,y+5,str(j+1),muted,14,'end')
            a,b = x(cache),x(same)
            svg.append(f'<path d="M {a:.2f} {y} H {b:.2f}" stroke="#63788f" stroke-width="2"/>')
            svg.append(f'<circle cx="{b:.2f}" cy="{y}" r="8" fill="#101b29" stroke="{amber}" stroke-width="2"/>')
            svg.append(f'<circle cx="{a:.2f}" cy="{y}" r="5" fill="{teal}"/>')
            label(798,y+5,f'{cache:+.1f}%',teal,16,'end')
            label(926,y+5,f'{same:+.1f}%',amber,16,'end')
    svg.append('<path d="M 30 380 H 930" stroke="#304053"/>')
    label(30,577,'Filled circle   Cached flag vs control                Open circle   Same binary on both sides',muted,14)
    return '\n'.join(svg+['</g>','</svg>',''])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--output', type=Path)
    action.add_argument('--verify', type=Path)
    action.add_argument('--report', type=Path, help='Read a saved summary without the lab')
    parser.add_argument('--plot', type=Path, help='Write a new SVG with --report')
    parser.add_argument('--reference', type=Path, help='Reuse six raw SystemC controls')
    parser.add_argument('--cpu', type=int)
    args = parser.parse_args()
    if args.report:
        result = json.loads(args.report.read_text())
        report(result)
        if args.plot:
            with args.plot.open('x') as out:
                out.write(plot(result))
        return
    if args.plot:
        parser.error('--plot requires --report')
    root = (args.output or args.verify).resolve()
    if args.output:
        cpu = min(os.sched_getaffinity(0)) if args.cpu is None else args.cpu
        prepare(root,args.reference,cpu)
    ref = json.loads((ROOT/'docs/evidence/dispatch.json').read_text())
    obs = study.audit_references(root,bool(args.verify or args.reference))
    check(obs == ref['observations'] and digest(root/'source.alb')==ref['source_sha256']
          and digest(root/'interval-1.dtb')==ref['dtb_sha256'], 'Changed SystemC controls')
    if args.output:
        study.check_irq(root,cpu,ARMS)
        study.timings(root,cpu,plan=schedule,select=select)
    result = study.inspect(root,obs,plan=schedule,arms=ARMS)
    summary = root/'summary.json'
    if args.output:
        summary.write_text(json.dumps(result,indent=2)+'\n')
    else:
        check(result==json.loads(summary.read_text()), 'Changed cache repeat')
    report(result)


if __name__ == '__main__':
    main()
