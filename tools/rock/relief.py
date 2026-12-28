"""The measured surface of the cliff, and the rock relief below the resolution of the LiDAR. Pure
functions of position, so tiles computed apart agree."""

import json
import os
from pathlib import Path

import numpy as np
from scipy import ndimage

# ARELA_DERIVED: another folder, to try new data without touching what the game uses.
DERIVED = Path(os.environ.get("ARELA_DERIVED") or Path.home() / ".cache/arela/derived")
LIMIT = 2.5  # metres, how far the invented relief may leave the measured surface
FAR = 12.0  # metres, farthest that a measured point may lie from the smooth base
FINE = 2  # pixels of the raster of distances in each pixel of limo_1m
ROCK_EDGE, WALL_EDGE = (
    1.7,
    0.95,
)  # metres, longest edge of the triangles on rock and on walls

# Foliation of the ultramafic rock: 75 degrees down towards azimuth 95. The LiDAR shows its bands
# running straight, almost north to south, over 400 m of relief, so it must be steep (docs/rock.md).
DIP, TOWARDS = np.radians(75), np.radians(95)
_bed = np.array(
    [np.sin(DIP) * np.sin(TOWARDS), np.sin(DIP) * np.cos(TOWARDS), np.cos(DIP)]
)
_strike = np.array([np.cos(TOWARDS), -np.sin(TOWARDS), 0.0])
_down = np.cross(_bed, _strike)
# Rows: across the layers, and across two sets of joints that do not meet them, or each other, square.
FRAME = np.stack(
    [
        _bed,
        0.87 * _strike + 0.4 * _down + 0.3 * _bed,
        0.9 * _down - 0.25 * _strike - 0.35 * _bed,
    ]
)


