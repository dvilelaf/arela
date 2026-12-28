"""Paints the atlas of the falcon with the tools of ../gannet/textures.py. All of it is drawn here, no photo inside.

A mark belongs to a feather, not to the bird: bars, spots and pale borders are drawn in the
coordinates of each feather (a from root to rim, b across), with edges frayed along the barbs, and
where a colour ends, it ends feather by feather.
"""

import math

import numpy as np
from body import body_girth, body_point, body_x_of_u
from common import TILES, smooth
from nor import load

_nor = load("textures")
Atlas, blur, feather, lerp = _nor.Atlas, _nor.blur, _nor.feather, _nor.lerp
noise, segment = _nor.noise, _nor.segment


def rgb(*c):
    return np.array(c, float) / 255


SLATE = rgb(104, 114, 130)  # back
PALE = rgb(158, 166, 175)  # rump and borders
DEEP = rgb(62, 67, 78)  # wrist and bars of the back
NIGHT = rgb(43, 46, 54)  # hood and tips
WHITE = rgb(238, 234, 224)
CREAM = rgb(236, 219, 192)
BUFF = rgb(228, 216, 194)  # underside of the flight feathers
INK = rgb(52, 47, 46)  # bars below
YELLOW = rgb(236, 182, 42)
HORN = rgb(150, 166, 180)
BLACK = rgb(24, 24, 28)


# ---------------------------------------------------------------- one feather


def _barbs(rng, w, h):
    """(a, b) of a tile, and how much each barb strays along the feather."""
    a, b = np.meshgrid(np.linspace(0, 1, w), np.linspace(-1, 1, h))
    phase = a * 512 - np.abs(b) * 34
    line = np.convolve(rng.uniform(-1, 1, 1200), np.ones(5) / 2.2, "same")
    stray = np.interp(phase + 60 * (b > 0) + 40, np.arange(1200), line)
    return a, b, stray + 0.6 * noise(rng, (h, w), (3, 9))


def bars(a, b, centres, half, chevron=0.05):
    """1 on dark bars across a feather, bent back at the edges as the barbs are."""
    at = a + chevron * np.abs(b) ** 1.5
    out = np.zeros_like(a)
    for c in centres:
        out = np.maximum(out, 1 - smooth(half * 0.75, half * 1.3, np.abs(at - c)))
    return out


def rim(a, b, width):
    """1 on the pale border of the tip and, thinner, of the vanes."""
    d = np.minimum(1 - a, (1 - np.abs(b)) * 0.45 + 2 * width * smooth(0.75, 0.45, a))
    return 1 - smooth(width * 0.35, width, d)


