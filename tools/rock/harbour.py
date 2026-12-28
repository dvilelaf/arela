"""The harbour of Cedeira, its castle and the lights of the coast, piece by piece.

Plans measured by us on the PNOA orthophoto (works.py); heights of the lights from the port authority.
What a photograph from above cannot say, such as the height of the walls, is invented."""

import itertools

import homes
import landmarks
import numpy as np
from homes import SQUARE, box
from relief import smoothstep
from scipy.spatial import cKDTree
from town import tube
from works import (
    BATTERY,
    BERTHS,
    CASTLE,
    DECK,
    ESPLANADE,
    FINGER,
    FRONT,
    HARBOUR,
    HEAD,
    INNER,
    OLD_QUAY,
    ORTEGAL,
    PROMENADE,
    ROAD_EDGE,
    WAVE_WALL,
    along,
    aside,
    distance,
)

CONCRETE, PAVING = (0.285, 0.275, 0.245), (0.33, 0.315, 0.28)
WORN, PAINT = (0.235, 0.232, 0.222), (0.62, 0.62, 0.60)  # asphalt, and its lines
FADED = (0.46, 0.46, 0.44)
QUARRY = (0.40, 0.375, 0.325)  # washed pale by the sun, as in the orthophoto
STONE, WEED = (0.215, 0.20, 0.175), (0.030, 0.036, 0.020)
SCHIST = (0.30, 0.265, 0.21)
WHITE, RED = (0.68, 0.68, 0.65), (0.42, 0.035, 0.030)
TIDE = 1.9  # metres: what the high water has darkened
# Lamp of every light: east, north, height. The rhythms are in ArelaSky.cpp.
LIGHTS = {
    "ortegal": (3967.7, 2067.3, 124),
    "candieira": (-10226.7, -4796.5, 89),
    "breakwater": (-12018.9, -10981.6, 12.5),
    "sarridal": (-12448.3, -10451.8, 41),
    "robaleira": (-11999.8, -11482.6, 26),
}


def mottled(colour, random, much=0.10):
    return np.array(colour) * random.uniform(1 - much, 1 + much)


def weathered(colour, up, random):
    """Colours of points at some heights over the sea: black and green where the tide leaves them wet,
    with a stained band above it that ends unevenly."""
    colour, up = np.asarray(colour, float), np.asarray(up, float)
    up = up + random.uniform(-0.35, 0.35, up.shape)
    wet = 1 - smoothstep(TIDE - 0.5, TIDE + 0.5, up)[..., None]
    stain = 1 - 0.2 * (1 - smoothstep(TIDE, TIDE + 2.6, up)[..., None])
    return colour * stain * (1 - wet) + np.array(WEED) * wet


