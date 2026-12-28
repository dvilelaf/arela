"""Feathers of one wing of the peregrine, row by row, as strips whose skin weights rig.py sets."""

import math

import numpy as np
from body import body_top, body_width
from common import smooth, tile_uv
from feathers import Strips
from planform import (
    CORE_L,
    HAND_BACK,
    HD,
    LE,
    PRIM_BASE,
    PRIM_TIP,
    TE,
    W,
    bone_point,
    s_of_y,
    wing_z,
)
from quill import lean_along
from strips import add_covert, add_flight


def _set(name, n=3):
    return [f"{name}{i}" for i in range(n)]


def _near(rng, name, place):
    """One of three tiles that go from grey (0) to dark (2): the nearest to `place`, or its neighbour."""
    return [f"{name}{int(np.clip(round(place + rng.normal(0, 0.35)), 0, 2))}"]


def edge_dir(y):
    """Direction of the trailing edge, outwards."""
    return np.array([(TE(y + 0.5) - TE(y - 0.5)), 1.0])


def slate(rng, y):
    """Tiles for a covert of the upper side: greyer blue by the body, darker feather by feather
    towards the hand, so there is no border."""
    dark = smooth(9, 27, y + rng.normal(0, 2.5))
    return _set("cov_l" if dark < 0.3 else "cov_m" if dark < 0.75 else "cov_d")


