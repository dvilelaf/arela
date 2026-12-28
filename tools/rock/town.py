"""Woods of the strip, in derived/strip/things: town.py [check]

After coast.py. tree_<kind>.glb and, one folder up,
trees.f32: rows of east, north, up (local metres), turn, size and kind. The colours of the vertices
are the square root of the real ones; their alpha is 0 on glass.
Where a tree stands comes from the measured height of the vegetation, and how tall it is too; which
kind it is, is a guess. Houses: village.py."""

import hashlib
import json
import sys
from pathlib import Path

import coast
import glb
import numpy as np
import relief
from scipy import ndimage

OUT = coast.STRIP / "things"
TALL = (22, 18, 14, 9, 6)  # metres, every kind of tree as it is modelled


class Shape:
    """Triangles with one normal and one colour each corner, collected piece by piece."""

    def __init__(self):
        self.position, self.normal, self.colour = [], [], []
        self.solids = []  # what cannot be flown through: see solids.py
        self.floors = []  # triangles that feet stand on, and which hang over air

    def add(self, corners, colour, normal=None):
        """corners: (n, 3, 3), counter-clockwise from outside."""
        corners = np.asarray(corners, float).reshape(-1, 3, 3)
        if normal is None:
            normal = np.cross(
                corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]
            )
            normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-9)
            normal = np.repeat(normal[:, None], 3, 1)
        colour = np.asarray(colour, float)
        if colour.shape[-1] == 3:
            colour = np.concatenate([colour, np.ones((*colour.shape[:-1], 1))], -1)
        self.position.append(corners.reshape(-1, 3))
        self.normal.append(np.asarray(normal).reshape(-1, 3))
        if colour.ndim == 3:  # one for each corner
            colour = colour.reshape(-1, 4)
        elif colour.ndim == 2:  # one for each triangle
            colour = np.repeat(colour, 3, 0)
        self.colour.append(np.broadcast_to(colour, (len(corners) * 3, 4)))

    def quad(self, a, b, c, d, colour):
        """colour: one, or one for each corner."""
        colour = np.asarray(colour, float)
        if colour.ndim == 2:
            colour = colour[[[0, 1, 2], [0, 2, 3]]]
        self.add([[a, b, c], [a, c, d]], colour)

    def solid(self, plan, roof, low=None, share=0.0, away=0.0):
        """Upright walls over a plan. roof: its height, or slopes (a, b, c) whose lowest one is the
        roof: a, b metres up for each one to the east and to the north, and c at the first corner. It
        climbs share more for each metre from the rim, until away. low: under it there is air."""
        slopes = [(0.0, 0.0, roof)] if np.ndim(roof) == 0 else roof
        low = -1000.0 if low is None else low
        self.solids.append((np.asarray(plan, float)[:, :2], slopes, low, share, away))

    def floor(self, since, over=True):
        """What was added since a count of pieces is where feet stand: streets, decks, asphalt. over:
        whether it hangs over air or a solid, or lies on the ground; for all, or a function of their
        middles."""
        faces = np.concatenate([np.zeros((0, 3)), *self.position[since:]])
        faces = faces.reshape(-1, 3, 3)
        up = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
        faces = faces[up[:, 2] > 0.1 * np.linalg.norm(up, axis=1) + 1e-6]
        middles = faces[..., :2].mean(1)
        over = over(middles) if callable(over) else np.full(len(faces), over)
        self.floors.append((faces, over))

    def tile(self):
        position = np.concatenate(self.position)
        colour = np.concatenate(self.colour)
        colour = np.concatenate([np.sqrt(colour[:, :3]), colour[:, 3:]], 1)
        return {
            "position": position,
            "normal": np.concatenate(self.normal),
            "colour": np.clip(colour, 0, 1) * 255,
            "triangles": np.arange(len(position)).reshape(-1, 3),
        }


def tube(shape, points, radii, colour, sides=7):
    """A trunk or a branch along some points."""
    turn = np.arange(sides + 1) * 2 * np.pi / sides
    ring = np.column_stack([np.cos(turn), np.sin(turn), 0 * turn])
    for (a, ra), (b, rb) in zip(
        zip(points, radii, strict=True),
        list(zip(points, radii, strict=True))[1:],
        strict=False,
    ):
        low, high = np.asarray(a) + ra * ring, np.asarray(b) + rb * ring
        p, q, r, s = low[:-1], low[1:], high[1:], high[:-1]
        corners = np.concatenate([np.stack([p, q, r], 1), np.stack([p, r, s], 1)])
        out = np.concatenate(
            [
                np.stack([ring[:-1], ring[1:], ring[1:]], 1),
                np.stack([ring[:-1], ring[1:], ring[:-1]], 1),
            ]
        )
        shape.add(corners, colour, out)


