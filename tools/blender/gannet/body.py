"""Body, bill, eyes and feet of the gannet."""

import math

import numpy as np
from common import curve, smooth, tile_uv

_B = np.array(
    [
        # x,    zc,   half width, up, down
        [-31.0, 1.0, 1.2, 0.55, 0.6],
        [-27.0, 0.9, 2.5, 1.35, 1.6],
        [-22.0, 0.6, 3.7, 2.4, 2.9],
        [-16.0, 0.3, 5.0, 3.6, 4.3],
        [-9.0, 0.1, 6.4, 4.9, 5.9],
        [-1.0, 0.0, 7.3, 5.9, 7.0],
        [6.0, 0.0, 7.4, 6.2, 7.2],
        [11.0, 0.2, 6.8, 5.9, 6.6],
        [15.5, 0.6, 5.7, 5.1, 5.6],
        [19.5, 1.0, 4.7, 4.35, 4.7],
        [23.5, 1.4, 4.05, 3.95, 4.1],
        [27.0, 1.7, 3.8, 3.9, 3.85],
        [30.0, 1.85, 3.75, 3.95, 3.8],
        [32.5, 1.8, 3.5, 3.75, 3.6],
        [35.0, 1.55, 2.9, 3.1, 3.1],
        [37.0, 1.2, 2.08, 1.95, 2.35],
        [38.6, 0.95, 1.45, 1.35, 1.75],
    ]
)
_body = curve(_B[:, 0], _B[:, 1:])
BODY_X = (_B[0, 0], _B[-1, 0])
_ux = np.linspace(*BODY_X, 400)
_ud = 1 + 2.4 * smooth(24, 31, _ux)
_uc = np.concatenate([[0], np.cumsum((_ud[1:] + _ud[:-1]) / 2)])
_uc /= _uc[-1]


def body_point(x, th):
    """Point of the skin; th = 0 at the back, +pi/2 at the left flank, pi at the belly."""
    p = _body(x)
    zc, w, up, dn = (p[..., i] for i in range(4))
    s, c = np.sin(th), np.cos(th)
    return np.stack(
        [np.broadcast_to(x, s.shape) + 0 * s, w * s, zc + np.where(c > 0, up, dn) * c],
        -1,
    )


def body_u(x):
    return np.interp(x, _ux, _uc)


def body_x_of_u(u):
    return np.interp(u, _uc, _ux)


def body_width(x):
    return _body(x)[..., 1]


def body_top(x, y):
    p = _body(x)
    k = np.clip(1 - (y / np.maximum(p[..., 1], 0.1)) ** 2, 0, 1)
    return np.where(k > 0, p[..., 0] + p[..., 2] * np.sqrt(k), -99)


def body_bottom(x, y):
    p = _body(x)
    k = np.clip(1 - (y / np.maximum(p[..., 1], 0.1)) ** 2, 0, 1)
    return np.where(k > 0, p[..., 0] - p[..., 3] * np.sqrt(k), 99)


NECK1, NECK2, HEAD, TAIL_X = 16.5, 23.0, 29.0, -23.0
JAW = (34.6, 0.0, 0.2)


def body_weights(x):
    x = np.asarray(x, float)
    t = 1 - smooth(TAIL_X - 4, TAIL_X + 5, x)
    n1 = smooth(NECK1 - 5.5, NECK1 + 4.5, x)
    n2 = smooth(NECK2 - 3.6, NECK2 + 3.6, x)
    h = smooth(HEAD - 3.2, HEAD + 2.8, x)
    return {
        "tail": t,
        "body": (1 - t) * (1 - n1),
        "neck1": n1 * (1 - n2),
        "neck2": n1 * n2 * (1 - h),
        "head": n1 * n2 * h,
    }


def add_body(m):
    u = np.concatenate([np.linspace(0, 0.52, 40)[:-1], np.linspace(0.52, 1, 42)])
    x = body_x_of_u(u)
    th = np.linspace(-math.pi, math.pi, 45)
    X, T = np.meshgrid(x, th, indexing="ij")
    uv = tile_uv(
        "body", np.repeat(u[:, None], len(th), 1), (T + math.pi) / (2 * math.pi)
    )
    m.grid(body_point(X, T), uv, body_weights(X))


# ---- bill and eyes


