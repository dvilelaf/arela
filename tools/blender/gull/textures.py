"""Paints the atlas of the yellow-legged gull with the brushes of the gannet's textures.py.

Images are arrays with row 0 at the bottom, like UV space. Colours are sRGB 0..1, and LIGHT brings
them at the end to those of the game, where the purest white is 0.4 of the light.
"""

import itertools
import math

import numpy as np
from body import EYE, EYE_R, body_point, body_x_of_u
from common import TILES, smooth
from gannet_module import gannet

_gannet = gannet("textures")
Atlas, blur, feather = _gannet.Atlas, _gannet.blur, _gannet.feather
lerp, noise, scales = _gannet.lerp, _gannet.noise, _gannet.scales

WHITE = np.array([0.900, 0.900, 0.892])
GREY = np.array([0.525, 0.540, 0.560])  # ash, hardly blue
PALE = np.array([0.700, 0.708, 0.715])  # underside of the flight feathers
BLACK = np.array([0.222, 0.216, 0.220])
LIGHT = 0.5
YELLOW = np.array([0.93, 0.665, 0.13])
HORN = np.array([0.93, 0.84, 0.52])  # tip of the bill
RED = np.array([0.80, 0.13, 0.05])
LEG = np.array([0.88, 0.63, 0.14])
IRIS = np.array([0.86, 0.80, 0.52])

# Primaries P5 to P10, by their number from the wrist (4..9). black: where it begins on the outer and
# on the inner vane; tip: where the white tip begins; mirror: its middle, half length and the vanes
# it takes (0 the whole feather, 1 only the inner one).
PRIMARIES = {
    4: {"black": (0.845, 0.885), "tip": 0.962, "mirror": None},
    5: {"black": (0.73, 0.80), "tip": 0.970, "mirror": None},
    6: {"black": (0.60, 0.71), "tip": 0.976, "mirror": None},
    7: {"black": (0.47, 0.61), "tip": 0.981, "mirror": None},
    8: {"black": (0.36, 0.52), "tip": 0.984, "mirror": (0.880, 0.026, 1)},
    9: {"black": (0.24, 0.45), "tip": 0.988, "mirror": (0.880, 0.046, 0)},
}


def grid(name):
    _, _, w, h = TILES[name]
    a, b = np.meshgrid(np.linspace(0, 1, w), np.linspace(-1, 1, h))
    return a, b, noise(np.random.default_rng(sum(map(ord, name))), (h, w), (5, 60))


def primary(name, i, base, dark, white):
    """Colour of one of the outer primaries, its passages drawn out along the barbs."""
    a, b, n = grid(name)
    at = a - 0.030 * np.abs(b) + 0.006 * n  # barbs slant towards the tip
    p = PRIMARIES[i]
    begin = np.interp(b, [-1, -0.1, 0.1, 1], [p["black"][1]] * 2 + [p["black"][0]] * 2)
    col = lerp(base, dark, smooth(begin - 0.022, begin + 0.022, at))
    if i < 7:  # a paler tongue before the black
        pale = np.exp(-(((at - begin + 0.045) / 0.028) ** 2)) * smooth(0.15, -0.3, b)
        col = lerp(col, white, 0.65 * pale)
    if p["mirror"]:
        mid, half, inner = p["mirror"]
        spot = 1 - smooth(half - 0.008, half + 0.008, np.abs(at - mid + 0.012 * b))
        col = lerp(col, white, spot * (smooth(0.12, -0.06, b) if inner else 1))
    round_tip = a + 0.020 * b * b
    return lerp(
        col, white, smooth(p["tip"] - 0.006, p["tip"] + 0.006, round_tip + 0.002 * n)
    )


def tipped(name, base, white, begin, soft=0.02):
    """A grey feather with a white end that follows its round tip."""
    a, b, n = grid(name)
    return lerp(
        base, white, smooth(begin - soft, begin + soft, a + 0.05 * b * b + 0.010 * n)
    )


