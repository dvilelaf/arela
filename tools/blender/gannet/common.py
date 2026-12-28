"""Shared helpers of the gannet: units, curves, texture atlas and mesh accumulator.

Units are centimetres. The bird faces +X, its left is +Y, Z is up. X is measured from the middle
of the bird (bill tip +47.5, tail tip -47.5); build.py moves the origin to COM_X.
"""

import numpy as np

COM_X = 4.0
ATLAS = 2048


def curve(xs, ys):
    """Smooth interpolation through points (cubic Hermite, clamped at the ends)."""
    xs, ys = np.asarray(xs, float), np.asarray(ys, float)
    slope = np.diff(ys, axis=0) / np.diff(xs).reshape((-1,) + (1,) * (ys.ndim - 1))
    m = np.concatenate([slope[:1], (slope[:-1] + slope[1:]) / 2, slope[-1:]])

    def f(x):
        x = np.clip(np.asarray(x, float), xs[0], xs[-1])
        i = np.clip(np.searchsorted(xs, x, side="right") - 1, 0, len(xs) - 2)
        h = xs[i + 1] - xs[i]
        t = (x - xs[i]) / h
        if ys.ndim > 1:
            h, t = h[..., None], t[..., None]
        return (
            (2 * t**3 - 3 * t**2 + 1) * ys[i]
            + (t**3 - 2 * t**2 + t) * h * m[i]
            + (-2 * t**3 + 3 * t**2) * ys[i + 1]
            + (t**3 - t**2) * h * m[i + 1]
        )

    return f


def smooth(a, b, x):
    t = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


# texture atlas
# name -> (x, y, width, height) in pixels, y from the bottom. The body takes the upper half.
TILES = {"body": (0, 1024, 2048, 1024)}
_names = [
    "prim_top0",
    "prim_top1",
    "prim_top2",
    "prim_top3",
    "prim_und0",
    "prim_und1",
    "sec_top0",
    "sec_top1",
    "sec_top2",
    "sec_und0",
    "sec_und1",
    "tail_top0",
    "tail_top1",
    "tail_und",
    "cov_w0",
    "cov_w1",
    "cov_w2",
    "cov_w3",
    "cov_b0",
    "cov_b1",
    "cov_b2",
    "cov_g0",
    "cov_g1",
    "scap",
    "bill_up",
    "bill_low",
    "foot",
    "leg",
]
for _i, _n in enumerate(_names):
    TILES[_n] = ((_i % 4) * 512, 1024 - 128 * (_i // 4 + 1), 512, 128)
TILES["arm"] = (0, 0, 1024, 128)
TILES["eye"] = (1024, 0, 128, 128)
TILES["mouth"] = (1152, 0, 128, 128)


def tile_uv(name, a, b):
    """a, b in 0..1 inside the tile, with a 3 pixel margin."""
    x, y, w, h = TILES[name]
    m = 3
    return np.stack(
        [
            (x + m + np.asarray(a) * (w - 2 * m)) / ATLAS,
            (y + m + np.asarray(b) * (h - 2 * m)) / ATLAS,
        ],
        -1,
    )


class Mesh:
    def __init__(self):
        self.verts, self.uvs, self.faces, self.weights, self.normals, self.n = (
            [],
            [],
            [],
            [],
            [],
            0,
        )

    def grid(self, pts, uv, weights, flip=False, normals=None):
        """pts (r, c, 3), uv (r, c, 2), weights: {bone: scalar or (r, c)}.

        normals (r, c, 3) are added to the unit normals of the geometry to soften its shading."""
        r, c = pts.shape[:2]
        o = self.n
        self.verts.append(pts.reshape(-1, 3))
        self.uvs.append(uv.reshape(-1, 2))
        self.weights.append(
            {b: np.broadcast_to(w, (r, c)).reshape(-1) for b, w in weights.items()}
        )
        self.normals.append(
            np.zeros((r * c, 3)) if normals is None else normals.reshape(-1, 3)
        )
        self.n += r * c
        i, j = np.meshgrid(np.arange(r - 1), np.arange(c - 1), indexing="ij")
        a = (o + i * c + j).ravel()
        q = np.stack([a, a + 1, a + c + 1, a + c], -1)
        self.faces.append(q[:, ::-1] if flip else q)

    def arrays(self, bones):
        w = np.zeros((self.n, len(bones)))
        o = 0
        for v, d in zip(self.verts, self.weights):
            for b, x in d.items():
                w[o : o + len(v), bones.index(b)] = x
            o += len(v)
        return (
            np.concatenate(self.verts),
            np.concatenate(self.uvs),
            np.concatenate(self.faces),
            w,
            np.concatenate(self.normals),
        )
