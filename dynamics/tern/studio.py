"""Blender 4.3 headless design study. Dimensions are metres, nose at the origin."""
import json
from math import sin, cos, pi, sqrt, radians, tan
from pathlib import Path
import sys

import bpy
import bmesh
from mathutils import Vector

dest = Path(sys.argv[sys.argv.index('--')+1]).resolve()
dest.mkdir(parents=True,exist_ok=False)
d = json.loads(Path(__file__).with_name('design.json').read_text())
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene


def finish(name, rgb, rough=.35, metal=0.):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*rgb,1)
    mat.use_nodes = True
    shader = mat.node_tree.nodes.get('Principled BSDF')
    shader.inputs['Base Color'].default_value = mat.diffuse_color
    shader.inputs['Roughness'].default_value = rough
    shader.inputs['Metallic'].default_value = metal
    return mat


white = finish('Porcelain coating',(.85,.89,.90),.29,.08)
orange = finish('Signal vermilion',(.98,.088,.012),.29,.06)
ink = finish('Midnight blue',(.017,.041,.070),.30,.26)
black = finish('Carbon composite',(.009,.015,.022),.30,.34)
rubber = finish('Tread',(.012,.014,.017),.68)
steel = finish('Machined alloy',(.47,.52,.56),.23,.86)
smoke = finish('Hatch',(.038,.081,.11),.19,.44)
seam = finish('Panel joints',(.077,.105,.122),.54)
green = finish('Starboard',(.03,.81,.39),.18)
red = finish('Port',(.95,.021,.015),.18)


def paint(obj, name, mat):
    obj.name = name
    obj.data.materials.append(mat)
    if obj.type=='MESH':
        for poly in obj.data.polygons:
            poly.use_smooth=True
    return obj


def loft(name, rings, mat):
    n = len(rings[0])
    faces = [(a*n+i,a*n+(i+1)%n,(a+1)*n+(i+1)%n,(a+1)*n+i)
             for a in range(len(rings)-1) for i in range(n)]
    faces += [tuple(reversed(range(n))),tuple(range((len(rings)-1)*n,len(rings)*n))]
    mesh=bpy.data.meshes.new(name)
    mesh.from_pydata([pt for ring in rings for pt in ring],[],faces)
    bm=bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces))
    bm.to_mesh(mesh)
    bm.free()
    obj=bpy.data.objects.new(name,mesh)
    scene.collection.objects.link(obj)
    paint(obj,name,mat)
    for edge in mesh.edges:
        a,b = edge.vertices
        if a//n == b//n and a//n in (0,len(rings)-1):
            edge.use_edge_sharp=True
    for poly in obj.data.polygons:
        if len(poly.vertices)>4:
            poly.use_smooth=False
    return obj


def ball(name, center, size, mat):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=32,ring_count=16,location=center)
    bpy.context.object.scale=size
    return paint(bpy.context.object,name,mat)


def rod(name,a,b,r,mat):
    delta=Vector(b)-Vector(a)
    bpy.ops.mesh.primitive_cylinder_add(vertices=24,radius=r,depth=delta.length,location=Vector(a)+delta*.5)
    obj=paint(bpy.context.object,name,mat)
    obj.rotation_euler=delta.to_track_quat('Z','Y').to_euler()
    return obj


def label(text,center,rot,size,mat):
    bpy.ops.object.text_add(location=center,rotation=rot)
    obj=paint(bpy.context.object,text,mat)
    obj.data.body=text
    obj.data.size=size
    obj.data.align_x='CENTER'
    obj.data.align_y='CENTER'
    obj.data.space_character=1.13
    obj.data.extrude=.00015
    bpy.ops.object.convert(target='MESH')
    if rot[0]==0:
        # Project the lettering onto the cambered upper skin.
        obj=bpy.context.object
        bm=bmesh.new()
        bm.from_mesh(obj.data)
        bmesh.ops.triangulate(bm,faces=list(bm.faces))
        bmesh.ops.subdivide_edges(bm,edges=list(bm.edges),cuts=5,use_grid_fill=True)
        bm.to_mesh(obj.data)
        bm.free()
        transform=obj.matrix_world
        for vertex in obj.data.vertices:
            v=transform @ vertex.co
            s=abs(v.y)/1.2
            chord=.34-.14*s
            u=.25+(v.x-.54)/chord
            v.z=point('wing',1,s,u,1)[2]+.0007+vertex.co.z
            vertex.co=transform.inverted() @ v


# Elliptical sections, with an upswept lower rear shell.
stations=[(.068,.048,0),(.09,.058,0),(.14,.07,0),(.22,.082,0),
          (.32,.09,0),(.48,.09,0),(.59,.086,.004),(.68,.078,.008),
          (.78,.056,.016),(.88,.034,.021),(.97,.023,.023)]
