"""The closed wing: a shield of white coverts on the flank, and black tips that cross over the tail.

A folded wing hides nearly all its black feathers, which no skinning of the open wing can do. So it
is a piece of its own on the bone closed_l or closed_r: the game shows either this or the open wing
by the scale of their bones.
"""

import numpy as np
from body import body_point, body_top
from common import curve, smooth, tile_uv
from feathers import outline

FRONT, REAR = 14.5, -21.0
# angles round the body of the upper and lower edge (0 back, pi/2 flank), and how far it stands off
UPPER = curve([-21, -14, -6, 4, 10, 14.5], [0.02, 0.05, 0.22, 0.48, 0.66, 0.95])
LOWER = curve([-21, -14, -6, 4, 10, 14.5], [1.05, 1.62, 1.98, 2.08, 1.95, 1.5])
OFF = curve([-21, -14, -4, 6, 11, 14.5], [0.7, 1.3, 1.75, 1.7, 1.2, 0.1])


def shell(x, v, lift=0.0):
    """Point of the closed wing at x; v = 1 is the edge on the back, -1 the one on the belly."""
    x, v = np.broadcast_arrays(np.asarray(x, float), np.asarray(v, float))
    at = np.clip(x, REAR, FRONT)
    th = LOWER(at) + (UPPER(at) - LOWER(at)) * (v + 1) / 2
    off = OFF(at) * np.clip(1 - np.abs(v) ** 3, 0, 1) ** 0.6 + lift
    p = body_point(at, th)
    p[..., 0] = x
    p[..., 1] += off * np.sin(th)
    p[..., 2] += off * np.cos(th)
    return p


def normals(x, v, strength):
    e = 0.05
    a = shell(x + e, v) - shell(x - e, v)
    b = shell(x, np.minimum(v + e, 1)) - shell(x, np.maximum(v - e, -1))
    n = np.cross(a, b)
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
    # the edges are steep: they shade almost as the body below them
    at = np.clip(x, REAR, FRONT)
    th = LOWER(at) + (UPPER(at) - LOWER(at)) * (v + 1) / 2
    out = np.stack([0 * th, np.sin(th), np.cos(th)], -1)
    n = n * np.where((n * out).sum(-1, keepdims=True) < 0, -1, 1) + 1.2 * out
    return n / np.linalg.norm(n, axis=-1, keepdims=True) * strength


def blade_z(x):
    """Just over the rump and the tail."""
    return np.maximum(body_top(x, 0 * x) + 0.55, 1.75 - 0.0011 * (x + 23.5) ** 2)


def add_closed(m, rng, side):
    sfx = "_l" if side > 0 else "_r"
    bone = {"closed" + sfx: 1.0}
    mirror = np.array([1, side, 1])

    x = np.linspace(FRONT, REAR + 1.5, 30)
    v = np.linspace(-1, 1, 15)
    X, V = np.meshgrid(x, v, indexing="ij")
    m.grid(
        shell(X, V) * mirror,
        tile_uv("scap", (X - x.min()) / np.ptp(x), V * 0.5 + 0.5),
        bone,
        flip=side > 0,
        normals=normals(X, V, 5.0) * mirror,
    )

    # rows of feathers from the long ones behind to the small ones of the shoulder
    rows = (
        # from, to, count, width in v, tiles
        (3.0, -20.5, 9, 0.36, ("sec_top0", "sec_top1", "sec_top2")),
        (4.5, -13.0, 10, 0.33, ("cov_w0", "cov_w1")),
        (7.5, -6.0, 11, 0.30, ("cov_w1", "cov_w2")),
        (10.0, 0.0, 12, 0.27, ("cov_w2", "cov_w3")),
        (12.3, 5.0, 12, 0.25, ("cov_w3", "cov_w0")),
        (14.0, 9.2, 11, 0.24, ("cov_w0", "cov_w2")),
    )
    for r, (x0, x1, count, width, tiles) in enumerate(rows):
        for v0 in np.linspace(-0.93, 0.93, count):
            nl = 9 if r < 2 else 5
            t = 1 - (1 - np.linspace(0, 1, nl + 1)) ** 1.3
            w = np.linspace(-1, 1, 5)
            T, B = np.meshgrid(t, w * 1.0, indexing="ij")
            half = outline(t, "cov")[:, None] * B
            # the tips lean towards the back, as the wing narrows there
            end = x1 + rng.normal(0, 0.35) - (1.6 * v0 if r == 0 else 0)
            X = x0 + (end - x0) * T
            V = np.clip(v0 + half * width * 0.62, -1, 1)
            lift = (0.03 + 0.035 * r) * (1 - T) + (0.13 + 0.035 * r) * T
            lift = lift - 0.05 * B**2 * T + rng.normal(0, 0.012) * T
            m.grid(
                shell(X, V, lift) * mirror,
                tile_uv(tiles[rng.integers(len(tiles))], T, half * 0.5 + 0.5),
                bone,
                flip=side > 0,
                normals=normals(X, V, 6.0) * mirror,
            )

    # the tips of the primaries, the longest at the bottom of the pile
    over = 0.30 if side > 0 else 0.0  # the left wing lies on the right one
    for i in range(6):
        base = np.array([-11.0, 3.4 - 0.22 * i])
        tip = np.array([-26.5 - 2.7 * i, 1.7 - 0.62 * i])
        t = 1 - (1 - np.linspace(0, 1, 13)) ** 1.3
        w = np.linspace(-1, 1, 5)
        T, B = np.meshgrid(t, w, indexing="ij")
        half = outline(t, "flight", 0.12)[:, None] * B
        X = base[0] + (tip[0] - base[0]) * T
        Y = base[1] + (tip[1] - base[1]) * T + half * (2.1 - 0.12 * i)
        # wider than the tail feathers it covers, the pile bends down at its outer edge
        z = blade_z(X) + (over + 0.09 * (5 - i)) - 0.05 * (Y / 2) ** 2 - 0.06 * B**2
        z = z + 0.12 * (1 - np.abs(B)) ** 2
        z = z - 0.9 * (1 - smooth(-11, -19, X))  # sinks under the shield at its base
        k = smooth(0.15, 0.8, T)
        loose = {"closed" + sfx: 1 - k, "closedtip" + sfx: k}
        for tile, off, back in (
            (f"prim_top{i % 4}", 0.0, False),
            (f"prim_und{i % 2}", -0.05 * (1 - B**2) - 0.01, True),
        ):
            m.grid(
                np.stack([X, Y * side, z + off], -1),
                tile_uv(tile, T, half * 0.5 + 0.5),
                loose,
                flip=back != (side < 0),
            )