def paint_feathers(rng, at):
    def f(
        name,
        base,
        tip,
        edge,
        border,
        shaft,
        mark=None,
        dark=None,
        amount=1.0,
        pass_at=(0.35, 0.95),
        lace=0.8,
        fray=0.010,
        **kw,
    ):
        _, _, w, h = TILES[name]
        a, b, stray = _barbs(rng, w, h)
        kw = {"rough": 0.62, "shade": 0.08, "relief": 0.7, **kw}
        _, height, rough = feather(rng, name, base, base, shaft, **kw)
        # the colour goes over into that of the tip along the feather, barb by barb
        s = a + 0.05 * stray + 0.05 * np.abs(b)
        col = lerp(np.broadcast_to(base, (h, w, 3)), tip, smooth(*pass_at, s))
        if mark is not None:
            m = mark(a + 0.012 * stray, b)
            col = lerp(col, dark, np.clip(m * amount * (1 + 0.12 * stray), 0, 1))
        col = lerp(col, edge, lace * rim(a + fray * stray, b, border))
        sh = np.exp(-((b / (0.05 * (1.3 - 0.8 * a))) ** 2))
        col = lerp(col, shaft, 0.75 * sh)
        n = noise(rng, (h, w), (4, 10))
        col = (
            col
            * (1 + 0.035 * stray + 0.03 * n - 0.10 * (1 - smooth(0, 0.4, a)))[..., None]
        )
        at.put(name, col, height, rough)

    # flight feathers from above: dark, with paler bars that show on the inner vane (b < 0)
    for i in range(3):
        k = 1.0
        shift = rng.uniform(-0.02, 0.02)
        f(
            f"prim_top{i}",
            lerp(SLATE, DEEP, (0.0, 0.25, 0.65)[i]),
            lerp(DEEP, NIGHT, (0.0, 0.5, 0.95)[i]),
            lerp(SLATE, PALE, 0.25),
            0.010,
            NIGHT,
            lambda a, b, s=shift: (
                bars(a, b, np.arange(0.14, 0.86, 0.085) + s, 0.022)
                * (0.25 + 0.75 * smooth(0.1, -0.5, b))
            ),
            (DEEP, lerp(DEEP, NIGHT, 0.6), NIGHT)[i],
            0.6,
            (0.22, 0.75),
            fray=0.002,
            rough=0.5,
            shade=0.14,
        )
        f(
            f"prim_und{i}",
            BUFF * k,
            lerp(BUFF, DEEP, 0.40),
            lerp(BUFF, DEEP, 0.2),
            0.012,
            WHITE * 0.92,
            lambda a, b, s=shift: (
                bars(a, b, np.arange(0.10, 0.95, 0.075) + s, 0.0115)
                * (0.75 + 0.25 * smooth(0.1, -0.5, b))
            ),
            INK * 1.6,
            0.72,
            (0.70, 1.0),
            fray=0.003,
            rough=0.55,
        )
        f(
            f"sec_top{i}",
            lerp(SLATE, DEEP, (0.0, 0.14, 0.30)[i]),
            lerp(SLATE, DEEP, (0.15, 0.45, 0.90)[i]),
            lerp(PALE, WHITE, 0.25),
            0.028,
            DEEP,
            lambda a, b, s=shift: bars(a, b, np.arange(0.12, 0.9, 0.115) + s, 0.028),
            DEEP,
            0.55,
            rough=0.58,
        )
        # tail: narrow bars, the last one broad, and a pale tip
        f(
            f"tail_top{i}",
            lerp(SLATE, PALE, 0.42) * k,
            SLATE * 0.95 * k,
            lerp(WHITE, CREAM, 0.5),
            0.030,
            DEEP,
            lambda a, b, s=shift: np.maximum(
                bars(a, b, np.arange(0.16, 0.82, 0.085) + s * 0.4, 0.021),
                bars(a, b, [0.905], 0.040),
            ),
            NIGHT * 1.1,
            0.86,
            rough=0.58,
        )
    for i in range(2):
        f(
            f"sec_und{i}",
            BUFF * (1.03 - 0.04 * i),
            BUFF * 0.95,
            WHITE,
            0.05,
            WHITE * 0.95,
            lambda a, b, i=i: bars(
                a, b, np.arange(0.10 + 0.02 * i, 0.95, 0.09), 0.0135
            ),
            INK * 1.6,
            0.72,
        )
        f(
            f"tail_und{i}",
            BUFF * 1.02,
            BUFF * 0.92,
            WHITE,
            0.035,
            WHITE * 0.95,
            lambda a, b, i=i: np.maximum(
                bars(a, b, np.arange(0.12, 0.82, 0.085) + 0.006 * i, 0.023),
                bars(a, b, [0.905], 0.038),
            ),
            INK * 1.35,
            0.88,
        )
        # rump: the palest blue grey, barred; vent: cream, finely barred; thighs, finer still
        f(
            f"rump{i}",
            lerp(SLATE, PALE, 0.55),
            lerp(SLATE, PALE, 0.45),
            lerp(PALE, WHITE, 0.4),
            0.06,
            SLATE,
            lambda a, b, i=i: bars(a, b, [0.30, 0.55 + 0.02 * i, 0.80], 0.055, 0.10),
            DEEP,
            0.72,
            rough=0.68,
        )
        f(
            f"vent{i}",
            lerp(WHITE, CREAM, 0.35),
            lerp(WHITE, CREAM, 0.45),
            WHITE,
            0.05,
            CREAM,
            lambda a, b, i=i: bars(a, b, [0.34, 0.60, 0.85 - 0.02 * i], 0.040, 0.10),
            INK,
            0.82,
            rough=0.72,
        )

    # coverts: slate with a dark heart and a pale lace, in three depths; below, barred cream
    for i in range(3):
        k = 1 + 0.045 * (i - 1)
        for name, base, dark, lace, amount in (
            ("cov_l", lerp(SLATE, PALE, 0.14), DEEP, lerp(PALE, WHITE, 0.15), 0.60),
            ("cov_m", lerp(SLATE, DEEP, 0.38), DEEP * 0.88, PALE, 0.62),
            ("cov_d", lerp(SLATE, DEEP, 0.80), NIGHT, lerp(SLATE, PALE, 0.55), 0.7),
            ("scap", lerp(SLATE, PALE, 0.06), DEEP, lerp(PALE, WHITE, 0.08), 0.62),
        ):
            f(
                f"{name}{i}",
                base * k,
                base * k * 0.97,
                lace,
                0.060,
                DEEP,
                lambda a, b, i=i: np.maximum(
                    bars(a, b, [0.40 + 0.02 * i], 0.05, 0.12) * 0.8,
                    bars(a, b, [0.74], 0.085, 0.16)
                    * (1 - 0.5 * smooth(0.5, 0.95, np.abs(b))),
                ),
                dark,
                amount,
                lace=0.62,
                rough=0.66,
            )
        f(
            f"cov_u{i}",
            lerp(WHITE, CREAM, 0.45) * k,
            lerp(WHITE, CREAM, 0.3) * k,
            WHITE,
            0.06,
            CREAM,
            lambda a, b, i=i: bars(
                a, b, [0.08, 0.32, 0.57 + 0.015 * i, 0.82], 0.029, 0.10
            ),
            INK * 1.3,
            0.75,
            rough=0.70,
        )