def add_bill(m):
    t = np.linspace(0, 1, 15) ** 0.9
    x = 36.0 + 11.5 * t
    mid = 0.75 - 0.35 * t - 0.30 * smooth(0.6, 1.1, t)  # line of the mouth
    half = 1.92 * (1 - t) ** 0.90 + 0.09
    up = 2.30 * (1 - t) ** 0.86 + 0.10
    dn = 2.02 * (1 - t) ** 1.0 + 0.06
    for name, h, sign, bone in (
        ("bill_up", up, 1, "head"),
        ("bill_low", dn, -1, "jaw"),
    ):
        a = np.linspace(-math.pi / 2, math.pi / 2, 13)
        A = np.repeat(a[None], len(t), 0)
        y = half[:, None] * np.sin(A) * (0.94 if sign < 0 else 1)
        z = mid[:, None] + sign * h[:, None] * np.cos(A) ** 0.85
        p = np.stack(
            [
                np.repeat(x[:, None], len(a), 1)
                - (0.25 * t[:, None] if sign < 0 else 0),
                y,
                z,
            ],
            -1,
        )
        uv = tile_uv(name, np.repeat(t[:, None], len(a), 1), (A / math.pi) + 0.5)
        m.grid(p, uv, {bone: 1.0}, flip=sign < 0)
        # inside of the mouth
        b = np.linspace(-1, 1, 3)
        p = np.stack(
            [
                np.repeat(x[:, None], 3, 1),
                half[:, None] * b * 0.97,
                np.repeat(mid[:, None], 3, 1) + sign * 0.02,
            ],
            -1,
        )
        uv = tile_uv(
            "mouth",
            np.repeat(t[:, None], 3, 1),
            np.repeat((b[None] + 1) / 2, len(t), 0),
        )
        m.grid(p, uv, {bone: 1.0}, flip=sign > 0)


EYE = (35.2, 1.36)  # x and angle on the head
EYE_R = 0.62


def add_eyes(m):
    for side in (1, -1):
        c = body_point(np.array(EYE[0]), np.array(EYE[1] * side))
        e = 1e-3
        dx = body_point(np.array(EYE[0] + e), np.array(EYE[1] * side)) - c
        dt = body_point(np.array(EYE[0]), np.array((EYE[1] + e) * side)) - c
        n = np.cross(dx, dt)
        n /= np.linalg.norm(n)
        if n[1] * side < 0:
            n = -n
        ax = dx / np.linalg.norm(dx)
        ay = np.cross(n, ax)
        r = np.array([0, 0.2, 0.4, 0.6, 0.70, 0.80, 0.90, 1.0])
        # an eyeball in the middle, a raised ring of skin, then down into the head
        h = np.array([0.24, 0.235, 0.215, 0.18, 0.15, 0.14, 0.06, -0.08])
        a = np.linspace(0, 2 * math.pi, 21)
        R, A = np.meshgrid(r, a, indexing="ij")
        p = (
            c
            + EYE_R * (R * np.cos(A))[..., None] * ax
            + EYE_R * (R * np.sin(A))[..., None] * ay
            + h[:, None, None] * n
        )
        uv = tile_uv("eye", 0.5 + 0.5 * R * np.cos(A), 0.5 + 0.5 * R * np.sin(A))
        m.grid(p, uv, {"head": 1.0})


# ---- feet

FOOT = (-10.5, 2.3, -4.2)
ANKLE = (-20.2, 2.0, -2.9)


def add_feet(m):
    """Webbed feet folded back flat against the undertail coverts."""

    def under(x, y):  # just below the plumage of the tail
        return np.minimum(body_bottom(x, y), 0.30 - 0.0006 * (x + 23.5) ** 2) - 0.2

    for side, bone, web in ((1, "foot_l", "web_l"), (-1, "foot_r", "web_r")):
        # leg, half sunk in the belly feathers
        t = np.linspace(0, 1, 8)
        a = np.linspace(0, 2 * math.pi, 9)
        cx, cy = -10.0 - 10.2 * t, 2.3 - 0.3 * t
        cz = under(cx, cy) + 0.42 + 0.5 * (1 - smooth(0, 0.4, t))
        r = 0.85 - 0.33 * smooth(0, 0.5, t)
        T, A = np.meshgrid(t, a, indexing="ij")
        p = np.stack(
            [
                np.repeat(cx[:, None], 9, 1),
                cy[:, None] + r[:, None] * np.cos(A),
                cz[:, None] + r[:, None] * np.sin(A),
            ],
            -1,
        )
        m.grid(
            p * [1, side, 1],
            tile_uv("leg", T, A / (2 * math.pi)),
            {bone: 1.0},
            flip=side > 0,
        )
        # web with four toes as ridges
        t = np.linspace(0, 1, 8)
        v = np.linspace(-1, 1, 13)
        T, V = np.meshgrid(t, v, indexing="ij")
        toe = np.cos(V * 3 * math.pi / 2 + math.pi / 2) ** 2  # 1 on each toe
        ln = 5.6 + 1.2 * toe - 1.0 * V
        ang = V * 0.20
        x = -19.8 - T * ln * np.cos(ang)
        y = 2.0 + T * ln * np.sin(ang) + V * 0.35
        top = under(x, y) + 0.12 * toe * (1 - 0.6 * T)
        for off, fl in ((0.0, False), (-0.10 - 0.26 * toe * (1 - 0.6 * T), True)):
            p = np.stack([x, y * side, top + off], -1)
            m.grid(
                p, tile_uv("foot", T, V * 0.5 + 0.5), {web: 1.0}, flip=fl == (side > 0)
            )