def body_feathers(rng, X, across, size):
    """Overlapping feathers: their height, a tone for each, and the place of the middle of each one,
    along and across, which decides its colour: so no passage of colour is ever a straight cut."""
    height, tone, middle = scales(rng, X, across, size)
    # the height is a - 0.3 b^2 along the feather: the middle is where that is about 0.4
    return height, tone, X + (height - 0.4) * size, middle


def paint_body(rng, at):
    _, _, w, h = TILES["body"]
    u, v = (np.arange(w) - 2.5) / (w - 6), (np.arange(h) - 2.5) / (h - 6)
    x = body_x_of_u(np.clip(u, 0, 1))
    X, T = np.meshgrid(x, (np.clip(v, 0, 1) * 2 - 1) * math.pi)
    p = body_point(X, T)
    y, z = p[..., 1], p[..., 2]
    r = np.hypot(y, z - 1)
    n_big, n_mid = noise(rng, (h, w), (8, 14)), noise(rng, (h, w), (30, 60))
    f_head = smooth(10.5, 15, X)
    up = np.cos(T)

    round_ = np.maximum(r, 2) * 0.9
    big, tone, middle, beside = body_feathers(rng, X, T * round_, 2.2)
    small, _, _ = scales(rng, X, T * 3.4, 0.75)
    fine = blur(noise(rng, (h, w), (500, 130)), 1.0)
    down = blur(noise(rng, (h, w), (340, 60)), 0.7) * (
        0.5 + 0.5 * noise(rng, (h, w), (40, 40))
    )
    height = blur(big, 3) * 3.0 * (1 - f_head) + blur(small, 2.0) * 0.9 * f_head
    height = height + fine * 1.0 + down * 0.9 + 0.35 * n_mid * (1 - f_head)
    col = (
        np.broadcast_to(WHITE, (h, w, 3))
        * (
            1
            + 0.018 * blur(tone, 4) * (1 - f_head)
            + 0.022 * fine
            + 0.035 * blur(big - 0.6, 2) * (1 - f_head)
            + 0.015 * blur(small - 0.6, 1.5) * f_head
        )[..., None]
    )

    # the mantle: from the foot of the neck to the rump, feather by feather
    side = np.abs(beside) / round_ + 0.06 * tone
    front = 11.7 - 2.2 * side**2 + 0.5 * n_big + 0.5 * tone
    rear = -9.6 + 0.5 * n_big + 0.6 * tone
    mantle = (
        smooth(front + 0.35, front - 0.35, middle)
        * smooth(rear - 0.2, rear + 0.2, middle)
        * smooth(1.30, 1.18, side)
    )
    grey = GREY * (1 + 0.03 * tone + 0.03 * fine + 0.05 * blur(big - 0.6, 2))[..., None]
    col = lerp(col, grey, blur(mantle, 1.2))

    # face: the gape, a red line from the bill to below the eye, and a soft shadow before the eye
    ex = EYE[0]
    ez = float(body_point(np.array(ex), np.array(EYE[1]))[2])

    def line(points, w0, w1, soft=0.05):
        out = np.zeros_like(X)
        for (ax, az), (bx, bz) in itertools.pairwise(points):
            t = np.clip(
                ((X - ax) * (bx - ax) + (z - az) * (bz - az))
                / ((bx - ax) ** 2 + (bz - az) ** 2),
                0,
                1,
            )
            d = np.hypot(X - ax - t * (bx - ax), z - az - t * (bz - az))
            share = (ax + t * (bx - ax) - points[0][0]) / (points[-1][0] - points[0][0])
            out = np.maximum(out, 1 - smooth(0, soft, d - (w0 + (w1 - w0) * share)))
        return out * (np.abs(T) < 2.6)

    gape = line([(25.3, 0.80), (24.5, 0.74), (23.7, 0.60), (23.0, 0.36)], 0.085, 0.012)
    eye = np.hypot(X - ex, z - ez)
    lore = np.exp(-(((X - ex - 0.7) / 0.6) ** 2) - ((z - ez + 0.1) / 0.35) ** 2)
    col = col * (1 - 0.07 * lore * (up > -0.5))[..., None]
    col = lerp(col, RED * [0.95, 1.3, 1.3], 0.95 * gape)
    col = lerp(
        col, np.array([0.86, 0.25, 0.08]), 1 - smooth(0, 0.06, eye - EYE_R * 0.72)
    )
    # skin of the bill, where the feathers end in points over its base
    edge = 25.05 + 0.15 * np.abs(np.sin(T)) + 0.08 * n_mid
    bare = smooth(edge - 0.10, edge + 0.10, X)
    col = lerp(col, YELLOW * [0.97, 1.0, 1.1], bare * (1 - gape))
    height = height * (1 - np.maximum(bare, gape)) - 0.8 * gape
    # the brow, a ridge that slopes to the bill and gives it its stern look, and the hollow under it
    slope = ez + 0.52 - 0.20 * (X - ex)
    brow = np.exp(-(((z - slope) / 0.20) ** 2)) - 0.8 * np.exp(
        -(((z - slope + 0.42) / 0.26) ** 2)
    )
    brow = brow * smooth(ex - 1.3, ex - 0.2, X) * (1 - smooth(ex + 0.9, ex + 2.0, X))
    brow = brow * (up > -0.2)
    height = height + 11 * brow
    col = col * (1 - 0.13 * np.clip(-brow, 0, 1) * (1 - bare))[..., None]
    rough = 0.74 - 0.05 * f_head - 0.26 * bare + 0.03 * fine
    at.put("body", col, height, rough)


