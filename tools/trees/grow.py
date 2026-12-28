"""Four kinds of tree, six forms of each, at three distances: grow.py [folder]

Writes <kind>_<form>_<level>.glb and trees.json in derived/strip/forest. Forms 4 and 5 are bent by the
wind towards the east of the model (local +x). Level 0 is for near, 1 to 1 km, 2 beyond.
A tree is a skeleton of limbs with sprays of leaves on them. The three levels share skeleton, sprays
and colours; the leaves of the far ones are fewer and larger, as large as it takes to cover the same
part of the picture. Level 2 has 128 triangles at most: one cluster of Nanite.

What the vertices carry, for wind.hlsl:
  colour   square root of the albedo, with the shade inside the crown; alpha 0 bark, 1 leaf
  UV0      phase of the limb (0 to 1), how far it gives in a gust (share of the height)
  UV1      flutter of the leaf (0 to 1), height over the foot (share of the height)

A grove is four trees in one model, GROVE_SIDE metres across: the heart of the woods is made of them."""

import json
import struct
import sys
from pathlib import Path

import heath
import numpy as np
from PIL import Image, ImageDraw
from scipy import spatial
from scipy.cluster import vq

OUT = Path.home() / ".cache/arela/derived/strip/forest"
KINDS = ("gum", "pine", "oak", "scrub")
TALL = (22.0, 16.0, 12.0, 3.6)  # metres, as modelled
FORMS, BENT = 6, 4
MODELS = [f"{kind}_{form}_0" for kind in KINDS for form in range(FORMS)]
FINE = len(MODELS)  # the first of the pines with needles; after them, the shrubs
MODELS += [f"pine_{form}_fine" for form in range(FORMS)]
SHRUB = len(MODELS)
MODELS += [
    f"{name}_{form}" for name, (_, n) in heath.SHRUBS.items() for form in range(n)
]
GROVE, GROVES, GROVE_SIDE = len(MODELS), 4, 10.4  # after the shrubs
MODELS += [f"{kind}s_{form}_0" for kind in KINDS[:3] for form in range(GROVES)]
LEVELS = (None, 1280, 128)  # triangles at most
# Albedo of a leaf. The hue is that of the lit crowns in open photographs (docs/trees.md), how light
# it is comes from the lit crowns of the PNOA.
LEAF = np.array(
    [(0.098, 0.128, 0.086), (0.070, 0.092, 0.040), (0.053, 0.067, 0.029)]
    + [(0.084, 0.098, 0.042)]
)
YOUNG = np.array(  # the tips in the light
    [(0.150, 0.165, 0.098), (0.125, 0.144, 0.061), (0.076, 0.088, 0.038)]
    + [(0.130, 0.136, 0.058)]
)
BARK = np.array(
    [
        (0.34, 0.29, 0.23),
        (0.102, 0.084, 0.070),
        (0.15, 0.13, 0.105),
        (0.14, 0.115, 0.09),
    ]
)
# Leaves of a spray, length and width of a leaf, radius of a spray (m).
SPRAY = [(34, 0.46, 0.085, 0.62), (84, 0.30, 0.034, 0.16)]
SPRAY += [(22, 0.36, 0.23, 0.66), (22, 0.17, 0.085, 0.30)]


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def aim(turn, rise):
    return np.stack(
        [np.cos(turn) * np.cos(rise), np.sin(turn) * np.cos(rise), np.sin(rise)], -1
    )


