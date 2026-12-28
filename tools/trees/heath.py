"""Gorse, heather and bracken, and pines with real needles: only for the 60 m round the light of
Robaleira, where the game begins and the eye is 5 m away. grow.py writes them with the trees.

A pixel is some 4 mm wide at 5 m, so spines and bells are drawn one by one, a little large."""

import numpy as np

SHRUBS = {"gorse": (1.15, 3), "heather": (0.50, 3), "fern": (0.85, 2)}  # height, forms
GORSE, SPINE = (0.050, 0.078, 0.026), (0.092, 0.122, 0.044)
YELLOW = (0.66, 0.43, 0.025)
HEATH, BELL = (0.062, 0.074, 0.032), (0.36, 0.125, 0.26)
FERN, RUST = (0.080, 0.128, 0.030), (0.20, 0.125, 0.045)
WOOD = (0.11, 0.085, 0.062)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def darts(mesh, base, tip, wide, colour, normal, phase, side):
    """One thin triangle from every base to its tip."""
    across = unit(np.cross(tip - base, side)) * np.asarray(wide)[..., None] / 2
    position = np.stack([base - across, base + across, tip], 1).reshape(-1, 3)
    n = len(base)
    share = np.clip(position[:, 2] / mesh.tall, 0, 1.2)
    mesh.add(
        *(position, normal.repeat(3, 0), np.sqrt(colour).repeat(3, 0), 1.0),
        *(phase.repeat(3), 0.10 * share, np.tile([0.1, 0.1, 0.5], n)),
        np.arange(3 * n).reshape(-1, 3),
    )


def petals(mesh, centre, size, colour, normal, phase, random):
    """Small folded diamonds: flowers."""
    n = len(centre)
    a = unit(np.cross(normal, unit(random.normal(size=(n, 3))))) * size[:, None]
    b = unit(np.cross(normal, a)) * size[:, None] * 0.75
    up = normal * size[:, None] * 0.5
    corners = [centre - a + up, centre - b, centre + a + up, centre + b]
    position = np.stack(corners, 1).reshape(-1, 3)
    faces = np.arange(n)[:, None, None] * 4 + np.array([[0, 1, 2], [0, 2, 3]])
    share = np.clip(position[:, 2] / mesh.tall, 0, 1.2)
    mesh.add(
        *(position, normal.repeat(4, 0), np.sqrt(colour).repeat(4, 0), 1.0),
        *(phase.repeat(4), 0.10 * share, 0.3, faces.reshape(-1, 3)),
    )


def gorse(mesh, random):
    """Ulex europaeus: a lumpy dark cushion of spines, with patches in flower."""
    n = 460
    turn, rise = random.uniform(0, 2 * np.pi, n), np.arcsin(random.uniform(-0.05, 1, n))
    out = np.column_stack(
        [np.cos(turn) * np.cos(rise), np.sin(turn) * np.cos(rise), np.sin(rise)]
    )
    lumps = unit(random.normal(size=(9, 3)) + (0, 0, 0.6))
    near = np.exp(-(1 - out @ lumps.T) * 9)
    reach = 0.70 + 0.34 * near.max(1) + random.normal(0, 0.05, n)
    end = out * reach[:, None] * (0.72, 0.72, 0.92) + (0, 0, 0.12)
    way = unit(out + (0, 0, 0.7) + random.normal(0, 0.28, (n, 3)))
    long = random.uniform(0.15, 0.27, n)
    phase = random.random(n)
    root = np.column_stack([end[:, :2] * 0.15, np.full(n, -0.10)])[::6]
    bark = np.tile(WOOD, (len(root), 1))
    darts(
        mesh,
        root,
        end[::6],
        np.full(len(root), 0.03),
        bark,
        out[::6],
        phase[::6],
        (0, 0, 1),
    )

    k = 27
    s = np.tile(np.linspace(0, 1, k), n)
    i = np.repeat(np.arange(n), k)
    base = end[i] + way[i] * (long[i] * (s - 0.35))[:, None]
    round_ = unit(np.cross(way[i], random.normal(size=(n * k, 3))))
    point = unit(0.75 * way[i] + round_)
    tip = (
        base + point * (random.uniform(0.032, 0.058, n * k) * (1.15 - 0.5 * s))[:, None]
    )
    light = 0.55 + 0.45 * np.clip(end[i, 2:] / 0.9, 0, 1) * (0.5 + 0.5 * s[:, None])
    light = light * (0.65 + 0.5 * near.max(1)[i, None])
    colour = (np.array(GORSE) * (1 - s[:, None]) + np.array(SPINE) * s[:, None]) * light
    colour = colour * random.uniform(0.8, 1.2, (n * k, 1))
    normal = unit(out[i] + 0.35 * round_ + (0, 0, 0.2))
    darts(
        mesh, base, tip, np.full(n * k, 0.0085), colour, normal, phase[i], round_ + 0.1
    )

    bloom = np.flatnonzero((near[:, :5].max(1) > 0.35) & (out[:, 2] > 0.1))
    i = np.repeat(bloom, 7)
    base = end[i] + way[i] * (long[i] * random.uniform(0.05, 0.6, len(i)))[:, None]
    centre = base + unit(random.normal(size=(len(i), 3))) * 0.016
    colour = np.array(YELLOW) * random.uniform(0.7, 1.15, (len(i), 1))
    normal = unit(out[i] + 0.5 * random.normal(size=(len(i), 3)))
    petals(
        mesh,
        centre,
        random.uniform(0.008, 0.013, len(i)),
        colour,
        normal,
        phase[i],
        random,
    )


