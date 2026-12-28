"""The beacon of Pedras de Media Mar, on a reef in the middle of the ria of Cedeira:
baliza.py <tower.glb> <reef.glb>

Isolated danger, no. 03195 of the Libro de Faros (2022): black tower with a red band, 13 m, lamp at
14 m, Fl(2) W 7 s (its light: ArelaSky.cpp). Two meshes of their own, whose origin is MIDDLE at sea level:
the tower, painted corner by corner, and the reef, that wears the rock of the coast (M_Cliff).
Its place, its girth and the rocks around are measured by us on the PNOA orthophoto; the bands, by eye
on photographs. The base, the wear and the shape of the rocks are invented. The sea floor there is
flat and 9 m deep, so the reef is part of the mesh. The foam round it: unreal/Arela/Scripts/sea.py."""

import itertools
import sys
from functools import partial
from pathlib import Path

import glb
import numpy as np
from harbour import CONCRETE, WEED, rail
from homes import GLASS
from landmarks import noise
from relief import smoothstep
from scipy import ndimage
from town import Shape, tube

MIDDLE = np.array([-12823.8, -10913.0])
LAMP = 14.0
TOP = 12.9  # of the slab that crowns the tower, where the bird stands (lighthouse.cpp)
BLACK, RED = np.array([0.028, 0.028, 0.030]), np.array([0.36, 0.030, 0.020])
STEEL = (0.10, 0.10, 0.10)
# Bands of the tower: from which height to which, and the colour.
BANDS = [(3.0, 5.0, BLACK), (5.0, 9.8, RED), (9.8, 12.55, BLACK)]
# Profile of the base and of the tower: height and radius.
BASE = [
    (-6.0, 5.4),
    (0.5, 5.2),
    (1.3, 4.9),
    (1.35, 4.1),
    (2.2, 4.0),
    (2.25, 3.1),
    (3.0, 3.0),
]
GIRTH = 2.3, 2.2  # radius of the tower, at its foot and at its head
CROWN = [(12.55, 2.6), (TOP, 2.6), (TOP + 0.01, 0.0)]
FLOOR = -9.4  # of the sea
# Rocks around: east, north, half length, half width, height and azimuth. Those by the tower are
# awash; the last two never come out of the water.
ROCKS = [(-12823, -10914, 11, 8, 1.7, 130), (-12815, -10921, 6, 3.2, 1.0, 140)]
ROCKS += [(-12832, -10909, 4.5, 2.6, 0.9, 60), (-12819, -10903, 4.0, 2.2, 0.7, 100)]
ROCKS += [(-12791, -10897, 7, 2.6, 0.9, 65), (-12799, -10904, 3.5, 1.8, 0.8, 30)]
ROCKS += [(-12762, -10893, 4.5, 4, -1.3, 20), (-12752, -10887, 5, 4, -1.3, 50)]


def turned(shape, stages, paint, sides=40, tall=0.35):
    """A round body in small panels, whose colour is a function of their points."""
    for (low, r0), (high, r1) in itertools.pairwise(stages):
        rows = max(int((high - low) / tall), 1)
        across = max(int(abs(r1 - r0) / tall), 1)
        share = np.linspace(0, 1, max(rows, across) + 1)
        turn = np.arange(sides + 1) * 2 * np.pi / sides
        ring = np.column_stack([np.cos(turn), np.sin(turn)])
        radius, up = r0 + (r1 - r0) * share, low + (high - low) * share
        grid = np.concatenate(
            [
                MIDDLE + ring[None] * radius[:, None, None],
                np.broadcast_to(up[:, None, None], (len(share), sides + 1, 1)),
            ],
            2,
        )
        a, b, c, d = grid[:-1, :-1], grid[:-1, 1:], grid[1:, 1:], grid[1:, :-1]
        faces = np.stack([a, b, c, a, c, d], 2).reshape(-1, 3, 3)
        slope = np.array([high - low, r0 - r1]) / np.hypot(high - low, r0 - r1)
        out = np.concatenate([ring * slope[0], np.full((sides + 1, 1), slope[1])], 1)
        near, next_ = out[:-1], out[1:]
        normal = np.stack([near, next_, next_, near, next_, near], 1)
        normal = np.tile(normal.reshape(-1, 3), (len(share) - 1, 1))
        points = faces.reshape(-1, 3)
        colour = paint(points)
        shape.add(faces, colour.reshape(-1, 3, 3), normal.reshape(-1, 3, 3))


