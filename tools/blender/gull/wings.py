"""Feathers of one wing of the gull, row by row, as strips whose skin weights rig.py sets.

Every flight feather ends round and broad and lies half under the next, so the trailing edge is one
soft white line. The black of the hand is painted feather by feather, longer towards the tip.
"""

import numpy as np
from body import body_top, body_width
from common import smooth, tile_uv
from feathers import Strips, add_covert, add_flight
from planform import (
    CORE_L,
    HD,
    LE,
    PRIM_BASE,
    PRIM_TIP,
    TE,
    bone_point,
    s_of_y,
    wing_z,
)

GREY, WHITE = ["cov_g0", "cov_g1", "cov_g2"], ["cov_w0"]


def wing_strips(rng):
    st = Strips()

    # arm: one aerofoil slice per station
    ys = np.concatenate([np.linspace(1.5, 28, 21), np.linspace(29.5, 41, 9)])
    a = np.linspace(-1, 1, 17)  # -1 rear of underside, 0 leading edge, 1 rear of top
    le, ln = LE(ys)[:, None], CORE_L(ys)[:, None]
    X = le - ln * np.abs(a) ** 1.8
    Y = np.repeat(ys[:, None], len(a), 1)
    xy = np.stack([X, Y], -1)
    Z = np.where(a >= 0, wing_z(xy, 1), wing_z(xy, -1))
    uv = tile_uv(
        "arm", np.maximum(Y - 1.5, 0) / 39.5, np.repeat((a[None] + 1) / 2, len(ys), 0)
    )
    st.arm = (np.stack([X, Y, Z], -1), uv)

    # primaries, each on its own bones
    prim_dir = PRIM_TIP - bone_point(PRIM_BASE)
    prim_len = np.linalg.norm(prim_dir, axis=1)
    prim_dir = prim_dir / prim_len[:, None]
    for i in range(10):
        st.kind = i
        inner = i < 4
        add_flight(
            st,
            rng,
            bone_point(PRIM_BASE[i]),
            PRIM_TIP[i],
            7.2 - 0.29 * i,
            14,
            (
                [f"prim_in{i % 2}" if inner else f"prim_top{i}"],
                ["prim_in_und" if inner else f"prim_und{i}"],
            ),
            PRIM_BASE[i],
            lead=0.43 - 0.013 * i,
            bow=0.020,
            oblique=0.9 - 0.09 * i,
            round_tip=0.16 - 0.004 * i,
            notch=(0, 0, 0, 0, 0, 0.05, 0.13, 0.2, 0.25, 0.22)[i],
        )
    st.kind = "sheet"

    def hand_dir(s):
        d = np.array([np.interp(s, PRIM_BASE, prim_dir[:, k]) for k in (0, 1)])
        return d / np.linalg.norm(d)

    # secondaries and tertials
    n = 21
    for i in range(n):
        f = i / (n - 1)
        s = 1.985 - 0.95 * f
        ty = 33.2 - 19.0 * f
        tip = np.array([TE(ty) + rng.normal(0, 0.07), ty + rng.normal(0, 0.08)])
        add_flight(
            st,
            rng,
            bone_point(s) - [0.6, 0],
            tip,
            3.5,
            10,
            (["sec_top0", "sec_top1"], ["sec_und"]),
            s,
            lead=0.44,
            bow=0.01,
            oblique=0.8,
            round_tip=0.13,
        )
    for i in range(7):
        f = i / 6
        s = 0.99 - 0.83 * f
        ty = 13.4 - 9.6 * f
        tip = np.array([TE(ty) + 0.2 + rng.normal(0, 0.10), ty])
        add_flight(
            st,
            rng,
            bone_point(s) - [1.0, 0],
            tip,
            4.6,
            9,
            (["tert"], ["sec_und"]),
            s,
            lead=0.5,
            bow=0.0,
            oblique=0.6,
            round_tip=0.2,
        )

    # coverts of the arm: (from, to) as fractions of the chord, count, width
    def arm_rows(rows, side):
        for r, (d0, d1, count, width, nl, nw) in enumerate(rows):
            # No two rows end at the same place: the arm passes into the hand by feathers.
            last = (32.0, 30.4, 31.6, 30.8, 31.2)[r] if side > 0 else 30.4
            for y in np.linspace(3.6, last, count):
                out = max(0, y - 25.5) * (side > 0)
                y = y + rng.normal(0, 0.10)
                c = LE(y) - TE(y)
                bx, tx = LE(y) - d0 * c, LE(y) - d1 * c + rng.normal(0, 0.22)
                add_covert(
                    st,
                    rng,
                    (bx, y),
                    (tx, y + 0.3 * (r == 0) + out * rng.uniform(0.25, 0.45)),
                    width,
                    GREY if side > 0 else WHITE,
                    s_of_y(y),
                    side,
                    r,
                    nl,
                    nw,
                )

    arm_rows(
        [
            (0.34, 0.68, 20, 2.7, 4, 4),
            (0.24, 0.49, 20, 2.5, 3, 4),
            (0.15, 0.36, 21, 2.3, 2, 4),
            (0.07, 0.25, 21, 2.2, 2, 4),
            (0.015, 0.15, 21, 2.1, 2, 4),
        ],
        1,
    )
    arm_rows(
        [
            (0.34, 0.62, 17, 3.0, 2, 4),
            (0.21, 0.45, 17, 2.8, 2, 4),
            (0.10, 0.30, 17, 2.7, 2, 4),
            (0.02, 0.17, 17, 2.6, 2, 4),
        ],
        -1,
    )

    st.kind = "hand"
    for side in (1, -1):
        rows = [(0.0, 0.40, 11, 2.7), (0.5, 0.26, 11, 2.4), (0.9, 0.17, 10, 2.0)]
        for r, (fwd, frac, count, width) in enumerate(rows):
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
                    b + d * length * rng.uniform(0.94, 1.06),
                    width - 0.5 * (s - 2),
                    GREY if side > 0 else WHITE,
                    s,
                    side,
                    r + 2,
                    3 if r == 0 else 2,
                )
    st.kind = "manus"
    # alula: three stiff feathers on the leading edge of the wrist
    for k, (length, back) in enumerate(((5.2, 0.6), (4.4, 1.1), (3.5, 1.6))):
        b = np.array([LE(30.0) - 0.4 - back * 0.6, 30.0])
        turn = np.arctan2(-HD[0], HD[1]) + 0.12 + 0.07 * k
        d = np.array([-np.sin(turn), np.cos(turn)])
        add_covert(st, rng, b, b + d * length, 1.5, GREY, 2.7, 1, 3 + k, 5)

    st.kind = "scap"

    # scapulars: they close the joint between the back and the wing
    def shoulder_skin(xy):
        x, y = xy[..., 0], xy[..., 1]
        back, wing = body_top(x, y), wing_z(xy, 1)
        # All wing before the side of the body, or the jump there shades black.
        end = np.minimum(6.0, 0.9 * body_width(x))
        over = back + (wing - back) * smooth(0.3 * end, end, y)
        return np.where(back > -50, np.maximum(back, over), wing)

    for r, (x0, x1, y0, y1, count, width) in enumerate(
        (
            (-1.5, -11.2, 1.3, 9.0, 7, 4.0),
            (1.0, -7.6, 1.2, 10.0, 8, 3.7),
            (3.8, -3.8, 1.2, 10.4, 8, 3.5),
            (6.2, -0.4, 1.2, 10.4, 8, 3.3),
            (8.6, 2.8, 1.3, 9.6, 8, 3.0),
            (10.8, 5.6, 1.2, 8.6, 8, 2.7),
        )
    ):
        for f in np.linspace(0, 1, count):
            y = y0 + (y1 - y0) * f
            # Off the back they stop before the rear edge of the wing.
            end = x1 + (max(x1, TE(y) + 2.0) - x1) * smooth(4, 7, y)
            add_covert(
                st,
                rng,
                (min(x0, LE(y) - 0.5), y),
                (end + rng.normal(0, 0.35), y * 0.93),
                width,
                GREY,
                0.10 + 0.25 * f,
                1,
                r + 1 + 3 * (r == 0),  # over the white of the rump
                3,
                4,
                shoulder_skin,
            )
    return st