class Tree:
    """Limbs (points, radii, phase, give) and sprays (rows of centre, direction, size, phase, give)."""

    def __init__(self, kind, form, fine=False):
        self.kind, self.form, self.tall = kind, form, TALL[kind]
        self.fine = fine  # to stand under: a twig for every brush
        self.random = np.random.default_rng(1000 + 10 * kind + form)
        self.bent = form >= BENT
        self.limbs, self.sprays = [], []
        (self.gum, self.pine, self.oak, self.scrub)[kind]()
        self.sprays = np.array(self.sprays)

    def trunk(self, top, thick, sweep):
        """A line that wanders, and that the wind has laid over if the form is a bent one."""
        random, tall = self.random, self.tall
        s = np.linspace(0, 1, 9)
        turn = random.uniform(0, 2 * np.pi, 3)
        wander = [
            sweep * tall * (np.sin(s * k + turn[0]) - np.sin(turn[0])) for k in (3, 4.4)
        ]
        lean = tall * (0.30 * s**1.4 if self.bent else random.normal(0, 0.025) * s)
        way = np.column_stack([wander[0] + lean, wander[1], s * tall * top])
        radius = thick * (1 - 0.86 * s**0.9)
        # The foot widens and goes on into the ground, for slopes.
        foot = np.vstack([way[0] - (0, 0, 1.6 if self.kind < 3 else 0.6), way[0]])
        way = np.vstack([foot, way[0] + (way[1] - way[0]) * 0.10, way[1:]])
        radius = np.concatenate([[thick * 1.9, thick * 1.55, thick * 1.02], radius[1:]])
        self.limbs.append((way, radius, 0.0, np.zeros(len(way))))
        self.way = way[1:]
        return lambda z: np.array(
            [np.interp(z, self.way[:, 2], self.way[:, i]) for i in (0, 1, 2)]
        )

    def limb(self, start, turn, rise, long, thick, curl, phase, give=0.0, points=5):
        """A branch that curls up (or hangs, if curl is negative). Gives more towards its tip."""
        random = self.random
        way, at = [np.asarray(start, float)], np.asarray(start, float)
        step = long / (points - 1)
        for i in range(points - 1):
            turn += random.normal(0, 0.16)
            rise = np.clip(rise + curl / (points - 1) + random.normal(0, 0.09), -1, 1.5)
            pull = np.array([0.55, 0, 0]) if self.bent else 0
            at = at + step * unit(aim(turn, rise) + pull)
            way.append(at)
        way = np.array(way)
        share = np.linspace(0, 1, points)
        gives = give + 0.35 * long / self.tall * share**1.5
        self.limbs.append((way, thick * (1 - 0.8 * share), phase, gives))
        return way, gives, turn, rise

    def spray(self, at, way, size, phase, give):
        self.sprays.append([*at, *unit(way), size, phase, give])

    def reach(self, turn):
        """The wind burns the crown on its side and draws it out on the other."""
        return 0.95 + 0.62 * np.cos(turn) if self.bent else 1.0

    def gum(self):
        """Eucalyptus globulus: a bare pale pole and a high, open crown in uneven storeys."""
        random, tall = self.random, self.tall
        at = self.trunk(0.95, 0.0105 * tall, 0.012)
        begin = random.uniform(0.40, 0.60)
        storeys = np.sort(random.uniform(begin, 0.97, random.integers(6, 9)))
        turn = random.uniform(0, 6.3)
        for storey in storeys:
            for _ in range(random.integers(3, 6)):
                turn += 2.4 + random.normal(0, 0.5)
                z = np.clip(storey + random.normal(0, 0.018), begin, 0.99)
                share = (z - begin) / (1 - begin)
                long = tall * 0.175 * (1.05 - 0.72 * share) * random.lognormal(0, 0.34)
                long = min(long * self.reach(turn), 0.30 * tall)
                phase = random.random()
                rise = random.uniform(0.55, 1.05)
                way, gives, _, _ = self.limb(
                    at(z * tall * 0.95), turn, rise, long, 0.05, -0.25, phase
                )
                self.twigs(way, gives, phase, 0.45, long, 3, (0.34, 0.60), 1.0)
        for _ in range(3):
            place = at(tall) + random.normal(0, 0.35, 3)
            self.spray(place, (0, 0, 1), 0.9, random.random(), 0.03)
        for _ in range(random.integers(0, 4)):  # what sprouts from the pole
            z = random.uniform(0.2, begin)
            place = at(z * tall) + aim(random.uniform(0, 6.3), 0.3) * 0.35
            self.spray(place, (0, 0, 1), 0.55, random.random(), 0.01)

    def pine(self):
        """Pinus pinaster: a dark trunk and a closed roof of rounded clumps; young, a full cone."""
        at = self.trunk(0.93, 0.0165 * self.tall, 0.020)
        if self.form < 2:
            self.cone(at)
        else:
            self.roof(at)

    def cone(self, at):
        """A young pine: whorls of branches from the ground to the tip, brushes all along them."""
        random, tall = self.random, self.tall
        wide = random.uniform(0.25, 0.30) * tall
        for z in np.linspace(0.05, 0.93, 12) + random.normal(0, 0.012, 12):
            first, count = random.uniform(0, 6.3), random.integers(5, 7)
            for j in range(count):
                turn = first + (j + random.uniform(-0.25, 0.25)) * 2 * np.pi / count
                long = (wide * (1 - z) ** 0.8 + 0.35) * random.uniform(0.82, 1.14)
                phase = random.random()
                way, gives, _, _ = self.limb(
                    *(at(z * tall * 0.95), turn, 0.10 + 0.45 * z, long, 0.045, 0.45),
                    phase,
                    points=4,
                )
                many = max(int(long / 0.42), 2)
                for s in np.linspace(0.30, 1, many):
                    k = min(int(s * 3), 2)
                    place = way[k] + (3 * s - k) * (way[k + 1] - way[k])
                    side = random.normal(0, 0.24, 3) * (1, 1, 0.45)
                    out = unit(way[-1] - way[0]) + 1.6 * side + (0, 0, 0.45)
                    size = random.uniform(0.85, 1.2)
                    self.spray(place + side, out, size, phase, gives[k + 1])
        for _ in range(5):
            place = at(tall) + random.normal(0, 0.16, 3)
            self.spray(place, (0, 0, 1), 1.0, random.random(), 0.02)

    def roof(self, at):
        """A grown pine: limbs that rise to clumps, which close into a dome, flat or round."""
        random, tall = self.random, self.tall
        wide = random.uniform(0.25, 0.29) * tall
        high = random.uniform(0.16, 0.27) * tall  # the flat ones and the round ones
        middle, clumps = 0.93 * tall - high, random.integers(16, 20)
        turn = random.uniform(0, 6.3)
        for i in range(clumps):
            turn += 2.4 + random.normal(0, 0.28)
            level = (
                1 - 1.35 * (i + 0.5) / clumps
            )  # from the top to a little under the middle
            flat = np.sqrt(1 - level**2) * wide * random.uniform(0.84, 1.10)
            flat *= self.reach(turn)
            z = middle + level * high + random.normal(0, 0.018 * tall)
            heart = at(z) * (1, 1, 0) + aim(turn, 0) * flat + (0, 0, z)
            foot = max(z - 0.55 * flat - 0.05 * tall, 0.46 * tall)
            root, s = at(min(foot, 0.92 * tall)), np.linspace(0, 1, 5)
            way = root + (heart - root) * s[:, None]
            way[:, 2] = root[2] + (heart[2] - root[2]) * s**1.35
            way[1:4] += random.normal(0, 0.10, (3, 3))
            phase, long = random.random(), np.linalg.norm(heart - root)
            gives = 0.35 * long / tall * s**1.5
            self.limbs.append((way, 0.080 * (1 - 0.75 * s), phase, gives))
            # Brushes over the upper side of a cushion, and some to close it below.
            size = tall * random.uniform(0.078, 0.108) * (1.12 if i < 3 else 1)
            n = 27
            rise = 1 - 1.45 * (np.arange(n) + 0.5) / n
            around = np.arange(n) * 2.4 + random.uniform(0, 6.3)
            ring = np.sqrt(1 - rise**2)
            out = np.column_stack([np.cos(around) * ring, np.sin(around) * ring, rise])
            out += random.normal(0, 0.13, (n, 3))
            for place in out:
                spot = heart + place * size * (1, 1, 0.60)
                self.spray(
                    spot,
                    place + (0, 0, 0.35),
                    random.uniform(0.9, 1.25),
                    phase,
                    gives[-1],
                )
            for place in out if self.fine else out[2::5]:
                twig = np.array([way[-2], heart + place * size * (0.8, 0.8, 0.45)])
                give = np.array([gives[-2], gives[-1]])
                self.limbs.append((twig, np.array([0.024, 0.008]), phase, give))
        for z in random.uniform(0.32, 0.46, 2):  # dead
            self.limb(
                *(at(z * tall), random.uniform(0, 6.3), 0.0),
                *(random.uniform(0.5, 1.4), 0.028, -0.2, 0.0),
                points=3,
            )

    def oak(self):
        """Quercus robur or a chestnut: it forks low into heavy limbs, and is wider than a ball."""
        random, tall = self.random, self.tall
        fork = random.uniform(0.20, 0.30)
        at = self.trunk(0.80, 0.026 * tall, 0.018)
        turn = random.uniform(0, 6.3)
        for i in range(random.integers(12, 15)):
            turn += 2.4 + random.normal(0, 0.35)
            share = (i + random.random()) / 14
            long = tall * (0.40 - 0.16 * share) * random.lognormal(0, 0.2)
            long *= self.reach(turn)
            phase = random.random()
            start = at(tall * (fork + 0.50 * share))
            rise = 0.25 + 0.75 * share + random.normal(0, 0.12)
            way, gives, _, _ = self.limb(
                start, turn, rise, long, 0.11 * tall / 12, 0.35, phase, points=6
            )
            for place in (0.35, 0.52, 0.68, 0.84, 1.0):
                j = place * (len(way) - 1)
                k = min(int(j), len(way) - 2)
                root = way[k] + (j - k) * (way[k + 1] - way[k])
                bough, more, _, _ = self.limb(
                    *(
                        root,
                        turn + random.normal(0, 0.95),
                        rise + random.normal(0, 0.4),
                    ),
                    *(long * random.uniform(0.30, 0.52), 0.035, 0.2, phase, gives[k]),
                    points=4,
                )
                self.twigs(bough, more, phase, 0.3, long * 0.45, 2, (0.35, 0.7), 1.0)
        for _ in range(8):
            place = at(tall * 0.80) + random.normal(0, 0.09 * tall, 3) * (1, 1, 0.7)
            self.spray(place, (0, 0, 1), 1.1, random.random(), 0.02)

    def scrub(self):
        """Willow, laurel and tall gorse: many stems from the ground, an uneven low mound."""
        random, tall = self.random, self.tall
        self.trunk(0.55, 0.012 * tall, 0.03)
        turn = random.uniform(0, 6.3)
        for _ in range(random.integers(13, 18)):
            turn += 2.4 + random.normal(0, 0.4)
            rise = random.uniform(0.35, 1.35)
            long = tall * random.uniform(0.55, 1.0) * (0.72 + 0.28 * np.sin(rise))
            long *= min(self.reach(turn), 1.25)
            phase = random.random()
            foot = aim(turn, 0) * random.uniform(0.05, 0.35) + (0, 0, -0.15)
            way, gives, _, _ = self.limb(foot, turn, rise, long, 0.035, 0.15, phase)
            self.twigs(way, gives, phase, 0.3, long, 4, (0.16, 0.34), 1.0)

    def twigs(self, way, gives, phase, begin, long, count, reach, size):
        """Twigs on the outer part of a branch, with a spray at the end of each and one on its tip."""
        random = self.random
        heading = unit(way[-1] - way[-2])
        for place in np.linspace(begin, 1, count):
            j = np.clip(place + random.normal(0, 0.05), 0, 1) * (len(way) - 1)
            k = min(int(j), len(way) - 2)
            root = way[k] + (j - k) * (way[k + 1] - way[k])
            for side in (-1, 1) if self.kind != 0 else (random.choice([-1, 1]),):
                if random.random() < 0.12:
                    continue  # gaps
                across = np.cross(heading, (0, 0, 1)) * side
                rise = 0.55 if self.kind == 1 else 0.25
                aside = unit(0.6 * heading + across + (0, 0, rise)) * long
                tip = root + aside * random.uniform(*reach) * (1.25 - 0.6 * place)
                give = gives[k] + 0.02
                self.limbs.append(
                    (np.array([root, tip]), np.array([0.018, 0.006]), phase)
                    + (np.array([gives[k], give]),)
                )
                self.spray(
                    tip, tip - root, size * random.uniform(0.8, 1.25), phase, give
                )
                if self.kind == 1:  # a brush of needles along the twig as well
                    half = root + 0.55 * (tip - root) + random.normal(0, 0.05, 3)
                    self.spray(half, tip - root, 0.85 * size, phase, give)
        self.spray(way[-1], heading, 1.1 * size, phase, gives[-1])