def tree(kind):
    """Trunk, boughs and clumps of leaves: blades that stand for a spray of leaves each."""
    random = np.random.default_rng(kind)
    tall = TALL[kind]
    shape = Shape()
    bark = [(0.30, 0.26, 0.21), (0.27, 0.23, 0.19), (0.12, 0.080, 0.060)]
    bark += [(0.11, 0.078, 0.060), (0.10, 0.085, 0.066)]
    green = [(0.040, 0.066, 0.038), (0.046, 0.074, 0.040), (0.030, 0.052, 0.020)]
    green += [(0.034, 0.058, 0.021), (0.044, 0.076, 0.020)]
    bend = random.normal(0, 0.02 * tall, 2)
    line = np.linspace(0, 1, 7)[:, None]
    middle = np.hstack([line**2 * bend, line * tall * 0.97])
    middle[0, 2] = -1.5
    thick = tall * (0.011 if kind < 2 else 0.015)
    tube(shape, middle, thick * (1.1 - line[:, 0]), bark[kind])

    # How high the crown begins, how wide it is along its height, clumps and blades.
    begin, wide = [
        (0.40, 0.17),
        (0.32, 0.20),
        (0.50, 0.30),
        (0.25, 0.30),
        (0.12, 0.48),
    ][kind]
    clumps = (46, 42, 40, 34, 30)[kind]
    at = begin + (1 - begin) * (np.arange(clumps) + random.random(clumps)) / clumps
    share = (at - begin) / (1 - begin)
    if kind < 2:
        reach = 0.35 + 0.65 * np.sin(np.pi * np.clip(share * 0.8 + 0.22, 0, 1))
    elif kind < 4:  # pines are widest near the top
        reach = np.sqrt(np.clip(1 - (2 * abs(share - 0.55)) ** 2.4, 0.05, 1))
    else:
        reach = np.sqrt(np.clip(1 - (2 * abs(share - 0.45)) ** 2.0, 0.05, 1))
    turn = np.arange(clumps) * 2.4 + random.normal(0, 0.4, clumps)
    out = wide * tall * reach * np.sqrt(random.uniform(0.12, 1, clumps))
    centre = np.column_stack([out * np.cos(turn), out * np.sin(turn), at * tall])
    centre[:, :2] += bend * at[:, None] ** 2
    for c in centre[:: 2 if kind < 4 else 3]:
        z = max(c[2] - 0.12 * tall, 0.1 * tall)
        root = [bend[0] * (z / tall) ** 2, bend[1] * (z / tall) ** 2, z]
        tube(shape, [root, c], [thick * 0.35, thick * 0.12], bark[kind], 4)
    size = tall * np.array([0.050, 0.056, 0.085, 0.10, 0.15])[kind]
    blades = 95
    away = random.normal(size=(clumps, blades, 3))
    away /= np.linalg.norm(away, axis=2, keepdims=True)
    away *= random.uniform(0.45, 1, (clumps, blades, 1)) ** 0.5
    flat = [1.25, 1.2, 0.62, 0.7, 0.85][kind]
    radius = size * random.uniform(0.75, 1.3, (clumps, 1, 1))
    place = centre[:, None] + away * radius * (1, 1, flat)
    # The normals of a round mass, or the crown would shine at random.
    heart = np.array([bend[0] * 0.5, bend[1] * 0.5, tall * (0.5 * begin + 0.45)])
    normal = 0.55 * away + 0.45 * (place - heart) / (0.35 * tall) + (0, 0, 0.35)
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    first = random.normal(size=place.shape)
    if kind < 2:
        first[..., 2] -= 1.6  # leaves of eucalyptus hang
    first /= np.linalg.norm(first, axis=2, keepdims=True)
    second = np.cross(first, random.normal(size=place.shape))
    second /= np.linalg.norm(second, axis=2, keepdims=True)
    long = size * random.uniform(0.28, 0.52, (clumps, blades, 1))
    broad = long * (0.42 if kind < 2 else 0.6)
    a, b = place - first * long, place + first * long
    c, d = place - second * broad, place + second * broad
    corners = np.stack([np.stack([a, c, b], 2), np.stack([a, b, d], 2)], 2)
    corners = corners.reshape(-1, 3, 3)
    normal = np.repeat(normal.reshape(-1, 3), 2, 0)[:, None].repeat(3, 1)
    # Dark inside and below, lighter outside and on top.
    depth = np.linalg.norm(away, axis=2) * 0.5 + 0.35 * (place[..., 2] / tall)
    shade = (0.55 + 0.75 * depth) * random.uniform(0.85, 1.15, depth.shape)
    leaf = np.array(green[kind]) * shade.reshape(-1, 1)
    shape.add(corners, np.repeat(leaf, 2, 0), normal)
    return shape.tile()