# ---------------------------------------------------------------- feathers laid on a skin


def plumage(rng, x, t, girth, size):
    """Overlapping feathers round a body. x: along it, tips towards -x; t: turns round it (0..1,
    closed); girth(x) and size(x) in cm. Each ring has a whole number of feathers, so there is no
    seam. Returns the coordinates in the feather on top (a: 0 root .. 1 rim, b: -1..1), a random
    tone, and x and t of its middle."""
    gx = np.linspace(x.min() - 3, x.max() + 3, 800)
    steps = 1 / (0.50 * size(gx))
    row = np.concatenate([[0], np.cumsum((steps[1:] + steps[:-1]) / 2 * np.diff(gx))])
    along = np.interp(x, gx, row)
    i0 = np.floor(along).astype(int)
    top = np.full(x.shape, -1e9)
    out = [np.zeros(x.shape) for _ in range(5)]
    table = rng.uniform(-1, 1, (101, 97, 4))
    for di in range(-1, 5):  # feathers in front lie over those behind
        i = i0 + di
        cx = np.interp(i + 0.5, row, gx)
        s = size(cx)
        n = np.maximum(3, np.round(girth(cx) / (0.72 * s)))
        pos = t * n
        shift = (i % 2) * 0.5
        j0 = np.round(pos - shift)
        for dj in (-1, 0, 1):
            j = j0 + dj
            r = table[i % 101, (j % n).astype(int) % 97]
            mx = cx + 0.14 * s * r[..., 0]
            mt = (j + shift + 0.18 * r[..., 1]) / n
            b = (t - mt) * n * 0.72 / 0.60
            a = ((mx - x) / s + 0.62) / (1 - 0.42 * np.minimum(b * b, 1))
            z = mx + 0.03 * s * r[..., 2]
            use = (a > 0) & (a < 1) & (np.abs(b) < 1) & (z > top)
            top = np.where(use, z, top)
            for o, value in zip(out, (a, b, r[..., 3], mx, mt)):
                o[...] = np.where(use, value, o)
    return out


def back_marks(a, b, stray, base, dark, lace, amount, border=0.11):
    """Colour of a slate feather: dark bar, darker heart, pale lace."""
    a = a + 0.03 * stray
    col = lerp(base, dark, amount * bars(a, b, [0.72], 0.11, 0.14))
    return lerp(
        col,
        lace,
        0.75
        * (1 - smooth(border * 0.5, border, np.minimum(1 - a, (1 - np.abs(b)) * 0.5))),
    )