def shade(sprays, radius):
    """Light that reaches every spray: less with leaves above it, or around it."""
    centre = sprays[:, :3]
    find = spatial.cKDTree(centre)
    above = sum(
        find.query_ball_point(centre + (0, 0, r), r, return_length=True)
        for r in (1.6 * radius, 3.2 * radius)
    )
    return 0.36 + 0.76 * np.exp(-above / (0.55 * np.percentile(above, 75) + 1))


class Mesh:
    def __init__(self, tall):
        self.tall, self.parts, self.count = tall, [], 0

    def add(self, position, normal, colour, leaf, phase, give, flutter, triangles):
        n = len(position)
        height = np.clip(position[:, 2] / self.tall, 0, 1.2)
        rest = [np.broadcast_to(x, n) for x in (leaf, phase, give, flutter)]
        row = [position, normal, colour, *(x[:, None] for x in (*rest, height))]
        self.parts.append((np.hstack(row), triangles + self.count))
        self.count += n

    def done(self):
        rows = np.concatenate([p[0] for p in self.parts])
        return {
            "position": rows[:, :3],
            "normal": unit(rows[:, 3:6]),
            "colour": np.clip(rows[:, 6:9], 0, 1),
            "leaf": rows[:, 9],
            "uv0": rows[:, 10:12],
            "uv1": rows[:, 12:14],
            "triangles": np.concatenate([p[1] for p in self.parts]),
        }


