"""Houses: their walls, roofs, windows and galleries over the footprints of the cadastre.

Plan and floors are those of the cadastre, the height that of the IGN where it knows better, and the
paint of the roof what the orthophoto shows; the rest is invented."""

import itertools
import json
import subprocess
import sys
from pathlib import Path

import coast
import numpy as np

CADASTRE = Path.home() / ".cache/arela/data/geo/cadastre"
READER = Path(__file__).parents[1] / "geo/houses.py"
ORIGIN = np.array([587000, 4845000])  # EPSG:25829
# Walls: how often, and their colour. White and cream rule in the open photographs of the town, which
# were only looked at; then pale paints, a few muted ones, and bare granite.
PAINTS = [
    (0.44, (0.70, 0.69, 0.655)),
    (0.21, (0.655, 0.605, 0.49)),
    (0.11, (0.57, 0.56, 0.53)),
    (0.07, (0.62, 0.53, 0.33)),
    (0.04, (0.55, 0.38, 0.32)),
    (0.03, (0.47, 0.54, 0.56)),
    (0.03, (0.50, 0.55, 0.45)),
    (0.03, (0.50, 0.36, 0.21)),
    (0.04, (0.32, 0.29, 0.24)),
]
CEMENT = [
    (0.40, 0.39, 0.365),
    (0.46, 0.44, 0.39),
    (0.31, 0.31, 0.30),
    (0.40, 0.27, 0.19),
]
# Tiles: pale orange when new, then sandy, with grey and yellow lichen.
TILES = [(0.36, 0.215, 0.125), (0.49, 0.225, 0.105), (0.60, 0.265, 0.115)]
ROOFS = [(0.50, 0.22, 0.105), (0.43, 0.21, 0.11), (0.56, 0.25, 0.115)]
SLATE = [(0.060, 0.064, 0.072), (0.085, 0.088, 0.095)]
SHEET = [(0.20, 0.20, 0.195), (0.155, 0.155, 0.15), (0.24, 0.235, 0.22)]  # fibre cement
METAL, TERRACE = (0.40, 0.42, 0.44), (0.24, 0.225, 0.20)
GRANITE = (0.34, 0.32, 0.28)
GLASS, FRAME = (0.025, 0.030, 0.036, 0.0), (0.72, 0.72, 0.70)
SQUARE = np.array([(-1, -1), (1, -1), (1, 1), (-1, 1)])


def area_of(ring):
    x, y = (ring - ring[0]).T
    return (x @ np.roll(y, -1) - y @ np.roll(x, -1)) / 2


def rectangle(ring):
    """The smallest rectangle around a ring: middle, unit vector along its long side, half sides."""
    best = None
    for side in np.roll(ring, -1, 0) - ring:
        length = np.hypot(*side)
        if length < 0.3:
            continue
        along = side / length
        across = np.array([-along[1], along[0]])
        u, v = ring @ along, ring @ across
        half = np.array([np.ptp(u), np.ptp(v)]) / 2
        if best is None or half.prod() < best[2].prod():
            middle = along * (u.min() + half[0]) + across * (v.min() + half[1])
            best = (middle, along, half)
    middle, along, half = best
    if half[0] < half[1]:
        along, half = np.array([-along[1], along[0]]), half[::-1]
    return middle, along, half


def ears(ring):
    """Triangles of a simple counter-clockwise polygon."""
    left, out = list(range(len(ring))), []

    def turn(a, b, c):
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])

    while len(left) > 3:
        for i in range(len(left)):
            a, b, c = left[i - 1], left[i], left[(i + 1) % len(left)]
            p, q, r = ring[a], ring[b], ring[c]
            if turn(p, q, r) <= 1e-9:
                continue
            if any(
                turn(p, q, s) >= 0 and turn(q, r, s) >= 0 and turn(r, p, s) >= 0
                for s in (ring[k] for k in left if k not in (a, b, c))
            ):
                continue
            out.append((a, b, c))
            del left[i]
            break
        else:
            return out  # it crosses itself: good enough for a roof
    return [*out, tuple(left)]


def box(shape, middle, half, low, high, colour):
    signs = np.array([(-1, -1), (1, -1), (1, 1), (-1, 1)])
    ring = np.asarray(middle) + signs * half
    for a, b in zip(ring, np.roll(ring, -1, 0), strict=True):
        shape.quad((*a, low), (*b, low), (*b, high), (*a, high), colour)
    shape.quad(*(np.append(p, high) for p in ring), colour)


