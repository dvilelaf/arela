"""The beacon of Pedras de Media Mar."""

import baliza
import numpy as np
from town import Shape


def test_its_slab_is_where_the_bird_stands_and_its_colours_do_not_mix():
    shape = Shape()
    baliza.build(shape)
    tile = shape.tile()
    corner = tile["position"]
    away = np.hypot(*(corner[:, :2] - baliza.MIDDLE).T)
    slab = corner[(away > 2.5) & (away < 2.7) & (corner[:, 2] > 12), 2]
    assert slab.max() < baliza.TOP + 0.02
    # At the edges of the band there are corners of both colours, and no triangle crosses them.
    red = tile["colour"][:, 0] > 2 * tile["colour"][:, 2]
    high = corner[((away > 2.1) & (away < 2.35)), 2].reshape(-1, 3)
    for edge in (5.0, 9.8):
        ring = abs(corner[:, 2] - edge) < 1e-6
        assert 0.3 < red[ring].mean() < 0.7
        assert not ((high.min(1) < edge - 0.01) & (high.max(1) > edge + 0.01)).any()


def test_the_reef_ends_under_the_floor_of_the_sea():
    tile = baliza.reef()
    corner, faces = tile["position"], tile["triangles"]
    away = np.hypot(*(corner[:, :2] - baliza.MIDDLE).T)
    assert 0.5 < corner[away > 6, 2].max() < 3.5
    # The edges of only one triangle are the border of the mesh.
    edges = np.sort(np.concatenate([faces[:, [i, (i + 1) % 3]] for i in range(3)]), 1)
    once, times = np.unique(edges, axis=0, return_counts=True)
    assert corner[once[times == 1], 2].max(1).max() < baliza.FLOOR
