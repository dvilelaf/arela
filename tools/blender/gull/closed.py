"""The closed wing of the gull: a grey shield on the flank, the white crescent of the tertials, and
black tips with white spots that pass the end of the tail. As in the gannet, it is a piece of its own
on the bone closed_l or closed_r.
"""

import numpy as np
from body import body_point, body_top
from common import curve, smooth, tile_uv
from feathers import outline, rounded, steps

FRONT, REAR = 10.6, -15.5
# angles round the body of the upper and lower edge (0 back, pi/2 flank), and how far it stands off
UPPER = curve([-15.5, -10, -4, 3, 7, 10.6], [0.02, 0.05, 0.14, 0.26, 0.45, 0.85])
LOWER = curve([-15.5, -10, -4, 3, 7, 10.6], [1.10, 1.55, 1.80, 1.92, 1.85, 1.45])
OFF = curve([-15.5, -10, -3, 4, 8, 10.6], [0.9, 1.5, 1.6, 1.4, 0.9, 0.05])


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
    return np.maximum(body_top(x, 0 * x) + 0.6, 1.6 - 0.0009 * (x + 14.5) ** 2)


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

    # rows of feathers from the long tertials behind to the small ones of the shoulder
    grey = ("cov_g0", "cov_g1", "cov_g2")
    rows = (
        # from, to, count, width in v, tiles
        (1.0, -16.0, 5, 0.66, ("tert",)),
        (3.0, -10.0, 9, 0.38, grey),
        (5.0, -4.8, 10, 0.34, grey),
        (7.0, -0.4, 11, 0.31, grey),
        (8.8, 3.2, 11, 0.28, grey),
        (10.2, 6.2, 10, 0.27, grey),
    )
    for r, (x0, x1, count, width, tiles) in enumerate(rows):
        for v0 in np.linspace(-0.93, 0.93, count):
            nl = (7, 5, 4, 4, 4, 4)[r]
            # drawn flat in (x, v) and laid on the shell; the tips lean towards the back, as the wing
            # narrows there
            end = x1 + rng.normal(0, 0.3 if r else 0.08) - (0.35 * v0 if r == 0 else 0)
            q, T, B = rounded((0, 0), (-1, 0), 1.0, nl, 4, 1.2 / (x0 - x1))
            X = x0 + (x0 - end) * q[..., 0]
            V = np.clip(v0 + q[..., 1] * width * 1.24, -1, 1)
            lift = (0.03 + 0.035 * r) * (1 - T) + (0.13 + 0.035 * r) * T
            # each one lies over the next: they do not cross
            lift = lift + 0.06 * B * T - 0.05 * B**2 * T + rng.normal(0, 0.012) * T
            m.grid(
                shell(X, V, lift) * mirror,
                tile_uv(tiles[rng.integers(len(tiles))], T, B * 0.5 + 0.5),
                bone,
                flip=side > 0,
                normals=normals(X, V, 6.0) * mirror,
            )

    # the tips of the primaries, the longest at the bottom of the pile, like a roof on the tail
    over = 0.30 if side > 0 else 0.0  # the left wing lies on the right one
    for i in range(6):
        base = np.array([-8.0, 3.2 - 0.2 * i])
        tip = np.array([-20.5 - 2.75 * i + (0.9 if i == 5 else 0), 2.0 - 0.52 * i])
        blunt = 0.12
        t = steps(11, blunt)
        w = np.linspace(-1, 1, 5)
        T, B = np.meshgrid(t, w, indexing="ij")
        half = outline(t, blunt)[:, None] * B
        X = base[0] + (tip[0] - base[0]) * T
        Y = base[1] + (tip[1] - base[1]) * T + half * (1.75 - 0.08 * i)
        # wider than the tail feathers it covers, the pile bends down at its outer edge
        z = (
            blade_z(X)
            + (over + 0.09 * (5 - i))
            - 0.30 * np.maximum(Y, 0) ** 1.3
            - 0.06 * B**2
        )
        z = z + 0.12 * (1 - np.abs(B)) ** 2
        z = z - 0.9 * (1 - smooth(-8, -14, X))  # sinks under the shield at its base
        k = smooth(0.15, 0.8, T)
        loose = {"closed" + sfx: 1 - k, "closedtip" + sfx: k}
        for tile, off, back in (
            (f"prim_top{i + 4}", 0.0, False),
            (f"prim_und{i + 4}", -0.05 * (1 - B**2) - 0.01, True),
        ):
            m.grid(
                np.stack([X, Y * side, z + off], -1),
                tile_uv(tile, T, half * 0.5 + 0.5),
                loose,
                flip=back != (side < 0),
            )
