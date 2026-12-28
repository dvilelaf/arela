"""Tail feathers and tail coverts."""

import math

import numpy as np
from body import body_bottom, body_top, body_weights
from common import smooth, tile_uv
from feathers import feather_xy


def add_tail(m, rng):
    root = np.array([-23.5, 0.0])
    order = sorted(range(12), key=lambda i: -abs(i - 5.5))
    for i in order:
        k = i - 5.5  # -5.5 .. 5.5, positive = left
        a = math.radians(k * 2.3)
        ln = 24.0 - 2.4 * (abs(k) - 0.5) - 0.06 * k * k
        base = root + [0, 0.22 * k]
        tip = base + ln * np.array([-math.cos(a), math.sin(a)])
        side = 1 if k > 0 else -1
        xy, T, V, B = feather_xy(
            base * [1, side], tip * [1, side], 2.7, 10, 4, "tail", 0.42, 0.0
        )
        z = (
            1.05
            - 0.16 * abs(k)
            - 0.10 * V * (abs(k) > 1)
            - 0.08 * V**2
            + 0.10 * (1 - np.abs(V)) ** 2
        )
        z = z - 0.0011 * (xy[..., 0] + 23.5) ** 2 + rng.normal(0, 0.03) * T
        w = min(1.0, abs(k) / 5.5)
        weights = {
            "tail": 1 - w * smooth(0, 0.08, T),
            f"tail_{'l' if k > 0 else 'r'}": w * smooth(0, 0.08, T),
        }
        for tile, off, fl in (
            (f"tail_top{i % 2}", 0.0, False),
            ("tail_und", -0.07 * (1 - V**2) - 0.01, True),
        ):
            p = np.concatenate([xy * [1, side], (z + off)[..., None]], -1)
            m.grid(p, tile_uv(tile, T, B * 0.5 + 0.5), weights, flip=fl != (side < 0))
    # tail coverts, above and below
    for up in (1, -1):
        for r, (x0, ln, count, spread) in enumerate(
            ((-22.0, 10.5, 7, 2.6), (-18.5, 9.0, 7, 3.4), (-14.5, 8.0, 7, 4.2))
        ):
            for f in np.linspace(-1, 1, count):
                y0, y1 = f * spread, f * spread * 0.5
                side = 1 if f >= 0 else -1
                xy, T, V, B = feather_xy(
                    (x0, abs(y0)),
                    (x0 - ln - 1.5 * (1 - abs(f)), abs(y1)),
                    2.8,
                    4,
                    4,
                    "cov",
                    0.5,
                    0,
                )
                yy = xy[..., 1]
                skin = (
                    body_top(xy[..., 0], yy) if up > 0 else -body_bottom(xy[..., 0], yy)
                )
                floor = (0.98 if up > 0 else -0.55) - 0.04 * np.abs(yy)
                z = (
                    0.2
                    * np.logaddexp(
                        skin / 0.2, (floor - 0.0006 * (xy[..., 0] + 23.5) ** 2) / 0.2
                    )
                    + 0.05
                    - 0.10 * T
                    + 0.05 * r
                    - 0.06 * V**2
                )
                p = np.stack([xy[..., 0], yy * side, up * z], -1)
                m.grid(
                    p,
                    tile_uv("cov_w1", T, B * 0.5 + 0.5),
                    body_weights(xy[..., 0]),
                    flip=(up < 0) != (side < 0),
                )