def windows(shape, a, b, base, floors, random, style=(2.7, 0.54, 1.0)):
    """Rows of windows on the wall from a to b (plan), whose outside is on the right. style: metres
    between them, half their width and the height of their sill."""
    bay, pane, sill = style
    along = b - a
    wide = np.hypot(*along)
    count = int((wide - 0.8) / bay)
    if count < 1:
        return
    along = along / wide
    out = np.array([along[1], -along[0], 0])
    for floor in range(floors):
        for i in range(count):
            if random.random() < 0.12:
                continue
            middle = a + along * wide * (i + 0.5) / count
            door = floor == 0 and i == count // 2
            low = base + 2.9 * floor + (0.1 if door else sill)
            high = base + 2.9 * floor + 2.3
            for half, grow, away, colour in (
                (pane + 0.12, 0.12, 0.03, FRAME),
                (pane, 0.0, 0.06, GLASS),
            ):
                p, q = middle - along * half, middle + along * half
                corners = [
                    np.array([*p, low - grow]),
                    np.array([*q, low - grow]),
                    np.array([*q, high + grow]),
                    np.array([*p, high + grow]),
                ]
                shape.quad(*(c + out * away for c in corners), colour)


def quad_strip(shape, a, b, low, high, out, colour):
    """An upright rectangle from a to b (plan), moved outwards."""
    p, q = a + out, b + out
    shape.quad((*p, low), (*q, low), (*q, high), (*p, high), colour)


def gallery(shape, a, b, base, floors, random):
    """The white glazed balcony of the houses of the coast, over the upper floors of a front whose
    outside is on the right of a to b."""
    along = b - a
    wide = np.hypot(*along)
    along = along / wide
    out = np.array([along[1], -along[0]])
    share = 0.5 * random.uniform(0.6, 0.92)
    p, q = a + along * wide * (0.5 - share), a + along * wide * (0.5 + share)
    low, high, deep = base + 2.75, base + 2.9 * floors - 0.05, 0.75
    ring = [p, p + out * deep, q + out * deep, q]
    shape.solid(ring, high, low)
    for u, v in itertools.pairwise(ring):
        shape.quad((*u, low), (*v, low), (*v, high), (*u, high), FRAME)
        side = (v - u) / np.hypot(*(v - u))
        away = np.array([side[1], -side[0]]) * 0.03
        panes = max(int(np.hypot(*(v - u)) / 0.95), 1)
        cell = np.hypot(*(v - u)) / panes
        for floor in range(1, floors):
            for i in range(panes):
                c, d = u + side * (i * cell + 0.09), u + side * ((i + 1) * cell - 0.09)
                foot = base + 2.9 * floor + 0.75
                quad_strip(shape, c, d, foot, foot + 1.55, away, GLASS)
    for up, turn in ((high, 1), (low, -1)):
        shape.quad(*((*x, up) for x in ring[::-turn]), np.array(FRAME) * 0.9)


def balconies(shape, a, b, base, floors, wall):
    """Slabs with their parapet along the front of a block of flats."""
    along = b - a
    wide = np.hypot(*along)
    along = along / wide
    out = np.array([along[1], -along[0]])
    count = max(int(wide / 7), 1)
    for floor in range(1, floors):
        for i in range(count):
            middle = a + along * wide * (i + 0.5) / count + out * 0.5
            ends = middle - along * 1.9, middle + along * 1.9
            low = base + 2.9 * floor - 0.1
            deep = [ends[0] - out * 0.5, ends[0] + out * 0.5]
            deep += [ends[1] + out * 0.5, ends[1] - out * 0.5]
            shape.solid(deep, low + 1.05, low)
            quad_strip(shape, *ends, low, low + 1.05, out * 0.5, wall * 0.93)
            p, q = ends
            for up, turn in ((low + 0.2, 1), (low, -1)):
                deck = [p + out * 0.5, q + out * 0.5, q - out * 0.5, p - out * 0.5]
                shape.quad(*((*x, up) for x in deck[::turn]), wall * 0.7)


def inset(ring, away):
    """A counter-clockwise ring moved inwards, or nothing when it folds over."""
    before, after = ring - np.roll(ring, 1, 0), np.roll(ring, -1, 0) - ring
    before /= np.maximum(np.hypot(*before.T), 1e-6)[:, None]
    after /= np.maximum(np.hypot(*after.T), 1e-6)[:, None]
    left = np.column_stack([-before[:, 1] - after[:, 1], before[:, 0] + after[:, 0]])
    size = 1 + (before * after).sum(1)
    if (size < 0.25).any():
        return None
    out = ring + away * left / size[:, None]
    kept = ((np.roll(out, -1, 0) - out) * after).sum(1)
    return out if (kept > 0.05).all() else None


