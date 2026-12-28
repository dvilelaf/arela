"""Plan and section of the wing of the gull: see the planform of the gannet.

Broader and shorter than hers: the hand is most of the wing, and the arm rises to a wrist from which
the hand droops.
"""

import math

import numpy as np
from common import curve

SPAN, LENGTH = 137, 63  # cm, with the tips of the closed wing, which pass the tail
HAND_BACK = math.radians(26.0)
HD = np.array([-math.sin(HAND_BACK), math.cos(HAND_BACK)])
S = np.array([8.5, 4.5])
E = np.array([4.0, 15.5])
W = np.array([12.0, 29.0])
HAND_END = 10.0  # length of the hand
P = np.array([S, E, W, W + HD * HAND_END])

LE = curve(
    [2, 4, 7, 11, 15, 20, 24, 27, 29.5, 32, 35, 39, 45, 52, 60, 68.5],
    [
        14.0,
        12.9,
        11.7,
        11.0,
        11.1,
        12.2,
        13.4,
        13.9,
        13.7,
        12.9,
        11.2,
        8.7,
        5.0,
        1.0,
        -3.8,
        -9.3,
    ],
)
TE = curve(
    [2, 6, 11, 16, 22, 29, 35, 45, 55, 68.5],
    [-10.4, -9.6, -8.2, -7.0, -6.1, -5.9, -6.6, -8.1, -9.2, -9.6],
)
Z0 = curve(
    [2, 5, 10, 16, 23, 29, 36, 45, 55, 68.5],
    [3.2, 3.5, 4.6, 6.0, 7.3, 8.0, 8.2, 7.8, 6.8, 5.0],
)
THICK = curve(
    [2, 6, 15, 24, 29, 34, 39, 68.5], [2.4, 3.5, 3.1, 2.4, 1.8, 0.9, 0.3, 0.1]
)
CORE_L = curve([2, 14, 29, 34, 39, 68.5], [14.0, 12.0, 9.5, 5.5, 2.5, 1.2])


def bone_point(s):
    s = np.asarray(s, float)
    return np.stack([np.interp(s, [0, 1, 2, 3], P[:, k]) for k in (0, 1)], -1)


def s_of_y(y):
    return np.interp(y, P[:, 1], [0, 1, 2, 3])


# The ten primaries, innermost first: base along the hand, and tip as a distance from the wrist and
# an angle back from +Y.
PRIM_BASE = np.linspace(2.05, 2.97, 10)
_far = np.array([19.6, 21.6, 24.2, 27.2, 30.6, 34.2, 37.8, 41.2, 43.8, 44.8])
_back = np.radians([73, 62.5, 54.5, 48, 42.5, 38.5, 35, 32, 30, 28.3])
PRIM_TIP = W + _far[:, None] * np.stack([-np.sin(_back), np.cos(_back)], -1)


def wing_z(xy, side):
    """Skin of the wing at (x, y): side +1 top, -1 underside, 0 the sheet of flight feathers."""
    x, y = xy[..., 0], xy[..., 1]
    le = LE(y)
    c = le - TE(y)
    u = (le - x) / c
    z = (
        Z0(y)
        + 4 * 0.08 * c * np.clip(u, 0, 1.15) * (1 - np.clip(u, 0, 1.15))
        - 0.06 * c * u**2
    )
    if side:
        q = np.clip((le - x) / CORE_L(y), 0, 1)
        f = 1.85 * np.sqrt(q) * (1 - q) ** 1.5  # round in front, no crease behind
        z = z + (1.0 if side > 0 else -0.75) * THICK(y) * f
    return z
