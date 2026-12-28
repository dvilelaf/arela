"""The two kinds of feather of the wing of the peregrine: flight feather and covert."""

import numpy as np
from common import tile_uv
from feathers import skin_normals
from planform import wing_z
from quill import quill


def add_flight(st, rng, base, tip, width, nl, tiles, s, tilt=0.07, nw=6, **shape):
    """Flight feather: a top and an underside sheet, slightly cambered and tilted."""
    xy, T, V = quill(base, tip, width, nl, nw, **shape)
    z = (
        wing_z(xy, 0)
        + tilt * V * (1 - 0.3 * T)
        - 0.05 * V**2
        + rng.normal(0, 0.012) * T
    )
    z += 0.05 * (1 - np.abs(V)) ** 2  # shaft
    for k, off in ((0, 0.0), (1, -0.04 * (1 - V**2) - 0.006)):
        st.add(
            np.concatenate([xy, (z + off)[..., None]], -1),
            tile_uv(tiles[k][rng.integers(len(tiles[k]))], T, V * 0.5 + 0.5),
            T,
            s,
            bool(k),
            skin_normals(lambda q: wing_z(q, 0), xy, -1 if k else 1, 3.0),
        )


def add_covert(
    st, rng, base, tip, width, tiles, s, side, row, nl=4, nw=6, zfun=None, **shape
):
    xy, T, V = quill(base, tip, width, nl, nw, **{"depth": 0.42, **shape})
    zfun = zfun or (lambda q: wing_z(q, side))
    lift = (0.01 + 0.018 * row) * (1 - T) + (0.075 + 0.016 * row) * T
    lift = lift + 0.012 * V - 0.03 * V**2 * T + rng.normal(0, 0.008) * T
    st.add(
        np.concatenate([xy, (zfun(xy) + side * lift)[..., None]], -1),
        tile_uv(tiles[rng.integers(len(tiles))], T, V * 0.5 + 0.5),
        T,
        s,
        side < 0,
        skin_normals(zfun, xy, side, 5.0),
    )