def face(shape, a, b, low, high, colour, random, size=(5.0, 2.0)):
    """An upright wall from a to b (plan), its outside on the right, in panels of slightly different
    colours, dark up to the tide mark when it stands in the sea."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    across = max(round(np.hypot(*(b - a)) / size[0]), 1)
    levels = [low]
    if low < TIDE < high and low < 0:
        levels.append(TIDE)
    count = max(round((high - levels[-1]) / size[1]), 1)
    levels += np.linspace(levels[-1], high, count + 1)[1:].tolist()
    for i in range(across):
        p, q = a + (b - a) * i / across, a + (b - a) * (i + 1) / across
        for foot, top in itertools.pairwise(levels):
            paint = np.tile(mottled(colour, random), (4, 1))
            if low < 0:
                paint = weathered(paint, [foot, foot, top, top], random)
            else:  # rain runs down from the top
                paint[2:] *= random.uniform(0.7, 0.95, (2, 1))
            shape.quad((*p, foot), (*q, foot), (*q, top), (*p, top), paint)


def top_of(shape, ring, up, colour):
    ring = np.asarray(ring, float)
    if homes.area_of(ring) < 0:
        ring = ring[::-1]
    faces = homes.ears(ring)
    corners = np.column_stack([ring, np.full(len(ring), up)])
    shape.add(corners[np.array(faces)], colour)


def quay(shape, ring, up, low, colour, random):
    """A platform with upright walls."""
    ring = np.asarray(ring, float)
    if homes.area_of(ring) < 0:
        ring = ring[::-1]
    top_of(shape, ring, up, colour)
    shape.solid(ring, up)
    for a, b in zip(ring, np.roll(ring, -1, 0), strict=True):
        face(shape, a, b, low, up, CONCRETE, random)


def wall(shape, line, low, high, thick, colour, random, panel=(4.0, 1.5)):
    """A wall along a line, which is its right side."""
    line = np.asarray(line, float)
    left = aside(line, thick)
    for i in range(len(line) - 1):
        a, b, c, d = line[i], line[i + 1], left[i + 1], left[i]
        shape.solid([a, b, c, d], high)
        face(shape, a, b, low, high, colour, random, panel)
        face(shape, c, d, low, high, colour, random, panel)
        paint = mottled(colour, random, 0.05) * 1.08
        shape.quad((*a, high), (*b, high), (*c, high), (*d, high), paint)
    for a, b in ((left[0], line[0]), (line[-1], left[-1])):
        face(shape, a, b, low, high, colour, random, panel)


def blocks(shape, line, slope, random, size=2.3):
    """Rock armour on the right of a line: irregular blocks thrown on a slope. slope: how far out it
    begins and ends, and the heights there."""
    near, far, crest, foot = slope
    line = np.asarray(line, float)
    inner, outer = aside(line, -near), aside(line, -far)
    # Low between them: feet stand on the blocks themselves.
    fall = (foot - crest) / (far - near)
    for a, b, c, d, on in zip(
        inner, outer, outer[1:], inner[1:], np.diff(line, axis=0), strict=False
    ):
        way = np.array([on[1], -on[0]]) / np.hypot(*on)
        shape.solid([a, b, c, d], [(*way * fall, crest - 0.25 * size)])
    corners = np.array([[x, y, z] for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)])
    sides = [(0, 4, 6), (0, 6, 2), (1, 3, 7), (1, 7, 5), (0, 1, 5), (0, 5, 4)]
    sides += [(2, 6, 7), (2, 7, 3), (0, 2, 3), (0, 3, 1), (4, 5, 7), (4, 7, 6)]
    gap = size * 0.78
    steps = np.arange(near, far + gap, gap)
    places = []
    for out in steps:
        row = along(line, gap)[:, :2]
        row = aside(row, -out)
        # Rows on the outside of a bend would leave holes, those on the inside would crowd.
        row = along(row, gap)[:, :2]
        up = np.interp(out, (near, far), (crest, foot))
        places.append(np.column_stack([row, np.full(len(row), up)]))
    places = np.concatenate(places)
    n = len(places)
    places += random.uniform(-0.35, 0.35, (n, 3)) * gap * (1, 1, 0.8)
    # A few very large, many small that fill the gaps.
    much = np.clip(random.lognormal(-0.12, 0.42, (n, 1, 1)), 0.45, 1.7)
    half = size * 0.5 * much
    half = half * random.uniform((1.0, 0.75, 0.6), (1.35, 1.05, 0.9), (n, 3))[:, None]
    # A block is a box whose corners have been knocked about.
    shapes = corners * half * random.uniform(0.76, 1.1, (n, 8, 3))
    turn, _ = np.linalg.qr(random.normal(size=(n, 3, 3)) + 1.1 * np.eye(3))
    turn *= np.sign(np.linalg.det(turn))[:, None, None]
    spin = random.uniform(0, 2 * np.pi, n)
    c, s, o = np.cos(spin), np.sin(spin), np.zeros(n)
    about = np.stack([c, -s, o, s, c, o, o, o, o + 1], -1).reshape(-1, 3, 3)
    shapes = np.einsum("nij,nkj->nki", about @ turn, shapes) + places[:, None]
    # Granite from the quarry, and cubes of old concrete among it.
    paint = np.where(random.random((n, 1)) < 0.3, PAVING, QUARRY)
    paint = paint * random.lognormal(0, 0.15, (n, 1))
    paint = paint * (1 + random.normal(0, 0.035, (n, 3)))
    paint = np.repeat(paint[:, None], 8, 1) * random.uniform(0.82, 1.12, (n, 8, 1))
    paint = weathered(paint, shapes[..., 2], random)
    paint = np.clip(paint[:, np.array(sides)].reshape(-1, 3, 3), 0.01, 1)
    faces = shapes[:, np.array(sides)].reshape(-1, 3, 3)
    # The random turns keep the winding; make sure that every face looks out of its block.
    middle = np.repeat(shapes.mean(1), len(sides), 0)
    normal = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
    inwards = ((faces.mean(1) - middle) * normal).sum(1) < 0
    faces[inwards] = faces[inwards][:, ::-1]
    paint[inwards] = paint[inwards][:, ::-1]
    shape.add(faces, paint)
    shape.floor(-1, over=False)


NETS = [
    (0.03, 0.12, 0.09),
    (0.05, 0.13, 0.05),
    (0.16, 0.075, 0.03),
    (0.035, 0.055, 0.12),
]
CRATES = [
    (0.05, 0.13, 0.30),
    (0.45, 0.44, 0.40),
    (0.42, 0.15, 0.03),
    (0.10, 0.10, 0.10),
]


def gear(shape, a, b, up, count, random, inwards=5.0):
    """Heaps of nets and piles of crates along a quay whose water is on the right of a to b."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    side = (b - a) / np.hypot(*(b - a))
    into, since = np.array([-side[1], side[0]]), len(shape.position)
    for share in np.sort(random.uniform(0.03, 0.97, count)):
        place = a + (b - a) * share + into * random.uniform(2.2, inwards)
        if random.random() < 0.5:
            turn = np.arange(9) * 2 * np.pi / 9
            wide = random.uniform(0.9, 2.1) * random.uniform(0.75, 1.25, 9)
            foot = place + np.column_stack([np.cos(turn), np.sin(turn)]) * wide[:, None]
            crown = place + (foot - place) * random.uniform(0.35, 0.7, (9, 1))
            high = up + random.uniform(0.35, 0.95, 9)
            paint = mottled(NETS[random.integers(4)], random, 0.3)
            for i in range(9):
                j = (i + 1) % 9
                p, q = (*foot[i], up), (*foot[j], up)
                r, t = (*crown[j], high[j]), (*crown[i], high[i])
                shape.quad(p, q, r, t, paint * 0.7)
                shape.add([[t, r, (*place, high.mean() + 0.1)]], paint)
        else:
            for _ in range(random.integers(2, 7)):
                at = place + random.uniform(-1.6, 1.6, 2)
                tall = up + random.choice([0.4, 0.8, 1.2, 1.6])
                box(
                    shape,
                    at,
                    0.5,
                    up,
                    tall,
                    mottled(CRATES[random.integers(4)], random, 0.25),
                )
    shape.floor(since)


