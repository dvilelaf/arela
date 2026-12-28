"""Tail of the gull: a short square fan of broad round feathers, and its white coverts."""

import math

import numpy as np
from body import TAIL_X, body_bottom, body_top, body_weights
from common import smooth, tile_uv
from feathers import feather_xy

ROOT = TAIL_X - 0.5


def add_tail(m, rng):
    order = sorted(range(12), key=lambda i: -abs(i - 5.5))
    for i in order:
        k = i - 5.5  # -5.5 .. 5.5, positive = left
        side = 1 if k > 0 else -1
        a = math.radians(abs(k) * 3.1)
        ln = 15.5 - 0.035 * k * k + rng.normal(0, 0.08)
        base = np.array([ROOT, 0.24 * abs(k)])
        tip = base + ln * np.array([-math.cos(a), math.sin(a)])
        xy, T, V, B = feather_xy(base, tip, 3.7, 10, 4, 0.44, 0.0, 0.13)
        z = (
            1.15
            - 0.13 * abs(k)
            - 0.10 * V * (abs(k) > 1)
            - 0.08 * V**2
            + 0.10 * (1 - np.abs(V)) ** 2
        )
        z = z - 0.0016 * (xy[..., 0] - ROOT) ** 2 + rng.normal(0, 0.03) * T
        w = min(1.0, abs(k) / 5.5)
        weights = {
            "tail": 1 - w * smooth(0, 0.08, T),
            f"tail_{'l' if k > 0 else 'r'}": w * smooth(0, 0.08, T),
        }
        for tile, off, fl in (
            ("tail_top", 0.0, False),
            ("tail_und", -0.07 * (1 - V**2) - 0.01, True),
        ):
            p = np.concatenate([xy * [1, side], (z + off)[..., None]], -1)
            m.grid(p, tile_uv(tile, T, B * 0.5 + 0.5), weights, flip=fl != (side < 0))
    # tail coverts, above and below
    for up in (1, -1):
        above = ((-13.6, 8.4, 7, 2.6), (-12.0, 7.2, 7, 3.2), (-10.6, 5.6, 7, 3.6))
        below = ((-13.2, 8.6, 7, 2.6), (-10.6, 7.6, 7, 3.4), (-7.6, 6.8, 7, 4.2))
        for r, (x0, ln, count, spread) in enumerate(above if up > 0 else below):
            for f in np.linspace(-1, 1, count):
                y0, y1 = f * spread, f * spread * 0.62
                side = 1 if f >= 0 else -1
                xy, T, V, B = feather_xy(
                    (x0, abs(y0)),
                    (x0 - ln - 1.2 * (1 - abs(f)), abs(y1)),
                    2.8,
                    5,
                    4,
                    0.5,
                    0,
                    0.3,
                )
                yy = xy[..., 1]
                skin = (
                    body_top(xy[..., 0], yy) if up > 0 else -body_bottom(xy[..., 0], yy)
                )
                floor = (1.1 if up > 0 else -0.55) - 0.04 * np.abs(yy)
                z = (
                    0.2
                    * np.logaddexp(
                        skin / 0.2, (floor - 0.0010 * (xy[..., 0] - ROOT) ** 2) / 0.2
                    )
                    + 0.05
                    - 0.10 * T
                    - 0.45 * (1 - T) ** 3  # rises out of the skin
                    + 0.05 * r
                    - 0.06 * V**2
                )
                p = np.stack([xy[..., 0], yy * side, up * z], -1)
                m.grid(
                    p,
                    tile_uv("cov_w0", T, B * 0.5 + 0.5),
                    body_weights(xy[..., 0]),
                    flip=(up < 0) != (side < 0),
                )
