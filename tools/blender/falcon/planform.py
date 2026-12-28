"""Plan and section of the wing of the peregrine. Same names and meaning as ../gannet/planform.py."""

import math

import numpy as np
from common import curve

SPAN, LENGTH = 100, 45  # cm, of the whole bird in the glide
HAND_BACK = math.radians(31.0)
HD = np.array([-math.sin(HAND_BACK), math.cos(HAND_BACK)])
S = np.array([9.6, 3.6])
E = np.array([6.3, 11.4])
W = np.array([12.0, 20.0])
HAND_END = 8.4  # length of the hand
P = np.array([S, E, W, W + HD * HAND_END])

LE = curve(
    [1.5, 4, 7, 10, 14, 17, 20, 22, 25, 28, 32, 36, 42, 47, 51],
    [
        13.4,
        12.3,
        12.0,
        12.3,
        13.5,
        14.3,
        14.5,
        13.8,
        11.7,
        9.0,
        5.9,
        3.2,
        -0.7,
        -3.9,
        -6.6,
    ],
)
TE = curve(
    [1.5, 5, 10, 15, 19, 23, 28, 33, 38, 43, 47, 51],
    [-4.6, -4.0, -3.3, -2.9, -2.9, -3.7, -5.8, -7.3, -8.2, -8.5, -8.4, -7.7],
)
Z0 = curve(
    [1.5, 4, 8, 13, 20, 27, 35, 43, 51], [2.0, 2.2, 2.7, 3.3, 3.9, 4.1, 4.0, 3.7, 3.3]
)
THICK = curve(
    [1.5, 5, 12, 17, 21, 25, 29, 33, 51],
    [1.6, 2.3, 2.0, 1.6, 1.25, 0.7, 0.2, 0.1, 0.05],
)
CORE_L = curve([1.5, 12, 20, 25, 29, 51], [9.0, 8.0, 6.4, 3.6, 1.5, 0.8])


def bone_point(s):
    s = np.asarray(s, float)
    return np.stack([np.interp(s, [0, 1, 2, 3], P[:, k]) for k in (0, 1)], -1)


def s_of_y(y):
    return np.interp(y, P[:, 1], [0, 1, 2, 3])


# The ten primaries, innermost first (the ninth is the longest): base along the hand, and tip as a
# distance from the wrist and an angle back from +Y.
PRIM_BASE = np.linspace(2.03, 2.97, 10)
_far = np.array([15.4, 16.9, 18.8, 21.1, 23.8, 26.7, 29.8, 32.8, 35.2, 34.2])
_back = np.radians([84, 76, 68.5, 61.5, 55, 49, 43.5, 38.6, 34.4, 31.8])
PRIM_TIP = W + _far[:, None] * np.stack([-np.sin(_back), np.cos(_back)], -1)


def wing_z(xy, side):
    """Skin of the wing at (x, y): side +1 top, -1 underside, 0 the sheet of flight feathers."""
    x, y = xy[..., 0], xy[..., 1]
    le = LE(y)
    c = le - TE(y)
    u = (le - x) / c
    f = np.clip(u, 0, 1.15)
    z = Z0(y) + 4 * 0.06 * c * f * (1 - f) - 0.05 * c * u**2
    if side:
        q = np.clip((le - x) / CORE_L(y), 0, 1)
        g = 1.85 * np.sqrt(q) * (1 - q) ** 1.5  # round in front, no crease behind
        z = z + (1.0 if side > 0 else -0.7) * THICK(y) * g
    return z