def paint_bill(rng, at):
    for name, low in (("bill_up", False), ("bill_low", True)):
        a, b, _ = grid(name)
        h, w = a.shape
        ab = np.abs(b)  # 0 ridge, 1 edge of the mouth
        n, long = noise(rng, (h, w), (6, 24)), noise(rng, (h, w), (22, 5))
        col = (
            np.broadcast_to(YELLOW, (h, w, 3)) * (1 + 0.03 * n + 0.04 * long)[..., None]
        )
        # deeper towards the face, horn at the tip
        col = lerp(col, np.array([0.95, 0.62, 0.10]), 0.35 * (1 - smooth(0.0, 0.45, a)))
        col = lerp(col, HORN, 0.8 * smooth(0.80, 0.97, a + 0.03 * n))
        height = 0.15 * long
        if low:  # the red spot of the gonys
            d = np.hypot((a - 0.66 + 0.02 * n) / 0.155, (ab - 0.34) / 0.52)
            col = lerp(col, RED, 0.95 * (1 - smooth(0.70, 1.05, d + 0.08 * n)))
        else:
            d = np.hypot((a - 0.70) / 0.10, (ab - 1.0) / 0.16)
            col = lerp(col, RED, 0.55 * (1 - smooth(0.5, 1.05, d)))
            # the nostril, a slit
            g = np.hypot((a - 0.40) / 0.085, (ab - 0.60 - 0.25 * (a - 0.4)) / 0.050)
            hole = 1 - smooth(0.7, 1.05, g)
            col = lerp(col, np.array([0.10, 0.06, 0.03]), hole)
            height = height - 5 * hole
        col = lerp(col, np.array([0.45, 0.16, 0.05]), 0.8 * smooth(0.965, 0.99, ab))
        at.put(name, col, height, 0.36 + 0.04 * long)