def heights_at(fields, tiles, heights, east, north):
    """The ground as it is drawn, or as it was measured beyond the strip."""
    out = fields.at(fields.height, east, north, 4, 3)
    column = np.floor((east - fields.start[0]) / coast.TILE).astype(int)
    row = np.floor((north - fields.start[1]) / coast.TILE).astype(int)
    which = np.full((40, 40), -1)
    for i, (c, r) in enumerate(tiles):
        which[c, r] = i
    inside = (column >= 0) & (column < 40) & (row >= 0) & (row < 40)
    tile = np.where(inside, which[column.clip(0, 39), row.clip(0, 39)], -1)
    ok = tile >= 0
    x = (east[ok] - fields.start[0]) % coast.TILE / 2
    y = (coast.TILE - (north[ok] - fields.start[1]) % coast.TILE) / 2
    out[ok] = heights[tile[ok], np.round(y).astype(int), np.round(x).astype(int)]
    return out


def woods(fields, tiles, heights, plants):
    """Places for the trees: all of them near the sea, fewer and larger ones inland."""
    random = np.random.default_rng(3)
    step, out = 5.2, []
    lines = np.arange(fields.south + step, fields.top - step, step)
    across = np.arange(fields.west + step, fields.west + 40 * coast.TILE - step, step)
    crowns = ndimage.maximum_filter(plants, 3)
    limo = coast.LIMO
    for block in np.array_split(lines, 40):
        east, north = (x.ravel() for x in np.meshgrid(across, block))
        east = east + random.uniform(-2.2, 2.2, east.size)
        north = north + random.uniform(-2.2, 2.2, north.size)
        tall = fields.at(crowns, east, north, 4)
        inland = -fields.at(fields.shore, east, north, 4)
        dense = 1 - 0.68 * relief.smoothstep(600, 1300, inland)
        dense *= 1 - relief.smoothstep(2300, 2700, inland)
        keep = (tall > 3.2) & (inland > 6) & (random.random(east.size) < dense)
        keep &= fields.at(plants, east, north, 4) > 2.2
        keep &= ~(
            (east > limo[0, 0])
            & (east < limo[1, 0])
            & (north > limo[0, 1])
            & (north < limo[1, 1])
        )
        built = fields.at(fields.cover[..., 3], east, north, 2.5) > 90
        keep &= ~built
        east, north, tall, inland = (x[keep] for x in (east, north, tall, inland))
        patch = coast.flat_noise(east, north, np.full(3, 260.0), 400)
        patch += random.normal(0, 0.22, east.size)
        gum = (tall > 16) | ((tall > 9) & (patch > -0.05))
        kind = np.where(gum, random.integers(0, 2, east.size), 2)
        kind = np.where(~gum & (tall < 9.5), 3, kind)
        kind = np.where((tall < 5.5) | ((tall < 11) & (patch < -0.42)), 4, kind)
        size = tall / np.array(TALL)[kind] * random.uniform(0.82, 1.12, east.size)
        size *= 1 + 0.25 * relief.smoothstep(600, 1300, inland)
        up = heights_at(fields, tiles, heights, east, north)
        turn = random.random(east.size) * 2 * np.pi
        out.append(
            np.column_stack([east, north, up, turn, np.clip(size, 0.5, 1.4), kind])
        )
    return np.concatenate(out).astype("<f4")


def fingerprint():
    here = Path(__file__)
    paths = [here, here.with_name("glb.py"), coast.OUT / "made.txt"]
    code = [hashlib.sha256(p.read_bytes()).hexdigest() for p in paths]
    return hashlib.sha256("".join(code).encode()).hexdigest()


def main():
    made, now = OUT / "made.txt", fingerprint()
    if made.exists() and made.read_text() == now:
        return
    if sys.argv[1:] == ["check"]:
        sys.exit(1)
    OUT.mkdir(parents=True, exist_ok=True)
    fields = coast.Fields()
    index = json.loads((coast.OUT / "tiles.json").read_text())["tiles"]
    tiles = [(t["column"], t["row"]) for t in index]
    heights = np.fromfile(coast.OUT / "heights.f32", "<f4").reshape(-1, 257, 257)
    for kind in range(len(TALL)):
        glb.write(OUT / f"tree_{kind}.glb", tree(kind), (0, 0, 0))
    plants, _ = relief.read_raster(coast.STRIP / "plants.f32")
    trees = woods(fields, tiles, heights, plants)
    trees.tofile(coast.STRIP / "trees.f32")
    print(len(trees), "trees:", np.bincount(trees[:, 5].astype(int)))
    made.write_text(now)


if __name__ == "__main__":
    main()