def sloped(shape, ring, top, roof, wall):
    """A roof over any footprint: slopes from the eaves up to a flat ridge."""
    size = np.sqrt(area_of(ring))
    for away in (0.32 * size, 0.2 * size, 0.1 * size):
        inner, eave = inset(ring, min(away, 5.0)), inset(ring, -0.4)
        if inner is not None and eave is not None:
            break
    else:
        cap = np.column_stack([ring, np.full(len(ring), top)])
        faces = ears(ring)
        if faces:
            shape.add(cap[np.array(faces)], roof)
        shape.solid(ring, top)
        return
    rise = 0.40 * min(away, 5.0)
    shape.solid(ring, top, share=0.40, away=min(away, 5.0))
    low = np.column_stack([eave, np.full(len(ring), top - 0.12)])
    high = np.column_stack([inner, np.full(len(ring), top + rise)])
    under = np.column_stack([ring, np.full(len(ring), top - 0.2)])
    for i in range(len(ring)):
        j = (i + 1) % len(ring)
        shape.quad(low[i], low[j], high[j], high[i], roof * (0.94 + 0.12 * (i % 2)))
        shape.quad(under[i], under[j], low[j], low[i], wall * 0.6)
    faces = ears(inner)
    if faces:
        shape.add(high[np.array(faces)], roof)


def slope(shape, a, b, c, d, roof):
    """One slope of a roof, with its mended and its mossy patches. a, b: the eaves; c, d: the ridge."""
    random = np.random.default_rng(abs(int(a[0] * 100)))
    count = max(round(np.hypot(*(b - a)[:2]) / 3), 1)
    tone = random.lognormal(0, 0.2, (3, count + 1, 1)) * random.normal(
        1, 0.03, (3, count + 1, 3)
    )
    tone[0] *= 0.9  # moss gathers at the eaves
    u, v = (
        np.linspace(0, 1, count + 1)[None, :, None],
        np.array([0, 0.5, 1])[:, None, None],
    )
    at = (a + (b - a) * u) * (1 - v) + (d + (c - d) * u) * v
    for i in range(2):
        for j in range(count):
            corners = [(i, j), (i, j + 1), (i + 1, j + 1), (i + 1, j)]
            shape.quad(
                *(at[k] for k in corners), roof * np.array([tone[k] for k in corners])
            )


def pitched(shape, middle, along, half, top, paint, hip):
    """Eaves, slopes and ridge over a rectangle, with gables or, with hip, four slopes. paint: the
    colours of the roof and of the wall. Gives the height of the ridge."""
    roof, wall = paint
    across = np.array([-along[1], along[0]])
    rise = min(0.44 * half[1], 3.4)
    over = 0.45
    drop = over * rise / half[1]
    back = min(half[1] * 0.95, half[0] * 0.98) if hip else -over

    def at(u, v, up):
        return np.array([*(middle + u * along + v * across), up])

    ends = [
        at(-half[0] + back, 0, top + rise + 0.1),
        at(half[0] - back, 0, top + rise + 0.1),
    ]
    eave = [
        at(s * (half[0] + over), t * (half[1] + over), top + 0.1 - drop)
        for s, t in SQUARE
    ]
    ring = [at(s * half[0], t * half[1], top - 0.05) for s, t in SQUARE]
    # As high at the first corner as the slope is there, and up from its eaves.
    steep = (rise + drop) / (back + over) if hip else 0.0
    sides = [
        (across, rise / half[1], top + 0.1),
        (along, steep, top + 0.1 - drop + steep * over),
    ]
    slopes = []
    for way, much, eaves in sides[: 2 if hip else 1]:
        far = 2 * (half[1] if way is across else half[0])
        slopes += [(*way * much, eaves), (*-way * much, eaves + far * much)]
    shape.solid(ring, slopes)
    slope(shape, eave[0], eave[1], ends[1], ends[0], roof)
    slope(shape, eave[2], eave[3], ends[0], ends[1], roof * 0.96)
    down = np.array([0, 0, 0.14])
    for i in range(4):
        j = (i + 1) % 4
        side = i % 2 == 1
        if side and not hip:
            peak = at((1 if i == 1 else -1) * half[0], 0, top + rise)
            shape.add([[ring[i], ring[j], peak]], wall)
            continue
        if side:
            shape.add([[eave[i], eave[j], ends[1 if i == 1 else 0]]], roof * 0.92)
        # The edge of the tiles, and the shade under the eaves.
        shape.quad(eave[i] - down, eave[j] - down, eave[j], eave[i], roof * 0.6)
        shape.quad(ring[i], ring[j], eave[j] - down, eave[i] - down, wall * 0.62)
    return top + rise