def paint_rest(rng, at):
    _, _, w, h = TILES["eye"]
    x, y = np.meshgrid(
        np.linspace(-1, 1, w) * w / (w - 6), np.linspace(-1, 1, h) * h / (h - 6)
    )
    r, a = np.hypot(x, y), np.arctan2(y, x)
    speck = blur(rng.normal(0, 1, (h, w)), 1.1) * 3.2
    col = (
        np.broadcast_to(IRIS, (h, w, 3))
        * (
            1
            + 0.05 * np.sin(a * 31) * smooth(0.3, 0.5, r)
            - 0.10 * np.clip(speck, 0, 1)
            - 0.35 * smooth(0.60, 0.75, r)
            - 0.18 * smooth(0.1, 0.7, y)  # shadow of the brow
        )[..., None]
    )
    col = lerp(col, np.array([0.012, 0.010, 0.010]), 1 - smooth(0.31, 0.345, r))
    col = lerp(col, np.array([0.16, 0.05, 0.03]), smooth(0.72, 0.76, r))
    col = lerp(
        col,
        np.array([0.86, 0.25, 0.08]),
        smooth(0.80, 0.84, r + 0.012 * np.sin(a * 23)),
    )
    col = lerp(col, WHITE, smooth(0.93, 0.97, r))
    glint = 1 - smooth(0.035, 0.075, np.hypot(x - 0.16, y - 0.24))
    col = lerp(col, np.array([0.97, 0.98, 1.0]), 0.9 * glint)
    at.put("eye", col, 0 * r, np.where(r < 0.74, 0.10, 0.60))

    _, _, w, h = TILES["mouth"]
    at.put(
        "mouth",
        np.zeros((h, w, 3)) + [0.72, 0.24, 0.10],
        np.zeros((h, w)),
        np.zeros((h, w)) + 0.45,
    )

    a, b, _ = grid("foot")
    h, w = a.shape
    toe = np.cos(b * math.pi) ** 6
    n = noise(rng, (h, w), (10, 40))
    ring = np.sin(a * w * 0.30) * toe
    veins = np.sin((a * 30 + np.abs(np.sin(b * math.pi)) * 6) * 1.0)
    col = (
        np.broadcast_to(LEG, (h, w, 3))
        * (1 + 0.05 * n + 0.02 * veins * (1 - toe))[..., None]
    )
    col = lerp(col, LEG * [0.97, 0.90, 0.75], 0.45 * (1 - toe))  # the web, thinner
    col = lerp(col, LEG * 0.72, 0.30 * np.clip(-ring, 0, 1))
    col = lerp(
        col,
        np.array([0.09, 0.08, 0.08]),
        smooth(0.90, 0.94, a) * smooth(0.35, 0.7, toe),
    )
    at.put("foot", col, 2.5 * toe + 0.6 * n + 0.7 * ring + 0.3 * veins, 0.50 + 0.06 * n)

    a, b, _ = grid("leg")
    h, w = a.shape
    n = noise(rng, (h, w), (12, 40))
    scutes = np.abs(np.sin(a * w * 0.17 + 0.4 * np.sin(b * 6))) ** 0.5
    col = np.broadcast_to(LEG, (h, w, 3)) * (0.88 + 0.12 * scutes + 0.05 * n)[..., None]
    thigh = 1 - smooth(0.27, 0.31, a + 0.025 * noise(rng, (h, w), (30, 6)))
    col = lerp(col, WHITE, thigh)
    at.put(
        "leg", col, 1.6 * scutes * (1 - thigh) + 0.8 * n, 0.52 + 0.05 * n + 0.2 * thigh
    )

    # skin of the arm: small feathers, grey above; the leading edge and below are white
    _, _, w, h = TILES["arm"]
    a, b = np.meshgrid(np.linspace(1.5, 41, w), np.linspace(-1, 1, h))
    hgt, tone, _ = scales(rng, 12 - np.abs(b) * 11, a, 1.3)
    col = np.broadcast_to(WHITE, (h, w, 3)) * (1 + 0.012 * tone)[..., None]
    grey = smooth(0.07, 0.13, b + 0.03 * tone + 0.02 * noise(rng, (h, w), (6, 60)))
    col = lerp(col, GREY * (1 + 0.025 * tone)[..., None], grey)
    at.put("arm", col, blur(hgt, 3) * 1.6, 0.72 + 0 * a)


