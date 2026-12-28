"""Garita da Herbeira: the hut of the coast watch (18th century, rebuilt in 1805) on the edge of the
cliffs of A Capelada, with the wall of its viewpoint, stone by stone: garita.py <file.glb>

A mesh of its own, whose origin is MIDDLE at sea level. It only reads the drawn ground (coast.py).

Plan: measured by us on the PNOA orthophoto (0.06 m a pixel), in local metres; the place is that of the
inventory of the Xunta (EPSG:25829 584908.6, 4841706.2). Heights, openings and masonry: by eye, from
the photographs of that inventory; the window that faces the sea is only known from descriptions.
Every stone is invented."""

import itertools
import json
import sys
from pathlib import Path

import glb
import numpy as np
import relief
from homes import SQUARE
from landmarks import noise
from relief import smoothstep
from scipy import ndimage
from town import Shape
from works import along, aside

SLATE = np.array([0.205, 0.200, 0.180])  # what the walls are made of
FLAGS = np.array(
    [0.235, 0.222, 0.192]
)  # the slabs of the roof and of the top of the wall
LICHEN, MOSS = np.array([0.36, 0.36, 0.32]), np.array([0.150, 0.150, 0.062])
JOINT, DARK = (0.075, 0.072, 0.064), (0.010, 0.010, 0.010)
CEMENT = (0.42, 0.42, 0.40)

# The hut: middle of its plan, azimuth of its long axis (towards the gable without openings), halves
# of its sides, and height of the eaves and of the ridge.
MIDDLE, AZIMUTH = np.array([-2091.2, -3294.1]), 157.0
LONG, WIDE = 4.22, 2.65
EAVES, RIDGE = 2.7, 3.95
# Openings of each side: how far along it, as seen from outside, sill, width and height.
DOOR = (-1.35, -0.1, 0.95, 1.95)
OPENINGS = {
    "east": [DOOR, (2.1, 1.0, 0.6, 0.8)],
    "north": [(0.1, 1.05, 0.65, 0.85)],
    "west": [(0.2, 1.0, 0.6, 0.8)],
    "south": [],
}
# The wall around the viewpoint, from the south to the pillar where it ends.
WALL = [(-2103.2, -3302.0), (-2100.4, -3295.5), (-2096.4, -3288.7), (-2092.0, -3284.8)]
WALL += [(-2090.0, -3279.0), (-2089.5, -3274.6), (-2087.0, -3271.8), (-2080.8, -3270.4)]
WALL += [(-2077.3, -3271.2), (-2073.3, -3274.3), (-2072.6, -3278.4), (-2071.9, -3282.6)]
PILLAR = (-2071.8, -3283.4)
# Benches of concrete: middle and azimuth.
BENCHES = [(-2081.1, -3274.8, 107), (-2076.1, -3276.2, 107)]
BENCHES += [(-2097.9, -3296.5, 28), (-2099.9, -3300.6, 28)]


def ridge(across):
    """Height of the roof at some distance from its ridge: two slopes that round off at the top."""
    return RIDGE - (RIDGE - EAVES) * np.minimum(abs(across) / WIDE, 1) ** 1.45


def tones(random, count, much=0.13):
    """How light each stone is, and a little how warm."""
    warm = random.normal(0, 0.03, (count, 1)) * (1, 0, -1)
    return random.lognormal(0, much, (count, 1)) + warm


def weathered(at, colour, moss=0.0):
    """The colour of some points of the stone: stains, lichen in spots, and moss in the given share."""
    stain = (0.72 + 0.36 * noise(at, 0.6) + 0.22 * noise(at + 5, 0.13))[:, None]
    spots = 0.55 * noise(at + 9, 0.8) + 0.45 * noise(at + 30, 0.16)
    out = colour * stain
    out += (LICHEN - out) * 0.6 * smoothstep(0.60, 0.76, spots)[:, None]
    green = 0.6 * noise(at + 50, 0.9) + 0.4 * noise(at + 70, 0.25)
    share = smoothstep(0.95 - np.asarray(moss), 1.15 - np.asarray(moss), green)
    return out + (MOSS - out) * 0.85 * np.reshape(share, (-1, 1))