def shell(name, stations, mat, bottom=-pi, top=pi, bulge=0):
    def ring(x,r,z):
        return [(x,(r+bulge)*cos(t),z+(r*1.12+bulge)*sin(t)) for t in
                (bottom+(top-bottom)*i/48 for i in range(49))]
    loft(name,[ring(*s) for s in stations],mat)

shell('Lower pod',stations,ink,-pi,0)
shell('Upper pod',stations,white,0,pi)
shell('Waterline',stations,orange,-.096,.021,.0007)
shell('Motor ring',[(.065,.047,0),(.07,.049,0)],steel)
shell('Battery hatch',stations[3:6],smoke,.54,pi-.54,.0012)
shell('Hatch seal',[(.217,.082,0),(.222,.082,0)],black,.54,pi-.54,.0016)
shell('Aft fairing',[(.915,.031,.022),(.95,.026,.022),(.99,.025,.022)],orange)
shell('Tapered boom',[(.96,.024,.022),(1.39,.018,.03),(1.5,.012,.03),(d['length_m'],.001,.03)],black)
shell('Tail cuff',[(1.25,.022,.029),(1.27,.026,.029),(1.43,.026,.03),(1.52,.012,.03)],white)
for x,r in [(.188,.078),(.199,.079),(.21,.081)]:
    for side in (-1,1):
        ball('Cooling slot',(x,side*r*.93,.031),(.003,.003,.014),black)
for side in (-1,1):
    for x,r in [(.25,.084),(.32,.09),(.407,.09)]:
        ball('Flush fastener',(x,side*.824*r,.655*r),(.0024,.0024,.0024),steel)
    rod('Boom pin',(1.03,side*.021,.021),(1.05,side*.021,.021),.0025,steel)
    ball('Static port',(.425,side*.089,.014),(.002,.002,.002),black)
ball('Wing saddle',(.589,0,.082),(.157,.084,.032),white)
ball('GNSS radome',(.61,0,.132),(.043,.043,.012),white)

# A 12% cambered section for the wing, symmetric 8.5% sections for the tail.
# These profiles define the visual loft only. The force model is documented separately.
def point(part,side,s,u,face):
    spec=d[part]
    chord=spec['root']+(spec['tip']-spec['root'])*s
    x=spec['quarter_x']+(u-.25)*chord
    t=spec.get('thickness',.085)
    thickness=5*t*(.2969*sqrt(u)-.1260*u-.3516*u*u+.2843*u**3-.1015*u**4)
    if part=='fin':
        return x+.115*s,face*chord*thickness,.031+s*spec['height']
    y=side*spec['span']*s*.5
    camber=0
    if part=='wing':
        camber=.02*(.8*u-u*u)/.16 if u<.4 else .02*(.2+.8*u-u*u)/.36
    z=spec['z']+abs(y)*tan(radians(spec.get('dihedral_deg',0)))
    z+=chord*(camber+face*thickness-(u-.25)*tan(radians(spec.get('incidence_deg',0))))
    return x,y,z


def surface(part,side,start,end,leading,trailing,mat,name):
    def ring(s):
        return [point(part,side,s,leading+(trailing-leading)*(1-cos(pi*i/32))/2,face)
                for face,seq in [(1,range(33)),(-1,range(32,0,-1))] for i in seq]
    loft(name,[ring(start),ring(end)],mat)


for part in ['wing','tail','fin']:
    for side in ([1] if part=='fin' else [-1,1]):
        hinge={'wing':.745,'tail':.69,'fin':.66}[part]
        joints=[0,.075,.22,.46,.463,.766,.794,.812,.84,.954,.958,1]
        for lo,hi in zip(joints,joints[1:]):
            mid=(lo+hi)/2
            color=white
            if .766<mid<.794: color=ink
            if mid>.812: color=orange
            if part=='fin' and mid<.766: color=ink
            if hi-lo<.005: color=seam
            hinged=(part!='wing' or .463<mid<.954) and mid>.075
            surface(part,side,lo,hi,0,hinge-.002 if hinged else 1,color,part)
            if hinged:
                surface(part,side,lo,hi,hinge-.002,hinge+.005,black,'Hinge gap')
                surface(part,side,lo,hi,hinge+.005,1,color,{'wing':'Aileron','fin':'Rudder','tail':'Elevator'}[part])
        for frac in ([.54,.69,.89] if part=='wing' else [.28,.58]):
            a=point(part,side,frac,hinge-.018,1)
            b=point(part,side,frac,hinge+.025,1)
            rod('Hinge',a,b,.0016,steel)

for side in (-1,1):
    ball('Wingtip position lens',point('wing',side,.998,.16,1),(.014,.007,.006),green if side==1 else red)
    for s in [.15,.37,.52,.70]:
        ball('Access fastener',point('wing',side,s,.61,1),(.002,.002,.0016),steel)
    base=point('wing',side,.59,.65,1)
    ball('Servo cover',base,(.024,.016,.004),white)
    rod('Control link',base,point('wing',side,.59,.84,1),.0014,steel)

