"""Body, bill, eyes, legs and feet of the peregrine."""

import math

import atlas  # noqa: F401  before anyone reads the tiles
import numpy as np
from common import curve, smooth, tile_uv
from quill import quill

_B = np.array(
    [
        # x,    zc,   half width, up, down
        [-12.0, 0.75, 1.0, 0.35, 1.05],
        [-9.5, 0.75, 2.1, 0.75, 1.75],
        [-6.5, 0.62, 2.7, 1.35, 2.3],
        [-3.5, 0.42, 3.3, 2.05, 2.9],
        [0.5, 0.15, 4.2, 3.0, 3.8],
        [4.5, 0.0, 5.0, 3.8, 4.8],
        [8.0, 0.0, 5.3, 4.15, 5.05],
        [10.8, 0.2, 4.95, 4.05, 4.65],
        [13.0, 0.65, 4.2, 3.7, 3.95],
        [15.0, 1.15, 3.4, 3.2, 3.2],
        [16.8, 1.5, 2.95, 2.8, 2.7],
        [18.2, 1.6, 2.75, 2.6, 2.45],
        [19.2, 1.5, 2.38, 2.28, 2.1],
        [19.9, 1.35, 1.78, 1.62, 1.5],
        [20.35, 1.22, 1.12, 1.0, 1.0],
        [20.65, 1.15, 0.45, 0.4, 0.45],
    ]
)
_body = curve(_B[:, 0], _B[:, 1:])
BODY_X = (_B[0, 0], _B[-1, 0])
_ux = np.linspace(*BODY_X, 400)
_ud = 1 + 1.7 * smooth(13, 17.5, _ux)
_uc = np.concatenate([[0], np.cumsum((_ud[1:] + _ud[:-1]) / 2)])
_uc /= _uc[-1]
EYE = (19.15, 1.40)  # x and angle on the head
EYE_R = 0.74  # with the ring of bare skin


def body_point(x, th):
    """Point of the skin; th = 0 at the back, +pi/2 at the left flank, pi at the belly."""
    p = _body(x)
    zc, w, up, dn = (p[..., i] for i in range(4))
    s, c = np.sin(th), np.cos(th)
    # The brow stands over the eye like a roof: it gives the falcon its look.
    a = np.abs(th)
    over = a - 1.07 - 0.07 * (x - 19.2)  # it slopes down towards the bill, sharp below
    f = 1 + 0.17 * np.exp(
        -(((x - 19.35) / 1.0) ** 2) - (over / np.where(over > 0, 0.09, 0.24)) ** 2
    )
    f = f - 0.07 * np.exp(
        -(((x - EYE[0] - 0.2) / 0.8) ** 2) - ((a - EYE[1] - 0.03) / 0.22) ** 2
    )
    f = f + 0.03 * np.exp(-(((x - 17.4) / 1.0) ** 2) - ((a - 1.9) / 0.35) ** 2)  # cheek
    return np.stack(
        [
            np.broadcast_to(x, s.shape) + 0 * s,
            w * s * f,
            zc + np.where(c > 0, up, dn) * c * f,
        ],
        -1,
    )


def body_u(x):
    return np.interp(x, _ux, _uc)


def body_x_of_u(u):
    return np.interp(u, _uc, _ux)


def body_width(x):
    return _body(x)[..., 1]


def body_girth(x):
    p = _body(x)
    return 2 * math.pi * (p[..., 1] + (p[..., 2] + p[..., 3]) / 2) / 2


def body_top(x, y):
    p = _body(x)
    k = np.clip(1 - (y / np.maximum(p[..., 1], 0.1)) ** 2, 0, 1)
    return np.where(k > 0, p[..., 0] + p[..., 2] * np.sqrt(k), -99)


def body_bottom(x, y):
    p = _body(x)
    k = np.clip(1 - (y / np.maximum(p[..., 1], 0.1)) ** 2, 0, 1)
    return np.where(k > 0, p[..., 0] - p[..., 3] * np.sqrt(k), 99)


NECK1, NECK2, HEAD, TAIL_X = 11.0, 13.6, 16.0, -6.5
JAW = (19.7, 0.0, 0.6)
FOOT = (0.6, 1.9, -2.1)
ANKLE = (-4.9, 1.05, -0.85)


def body_weights(x):
    x = np.asarray(x, float)
    t = 1 - smooth(TAIL_X - 2, TAIL_X + 3, x)
    n1 = smooth(NECK1 - 2.8, NECK1 + 2.2, x)
    n2 = smooth(NECK2 - 1.9, NECK2 + 1.9, x)
    h = smooth(HEAD - 1.7, HEAD + 1.5, x)
    return {
        "tail": t,
        "body": (1 - t) * (1 - n1),
        "neck1": n1 * (1 - n2),
        "neck2": n1 * n2 * (1 - h),
        "head": n1 * n2 * h,
    }


