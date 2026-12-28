"""Feathers of one wing, row by row, as strips whose skin weights rig.py sets."""

import math

import numpy as np
from body import body_top, body_width
from common import smooth, tile_uv
from feathers import Strips, add_covert, add_flight
from planform import (
    CORE_L,
    HAND_BACK,
    HD,
    LE,
    PRIM_BASE,
    PRIM_TIP,
    TE,
    bone_point,
    s_of_y,
    wing_z,
)
from quill import lean_along


def edge_dir(y):
    """Direction of the trailing edge, outwards."""
    return np.array([TE(y + 0.5) - TE(y - 0.5), 1.0])


def wing_strips(rng):
    st = Strips()
    white_t = (["sec_top0", "sec_top1", "sec_top2"], ["sec_und0", "sec_und1"])
    black_t = (
        ["prim_top0", "prim_top1", "prim_top2", "prim_top3"],
        ["prim_und0", "prim_und1"],
    )

    # arm: one aerofoil slice per station
    ys = np.concatenate([np.linspace(1.5, 42, 21), np.linspace(44, 60, 9)])
    a = np.linspace(-1, 1, 17)  # -1 rear of underside, 0 leading edge, 1 rear of top
    le, ln = LE(ys)[:, None], CORE_L(ys)[:, None]
    X = le - ln * np.abs(a) ** 1.8
    Y = np.repeat(ys[:, None], len(a), 1)
    xy = np.stack([X, Y], -1)
    Z = np.where(a >= 0, wing_z(xy, 1), wing_z(xy, -1))
    arm = np.stack([X, Y, Z], -1)
    uv = tile_uv(
        "arm", np.maximum(Y - 3, 0) / 57, np.repeat((a[None] + 1) / 2, len(ys), 0)
    )
    st.arm = (arm, uv)

    # primaries, each on its own bones
    prim_dir = PRIM_TIP - bone_point(PRIM_BASE)
    prim_len = np.linalg.norm(prim_dir, axis=1)
    prim_dir = prim_dir / prim_len[:, None]
    for i in range(10):
        st.kind = i
        add_flight(
            st,
            rng,
            bone_point(PRIM_BASE[i]),
            PRIM_TIP[i],
            5.5 - 0.22 * i,
            8,
            black_t,
            PRIM_BASE[i],
            lead=0.42 - 0.018 * i,
            bow=0.022,
            root=0.6,
            taper=(0, 0, 0, 0, 0.03, 0.06, 0.10, 0.15, 0.20, 0.26)[i],
            depth=(0.32, 0.34, 0.38, 0.45, 0.55, 0.70, 0.90, 1.15, 1.40, 1.55)[i],
            square=2.2 - 0.03 * i,
            lean=lean_along(prim_dir[i], edge_dir(PRIM_TIP[i][1]))
            * max(0, 0.9 - 0.13 * i),
            notch=2 * ((0, 0, 0, 0.05, 0.14, 0.23, 0.30, 0.34, 0.34, 0.28)[i],),
        )
    st.kind = "sheet"

    def hand_dir(s):
        d = np.array([np.interp(s, PRIM_BASE, prim_dir[:, k]) for k in (0, 1)])
        return d / np.linalg.norm(d)

    # secondaries and tertials
    n = 24
    for i in range(n):
        f = i / (n - 1)
        s = 1.985 - 0.95 * f
        ty = 46.2 - 24.0 * f
        # The edge is a soft curve, fuller towards the body, and no two feathers end quite level.
        full = 1.1 * np.sin(np.pi * f**0.8) + 0.5 * (1 - f) ** 4
        base = bone_point(s) - [0.6, 0]
        tip = np.array([TE(ty) - full + rng.normal(0, 0.07), ty + rng.normal(0, 0.12)])
        add_flight(
            st,
            rng,
            base,
            tip,
            3.1,
            5,
            white_t,
            s,
            lead=0.42,
            bow=0.01,
            depth=0.28,
            square=2.4,
            lean=lean_along(tip - base, edge_dir(ty)),
        )
    for i in range(8):
        f = i / 7
        s = 0.99 - 0.83 * f
        ty = 21.0 - 15.5 * f
        base = bone_point(s) - [1.0, 0]
        tip = np.array([TE(ty) + 0.2 + rng.normal(0, 0.07), ty])
        add_flight(
            st,
            rng,
            base,
            tip,
            4.4,
            5,
            white_t,
            s,
            lead=0.5,
            depth=0.28,
            square=2.4,
            lean=lean_along(tip - base, edge_dir(ty)),
        )

    white, black, grey = (
        ["cov_w0", "cov_w1", "cov_w2", "cov_w3"],
        ["cov_b0", "cov_b1", "cov_b2"],
        ["cov_g0", "cov_g1"],
    )

    # coverts of the arm: (from, to) as fractions of the chord, count, width
    def arm_rows(rows, side):
        for r, (d0, d1, count, width, nl, nw) in enumerate(rows):
            # Above, no two rows end at the same place: the border of the hand goes by feathers.
            for y in np.linspace(
                5.0, (47.0, 45.2, 46.8, 45.6, 46.2)[r] if side > 0 else 44.6, count
            ):
                out = max(0, y - 41) * (side > 0)
                y = y + rng.normal(0, 0.10)
                c = LE(y) - TE(y)
                bx, tx = LE(y) - d0 * c, LE(y) - d1 * c + rng.normal(0, 0.16)
                add_covert(
                    st,
                    rng,
                    (bx, y),
                    (tx, y + 0.4 * (r == 0) + out * rng.uniform(0.25, 0.45)),
                    width,
                    white,
                    s_of_y(y),
                    side,
                    r + 14 * (side > 0 and y > 42.5),  # over the dark ones
                    nl,
                    nw,
                )

    arm_rows(
        [
            (0.36, 0.70, 25, 2.9, 3, 6),
            (0.25, 0.50, 26, 2.7, 3, 6),
            (0.15, 0.37, 28, 2.5, 2, 6),
            (0.07, 0.25, 28, 2.4, 2, 4),
            (0.012, 0.15, 28, 2.3, 2, 4),
        ],
        1,
    )
    arm_rows(
        [
            (0.36, 0.64, 22, 3.2, 2, 4),
            (0.22, 0.46, 22, 3.0, 2, 4),
            (0.10, 0.31, 22, 2.9, 2, 4),
            (0.015, 0.17, 22, 2.8, 2, 4),
        ],
        -1,
    )

    st.kind = "hand"
    # coverts of the hand, dark above, a little paler below
    for side in (1, -1):
        rows = [
            (0.0, 0.46, 11, 3.0, black if side > 0 else grey),
            (1.3, 0.29, 11, 2.7, black if side > 0 else grey),
            (2.3, 0.19, 10, 2.3, black if side > 0 else grey),
        ]
        for r, (fwd, frac, count, width, tiles) in enumerate(rows):
            for s in np.linspace(2.0, 2.99, count):
                d = hand_dir(s)
                b = (
                    bone_point(s)
                    + fwd * np.array([HD[1], -HD[0]]) * (1 - 0.45 * (s - 2))
                    - [0.2 * (r == 0), 0]
                )
                length = frac * np.interp(s, PRIM_BASE, prim_len)
                add_covert(
                    st,
                    rng,
                    b,
                    b + d * length,
                    width - 0.5 * (s - 2),
                    tiles,
                    s,
                    side,
                    r + 2,  # over the white ones of the arm
                    3 if r == 0 else 2,
                )
    st.kind = "manus"
    # alula: three stiff dark feathers on the leading edge of the wrist
    for k, (length, back) in enumerate(((6.4, 0.7), (5.4, 1.3), (4.4, 1.9))):
        b = np.array([LE(47.0) - 0.3 - back * 0.6, 47.0])
        d = np.array(
            [
                -math.sin(HAND_BACK + 0.10 + 0.06 * k),
                math.cos(HAND_BACK + 0.10 + 0.06 * k),
            ]
        )
        add_covert(st, rng, b, b + d * length, 1.7, black, 2.7, 1, 3 + k, 3)

    st.kind = "scap"

    # scapulars: they close the joint between the back and the wing
    def shoulder_skin(xy):
        x, y = xy[..., 0], xy[..., 1]
        back, wing = body_top(x, y), wing_z(xy, 1)
        # All wing before the side of the body, or the jump there shades black.
        end = np.minimum(6.5, 0.9 * body_width(x))
        over = back + (wing - back) * smooth(0.4 * end, end, y)
        return np.where(back > -50, np.maximum(back, over), wing)

    for r, (x0, x1, y0, y1, count, width) in enumerate(
        (
            (0.5, -12.5, 2.6, 12.0, 7, 4.0),
            (4.0, -7.0, 2.4, 13.4, 8, 3.8),
            (7.6, -2.0, 2.8, 13.8, 8, 3.6),
            (11.0, 2.6, 3.2, 13.0, 8, 3.4),
            (13.6, 6.4, 3.0, 12.0, 8, 3.0),
            (17.6, 9.4, 2.4, 11.0, 8, 3.0),
        )
    ):
        for f in np.linspace(0, 1, count):
            y = y0 + (y1 - y0) * f
            # Off the back they stop before the rear edge of the wing.
            end = x1 + (max(x1, TE(y) + 1.5) - x1) * smooth(5, 8, y)
            add_covert(
                st,
                rng,
                (min(x0, LE(y) - 0.5), y),
                (end + rng.normal(0, 0.3), y * 0.93),
                width,
                ["scap"],
                0.10 + 0.25 * f,
                1,
                r + 1,
                3,
                6,
                shoulder_skin,
                0.75,
            )
    return st
