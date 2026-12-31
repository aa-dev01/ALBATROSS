"""Cross-check four native demo tapes against the pulse bench and measured SPI excerpt."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from rig import Case, CASES, EVIDENCE, STEP, audit_excerpt, check, prepare

build = Path(sys.argv[1])
exe = build/'albatross'


def run(*args,ok=True):
    result = subprocess.run([exe,*args],capture_output=True,timeout=30)
    check((result.returncode==0)==ok,str(result.stderr[:200]))


def unpack(token):
    return struct.unpack('>d',int(token,16).to_bytes(8,'big'))[0]


with tempfile.TemporaryDirectory() as work:
    for key,option in [('clean','--record-tern'),('lost','--record-tern-loss'),
                       ('timeout','--record-tern-timeout'),('reenable','--record-tern-reenable')]:
        case = CASES[key] if key in CASES else Case(right=key)
        path = Path(work)/(key+'.alb')
        run(option,path)
        run('--check',path)
        header,*rows,end = path.read_text().splitlines()
        check(header.startswith('ALBATROSS-3 JSBSim-1.3.3-66f7fafc/Tern-A1/') and
              len(rows)==2000 and end=='END 2000','Wrong Tern tape')
        trial = prepare(build,case)
        if key in CASES:
            detail = audit_excerpt(build,case,json.loads((EVIDENCE/(key+'.json')).read_text()))
            check(trial['imu'][207*STEP][0]==detail['gyro']['207'],'Different captured gyro')
        for r,line in zip(trial['rows'],rows,strict=True):
            fields = line.split()
            check(int(fields[0])==r['tick'],'Wrong tick')
            names = ('pitch roll yaw throttle lat_deg lon_deg asl_m agl_m bank_rad pitch_rad '
                     'heading_rad tas_mps vn ve vd p_rad_s q_rad_s r_rad_s').split()
            columns = dict(enumerate(names,6))
            columns.update({29:'left_norm',30:'right_norm',34:'shaft_w',37:'rpm',38:'thrust_n'})
            for i,name in columns.items():
                # The design bench emits 15 significant decimal digits.
                check(float(format(unpack(fields[i]),'.15g'))==r[name],f"{key} tick {fields[0]} {name}")
            check(abs(177.6-unpack(fields[36])-r['remaining_wh'])<1e-9,'Wrong energy')
        if key=='clean':
            reference = rows
        else:
            check(rows[:200]==reference[:200] and rows[200]!=reference[200],'Wrong first change')
        if key=='timeout':
            tripped = rows
        if key=='reenable':
            check(rows[:216]==tripped[:216] and rows[216]!=tripped[216],'Wrong restart tick')
        for column in (29,30):
            fields = rows[205].split()
            fields[column]='3ff0000000000000'
            damaged = rows.copy()
            damaged[205]=' '.join(fields)
            path.write_text('\n'.join([header,*damaged,end,'']))
            run('--check',path,ok=False)
