"""Paints the gannet atlas with numpy: base colour, height (turned into a normal map) and roughness.

Images are arrays with row 0 at the bottom, like UV space. Colours are sRGB 0..1.
"""

import math

import numpy as np
from body import EYE, EYE_R, body_point, body_x_of_u
from common import ATLAS, TILES, smooth

WHITE = np.array([0.905, 0.895, 0.870])
CREAM = np.array([0.90, 0.83, 0.68])
OCHRE = np.array([0.86, 0.665, 0.36])
BLACK = np.array([0.135, 0.112, 0.096])
BROWN = np.array([0.29, 0.24, 0.20])
SKIN = np.array([0.045, 0.050, 0.060])  # bare black skin of the face
BILL = np.array([0.47, 0.55, 0.605])
RING = np.array([0.22, 0.40, 0.58])
IRIS = np.array([0.58, 0.71, 0.80])


def lerp(a, b, f):
    f = np.asarray(f)[..., None]
    return a * (1 - f) + b * f


def noise(rng, shape, cells):
    """Smooth noise in -1..1 with about `cells` (rows, columns) bumps."""
    g = rng.uniform(-1, 1, (cells[0] + 2, cells[1] + 2))
    y, x = np.linspace(0, cells[0], shape[0]), np.linspace(0, cells[1], shape[1])
    i, j = np.minimum(y.astype(int), cells[0]), np.minimum(x.astype(int), cells[1])
    fy, fx = (y - i)[:, None], (x - j)[None]
    fy, fx = fy * fy * (3 - 2 * fy), fx * fx * (3 - 2 * fx)
    return (g[i][:, j] * (1 - fx) + g[i][:, j + 1] * fx) * (1 - fy) + (
        g[i + 1][:, j] * (1 - fx) + g[i + 1][:, j + 1] * fx
    ) * fy


def blur(a, sigma):
    """Gaussian blur, wrapping at the borders."""
    fy, fx = np.fft.fftfreq(a.shape[0])[:, None], np.fft.rfftfreq(a.shape[1])[None]
    return np.fft.irfft2(
        np.fft.rfft2(a) * np.exp(-2 * (math.pi * sigma) ** 2 * (fx**2 + fy**2)),
        s=a.shape,
    )


class Atlas:
    def __init__(self):
        self.color = np.zeros((ATLAS, ATLAS, 3)) + 0.5
        self.height = np.zeros((ATLAS, ATLAS))  # in pixels
        self.rough = np.zeros((ATLAS, ATLAS)) + 0.7

    def put(self, name, color, height, rough):
        x, y, w, h = TILES[name]
        sl = (slice(y, y + h), slice(x, x + w))
        self.color[sl], self.height[sl], self.rough[sl] = color, height, rough

    def normal(self):
        """OpenGL tangent-space normals (green up), one tile at a time so borders do not bleed."""
        out = np.zeros((ATLAS, ATLAS, 3))
        out[..., 2] = 1
        for x, y, w, h in TILES.values():
            sl = (slice(y, y + h), slice(x, x + w))
            gy, gx = np.gradient(self.height[sl])
            n = np.stack([-gx, -gy, np.ones_like(gx)], -1)
            out[sl] = n / np.linalg.norm(n, axis=-1, keepdims=True)
        return out * 0.5 + 0.5