def paint_body(rng, at):
    _, _, w, h = TILES["body"]
    u, v = (np.arange(w) - 2.5) / (w - 6), (np.arange(h) - 2.5) / (h - 6)
    x = body_x_of_u(np.clip(u, 0, 1))
    X, T = np.meshgrid(x, (np.clip(v, 0, 1) * 2 - 1) * math.pi)

    def size(q):
        return np.interp(
            q, [-8, 1, 9, 13, 16, 18, 20], [1.9, 2.0, 1.75, 1.15, 0.62, 0.42, 0.26]
        )

    a, b, tone, cx, ct = plumage(rng, X, T / (2 * math.pi) + 0.5, body_girth, size)
    ct = (ct - 0.5) * 2 * math.pi
    fine = blur(noise(rng, (h, w), (420, 170)), 0.8)
    hair = blur(noise(rng, (h, w), (420, 60)), 0.7)  # loose barbs, longer than wide
    n_mid = noise(rng, (h, w), (30, 60))
    stray = 1.2 * hair + 0.6 * fine

    # Where each mark is: by the middle of its feather, so that borders go feather by feather, and
    # a little by the place itself, so that they stay soft.
    px, pt = 0.75 * cx + 0.25 * X, 0.75 * ct + 0.25 * T
    p = body_point(px, pt)
    z, side = p[..., 2], np.abs(pt)
    soft = 0.35 * tone + 0.5 * stray

    white = lerp(
        np.broadcast_to(WHITE, (h, w, 3)), CREAM, 0.75 * smooth(13.5, 9.0, px + soft)
    )
    white = lerp(white, WHITE, 0.55 * smooth(4, -3, px) * smooth(1.8, 2.8, side))
    # Breast and belly. Drops along the shafts on the breast; towards the belly and the flanks they
    # widen into bars, two on each feather.
    flank = smooth(2.75, 1.9, side + 0.12 * tone)
    drop_on = smooth(13.0, 10.0, px + 0.5 * tone) * smooth(5.2, 7.5, px + 0.5 * tone)
    fat = 0.05 + 0.20 * smooth(0.40, 0.80, a) * np.sqrt(
        np.clip((0.93 - a) / 0.13, 0, 1)
    )
    drop = (1 - smooth(0.6 * fat, 1.5 * fat, np.abs(b + 0.06 * stray))) * smooth(
        0.38, 0.55, a
    )
    drop = drop * (1 - smooth(0.90, 0.94, a))
    bar_on = smooth(10.5, 6.0, px + 0.6 * tone + 2.5 * (1 - flank))
    ab = a + 0.035 * stray
    wide = 1 - (0.75 - 0.75 * flank) * smooth(
        0.25, 0.85, np.abs(b)
    )  # arrowheads in the middle
    marks = np.maximum(
        drop * drop_on * (0.35 + 0.6 * flank + 0.25 * tone),
        bars(ab, b, [0.55, 0.87], 0.062, 0.10) * bar_on * wide * (0.80 + 0.12 * tone),
    )
    below = lerp(white, INK, np.clip(marks * 0.92, 0, 1))
    below = (
        below
        * (1 + 0.03 * tone + 0.05 * fine - 0.10 * (1 - smooth(0.1, 0.5, a)))[..., None]
    )

    # back, from the neck to the rump, paler and bluer behind
    rump = smooth(3, -5, px + 0.8 * tone)
    neck = smooth(9.5, 15.5, px + 1.0 * tone)
    base = lerp(lerp(SLATE, PALE, 0.05 + 0.5 * rump), NIGHT * 1.1, 0.85 * neck)
    base = base * (1 + 0.07 * tone + 0.05 * fine)[..., None]
    lace = lerp(lerp(PALE, WHITE, 0.15 + 0.2 * rump), DEEP, 0.8 * neck)
    above = back_marks(
        a,
        b,
        stray,
        base,
        lerp(np.broadcast_to(DEEP, (h, w, 3)), NIGHT, neck),
        lace,
        0.62 - 0.25 * neck,
    )

    edge = np.interp(
        px, [-12, -3, 3, 9, 12, 14, 15.5], [1.35, 1.35, 1.45, 1.35, 1.25, 1.30, 1.45]
    )
    back = smooth(0.13, -0.13, side - edge - 0.10 * soft)
    col = lerp(below, above, back)

    # The head: hood to under the eye, the moustache down from it, white cheek and throat.
    hood = (
        np.broadcast_to(NIGHT, (h, w, 3)) * (1 + 0.10 * tone + 0.10 * fine)[..., None]
    )
    hood = lerp(hood, DEEP * 1.1, 0.30 * smooth(18.6, 20.2, px))
    s = 0.13 * soft
    brow = np.interp(
        px,
        [12, 14.0, 15.4, 16.4, 17.3, 18.0, 18.7, 21],
        [2.0, 1.1, 0.45, 1.0, 1.65, 1.5, 0.9, 0.9],
    )
    cap = smooth(-0.13, 0.13, z - brow + s) * smooth(12.4, 15.0, px + 0.8 * soft)
    # the moustache: from the eye and the gape down, narrowing to a round end
    d, along = segment(px, z, (19.15, 1.3), (18.2, -0.62))
    stache = 1 - smooth(-0.12, 0.12, d + s - (0.72 - 0.36 * along))
    lore = smooth(19.5, 19.9, px) * smooth(1.05, 1.25, z + s)
    dark = np.maximum(np.maximum(cap, stache), lore) * smooth(2.95, 2.75, side)
    col = lerp(col, hood, np.clip(dark, 0, 1))
    # the bristles in front of the eye are pale
    col = lerp(
        col,
        lerp(DEEP, YELLOW, 0.35),
        0.45 * np.exp(-(((X - 20.0) / 0.2) ** 2) - ((z - 1.4) / 0.3) ** 2),
    )

    height = (
        blur(np.clip(a, 0, 1) - 0.35 * b * b, 1.6)
        * 3.2
        * np.interp(X, [13, 18], [1, 0.4])
    )
    height = height + 1.0 * hair + 0.8 * fine + 0.2 * n_mid
    # cere: bare yellow skin where the bill begins, with the feathers ending raggedly
    cere = smooth(20.25, 20.4, X + 0.08 * hair)
    col = lerp(col, YELLOW, cere)
    at.put("body", col, height * (1 - cere), 0.72 - 0.28 * cere + 0.03 * fine)