def heather(mesh, random):
    """Erica and Calluna: a cushion of thin upright stems, pink bells on their upper half."""
    n, k = 150, 30
    turn, away = random.uniform(0, 2 * np.pi, n), np.sqrt(random.random(n))
    flat = np.column_stack([np.cos(turn), np.sin(turn), 0 * turn]) * away[:, None]
    base = flat * 0.20 + (0, 0, -0.04)
    high = 0.50 * (1 - 0.45 * away**2) * random.uniform(0.75, 1.1, n)
    end = flat * 0.36 + random.normal(0, 0.02, (n, 3)) + high[:, None] * (0, 0, 1)
    phase = random.random(n)
    side = np.tile([0.3, 1.0, 0.1], (n, 1))
    dome = unit(flat + (0, 0, 0.55))
    darts(mesh, base, end, np.full(n, 0.007), np.tile(WOOD, (n, 1)), dome, phase, side)

    i, s = np.repeat(np.arange(n), k), np.tile(np.linspace(0.25, 1, k), n)
    at = base[i] + (end - base)[i] * s[:, None]
    round_ = unit(random.normal(size=(n * k, 3)) * (1, 1, 0.3))
    tip = at + unit(round_ + (0, 0, 0.8)) * random.uniform(0.014, 0.026, (n * k, 1))
    colour = np.array(HEATH) * (0.45 + 0.65 * s[:, None])
    colour = colour * random.uniform(0.8, 1.25, (n * k, 1))
    normal = unit(dome[i] + 0.35 * round_)
    darts(mesh, at, tip, np.full(n * k, 0.0075), colour, normal, phase[i], round_ + 0.1)

    m = 15
    i, s = np.repeat(np.arange(n), m), random.uniform(0.55, 1.0, n * m)
    keep = random.random(n)[i] < 0.8
    i, s = i[keep], s[keep]
    round_ = unit(random.normal(size=(len(i), 3)) * (1, 1, 0.4))
    at = base[i] + (end - base)[i] * s[:, None] + round_ * 0.010
    fade = random.uniform(0.6, 1.2, (len(i), 1)) * random.uniform(0.8, 1.15, n)[i, None]
    normal = unit(dome[i] + 0.4 * round_)
    size = random.uniform(0.0055, 0.0085, len(i))
    petals(mesh, at, size, np.array(BELL) * fade, normal, phase[i], random)


def fern(mesh, random):
    """Pteridium aquilinum: arching fronds of leaflets that get shorter towards the tip."""
    for turn in np.arange(9) * 2.4 + random.normal(0, 0.3, 9):
        long, phase = random.uniform(0.75, 1.10), random.random()
        s = np.linspace(0, 1, 20)
        ahead = np.array([np.cos(turn), np.sin(turn), 0])
        side = np.array([-ahead[1], ahead[0], 0])
        rib = ahead * (s**1.3 * 0.72 * long)[:, None]
        rib = rib + np.array([0, 0, 1]) * (long * (1.25 * s - 0.72 * s**2.4))[:, None]
        rib[0, 2] = -0.05
        old = np.array(RUST) if random.random() < 0.18 else np.array(FERN)
        plain = np.tile([0, 0, 1.0], (19, 1)) + 0.3 * ahead
        many = np.full(19, phase)
        stalk = np.tile(np.array(FERN) * 0.8, (19, 1))
        darts(
            mesh, rib[:-1], rib[1:] + 1e-4, np.full(19, 0.010), stalk, plain, many, side
        )
        # Pinnae in pairs, and leaflets in pairs along each of them.
        row, hand, part = np.meshgrid(
            np.arange(5, 20), (-1, 1), np.arange(10), indexing="ij"
        )
        row, hand, part = row.ravel(), hand.ravel(), part.ravel()
        reach = (
            0.30 * long * (1.04 - s[row]) * (0.5 + 0.5 * np.minimum((row - 4) / 3, 1))
        )
        far = (part + 0.5) / 10
        limb = unit(side * hand[:, None] + 0.35 * ahead + (0, 0, -0.18))
        at = rib[row] + limb * (reach * far)[:, None]
        for way in (-1, 1):
            fore = unit(ahead * way + 0.45 * limb + (0, 0, -0.1))
            size = (0.026 + 0.17 * reach) * (1.1 - 0.75 * far)
            tip = at + fore * size[:, None]
            colour = (
                old
                * random.uniform(0.75, 1.2, (len(at), 1))
                * (0.6 + 0.4 * s[row, None])
            )
            normal = unit(
                np.array([0, 0, 1.0]) + 0.25 * fore + random.normal(0, 0.1, at.shape)
            )
            darts(
                *(mesh, at, tip, 0.08 * reach + 0.011, colour, normal),
                *(np.full(len(at), phase), limb * 0 + (0, 0, 1)),
            )