def tide(colour, at):
    """Weed where the tide comes, and the dark stain of the spray over it."""
    up = at[:, 2] + 1.2 * (noise(at, 1.3) - 0.5)
    stain = 1 - 0.45 * (1 - smoothstep(1.8, 4.2, up))[:, None]
    wet = (1 - smoothstep(1.2, 2.0, up))[:, None]
    return colour * stain * (1 - wet) + np.array(WEED) * wet


def painted(at, tone):
    """Paint that the sea has eaten: rust, bare patches and guano."""
    colour = tone * (0.75 + 0.6 * noise(at, 1.7))[:, None]
    # It runs down in streaks.
    long = noise(at * (1, 1, 0.12), 0.45)[:, None]
    faded = smoothstep(0.62, 0.85, 0.6 * long[:, 0] + 0.4 * noise(at, 0.9))[:, None]
    colour += (np.array([0.20, 0.17, 0.15]) - colour) * 0.55 * faded
    white = smoothstep(11.0, 12.6, at[:, 2])[:, None] * smoothstep(0.55, 0.8, long)
    colour += (np.array([0.42, 0.42, 0.39]) - colour) * 0.5 * white
    return tide(colour, at)


def cement(at):
    grain = 0.55 * noise(at, 1.1) + 0.45 * noise(at + 7, 0.35)
    return tide(np.array(CONCRETE) * (0.55 + 0.6 * grain)[:, None], at)


def ball(shape, up, radius):
    """One of the two black balls that mark an isolated danger."""
    turn = np.linspace(-np.pi / 2, np.pi / 2, 7)
    points = [(*MIDDLE, up + radius * np.sin(t)) for t in turn]
    tube(shape, points, radius * np.cos(turn) + 0.001, BLACK, 10)


