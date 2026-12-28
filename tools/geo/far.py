"""The land and sea around the playable coast, out to the horizon: mid_60m and far_240m.

uv run python tools/geo/far.py [download|process|pictures] after tools/geo/run; no argument does all.
"""

import io
import subprocess
import sys
from pathlib import Path

import build
import look
import numpy as np
import sources
from PIL import Image
from scipy import ndimage

# west, south, east, north (outer edges, local metres) and cell. All multiples of 240.
MID = (-34080, -34080, 25920, 25920, 60)
FAR = (-126720, -126720, 119040, 119040, 240)
AREAS = {"mid_60m": MID, "far_240m": FAR}
# The data is flat. Whoever draws it lowers every point by d*d*CURVATURE, d = metres from the eye:
# the curve of the earth (mean radius) less the usual bending of light in the air (k = 0.13).
EARTH_RADIUS = 6_371_000
CURVATURE = (1 - 0.13) / (2 * EARTH_RADIUS)
# IGN ground models: native cell, outer north-west corner of the grid in EPSG:25830.
MODELS = {
    "mid_60m": ("Elevacion25830_25", 25.0, (-19487.5, 4865712.5)),
    "far_240m": ("Elevacion25830_200", 200.0, (-19700.0, 4865900.0)),
}
WATER = (45, 70, 90)
# The far mosaic has clouds over Asturias; up close, white is roofs and sand and stays.
CLOUD = {"mid_60m": 245, "far_240m": 120}


def outside_box(east, north, area):
    """Metres from the box of a finer raster; 0 inside."""
    west, south, right, top, _ = area
    dx = np.maximum(np.maximum(west - east, east - right), 0)
    dy = np.maximum(np.maximum(south - north, north - top), 0)
    return np.hypot(dx, dy)


def at(raster, area, east, north):
    """Bilinear value of a raster at local points."""
    es, ns = build.centres(area)
    cell = area[4]
    rowcol = ((ns[0] - north) / cell, (east - es[0]) / cell)
    return ndimage.map_coordinates(raster, rowcol, order=1, mode="nearest")


def smoothed(raster, area, cell):
    """A fine raster made ready to be sampled with a coarser cell."""
    return ndimage.gaussian_filter(raster, 0.3 * cell / area[4])


def surround(raster, area, fine, fine_area, band):
    """Take the finer raster where it is. Around it, the step found at its edge is added to this one
    and dies out over band metres: no step, and no smeared copy of the edge."""
    es, ns = np.meshgrid(*build.centres(area))
    share = build.smoothstep(outside_box(es, ns, fine_area) / band).astype("f4")
    fes, fns = build.centres(fine_area)
    near = (es.clip(fes[0], fes[-1]), ns.clip(fns[-1], fns[0]))
    level = smoothed(fine, fine_area, area[4])
    step = at(level, fine_area, *near) - at(raster, area, *near)
    outer = raster + step * (1 - share)
    return np.where(share > 0, outer, at(level, fine_area, es, ns)).astype("f4")


def raw(name, area):
    """Height of the ground model at every pixel; 0 where the model has nothing: the sea."""
    coverage, cell, corner = MODELS[name]
    es, ns = np.meshgrid(*build.centres(area))
    x, y = build.local(build.TO_UTM30, es, ns)
    grid = sources.wcs(
        sources.MDT, coverage, (x.min(), y.min(), x.max(), y.max()), cell, corner
    )
    height = np.maximum(grid.data, 0)  # no-data is negative
    # Average before picking one point in every few.
    height = ndimage.uniform_filter(height, max(1, round(area[4] / cell)))
    return ndimage.map_coordinates(
        height, grid.rowcol(x, y), order=1, mode="constant"
    ).astype("f4")


def sea_depth():
    """EMODnet mean depth over the far area and its (west, north, step) in degrees."""
    west, south, east, north, _ = FAR
    es, ns = np.meshgrid(
        np.linspace(west - 2000, east + 2000, 9),
        np.linspace(south - 2000, north + 2000, 9),
    )
    lon, lat = build.local(build.TO_LONLAT, es, ns)
    west, south, east, north = lon.min(), lat.min(), lon.max(), lat.max()
    params = "service=WCS&version=2.0.1&request=GetCoverage&coverageId=emodnet__mean&format=image/tiff"
    url = f"{sources.EMODNET}?{params}&subset=Lat({south:.3f},{north:.3f})&subset=Long({west:.3f},{east:.3f})"
    image = Image.open(io.BytesIO(sources.fetch(url, sources.DATA / "emodnet_far.tif")))
    affine = image.tag_v2[34264]  # GeoTIFF ModelTransformation
    return np.maximum(-np.array(image, "f4"), 1.5), (affine[3], affine[7], affine[0])