def house(
    shape, ring, floors, ground, paint, random, tall=None, old=False, shared=None
):
    """One part of a building over its footprint. ground: heights of its corners. paint: "tile",
    "slate", "sheet", "metal" or "terrace", and how fresh or how light it is. tall: measured height of its walls. old: in
    the old town, where the galleries are. shared: a function of a point that says whether there is
    another building."""
    if area_of(ring) < 0:
        ring, ground = ring[::-1], ground[::-1]
    area = area_of(ring)
    floors = max(floors, 1)
    base, foot = float(np.median(ground)), float(ground.min()) - 1.5
    top = base + 2.9 * floors + 0.3 + random.uniform(-0.3, 0.55)
    if tall is not None and floors < 3 and tall > 2.9 * floors + 2:
        top = base + min(tall, 9.0)  # a hall
    wall = np.array(PAINTS[random.choice(len(PAINTS), p=[p for p, _ in PAINTS])][1])
    age = random.beta(1.5, 2.2)  # 0, just painted; 1, stained and flaking
    wall = wall * (1.05 - 0.2 * age) * random.normal(1, 0.03, 3)
    kind, light = paint
    if kind == "tile":
        fresh = np.clip(light + random.normal(0, 0.24), 0, 1) * 2
        roof = np.array(
            [np.interp(fresh, (0, 1, 2), x) for x in zip(*TILES, strict=True)]
        )
        roof = roof * random.normal(1, 0.05, 3)
    else:
        colours = {
            "slate": SLATE,
            "sheet": SHEET,
            "metal": [METAL],
            "terrace": [TERRACE],
        }
        roof = np.array(colours[kind][random.integers(len(colours[kind]))]) * light
        roof = roof * (1.1 - 0.3 * age) * random.normal(1, 0.03, 3)
    middle, along, half = rectangle(ring)
    across = np.array([-along[1], along[0]])
    square = area / (4 * half.prod()) > 0.8
    pitch = square and 16 < area < 900 and kind != "terrace" and half[1] > 1.2
    if pitch:
        ring = (
            middle + SQUARE[:, :1] * half[0] * along + SQUARE[:, 1:] * half[1] * across
        )
    sides = list(zip(ring, np.roll(ring, -1, 0), strict=True))
    long = [np.hypot(*(b - a)) for a, b in sides]
    party = []  # whether each side stands against another house
    for (a, b), n in zip(sides, long, strict=True):
        out = np.array([b[1] - a[1], a[0] - b[0]]) / max(n, 0.1)
        party.append(shared is not None and shared((a + b) / 2 + out * 0.7))
    free = np.where(party, 0.2, 1) * long
    front = int(np.argmax(free))
    stone = GRANITE if random.random() < 0.45 else wall * 0.8
    for i, (a, b) in enumerate(sides):
        # A wall against the next house has no windows; one in three was never painted.
        bare = party[i] and random.random() < 0.35
        own = np.array(CEMENT[random.integers(4)]) if bare else wall
        shape.quad((*a, foot), (*b, foot), (*b, base + 0.7), (*a, base + 0.7), stone)
        # Rain and damp: darker at the foot and under the eaves.
        middle_ = base + 0.35 * (top - base) + 0.5
        dirt = 1 - age * random.uniform(0.1, 0.35, (2, 1))
        paint_ = np.array([own * dirt[0], own * dirt[0], own, own])
        shape.quad(
            (*a, base + 0.7), (*b, base + 0.7), (*b, middle_), (*a, middle_), paint_
        )
        paint_ = np.array([own, own, own * dirt[1], own * dirt[1]])
        shape.quad((*a, middle_), (*b, middle_), (*b, top), (*a, top), paint_)
        if party[i]:
            continue
        if area > 25:
            rows = int((top - base) / 2.9)
            if floors > 3:  # every block of flats has windows of its own
                own_ = np.random.default_rng(abs(int(middle.sum() * 100)))
                style = own_.uniform((2.2, 0.42, 0.35), (3.9, 0.95, 1.15))
                windows(shape, a, b, base, rows, own_, style)
                # As many draws as the other houses, so that nothing else in the town changes.
                random.random(max(int((long[i] - 0.8) / 2.7), 0) * rows)
            else:
                windows(shape, a, b, base, rows, random)
        if i == front and floors > 1 and long[i] > 5:
            if floors < 7 and random.random() < (0.7 if old else 0.45):
                gallery(shape, a, b, base, floors, random)
            elif floors > 3 and random.random() < 0.6:
                balconies(shape, a, b, base, floors, wall)
    if pitch:
        alone = half[0] / half[1] < 1.9 and area > 60 and random.random() < 0.65
        ridge = pitched(shape, middle, along, half, top, (roof, wall), alone)
    elif kind == "terrace" or area < 16:
        # A flat roof behind its parapet.
        cap = np.column_stack([ring, np.full(len(ring), top - 0.7)])
        faces = ears(ring)
        if faces:
            shape.add(cap[np.array(faces)], roof)
        shape.solid(
            ring, top, share=-0.7, away=1.0
        )  # the parapet, without its inner wall
        for a, b in sides:
            shape.quad(
                (*b, top - 0.7), (*a, top - 0.7), (*a, top), (*b, top), wall * 0.8
            )
        ridge = top
    else:
        sloped(shape, ring, top, roof, wall)
        ridge = top + 1.2
    if area > 40 and random.random() < 0.7:
        inner = ring.mean(0) + (middle - ring.mean(0)) * 0.5
        at = inner + along * half[0] * random.uniform(-0.45, 0.45)
        box(shape, at, 0.38, top - 0.4, ridge + 0.8, wall * 0.75)
        shape.solid(at + SQUARE * 0.43, ridge + 0.95)
        box(shape, at, 0.48, ridge + 0.8, ridge + 0.95, np.array(GRANITE) * 0.7)


