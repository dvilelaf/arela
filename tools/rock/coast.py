"""The rest of the coast, from Vilarrube to Ortegal, with the rock of O Limo: coast.py check | all |
column,row ...

Tiles of 512 m along the shoreline in derived/strip/tiles, ready for Unreal, from the rasters of
tools/geo/strip.py: `<column>_<row>.glb`, counted east and north from the south-west corner of the
strip, and heights.f32, what the bird meets: 257 x 257 heights for every tile, rows from north to
south, 2 m apart, in the order of tiles.json.
What is measured and what is invented: docs/rock.md."""

import hashlib
import json
import multiprocessing
import sys
import time
from pathlib import Path

import finish
import glb
import mesh
import numpy as np
import relief
import works
from PIL import Image
from scipy import ndimage

STRIP = relief.DERIVED / "strip"
OUT = STRIP / "tiles"
TILE = 512  # metres
BASE = 8  # metres, side of the coarsest cells
AROUND = 128  # metres of context around a tile
RING = 3  # base cells around a tile that go through finish.py with it
LIMO = np.array([[-448, -1000], [1552, 1000]])  # south-west and north-east corners
WIDE = 600  # metres inland
Image.MAX_IMAGE_PIXELS = None

# Character of every stretch, along east + north (metres), the way from Vilarrube to Ortegal.
# rock: slope in degrees where half of the ground is bare. gullies, blocks, reefs: strength.
STRETCHES = {
    #         Vilarrube Cedeira Candieira San Andres         Herbeira       O Limo Ortegal Aguillons
    "at": (-25000, -21500, -15000, -10000, -7500, -5300, -2500, 900, 5500, 7500),
    "rock": (40, 41, 45, 51, 46, 41, 46, 50, 42, 38),
    "gullies": (0.4, 0.5, 0.7, 0.8, 1.2, 1.5, 1.2, 1.0, 1.0, 0.8),
    "blocks": (0.8, 0.9, 1.0, 0.6, 0.7, 0.8, 0.9, 1.0, 1.4, 1.8),
    "reefs": (0.6, 0.8, 1.0, 0.6, 0.5, 0.5, 0.6, 0.6, 1.0, 1.3),
}