def wood(mesh, tree, level):
    """Trunk and branches as tubes; the thin ones are left out from afar."""
    bark = BARK[tree.kind]
    for i, (way, radius, phase, give) in enumerate(tree.limbs):
        if i and level and radius[0] < (0.05 if level == 1 else 9):
            continue
        sides = ((8, 5, 3) if i == 0 else (4, 3, 3))[level]
        if radius[0] < 0.02:
            sides = 3
        if level:
            keep = [0, 1, 4, 7, 10] if i == 0 else [0, 2, len(way) - 1]
            keep = [0, 5, 10] if level == 2 else keep
            keep = [min(k, len(way) - 1) for k in keep]
            way, radius, give = way[keep], radius[keep], give[keep]
        along = unit(np.gradient(way, axis=0))
        across = unit(np.cross(along, (0.31, 0.95, 0.05)))
        third = np.cross(along, across)
        turn = np.arange(sides) * 2 * np.pi / sides
        out = (
            across[:, None] * np.cos(turn)[:, None]
            + third[:, None] * np.sin(turn)[:, None]
        )
        position = (way[:, None] + out * radius[:, None, None]).reshape(-1, 3)
        ring = np.arange(sides)
        more = (ring + 1) % sides
        rows = np.arange(len(way) - 1)[:, None] * sides
        a, b, c, d = rows + ring, rows + more, rows + more + sides, rows + ring + sides
        triangles = np.stack([a, b, c, a, c, d], -1).reshape(-1, 3)
        # Pale peeling poles of eucalyptus; a hint of orange high on the pine.
        z = position[:, 2:] / tree.tall
        stain = 1 + 0.16 * np.sin(
            position[:, 2:] * 2.1 + 5 * np.sin(position[:, :1] * 9)
        )
        colour = bark * stain * (0.72 + 0.28 * np.clip(z * 4, 0, 1))
        if tree.kind == 1:
            high = np.clip((z - 0.58) / 0.3, 0, 1) if i == 0 else 0
            colour = colour * (1 + high * np.array([0.55, 0.20, 0.0]))
        gives = np.repeat(give, sides)
        mesh.add(
            *(position, out.reshape(-1, 3), np.sqrt(colour), 0.0, phase, gives, 0.0),
            triangles,
        )


