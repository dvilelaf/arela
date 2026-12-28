"""Plan and section of the wing: bones, leading and trailing edge, thickness and camber.

A wing is described on the left side and mirrored. A place `s` along the bones is 0 at the
shoulder, 1 elbow, 2 wrist, 3 end of the hand.
"""

import math

import numpy as np
from common import curve

SPAN, LENGTH = 180, 95  # cm, of the whole bird in the glide
HAND_BACK = math.radians(25.0)
HD = np.array([-math.sin(HAND_BACK), math.cos(HAND_BACK)])
S = np.array([11.0, 5.0])
E = np.array([5.0, 24.0])
W = np.array([14.0, 45.3])
HAND_END = 15.0  # length of the hand
P = np.array([S, E, W, W + HD * HAND_END])

LE = curve(
    [2, 5, 8, 12, 16, 24, 31, 36, 41, 45.5, 49, 54, 60, 70, 80, 91],
    [
        20.0,
        17.9,
        16.2,
        14.8,
        14.0,
        13.5,
        14.6,
        15.7,
        16.2,
        15.7,
        14.6,
        12.5,
        9.4,
        3.4,
        -1.9,
        -7.4,
    ],
)
TE = curve(
    [3, 8, 14, 22, 30, 38, 46, 60, 75, 91],
    [-10.0, -8.2, -6.5, -5.0, -4.1, -3.5, -3.2, -6.4, -8.4, -8.0],
)
Z0 = curve(
    [2, 5, 14, 24, 35, 45, 60, 75, 91], [3.4, 3.6, 4.5, 5.4, 6.4, 7.1, 7.6, 7.6, 7.1]
)
THICK = curve([2, 8, 24, 38, 45, 53, 60, 91], [2.6, 4.3, 4.0, 3.2, 2.4, 1.2, 0.3, 0.1])
CORE_L = curve([2, 24, 45, 53, 60, 91], [14.5, 13.0, 11.0, 6.0, 2.5, 1.5])


def bone_point(s):
    s = np.asarray(s, float)
    return np.stack([np.interp(s, [0, 1, 2, 3], P[:, k]) for k in (0, 1)], -1)


def s_of_y(y):
    return np.interp(y, P[:, 1], [0, 1, 2, 3])


# The ten primaries, innermost first: base along the hand, and tip as a distance from the wrist and
# an angle back from +Y.
PRIM_BASE = np.linspace(2.03, 2.97, 10)
_far = np.array([17.0, 18.9, 21.8, 25.4, 29.4, 33.5, 38.0, 42.4, 46.3, 49.4])
_back = np.radians([83, 71, 60.5, 52, 45, 39, 34, 30, 27.5, 26])
PRIM_TIP = W + _far[:, None] * np.stack([-np.sin(_back), np.cos(_back)], -1)


def wing_z(xy, side):
    """Skin of the wing at (x, y): side +1 top, -1 underside, 0 the sheet of flight feathers."""
    x, y = xy[..., 0], xy[..., 1]
    le = LE(y)
    c = le - TE(y)
    u = (le - x) / c
    z = (
        Z0(y)
        + 4 * 0.07 * c * np.clip(u, 0, 1.15) * (1 - np.clip(u, 0, 1.15))
        - 0.06 * c * u**2
    )
    if side:
        q = np.clip((le - x) / CORE_L(y), 0, 1)
        f = 1.85 * np.sqrt(q) * (1 - q) ** 1.5  # round in front, no crease behind
        z = z + (1.0 if side > 0 else -0.75) * THICK(y) * f
    return z
