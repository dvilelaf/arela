"""Body, hooked bill, eyes and webbed feet of the gull."""

import math

import numpy as np
from common import curve, smooth, tile_uv

_B = np.array(
    [
        # x,    zc,  half width, up, down
        [-19.5, 1.2, 1.5, 0.60, 0.8],
        [-16.5, 1.1, 2.9, 1.40, 1.9],
        [-13.0, 0.8, 4.2, 2.60, 3.4],
        [-8.0, 0.4, 5.6, 4.10, 5.2],
        [-2.0, 0.1, 6.6, 5.20, 6.5],
        [4.0, 0.0, 7.0, 5.70, 7.1],
        [8.5, 0.1, 6.5, 5.45, 6.7],
        [12.0, 0.5, 5.3, 4.75, 5.5],
        [14.5, 0.9, 4.35, 4.20, 4.5],
        [16.5, 1.2, 3.85, 3.95, 3.9],
        [18.5, 1.4, 3.58, 3.85, 3.5],
        [20.3, 1.42, 3.22, 3.70, 3.25],
        [21.8, 1.3, 2.68, 3.28, 2.85],
        [23.0, 1.15, 2.08, 2.55, 2.38],
        [23.9, 1.03, 1.55, 1.80, 1.88],
        [24.6, 0.95, 1.12, 1.22, 1.45],
        [25.3, 0.9, 0.80, 0.92, 1.10],
    ]
)
_body = curve(_B[:, 0], _B[:, 1:])
BODY_X = (_B[0, 0], _B[-1, 0])
_ux = np.linspace(*BODY_X, 400)
_ud = 1 + 2.4 * smooth(14, 19, _ux)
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


def _edge(x, y, sign):
    p = _body(x)
    k = np.clip(1 - (y / np.maximum(p[..., 1], 0.1)) ** 2, 0, 1)
    reach = p[..., 2] if sign > 0 else p[..., 3]
    return np.where(k > 0, p[..., 0] + sign * reach * np.sqrt(k), -99 * sign)


def body_top(x, y):
    return _edge(x, y, 1)


def body_bottom(x, y):
    return _edge(x, y, -1)


NECK1, NECK2, HEAD, TAIL_X = 8.5, 12.5, 17.0, -14.0
JAW = (23.2, 0.0, 0.5)


def body_weights(x):
    x = np.asarray(x, float)
    t = 1 - smooth(TAIL_X - 3, TAIL_X + 4, x)
    n1 = smooth(NECK1 - 4.5, NECK1 + 3.0, x)
    n2 = smooth(NECK2 - 2.8, NECK2 + 2.8, x)
    h = smooth(HEAD - 2.6, HEAD + 2.2, x)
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
    m.grid(body_point(X, T), uv, body_weights(X), flip=True)


# ---- bill and eyes

BILL = (24.1, 5.9)  # base and length
_mouth = curve(
    [0, 0.3, 0.6, 0.8, 0.92, 1], [0.78, 0.76, 0.66, 0.52, 0.36, 0.14]
)  # height of the line of the mouth
_half = curve([0, 0.3, 0.6, 0.8, 0.93, 1], [0.86, 0.70, 0.55, 0.43, 0.27, 0.09])
_up = curve(
    [0, 0.25, 0.5, 0.7, 0.85, 0.95, 1], [1.16, 1.0, 0.93, 0.87, 0.70, 0.40, 0.10]
)
_down = curve(
    [0, 0.25, 0.45, 0.62, 0.72, 0.85, 0.94, 1],
    [1.0, 0.86, 0.82, 0.92, 0.84, 0.46, 0.1, 0.02],
)


def add_bill(m):
    t = np.linspace(0, 1, 23)
    for name, reach, sign, bone in (
        ("bill_up", _up(t), 1, "head"),
        ("bill_low", _down(t), -1, "jaw"),
    ):
        long = BILL[1] * (1 if sign > 0 else 0.94)
        x, mid = BILL[0] + long * t, _mouth(t * (1 if sign > 0 else 0.94))
        a = np.linspace(-math.pi / 2, math.pi / 2, 13)
        A = np.repeat(a[None], len(t), 0)
        y = _half(t)[:, None] * np.sin(A) * (0.93 if sign < 0 else 1)
        z = mid[:, None] + sign * reach[:, None] * np.cos(A) ** 0.8
        p = np.stack([np.repeat(x[:, None], len(a), 1), y, z], -1)
        uv = tile_uv(name, np.repeat(t[:, None], len(a), 1), (A / math.pi) + 0.5)
        m.grid(p, uv, {bone: 1.0}, flip=sign > 0)
        # inside of the mouth
        b = np.linspace(-1, 1, 3)
        p = np.stack(
            [
                np.repeat(x[:, None], 3, 1),
                _half(t)[:, None] * b * 0.92,
                np.repeat(mid[:, None], 3, 1) + sign * 0.02,
            ],
            -1,
        )
        uv = tile_uv(
            "mouth",
            np.repeat(t[:, None], 3, 1),
            np.repeat((b[None] + 1) / 2, len(t), 0),
        )
        m.grid(p, uv, {bone: 1.0}, flip=sign < 0)