def stones(shape, a, b, out, low, top, random, holes=(), moss=0.0):
    """A face of rubble between two points of the plan, that looks towards out: courses of flat
    stones, each with its own size, colour and relief. low: height of its foot. top: height of its
    crown at some distances from a. holes: from, to, sill and lintel."""
    a, b, out = (np.asarray(x, float) for x in (a, b, out))
    long = np.hypot(*(b - a))
    way = (b - a) / long
    crown = max(float(np.max(top(np.linspace(0, long, 9)))), low)
    rows, z = [], low
    while z < crown:
        tall = random.uniform(0.07, 0.19)
        x = 0.0
        while x < long - 0.02:
            size = random.uniform(0.14, 0.55)
            if x == 0 or long - x < 0.9:  # larger ones at the corners
                size = random.uniform(0.35, 0.65)
            end = long if long - x - size < 0.14 else x + size
            rows.append((x, end, z, z + tall * random.uniform(0.85, 1.25)))
            x = end
        z += tall
    left, right, foot, head = np.array(rows).T
    for start, end, sill, lintel in holes:
        beside = (foot < lintel) & (head > sill)
        inside = beside & (left >= start) & (right <= end)
        both = beside & (left < start) & (right > end)
        more = [x[both] for x in (np.full(len(left), end), right, foot, head)]
        right = np.where(beside & (left < start) & (right > start), start, right)
        left = np.where(beside & (left < end) & (left >= start), end, left)
        left, right, foot, head = (
            np.concatenate([x[~inside], y])
            for x, y in zip((left, right, foot, head), more, strict=True)
        )
    head = np.minimum(head, np.minimum(top(left), top(right)))
    ok = (head - foot > 0.025) & (right - left > 0.04)
    left, right, foot, head = (x[ok] for x in (left, right, foot, head))
    lumps(shape, a, way, out, np.array([left, right, foot, head]), random, moss)


def lumps(shape, a, way, out, sides, random, moss):
    """A round-edged stone in every place of a wall. sides: left, right, foot and head of each."""
    left, right, foot, head = sides
    count, turn = len(left), (np.arange(8) + 0.5) * np.pi / 4
    half, tall = (right - left) / 2, (head - foot) / 2
    # Between a box and an oval, with every corner somewhere else.
    round_ = np.column_stack([np.cos(turn), np.sin(turn)])
    round_ = np.sign(round_) * abs(round_) ** 0.35
    ring = round_ * np.column_stack([half, tall])[:, None]
    slack = np.minimum(half, tall)[:, None, None]
    ring += random.uniform(-0.28, 0.10, ring.shape) * slack * np.sign(ring)
    deep = random.uniform(0.03, 0.08, count)
    middle = np.column_stack([(left + right) / 2, (foot + head) / 2])[:, None]
    # The courses wave.
    wave = 0.05 * np.sin(middle[..., 0] * 1.3 + 1) * np.sin(middle[..., 1] * 2.1)
    middle[..., 1] += np.where(head[:, None] < foot.max() - 0.4, wave, 0)

    def place(plan, depth):
        spot = a + plan[..., :1] * way + depth[..., None] * out
        return np.concatenate([spot, plan[..., 1:]], -1)

    ones = np.ones((count, 8))
    bump = random.uniform(-0.35, 0.35, (count, 8)) * deep[:, None]
    rows = [
        place(middle + ring * 1.06, 0 * ones),
        place(middle + ring * 0.97, ones * deep[:, None] * 0.62),
        place(middle + ring * 0.68, ones * deep[:, None] + bump * 0.5),
        place(np.repeat(middle, 8, 1), ones * deep[:, None] * 1.05),
    ]
    face, along_ = np.array([*out, 0.0]), np.array([*way, 0.0])
    away = round_[:, :1] * along_ + round_[:, 1:] * np.array([0.0, 0, 1])
    lean = [away + 0.25 * face, away + 0.9 * face, 0.3 * away + face, face + 0 * away]
    lean = [x / np.linalg.norm(x, axis=1, keepdims=True) for x in lean]
    tone = np.repeat(SLATE * tones(random, count), 8, 0)
    shades = [
        weathered(row.reshape(-1, 3), tone * dark, moss).reshape(count, 8, 3)
        for row, dark in zip(rows, (0.5, 0.85, 1.0, 1.05), strict=True)
    ]
    turned = np.cross(along_, (0, 0, 1)) @ face < 0
    for k in range(3):
        p, q = np.arange(8), (np.arange(8) + 1) % 8

        def pick(x, y, p=p, q=q, both_halves=k < 2):
            low = np.stack([x[:, p], x[:, q], y[:, q]], 2)
            high = np.stack([x[:, p], y[:, q], y[:, p]], 2)
            both = np.concatenate([low, high] if both_halves else [low], 1)
            return (both[:, :, ::-1] if turned else both).reshape(-1, 3, 3)

        normals = [np.broadcast_to(lean[i], (count, 8, 3)) for i in (k, k + 1)]
        faces = pick(rows[k], rows[k + 1])
        shape.add(faces, pick(shades[k], shades[k + 1]), pick(*normals))