# Offset pitot is clear of the propeller disc.
pitot=point('wing',-1,.69,.03,-1)
rod('Probe boot',pitot,(.418,pitot[1],pitot[2]),.006,black)
rod('Pitot tube',(.418,*pitot[1:]),(.313,*pitot[1:]),.0028,steel)
rod('Probe mouth',(.313,*pitot[1:]),(.309,*pitot[1:]),.0029,black)
label('TERN',(.575,-.728,.156),(0,0,-pi/2),.11,ink)
label('A1',(.587,.705,.164),(0,0,-pi/2),.097,ink)
label('01',(1.44,-.011,.209),(pi/2,0,0),.059,white)

# Propeller disc at station 55 mm. Geometric pitch decreases toward the tip.
shell('Spinner',[(0,.001,0),(.005,.015,0),(.014,.026,0),(.032,.039,0),(.052,.045,0),(.064,.046,0)],orange)
for side in (-1,1):
    def blade(r):
        theta=1.992
        chord=.015+.024*sin(pi*r/.2286)
        twist=.82-.65*r/.2286
        pts=[]
        for i in range(24):
            a=2*pi*i/24
            u,v=chord*cos(a)*.5,.0029*sin(a)
            x=.055+v*cos(twist)-u*sin(twist)
            y=u*cos(twist)+v*sin(twist)
            pts.append((x,side*(r*cos(theta)-y*sin(theta)),side*(r*sin(theta)+y*cos(theta))))
        return pts
    loft('Propeller blade',[blade(i/1000) for i in range(33,215)],black)
    loft('Propeller tip',[blade(.214),blade(.2286)],orange)

for x,y,r in [(.243,0,.048),(.65,-.27,.061),(.65,.27,.061)]:
    z=r-.32
    side=1 if y>=0 else -1
    hub=(x,y-side*.018,z)
    leg=(x-.04,y*.86,z+.08)
    rod('Gear strut',(x-.048,y*.17,-.045),leg,.009,black)
    rod('Oleostrut',leg,hub,.006,steel)
    rod('Axle',(x,y-.025,z),(x,y+.025,z),.004,steel)
    bpy.ops.mesh.primitive_torus_add(major_radius=r*.74,minor_radius=r*.26,
                                    major_segments=56,minor_segments=20,
                                    location=(x,y,z),rotation=(pi/2,0,0))
    paint(bpy.context.object,'Tire',rubber)
    for radius,material,width in [(r*.52,steel,.012),(r*.39,ink,.013),(r*.17,orange,.014)]:
        rod('Wheel hub',(x,y-width,z),(x,y+width,z),radius,material)

# Export only aircraft geometry. The lighting rig and floor are for the plate.
bpy.ops.export_scene.gltf(filepath=str(dest/'Tern-A1.glb'),export_format='GLB',export_apply=True)
bpy.ops.mesh.primitive_plane_add(size=200,location=(0,0,-.32))
paint(bpy.context.object,'Studio floor',finish('Frost',(.52,.61,.68),.7))
scene.world=bpy.data.worlds.new('Studio sky')
scene.world.use_nodes=True
scene.world.node_tree.nodes['Background'].inputs[0].default_value=(.51,.64,.78,1)
scene.world.node_tree.nodes['Background'].inputs[1].default_value=.55
target=Vector((.68,0,.055))
for pos,power,size,rgb in [((-2,-3,4),240,3,(1,.91,.82)),((2,2,3),240,2,(.86,.94,1)),((0,3,1),80,2,(1,.88,.72))]:
    bpy.ops.object.light_add(type='AREA',location=pos)
    lamp=bpy.context.object
    lamp.data.energy=power
    lamp.data.size=size
    lamp.data.color=rgb
    lamp.rotation_euler=(target-lamp.location).to_track_quat('-Z','Y').to_euler()
bpy.ops.object.camera_add(location=(-2.4,-4.2,2.65))
cam=scene.camera=bpy.context.object
cam.data.type='ORTHO'
cam.data.ortho_scale=2.39
cam.rotation_euler=(target-cam.location).to_track_quat('-Z','Y').to_euler()
scene.render.engine='CYCLES'
scene.cycles.samples=56
scene.cycles.use_denoising=False
scene.render.resolution_x=1440
scene.render.resolution_y=960
scene.render.resolution_percentage=100
scene.render.image_settings.file_format='JPEG'
scene.render.image_settings.quality=94
scene.render.filepath=str(dest/'Tern-A1.jpg')
bpy.ops.wm.save_as_mainfile(filepath=str(dest/'Tern-A1.blend'))
bpy.ops.render.render(write_still=True)
# Orthographic plan for the design review, with the nose pointing up.
cam.location=(.78,0,4)
cam.rotation_euler=(0,0,pi/2)
cam.data.ortho_scale=2.74
scene.cycles.samples=24
scene.render.filepath=str(dest/'Tern-plan.jpg')
bpy.ops.render.render(write_still=True)