def tarmac(shape, ring, up, colour, random):
    """Old asphalt or concrete: soft clouds, spots of oil and some dust, and no joints."""
    ring = np.asarray(ring, float)
    ring = ring if homes.area_of(ring) > 0 else ring[::-1]
    faces = np.array([ring[list(f)] for f in homes.ears(ring)])
    faces = np.concatenate([faces, np.full((*faces.shape[:2], 1), up)], -1)
    faces, _ = landmarks.finer(faces, faces, 0.9)
    at = faces.reshape(-1, 3)
    cloud = 0.55 * landmarks.noise(at, 17.0) + 0.45 * landmarks.noise(at + 50, 5.0)
    tone = 0.82 + 0.36 * cloud
    count = max(int(homes.area_of(ring) / 45), 1)
    spots = random.uniform(ring.min(0), ring.max(0), (count, 2))
    reach = random.uniform(0.5, 2.6, count)
    away, which = cKDTree(spots).query(at[:, :2])
    tone *= 1 - 0.35 * np.exp(-((away / reach[which]) ** 2))
    worn = landmarks.noise(at + 90, 9.0)[:, None] > 0.72  # dust and sand
    paint = np.array(colour) * tone[:, None] * np.where(worn, (1.1, 1.07, 1.0), 1.0)
    shape.add(faces, paint.reshape(-1, 3, 3))
    shape.floor(-1)


