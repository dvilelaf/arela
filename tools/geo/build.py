"""Terrain rasters of the coast in the format of docs/formats.md. Run everything with tools/geo/run."""

import json
import os
import sys
from pathlib import Path

import lidar
import look
import numpy as np
import sources
from PIL import Image, ImageDraw
from pyproj import Transformer
from scipy import ndimage

ORIGIN = (587000, 4845000)  # EPSG:25829
# ARELA_DERIVED: another folder, to try new data without touching what the game uses.
DERIVED = Path(os.environ.get("ARELA_DERIVED") or sources.CACHE / "derived")
LONLAT = (-8.25, 43.5, -7.7, 43.95)
# The 5 m ground model ends at this northing of EPSG:25830; its last rows are damaged.
CUT = 4856420
# west, south, east, north (outer edges, local metres) and cell. Multiples of 16, so that they nest.
COAST = (-18000, -18000, 10000, 8000, 16)
CORE = (-4000, -5600, 6000, 4400, 4)
LIMO = (-448, -1000, 1552, 1000, 1)
SUFFIXES = ("", "_coastdist")
TO_UTM30 = Transformer.from_crs(25829, 25830, always_xy=True)
TO_LONLAT = Transformer.from_crs(25829, 4258, always_xy=True)


def local(transformer, east, north):
    return transformer.transform(east + ORIGIN[0], north + ORIGIN[1])


def centres(area):
    west, south, east, north, cell = area
    return np.arange(west + cell / 2, east, cell), np.arange(
        north - cell / 2, south, -cell
    )


def smoothstep(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)


def bare(surface, objects):
    """Ground from a surface model: take off vegetation and buildings, then smooth what was under.
    Not on steep ground: there the plants are low and the object model is mostly mistakes."""
    rows, cols = np.indices(surface.data.shape, "f4")
    x = surface.x0 + (cols + 0.5) * surface.cell
    y = surface.y0 - (rows + 0.5) * surface.cell
    tall = ndimage.uniform_filter(objects.data, 3)
    tall = ndimage.map_coordinates(tall, objects.rowcol(x, y), order=1, mode="nearest")
    gentle = look.slope(ndimage.gaussian_filter(surface.data, 3), surface.cell) < 30
    covered = ndimage.binary_dilation(tall > 0.5) & gentle
    ground = np.where(covered, surface.data - np.maximum(tall, 0), surface.data)
    trust = np.where(covered, 0.05, 1).astype("f4")
    smooth = ndimage.gaussian_filter(ground * trust, 2) / ndimage.gaussian_filter(
        trust, 2
    )
    return sources.Grid(
        np.where(covered, smooth, ground), surface.x0, surface.y0, surface.cell
    )