def reef(cell=0.3):
    """The rocks as one ground, that widens and breaks up under the water until the sea floor covers it."""
    east = np.arange(-12862.0, -12718, cell)
    north = np.arange(-10864.0, -10956, -cell)
    e, n = np.meshgrid(east, north)
    flat = np.column_stack([e.ravel(), n.ravel(), 0 * e.ravel()])

    def rough(size, shift=0):
        """-1 to 1; size: metres along the beds and across them."""
        turn = np.radians(62)
        along, across = (
            np.array([np.sin(turn), np.cos(turn)]),
            np.array([np.cos(turn), -np.sin(turn)]),
        )
        bent = np.column_stack([flat[:, :2] @ along, flat[:, :2] @ across, flat[:, 2]])
        size = np.array((*size, 1.0))
        return 2 * noise(bent + 40 * shift, size).reshape(e.shape) - 1

    x = e + 2.4 * rough((7, 7), 1) + 0.8 * rough((2, 2), 2)
    y = n + 2.4 * rough((7, 7), 3) + 0.8 * rough((2, 2), 4)
    total = np.zeros(e.shape)
    for here, there, long, wide, tall, azimuth in ROCKS:
        turn = np.radians(azimuth)
        u = (x - here) * np.sin(turn) + (y - there) * np.cos(turn)
        v = (x - here) * np.cos(turn) - (y - there) * np.sin(turn)
        away = np.hypot(u / long, v / wide)
        out = np.maximum(away - 1, 0) * np.sqrt(long * wide)
        top = tall - max(tall, 1) * np.minimum(away, 1) ** 2
        side = top - out * (0.75 + 0.25 * rough((9, 9), 5))
        total += np.exp(np.clip(side, -30, 5) / 0.8)
    up = 0.8 * np.log(total + 1e-9)
    deep = smoothstep(0.5, -4.0, up)
    # Beds of schist on edge, no two of the same width or height, and blocks fallen down the sides.
    # The lattice of the noise is regular: without the shift the beds stood like the teeth of a comb.
    flat[:, 0] += 3.5 * rough((6, 5), 11).ravel() + 1.3 * rough((2.5, 2.1), 12).ravel()
    flat[:, 1] += 3.5 * rough((6, 5), 13).ravel() + 1.3 * rough((2.5, 2.1), 14).ravel()
    some = smoothstep(-0.5, 0.6, rough((6, 4), 15))
    up += (0.75 * some + 0.6 * deep) * (0.6 - 1.7 * abs(rough((8.0, 3.1), 6)))
    up += 0.45 * (1 - 0.6 * some) * (0.5 - 1.4 * abs(rough((3.3, 1.3), 7)))
    up += 2.2 * deep * (0.45 - abs(rough((4.5, 3.2), 8))) + 0.7 * deep * rough(
        (1.5, 1.2), 9
    )
    ledge = np.floor(up / 0.7 + 0.5 * rough((5, 5), 10))
    part = up / 0.7 + 0.5 * rough((5, 5), 10) - ledge
    up += 0.7 * 0.6 * (smoothstep(0.25, 0.75, part) - part)
    # The base of the tower sits on it.
    under = np.hypot(e - MIDDLE[0], n - MIDDLE[1])
    up = np.where(under < 5.0, np.minimum(up, 1.0), up)
    slope_n, slope_e = np.gradient(up, -cell, cell)
    normal = np.dstack([-slope_e, -slope_n, np.ones(e.shape)])
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    # What M_Cliff wants: bare rock, no plants, within reach of the swell, and how open it is.
    hollow = up - ndimage.gaussian_filter(up, 1.0 / cell)
    colour = np.zeros((*e.shape, 4))
    colour[..., [0, 2]] = 1
    colour[..., 3] = np.clip(0.9 + 0.8 * hollow, 0.35, 1)
    index = np.arange(e.size).reshape(e.shape)
    a, b, c, d = index[1:, :-1], index[1:, 1:], index[:-1, 1:], index[:-1, :-1]
    faces = np.stack([a, b, c, a, c, d], 2).reshape(-1, 3)
    faces = faces[up.ravel()[faces].max(1) > FLOOR - 0.6]
    used, faces = np.unique(faces, return_inverse=True)
    return {
        "position": np.dstack([e, n, up]).reshape(-1, 3)[used],
        "normal": normal.reshape(-1, 3)[used],
        "colour": colour.reshape(-1, 4)[used] * 255,
        "triangles": faces.reshape(-1, 3),
    }


def build(shape):
    turned(shape, BASE, cement)
    # Every band has its own rings of corners, so that the colours do not run into each other.
    for low, high, tone in BANDS:
        ends = [(z, np.interp(z, (3.0, 12.55), GIRTH)) for z in (low, high)]
        turned(shape, ends, partial(painted, tone=tone), tall=0.25)
    turned(shape, CROWN, cement, tall=0.3)
    # The lantern in its cage, and the topmark on its pole.
    tube(shape, [(*MIDDLE, TOP), (*MIDDLE, LAMP - 0.25)], [0.16, 0.16], STEEL, 8)
    for low, high, radius, colour in (
        (LAMP - 0.25, LAMP + 0.2, 0.17, GLASS),
        (LAMP + 0.2, LAMP + 0.35, 0.2, STEEL),
        (LAMP + 0.35, LAMP + 2.4, 0.04, STEEL),
    ):
        ends = [(*MIDDLE, low), (*MIDDLE, high)]
        tube(shape, ends, [radius, radius], colour, 10)
    rail(shape, MIDDLE, 0.95, TOP, colour=STEEL)
    ball(shape, LAMP + 1.2, 0.36)
    ball(shape, LAMP + 2.2, 0.36)


if __name__ == "__main__":
    whole = Shape()
    build(whole)
    glb.write(Path(sys.argv[1]), whole.tile(), (*MIDDLE, 0))
    glb.write(Path(sys.argv[2]), reef(), (*MIDDLE, 0))