def slab(shape, corners, tone, moss):
    """A flat stone seen from above, in small pieces so that its stains show. corners: in a ring.
    moss: a function of its points."""
    p, q, r, s = (np.asarray(x, float) for x in corners)
    u, v = np.meshgrid(np.linspace(0, 1, 5), np.linspace(0, 1, 4), indexing="ij")
    u, v = u[..., None], v[..., None]
    grid = (p * (1 - u) + q * u) * (1 - v) + (s * (1 - u) + r * u) * v
    flat = grid.reshape(-1, 3)
    paint = weathered(flat, FLAGS * tone, moss(flat)).reshape(grid.shape)

    def pieces(x):
        a, b, c, d = x[:-1, :-1], x[1:, :-1], x[1:, 1:], x[:-1, 1:]
        return np.stack([a, b, c, a, c, d], 2).reshape(-1, 3, 3)

    faces, colour = pieces(grid), pieces(paint)
    if np.cross(q - p, r - p)[2] < 0:
        faces, colour = faces[:, ::-1], colour[:, ::-1]
    shape.add(faces, colour)


def facing(shape, corners, out, colour):
    """A quad seen from the side of out."""
    p, q, r, _ = (np.asarray(x, float) for x in corners)
    if np.cross(q - p, r - p) @ out < 0:
        corners = corners[::-1]
    shape.quad(*corners, colour)


def side(shape, a, b, out, floor, top, random, holes, moss=0.0):
    """One wall of the hut: the mortar behind its stones, and its openings, one step deep."""
    a, b, out = (np.asarray(x, float) for x in (a, b, out))
    long = np.hypot(*(b - a))
    way, up = (b - a) / long, np.array([*out, 0.0])
    low = floor - 1.3
    spans = [
        (long / 2 + x - w / 2, long / 2 + x + w / 2, floor + sill, floor + sill + h)
        for x, sill, w, h in holes
    ]

    def at(x, z, depth=0.0):
        return np.array([*(a + way * x + out * depth), z])

    cuts = np.unique(np.r_[np.linspace(0, long, 13), [x for s in spans for x in s[:2]]])
    for x, y in itertools.pairwise(cuts):
        gaps = [s[2:] for s in spans if s[0] < (x + y) / 2 < s[1]]
        parts = [(low, gaps[0][0]), (gaps[0][1], None)] if gaps else [(low, None)]
        for z, head in parts:
            ends = (head, head) if head else (float(top(x)), float(top(y)))
            facing(
                shape, [at(x, z), at(y, z), at(y, ends[1]), at(x, ends[0])], up, JOINT
            )
    deep = -0.75
    for x, y, z, head in spans:
        ring = [(x, z), (y, z), (y, head), (x, head)]
        middle = at((x + y) / 2, (z + head) / 2, deep / 2)
        for (p, q), (r, s) in zip(ring, ring[1:] + ring[:1], strict=True):
            corners = [at(p, q, 0.05), at(r, s, 0.05), at(r, s, deep), at(p, q, deep)]
            towards = middle - np.mean(corners, 0)
            facing(shape, corners, towards, SLATE * 0.6)
        facing(shape, [at(p, q, deep) for p, q in ring], up, DARK)
        # The lintel and the sill, of one stone.
        for level, tall in ((head, 0.16), (z - 0.08, 0.08)):
            block = [at(x - 0.18, level, 0.075), at(y + 0.18, level, 0.075)]
            lid = [p + (0, 0, tall) for p in block]
            facing(shape, [*block, *lid[::-1]], up, SLATE * 1.12)
            for row, z_ in ((block, -1.0), (lid, 1.0)):
                rear = [p - 0.08 * up for p in row]
                facing(shape, [*row, *rear[::-1]], (0, 0, z_), SLATE)
    stones(shape, a, b, out, low, top, random, spans, moss)


