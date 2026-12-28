"""A mackerel-sized fish, 24 cm, along X with its back up. The game colours it by its shape."""

import numpy as np
from common import Mesh, curve, tile_uv

SHAPE = curve(
    [-11.0, -9.5, -6, -1, 4, 8, 10.8, 12],
    np.array(
        [
            # half width, up, down
            [0.12, 0.35, 0.35],
            [0.22, 0.42, 0.42],
            [0.65, 1.15, 1.2],
            [1.15, 1.95, 2.15],
            [1.25, 2.05, 2.3],
            [1.05, 1.6, 1.75],
            [0.5, 0.75, 0.8],
            [0.06, 0.1, 0.1],
        ]
    ),
)


def fin(m, points):
    p = np.array(points, float).reshape(2, 2, 3)
    m.grid(p, tile_uv("mouth", np.eye(2), np.eye(2)), {"root": 1.0})


def build():
    m = Mesh()
    x = np.linspace(-11, 12, 18)
    a = np.linspace(0, 2 * np.pi, 13)
    s = SHAPE(x)
    X, A = np.meshgrid(x, a, indexing="ij")
    c = np.cos(A)
    y = s[:, 0:1] * np.sin(A)
    z = np.where(c > 0, s[:, 1:2], s[:, 2:3]) * c
    uv = tile_uv("mouth", (X + 11) / 23, A / (2 * np.pi))
    m.grid(np.stack([X, y, z], -1), uv, {"root": 1.0})
    for up in (1, -1):  # forked tail
        fin(
            m,
            [
                (-10, 0, 0),
                (-10.6, 0, 0.5 * up),
                (-12.6, 0, 0.6 * up),
                (-14.4, 0, 3.2 * up),
            ],
        )
    fin(m, [(3, 0, 2.0), (0.6, 0, 3.3), (-2, 0, 1.8), (-1.6, 0, 2.2)])
    fin(m, [(-2, 0, -2.0), (-4, 0, -2.7), (-5, 0, -1.4), (-5, 0, -1.7)])
    return m