def breakwater(shape, random):
    """Quay, wave wall and rock armour, from the castle to the red light."""
    quay(shape, HARBOUR, DECK, -4.0, np.array(PAVING) * 0.85, random)
    tarmac(shape, HARBOUR, DECK + 0.02, PAVING, random)
    corner, end, finger = BERTHS[0], BERTHS[1], FINGER[1]
    gear(shape, finger, corner, DECK, 26, random)
    gear(shape, corner, end, DECK, 34, random)
    outer = np.array([*WAVE_WALL, *HEAD], float)
    # The wall is one metre and a half over the quay, on a wider foot.
    wall(shape, WAVE_WALL, DECK - 0.5, DECK + 2.6, 1.0, CONCRETE, random, (6.0, 1.6))
    step = aside(WAVE_WALL, 1.0)
    wall(shape, step, DECK - 0.2, DECK + 0.9, 1.4, CONCRETE, random, (6.0, 1.6))
    round_ = [WAVE_WALL[-1], *HEAD]
    wall(shape, round_, DECK - 0.5, DECK + 1.3, 0.6, CONCRETE, random)
    blocks(shape, outer, (0.4, 14.5, DECK + 1.2, -2.6), random, 2.2)
    blocks(shape, outer, (1.0, 10.0, DECK + 1.6, 0.6), random, 1.8)
    inner = np.array([HEAD[-1], *INNER], float)
    blocks(shape, inner, (0.0, 7.5, DECK - 0.2, -2.0), random, 1.6)
    # The slopes under the road, along the inner harbour.
    blocks(shape, ROAD_EDGE, (0.0, 6.5, DECK - 0.4, -1.8), random, 1.3)
    # Asphalt of the quays.
    fields = [
        [(-12112, -10814), (-12022, -10916), (-12032, -10954), (-12050, -10936)]
        + [(-12102, -10876)],
        [(-12127.7, -10763.4), (-12117.8, -10797.6), (-12072.8, -10754.4)]
        + [(-12092.6, -10731)],
        [(-12132, -10736.4), (-12125, -10750), (-12083.6, -10709.4)]
        + [(-12103.4, -10693.2)],
    ]
    for i, ring in enumerate(fields):
        tarmac(shape, ring, DECK + 0.05 + 0.01 * i, WORN, random)
    middle = np.array([-12044.2, -10918])  # of the landing circle
    # Bays for the lorries and the gear, along the side of the wave wall.
    line = along([(-12101, -10879), (-12055, -10931)], 3.5)[:, :2]
    side = (line[1] - line[0]) / np.hypot(*(line[1] - line[0]))
    out = np.array([-side[1], side[0]])
    for p in line:
        a, b = p + out * 1.0, p + out * 6.0
        if distance(fields[0], *b[:, None])[0] < 0.5 or np.hypot(*(b - middle)) < 16:
            continue
        w = side * 0.07
        shape.quad(*((*q, DECK + 0.12) for q in (a - w, a + w, b + w, b - w)), FADED)
    # The landing circle of the helicopters.
    turn = np.linspace(0, 2 * np.pi, 41)
    ring = np.column_stack([np.cos(turn), np.sin(turn)])
    up = DECK + 0.13
    for p, q in itertools.pairwise(ring):
        corners = [
            middle + p * 14.6,
            middle + p * 15.1,
            middle + q * 15.1,
            middle + q * 14.6,
        ]
        shape.quad(*((*c, up) for c in corners), PAINT)
    u, v = np.array([0.80, 0.60]), np.array([-0.60, 0.80])
    for x, y, half, tall in (
        (-1.6, 0, 0.35, 2.5),
        (1.6, 0, 0.35, 2.5),
        (0, 0, 1.3, 0.35),
    ):
        c = middle + u * x + v * y
        ring4 = [c + u * s * half + v * t * tall for s, t in SQUARE]
        shape.quad(*((*p, up) for p in ring4), PAINT)
    # Lamp posts along the wall.
    for p in aside(along(WAVE_WALL, 38)[1:, :2], 2.8):
        tube(shape, [(*p, DECK), (*p, DECK + 9)], [0.11, 0.07], (0.30, 0.31, 0.32), 5)