def roof(shape, place, floor, random):
    """Slabs that overlap from the eaves to the ridge, where moss and short grass have grown."""

    def mossy(at):
        return 0.05 + 0.60 * smoothstep(EAVES + 0.3, RIDGE, at[:, 2] - floor)

    ends = np.linspace(0, 1, 9) * (WIDE + 0.06)
    for s in (1, -1):
        for x, y in itertools.pairwise(ends):
            ring = [(-LONG, x * s), (LONG, x * s), (LONG, y * s), (-LONG, y * s)]
            facing(
                shape,
                [place(u, v, floor + ridge(v) - 0.01) for u, v in ring],
                (0, 0, 1),
                JOINT,
            )
        rows = np.linspace(WIDE + 0.07, 0.0, 9)
        for low, high in itertools.pairwise(rows):
            u = -LONG - 0.05
            while u < LONG:
                end = min(u + random.uniform(0.3, 0.85), LONG + 0.05)
                lift = random.uniform(0.03, 0.075)
                near = low + random.uniform(-0.05, 0.03)
                ring = [
                    place(u + 0.012, s * near, floor + ridge(near) + lift),
                    place(end - 0.012, s * near, floor + ridge(near) + lift),
                    place(end, s * (high - 0.05), floor + ridge(high - 0.05) + 0.02),
                    place(u, s * (high - 0.05), floor + ridge(high - 0.05) + 0.02),
                ]
                for corner in ring:
                    corner += random.normal(0, 0.012, 3) * (1, 1, 0.4)
                tone = tones(random, 1, 0.09)[0]
                slab(shape, ring, tone, mossy)
                colour = FLAGS * tone
                foot = [p - (0, 0, lift + 0.03) for p in ring[:2]]
                out = place(0, s, 0) - place(0, 0, 0)
                facing(shape, [*ring[:2], *foot[::-1]], out, colour * 0.5)
                u = end


def hut(shape, ground, random):
    turn = np.radians(AZIMUTH)
    axis = np.array([np.sin(turn), np.cos(turn)])
    east = np.array([-axis[1], axis[0]])

    def place(u, v, z):
        return np.array([*(MIDDLE + axis * u + east * v), z])

    corners = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
    plan = np.array([place(u * LONG, v * WIDE, 0)[:2] for u, v in corners])
    floor = float(np.max(ground(*plan.T)))

    def flat(x):
        return np.full(np.shape(x), floor + EAVES)

    def gable(x):
        return floor + ridge(np.asarray(x) - WIDE)

    # From left to right, as seen from outside.
    walls = {
        "east": (plan[2], plan[3], east, flat, 0.02),
        "north": (plan[3], plan[0], -axis, gable, 0.10),
        "west": (plan[0], plan[1], -east, flat, 0.05),
        "south": (plan[1], plan[2], axis, gable, 0.0),
    }
    for name, (a, b, out, top, moss) in walls.items():
        side(shape, a, b, out, floor, top, random, OPENINGS[name], moss)
    roof(shape, place, floor, random)
    return floor


