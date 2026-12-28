"""The whole mesh of the gannet as arrays. Run alone, it writes what core/tools/gannet_preview.cpp reads:

python3 model.py <file>        with BIRD=<bird> for another
"""

import sys

import bird  # noqa: F401  its folder comes first
import body
import closed
import numpy as np
import rig
import tail
import wings
from common import ATLAS, COM_X, TILES, Mesh

SHIFT = np.array([COM_X, 0, 0])


def gannet():
    """Vertices, texture coordinates, faces, weights by rig.NAMES and soft normals."""
    m = Mesh()
    rng = np.random.default_rng(3)
    body.add_body(m)
    body.add_bill(m)
    body.add_eyes(m)
    tail.add_tail(m, rng)
    body.add_feet(m)
    for side in (1, -1):
        rig.add_wing(m, wings.wing_strips(rng), side)
        closed.add_closed(m, rng, side)
    v, uv, f, w, soft = m.arrays(rig.NAMES)
    w[w < 0.004] = 0
    assert (w > 0).sum(1).max() <= 4
    return v - SHIFT, uv, f, w / w.sum(1, keepdims=True), soft


def _grey(uv):
    """Dark for the flight feathers of the hand and the bill, light for the rest."""
    px, tone = uv * ATLAS, np.full(len(uv), 0.72)
    for name, (x, y, w, h) in TILES.items():
        dark = {
            "prim": 0.10,
            "cov_b": 0.12,
            "bill": 0.45,
            "eye": 0.05,
            "foot": 0.15,
            "leg_": 0.2,
        }
        for key, value in dark.items():
            if (name + "_").startswith(key):
                inside = (px >= [x, y]).all(1) & (px <= [x + w, y + h]).all(1)
                tone[inside] = value
                if key == "prim":  # the pale shaft, and no two feathers of one black
                    shaft = np.abs((px[:, 1] - y) / h - 0.5) < 0.02
                    tone[inside & shaft] = 0.30
                    tone[inside & ~shaft] += 0.03 * (ord(name[-1]) % 3)
    x, y, w, h = TILES["arm"]
    a, b = (px - [x, y] - 3).T / [[w - 6], [h - 6]]
    tone[
        (px >= [x, y]).all(1) & (px <= [x + w, y + h]).all(1) & (a > 0.80) & (b > 0.45)
    ] = 0.12
    return tone


def write(path):
    v, uv, f, w, soft = gannet()
    tri = np.concatenate([f[:, [0, 1, 2]], f[:, [0, 2, 3]]])
    a, b, c = (v[tri[:, k]] for k in range(3))
    face = np.cross(b - a, c - a)
    own = np.zeros_like(v)
    for k in range(3):
        np.add.at(own, tri[:, k], face)
    own = own / np.maximum(np.linalg.norm(own, axis=1, keepdims=True), 1e-9) + soft
    own /= np.maximum(np.linalg.norm(own, axis=1, keepdims=True), 1e-9)
    order = np.argsort(-w, axis=1)[:, :4]
    with open(path, "wb") as out:
        out.write(f"{len(rig.NAMES)} {len(v)} {len(tri)}\n".encode())
        for n, (_, head, _) in rig.BONES.items():
            h = np.array(head) - SHIFT
            out.write(f"{n} {h[0]} {h[1]} {h[2]}\n".encode())
        for a, kind in (
            (v, "<f4"),
            (own, "<f4"),
            (_grey(uv), "<f4"),
            (order, "<i4"),
            (np.take_along_axis(w, order, 1), "<f4"),
            (tri, "<i4"),
        ):
            out.write(a.astype(kind).tobytes())


if __name__ == "__main__":
    write(sys.argv[1])