def quays(shape, ground, random):
    """The old quay and the sea front."""
    quay(shape, OLD_QUAY, DECK, -4.0, np.array(PAVING) * 0.85, random)
    tarmac(shape, OLD_QUAY, DECK + 0.02, PAVING, random)
    gear(shape, OLD_QUAY[8], OLD_QUAY[9], DECK, 7, random)
    blocks(shape, OLD_QUAY[:2], (0.0, 5.0, DECK - 0.6, -1.8), random, 1.5)
    line = along(FRONT, 6.0)[:, :2]
    embankment(shape, line, ground, 6.0, PROMENADE, random)


def embankment(shape, line, ground, wide, least, random, colour=PAVING):
    """A quay wall with a walk behind it, on the left of a line; the water is on the right. ground: a
    function of east and north."""
    line = np.asarray(line, float)
    back = aside(line, wide)
    up = np.maximum(ground(*aside(line, wide + 2).T) + 0.12, least)
    up = np.convolve(np.pad(up, 4, mode="edge"), np.ones(9) / 9, "valid")
    edge = aside(line, 0.45)
    for i in range(len(line) - 1):
        a, b, c, d = line[i], line[i + 1], back[i + 1], back[i]
        ua, ub = up[i], up[i + 1]
        climb = (b - a) * (ub - ua) / ((b - a) @ (b - a))
        shape.solid([a, b, edge[i + 1], edge[i]], [(*climb, ua + 0.5)])
        shape.solid([a, b, c, d], [(*climb, ua)])
        for foot, share, paint in ((-3.0, 0.0, WEED), (TIDE - 0.6, 1.0, STONE)):
            la, lb = (foot, foot)
            ha, hb = (TIDE - 0.6,) * 2 if share == 0 else (ua + 0.5, ub + 0.5)
            p = weathered(
                np.tile(mottled(paint, random), (4, 1)), [la, lb, hb, ha], random
            )
            shape.quad((*a, la), (*b, lb), (*b, hb), (*a, ha), p)
        # A low parapet, and the walk.
        e, f = edge[i], edge[i + 1]
        paint = mottled(CONCRETE, random)
        shape.quad(
            (*a, ua + 0.5), (*b, ub + 0.5), (*f, ub + 0.5), (*e, ua + 0.5), paint
        )
        shape.quad((*f, ub), (*e, ua), (*e, ua + 0.5), (*f, ub + 0.5), paint)
        paint = mottled(colour, random, 0.06)
        shape.quad((*e, ua), (*f, ub), (*c, ub), (*d, ua), paint)
        shape.quad((*c, ub - 1.2), (*d, ua - 1.2), (*d, ua), (*c, ub), paint * 0.8)