def feather(
    rng,
    name,
    base,
    edge,
    shaft,
    edge_width=0.12,
    tip=0.0,
    barb=0.35,
    rough=0.62,
    shade=0.10,
    root=None,
    relief=1.0,
):
    """One feather lying along u with its shaft in the middle. base/edge/shaft are colours."""
    _, _, w, h = TILES[name]
    a, b = np.meshgrid(np.linspace(0, 1, w), np.linspace(-1, 1, h))
    ab = np.abs(b)
    # barbs leave the shaft towards the tip; a few splits between them
    phase = a * w - ab * h * 0.5 * 1.1
    n1 = noise(rng, (h, w), (3, 40))
    barbs = np.sin(phase * 2 * math.pi / 7 + 2 * n1)
    line = rng.uniform(-1, 1, 1024)
    streak = np.interp(
        phase % 1023, np.arange(1024), np.convolve(line, np.ones(5) / 2.2, "same")
    )
    split = np.zeros_like(a)
    for _ in range(3):
        p0, side = rng.uniform(0.25, 0.95) * w, rng.choice([-1, 1])
        d = np.abs(phase - p0)
        split = np.maximum(
            split,
            np.exp(-((d / 1.6) ** 2))
            * smooth(0.45, 1, ab)
            * (np.sign(b) == side)
            * rng.uniform(0.4, 1),
        )
    worn = np.maximum(smooth(1 - edge_width, 1, ab), smooth(1 - 0.07 - tip, 1, a))
    col = lerp(base, edge, np.clip(worn + 0.15 * n1 * worn, 0, 1))
    if root is not None:
        col = lerp(col, root, 1 - smooth(0.10, 0.42, a + 0.05 * n1))
    col = col * (1 + 0.035 * streak + 0.02 * noise(rng, (h, w), (4, 10)))[..., None]
    col = (
        col
        * (
            1
            - shade * smooth(0.72, 1, ab)
            - 1.1 * shade * (1 - smooth(0, 0.45, a))
            - 0.22 * relief * split
        )[..., None]
    )
    sh = np.exp(-((b / (0.055 * (1.25 - 0.8 * a))) ** 2))
    col = lerp(col, shaft, 0.85 * sh)
    height = (
        barb * barbs * 0.5
        + 0.55 * streak
        - 2.2 * split
        + 3.0 * sh
        + 2.5 * np.sqrt(np.clip(1 - b * b, 0, 1))
    )
    return col, height * relief, rough + 0.05 * streak + 0.08 * split - 0.12 * sh


def scales(rng, along, across, size):
    """Overlapping body feathers. along/across in cm (tips point to -along), size = feather length.

    Returns the height (0..1, highest at the tips), a random tone per feather and where across the
    middle of the feather is."""
    px, py = size * 0.62, size * 0.80
    top = np.full(along.shape, -1e9)
    height, tone, middle = (np.zeros(along.shape) for _ in range(3))
    table = rng.uniform(-1, 1, (97, 89, 4))
    i0 = np.floor(along / px).astype(int)
    for di in range(-1, 4):  # feathers in front lie over those behind
        i = i0 + di
        shift = (i % 2) * 0.5
        j0 = np.round(across / py - shift).astype(int)
        for dj in (-1, 0, 1):
            j = j0 + dj
            r = table[i % 97, j % 89]
            cx = (i + 0.5 + 0.22 * r[..., 0]) * px
            cy = (j + shift + 0.16 * r[..., 1]) * py
            a = (cx - along) / size + 0.5  # 0 root .. 1 tip
            b = (across - cy) / (size * 0.62)
            z = cx + 0.02 * r[..., 2]
            use = (a > 0) & (a < 0.95 - 0.55 * b * b) & (np.abs(b) < 1) & (z > top)
            top = np.where(use, z, top)
            height = np.where(use, a - 0.30 * b * b, height)
            tone = np.where(use, r[..., 3], tone)
            middle = np.where(use, cy, middle)
    return height, tone, middle


def segment(x, z, a, b):
    """Distance to a segment and position along it."""
    a, b = np.array(a, float), np.array(b, float)
    d = b - a
    t = np.clip(((x - a[0]) * d[0] + (z - a[1]) * d[1]) / (d @ d), 0, 1)
    return np.hypot(x - a[0] - t * d[0], z - a[1] - t * d[1]), t