def viewpoint(shape, ground, random):
    """The wall, with its slabs, the pillar where it ends, and the benches."""
    line = along(WALL, 0.8)[:, :2]
    thick, tall = 0.9, 1.0
    inner, outer = aside(line, -thick / 2), aside(line, thick / 2)
    up = ground(*aside(line, -1.2).T)
    up = np.convolve(np.pad(up, 3, mode="edge"), np.ones(7) / 7, "valid") + tall
    for face, s in ((inner, -1), (outer, 1)):
        low = np.minimum(ground(*face.T), up - tall) - 0.6
        for i in range(len(line) - 1):
            a, b = face[i], face[i + 1]
            out = s * (aside(line, 1.0) - line)[i]
            foot, head = low[i : i + 2].min(), up[i : i + 2]
            back = [(*a, foot), (*b, foot), (*b, head[1]), (*a, head[0])]
            facing(shape, back, (*out, 0), JOINT)
            long = np.hypot(*(b - a))

            def top(x, head=head, long=long):
                return head[0] + (head[1] - head[0]) * np.asarray(x) / long

            stones(shape, a, b, out, foot, top, random)
    for i in range(len(line) - 1):
        cuts = np.sort(np.r_[0, random.uniform(0.25, 0.75, 1), 1])
        for x, y in itertools.pairwise(cuts):
            split = random.uniform(0.3, 0.7)
            for p, q in ((-0.03, split), (split, 1.03)):
                ring = []
                for t, w in ((x, p), (y, p), (y, q), (x, q)):
                    plan = inner[i : i + 2] + w * (outer[i : i + 2] - inner[i : i + 2])
                    spot = plan[0] + t * (plan[1] - plan[0])
                    z = up[i] + t * (up[i + 1] - up[i]) + 0.05
                    ring.append(np.array([*spot, z]))
                slab(
                    shape,
                    ring,
                    tones(random, 1, 0.09)[0],
                    lambda at: 0.1 + 0 * at[:, 0],
                )
    radius, high, sides = 0.5, 2.2, 14
    base = float(ground(np.array([PILLAR[0]]), np.array([PILLAR[1]]))[0])
    turns = np.arange(sides + 1) * 2 * np.pi / sides
    ring = np.array(PILLAR) + radius * np.column_stack([np.sin(turns), np.cos(turns)])
    crown = np.array([*PILLAR, base + high + 0.22])
    for a, b in itertools.pairwise(ring):
        out = (a + b) / 2 - PILLAR
        out /= np.hypot(*out)
        z = base + high
        facing(
            shape, [(*a, base - 1), (*b, base - 1), (*b, z), (*a, z)], (*out, 0), JOINT
        )
        stones(
            shape, a, b, out, base - 1, lambda x, z=z: np.full(np.shape(x), z), random
        )
        shape.add([[(*b, z), (*a, z), crown]], FLAGS * 0.85)
    for east, north, turn in BENCHES:
        turn = np.radians(turn)
        way = np.array([np.sin(turn), np.cos(turn)])
        across = np.array([-way[1], way[0]]) * 0.24
        z = float(ground(np.array([east]), np.array([north]))[0])
        bench(shape, np.array([east, north]), way, across, z)


def bench(shape, middle, way, across, z):
    """A slab on two feet."""
    slab = (0.0, 1.0, z + 0.36, z + 0.48)
    for at, half, low, high in (
        slab,
        (-0.7, 0.12, z - 0.4, z + 0.36),
        (0.7, 0.12, z - 0.4, z + 0.36),
    ):
        spot = middle + way * at
        ring = [spot + way * half * u + across * v for u, v in SQUARE]
        for a, b in zip(ring, ring[1:] + ring[:1], strict=True):
            sides = [(*a, low), (*b, low), (*b, high), (*a, high)]
            facing(shape, sides, (*((a + b) / 2 - spot), 0), CEMENT)
        facing(shape, [(*p, high) for p in ring], (0, 0, 1), CEMENT)


def build(shape, ground):
    random = np.random.default_rng(1805)
    hut(shape, ground, random)
    viewpoint(shape, ground, random)


def drawn():
    """The height of the ground as the tile under the hut draws it: a function of the plan."""
    tiles = relief.DERIVED / "strip/tiles"
    index = json.loads((tiles / "tiles.json").read_text())
    side, start = index["tile_m"], np.array([index["west"], index["south"]])
    column, row = ((MIDDLE - start) // side).astype(int).tolist()
    places = [(tile["column"], tile["row"]) for tile in index["tiles"]]
    size = side // 2 + 1  # points 2 m apart, from the north-west corner
    heights = np.fromfile(
        tiles / "heights.f32",
        "<f4",
        size * size,
        offset=4 * size * size * places.index((column, row)),
    ).reshape(size, size)
    west, north = start[0] + column * side, start[1] + (row + 1) * side

    def at(east, up):
        place = ((north - np.asarray(up)) / 2, (np.asarray(east) - west) / 2)
        return ndimage.map_coordinates(heights, place, order=1, mode="nearest")

    return at


if __name__ == "__main__":
    whole = Shape()
    build(whole, drawn())
    glb.write(Path(sys.argv[1]), whole.tile(), (*MIDDLE, 0))