def paint(seed=11):
    rng = np.random.default_rng(seed)
    at = Atlas()
    paint_body(rng, at)
    paint_bill(rng, at)
    paint_rest(rng, at)

    def f(name, col, shaft, **kw):
        at.put(name, *feather(rng, name, col, col * 1.02, shaft, **kw))

    def dull(col):  # the black feathers do not shine
        return 0.62 + 0.28 * smooth(0.42, 0.28, col.max(-1))

    for i in range(4, 10):
        # the grey of the hand darkens a little outwards
        col = primary(f"prim_top{i}", i, GREY * (0.99 - 0.012 * (i - 4)), BLACK, WHITE)
        f(
            f"prim_top{i}",
            col,
            np.array([0.25, 0.24, 0.24]),
            rough=dull(col),
            relief=0.55,
            shade=0.10,
        )
        col = primary(
            f"prim_und{i}",
            i,
            PALE * (1 - 0.02 * (i - 4)),
            BLACK * 1.35,
            WHITE * 0.96,
        )
        f(
            f"prim_und{i}",
            col,
            np.array([0.72, 0.70, 0.66]),
            rough=dull(col),
            relief=0.55,
            shade=0.08,
        )
    for i in range(2):
        f(
            f"prim_in{i}",
            tipped(f"prim_in{i}", GREY * (1.0 + 0.02 * i), WHITE, 0.905 - 0.02 * i),
            GREY * 0.8,
            rough=0.60,
            shade=0.08,
            relief=0.55,
        )
        f(
            f"sec_top{i}",
            tipped(f"sec_top{i}", GREY * (1.0 + 0.02 * i), WHITE, 0.845 - 0.012 * i),
            GREY * 0.86,
            rough=0.66,
            shade=0.05,
            relief=0.5,
        )
    f(
        "prim_in_und",
        tipped("prim_in_und", PALE * 1.04, WHITE, 0.90, 0.04),
        np.array([0.80, 0.79, 0.76]),
        rough=0.60,
        shade=0.07,
    )
    f(
        "sec_und",
        tipped("sec_und", PALE * 1.06, WHITE, 0.82, 0.05),
        np.array([0.80, 0.79, 0.77]),
        rough=0.66,
        shade=0.05,
    )
    f(
        "tert",
        tipped("tert", GREY, WHITE, 0.865, 0.012),
        GREY * 0.88,
        rough=0.68,
        shade=0.05,
        relief=0.5,
    )
    for i in range(3):
        k = GREY * (1 + 0.022 * (i - 1))
        a, b, _ = grid(f"cov_g{i}")
        col = lerp(k, GREY * 1.05, smooth(0.86, 1.0, a + 0.10 * b * b))
        f(f"cov_g{i}", col, k * 0.95, rough=0.72, shade=0.03, relief=0.45)
    one = np.ones(TILES["cov_w0"][:1:-1])[..., None]
    f("cov_w0", WHITE * one, WHITE * 0.985, rough=0.72, shade=0.03, relief=0.45)
    f("tail_top", WHITE * one, WHITE * 0.93, rough=0.68, shade=0.08)
    f("tail_und", WHITE * 0.975 * one, WHITE * 0.92, rough=0.68, shade=0.08)
    f("scap", GREY * one, GREY * 0.985, rough=0.72, shade=0.01, relief=0.3)
    linear = np.where(
        at.color < 0.04045, at.color / 12.92, ((at.color + 0.055) / 1.055) ** 2.4
    )
    linear = np.clip(linear * LIGHT, 0.004, 0.43)
    at.color = np.where(
        linear < 0.0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - 0.055
    )
    return at
