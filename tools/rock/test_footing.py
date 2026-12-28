"""What the bird stands on is what is drawn."""

import footing
import numpy as np


def sheet(height, side=16):
    """A square of ground in triangles of 1 m, moved off the samples."""
    line = np.arange(-1, side + 2) + 0.3
    x, y = np.meshgrid(line, line)
    at = np.stack([x, y, height(x, y)], -1)
    a, b, c, d = at[:-1, :-1], at[:-1, 1:], at[1:, :-1], at[1:, 1:]
    both = [np.stack([a, b, c], -2), np.stack([b, d, c], -2)]
    return np.concatenate([t.reshape(-1, 3, 3) for t in both])


def ground(height):
    return footing.footing(footing.surface(sheet(height), 16))[::2, ::2]


def test_on_a_slope_the_feet_touch_the_grass():
    x = np.tile(np.arange(17), (17, 1))
    slope = np.tan(np.radians(30))
    found = ground(lambda x, y: 100 + slope * x)
    assert np.abs(found - (100 + slope * x)).max() < 1e-6


def test_a_wall_keeps_the_bird_out():
    found = ground(lambda x, y: np.where(x > 8, 60.0, 0.0))
    assert (found[:, 9:] == 60).all()
    assert (found[:, 8] >= 58.9).all()  # the foot of the wall is not a hole
    assert (found[:, :6] == 0).all()


def test_the_highest_of_two_surfaces_counts():
    two = np.concatenate([sheet(lambda x, y: 0 * x), sheet(lambda x, y: 0 * x + 3)])
    assert (footing.footing(footing.surface(two, 16)) == 3).all()