def blades(tree, level, budget, scale):
    """Leaves of all the sprays: middle, long and broad axis, normal, colour, phase and give."""
    kind, sprays = tree.kind, tree.sprays
    random = np.random.default_rng(50 + tree.form)
    count, long, broad, radius = SPRAY[kind]
    light = shade(sprays, max(radius, 0.35) if kind < 3 else 0.3)
    heart = sprays[:, :3].mean(0)
    size = np.percentile(abs(sprays[:, :3] - heart), 90, 0) + 0.3
    if level == 0:
        spray = np.repeat(np.arange(len(sprays)), count)
        reach = np.full(len(spray), radius)
    else:
        each = budget / len(sprays)
        if each >= 1:
            spray = np.arange(int(budget)) % len(sprays)
            reach = np.full(len(spray), radius)
            wide = np.full(len(spray), 0.62 * radius if kind != 1 else 0.40)
        else:  # clumps of sprays
            few = int(budget)
            _, label = vq.kmeans2(sprays[:, :3], few, seed=tree.form, minit="++")
            few = [np.flatnonzero(label == i) for i in range(few)]
            few = [f for f in few if len(f)]
            middle = np.array([sprays[f].mean(0) for f in few])
            spread = np.array([sprays[f, :3].std(0).mean() for f in few])
            spread = np.minimum(spread, 1.3 * np.median(spread))
            light = np.array([light[f].mean() for f in few])
            sprays = middle
            sprays[:, 3:6] = unit(sprays[:, 3:6])
            spray = np.arange(len(few))
            reach, wide = np.zeros(len(few)), 0.5 * radius + spread
    s = sprays[spray]
    n = len(s)
    ball = unit(random.normal(size=(n, 3))) * random.random((n, 1)) ** (1 / 2.4)
    toss = unit(random.normal(size=(n, 3)))
    if kind == 1 and level == 0:  # needles stand out from the twig
        # They clothe the end of the twig as a brush, not from one point as a star.
        axis = unit(s[:, 3:6] + (0, 0, 0.30) + 0.80 * toss)
        down = random.uniform(-0.70, 0.10, (n, 1)) * s[:, 6:7]
        half = long * 0.5 * random.uniform(0.75, 1.2, n)
        centre = s[:, :3] + s[:, 3:6] * down + toss * 0.05 + axis * half[:, None]
        width = np.full(n, broad)
    else:
        flat = (0.9, 0.9, 1.05) if kind == 0 else (1.1, 1.1, 0.62)
        centre = s[:, :3] + ball * flat * (reach * s[:, 6])[:, None]
        if kind == 0:  # sickles that hang
            axis = unit(toss * 0.62 + (0, 0, -0.85) + 0.25 * s[:, 3:6])
            centre[:, 2] -= 0.15 * reach
        else:
            axis = unit(toss + 0.45 * s[:, 3:6])
        if level == 0:
            half = long * 0.5 * random.uniform(0.7, 1.25, n)
            width = broad * random.uniform(0.8, 1.2, n)
        else:
            half = wide * scale * random.uniform(0.8, 1.25, n)
            width = 2 * half * (0.52 if kind < 2 else 0.8)
    out = (centre - heart) / size
    side = unit(np.cross(axis, unit(random.normal(size=(n, 3)))))
    face = np.cross(axis, side)
    face *= np.where((face * (out + (0, 0, 0.3))).sum(1) < 0, -1, 1)[:, None]
    side = np.cross(face, axis)
    # A round mass, the round of the spray, and a little of the leaf itself.
    own = (0.34, 0.26, 0.20)[level]
    normal = 0.75 * unit(out + (0, 0, 0.35)) + 0.45 * ball * (level < 2) + own * face
    if kind == 1:  # every clump takes the light as a cushion
        normal += 0.6 * s[:, 3:6]
    edge = np.clip(np.linalg.norm(out, axis=1), 0, 1.3)
    young = (
        np.clip((edge - 0.55) * 1.1, 0, 1) * np.clip(light[spray] - 0.45, 0, 1) * 1.3
    )
    young = np.clip(young + random.normal(0, 0.16 / (1 + level), n), 0, 1)[:, None]
    colour = LEAF[kind] * (1 - young) + YOUNG[kind] * young
    colour = colour * light[spray][:, None]
    colour = colour * random.uniform(
        *(1 + np.array([-1, 1]) * 0.16 / (1 + level)), (n, 1)
    )
    return centre, axis * half[:, None], side * width[:, None] / 2, normal, colour, s