class Coast:
    """Height and distance to the shoreline at any point, from the cached downloads."""

    points = (
        None  # the raster of 1 m drawn from the LiDAR, used by the finest raster only
    )

    def __init__(self):
        west, south, east, north, _ = COAST
        x, y = local(
            TO_UTM30, *np.meshgrid([west - 200, east + 200], [south - 200, north + 200])
        )
        box = (x.min(), y.min(), x.max(), y.max())
        self.ground = sources.ground_5m(box)
        north_box = (box[0], CUT - 2000, box[2], box[3])
        surface = sources.surface_5m(north_box)
        self.surface = bare(surface, sources.objects(north_box))
        for grid in (self.ground, self.surface):  # cubic interpolation: no 5 m facets
            grid.data = ndimage.spline_filter(grid.data, output=np.float32)
        self.shore = []
        for line in sources.shoreline(LONLAT):
            e, n = Transformer.from_crs(4258, 25829, always_xy=True).transform(*line.T)
            self.shore.append(np.column_stack((e - ORIGIN[0], n - ORIGIN[1])))
        depth, self.floor_at = sources.sea_floor(LONLAT)
        wet = (depth < -1).astype("f4")
        filled = ndimage.gaussian_filter(-depth * wet, 1.5) / (
            ndimage.gaussian_filter(wet, 1.5) + 1e-6
        )
        self.depth = np.maximum(filled, 1.5)

    def ground_and_source(self, east, north):
        """Measured height, and how much of it comes from the surface model (0 to 1)."""
        x, y = local(TO_UTM30, east, north)
        share = smoothstep((y - CUT + 100) / 100).astype("f4")
        heights = [
            ndimage.map_coordinates(
                g.data, g.rowcol(x, y), order=3, prefilter=False, mode="nearest"
            )
            for g in (self.ground, self.surface)
        ]
        return heights[0] * (1 - share) + heights[1] * share, share

    def sample(self, area, margin):
        """(height, distance) rasters. margin: cells of context around the area for the distances."""
        west, south, east, north, cell = area
        m = margin * cell
        es, ns = centres((west - m, south - m, east + m, north + m, cell))
        height = np.empty((len(ns), len(es)), "f4")
        noise, depth = np.empty_like(height), np.empty_like(height)
        for i in range(0, len(ns), 256):
            e, n = np.meshgrid(es, ns[i : i + 256])
            height[i : i + 256], share = self.ground_and_source(e, n)
            noise[i : i + 256] = (
                0.5 + 1.5 * share
            )  # waves are part of the surface model
            lon, lat = local(TO_LONLAT, e, n)
            w, top, step = self.floor_at
            at = ((top - lat) / step - 0.5, (lon - w) / step - 0.5)
            depth[i : i + 256] = ndimage.map_coordinates(
                self.depth, at, order=1, mode="nearest"
            )
        dry = height > noise
        if self.points and cell == 1:
            self.use_points(height, dry, es[0], ns[0])
        land = drop_specks(
            shore_mask(self.shore, dry, es[0], ns[0], cell) | dry, 100 / cell**2
        )
        distance = signed_distance(land, cell)
        height = with_sea_floor(height, distance, depth)
        keep = np.s_[margin : len(ns) - margin, margin : len(es) - margin]
        return height[keep], distance[keep]

    def use_points(self, height, dry, east0, north0):
        """Puts the LiDAR in the two rasters where it reaches."""
        better, water = self.points
        top, left = round(north0 - lidar.NORTH + 0.5), round(lidar.WEST + 0.5 - east0)
        rows = slice(max(top, 0), min(top + better.shape[0], height.shape[0]))
        cols = slice(max(left, 0), min(left + better.shape[1], height.shape[1]))
        part = np.s_[
            rows.start - top : rows.stop - top, cols.start - left : cols.stop - left
        ]
        height[rows, cols] = better[part]
        dry[rows, cols] = ~water[part] & (better[part] > 1)


def shore_mask(lines, dry, east0, north0, cell):
    """Land according to the shoreline: the regions it encloses that are mostly dry."""
    image = Image.new("1", dry.shape[::-1], 1)
    draw = ImageDraw.Draw(image)
    for line in lines:
        cols, rows = (line[:, 0] - east0) / cell, (north0 - line[:, 1]) / cell
        draw.line(list(zip(cols.tolist(), rows.tolist(), strict=True)), fill=0)
    regions, count = ndimage.label(np.array(image))
    share = ndimage.mean(dry, regions, np.arange(count + 1))
    share[0] = 0  # the line itself: decided by its height
    return share[regions] > 0.5


def drop_specks(land, cells):
    regions, count = ndimage.label(land)
    size = np.bincount(regions.ravel(), minlength=count + 1)
    return land & (size[regions] >= cells)


def signed_distance(land, cell):
    """Metres to the shoreline: positive over the sea, negative over land."""
    away = ndimage.distance_transform_edt(~land) - ndimage.distance_transform_edt(land)
    return ((away - np.sign(away) * 0.5) * cell).astype("f4")


def with_sea_floor(height, distance, depth):
    """The floor is an interpretation: it goes down from the shoreline to the depth of EMODnet."""
    floor = -0.1 - depth * (1 - np.exp(-np.maximum(distance, 0) / 80))
    beach = 0.05 + 0.01 * np.clip(-distance, 0, 20)
    return np.where(distance > 0, floor, np.maximum(height, beach)).astype("f4")