def paint_body(rng, at):
    _, _, w, h = TILES["body"]
    u, v = (np.arange(w) - 2.5) / (w - 6), (np.arange(h) - 2.5) / (h - 6)
    x = body_x_of_u(np.clip(u, 0, 1))
    X, T = np.meshgrid(x, (np.clip(v, 0, 1) * 2 - 1) * math.pi)
    p = body_point(X, T)
    y, z = p[..., 1], p[..., 2]
    r = np.hypot(y, z - 1)
    n_big, n_mid = noise(rng, (h, w), (8, 14)), noise(rng, (h, w), (30, 60))
    f_head = smooth(20, 27, X)

    # contour feathers: barely there, soft, with fine hair-like barbs along the body
    big, tone, _ = scales(rng, X, T * np.maximum(r, 2) * 0.9, 2.3)
    small, _, _ = scales(rng, X, T * 3.6, 0.85)
    fine = blur(noise(rng, (h, w), (500, 130)), 1.0)
    height = blur(big, 3) * 3.0 * (1 - f_head) + blur(small, 2.0) * 1.0 * f_head
    # loose barbs, longer than wide, that break the edges of the feathers
    down = blur(noise(rng, (h, w), (340, 60)), 0.7) * (
        0.5 + 0.5 * noise(rng, (h, w), (40, 40))
    )
    height = height + fine * 1.0 + down * 0.9 + 0.35 * n_mid * (1 - f_head)

    col = (
        np.broadcast_to(WHITE, (h, w, 3))
        * (
            1
            + 0.020 * blur(tone, 4) * (1 - f_head)
            + 0.025 * fine
            + 0.035 * blur(big - 0.6, 2) * (1 - f_head)
            + 0.015 * blur(small - 0.6, 1.5) * f_head
        )[..., None]
    )
    col = lerp(col, CREAM, 0.10 * smooth(2, -5, z) * (1 - f_head))

    # ochre hood: strongest on nape and crown, fading into the neck and towards the face and throat
    up = np.cos(T)
    start = 21.5 + 2.6 * (1 - up) + 0.9 * n_big + 0.5 * n_mid
    hood = smooth(start - 3.0, start + 5.5, X)
    face = smooth(30.5, 36.0, X + 1.2 * (1 - up))
    strength = hood * (0.66 + 0.34 * up) * (1 - 0.45 * face)
    col = lerp(col, CREAM, np.clip(hood, 0, 1) * 0.9)
    col = lerp(col, OCHRE, np.clip(strength, 0, 1))
    col = col * (1 + 0.03 * fine * f_head)[..., None]

    # horny plates of the bill reach back under the eye; black skin fills the lore and every joint
    ex = EYE[0]
    ez = float(body_point(np.array(ex), np.array(EYE[1]))[2])

    def line(a, b, w0, w1, soft=0.07):
        d, t = segment(X, z, a, b)
        return 1 - smooth(0, soft, d - (w0 + (w1 - w0) * t))

    gape, chin, corner = (34.2, 0.2), (36.7, -1.25), (37.9, 2.55)
    top = np.interp(X, [34.2, 35.2, 36.4, 38.0], [0.3, 1.10, 1.75, 2.25])
    low = np.interp(X, [34.2, 36.7, 38.2], [0.1, -1.25, -1.9])
    brow = np.interp(
        X, [gape[0], ex - 0.25, ex, corner[0]], [0.3, ez - 0.35, ez, corner[1]]
    )
    plate = smooth(-0.03, 0.05, top - z) * smooth(-0.03, 0.05, z - low)
    plate = plate * smooth(gape[0] - 0.05, gape[0] + 0.1, X)
    col = lerp(col, BILL * 1.04, plate)
    eye = np.hypot(X - ex, z - ez)
    skin = (
        smooth(0, 0.06, z - top)
        * smooth(0, 0.06, brow - z)
        * smooth(gape[0], gape[0] + 0.1, X)
    )
    for part in (
        1 - smooth(0, 0.07, eye - EYE_R * 1.10),
        line((ex + 0.3, ez + 0.1), corner, 0.22, 0.09),
        line((ex - 0.25, ez - 0.55), gape, 0.16, 0.06),  # under the eye
        line((38.6, 0.64), gape, 0.045, 0.06, 0.05),  # mouth
        line(gape, (31.4, -0.05), 0.06, 0.01, 0.05),  # gape
        line(gape, chin, 0.05, 0.055, 0.05),  # base of the lower mandible
        line(chin, (38.4, -1.95), 0.055, 0.04, 0.05),
    ):
        skin = np.maximum(skin, part)
    middle = np.where(up < 0, np.abs(y), 9)
    skin = np.maximum(
        skin, (1 - smooth(0.05, 0.14, middle)) * smooth(33.0, 34.0, X) * 0.9
    )
    col = lerp(col, SKIN, np.clip(skin, 0, 1))
    bare = np.maximum(skin, plate)
    height = height * (1 - bare) - 1.2 * skin
    rough = 0.74 - 0.05 * f_head - 0.28 * bare + 0.03 * fine
    at.put("body", col, height, rough)


