#!/usr/bin/env python3
"""Bake the Tempelhof visual mesh from Berlin's LoD1 zip. Run only to update the asset.
Needs Shapely 2.1+, pyproj and Python 3.10+. See assets/README.md for sources.
"""
import math
from pathlib import Path
import re
import struct
import sys
import subprocess

from pyproj import Transformer
from shapely import Polygon, constrained_delaunay_triangles, get_parts

project = Transformer.from_crs(25833, 3857, always_xy=True)
origin = (1491904, 6886106)
scale = math.cos(math.radians(52.473))
pos = re.compile(rb'<gml:posList[^>]*>([^<]+)')
shapes = re.compile(rb'<bldg:lod1Solid>(.*?)</bldg:lod1Solid>', re.S)
poly = re.compile(rb'<gml:Polygon[^>]*>(.*?)</gml:Polygon>', re.S)
vertex = struct.Struct('<hhh')


def surface(raw):
    rings = pos.findall(raw)
    if not rings:
        return
    xyz = list(map(float, rings[0].split()))
    if max(xyz[2::3])-min(xyz[2::3]) > .01:
        return
    return xyz[2], rings


def local(ring):
    xyz = list(map(float, ring.split()))
    x, y = project.transform(xyz[0::3], xyz[1::3])
    return [((e-origin[0])*scale, (n-origin[1])*scale) for e, n in zip(x,y)]


def emit(raw, out):
    horizontal = list(filter(None,(surface(face) for face in poly.findall(raw))))
    if len(horizontal)<2:
        return 0
    roof, rings = max(horizontal)
    height = roof-min(horizontal)[0]
    if not 4 < height < 400:
        return 0
    footprint = Polygon(local(rings[0]), [local(r) for r in rings[1:]])
    if footprint.area < 60 or not footprint.is_valid:
        return 0
    radius = math.hypot(*footprint.centroid.coords[0])
    if radius > 3990 or (radius>2500 and (height<10 or footprint.area<170)):
        return 0
    footprint = footprint.simplify(1 if radius < 2000 else 2.5)
    def put(p, z=height):
        out.write(vertex.pack(round(p[0]*8), round(p[1]*8), round(z*8)))
    for face in get_parts(constrained_delaunay_triangles(footprint)):
        for pt in list(face.exterior.coords)[:3]:
            put(pt)
    for outline in [footprint.exterior,*footprint.interiors]:
        points = list(outline.coords)
        for a,b in zip(points,points[1:]):
            put(a,0)
            put(b,0)
            put(b)
            put(a,0)
            put(b)
            put(a)
    return 1


if __name__ == '__main__':
    total = 0
    with Path(sys.argv[2]).open('xb') as out:
        for i in range(387,396):
            for j in range(5811,5819):
                # The Berlin archive uses Deflate64.
                xml = subprocess.check_output(['unzip','-p',sys.argv[1],f'LoD1_{i}_{j}.xml'])
                for solid in shapes.finditer(xml):
                    total += emit(solid[1],out)
        print(total,'solids,',out.tell()//18,'triangles')
