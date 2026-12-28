"""The hut of Herbeira over an invented slope."""

import garita
import numpy as np
import pytest
from town import Shape


def test_it_stands_on_the_highest_ground_under_it_with_its_ridge_at_the_perch():
    def slope(east, north):
        return 610 + 0.1 * (np.asarray(east) - garita.MIDDLE[0])

    shape = Shape()
    garita.build(shape, slope)
    corner = shape.tile()["position"]
    near = np.hypot(*(corner[:, :2] - garita.MIDDLE).T)
    floor = 610 + 0.1 * (garita.LONG * 0.39 + garita.WIDE * 0.92)
    # What lighthouse.cpp knows of it: its ridge, 4 m over the floor (the grass on it is higher).
    assert np.median(corner[near < 0.6, 2]) == pytest.approx(floor + 4.0, abs=0.1)
    # Its walls go into the ground on the lower side.
    assert corner[near < 5.2, 2].min() < 610 - 0.1 * 4.1
    assert corner[:, 2].max() < floor + 4.4
