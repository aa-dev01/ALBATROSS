"""SI design estimates, with longitudinal stations measured aft from the spinner tip."""
import json
from pathlib import Path

design = json.loads(Path(__file__).with_name('design.json').read_text())


def properties(d):
    boxes = d['mass_boxes_kg_m']
    mass = sum(m for _,m,*_ in boxes)
    x,z = (sum(row[1]*row[i] for row in boxes)/mass for i in (2,3))
    # Uniform, laterally centred boxes with parallel-axis offsets.
    xx = yy = zz = xz = 0.
    for _,m,u,v,l,b,h in boxes:
        xx += m*((b*b+h*h)/12 + (v-z)**2)
        yy += m*((l*l+h*h)/12 + (u-x)**2 + (v-z)**2)
        zz += m*((l*l+b*b)/12 + (u-x)**2)
        xz += m*(u-x)*(v-z)
    w = d['wing']
    root,tip,span = w['root'],w['tip'],w['span']
    area = (root+tip)*span/2
    chord = 2/3*(root**2+root*tip+tip**2)/(root+tip)
    tail,fin = d['tail'],d['fin']
    horizontal = (tail['root']+tail['tip'])*tail['span']/2
    vertical = (fin['root']+fin['tip'])*fin['height']/2
    return dict(mass=mass, cg_x=x, cg_z=z, ixx=xx, iyy=yy, izz=zz, ixz=xz,
                area=area, chord=chord, aspect=span**2/area, loading=mass/area,
                cg_mac=.25+(x-w['quarter_x'])/chord, horizontal=horizontal, vertical=vertical,
                vh=horizontal*(tail['quarter_x']-w['quarter_x'])/(area*chord),
                vv=vertical*(fin['quarter_x']-w['quarter_x'])/(area*span))


if __name__ == '__main__':
    print(json.dumps(properties(design), indent=2))