EYE = (20.75, 1.20)  # x and angle on the head
EYE_R = 0.60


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
        ay = ay if ay[2] > 0 else -ay
        r = np.array([0, 0.2, 0.4, 0.6, 0.72, 0.80, 0.90, 1.0])
        # an eyeball in the middle, a thin raised ring of skin, then down into the head
        h = np.array([0.17, 0.165, 0.15, 0.115, 0.09, 0.11, 0.05, -0.10])
        a = np.linspace(0, 2 * math.pi, 25)
        R, A = np.meshgrid(r, a, indexing="ij")
        p = (
            c
            + EYE_R * (R * np.cos(A))[..., None] * ax
            + 0.92 * EYE_R * (R * np.sin(A))[..., None] * ay
            + h[:, None, None] * n
        )
        uv = tile_uv("eye", 0.5 + 0.5 * R * np.cos(A), 0.5 + 0.5 * R * np.sin(A))
        m.grid(p, uv, {"head": 1.0}, flip=side < 0)


# ---- feet

FOOT = (-5.2, 2.5, -3.6)
ANKLE = (-14.6, 2.2, -2.5)


def add_feet(m):
    """Yellow legs folded back against the undertail coverts: three toes with their web."""

    def under(x, y):  # just below the plumage of the tail
        return np.minimum(body_bottom(x, y), 0.30 - 0.0010 * (x - TAIL_X) ** 2) - 0.25

    for side, bone, web in ((1, "foot_l", "web_l"), (-1, "foot_r", "web_r")):
        # leg: the feathered thigh, half sunk in the belly, the joint and the bare tarsus
        t = np.linspace(0, 1, 15)
        a = np.linspace(0, 2 * math.pi, 11)
        cx = -4.6 + (ANKLE[0] + 4.6) * t
        cy = 2.5 - 0.3 * t
        thigh = under(cx, cy) + 1.2
        cz = thigh + (ANKLE[2] - 0.1 - thigh) * smooth(0.15, 0.6, t)
        # the heel stands back from the line of the leg: it is never a straight post
        cz = (
            cz + 0.75 * np.sin(math.pi * np.interp(t, [0, 0.36, 1], [0, 0.5, 1])) ** 1.5
        )
        r = (
            0.42
            + 0.85 * (1 - smooth(0.02, 0.34, t))
            + 0.09 * np.exp(-(((t - 0.36) / 0.05) ** 2))
        )
        r = r - 0.12 * smooth(0.95, 1, t)
        T, A = np.meshgrid(t, a, indexing="ij")
        thin = 1 - 0.28 * smooth(0.36, 0.5, t)  # the tarsus is flat at the sides
        p = np.stack(
            [
                np.repeat(cx[:, None], len(a), 1),
                cy[:, None] + (r * thin)[:, None] * np.cos(A),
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
        # web with three toes as ridges, each with its claw. It is flat, for the bird to stand on it.
        t = np.linspace(0, 1, 9)
        v = np.linspace(-1, 1, 17)
        T, V = np.meshgrid(t, v, indexing="ij")
        toe = np.cos(V * math.pi) ** 6  # 1 on each toe
        ln = 5.4 + 1.0 * toe - 0.6 * V**2 - 0.25 * V
        ang = (
            V * (0.38 if side > 0 else 0.34) + 0.03 * side
        )  # no foot is the other mirrored
        out = T * ln * np.cos(ang)
        x = ANKLE[0] + 0.25 - out
        y = 2.2 + T * ln * np.sin(ang) + V * 0.22
        # Relaxed: the toes arch from the ankle to the claws and the web hangs between them. When the
        # bird stands, up is -z here.
        z = ANKLE[2] + 0.25 * out
        z = z + np.sin(math.pi * T**0.8) * (0.16 * (1 - toe) - 0.30 * toe)
        thick = 0.05 + toe * (0.24 - 0.14 * T)
        for sign, fl in ((1, False), (-1, True)):
            p = np.stack([x, y * side, z + sign * thick], -1)
            m.grid(
                p, tile_uv("foot", T, V * 0.5 + 0.5), {web: 1.0}, flip=fl == (side > 0)
            )
        # hind toe, small and high
        t = np.linspace(0, 1, 5)
        a = np.linspace(0, 2 * math.pi, 7)
        T, A = np.meshgrid(t, a, indexing="ij")
        r = 0.17 * (1 - T**3)
        p = np.stack(
            [
                ANKLE[0] + 0.9 - 0.5 * T + r * np.cos(A),
                2.1 - 0.35 * T + r * np.sin(A),
                ANKLE[2] + 0.2 + 1.0 * T,
            ],
            -1,
        )
        m.grid(
            p * [1, side, 1],
            tile_uv("leg", 0.6 + 0.35 * T, A / (2 * math.pi)),
            {bone: 1.0},
            flip=side < 0,
        )