def halve(raster, times):
    rows, cols = raster.shape
    blocks = raster.reshape(rows // times, times, cols // times, times)
    return blocks.mean((1, 3), dtype="f8").astype("f4")


def match_border(fine, area, coarse, coarse_area, band):
    """Fade the fine raster into the coarse one over its outer band (metres), to leave no step."""
    es, ns = centres(area)
    ces, cns = centres(coarse_area)
    at = np.meshgrid(
        (cns[0] - ns) / coarse_area[4], (es - ces[0]) / coarse_area[4], indexing="ij"
    )
    edge = [np.minimum(np.arange(n), np.arange(n)[::-1]) * area[4] for n in fine.shape]
    inner = smoothstep(np.minimum(*np.meshgrid(*edge, indexing="ij")) / band)
    return (
        fine * inner + ndimage.map_coordinates(coarse, at, order=1) * (1 - inner)
    ).astype("f4")


def replace(path, data):
    """Writes a file in one step: others may be reading the old one."""
    part = path.with_name(path.name + ".part")
    part.write_bytes(data)
    os.replace(part, path)


def save(name, raster, area):
    es, ns = centres(area)
    replace(DERIVED / f"{name}.f32", raster.astype("<f4").tobytes())
    meta = {"width": len(es), "height": len(ns), "cell_m": area[4]}
    meta |= {"east0_m": float(es[0]), "north0_m": float(ns[0])}
    replace(DERIVED / f"{name}.json", (json.dumps(meta, indent=1) + "\n").encode())


def load(name, folder=DERIVED):
    meta = json.loads((folder / f"{name}.json").read_text())
    return np.fromfile(folder / f"{name}.f32", "<f4").reshape(
        meta["height"], meta["width"]
    ), meta


def wall(height, distance, cell, reach=200):
    """Highest ground within reach metres of the sea, for every shoreline pixel (elsewhere 0)."""
    r = int(reach / cell)
    disk = np.hypot(*np.mgrid[-r : r + 1, -r : r + 1]) * cell <= reach
    best = np.zeros_like(height)
    rows, cols = np.nonzero((distance < 0) & (distance > -1.5 * cell))
    padded = np.pad(height, r)
    for i, j in zip(rows, cols, strict=True):
        best[i, j] = padded[i : i + 2 * r + 1, j : j + 2 * r + 1][disk].max()
    return best


def process():
    coast = Coast()
    DERIVED.mkdir(parents=True, exist_ok=True)
    west, south, east, north, cell = COAST
    whole = (west, south, east, north, CORE[4])
    fine = coast.sample(whole, 0)
    top, left = (north - CORE[3]) // CORE[4], (CORE[0] - west) // CORE[4]
    rows, cols = (CORE[3] - CORE[1]) // CORE[4], (CORE[2] - CORE[0]) // CORE[4]
    old = coast.sample(LIMO, 400)
    coast.points = lidar.raster()
    limo = coast.sample(LIMO, 400)
    cores = []
    for i, suffix in enumerate(SUFFIXES):
        coarse = halve(fine[i], cell // CORE[4])
        core = fine[i][top : top + rows, left : left + cols]
        cores.append(match_border(core, CORE, coarse, COAST, 160))
        save("coast_16m" + suffix, coarse, COAST)
        save("core_4m" + suffix, cores[i], CORE)
    # What limo_1m was before the LiDAR is kept, to compare.
    for name, rasters in (("limo_1m", limo), ("limo_1m_5mbase", old)):
        height, distance = (
            match_border(raster, LIMO, core, CORE, 40)
            for raster, core in zip(rasters, cores, strict=True)
        )
        # The two shorelines differ where one fades into the other: land stays above the sea.
        inner = np.s_[1:-1, 1:-1]
        low = np.maximum(height[inner], 0.05)
        height[inner] = np.where(distance[inner] < 0, low, height[inner])
        for suffix, raster in zip(SUFFIXES, (height, distance), strict=True):
            save(name + suffix, raster, LIMO)


AREAS = {"limo_1m": LIMO, "core_4m": CORE, "coast_16m": COAST}


def ortho_size(area):
    width, height = area[2] - area[0], area[3] - area[1]
    return [round(4096 * side / max(width, height)) for side in (width, height)]


def download():
    Coast()
    for name, area in AREAS.items():
        box = [side + ORIGIN[i % 2] for i, side in enumerate(area[:4])]
        sources.orthophoto(name, box, ortho_size(area))


def pictures():
    for name, area in AREAS.items():
        box = [side + ORIGIN[i % 2] for i, side in enumerate(area[:4])]
        photo = sources.orthophoto(name, box, ortho_size(area))
        part = DERIVED / "part.png"
        photo.save(part)
        os.replace(part, DERIVED / f"{name}_ortho.png")
        height, _ = load(name)
        distance, _ = load(name + "_coastdist")
        classes = look.classes(photo, height, distance, area[4])
        look.save_classes(classes, part)
        os.replace(part, DERIVED / f"{name}_class.png")
        look.shots(name, height, distance, photo, area[4])


if __name__ == "__main__":
    {"download": download, "process": process, "pictures": pictures}[sys.argv[1]]()