def castle(shape, ground, random):
    """Castelo da Concepcion: a battery of fifteen embrasures over the harbour, and behind it, two
    metres higher, the yard with its quarters."""
    ring = np.asarray(CASTLE, float)
    floor, yard = BATTERY, BATTERY + 1.9
    top_of(shape, ring, floor, (0.33, 0.32, 0.27))
    shape.solid(ring, floor)
    low = ground(*ring.T)

    def rampart(a, b, foot, gaps, high, thick=1.7):
        """A stretch of the wall of the battery, open at every gap."""
        a, b = np.asarray(a, float), np.asarray(b, float)
        long = np.hypot(*(b - a))
        side = (b - a) / long
        wall(shape, [a, b], foot, floor + 0.7, thick, SCHIST, random, (2.2, 1.1))
        ends = [0.0]
        for i in range(gaps):
            middle = long * (i + 0.5) / gaps
            ends += [middle - 0.75, middle + 0.75]
        ends.append(long)
        for p, q in zip(ends[::2], ends[1::2], strict=True):
            line = [a + side * p, a + side * q]
            wall(shape, line, floor + 0.6, high, thick, SCHIST, random, (2.2, 1.1))
        # A thin course of paler stone along the top of the wall.
        wall(shape, [a, b], floor + 0.45, floor + 0.7, thick + 0.1, STONE, random)

    gaps = {0: 4, 2: 4, 3: 5, 4: 2}  # west, south, south-east and east
    for i in range(6):
        a, b = ring[i], ring[(i + 1)]
        foot = min(low[i], low[i + 1], floor) - 2.5
        rampart(a, b, foot, gaps.get(i, 0), floor + 2.3)
    # The side of the land: a plain wall with loopholes, seen as a line of dark slots.
    land = [ring[5], ring[6], (-12141, -10616), ring[8], ring[0]]
    for a, b in itertools.pairwise(land):
        a, b = np.asarray(a), np.asarray(b)
        foot = float(ground(*np.array([a, b]).T).min()) - 2
        high = max(yard + 3.2, float(ground(*np.array([a, b]).T).max()) + 2.6)
        wall(shape, [a, b], foot, high, 0.9, SCHIST, random, (2.2, 1.1))
        side = (b - a) / np.hypot(*(b - a))
        out = np.array([side[1], -side[0]]) * 0.03
        for t in np.arange(2.0, np.hypot(*(b - a)) - 1, 2.6):
            p, q = a + side * (t - 0.12), a + side * (t + 0.12)
            homes.quad_strip(
                shape, p, q, high - 1.7, high - 0.8, out, (0.03, 0.03, 0.03)
            )
    # The yard, over its own wall.
    terrace = [(-12146.5, -10622), (-12140, -10638.5), (-12127, -10639)]
    terrace += [(-12117, -10630.5), (-12118.5, -10614.2), (-12141, -10617.5)]
    terrace += [(-12150, -10620)]
    top_of(shape, terrace, yard, (0.085, 0.115, 0.045))
    shape.solid(terrace, yard)
    edge = [np.array(p) for p in terrace]
    for a, b in itertools.pairwise(edge):
        wall(shape, [a, b], floor - 0.5, yard + 0.35, 0.7, SCHIST, random, (2.2, 1.1))
    # Quarters, guard house, kitchen and powder store, with their roofs of tiles.
    plaster = np.array((0.62, 0.59, 0.52))
    roof = np.array(homes.ROOFS[2])
    for middle, turn, half, up in (
        ((-12129.5, -10620.0), 6.0, (11.6, 2.9), 3.1),
        ((-12147.0, -10621.7), 25.0, (3.4, 2.7), 3.0),
        ((-12110.7, -10617.0), 86.0, (2.9, 2.6), 3.1),
        ((-12132.8, -10636.5), -4.0, (5.6, 2.0), 2.4),
    ):
        side = np.array([np.cos(np.radians(turn)), np.sin(np.radians(turn))])
        across = np.array([-side[1], side[0]])
        plan = (
            np.array(middle)
            + SQUARE[:, :1] * half[0] * side
            + SQUARE[:, 1:] * half[1] * across
        )
        for a, b in zip(plan, np.roll(plan, -1, 0), strict=True):
            face(shape, a, b, floor - 0.5, yard + up, SCHIST, random, (2.2, 1.1))
            homes.windows(shape, a, b, yard - 0.4, 1, random)
        paint = (roof * random.uniform(0.9, 1.1), plaster * 0.6)
        homes.pitched(
            shape, np.array(middle), side, np.array(half), yard + up, paint, False
        )


def rail(shape, at, radius, up, sides=12, colour=(0.55, 0.56, 0.56)):
    """A railing round a gallery."""
    turn = np.arange(sides + 1) * 2 * np.pi / sides
    ring = np.column_stack([np.cos(turn), np.sin(turn)]) * radius + at
    for a, b in itertools.pairwise(ring):
        tube(shape, [(*a, up), (*a, up + 1.0)], [0.03, 0.03], colour, 3)
        for high in (0.5, 1.0):
            tube(shape, [(*a, up + high), (*b, up + high)], [0.025, 0.025], colour, 3)