def roof_paint(photo, large=False):
    """Kind of roof, and how fresh its tiles or how light the rest is, from the raw colours (0 to 1)
    of the orthophoto on it. large: a hall, a market or a church, which is often not of tiles.

    Tiles are the rule on this coast. The photograph is hazy and rather blue, half of every roof may
    lie in shade, and tall buildings lean away from their footprint, so grey needs to be clear."""
    red = (photo[:, 0] - photo[:, 2]) / (photo.sum(1) + 1e-3)
    lit = photo.mean(1) > 0.42
    if lit.mean() < 0.3:
        return "tile", 0.35
    grey = (red[lit] < 0.012).mean()
    if grey < (0.75 if large else 0.95) or (np.median(red[lit]) > -0.02 and not large):
        # Reddest where the tiles are new: 0.13 in the best of them, 0.02 under lichen.
        return "tile", float(np.clip((np.percentile(red[lit], 70) - 0.02) / 0.11, 0, 1))
    light = float(photo[lit].mean())
    for kind, least, usual in (("metal", 0.76, 0.82), ("sheet", 0.56, 0.65)):
        if light > least:
            return kind, float(np.clip((light / usual) ** 2, 0.7, 1.3))
    return "slate", float(np.clip(0.5 + 1.4 * light, 0.8, 1.3))


def belfry(shape, ring, ground):
    """The tower of the sanctuary of San Andres, at the west end of its church."""
    middle, along, half = rectangle(ring)
    along = -along if along[0] > 0 else along
    at, stone = middle + along * (half[0] + 1.6), (0.36, 0.34, 0.29)
    top = ground + 15
    box(shape, at, 2.1, ground - 2, top, stone)
    box(shape, at, 2.4, top, top + 0.5, stone)
    box(shape, at, 1.5, top + 0.5, top + 3.4, (0.70, 0.68, 0.62))
    signs = np.array([(-1, -1), (1, -1), (1, 1), (-1, 1)]) * 1.7
    foot = np.column_stack([at + signs, np.full(4, top + 3.4)])
    shape.solid(at + SQUARE * 2.1, top)
    shape.solid(at + SQUARE * 2.4, top + 0.5, top)
    shape.solid(at + SQUARE * 1.7, top + 3.4, top, share=2.6 / 1.7, away=1.7)
    tip = np.array([*at, top + 6])
    for a, b in zip(foot, np.roll(foot, -1, 0), strict=True):
        shape.add([[a, b, tip]], (0.33, 0.31, 0.27))


def cadastre(fields):
    """Every part of every building in the strip: floors and ring in local metres."""
    box = [
        *(fields.start + ORIGIN),
        *(fields.start + ORIGIN + 40 * coast.TILE),
    ]
    out = []
    for path in sorted(CADASTRE.glob("*.zip")):
        command = [sys.executable, "-I", str(READER), str(path), *map(str, box)]
        reply = subprocess.run(command, capture_output=True, check=True)
        for floors, ring in json.loads(reply.stdout):
            out.append((floors, np.array(ring) - ORIGIN))
    return out
