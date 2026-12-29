#!/usr/bin/env python3
"""Bake Berlin DGM1 xyz tiles to the Tempelhof scene grid. See assets/README.md."""
from pathlib import Path
import sys
import zipfile

import numpy as np
from pyproj import Transformer


def bake(directory):
    axis = np.arange(-3072, 3073, 8, dtype=float)
    scale = np.cos(np.deg2rad(52.473))
    x, y = np.meshgrid(axis/scale + 1491904, axis/scale + 6886106)
    east, north = Transformer.from_crs(3857, 25833, always_xy=True).transform(x, y)
    result = np.full(x.shape, np.nan)
    for i in range(388, 396, 2):
        for j in range(5810, 5818, 2):
            name = directory / f'DGM1_{i}_{j}.zip'
            print(name, flush=True)
            with zipfile.ZipFile(name) as archive:
                file, = archive.namelist()
                data = archive.read(file)
            # South to north rows, west to east cells. The source coordinates
            # are centres. Keep the nearest 1 m sample at each 8 m vertex.
            col = np.floor(east - i*1000).astype(int)
            row = np.floor(north - j*1000).astype(int)
            inside = (col >= 0) & (col < 2000) & (row >= 0) & (row < 2000)
            if len(data) != 4_000_000 * 30:
                raise ValueError(f'Unexpected xyz layout in {name}')
            records = np.frombuffer(data, 'S30').reshape(2000, 2000)[row[inside], col[inside]]
            values = np.array([s.split() for s in records], dtype=float)
            if not (np.all(values[:, 0] == np.floor(east[inside]) + .5) and
                    np.all(values[:, 1] == np.floor(north[inside]) + .5)):
                raise ValueError('Wrong tile or axis order')
            result[inside] = values[:, 2]
    if not np.all((result > 0) & (result < 200)):
        raise ValueError('Missing or implausible elevation')
    print('DGM min / origin / max', result.min(), result[384, 384], result.max())
    return np.rint(result * 100).astype('<u2')


if __name__ == '__main__':
    grid = bake(Path(sys.argv[1]))
    with Path(sys.argv[2]).open('xb') as f:
        grid.tofile(f)