def tower(shape, at, stages, sides=28):
    """A round tower from the profile of its wall: height, radius and the colour above."""
    for (low, r0, colour), (high, r1, _) in itertools.pairwise(stages):
        points = [(*at, low), (*at, max(high, low + 0.01))]
        if high - low > 0.1 and max(r0, r1) > 0.2:
            turn = np.arange(16) * np.pi / 8
            ring = at + np.column_stack([np.cos(turn), np.sin(turn)]) * max(r0, r1)
            if r1 < 0.15:  # a cone
                shape.solid(ring, low, low - 0.1, (high - low) / r0, r0)
            else:
                shape.solid(ring, high, low)
        tube(shape, points, [r0, r1], colour, sides)


def light(shape, name, ground):
    """Ortegal, Sarridal or the breakwater, with its lamp where the lists say. ground: a function of
    the plan. The other two are David's: landmarks.py."""
    east, north, lamp = LIGHTS[name]
    at = np.array([east, north])
    base = float(ground(np.array([east]), np.array([north]))[0])
    random = np.random.default_rng(5)
    grey = (0.3, 0.3, 0.3)
    glass = homes.GLASS
    if name == "ortegal":  # a white cylinder under a red lantern, on its esplanade
        floor, plan = ESPLANADE, ORTEGAL
        quay(shape, plan, floor + 0.2, floor - 9, (0.62, 0.60, 0.55), random)
        edge = np.array([*plan, plan[0]])
        wall(shape, edge, floor, floor + 0.9, 0.35, WHITE, random)
        tower(
            shape,
            at,
            [(floor, 2.0, WHITE), (lamp - 4.4, 2.0, RED), (lamp - 2.6, 2.0, RED)]
            + [
                (lamp - 2.0, 3.0, RED),
                (lamp - 1.6, 3.0, grey),
                (lamp - 1.59, 0.0, grey),
            ],
        )
        rail(shape, at, 2.9, lamp - 1.6)
        tower(
            shape,
            at,
            [(lamp - 1.6, 1.3, RED), (lamp - 0.8, 1.3, glass), (lamp + 1.0, 1.3, RED)]
            + [
                (lamp + 1.02, 1.55, RED),
                (lamp + 1.9, 0.1, grey),
                (lamp + 3.2, 0.03, grey),
            ],
        )
        return
    if (
        name == "sarridal"
    ):  # a red tube that opens like a trumpet, with its solar panels
        foot = lamp - 7.0
        box(shape, at, 2.0, min(base, foot) - 2, foot + 0.6, CONCRETE)
        shape.solid(at + SQUARE * 2.0, foot + 0.6)
        tower(
            shape,
            at,
            [(foot + 0.6, 1.15, RED), (foot + 1.6, 0.85, RED), (lamp - 3.0, 0.85, RED)]
            + [(lamp - 1.2, 1.6, RED), (lamp - 0.9, 1.6, RED), (lamp - 0.89, 0.0, RED)],
        )
        rail(shape, at, 1.5, lamp - 0.9)
        tower(
            shape,
            at,
            [
                (lamp - 0.9, 0.3, grey),
                (lamp - 0.3, 0.3, glass),
                (lamp + 0.9, 0.0, grey),
            ],
        )
        p = at + (1.2, -0.6)
        corners = [(*(p + (-0.7, 0)), lamp - 0.4), (*(p + (0.7, 0)), lamp - 0.4)]
        corners += [(*(p + (0.7, 0.9)), lamp + 0.9), (*(p + (-0.7, 0.9)), lamp + 0.9)]
        shape.quad(*corners, (0.03, 0.04, 0.08))
        return
    if name == "breakwater":  # the little red light at its end
        box(shape, at, 2.3, DECK, DECK + 2.6, CONCRETE)
        box(shape, at, 2.6, DECK + 2.6, DECK + 2.9, PAVING)
        shape.solid(at + SQUARE * 2.45, DECK + 2.9)
        foot = DECK + 2.9
        tower(
            shape,
            at,
            [(foot, 0.95, RED), (lamp - 1.0, 0.85, RED), (lamp - 0.9, 1.45, RED)]
            + [(lamp - 0.6, 1.45, RED), (lamp - 0.59, 0.0, RED)],
            20,
        )
        rail(shape, at, 1.4, lamp - 0.6)
        tower(
            shape,
            at,
            [
                (lamp - 0.6, 0.35, RED),
                (lamp - 0.25, 0.35, glass),
                (lamp + 0.35, 0.4, RED),
            ]
            + [(lamp + 0.7, 0.05, grey), (lamp + 1.3, 0.02, grey)],
            12,
        )


