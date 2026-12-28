"""Feathers that end in a broad round tip, so that a row of them has no teeth."""

import numpy as np
from common import smooth, tile_uv
from gannet_module import gannet
from planform import wing_z

_gannet = gannet("feathers")
Strips, skin_normals = _gannet.Strips, _gannet.skin_normals


def steps(nl, tip):
    """Where a feather is cut along its length: four steps go round the tip."""
    a = np.sin(np.linspace(0, np.pi / 2, 5))
    return np.concatenate(
        [(1 - tip) * np.linspace(0, 1, nl - 3)[:-1], 1 - tip * (1 - a)]
    )


def outline(t, tip, notch=0.0):
    """Half width of the vane along a feather (0..1). tip: the share of its length that is round.
    notch: how much narrower its outer half is, which parts the feathers like fingers."""
    q = np.clip((t - 1 + tip) / tip, 0, 1)
    grow = (0.65 + 0.35 * smooth(0, 0.3, t)) * (1 - notch * smooth(0.48, 0.66, t))
    return grow * (1 - q**2.5) ** 0.45


def feather_xy(base, tip, width, nl, nw, lead, bow, round_tip, oblique=0.0, notch=0.0):
    """As that of the gannet: points, place along the feather, place across it, and share of its tile."""
    base, tip = np.asarray(base, float), np.asarray(tip, float)
    t = steps(nl, round_tip)
    d = tip - base
    length = np.linalg.norm(d)
    d = d / length
    n = np.array([d[1], -d[0]])  # towards the leading (outer) vane
    v = np.linspace(-1, 1, nw + 1)
    o = outline(t, round_tip, notch)
    c = base + np.outer(t, tip - base) + np.outer(4 * t * (1 - t) * bow * length, n)
    half = np.where(v > 0, lead, 1 - lead) * width * v
    xy = c[:, None, :] + (o[:, None] * half[None])[..., None] * n
    slant = (
        min(d[1] / max(-d[0], 0.05), 1.7) * oblique
    )  # so the edge of the wing is even
    xy = xy + (t[:, None] ** 3 * o[:, None] * half[None] * slant)[..., None] * d
    return (
        xy,
        np.repeat(t[:, None], nw + 1, 1),
        np.repeat(v[None], nl + 1, 0),
        o[:, None] * v[None],
    )


def add_flight(
    st, rng, base, tip, width, nl, tiles, s, lead, bow, oblique, round_tip, notch=0.0
):
    """Flight feather: a top and an underside sheet, slightly cambered and tilted."""
    xy, T, V, B = feather_xy(
        base, tip, width, nl, 4, lead, bow, round_tip, oblique, notch
    )
    z = wing_z(xy, 0) + 0.12 * V * (1 - 0.3 * T) - 0.08 * V**2 + rng.normal(0, 0.02) * T
    z += 0.10 * (1 - np.abs(V)) ** 2  # shaft
    for k, off in ((0, 0.0), (1, -0.07 * (1 - V**2) - 0.01)):
        tile = tiles[k][rng.integers(len(tiles[k]))]
        st.add(
            np.concatenate([xy, (z + off)[..., None]], -1),
            tile_uv(tile, T, B * 0.5 + 0.5),
            T,
            s,
            bool(k),
            skin_normals(lambda q: wing_z(q, 0), xy, -1 if k else 1, 3.0),
        )


def rounded(base, tip, width, nl, nw, depth=0.42):
    """A small feather whose last row of points is the rim of its round tip, so it keeps its shape with
    few triangles: points, place along it and place across it, which are those of its tile too."""
    base, tip = np.asarray(base, float), np.asarray(tip, float)
    t = 1 - (1 - np.linspace(0, 1, nl + 1)) ** 1.35
    v = np.sin(np.linspace(-1, 1, nw + 1) * np.pi / 2)
    T, V = np.meshgrid(t, v, indexing="ij")
    d = tip - base
    length = np.linalg.norm(d)
    d = d / length
    across = V * 0.5 * width * (0.7 + 0.3 * smooth(0, 0.35, T))
    rim = depth * width * (1 - np.clip(1 - np.abs(V) ** 2.2, 0, 1) ** (1 / 2.2))
    along = T * length - T**2 * rim
    return base + along[..., None] * d + across[..., None] * [d[1], -d[0]], T, V


def add_covert(st, rng, base, tip, width, tiles, s, side, row, nl=5, nw=4, zfun=None):
    xy, T, V = rounded(base, tip, width, nl, nw)
    zfun = zfun or (lambda q: wing_z(q, side))
    lift = (0.01 + 0.025 * row) * (1 - T) + (0.09 + 0.022 * row) * T
    lift = lift + 0.015 * V - 0.03 * V**2 * T + rng.normal(0, 0.008) * T
    st.add(
        np.concatenate([xy, (zfun(xy) + side * lift)[..., None]], -1),
        tile_uv(tiles[rng.integers(len(tiles))], T, V * 0.5 + 0.5),
        T,
        s,
        side < 0,
        skin_normals(zfun, xy, side, 6.0),
    )