# ---------------------------------------------------------------- the rest


def paint_bill(rng, at):
    for name in ("bill_up", "bill_low"):
        _, _, w, h = TILES[name]
        a, b = np.meshgrid(np.linspace(0, 1, w), np.linspace(-1, 1, h))
        n, long = noise(rng, (h, w), (6, 24)), noise(rng, (h, w), (20, 5))
        ab = np.abs(b)  # 0 ridge, 1 cutting edge
        up = name == "bill_up"
        col = lerp(
            np.broadcast_to(HORN, (h, w, 3)),
            BLACK,
            smooth(0.42, 0.80, a + 0.10 * (1 - ab) + 0.05 * n) * (0.95 if up else 0.7),
        )
        col = col * (1 + 0.05 * long)[..., None]
        height, rough = 0.3 * long, 0.34 + 0.04 * long
        if up:
            cere = 1 - smooth(0.30, 0.335, a + 0.05 * ab * ab + 0.012 * n)
            col = lerp(col, YELLOW * (1 + 0.04 * n)[..., None], cere)
            height = height + 1.6 * cere
            rough = rough + 0.10 * cere
            # round nostril with its little bone inside
            d = np.hypot((a - 0.185) * 2.6, (ab - 0.50) * 1.0) / 0.105
            hole = 1 - smooth(0.80, 1.05, d)
            bone = 1 - smooth(0.25, 0.42, d)
            col = lerp(col, YELLOW * 0.75, 0.6 * (1 - smooth(1.0, 1.5, d)))
            col = lerp(col, BLACK, hole)
            col = lerp(col, YELLOW * 0.8, bone)
            height = height - 5 * hole + 4 * bone
        else:
            col = lerp(col, YELLOW, 1 - smooth(0.16, 0.24, a))
        col = lerp(col, BLACK, 0.8 * smooth(0.96, 0.995, ab))
        at.put(name, col, height, rough)