def smoothstep(low, high, x):
    t = np.clip((x - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


# --- Noise --------------------------------------------------------------------


def hashed(seed, *cells):
    """32 random bits for every integer cell."""
    h = np.full(np.shape(cells[0]), seed * 0x9E3779B1 & 0xFFFFFFFF, np.uint32)
    for cell in cells:
        h ^= np.asarray(cell).astype(np.int32).view(np.uint32) * np.uint32(0x85EBCA6B)
        h = (h ^ (h >> np.uint32(15))) * np.uint32(0xC2B2AE35)
        h ^= h >> np.uint32(13)
    h *= np.uint32(0x27D4EB2F)
    return h ^ (h >> np.uint32(16))


def rnd(seed, *cells):
    """0 to 1 for every integer cell."""
    return hashed(seed, *cells) * (1 / 2**32)


def noise(p, size, seed):
    """Gradient noise, about -1 to 1, with features of the given size (metres, or one per axis)."""
    q = p / size
    cell = np.floor(q)
    f = q - cell
    cell = cell.astype(np.int32)
    w = f * f * f * (f * (f * 6 - 15) + 10)
    out = np.zeros(len(p))
    for corner in np.ndindex(2, 2, 2):
        h = hashed(seed, *(cell[:, i] + corner[i] for i in range(3)))
        weight, dot = 1.0, 0.0
        for i in range(3):
            weight = weight * (w[:, i] if corner[i] else 1 - w[:, i])
            slope = ((h >> np.uint32(10 * i)) & np.uint32(1023)) * (2 / 1023) - 1
            dot = dot + slope * (f[:, i] - corner[i])
        out += weight * dot
    return out * 1.6


def split(u, seed, *key):
    """Cuts a line into uneven cells about one long: cell number, place in it (-0.5 to 0.5) and
    distance to its nearest end."""
    i = np.floor(u).astype(np.int32)

    def start(n):
        return n + 0.7 * (rnd(seed, n, *key) - 0.5)

    i = np.where(u < start(i), i - 1, np.where(u >= start(i + 1), i + 1, i))
    low, high = start(i), start(i + 1)
    return i, (u - low) / (high - low) - 0.5, np.minimum(u - low, high - u)


def blocks(q, size, seed, joint, shelf=0.0):
    """Blocks bounded by foliation and two sets of joints. Returns the height of the face of each
    block (about -0.5 to 0.5) and how deep in a joint the point is (0 to 1). shelf: how much further
    out the top of a block stands than its foot."""
    k, s, end = split(q[:, 0] / size[0], seed)
    gap = end * size[0]
    i, a, end = split(q[:, 1] / size[1], seed + 1, k)
    gap = np.minimum(gap, end * size[1])
    j, b, end = split(q[:, 2] / size[2], seed + 2, k, i)
    gap = np.minimum(gap, end * size[2])
    face = 0.7 * (rnd(seed + 3, k, i, j) - 0.5)
    for n, along in enumerate((s, a, b)):
        face += (rnd(seed + 4 + n, k, i, j) - 0.5) * along * 2.4
    # Seen from the front, a sudden step along the level would come out as a row of teeth.
    face = (face - shelf * b) * smoothstep(0, 0.35 * size[2], end * size[2])
    crack = 1 - smoothstep(0, joint, gap)
    return face, crack


def boulders(p, size, seed):
    """Rounded stones: 0 in the gaps, up to 1 on top of the largest."""
    q = p / size
    cell = np.floor(q).astype(np.int32)
    top = np.zeros(len(p))
    for step in np.ndindex(3, 3, 3):
        c = [cell[:, i] + step[i] - 1 for i in range(3)]
        away = sum(
            (q[:, i] - c[i] - 0.15 - 0.7 * rnd(seed + i, *c)) ** 2 for i in range(3)
        )
        radius = 0.45 + 0.4 * rnd(seed + 3, *c)
        top = np.maximum(top, np.sqrt(np.maximum(radius**2 - away, 0)))
    return top / 0.85


# --- Measured surface ---------------------------------------------------------


def read_raster(path):
    meta = json.loads(path.with_suffix(".json").read_text())
    data = np.fromfile(path, "<f4").reshape(meta["height"], meta["width"])
    return data, meta


class Surface:
    """The measured surface, sampled at any plan point.

    It is a smooth base plus a distance along the base's normal, so that a wall keeps the points it
    has at several heights over the same place, which a raster of heights cannot."""

    def __init__(self, height, shore, meta, points, green, lit):
        """points: (n, 3) measured points in local metres. green, lit: rasters like height, with the
        vegetation index and how well lit the photograph is (0 to 1)."""
        self.meta, self.cell, cell = meta, meta["cell_m"], meta["cell_m"]
        base = ndimage.gaussian_filter(height, 3 / cell)
        self.spline = ndimage.spline_filter(base.astype("f8"), 3, output=np.float32)
        # The direction changes more slowly than the base: lines that cross would fold the surface.
        gx, gy = self.gradient(height, 7)
        up = 1 / np.sqrt(1 + gx**2 + gy**2)
        slope = np.degrees(np.arctan(np.hypot(*self.gradient(height, 1.5))))
        self.fields = np.stack([-gx * up, -gy * up, up]).astype("f4")
        self.away = np.zeros([n * FINE for n in height.shape], "f4")
        self.away = self.settled(self.distances(points), slope)
        covers = self.covers(slope, green, lit, base)
        self.fields = np.concatenate([self.fields, covers, height[None].astype("f4")])

        # Longest edge of a triangle: short on rock and stones, long on heath and under the sea. It
        # grows by 0.4 m per metre at most, because triangles next to much smaller ones turn thin.
        bare = smoothstep(0.1, 0.8, self.fields[3:5].max(0))
        soft = 5 - 3 * smoothstep(12, 35, slope)
        hard = ROCK_EDGE + (WALL_EDGE - ROCK_EDGE) * self.fields[5]
        size = np.where((height < -4) | (shore > 25), 8, soft * (hard / soft) ** bare)
        for _ in range(int(8 / 0.4 / cell) + 1):
            size = np.minimum(size, ndimage.minimum_filter(size, 3) + 0.4 * cell)
        self.edges = size.astype("f4")

    def gradient(self, height, sigma):
        """Slope towards the east and the north."""
        down, right = np.gradient(
            ndimage.gaussian_filter(height, sigma / self.cell), self.cell
        )
        return right, -down

    def settled(self, away, slope):
        """On the steepest walls the pixels are tall and narrow, and points that are metres apart
        fall side by side: there they are averaged along the level, or they would leave grooves."""
        wall = ndimage.gaussian_filter(smoothstep(50, 66, slope), 1.5 / self.cell)
        wall = wall.repeat(FINE, 0).repeat(FINE, 1)
        calm = ndimage.gaussian_filter(
            ndimage.median_filter(away, 5), 0.5 * FINE / self.cell
        )
        row, col = np.nonzero(wall > 0.01)
        east, north, _ = self.fields[:, row // FINE, col // FINE]
        level = np.stack([east, north]) / np.maximum(np.hypot(east, north), 1e-6)
        total, weights = 0, 0
        for step in np.arange(-3, 3.1, 0.75):
            weight = np.exp(-((step / 1.6) ** 2) / 2)
            at = np.stack([row, col]) + step * FINE / self.cell * level
            total += weight * ndimage.map_coordinates(calm, at, order=1, mode="nearest")
            weights += weight
        out, share = away.copy(), wall[row, col]
        out[row, col] += share * (total / weights - away[row, col])
        return out.astype("f4")

    def covers(self, slope, green, lit, base):
        """Bare rock and loose stones, from the infrared, the slope and the roughness, and how steep it
        is; all 0 to 1."""
        rows, cols = slope.shape
        rough = abs(
            self.away - ndimage.gaussian_filter(self.away, 2 * FINE / self.cell)
        )
        rough = rough.reshape(rows, FINE, cols, FINE).mean((1, 3))
        rough = ndimage.gaussian_filter(rough, 1.5 / self.cell)
        # In the shade the index says less. Hardly anything grows on what is steeper than 70 degrees.
        dull = (0.04 - green) * 6 * (0.5 + 0.5 * lit)
        steep = (slope - 55) / 45 + 0.6 * smoothstep(60, 72, slope)
        rock = smoothstep(0.35, 0.65, 0.5 + dull + steep + 0.5 * np.minimum(rough, 0.5))
        level = 1 - smoothstep(38, 45, slope)
        shore = smoothstep(-8, -3, base) * (1 - smoothstep(3, 7, base)) * level
        scree = (
            rock * smoothstep(24, 29, slope) * level * (1 - smoothstep(0.1, 0.2, rough))
        )
        loose = np.maximum(shore, scree)
        return np.stack([rock * (1 - loose), loose, smoothstep(48, 70, slope)]).astype(
            "f4"
        )

    def distances(self, points):
        """Raster, FINE times finer, of the distance from the base to the measured points."""
        size = self.away.size
        total, count = np.zeros(size), np.zeros(size, int)
        for i in range(0, len(points), 1_000_000):
            p = points[i : i + 1_000_000].astype("f8")
            foot = p[:, :2].copy()
            for _ in range(12):
                z, fields = self.sample(foot)
                normal = fields[:3].T / np.linalg.norm(fields[:3], axis=0)[:, None]
                left = p - np.column_stack([foot, z])
                away = (left * normal).sum(1)
                left -= away[:, None] * normal
                foot += 0.8 * left[:, :2]
            met = (np.linalg.norm(left, axis=1) < 0.15) & (abs(away) < FAR)
            row, col = self.pixels(foot[met]) * FINE + (FINE - 1) / 2
            row, col = np.round(row).astype(int), np.round(col).astype(int)
            ok = (
                (row >= 0)
                & (row < self.away.shape[0])
                & (col >= 0)
                & (col < self.away.shape[1])
            )
            at = (row * self.away.shape[1] + col)[ok]
            total += np.bincount(at, away[met][ok], size)
            count += np.bincount(at, minlength=size)
        mean = (total / np.maximum(count, 1)).reshape(self.away.shape).astype("f4")
        return spread(mean, count.reshape(self.away.shape) > 0)

    def pixels(self, xy):
        """Row and column, with decimals."""
        row = (self.meta["north0_m"] - xy[:, 1]) / self.cell
        return np.stack([row, (xy[:, 0] - self.meta["east0_m"]) / self.cell])

    def spacing(self, xy):
        """Longest edge allowed around each plan point."""
        return ndimage.map_coordinates(
            self.edges, self.pixels(xy), order=1, mode="nearest"
        )

    def sample(self, xy):
        """Height of the base at each plan point, and the slow fields."""
        at = self.pixels(xy)
        z = ndimage.map_coordinates(
            self.spline, at, order=3, mode="nearest", prefilter=False
        )
        rest = [
            ndimage.map_coordinates(f, at, order=1, mode="nearest") for f in self.fields
        ]
        return z.astype("f8"), np.stack(rest).astype("f8")

    def inside(self, xy):
        """0 on the edge of the raster, where the next terrain begins, to 1 from 24 m inwards."""
        at, size = self.pixels(xy), np.array(self.edges.shape)[:, None] - 1
        return smoothstep(4, 24, np.minimum(at, size - at).min(0) * self.cell)

    def measured(self, xy):
        """Measured position over each plan point, the way out of the rock, and the covers."""
        z, fields = self.sample(xy)
        normal = fields[:3].T / np.linalg.norm(fields[:3], axis=0)[:, None]
        at = self.pixels(xy) * FINE + (FINE - 1) / 2
        away = ndimage.map_coordinates(self.away, at, order=1, mode="nearest")
        position = np.column_stack([xy, z]) + normal * away[:, None]
        # On the edge of the raster it is the raster itself, where the next terrain begins.
        edge = np.column_stack([xy, fields[6]])
        inside = self.inside(xy)[:, None]
        return edge + (position - edge) * inside, normal, fields[3:6]


def spread(values, known):
    """Smooth values for the unknown pixels, from the known ones around."""
    out, left = np.where(known, values, 0), ~known
    for sigma in (0.7, 1.5, 3, 6, 12, 25):
        weight = ndimage.gaussian_filter(known.astype("f4"), sigma)
        near = ndimage.gaussian_filter(np.where(known, values, 0), sigma)
        found = left & (weight > 0.02)
        out[found] = near[found] / weight[found]
        left &= ~found
    return out


def load():
    """The surface of O Limo: limo_1m, and the points of the LiDAR it was drawn from."""
    height, meta = read_raster(DERIVED / "limo_1m.f32")
    shore, _ = read_raster(DERIVED / "limo_1m_coastdist.f32")
    cloud = np.load(DERIVED / "limo_points/points.npy", mmap_mode="r")
    cloud = cloud[np.load(DERIVED / "limo_points/solid.npy")]
    row = np.round(meta["north0_m"] - cloud["y"]).astype(int)
    col = np.round(cloud["x"] - meta["east0_m"]).astype(int)
    # In its outer 44 m limo_1m leaves the LiDAR to meet the next terrain: there it is followed.
    rows, cols = height.shape
    inside = (row >= 44) & (row < rows - 44) & (col >= 44) & (col < cols - 44)
    cloud, at = cloud[inside], (row * cols + col)[inside]
    count = np.bincount(at, minlength=height.size)
    red, nir = cloud["red"].astype("f4"), cloud["nir"].astype("f4")
    green = np.bincount(at, (nir - red) / (nir + red + 1), height.size)
    light = np.bincount(at, red + cloud["green"] + cloud["blue"], height.size) / 3
    count = ndimage.gaussian_filter(count.reshape(height.shape).astype("f4"), 0.8)
    green, light = (
        ndimage.gaussian_filter(x.reshape(height.shape).astype("f4"), 0.8)
        / np.maximum(count, 0.01)
        for x in (green, light)
    )
    # Where there are no points the raster stands in, a few metres into the sea at most.
    empty = (np.bincount(at, minlength=height.size).reshape(height.shape) == 0) & (
        shore < 40
    )
    row, col = np.nonzero(empty)
    row, col = (np.add.outer(x, [-0.25, 0.25]) for x in (row, col))
    row, col = np.repeat(row, 2, 1).ravel(), np.tile(col, 2).ravel()
    z = ndimage.map_coordinates(height, [row, col], order=1, mode="nearest")
    filler = np.column_stack([col + meta["east0_m"], meta["north0_m"] - row, z])
    points = np.column_stack([cloud[axis] for axis in "xyz"])
    del cloud
    points = np.concatenate([points, filler.astype("f4")])
    return Surface(height, shore, meta, points, green, smoothstep(35, 80, light))


# --- Relief -------------------------------------------------------------------


def detail(surface, xy):
    """Position of the detailed surface over each plan point (east, north), and the covers: rock,
    loose stones, cavity (1 deep in a crack or between stones, 0 exposed)."""
    parts = [_detail(surface, xy[i : i + 200_000]) for i in range(0, len(xy), 200_000)]
    position, covers = zip(*parts, strict=True) if parts else ([xy[:, [0, 0, 0]]],) * 2
    return np.concatenate(position), np.concatenate(covers)


def _detail(surface, xy):
    p, normal, (rock, loose, steep) = surface.measured(xy)

    # The layers undulate, and are thicker in some places than in others.
    bent = p + 5 * np.column_stack([noise(p, 31, s) for s in (1, 2, 3)])
    bent += 0.7 * np.column_stack([noise(p, 6, s) for s in (4, 5, 6)])
    q = bent @ FRAME.T

    # Rock and turf meet along the layers and the joints, with small outcrops in between.
    ragged = noise(q, np.array([2.2, 6, 5]), 90) + 0.6 * noise(
        q, np.array([1.1, 2.4, 2]), 91
    )
    ragged = smoothstep(0.36, 0.64, rock + 1.8 * rock * (1 - rock) * ragged)
    outcrop = 0.35 * (4 * rock * (1 - rock)) * ragged
    rock = np.minimum(ragged, 1 - loose)

    # Rock: slabs along the foliation, broken by joints. On steep walls the points are up to 2 m
    # apart from top to bottom, and blurred by it: there buttresses, shelves and joints of 3 to 8 m
    # are invented as well.
    huge, crack0 = blocks(q, (3.4, 7.5, 6.0), 30, 0.5, 0.6)
    big, crack1 = blocks(q, (1.7, 3.6, 3.0), 40, 0.4, 0.4)
    small, crack2 = blocks(q, (0.95, 1.6, 2.1), 50, 0.45)
    much = 0.45 + 0.55 * smoothstep(-0.5, 0.5, noise(p, 15, 10))
    wall = steep * much * (2.4 * huge - 0.7 * crack0)
    wall += (0.3 + 0.7 * steep) * much * (1.5 * big - 0.4 * crack1)
    wall += (0.25 + 0.35 * steep + 0.3 * noise(p, 7, 11)) * (
        (1 - crack2) * 0.5 * small - 0.12 * crack2
    )
    wall += 0.1 * noise(p, 1.8, 60)

    turf = 0.1 * noise(p, 3.1, 70) + 0.09 * noise(p, 1.4, 71)
    turf *= 0.25 + 0.75 * (1 - smoothstep(0.75, 0.97, normal[:, 2]))
    stones = np.zeros(len(p))
    some = loose > 0
    if some.any():
        few, low = p[some], 1 - smoothstep(4, 9, p[some, 2])
        large = boulders(few, 1.9, 80)
        stones[some] = 0.75 * low * large + (0.55 - 0.2 * low) * boulders(few, 0.95, 84)

    d = (
        rock * wall
        + outcrop
        + np.clip(1 - rock - loose, 0, 1) * turf
        + loose * (stones - 0.35)
    )
    d *= smoothstep(-9, -5, p[:, 2])
    d = LIMIT * np.tanh(d / LIMIT) * surface.inside(xy)
    cavity = rock * (0.5 * steep * crack0 + 0.5 * crack1 + 0.3 * crack2)
    cavity += loose * (1 - np.clip(1.6 * stones, 0, 1)) * 0.7
    return p + normal * d[:, None], np.column_stack(
        [rock, loose, np.clip(cavity, 0, 1)]
    )


def masks(position, up, covers):
    """Vertex colours, 0 to 1: R rock, G scrub, B wetness, A cavity (1 exposed, 0 deep)."""
    rock, loose, cavity = covers.T
    z = position[:, 2]
    # Turf also holds on the ledges of the crags, out of reach of the spray.
    grows = smoothstep(9, 22, z + 5 * noise(position, 9, 100))
    held = smoothstep(0.66, 0.82, up + 0.12 * noise(position, 3, 101)) * grows * 0.8
    green = np.clip(1 - rock - loose, 0, 1) * grows + rock * held
    wet = 1 - smoothstep(1.5, 11, z + 2.5 * noise(position, 8, 102))
    return np.clip(np.column_stack([rock * (1 - held), green, wet, 1 - cavity]), 0, 1)
