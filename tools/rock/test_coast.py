import bed
import coast
import homes
import numpy as np
import pytest
import town
import works


class Slope(coast.Fields):
    """A coast that rises to the east at 45 degrees from the shoreline at east 512."""

    def __init__(self):
        n = 5 * 128
        east = np.arange(n) * 4 + 2.0
        self.flat = np.tile((east - 512) * 1.0, (n, 1)).astype("f4")
        self.meta = {"cell_m": 4, "width": n, "height": n}
        self.meta |= {"east0_m": 50002.0, "north0_m": 52558.0}
        self.west, self.south, self.top = 50000.0, 50000.0, 52560.0
        self.start = np.array([self.west, self.south])
        self.height = coast.ndimage.spline_filter(self.flat, 3, output=np.float32)
        self.shore = np.tile(512 - east, (n, 1)).astype("f4")
        pixels = 1024
        self.cover = np.zeros((pixels, pixels, 4), "u1")
        self.photo = np.full((pixels, pixels, 3), 150, "u1")
        self.limo_meta = {}
        north = np.arange(50000, 52560, 3.0)
        self.decked = np.column_stack([0 * north + 50800, north, 0 * north + 3.5])
        self.tiles = self.wanted()


@pytest.fixture(scope="module")
def fields():
    return Slope()


def test_the_strip_follows_the_shoreline(fields):
    columns = {c for c, _ in fields.tiles}
    assert min(columns) == 1 and max(columns) == 2
    assert {r for _, r in fields.tiles} == set(range(5))


def test_the_invented_relief_is_bounded_and_repeats(fields):
    ground = coast.Ground(fields, 1, 2)
    xy = np.random.default_rng(1).uniform(0, 512, (4000, 2)) + [50512, 51024]
    position, normal, _ = ground.measured(xy)
    plain = fields.at(fields.height, *position[:, :2].T, 4, 3)
    off = abs(position[:, 2] - plain) * normal[:, 2]
    land = plain > 12
    assert off[land].max() < 6.5 and off[land].mean() > 0.3
    again = coast.Ground(fields, 1, 2).measured(xy)[0]
    assert np.array_equal(position, again)


def test_nothing_is_invented_on_a_road_with_a_deck(fields):
    ground = coast.Ground(fields, 1, 2)
    east, north = np.meshgrid(np.linspace(50796, 50804, 9), np.arange(51030, 51530, 3))
    xy = np.column_stack([east.ravel(), north.ravel()])
    found = coast.relief.detail(ground, xy)[0]
    plain = fields.at(fields.height, *found[:, :2].T, 4, 3)
    assert abs(found[:, 2] - plain).max() < 0.05


def test_neighbours_agree_on_their_border(fields):
    xy = np.column_stack([np.linspace(50520, 51000, 200), np.full(200, 51536.0)])
    south, north = (coast.Ground(fields, 1, row) for row in (2, 3))
    assert np.allclose(south.measured(xy)[0], north.measured(xy)[0], atol=1e-3)
    assert np.allclose(south.spacing(xy), north.spacing(xy), atol=1e-3)


def test_the_outer_border_is_the_measured_ground(fields):
    ground = coast.Ground(fields, 2, 2)
    xy = np.column_stack([np.full(100, 51535.0), np.linspace(51030, 51500, 100)])
    plain = fields.at(fields.height, *xy.T, 4, 3)
    assert np.allclose(ground.measured(xy)[0][:, 2], plain, atol=0.05)


def test_a_house_is_closed_over_its_footprint():
    shape = town.Shape()
    ring = np.array([[0, 0], [12, 0], [12, 8], [0, 8]], float)
    paint = ("tile", 1.0)
    homes.house(shape, ring, 2, np.full(4, 30.0), paint, np.random.default_rng(1))
    tile = shape.tile()
    high = tile["position"][:, 2]
    assert high.min() == pytest.approx(28.5) and 36 < high.max() < 40
    # Seen from above, the roof covers the footprint: its area in plan is not smaller.
    corners = tile["position"][tile["triangles"]]
    up = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])[:, 2]
    assert up[up > 0].sum() / 2 > 96


def test_ears_cover_a_polygon_with_a_corner_inwards():
    ring = np.array([[0, 0], [6, 0], [6, 6], [3, 2], [0, 6]], float)
    faces = homes.ears(ring)
    assert sum(homes.area_of(ring[list(f)]) for f in faces) == pytest.approx(
        homes.area_of(ring)
    )


def test_trees_stand_as_tall_as_they_say():
    for kind, tall in enumerate(town.TALL):
        tile = town.tree(kind)
        assert 0.9 * tall < tile["position"][:, 2].max() < 1.25 * tall
        assert np.isfinite(tile["normal"]).all()


def test_the_relief_around_the_tiles_has_the_floor_that_works_has_dug():
    """Beyond the tile that ends at north -11264, in the ria of Cedeira, there is none."""
    west, top, n = -12848.0, -9600.0, 800
    east = west + 2 + 4 * np.arange(n)
    shore = np.tile(-10900 - east, (n, 1)).astype("f4")  # land to the east
    height = np.where(shore > 0, -1.9, 3).astype("f4")
    shares = np.zeros((1280, 1280, 4), "u1")
    works.sands(height, shore, shares, west, top)
    around = bed.halved(height)
    column = int((-11100 - west) // 8)
    row = int((top + 11264) // 8)
    assert abs(around[row - 1, column] - height[2 * row, 2 * column]) < 0.1
    assert around[row - 1, column] < -2.5


def test_the_relief_around_a_tile_meets_its_four_borders():
    """A tile in the middle of nine, over a floor of 6 m, higher on each side by another amount."""
    edges = np.full((257, 257), -6.0)
    edges[0], edges[-1], edges[1:-1, 0], edges[1:-1, -1] = -5, -4, -3, -2
    floor = np.full((3 * bed.SIDE, 3 * bed.SIDE), -6.0)
    out = bed.meet(floor, [(1, 1)], edges[None])
    a, b, middle = bed.SIDE, 2 * bed.SIDE, 3 * bed.SIDE // 2
    assert out[a - 1, middle] == pytest.approx(-5, abs=0.05)  # north
    assert out[b, middle] == pytest.approx(-4, abs=0.05)
    assert out[middle, a - 1] == pytest.approx(-3, abs=0.05)  # west
    assert out[middle, b] == pytest.approx(-2, abs=0.05)
    assert abs(out[: a - bed.REACH - 1] + 6).max() < 1e-9
    # The ground of the land is not touched.
    assert (bed.meet(-floor, [(1, 1)], -edges[None]) == -floor).all()