def wing_strips(rng):
    st = Strips()

    # arm: one aerofoil slice per station
    # it ends soon after the wrist: longer, it stood out of the hand when that folds
    ys = np.concatenate([np.linspace(1.2, 20, 17), np.linspace(21, 26, 6)])
    a = np.linspace(-1, 1, 17)  # -1 rear of underside, 0 leading edge, 1 rear of top
    le, ln = LE(ys)[:, None], CORE_L(ys)[:, None]
    X = le - ln * np.abs(a) ** 1.8
    Y = np.repeat(ys[:, None], len(a), 1)
    xy = np.stack([X, Y], -1)
    Z = np.where(a >= 0, wing_z(xy, 1), wing_z(xy, -1))
    # behind the leading edge it lies well under the coverts, so that a folded wing does not show it
    under = Z[:, ::-1]
    low = np.maximum(Z - 0.22 * smooth(0.15, 0.5, a), under + 0.01)
    Z = np.where(a > 0, np.minimum(Z, low), Z)
    st.arm = (
        np.stack([X, Y, Z], -1),
        tile_uv("arm", (Y - 1.2) / 29.3, np.repeat((a[None] + 1) / 2, len(ys), 0)),
    )

    # primaries, each on its own bones
    prim_dir = PRIM_TIP - bone_point(PRIM_BASE)
    prim_len = np.linalg.norm(prim_dir, axis=1)
    prim_dir = prim_dir / prim_len[:, None]
    # P9 is cut on its outer vane, P10 on the inner one: the finger of the falcon
    notch = {8: (0.0, 0.20), 9: (0.28, 0.0)}
    for i in range(10):
        st.kind = i
        f = i / 9
        add_flight(
            st,
            rng,
            bone_point(PRIM_BASE[i]),
            PRIM_TIP[i],
            3.6 - 0.75 * f,
            11,
            (_near(rng, "prim_top", 0.32 * i), _set("prim_und")),
            PRIM_BASE[i],
            lead=0.42 - 0.16 * f,
            bow=0.012 + 0.012 * f,
            root=0.6,
            taper=(0.0, 0.0, 0.0, 0.02, 0.05, 0.09, 0.14, 0.20, 0.27, 0.32)[i],
            depth=(0.34, 0.36, 0.40, 0.45, 0.52, 0.62, 0.76, 0.95, 1.15, 1.25)[i],
            square=2.2 - 0.3 * f,
            lean=lean_along(prim_dir[i], edge_dir(PRIM_TIP[i][1]))
            * max(0, 0.9 - 0.13 * i),
            notch=notch.get(i, (0.0, 0.0)),
            nw=8,
        )
    st.kind = "sheet"

    def hand_dir(s):
        d = np.array([np.interp(s, PRIM_BASE, prim_dir[:, k]) for k in (0, 1)])
        return d / np.linalg.norm(d)

    # twelve secondaries and five tertials
    for i in range(17):
        f = i / 16
        s = 1.985 - 1.80 * f**1.05
        ty = W[1] + 1.9 - 18.4 * f
        base = bone_point(s) - [0.4, 0]
        tip = np.array([TE(ty) + rng.normal(0, 0.06), ty + rng.normal(0, 0.05)])
        add_flight(
            st,
            rng,
            base,
            tip,
            3.0 + 0.5 * f,
            6,
            (_near(rng, "sec_top", 2 - 4.5 * f), _set("sec_und", 2)),
            s,
            lead=0.44,
            bow=0.008,
            root=0.75,
            depth=0.30,
            square=2.4,
            lean=lean_along(tip - base, edge_dir(ty)),
        )

    # coverts of the arm: (from, to) as fractions of the chord, count, width, rows of the mesh
    above = (
        (0.30, 0.62, 16, 2.4, 3),
        (0.20, 0.46, 17, 2.1, 3),
        (0.12, 0.34, 19, 1.85, 2),
        (0.05, 0.235, 21, 1.65, 2),
        (0.01, 0.145, 23, 1.5, 2),
    )
    below = (
        (0.27, 0.58, 14, 2.6, 3),
        (0.14, 0.40, 15, 2.4, 3),
        (0.03, 0.24, 17, 2.1, 2),
    )
    for side, rows in ((1, above), (-1, below)):
        for r, (d0, d1, count, width, nl) in enumerate(rows):
            step = 19.2 / (count - 1)
            for y in 2.4 + step * (np.arange(count) + 0.5 * (r % 2)):
                if y > 21.3:
                    continue  # those of the hand follow
                y = y + rng.normal(0, 0.14) * step
                c = LE(y) - TE(y)
                out = max(0, y - 17.5) * (
                    0.18 + 0.03 * r
                )  # they turn towards those of the hand
                add_covert(
                    st,
                    rng,
                    (LE(y) - d0 * c, y),
                    (LE(y) - (d1 + rng.normal(0, 0.016)) * c, y + out),
                    width,
                    slate(rng, y) if side > 0 else _set("cov_u"),
                    s_of_y(y),
                    side,
                    r,
                    nl,
                    6 if side > 0 else 4,
                )

    st.kind = "hand"
    hand = (
        (0.0, 0.44, 11, 2.3),
        (0.6, 0.31, 11, 2.0),
        (1.1, 0.21, 11, 1.7),
        (1.5, 0.13, 10, 1.5),
    )
    for side in (1, -1):
        for r, (fwd, frac, count, width) in enumerate(hand[: 4 if side > 0 else 3]):
            for s in np.linspace(2.0, 2.99, count):
                b = bone_point(s) + fwd * np.array([HD[1], -HD[0]]) * (
                    1 - 0.45 * (s - 2)
                )
                length = frac * np.interp(s, PRIM_BASE, prim_len) * (1 - 0.18 * (s - 2))
                length = length * (1 + rng.normal(0, 0.03))
                add_covert(
                    st,
                    rng,
                    b,
                    b + hand_dir(s) * length,
                    width - 0.55 * (s - 2),
                    slate(rng, b[1] + 3) if side > 0 else _set("cov_u"),
                    s,
                    side,
                    r + 1,
                    3 if r == 0 else 2,
                    6 if side > 0 else 4,
                )
    st.kind = "manus"
    # alula: three stiff dark feathers on the leading edge of the wrist
    for k, (length, back) in enumerate(((4.4, 0.35), (3.6, 0.7), (2.8, 1.05))):
        b = np.array([LE(21.2) - 0.15 - back * 0.5, 21.2])
        turn = HAND_BACK + 0.09 + 0.05 * k
        d = np.array([-math.sin(turn), math.cos(turn)])
        add_covert(st, rng, b, b + d * length, 1.05, _set("cov_d"), 2.7, 1, 4 + k, 4)

    st.kind = "scap"

    # scapulars: they close the joint between the back and the wing
    def shoulder_skin(xy):
        x, y = xy[..., 0], xy[..., 1]
        back, wing = body_top(x, y), wing_z(xy, 1)
        end = np.minimum(4.4, 0.88 * body_width(x))
        over = back + (wing - back) * smooth(0.35 * end, end, y)
        skin = np.where(back > -50, np.maximum(back, over), wing)
        return skin - 0.6 * smooth(
            8.8, 11.8, x
        )  # the front edge comes out of the mantle

    for r, (x0, x1, y0, y1, count, width) in enumerate(
        (
            (2.2, -4.6, 1.3, 7.2, 8, 2.6),
            (4.4, -1.6, 1.0, 7.8, 8, 2.5),
            (6.4, 1.2, 1.4, 8.0, 8, 2.4),
            (8.3, 3.8, 1.1, 7.8, 9, 2.2),
            (10.0, 6.2, 1.5, 7.4, 9, 2.0),
            (11.8, 8.4, 1.2, 6.6, 8, 1.9),
        )
    ):
        for f in np.linspace(0, 1, count):
            y = y0 + (0.82 * y1 - y0) * f + rng.normal(0, 0.12)
            end = x1 + (max(x1, TE(y) + 1.2) - x1) * smooth(3, 5, y)
            add_covert(
                st,
                rng,
                (min(x0, LE(y) - 0.3), y),
                (end + rng.normal(0, 0.45), y * 0.95),
                width,
                _set("scap"),
                0.10 + 0.25 * f,
                1,
                r + 1,
                3,
                6,
                shoulder_skin,
            )
    return st
