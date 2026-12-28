"""The closed wing of the peregrine: a slate shield on the flank and long tips that reach the end of
the tail. As in ../gannet/closed.py, a piece of its own shown when the open wing is hidden."""

import numpy as np
from body import body_point, body_top
from common import curve, smooth, tile_uv
from quill import quill

FRONT, REAR = 12.2, -7.6
# angles round the body of the upper and lower edge (0 back, pi/2 flank), and how far it stands off
UPPER = curve([-7.6, -4, 0, 5, 9, 12.2], [0.10, 0.22, 0.40, 0.62, 0.84, 1.15])
LOWER = curve([-7.6, -4, 0, 5, 9, 12.2], [1.55, 1.85, 2.02, 2.08, 2.0, 1.55])
OFF = curve([-7.6, -4, 1, 6, 9.5, 12.2], [0.55, 0.85, 1.05, 1.0, 0.75, 0.05])


def _angle(x, v):
    at = np.clip(x, REAR, FRONT)
    return LOWER(at) + (UPPER(at) - LOWER(at)) * (v + 1) / 2


def shell(x, v, lift=0.0):
    """Point of the closed wing at x; v = 1 is the edge on the back, -1 the one on the belly."""
    x, v = np.broadcast_arrays(np.asarray(x, float), np.asarray(v, float))
    at = np.clip(x, REAR, FRONT)
    th = _angle(x, v)
    off = OFF(at) * np.clip(1 - np.abs(v) ** 3, 0, 1) ** 0.6 + lift
    p = body_point(at, th)
    p[..., 0] = x
    p[..., 1] += off * np.sin(th)
    p[..., 2] += off * np.cos(th)
    return p


def normals(x, v, strength):
    e = 0.03
    a = shell(x + e, v) - shell(x - e, v)
    b = shell(x, np.minimum(v + e, 1)) - shell(x, np.maximum(v - e, -1))
    n = np.cross(a, b)
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
    th = _angle(x, v)
    out = np.stack([0 * th, np.sin(th), np.cos(th)], -1)
    # the edges are steep: they shade almost as the body below them
    n = n * np.where((n * out).sum(-1, keepdims=True) < 0, -1, 1) + 1.2 * out
    return n / np.linalg.norm(n, axis=-1, keepdims=True) * strength


def blade_z(x):
    """Just over the rump and the tail."""
    return np.maximum(body_top(x, 0 * x) + 0.32, 1.35 - 0.0022 * (x + 6) ** 2)


def add_closed(m, rng, side):
    sfx = "_l" if side > 0 else "_r"
    bone = {"closed" + sfx: 1.0}
    mirror = np.array([1, side, 1])

    x, v = np.linspace(FRONT, REAR + 0.8, 20), np.linspace(-1, 1, 13)
    X, V = np.meshgrid(x, v, indexing="ij")
    m.grid(
        shell(X, V) * mirror,
        tile_uv("scap0", (X - x.min()) / np.ptp(x), V * 0.5 + 0.5),
        bone,
        flip=side > 0,
        normals=normals(X, V, 5.0) * mirror,
    )

    # rows of feathers from the secondaries behind to the small ones of the shoulder
    rows = (
        # from, to, count, half width in v, tiles
        (1.0, -7.2, 10, 0.23, "sec_top"),
        (3.8, -3.6, 9, 0.24, "scap"),
        (5.8, -0.6, 10, 0.22, "cov_l"),
        (7.5, 2.1, 11, 0.20, "scap"),
        (9.0, 4.5, 11, 0.19, "cov_l"),
        (10.3, 6.6, 11, 0.18, "cov_l"),
        (11.3, 8.4, 11, 0.17, "cov_m"),
        (12.1, 10.0, 9, 0.18, "cov_m"),
    )
    for r, (x0, x1, count, width, name) in enumerate(rows):
        step = 1.88 / (count - 1)
        for v0 in -0.94 + step * (np.arange(count) + 0.5 * (r % 2)):
            v0 = min(v0, 0.96) + rng.normal(0, 0.12) * step
            nl = 7 if r == 0 else 4
            # drawn flat in (x, v) and laid on the shell; the tips lean towards the back
            end = (
                x1
                + rng.normal(0, 0.12 * (x0 - x1) ** 0.8)
                - (0.9 * v0 if r == 0 else 0)
            )
            q, T, B = quill(
                (0, 0), (-1, 0), 1.0, nl, 4, lead=0.5, root=0.75, depth=0.22
            )
            X = x0 + (x0 - end) * q[..., 0]
            U = np.clip(v0 + q[..., 1] * 2 * width + 0.03 * T * (r > 0), -1, 1)
            lift = (0.012 + 0.018 * r) * (1 - T) + (0.075 + 0.018 * r) * T
            lift = lift - 0.03 * B**2 * T + rng.normal(0, 0.007) * T
            m.grid(
                shell(X, U, lift) * mirror,
                tile_uv(f"{name}{rng.integers(3)}", T, B * 0.5 + 0.5),
                bone,
                flip=side > 0,
                normals=normals(X, U, 6.0) * mirror,
            )

    # the tips of the primaries, the longest at the bottom of the pile
    over = 0.16 if side > 0 else 0.0  # the left wing lies on the right one
    for i in range(7):
        base = np.array([-2.6, 2.75 - 0.10 * i])
        tip = np.array([-9.8 - 1.8 * i, 1.75 - 0.24 * i])
        xy, T, V = quill(
            base,
            tip,
            1.75 - 0.05 * i,
            8,
            4,
            lead=0.45,
            root=0.8,
            taper=0.05 * i,
            depth=0.55 + 0.1 * i,
        )
        X, Y = xy[..., 0], xy[..., 1]
        z = blade_z(X) + over + 0.05 * (6 - i) - 0.05 * Y**2 - 0.03 * V**2
        z = z + 0.05 * (1 - np.abs(V)) ** 2
        z = z - 0.7 * (1 - smooth(-2.6, -6.5, X))  # sinks under the shield at its base
        k = smooth(0.15, 0.8, T)
        loose = {"closed" + sfx: 1 - k, "closedtip" + sfx: k}
        for tile, off, back in (
            (f"prim_top{i % 3}", 0.0, False),
            (f"prim_und{i % 3}", -0.03 * (1 - V**2) - 0.006, True),
        ):
            m.grid(
                np.stack([X, Y * side, z + off], -1),
                tile_uv(tile, T, V * 0.5 + 0.5),
                loose,
                flip=back != (side < 0),
            )