def add_body(m):
    x = np.concatenate(
        [
            np.linspace(BODY_X[0], 13, 30)[:-1],
            np.linspace(13, 17, 11)[:-1],
            np.linspace(17, BODY_X[1], 26),
        ]
    )
    # closer rings of points at the brow
    a = np.linspace(-math.pi, math.pi, 800)
    share = np.cumsum(1 + 1.6 * np.exp(-(((np.abs(a) - 1.12) / 0.2) ** 2)))
    th = np.interp(np.linspace(share[0], share[-1], 61), share, a)
    X, T = np.meshgrid(x, th, indexing="ij")
    uv = tile_uv("body", body_u(X), (T + math.pi) / (2 * math.pi))
    m.grid(body_point(X, T), uv, body_weights(X))


# ---- bill and eyes

_t = [0, 0.2, 0.45, 0.62, 0.72, 0.8, 0.9, 1]
# in the side view: the ridge, and the cutting edge with the tooth of the falcons behind the hook
RIDGE = curve(
    _t,
    [
        [20.10, 2.32],
        [20.80, 2.2],
        [21.60, 1.86],
        [22.08, 1.42],
        [22.30, 1.08],
        [22.43, 0.78],
        [22.51, 0.34],
        [22.45, -0.3],
    ],
)
EDGE = curve(
    _t,
    [
        [19.90, 0.82],
        [20.50, 0.70],
        [21.15, 0.60],
        [21.55, 0.52],
        [21.78, 0.30],
        [21.98, 0.50],
        [22.20, 0.22],
        [22.42, -0.32],
    ],
)
BILL_W = curve(_t, [0.98, 0.9, 0.68, 0.52, 0.43, 0.35, 0.22, 0.03])
LOW_T = curve([0, 0.5, 1], [[19.90, 0.80], [21.00, 0.62], [21.85, 0.5]])
LOW_B = curve(
    [0, 0.5, 0.85, 1], [[20.00, -0.35], [21.00, -0.12], [21.65, 0.12], [21.87, 0.42]]
)
LOW_W = curve([0, 0.5, 0.85, 1], [0.86, 0.6, 0.34, 0.1])


def add_bill(m):
    a = np.linspace(-math.pi / 2, math.pi / 2, 15)
    for name, up, low, width, bone, t in (
        ("bill_up", RIDGE, EDGE, BILL_W, "head", np.linspace(0, 1, 27)),
        ("bill_low", LOW_B, LOW_T, LOW_W, "jaw", np.linspace(0, 1, 9)),
    ):
        T, A = np.meshgrid(t, a, indexing="ij")
        c = np.cos(A)[..., None] ** 0.85
        side = low(T) + (up(T) - low(T)) * c
        y = width(T) * np.sin(A)
        p = np.stack([side[..., 0], y, side[..., 1]], -1)
        m.grid(p, tile_uv(name, T, A / math.pi + 0.5), {bone: 1.0}, flip=bone == "jaw")
        b = np.linspace(-1, 1, 3)
        T, B = np.meshgrid(t, b, indexing="ij")
        side = low(T)
        p = np.stack(
            [
                side[..., 0],
                width(T) * B * 0.96,
                side[..., 1] + (0.01 if bone == "head" else -0.01),
            ],
            -1,
        )
        m.grid(p, tile_uv("mouth", T, B / 2 + 0.5), {bone: 1.0}, flip=bone == "head")


def add_eyes(m):
    for side in (1, -1):
        at, e = np.array(EYE[1] * side), 1e-3
        c = body_point(np.array(EYE[0]), at)
        dx = body_point(np.array(EYE[0] + e), at) - c
        dt = body_point(np.array(EYE[0]), at + e) - c
        n = np.cross(dx, dt)
        n = n / np.linalg.norm(n) * (1 if n[1] * side > 0 else -1)
        n = n + [0.08, 0.5 * side, -0.10]  # it looks ahead, from under the brow
        n /= np.linalg.norm(n)
        ax = np.array([1.0, 0, -0.15])
        ax = ax - (ax @ n) * n
        ax /= np.linalg.norm(ax)
        ay = np.cross(n, ax) * side  # up on both sides
        # a big round eye, a thin ring of bare skin, then down into the head
        r = np.array([0, 0.18, 0.36, 0.54, 0.68, 0.76, 0.80, 0.88, 0.94, 1.0])
        h = np.array([0.27, 0.262, 0.235, 0.185, 0.12, 0.06, 0.085, 0.085, 0.03, -0.12])
        a = np.linspace(0, 2 * math.pi, 23)
        R, A = np.meshgrid(r, a, indexing="ij")
        x, y = R * np.cos(A), R * np.sin(A)
        # the ring is longer towards the bill
        far = 1 + 0.22 * smooth(0.78, 1, R) * np.clip(np.cos(A + 0.3), 0, 1) ** 2
        p = c + EYE_R * (x * far)[..., None] * ax + EYE_R * y[..., None] * ay
        p = p + h[:, None, None] * n
        uv = tile_uv("eye", 0.5 + 0.5 * x, 0.5 + 0.5 * y)
        m.grid(p, uv, {"head": 1.0}, flip=side < 0)


# ---- legs and feet