def paint_rest(rng, at):
    _, _, w, h = TILES["eye"]
    x, y = np.meshgrid(
        np.linspace(-1, 1, w) * w / (w - 6), np.linspace(-1, 1, h) * h / (h - 6)
    )
    r, turn = np.hypot(x, y), np.arctan2(y, x)
    iris = (
        rgb(58, 34, 20)
        * (1 + 0.12 * np.sin(turn * 27) * smooth(0.3, 0.5, r))[..., None]
    )
    col = lerp(iris, np.array([0.012, 0.011, 0.012]), 1 - smooth(0.36, 0.41, r))
    col = lerp(col, BLACK, smooth(0.66, 0.72, r))
    ring = smooth(0.78, 0.81, r) * (1 - smooth(0.91, 0.95, r))
    col = lerp(col, YELLOW * (1 + 0.05 * np.sin(turn * 19))[..., None], ring)
    col = lerp(col, NIGHT, smooth(0.90, 0.95, r))
    at.put("eye", col, 0.8 * ring * np.sin(turn * 23), np.where(r < 0.76, 0.1, 0.5))

    _, _, w, h = TILES["mouth"]
    at.put(
        "mouth",
        np.zeros((h, w, 3)) + rgb(150, 98, 92),
        np.zeros((h, w)),
        np.zeros((h, w)) + 0.45,
    )

    # toes: rows of plates over the yellow skin; the talon from 0.74 on
    for name in ("toe", "leg"):
        _, _, w, h = TILES[name]
        a, b = np.meshgrid(np.linspace(0, 1, w), np.linspace(0, 1, h))
        n = noise(rng, (h, w), (8, 30))
        k = 15 if name == "toe" else 26
        front = smooth(0.50, 0.62, b) * (
            1 - smooth(0.88, 1.0, b)
        )  # b 0.75 is the side away from the sole
        plate = np.abs(np.sin(a * math.pi * k / 0.72)) ** 0.35
        grain = noise(rng, (h, w), (24, 60))
        relief = front * plate * 3.0 + (1 - front) * grain * 1.2
        col = YELLOW * (0.97 + 0.05 * n)[..., None]
        col = (
            col
            * (1 - 0.20 * front * (1 - plate) - 0.08 * (1 - front) * (grain < 0))[
                ..., None
            ]
        )
        rough = 0.50 + 0.05 * n
        if name == "toe":
            claw = smooth(0.725, 0.745, a)
            col = lerp(col, BLACK, claw)
            relief, rough = relief * (1 - claw), rough - 0.22 * claw
        at.put(name, col, relief, rough)

    # Skin: small feathers in rows. Of the arm (u along the span, v from below to above) and of the
    # thighs (u from hip to foot, v round them).
    _, _, w, h = TILES["arm"]
    A, B = np.meshgrid(np.linspace(1.2, 31, w), np.linspace(-1, 1, h))
    a, b, tone, _, ct = plumage(
        rng, -np.abs(B) * 8.0, A / 30, lambda q: 30.0 + 0 * q, lambda q: 0.95 + 0 * q
    )
    stray = noise(rng, (h, w), (60, 260))
    dark = smooth(6, 25, ct * 30 + 5 * tone)
    top = back_marks(
        a,
        b,
        stray,
        lerp(lerp(SLATE, PALE, 0.1), DEEP * 0.95, dark) * (1 + 0.06 * tone)[..., None],
        lerp(DEEP, NIGHT, dark),
        lerp(PALE, SLATE, 0.8 * dark),
        0.55,
        0.14,
    )
    low = lerp(
        np.broadcast_to(lerp(WHITE, CREAM, 0.4), (h, w, 3)),
        INK * 1.1,
        0.85 * bars(a + 0.03 * stray, b, [0.62], 0.12, 0.1),
    )
    at.put(
        "arm",
        lerp(low, top, (B > -0.06) * 1.0),
        blur(a - 0.3 * b * b, 1.2) * 1.6,
        0.7 + 0 * A,
    )
    for i in range(2):
        _, _, w, h = TILES[f"thigh{i}"]
        A, B = np.meshgrid(np.linspace(0, 1, w), np.linspace(0, 1, h))
        a, b, tone, _, _ = plumage(
            rng, -A * 7.0, B, lambda q: 7.0 + 0 * q, lambda q: 1.15 + 0 * q
        )
        stray = noise(rng, (h, w), (40, 90))
        m = bars(a + 0.04 * stray, b, [0.60, 0.90], 0.055, 0.10)
        col = lerp(
            np.broadcast_to(lerp(WHITE, CREAM, 0.3), (h, w, 3))
            * (1 + 0.03 * tone)[..., None],
            INK,
            0.8 * m,
        )
        at.put(f"thigh{i}", col, blur(a - 0.3 * b * b, 1.2) * 2.0, 0.74 + 0 * A)


def settle(at):
    """From the colours as they are chosen to those the game wants: in linear light, the white at
    0.40 and the blackest feather at 0.02. And dark feathers are dull."""
    c = np.clip(at.color, 0, 1)
    linear = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    linear = 0.40 * (linear / 0.84) ** 0.92
    top = np.maximum(linear.max(-1, keepdims=True), 1e-6)
    linear = linear * np.maximum(1, 0.02 / top)
    for name, (x, y, w, h) in TILES.items():
        if name not in ("eye", "mouth", "bill_up", "bill_low", "toe", "leg"):
            at_ = (slice(y, y + h), slice(x, x + w))
            dark = 1 - smooth(0.03, 0.10, linear[at_].max(-1))
            at.rough[at_] = np.clip(
                np.maximum(at.rough[at_], 0.60 + 0.24 * dark), 0, 0.9
            )
    at.color = np.where(
        linear <= 0.0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - 0.055
    )


def paint(seed=11):
    rng = np.random.default_rng(seed)
    at = Atlas()
    paint_body(rng, at)
    paint_bill(rng, at)
    paint_rest(rng, at)
    paint_feathers(rng, at)
    settle(at)
    return at