def paint_bill(rng, at):
    for name, low in (("bill_up", False), ("bill_low", True)):
        _, _, w, h = TILES[name]
        a, b = np.meshgrid(np.linspace(0, 1, w), np.linspace(-1, 1, h))
        ab = np.abs(b)  # 0 ridge, 1 edge of the mouth
        n = noise(rng, (h, w), (6, 30))
        long = noise(rng, (h, w), (26, 5))
        col = (
            np.broadcast_to(BILL, (h, w, 3)) * (1 + 0.03 * n + 0.035 * long)[..., None]
        )
        col = lerp(col, np.array([0.68, 0.71, 0.70]), 0.5 * smooth(0.5, 1, a))
        height = 0.12 * long
        dark = smooth(0.955, 0.985, ab)  # line of the mouth
        if not low:
            g = np.abs(ab - (0.47 + 0.16 * a))  # groove beside the ridge
            line = (1 - smooth(0.012, 0.034, g)) * (1 - smooth(0.72, 0.90, a))
            dark = np.maximum(dark, 0.95 * line)
            height = height - 5 * line
        else:
            dark = np.maximum(
                dark, (1 - smooth(0.02, 0.06, ab)) * (1 - smooth(0.18, 0.30, a))
            )
        # serrations across the mouth edge
        height = height + 0.10 * np.sin(a * w * 0.9) * smooth(0.8, 0.95, ab)
        col = lerp(col, SKIN, np.clip(dark, 0, 1))
        at.put(name, col, height, 0.40 + 0.04 * long + 0.10 * dark)


def paint_rest(rng, at):
    _, _, w, h = TILES["eye"]
    x, y = np.meshgrid(
        np.linspace(-1, 1, w) * w / (w - 6), np.linspace(-1, 1, h) * h / (h - 6)
    )
    r, a = np.hypot(x, y), np.arctan2(y, x)
    col = (
        np.broadcast_to(IRIS, (h, w, 3))
        * (
            1
            + 0.05 * np.sin(a * 31) * smooth(0.3, 0.5, r)
            - 0.38 * smooth(0.46, 0.62, r)
        )[..., None]
    )
    col = lerp(col, np.array([0.01, 0.01, 0.012]), 1 - smooth(0.27, 0.305, r))
    col = lerp(col, SKIN, smooth(0.62, 0.65, r) * (1 - smooth(0.71, 0.74, r)))
    col = lerp(col, RING, smooth(0.72, 0.75, r) * (1 - smooth(0.86, 0.90, r)))
    col = lerp(col, SKIN, smooth(0.86, 0.91, r))
    glint = 1 - smooth(0.035, 0.07, np.hypot(x - 0.14, y - 0.20))
    col = lerp(col, np.array([0.97, 0.98, 1.0]), 0.9 * glint)
    at.put("eye", col, 0 * r, np.where(r < 0.64, 0.30, 0.62))

    _, _, w, h = TILES["mouth"]
    at.put(
        "mouth",
        np.zeros((h, w, 3)) + [0.10, 0.10, 0.115],
        np.zeros((h, w)),
        np.zeros((h, w)) + 0.45,
    )

    _, _, w, h = TILES["foot"]
    a, b = np.meshgrid(np.linspace(0, 1, w), np.linspace(-1, 1, h))
    toe = np.cos(b * 3 * math.pi / 2 + math.pi / 2) ** 2
    n = noise(rng, (h, w), (10, 40))
    col = np.broadcast_to([0.115, 0.112, 0.110], (h, w, 3)) * (1 + 0.15 * n)[..., None]
    col = lerp(
        col,
        np.array([0.52, 0.60, 0.24]),
        0.75 * smooth(0.90, 0.985, toe) * (1 - smooth(0.86, 0.95, a)),
    )
    at.put(
        "foot",
        col,
        3 * toe + 0.8 * n + 0.5 * np.sin(a * w * 0.35) * toe,
        0.55 + 0.06 * n,
    )
    _, _, w, h = TILES["leg"]
    a, b = np.meshgrid(np.linspace(0, 1, w), np.linspace(-1, 1, h))
    n = noise(rng, (h, w), (12, 50))
    col = np.broadcast_to([0.12, 0.117, 0.115], (h, w, 3)) * (1 + 0.15 * n)[..., None]
    col = lerp(
        col, np.array([0.52, 0.60, 0.24]), 0.7 * (1 - smooth(0.06, 0.12, np.abs(b)))
    )
    at.put("leg", col, 1.5 * n, 0.55 + 0.05 * n)

    # skin of the arm: small feathers, each one white or, towards the end of the hand, dark
    _, _, w, h = TILES["arm"]
    a, b = np.meshgrid(np.linspace(0, 57, w), np.linspace(-1, 1, h))
    hgt, tone, middle = scales(rng, 12 - np.abs(b) * 11, a * 1.0, 1.5)
    col = np.broadcast_to(WHITE, (h, w, 3)) * (1 + 0.012 * tone)[..., None]
    dark = np.where(b > 0, 1.0, 0.0)[..., None]
    dark = dark * BLACK + (1 - dark) * [0.24, 0.225, 0.22]
    col = np.where((middle + 1.3 * tone > 48)[..., None], dark, col)
    at.put("arm", col, blur(hgt, 3) * 2, 0.72 + 0 * a)