def _tube(m, line, radius, uv, weights, side, seg=8):
    """A tube round the points `line` (n, 3), drawn for the left side and mirrored."""
    line = np.asarray(line, float)
    d = np.gradient(line, axis=0)
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    y = np.cross([0, 0, 1.0], d)
    y /= np.linalg.norm(y, axis=1, keepdims=True)
    z = np.cross(d, y)
    a = np.linspace(0, 2 * math.pi, seg + 1)
    r = np.broadcast_to(np.asarray(radius, float).T, (2, len(line))).T
    p = (
        line[:, None]
        + (r[:, :1] * np.cos(a))[..., None] * y[:, None]
        + (r[:, 1:] * np.sin(a))[..., None] * z[:, None]
    )
    name, u0, u1 = uv
    T, A = np.meshgrid(np.linspace(u0, u1, len(line)), a / (2 * math.pi), indexing="ij")
    m.grid(p * [1, side, 1], tile_uv(name, T, A), weights, flip=side < 0)


# angle from straight back and length of the toes of the left foot in flight; the last is the hind
# toe, which goes the other way
TOES = ((-0.24, 3.1), (0.02, 4.3), (0.26, 3.3), (math.pi + 0.25, 1.9))


def _thigh_line(t):
    a, b = np.array(FOOT) + [2.2, 0.3, 0.35], np.array(FOOT) + [-4.3, -0.25, 0.22]
    return (
        a
        + t[..., None] * (b - a)
        - (0.2 * np.sin(math.pi * t))[..., None] * [0, 0, 1.0]
    )


def _thigh_radius(t):
    return (
        1.75 * np.sin(math.pi * (0.72 * t**0.7)) ** 0.8 * (1 - 0.66 * smooth(0.3, 1, t))
    )


def add_feet(m):
    """Yellow legs folded back under the tail, soles up, with the thighs in their trousers."""
    rng = np.random.default_rng(5)
    hip, ankle = np.array(FOOT), np.array(ANKLE)
    up = np.array([0, 0, 1.0])
    for side, sfx in ((1, "l"), (-1, "r")):
        foot, web = {f"foot_{sfx}": 1.0}, {f"web_{sfx}": 1.0}
        t = np.linspace(0.3, 1, 7)
        line = (
            hip
            + t[:, None] * (ankle - hip)
            + up * (0.15 * np.sin(math.pi * t))[:, None]
        )
        r = 0.34 + 0.09 * smooth(0.85, 1, t)
        _tube(m, line, np.stack([r * 0.92, r], -1), ("leg", 0, 1), foot, side)

        # The thigh: a drop of feathers half sunk in the belly, ending in a loose fringe.
        t = np.linspace(0, 1, 10)
        r = np.maximum(_thigh_radius(t), 0.02) * np.where(t > 0.99, 0.6, 1)
        k = smooth(0, 0.35, t)[:, None]
        weights = {f"foot_{sfx}": k, "body": 1 - k}
        _tube(
            m,
            _thigh_line(t),
            np.stack([r * 0.85, r], -1),
            ("thigh0", 0, 1),
            weights,
            side,
            14,
        )
        for row, (t0, t1, count) in enumerate(((0.62, 1.10, 9), (0.42, 0.86, 10))):
            for turn in 2 * math.pi * (np.arange(count) + 0.5 * row) / count:
                q, T, V = quill((0, 0), (-1, 0), 1.0, 3, 4, lead=0.5, depth=0.3)
                s = t0 + (t1 + rng.normal(0, 0.03) - t0) * -q[..., 0]
                w = turn + q[..., 1] * 1.25
                r = _thigh_radius(np.minimum(s, 1.0)) + 0.03 + 0.05 * T - 0.03 * V**2
                p = _thigh_line(s) + np.stack(
                    [0 * s, 0.85 * r * np.cos(w), r * np.sin(w)], -1
                )
                uv = tile_uv(f"vent{rng.integers(2)}", T, V * 0.5 + 0.5)
                m.grid(p * [1, side, 1], uv, foot, flip=side > 0)

        for turn, length in TOES:
            d = np.array([-math.cos(turn), math.sin(turn), 0.0])
            t = np.linspace(0, 1, 9)
            pads = 1 + 0.15 * np.cos(2 * math.pi * (3 if length > 3 else 2) * t + 0.4)
            line = ankle + (t * length)[:, None] * d
            line = line + up * (0.55 * t - 0.2 * np.sin(math.pi * t))[:, None]
            r = 0.255 * pads * (1 - 0.25 * t)
            _tube(m, line, np.stack([r, r * 0.95], -1), ("toe", 0, 0.7), web, side, 7)
            # the talon curls towards the sole
            q = np.linspace(0, 1, 6)
            size = 1.2 if length < 3 else 0.95
            bend = 1.7 * q
            claw = line[-1] - 0.05 * d
            claw = claw + size * 0.72 * (
                np.sin(bend)[:, None] * d + (1 - np.cos(bend))[:, None] * up
            )
            r = 0.165 * size * (1 - q) ** 0.75 + 0.008
            _tube(m, claw, np.stack([r * 0.85, r], -1), ("toe", 0.76, 1), web, side, 6)