def boat(shape, east, north, turn, long, paint):
    """A small fishing boat at its mooring, with its wheelhouse."""
    tall = min(0.35 + 0.07 * long, 1.5)
    along = np.array([np.cos(turn), np.sin(turn)])
    across = np.array([-along[1], along[0]])
    # Half of the hull at three heights: foot, water line and deck.
    line = np.array([(-1, 0.75), (-0.3, 1), (0.45, 0.85), (1, 0.02)])
    rings = []
    for size, up in ((0.55, -0.5), (0.9, 0.1), (1.0, 0.9)):
        half = line * (long / 2 * (0.9 + 0.1 * size), long * 0.17 * size)
        half = np.concatenate([half * (1, -1), half[::-1]])
        plan = (east, north) + half[:, :1] * along + half[:, 1:] * across
        bow = 0.35 * (half[:, 0] > 0.7 * long / 2)
        rings.append(np.column_stack([plan, (up + bow) * tall]))
    for low, high, colour in ((0, 1, (0.25, 0.04, 0.03)), (1, 2, paint)):
        a, b = rings[low], rings[high]
        for i in range(len(a)):
            j = (i + 1) % len(a)
            shape.quad(a[i], a[j], b[j], b[i], colour)
    deck = rings[2]
    shape.add(
        [[deck[0], deck[i], deck[i + 1]] for i in range(1, 7)], (0.30, 0.24, 0.16)
    )
    middle, deck = np.array([east, north]), 0.9 * tall
    house = middle - along * long * 0.14
    shape.solid(rings[2][:, :2], deck, -0.5 * tall)
    shape.solid(house + SQUARE * long * 0.085, deck + 1.9, deck)
    box(shape, house, long * 0.085, deck, deck + 1.9, WHITE)
    box(shape, house, long * 0.087, deck + 1.05, deck + 1.55, homes.GLASS)
    mast = middle + along * long * 0.12
    tube(shape, [(*mast, deck), (*mast, deck + long * 0.33)], [0.07, 0.04], WHITE, 4)


PAINTS = [WHITE, WHITE, (0.05, 0.16, 0.34), (0.06, 0.25, 0.14), (0.45, 0.06, 0.04)]


def boats(shape, afloat, random):
    """Small boats at their moorings and the fishing boats along the quays. afloat: a function of the
    plan that says where there is water enough."""
    east, north = random.uniform((-12035, -10800), (-11640, -10510), (260, 2)).T
    ok = afloat(east, north)
    placed = np.zeros((0, 2))
    for place in np.column_stack([east, north])[ok]:
        if len(placed) and np.hypot(*(placed - place).T).min() < 14:
            continue
        placed = np.vstack([placed, place])
        long = random.uniform(4.5, 9.5)
        turn = 1.1 + random.normal(0, 0.2)
        if long < 7 and "chalana" not in landmarks.MISSING:
            landmarks.boat(shape, *place, turn, random)
        else:
            boat(shape, *place, turn, long, PAINTS[random.integers(5)])
        if len(placed) == 70:
            break
    # Side by side with the quays, as in the photograph: how far along each, and how long.
    corner, end = np.array(BERTHS[0]), np.array(BERTHS[1])
    finger = np.array(FINGER[1])
    for a, b, shares in (
        (corner, end, (0.10, 0.24, 0.40, 0.52, 0.68, 0.85)),
        (corner, finger, (0.14, 0.24, 0.42, 0.52, 0.72, 0.84)),
    ):
        side = (b - a) / np.hypot(*(b - a))
        out = np.array([side[1], -side[0]])
        out = out if (np.array([-12000, -10800]) - a) @ out > 0 else -out
        for share in shares:
            long = random.uniform(11, 19)
            place = a + (b - a) * share + out * (long * 0.17 + 0.7)
            turn = np.arctan2(side[1], side[0]) + np.pi * (random.random() < 0.3)
            boat(shape, *place, turn, long, PAINTS[1 + random.integers(4)])
