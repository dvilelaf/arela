"""One feather: outline and vanes of those of the tail, and the two kinds used on the wing."""

import numpy as np
from common import smooth, tile_uv
from planform import wing_z
from quill import quill


class Strips:
    """Collects wing pieces with their place along the bones; rig.py gives them their weights.

    kind says what a piece hangs from: "sheet" the arm, "hand" the fan of primaries, "manus" the
    bone of the hand, "scap" the shoulder, or the number of a primary."""

    def __init__(self):
        self.items = []
        self.kind = "sheet"

    def add(self, pts, uv, t, s, flip, normals):
        self.items.append(
            (
                self.kind,
                pts,
                uv,
                np.broadcast_to(t, pts.shape[:2]),
                float(s),
                flip,
                normals,
            )
        )


def skin_normals(zfun, xy, side, strength):
    """Normals of the smooth skin under a feather, so rows of feathers shade as one soft surface."""
    e = 0.4
    dx = (zfun(xy + [e, 0]) - zfun(xy - [e, 0])) / (2 * e)
    dy = (zfun(xy + [0, e]) - zfun(xy - [0, e])) / (2 * e)
    n = np.stack([-dx, -dy, np.ones_like(dx)], -1)
    return n / np.linalg.norm(n, axis=-1, keepdims=True) * side * strength


def outline(t, kind, blunt=0.0):
    """Half width of the vane along a feather (0..1). blunt: 0 pointed tip .. 1 square tip."""
    root, start, power, soft = {
        "flight": (0.65, 0.50, 2.6, 0.62),
        "tail": (0.6, 0.45, 1.8, 0.8),
        "cov": (0.65, 0.5, 2.3, 0.55),
    }[kind]
    start = start + 0.36 * blunt
    grow = root + (1 - root) * smooth(0, 0.3, t)
    taper = (
        np.clip(
            1 - np.clip((t - start) / (1 - start), 0, 1) ** (power + 2 * blunt), 0, 1
        )
        ** soft
    )
    return grow * np.maximum(taper, 0.015 + 0.8 * blunt)


def feather_xy(base, tip, width, nl, nw, kind, lead, bow):
    base, tip = np.asarray(base, float), np.asarray(tip, float)
    q = np.linspace(0, 1, nl + 1)
    t = 1 - (1 - q) ** 1.35
    d = tip - base
    length = np.linalg.norm(d)
    d = d / length
    n = np.array([d[1], -d[0]])  # towards the leading (outer) vane
    v = np.linspace(-1, 1, nw + 1)
    o = outline(t, kind)
    c = base + np.outer(t, tip - base) + np.outer(4 * t * (1 - t) * bow * length, n)
    half = np.where(v > 0, lead, 1 - lead) * width * v
    xy = c[:, None, :] + (o[:, None] * half[None])[..., None] * n
    T = np.repeat(t[:, None], nw + 1, 1)
    V = np.repeat(v[None], nl + 1, 0)
    return xy, T, V, o[:, None] * V


def add_flight(st, rng, base, tip, width, nl, tiles, s, tilt=0.12, **shape):
    """Flight feather: a top and an underside sheet, slightly cambered and tilted."""
    xy, T, V = quill(base, tip, width, nl, 6, **shape)
    z = wing_z(xy, 0) + tilt * V * (1 - 0.3 * T) - 0.08 * V**2 + rng.normal(0, 0.02) * T
    z += 0.10 * (1 - np.abs(V)) ** 2  # shaft
    for k, off in ((0, 0.0), (1, -0.07 * (1 - V**2) - 0.01)):
        tile = tiles[k][rng.integers(len(tiles[k]))]
        st.add(
            np.concatenate([xy, (z + off)[..., None]], -1),
            tile_uv(tile, T, V * 0.5 + 0.5),
            T,
            s,
            bool(k),
            skin_normals(lambda q: wing_z(q, 0), xy, -1 if k else 1, 3.0),
        )


def add_covert(
    st, rng, base, tip, width, tiles, s, side, row, nl=3, nw=6, zfun=None, depth=0.42
):
    xy, T, V = quill(base, tip, width, nl, nw, bow=0.01, depth=depth)
    skin = wing_z(xy, side) if zfun is None else zfun(xy)
    lift = (0.02 + 0.03 * row) * (1 - T) + (0.12 + 0.025 * row) * T
    lift = lift + 0.02 * V - 0.03 * V**2 * T + rng.normal(0, 0.01) * T
    z = skin + (1 if side > 0 else -1) * lift
    st.add(
        np.concatenate([xy, z[..., None]], -1),
        # without the worn edge of the tile, which would draw every tip
        tile_uv(tiles[rng.integers(len(tiles))], 0.93 * T, 0.43 * V + 0.5),
        T,
        s,
        side < 0,
        skin_normals(zfun or (lambda q: wing_z(q, side)), xy, side, 7.0),
    )