def leaves(mesh, tree, level, budget, scale):
    centre, long, broad, normal, colour, s = blades(tree, level, budget, scale)
    n, kind = len(centre), tree.kind
    if kind == 1 and level == 0:
        corners = [centre - long + broad, centre + long, centre - long - broad]
        order = [[0, 2, 1]]
    else:
        # Widest nearer the stem, and folded a little along the middle.
        dent = (
            0.35 * np.cross(long, broad) / np.linalg.norm(long, axis=1, keepdims=True)
        )
        waist = centre - 0.22 * long + dent
        corners = [centre - long, waist + broad, centre + long, waist - broad]
        order = [[0, 2, 1], [0, 3, 2]]
    k = len(corners)
    position = np.stack(corners, 1)
    # Sway of a corner on its own: the tip more than the stem.
    flutter = np.tile([0.2, 1.0, 0.2] if k == 3 else [0.2, 0.6, 1.0, 0.6], n)
    triangles = np.arange(n)[:, None, None] * k + np.array(order)
    mesh.add(
        *(position.reshape(-1, 3), normal.repeat(k, 0), np.sqrt(colour).repeat(k, 0)),
        *(1.0, s[:, 7].repeat(k), s[:, 8].repeat(k), flutter, triangles.reshape(-1, 3)),
    )


def fine_pine(form):
    """A pine to stand under: needles one by one, and a rounder trunk."""
    tree = Tree(1, form, fine=True)
    mesh = Mesh(tree.tall)
    wood(mesh, tree, 0)
    random, sprays = np.random.default_rng(form), tree.sprays
    each, light = 290, shade(sprays, 0.35)
    i = np.repeat(np.arange(len(sprays)), each)
    s, n = sprays[i], len(i)
    toss = unit(random.normal(size=(n, 3)))
    along = random.uniform(-1.5, 0.25, n) * s[:, 6]
    base = s[:, :3] + s[:, 3:6] * (0.42 * along)[:, None] + toss * 0.05
    axis = unit(s[:, 3:6] + (0, 0, 0.30) + 0.80 * toss)
    tip = base + axis * random.uniform(0.18, 0.29, (n, 1))
    young = np.clip(1.2 * (along + 0.25) + random.normal(0, 0.15, n), 0, 1)[:, None]
    colour = LEAF[1] * (1 - young) + YOUNG[1] * young
    colour = colour * light[i][:, None] * random.uniform(0.8, 1.2, (n, 1))
    out = unit(s[:, :3] - sprays[:, :3].mean(0) + (0, 0, 1.5))
    normal = 0.6 * out + 0.5 * axis
    heath.darts(mesh, base, tip, np.full(n, 0.008), colour, normal, s[:, 7], toss + 0.1)
    return mesh.done()


