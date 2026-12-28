"""Tail feathers and tail coverts of the peregrine."""

import math

import numpy as np
from body import body_bottom, body_top, body_weights
from common import smooth, tile_uv
from quill import quill

ROOT = -6.0
SAG = 0.0022  # the tail hangs in a soft curve


def add_tail(m, rng):
    for i in sorted(range(12), key=lambda i: -abs(i - 5.5)):
        k = i - 5.5  # -5.5 .. 5.5, positive = left
        a = math.radians(abs(k) * 1.15)
        side = 1 if k > 0 else -1
        base = np.array([ROOT, 0.14 * abs(k)])
        length = 16.5 - 0.035 * k * k + rng.normal(0, 0.05)
        tip = base + length * np.array([-math.cos(a), math.sin(a)])
        xy, T, V = quill(
            base,
            tip,
            2.45,
            8,
            6,
            lead=0.40,
            bow=-0.006,
            root=0.45,
            depth=0.40,
            square=2.3,
            lean=0.05,
        )
        z = 0.95 - 0.075 * abs(k) - 0.05 * V * (abs(k) > 1) - 0.04 * V**2
        z = z + 0.05 * (1 - np.abs(V)) ** 2 - SAG * (xy[..., 0] - ROOT) ** 2
        z = z + rng.normal(0, 0.015) * T
        w = min(1.0, abs(k) / 5.5) * smooth(0, 0.08, T)
        weights = {"tail": 1 - w, f"tail_{'l' if k > 0 else 'r'}": w}
        for tile, off, back in (
            (f"tail_top{rng.integers(3)}", 0.0, False),
            (f"tail_und{rng.integers(2)}", -0.04 * (1 - V**2) - 0.006, True),
        ):
            p = np.concatenate([xy * [1, side], (z + off)[..., None]], -1)
            m.grid(p, tile_uv(tile, T, V * 0.5 + 0.5), weights, flip=back != (side < 0))
    # coverts, above and below: they carry the round body over into the flat tail
    for up in (1, -1):
        rows = (
            (-5.6, 6.6, 7, 1.7),
            (-3.8, 5.6, 9, 2.3),
            (-2.0, 5.0, 9, 2.8),
            (-0.2, 4.4, 9, 3.0),
        )
        for r, (x0, ln, count, spread) in enumerate(rows):
            for f in np.linspace(-1, 1, count):
                side = 1 if f >= 0 else -1
                y0, y1 = abs(f) * spread, abs(f) * spread * 0.72
                long = ln * (1 - 0.18 * abs(f)) + rng.normal(0, 0.35)
                xy, T, V = quill(
                    (x0, y0), (x0 - long, y1), 2.1, 3, 4, lead=0.5, depth=0.5
                )
                x, y = xy[..., 0], xy[..., 1]
                skin = body_top(x, y) if up > 0 else -body_bottom(x, y)
                floor = (
                    (0.92 if up > 0 else -0.78)
                    - 0.09 * np.abs(y)
                    - up * SAG * (x - ROOT) ** 2
                )
                z = 0.15 * np.logaddexp(skin / 0.15, floor / 0.15)
                z = z + 0.03 - 0.04 * T + 0.028 * r - 0.03 * V**2 + rng.normal(0, 0.008)
                tile = f"rump{rng.integers(2)}" if up > 0 else f"vent{rng.integers(2)}"
                m.grid(
                    np.stack([x, y * side, up * z], -1),
                    tile_uv(tile, T, V * 0.5 + 0.5),
                    body_weights(x),
                    flip=(up < 0) != (side < 0),
                    normals=np.stack([0 * x, 0.25 * y * side, 0 * x + up], -1) * 1.5,
                )
