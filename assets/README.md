# Tempelhof scene

The assets are local. The simulator makes no network requests to display a flight. Ground photography, elevation and buildings share the map origin. The [optional Berlin world](../docs/berlin.md) uses the elevations in JSBSim and the roof triangles for clearance and a synthetic airflow model.

## Bare-earth terrain

`tempelhof.dgm` derives from the Berlin Senate's [ATKIS DGM1](https://daten.berlin.de/datensaetze/atkis-dgm-digitales-gelandemodell-fa02f9e1) under [Datenlizenz Deutschland – Zero 2.0](https://www.govdata.de/dl-de/zero-2-0). The [official tile feed](https://gdi.berlin.de/data/dgm1/atom/0.atom) links 2 km × 2 km archives. This build uses the 2025 XYZ files downloaded 28 December 2026. Each 8 m grid vertex takes the nearest 1 m cell centre after transforming the local photographic map back to EPSG:25833. Output is a 769 × 769 row-major array of little-endian unsigned centimetres, beginning in the southwest, with east varying fastest.

Rebuild with Python 3, NumPy and pyproj. Use a fresh directory and output name. The feed changes over time.

```bash
mkdir -p build/dgm
for x in 388 390 392 394; do
    for y in 5810 5812 5814 5816; do
        tile="DGM1_${x}_${y}.zip"
        curl -fSL "https://gdi.berlin.de/data/dgm1/atom/$tile" -o "build/dgm/$tile"
    done
done
python3 tools/terrain.py build/dgm build/new.dgm
cmp build/new.dgm assets/tempelhof.dgm
```

## Berlin imagery and buildings

Both datasets come from Berlin's Senatsverwaltung für Stadtentwicklung, Bauen und Wohnen under [Datenlizenz Deutschland – Zero 2.0](https://www.govdata.de/dl-de/zero-2-0).

- `tempelhof.jpg` is a 4096 × 4096 pixel [2024 TrueDOP](https://daten.berlin.de/datensaetze/digitale-farbige-trueorthophotos-2024-dop20rgbi-wms-de71f450) crop. The [WMS request](https://gdi.berlin.de/services/wms/truedop_2024?SERVICE=WMS&VERSION=1.1.1&REQUEST=GetMap&LAYERS=truedop_2024&STYLES=&SRS=EPSG:3857&BBOX=1486859,6881061,1496949,6891151&WIDTH=4096&HEIGHT=4096&FORMAT=image/jpeg) covers about 6.15 km per side at the airfield. Track displays the north-up image. Chase samples it on the ground and rooftops, with a fade at the boundary.
- `berlin.mesh` contains 274,051 triangles derived from 22,277 selected solids in [Berlin's LoD1 model](https://gdi.berlin.de/geonetwork/srv/api/records/4a698e2a-fdba-3ef8-aa85-356b75083b85). A solid may be one part of a building. The aerial survey and the simplified city can disagree in position, height and date.

To rebuild the mesh, download the [LoD1 archive](https://gdi.berlin.de/data/a_lod1/atom/LoD1.zip) and use Python 3.10+, Shapely 2.1+, pyproj and an `unzip` with Deflate64 support. Run from the repository root with a fresh output filename.

```bash
python3 tools/city.py LoD1.zip build/berlin-new.mesh
```

The [converter](../tools/city.py) extracts 72 tiles, transforms EPSG:25833 to EPSG:3857, subtracts the projected centre (1491904, 6886106) and scales by the cosine of 52.473° latitude. It filters small and distant structures, simplifies footprints, triangulates roofs around courtyards and extrudes walls onto a common datum. The file is a headerless list of triangles. Each vertex is a little-endian signed 16-bit east, north, up triple in eighths of a metre.

## Sky and aircraft

- `evening_road_01_puresky_4k.hdr` is [Evening Road 01 (Pure Sky)](https://polyhaven.com/a/evening_road_01_puresky) by Sergej Majboroda with sky edits by Jarod Guest. [4K HDR download](https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/4k/evening_road_01_puresky_4k.hdr) · [Poly Haven CC0](https://polyhaven.com/license). The sky is static. Cloud position, sunlight, haze and illuminated windows are artistic choices.
- The [Cub geometry](../world/scene/cub.cpp) and [paint and lighting](../world/scene/scene.glsl) were made for this project. The optical propeller disc, seams and proportions are illustrative. Applied inputs animate the hinged surfaces with the angular ranges of the [pinned JSBSim Cub](https://github.com/JSBSim-Team/jsbsim/blob/66f7fafc07fe13e7ede9db20873030fed2881713/aircraft/J3Cub/Systems/Conventional%20Controls.xml). This geometry has no influence on forces, sensor outputs or the recording.

## Local asset checksums

The headless tests verify the four assets against the [original checksums](SHA256SUMS). From the repository root run

```bash
(cd assets && sha256sum --check SHA256SUMS)
```