def shrub(name, form):
    mesh = Mesh(heath.SHRUBS[name][0])
    getattr(heath, name)(mesh, np.random.default_rng(300 + form))
    return mesh.done()


def quartet(kind, form):
    """The four trees of a grove: form, turn, size, foot (m), phase and tint. Young pines are forms 0 and 1."""
    random = np.random.default_rng(700 + 10 * kind + form)
    if kind == 1:
        chosen = random.permutation([0, 1, 0, 1]) + 2 * (form > 1)
    else:
        chosen = random.permutation(BENT)
    for corner, which in enumerate(chosen):
        turn, size = random.uniform(0, 2 * np.pi), random.uniform(0.82, 1.12)
        middle = (np.array([corner % 2, corner // 2]) - 0.5) * GROVE_SIDE / 2
        foot, phase = middle + random.uniform(-0.9, 0.9, 2), random.random()
        # The game tints every model by its foot: the trees of one differ here.
        tint = random.uniform(0.84, 1.18) * (1 + random.normal(0, 0.05, 3))
        yield int(which), turn, size, foot, phase, tint


def grove(kind, form, trees):
    """Four trees of a kind as one. trees: the upright ones, level 0."""
    parts, count = [], 0
    for which, turn, size, place, phase, tint in quartet(kind, form):
        tile = {k: v.copy() for k, v in trees[which].items()}
        c, s = np.cos(turn), np.sin(turn)
        round_ = np.array([(c, s, 0), (-s, c, 0), (0, 0, 1)])
        # On a slope some of them would hang: their trunks go on into the ground.
        foot = (tile["leaf"] < 0.5) & (tile["position"][:, 2] < 0.1)
        # Young trees in a wood touch each other.
        wide = np.array([1.3 if kind == 1 and form < 2 else 1.12] * 2 + [1])
        tile["position"] = tile["position"] @ round_ * size * wide
        tile["position"][foot, 2] -= 2.2
        tile["position"][:, :2] += place
        tile["normal"] = tile["normal"] @ round_
        tile["uv0"][:, 0] = (tile["uv0"][:, 0] + phase) % 1
        tile["uv1"][:, 1] *= size
        tile["colour"] = np.clip(tile["colour"] * np.sqrt(tint), 0, 1)
        tile["triangles"] = tile["triangles"] + count
        count += len(tile["position"])
        parts.append(tile)
    return {k: np.concatenate([p[k] for p in parts]) for k in parts[0]}


def cover(tile, tall):
    """How much of the picture the tree covers from four sides and from above, in square metres."""
    total, pixels, wide = 0, 260, 1.25 * tall
    corners = tile["position"][tile["triangles"]]
    for turn in (0, 0.8, 1.6, 2.4, None):
        if turn is None:
            across, up = corners[..., 0], corners[..., 1] + wide / 2
        else:
            across = corners[..., 0] * np.cos(turn) + corners[..., 1] * np.sin(turn)
            up = corners[..., 2]
        image = Image.new("1", (pixels, pixels))
        draw = ImageDraw.Draw(image)
        flat = np.stack([across / wide + 0.5, 1 - up / wide], -1) * pixels
        for triangle in flat.reshape(-1, 6).tolist():
            draw.polygon(triangle, fill=1)
        total += np.asarray(image).mean() * wide**2
    return total / 5


def model(kind, form):
    """The three levels of a tree."""
    tree = Tree(kind, form)
    out = []
    for level, most in enumerate(LEVELS):
        if level == 0:
            mesh = Mesh(tree.tall)
            wood(mesh, tree, 0)
            leaves(mesh, tree, 0, None, 1)
            out.append(mesh.done())
            goal = cover(out[0], tree.tall)
            continue
        low, high = 0.3, 12.0
        for _ in range(11):
            scale = (low * high) ** 0.5
            mesh = Mesh(tree.tall)
            wood(mesh, tree, level)
            used = sum(len(p[1]) for p in mesh.parts)
            leaves(mesh, tree, level, (most - used) // 2, scale)
            tile = mesh.done()
            if cover(tile, tree.tall) < goal:
                low = scale
            else:
                high = scale
        # Few leaves take their colours from few places: the mean has to be that of level 0.
        near, here = out[0]["leaf"] > 0.5, tile["leaf"] > 0.5
        want = (out[0]["colour"][near] ** 2).mean(0)
        tile["colour"][here] *= np.sqrt(want / (tile["colour"][here] ** 2).mean(0))
        out.append(tile)
    return out


def write(path, tile):
    """glTF as tools/rock/glb.py writes it (same axes, same colours), with the two UVs."""
    colour = np.column_stack([tile["colour"], tile["leaf"]])
    low = colour <= 0.04045
    linear = np.where(low, colour / 12.92, ((colour + 0.055) / 1.055) ** 2.4)
    linear[:, 3] = colour[:, 3]
    turned = [1, 2, 0]
    arrays = {
        "POSITION": (tile["position"][:, turned].astype("<f4"), "VEC3", 5126),
        "NORMAL": (tile["normal"][:, turned].astype("<f4"), "VEC3", 5126),
        "COLOR_0": (np.round(linear * 65535).astype("<u2"), "VEC4", 5123),
        "TEXCOORD_0": (tile["uv0"].astype("<f4"), "VEC2", 5126),
        "TEXCOORD_1": (tile["uv1"].astype("<f4"), "VEC2", 5126),
        "": (tile["triangles"].astype("<u4").reshape(-1, 1), "SCALAR", 5125),
    }
    views, accessors, size = [], [], 0
    for name, (data, shape, component) in arrays.items():
        entry = {"bufferView": len(views), "componentType": component}
        entry |= {"count": len(data), "type": shape}
        if name == "POSITION":
            entry |= {"min": data.min(0).tolist(), "max": data.max(0).tolist()}
        if name == "COLOR_0":
            entry["normalized"] = True
        accessors.append(entry)
        target = 34962 if name else 34963
        views.append(
            {
                "buffer": 0,
                "byteOffset": size,
                "byteLength": data.nbytes,
                "target": target,
            }
        )
        size += data.nbytes
    attributes = {name: i for i, name in enumerate(arrays) if name}
    primitive = {"attributes": attributes, "indices": len(attributes)}
    document = {
        "asset": {"version": "2.0", "generator": "arela tools/trees"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": path.stem}],
        "meshes": [{"name": path.stem, "primitives": [primitive]}],
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": size}],
    }
    text = json.dumps(document).encode()
    text += b" " * (-len(text) % 4)
    path.unlink(missing_ok=True)  # it may be a hard link
    with open(path, "wb") as out:
        out.write(struct.pack("<4sII", b"glTF", 2, 28 + len(text) + size))
        out.write(struct.pack("<I4s", len(text), b"JSON") + text)
        out.write(struct.pack("<I4s", size, b"BIN\0"))
        for data, _, _ in arrays.values():
            out.write(data.tobytes())


def replace(path, text):
    """A new file instead of writing over: it may be a link to the data of others."""
    path.unlink(missing_ok=True)
    path.write_text(text)


def main():
    out = Path(sys.argv[1]) if sys.argv[1:] else OUT
    out.mkdir(parents=True, exist_ok=True)
    index = []
    for kind, name in enumerate(KINDS):
        near = []
        for form in range(FORMS):
            levels = model(kind, form)
            near.append(levels[0])
            for level, tile in enumerate(levels):
                write(out / f"{name}_{form}_{level}.glb", tile)
            entry = {"kind": name, "form": form, "tall": TALL[kind]}
            entry["triangles"] = [len(t["triangles"]) for t in levels]
            entry["cover"] = [round(float(cover(t, TALL[kind])), 2) for t in levels]
            index.append(entry)
            print(entry)
        for form in range(GROVES if kind < 3 else 0):
            tile = grove(kind, form, near)
            write(out / f"{name}s_{form}_0.glb", tile)
            print(f"{name}s", form, len(tile["triangles"]), "triangles")
    for form in range(FORMS):
        write(out / f"pine_{form}_fine.glb", fine_pine(form))
    for name, (_, forms) in heath.SHRUBS.items():
        for form in range(forms):
            tile = shrub(name, form)
            write(out / f"{name}_{form}.glb", tile)
            print(name, form, len(tile["triangles"]), "triangles")
    replace(out / "trees.json", json.dumps(index, indent=1))
    # The models that the last number of a row of forest.f32 stands for, and their heights (m).
    heights = dict(zip(KINDS, TALL, strict=True))
    heights |= {f"{name}s": heights[name] for name in KINDS}
    heights |= {name: tall for name, (tall, _) in heath.SHRUBS.items()}
    lines = [f"{name} {heights[name.split('_')[0]]}\n" for name in MODELS]
    replace(out / "models.txt", "".join(lines))


if __name__ == "__main__":
    main()