def paint(seed=7):
    rng = np.random.default_rng(seed)
    at = Atlas()
    paint_body(rng, at)
    paint_bill(rng, at)
    paint_rest(rng, at)

    def f(name, *args, **kw):
        at.put(name, *feather(rng, name, *args, **kw))

    for i in range(4):
        k = 1 + 0.16 * (i - 1.5) / 1.5
        f(
            f"prim_top{i}",
            BLACK * k,
            BROWN,
            np.array([0.17, 0.14, 0.12]),
            edge_width=0.10,
            tip=0.03 * i,
            rough=0.50,
            shade=0.18,
        )
        f(
            f"cov_w{i}",
            WHITE * (1 + 0.008 * (i - 1.5)),
            WHITE * 1.02,
            WHITE * 0.985,
            rough=0.72,
            shade=0.018,
            relief=0.45,
        )
    for i in range(2):
        f(
            f"prim_und{i}",
            np.array([0.27, 0.255, 0.25]) * (1 + 0.1 * i),
            np.array([0.20, 0.185, 0.18]),
            np.array([0.62, 0.59, 0.55]),
            rough=0.46,
            shade=0.12,
            root=np.array([0.31, 0.295, 0.285]),
        )
        f(
            f"sec_und{i}",
            WHITE * 0.97,
            WHITE,
            np.array([0.86, 0.84, 0.79]),
            rough=0.68,
            shade=0.05,
        )
        f(
            f"tail_top{i}",
            WHITE * 0.995,
            WHITE,
            np.array([0.80, 0.74, 0.62]),
            rough=0.68,
            shade=0.07,
        )
        f(
            f"cov_g{i}",
            np.array([0.255, 0.24, 0.235]) * (1 + 0.1 * i),
            np.array([0.30, 0.285, 0.275]),
            np.array([0.36, 0.34, 0.32]),
            rough=0.6,
        )
    for i in range(3):
        f(
            f"sec_top{i}",
            WHITE * (1 - 0.008 * i),
            WHITE * 1.01,
            WHITE * 0.95,
            rough=0.68,
            shade=0.05,
            relief=0.7,
        )
        f(
            f"cov_b{i}",
            BLACK * (1.0 + 0.18 * i),
            BROWN * 1.15,
            np.array([0.14, 0.12, 0.10]),
            edge_width=0.16,
            tip=0.04,
            rough=0.54,
            shade=0.18,
        )
    f(
        "tail_und",
        WHITE * 0.97,
        WHITE,
        np.array([0.80, 0.76, 0.68]),
        rough=0.68,
        shade=0.07,
    )
    f("scap", WHITE, WHITE * 1.02, WHITE * 0.985, rough=0.72, shade=0.01, relief=0.3)
    return at