def with_sea(height, area, depth_at):
    """(height, distance to the shoreline) with the sea floor put under the water."""
    cell = area[4]
    land = build.drop_specks(height > 0.5, 2)
    distance = build.signed_distance(land, cell)
    depth, (west, north, step) = depth_at
    es, ns = np.meshgrid(*build.centres(area))
    lon, lat = build.local(build.TO_LONLAT, es, ns)
    rowcol = ((north - lat) / step - 0.5, (lon - west) / step - 0.5)
    depth = ndimage.map_coordinates(depth, rowcol, order=1, mode="nearest")
    return build.with_sea_floor(height, distance, depth), distance


def mosaic():
    """{name: (height, distance)}: each takes the finer raster inside and is level with it at the join."""
    depth = sea_depth()
    mid = with_sea(raw("mid_60m", MID), MID, depth)
    far = with_sea(raw("far_240m", FAR), FAR, depth)
    coast = [build.load(n)[0] for n in ("coast_16m", "coast_16m_coastdist")]
    mid = [
        surround(m, MID, c, build.COAST, 3000) for m, c in zip(mid, coast, strict=True)
    ]
    far = [surround(f, FAR, m, MID, 3000) for f, m in zip(far, mid, strict=True)]
    # The outer 3 km of mid become exactly what far says there.
    mid = [
        build.match_border(m, MID, f, FAR, 3000) for m, f in zip(mid, far, strict=True)
    ]
    return {"mid_60m": mid, "far_240m": far}


def process():
    build.DERIVED.mkdir(parents=True, exist_ok=True)
    for name, (height, distance) in mosaic().items():
        build.save(name, height, AREAS[name])
        build.save(name + "_coastdist", distance, AREAS[name])


def photo(name):
    """PNOA over the area; at these scales the service answers with its satellite mosaic."""
    box = [side + build.ORIGIN[i % 2] for i, side in enumerate(AREAS[name][:4])]
    return sources.orthophoto(name, box, (2048, 2048))


def recolour(image, distance, cloud):
    """The photo with one water colour, the service leaves the open sea white, and with what is
    brighter than cloud (0-255, in all three channels) on land filled from around it."""
    rgb = np.array(image, "f4")
    wet = np.asarray(Image.fromarray(distance).resize(image.size, 1)) > 0
    white = ndimage.binary_dilation((rgb.min(-1) > cloud) & ~wet, iterations=3)
    clear = (~wet & ~white).astype("f4")
    weight = ndimage.gaussian_filter(clear, 8)
    for i in range(3):
        around = ndimage.gaussian_filter(rgb[..., i] * clear, 8) / (weight + 1e-6)
        rgb[..., i] = np.where(white, around, rgb[..., i])
    rgb[wet] = WATER
    return Image.fromarray(rgb.clip(0, 255).astype("u1"))


def pictures():
    look.SHOTS.mkdir(parents=True, exist_ok=True)
    for name, area in AREAS.items():
        height, _ = build.load(name)
        distance, _ = build.load(name + "_coastdist")
        colour = recolour(photo(name), distance, CLOUD[name])
        colour.save(build.DERIVED / f"{name}_ortho.png")
        shade = look.hillshade(height, area[4])
        grey = np.repeat((shade * 255).astype("u1")[..., None], 3, -1)
        grey[distance > 0] = grey[distance > 0] * (0.5, 0.7, 0.9)
        Image.fromarray(grey).save(look.SHOTS / f"{name}_hillshade.png")


def download():
    for name, area in AREAS.items():
        raw(name, area)
        photo(name)
    sea_depth()


if __name__ == "__main__":
    steps = {"download": download, "process": process, "pictures": pictures}
    if len(sys.argv) > 1:
        steps[sys.argv[1]]()
    else:  # only the processing takes the machine-wide lock
        download()
        root = Path(__file__).parents[2]
        heavy = [str(root / "scripts/heavy"), "6", "geo-far"]
        subprocess.run([*heavy, sys.executable, __file__, "process"], check=True)
        pictures()