class Fields:
    """The rasters of the whole strip, shared by all the tiles."""

    def __init__(self):
        height, self.meta = relief.read_raster(STRIP / "height.f32")
        self.flat = height
        self.shore, _ = relief.read_raster(STRIP / "shore.f32")
        # A pixel of the pictures is 2.5 m.
        self.cover = np.array(Image.open(STRIP / "cover.png"))
        self.photo = np.asarray(Image.open(STRIP / "colour.png"))
        self.west = self.meta["east0_m"] - self.meta["cell_m"] / 2
        self.top = self.meta["north0_m"] + self.meta["cell_m"] / 2
        self.south = self.top - self.meta["height"] * self.meta["cell_m"]
        self.start = np.array([self.west, self.south])
        self.tiles = self.wanted()
        self.lines = json.loads(works.LINES.read_text())
        self.rivers = works.draw(
            self.flat,
            self.shore,
            self.cover,
            self.inner(),
            self.west,
            self.top,
            self.lines,
        )
        self.height = ndimage.spline_filter(self.flat, 3, output=np.float32)
        # The roads with a deck: points and half width.
        self.decked = np.concatenate(
            [
                np.column_stack([points[:, :2], np.full(len(points), width / 2)])
                for points, width, paved in works.roads(self.lines)
                if paved and width > works.DECKED
            ]
        )
        self.limo, self.limo_meta = relief.read_raster(relief.DERIVED / "limo_1m.f32")

    def wanted(self):
        """Tiles of the strip. The high slopes belong to it as a whole, however wide they are."""
        n = int(TILE / self.meta["cell_m"])
        near = (self.shore < 0) & (self.shore > -WIDE)
        steep = np.hypot(*np.gradient(ndimage.gaussian_filter(self.flat, 3), 4)) > 0.45
        near |= steep & (self.shore < 0) & (self.shore > -1000) & (self.flat > 60)
        rows, cols = near.shape
        share = near.reshape(rows // n, n, cols // n, n).mean((1, 3))[::-1]
        out = []
        for row, column in np.argwhere(share > 0.02).tolist():
            west, south = self.start + np.array([column, row]) * TILE
            if south < -2600 and west > 1000 or west < -14400 and south > -12000:
                continue  # the bay of Ortigueira
            low, high = np.array([west, south]), np.array([west, south]) + TILE
            if (low >= LIMO[0]).all() and (high <= LIMO[1]).all():
                continue
            out.append((column, row))
        return out

    def inner(self):
        """0 on the outer border of the tiles and beyond, 1 from 26 m inside, for every pixel."""
        n = int(TILE / self.meta["cell_m"])
        mask = np.zeros((self.meta["height"] // n, self.meta["width"] // n), bool)
        for column, row in self.tiles:
            mask[-1 - row, column] = True
        mask = mask.repeat(n, 0).repeat(n, 1)
        away = ndimage.distance_transform_edt(mask).astype("f4") * self.meta["cell_m"]
        return relief.smoothstep(3, 26, away)

    def at(self, raster, east, north, cell, order=1):
        place = ((self.top - north) / cell - 0.5, (east - self.west) / cell - 0.5)
        return ndimage.map_coordinates(
            raster, place, order=order, mode="nearest", prefilter=False
        )


def stretch(name, east, north):
    return np.interp(east + north, STRETCHES["at"], STRETCHES[name])


def flat_noise(east, north, size, seed):
    points = np.column_stack([east.ravel(), north.ravel(), np.zeros(east.size)])
    return relief.noise(points, size, seed).reshape(east.shape)


def streaks(height, noise, reach):
    """Noise smeared down the slope: ribs and gullies. One pixel is one metre."""
    down, right = np.gradient(ndimage.gaussian_filter(height, 9))
    length = np.maximum(np.hypot(down, right), 1e-3)
    down, right = down / length, right / length
    rows, cols = np.indices(height.shape, "f4")
    total, weights = np.zeros_like(height), 0
    for step in np.linspace(-1, 1, 15):
        weight = 1 - 0.8 * abs(step)
        place = (rows + step * reach * down, cols + step * reach * right)
        total += weight * ndimage.map_coordinates(noise, place, order=1, mode="nearest")
        weights += weight
    total /= weights
    return total / 0.16


def carve(height, shore, sand, east, north):
    """Gullies and ribs of 6 to 15 m on the slopes, too small for the 5 m model, up to 5 m deep; and
    reefs at the foot of the cliffs."""
    smooth = ndimage.gaussian_filter(height, 6)
    slope = np.degrees(np.arctan(np.hypot(*np.gradient(smooth))))
    steep = relief.smoothstep(24, 46, slope) * (1 - sand)
    size = np.array([1.0, 1.0, 1.0])
    large = streaks(smooth, flat_noise(east, north, 15 * size, 300), 42)
    small = streaks(smooth, flat_noise(east, north, 6.5 * size, 301), 20)
    much = 0.55 + 0.45 * np.clip(flat_noise(east, north, 90 * size, 302) * 1.6, -1, 1)
    # Sharp ribs, round gullies.
    cut = 2.6 * (0.6 - np.minimum(abs(large), 1.6)) + 1.1 * (
        0.6 - np.minimum(abs(small), 1.6)
    )
    cut = steep * much * stretch("gullies", east, north) * cut
    out = height + np.clip(cut, -5, 3) * relief.smoothstep(0, 12, height)
    # Reefs: from the shoreline to some 35 m into the sea, where there is a cliff behind.
    cliff = ndimage.gaussian_filter(ndimage.maximum_filter(height, 81), 15)
    band = relief.smoothstep(-14, 2, shore) * (1 - relief.smoothstep(8, 40, shore))
    band *= relief.smoothstep(14, 40, cliff) * (1 - sand)
    crest = 1 - abs(flat_noise(east, north, 19 * size, 310)) * 1.7
    crest += 0.35 * flat_noise(east, north, 6 * size, 311)
    crest *= 0.6 + 0.6 * flat_noise(east, north, 70 * size, 312)
    reef = -4 + 9.5 * band * stretch("reefs", east, north) * np.clip(crest, 0, 1.2)
    return np.where(band > 0, np.maximum(out, reef), out).astype("f4")


class Ground(relief.Surface):
    """The surface of a tile and what is around it, drawn at 1 m from the strip's rasters."""

    def __init__(self, fields, column, row):
        self.fields_ = fields
        self.cell = 1.0
        corner = fields.start + np.array([column, row]) * TILE
        size = TILE + 2 * AROUND
        west, north = corner[0] - AROUND, corner[1] + TILE + AROUND
        self.meta = {"cell_m": 1.0, "width": size, "height": size}
        self.meta |= {"east0_m": west + 0.5, "north0_m": north - 0.5}
        east, north = np.meshgrid(
            west + 0.5 + np.arange(size), north - 0.5 - np.arange(size)
        )
        plain = fields.at(fields.height, east, north, 4, 3).astype("f4")
        shore = fields.at(fields.shore, east, north, 4)
        cover = [fields.at(fields.cover[..., i], east, north, 2.5) for i in range(4)]
        self.sand, meadow, wood, built = (x.astype("f4") / 255 for x in cover)
        r, g, b = (
            (fields.at(fields.photo[..., i], east, north, 2.5) / 255) ** 2.2
            for i in range(3)
        )
        green = ndimage.gaussian_filter((2 * g - r - b) / (r + g + b + 1e-3), 2)

        self.free = self.freedom(east, north, size)
        self.free *= self.beside_roads(west, north[0, 0] + 0.5)
        plain = self.meet_limo(plain, east, north)
        carved = carve(plain, shore, np.maximum(self.sand, built), east, north)
        height = plain + (carved - plain) * self.free
        self.spline = ndimage.spline_filter(height.astype("f8"), 3, output=np.float32)
        gx, gy = self.gradient(height, 5)
        up = 1 / np.sqrt(1 + gx**2 + gy**2)
        slope = np.degrees(np.arctan(np.hypot(*self.gradient(height, 1.5))))
        rock, loose, steep = self.kinds(
            height, slope, shore, green, meadow, wood, east, north
        )
        self.fields = np.stack([-gx * up, -gy * up, up, rock, loose, steep])
        self.fields = np.concatenate([self.fields, self.free[None]]).astype("f4")
        self.blocky = (steep * stretch("blocks", east, north)).astype("f4")

        bare = relief.smoothstep(0.1, 0.8, np.maximum(rock, loose))
        soft = 6 - 3 * relief.smoothstep(12, 35, slope)
        hard = 2.7 - 0.9 * steep
        size = np.where((height < -5) | (shore > 60), 12, soft * (hard / soft) ** bare)
        for _ in range(26):
            size = np.minimum(size, ndimage.minimum_filter(size, 3) + 0.4)
        self.edges = size.astype("f4")

    def freedom(self, east, north, size):
        """1 where the ground may be invented, 0 on the outer border of the strip and of O Limo,
        where it has to meet another relief."""
        fields = self.fields_
        column = np.floor((east - fields.start[0]) / TILE).astype(int)
        row = np.floor((north - fields.start[1]) / TILE).astype(int)
        key = column * 1000 + row
        inside = np.isin(key, [c * 1000 + r for c, r in fields.tiles])
        limo = (
            (east > LIMO[0, 0])
            & (east < LIMO[1, 0])
            & (north > LIMO[0, 1])
            & (north < LIMO[1, 1])
        )
        # Over open water there is nothing to meet.
        inside |= fields.at(fields.flat, east, north, 4) < -3
        away = ndimage.distance_transform_edt(np.pad(inside & ~limo, 1, mode="edge"))
        return relief.smoothstep(3, 26, away[1:-1, 1:-1])

    def beside_roads(self, west, top):
        """0 on the roads that have a deck, which would climb over what is invented, 1 from 9 m."""
        free = np.ones(self.free.shape, "f4")
        points = self.fields_.decked
        middle = (west + free.shape[1] / 2, top - free.shape[0] / 2)
        points = points[(abs(points[:, :2] - middle) < free.shape[0] / 2).all(1)]
        if len(points):
            r, c, away, which = works.near(points, 14, west, top, 1.0, free.shape)
            free[r, c] = relief.smoothstep(1.5, 9, away - points[which, 2])
        return free

    def meet_limo(self, height, east, north):
        """Bends the ground towards the heights that O Limo has on its border."""
        fields, meta = self.fields_, self.fields_.limo_meta
        e = np.clip(east, LIMO[0, 0] + 0.5, LIMO[1, 0] - 0.5)
        n = np.clip(north, LIMO[0, 1] + 0.5, LIMO[1, 1] - 0.5)
        away = np.hypot(east - e, north - n)
        if away.min() > 60:
            return height
        place = (meta["north0_m"] - n, e - meta["east0_m"])
        limo = ndimage.map_coordinates(fields.limo, place, order=1)
        off = limo - fields.at(fields.height, e, n, 4, 3)
        return height + off * (1 - relief.smoothstep(1, 60, away))

    def kinds(self, height, slope, shore, green, meadow, wood, east, north):
        """Bare rock, loose stones and how steep it is, 0 to 1."""
        ribs = height - ndimage.gaussian_filter(height, 7)
        patch = flat_noise(east, north, np.full(3, 24.0), 320)
        limit = stretch("rock", east, north) + 9 * patch
        spray = 1 - relief.smoothstep(5, 24, height + 6 * patch)
        spray = spray * relief.smoothstep(10, 24, slope) * (shore < 40)
        bare = (slope - limit) / 26 + 0.16 * np.clip(ribs, -2, 2.5)
        # Gorse and green grass hold more soil than heath and dry grass.
        bare += 0.7 * spray - 0.5 * np.clip(green - 0.15, -0.15, 0.4) - 0.5 * meadow
        bare -= 0.5 * wood * (slope < 50)
        rock = relief.smoothstep(0.35, 0.65, 0.5 + bare)
        level = 1 - relief.smoothstep(38, 45, slope)
        beach = relief.smoothstep(-8, -3, height) * (
            1 - relief.smoothstep(3, 7, height)
        )
        beach = beach * level * relief.smoothstep(-60, -20, shore) * (1 - meadow)
        scree = rock * relief.smoothstep(27, 31, slope) * level * (ribs < 0.2)
        free = 1 - self.sand
        loose = np.maximum(beach, scree) * free
        steep = relief.smoothstep(46, 68, slope)
        return rock * free * (1 - loose), loose, steep

    def measured(self, xy):
        """Position over each plan point, the way out of the rock, and the covers. On steep rock,
        blocks of 8 to 20 m move it up to 3 m: the 5 m model has rounded them all."""
        z, fields = self.sample(xy)
        normal = fields[:3].T / np.linalg.norm(fields[:3], axis=0)[:, None]
        position = np.column_stack([xy, z])
        much = ndimage.map_coordinates(
            self.blocky, self.pixels(xy), order=1, mode="nearest"
        )
        some = np.flatnonzero(much > 0.01)
        if len(some):
            p = position[some]
            bent = p + 7 * np.column_stack([relief.noise(p, 45, s) for s in (7, 8, 9)])
            q = bent @ relief.FRAME.T
            face, crack = relief.blocks(q, (7.5, 17, 13), 20, 0.9, 0.5)
            away = np.clip(3.6 * face - 0.8 * crack, -3, 3)
            away *= much[some] * fields[6, some]
            position[some] += normal[some] * away[:, None]
        return position, normal, fields[3:6]

    def inside(self, xy):
        return ndimage.map_coordinates(
            self.fields[6], self.pixels(xy), order=1, mode="nearest"
        )

    def colours(self, position, up, covers):
        out = relief.masks(position, up, covers)
        sand = ndimage.map_coordinates(
            self.sand, self.pixels(position[:, :2]), order=1, mode="nearest"
        )
        out[:, :2] *= (1 - sand)[:, None]
        return out


def build(fields, column, row):
    """A finished tile with its skirts, and its heights."""
    ground = Ground(fields, column, row)
    side = TILE // BASE
    line = np.arange(-RING, side + RING)
    cells = np.stack(np.meshgrid(line, line), -1).reshape(-1, 2)
    start = fields.start + np.array([column, row]) * TILE
    low = start + cells * BASE
    cells = cells[~((low >= LIMO[0]) & (low + BASE <= LIMO[1])).all(1)]
    patch = mesh.Patch(ground, cells, BASE, start)
    tile = mesh.assemble(ground, patch, np.ones(len(cells), bool), ground.colours)
    middle = tile["plan"][tile["triangles"]].mean(1) - start
    owner = ((middle > 0) & (middle < TILE)).all(1).astype(int)
    position, normal, colour, triangles, owner = finish.refine(
        tile["position"],
        tile["colour"] / 255,
        tile["triangles"].astype("i8"),
        owner,
        limits=(2.3, 1.5),
        turf=(0.35, 0.8),
    )
    used, triangles = np.unique(triangles[owner == 1], return_inverse=True)
    triangles = triangles.reshape(-1, 3)
    solid = {"position": position[used], "triangles": triangles}
    meta = {"width": TILE + 2, "height": TILE + 2, "cell_m": 1.0}
    meta |= {"east0_m": start[0] - 0.5, "north0_m": start[1] + TILE + 0.5}
    top = np.full((TILE + 2, TILE + 2), -np.inf, "f4")
    mesh.raise_heights(top, meta, solid)
    top = np.maximum.reduce([top[:-1, :-1], top[1:, :-1], top[:-1, 1:], top[1:, 1:]])
    east = start[0] + np.arange(0, TILE + 1, 2)
    north = start[1] + TILE - np.arange(0, TILE + 1, 2)
    plain = fields.at(fields.height, *np.meshgrid(east, north), 4, 3)
    heights = np.where(np.isfinite(top[::2, ::2]), top[::2, ::2], plain)
    position, normal, colour, triangles = finish.skirted(
        solid["position"], normal[used], colour[used], triangles
    )
    parts = {"position": position, "normal": normal, "triangles": triangles}
    parts["colour"] = np.clip(colour, 0, 1) * 255
    return parts, heights.astype("<f4")


def work(place):
    began = time.time()
    column, row = place
    tile, heights = build(FIELDS, column, row)
    start = (FIELDS.start + np.array(place) * TILE).tolist()
    path = OUT / f"{column}_{row}.glb"
    part = path.with_suffix(".new")
    glb.write(part, tile, (*start, 0))
    if path.exists() and path.read_bytes() == part.read_bytes():
        part.unlink()  # the same: whoever links to it keeps one copy
    else:
        part.replace(path)
    entry = {
        "file": path.name,
        "column": column,
        "row": row,
        "triangles": len(tile["triangles"]),
        "sha": hashlib.sha256(path.read_bytes()).hexdigest()[:16],
    }
    print(json.dumps(entry), f"{time.time() - began:.1f} s", flush=True)
    return entry, heights


def fingerprint():
    here = Path(__file__).parent
    paths = [
        here / f"{x}.py" for x in ("coast", "finish", "mesh", "relief", "glb", "works")
    ]
    paths += [STRIP / x for x in ("height.f32", "shore.f32", "cover.png", "colour.png")]
    paths.append(works.LINES)
    code = [hashlib.sha256(p.read_bytes()).hexdigest() for p in paths]
    return hashlib.sha256("".join(code).encode()).hexdigest()


def main(what):
    global FIELDS
    made = OUT / "made.txt"
    now = fingerprint()
    if what in (["check"], ["all"]) and made.exists() and made.read_text() == now:
        return
    if what == ["check"]:
        sys.exit(1)
    OUT.mkdir(parents=True, exist_ok=True)
    FIELDS = Fields()
    whole = what == ["all"]
    tiles = FIELDS.tiles if whole else [tuple(map(int, t.split(","))) for t in what]
    with multiprocessing.get_context("fork").Pool(min(6, len(tiles))) as pool:
        done = pool.map(work, tiles, chunksize=1)
    if not whole:
        return
    entries, heights = zip(*done, strict=True)
    (OUT / "heights.f32").write_bytes(b"".join(h.tobytes() for h in heights))
    index = {"west": FIELDS.west, "south": FIELDS.south, "tile_m": TILE}
    index["tiles"] = entries
    (OUT / "tiles.json").write_text(json.dumps(index, indent=1) + "\n")
    print(sum(e["triangles"] for e in entries), "triangles in", len(entries), "tiles")
    made.write_text(now)


if __name__ == "__main__":
    main(sys.argv[1:])
