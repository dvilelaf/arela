"""One feather with a round rim: the columns of its mesh run from the root to the edge of the tip.

A feather that narrows to a point shows its corners where feathers overlap,
as the teeth of a saw. Here the last row of the mesh is the rim itself, an arc that may lean along
the edge of the wing, so a row of feathers ends in shallow scallops. The texture follows the shape:
u = 1 is the rim and v = +-1 the edges of the vanes, so bars and pale borders follow them too.
"""

import numpy as np
from common import smooth


def quill(
    base,
    tip,
    width,
    nl,
    nw,
    lead=0.45,  # share of the width in front of the shaft
    bow=0.0,
    root=0.65,  # width at the root, of the whole
    taper=0.0,  # how much narrower it is at the tip
    depth=0.55,  # of the round tip, in widths
    square=2.2,  # 2: an ellipse; more: squarer
    lean=0.0,  # slope of the rim, forwards along the feather towards the leading vane
    notch=(
        0.0,
        0.0,
    ),  # how much is cut from the outer half of the (trailing, leading) vane
):
    base, tip = np.asarray(base, float), np.asarray(tip, float)
    q = np.linspace(0, 1, nl + 1)
    t = 1 - (1 - q) ** 1.35
    v = np.sin(np.linspace(-1, 1, nw + 1) * np.pi / 2)
    T, V = np.meshgrid(t, v, indexing="ij")
    d = tip - base
    length = np.linalg.norm(d)
    d = d / length
    n = np.array([d[1], -d[0]])  # towards the leading vane
    half = np.where(V > 0, lead, 1 - lead) * width
    cut = np.where(V > 0, notch[1], notch[0]) * smooth(0.52, 0.72, T)
    grow = (root + (1 - root) * smooth(0, 0.35, T)) * (1 - taper * smooth(0.35, 1, T))
    across = V * half * grow * (1 - cut)
    rim = depth * width * (1 - np.clip(1 - np.abs(V) ** square, 0, 1) ** (1 / square))
    along = T * length + T**2 * (lean * across - rim)
    xy = base + along[..., None] * d + across[..., None] * n
    xy = xy + (4 * T * (1 - T) * bow * length)[..., None] * n
    return xy, T, V


def lean_along(d, edge):
    """The lean of a rim so that it runs along the direction `edge`."""
    d, edge = np.asarray(d, float), np.asarray(edge, float)
    d = d / np.linalg.norm(d)
    return float(np.clip(edge @ d / (edge @ [d[1], -d[0]]), -1.2, 1.2))
