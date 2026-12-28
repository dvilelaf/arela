"""The pipeline on small synthetic coasts, and the real rasters against known heights."""

import pytest

np = pytest.importorskip("numpy")
for needed in ("scipy", "pyproj", "PIL", "laspy"):
    pytest.importorskip(needed)

import build
import lidar
import look
import measure
import sources


def test_reads_the_multipart_ascii_grid():
    text = "\n--wcs\nContent-Type: x\n\nncols 3\nnrows 2\nxllcorner 5\nyllcorner 6\ncellsize 5.0\n"
    grid = sources.parse_asc(text + " 1.5 2 3\n -4 5 6.25\n\n--wcs--\n")
    assert grid.tolist() == [[1.5, 2, 3], [-4, 5, 6.25]]


def test_distance_is_positive_over_the_sea_and_metric():
    land = np.zeros((5, 10), bool)
    land[:, :4] = True
    row = build.signed_distance(land, 4)[2]
    assert row[3] == -2 and row[4] == 2
    assert row[0] == -14 and row[9] == 22


def test_floor_starts_at_the_shore_and_goes_down_to_the_depth():
    distance = np.array([[-50, -2, 2, 50, 5000]], "f4")
    height = build.with_sea_floor(
        np.array([[80, 0, 3, 0, 0]], "f4"), distance, np.float32(30)
    )[0]
    assert (
        height[0] == 80 and height[1] > 0
    )  # land without data is not left at sea level
    assert -2 < height[2] < 0
    assert height[2] > height[3] > height[4]
    assert height[4] == pytest.approx(-30.1, abs=0.01)


def test_shoreline_encloses_land_even_where_the_model_says_zero():
    dry = np.zeros((20, 20), bool)
    dry[:, 6:] = True  # columns 4 and 5 are a flat beach at height 0
    line = np.array([(3.0, 100.0), (3.0, -100.0)])
    land = build.shore_mask([line], dry, east0=0, north0=19, cell=1)
    assert land[10, 4] and land[10, 19] and not land[10, 2]


def test_specks_are_sea_and_rocks_stay():
    land = np.zeros((9, 9), bool)
    land[1, 1] = True
    land[4:7, 4:7] = True
    assert build.drop_specks(land, 4).sum() == 9


def grid(values, cell):
    return sources.Grid(values.astype("f4"), 0.0, 200.0, cell)


def test_trees_are_removed_from_flat_ground_but_cliffs_are_left_alone():
    trees = np.zeros((80, 80))
    trees[30:50, 30:50] = 8
    ground = build.bare(grid(100 + trees[::2, ::2], 5.0), grid(trees, 2.5)).data
    assert abs(ground - 100).max() < 2
    cliff = np.arange(40) * 10.0 * np.ones((40, 1))
    np.testing.assert_array_equal(
        build.bare(grid(cliff, 5.0), grid(trees, 2.5)).data, cliff
    )


def test_fine_raster_meets_the_coarse_one_at_its_border():
    coarse_area, area = (0, 0, 400, 400, 16), (96, 96, 288, 288, 4)
    ces, cns = np.meshgrid(*build.centres(coarse_area))
    es, ns = np.meshgrid(*build.centres(area))
    coarse = (0.3 * ces + 0.1 * cns).astype("f4")
    fine = build.match_border(
        np.full(es.shape, 7.0, "f4"), area, coarse, coarse_area, 40
    )
    np.testing.assert_allclose(fine[0], (0.3 * es + 0.1 * ns)[0], atol=1e-3)
    assert fine[24, 24] == 7


@pytest.fixture
def cloud(monkeypatch):
    """120 x 60 m: sea, a wall of rock taken for a building, and a heath with a tree."""
    for name, value in {"WEST": 0, "SOUTH": 0, "EAST": 120, "NORTH": 60}.items():
        monkeypatch.setattr(lidar, name, value)
    x, y = (
        a.ravel()
        for a in np.meshgrid(np.arange(0.1, 120, 0.4), np.arange(0.1, 60, 0.4))
    )
    points = np.zeros(len(x), lidar.POINT)
    points["x"], points["y"] = x, y
    wall = np.clip((x - 40) * 2.5, 0, 50)
    points["z"] = np.where(x < 40, 0.7, 5 + wall)
    points["red"], points["nir"] = 100, np.where(x > 60, 180, 100)
    points["kind"] = np.where(x < 40, lidar.WATER, np.where(x < 60, 6, lidar.GROUND))
    tree = np.hypot(x - 90, y - 30) < 5
    odd = np.arange(len(x)) % 3 > 0  # one point in three goes through the leaves
    points["z"][tree & odd] += 6
    points["kind"][tree & odd] = 5
    foam = (np.hypot(x - 20, y - 30) < 8) & odd
    points["z"][foam], points["kind"][foam] = 1.5, 1
    return points


def test_lidar_keeps_the_rock_and_drops_trees_and_foam(cloud):
    good, height, water = lidar.solid(cloud)
    assert height[30, 50] == pytest.approx(
        5 + 10.5 * 2.5, abs=1.5
    )  # taken for a building
    assert abs(height[25:35, 80:100] - 55).max() < 0.2  # no tree
    assert water[:, :38].all() and not water[:, 42:].any()
    rock = (cloud["x"] > 44) & (cloud["x"] < 56)
    assert good[rock].mean() > 0.95 and not good[cloud["kind"] == 5].any()


def test_wall_and_lift_slope_of_a_known_cliff():
    # Sea to the west; a 50 degree slope 1 km long that looks to the west-north-west.
    rows, cols = np.indices((300, 300)) * 4.0
    inland = (cols * np.cos(0.4) + rows * np.sin(0.4)) - 400
    height = np.clip(inland * 1.2, -10, 400)
    distance = -inland
    best = build.wall(height, distance, 4, 200)
    assert best.max() == pytest.approx(240, abs=8)
    assert measure.lift_slope(height, distance, 4) > 700
    assert look.slope(height, 4)[150, 100] == pytest.approx(50.2, abs=0.5)


def test_steep_is_rock_and_sea_is_water():
    photo = look.Image.new("RGB", (30, 30), (110, 130, 80))
    height = np.zeros((30, 30))
    height[:, 20:] = np.arange(10) * 8.0
    distance = np.full((30, 30), -5.0)
    distance[:, :10] = 5
    mask = look.classes(photo, height, distance, 4)
    assert (
        mask[5, 5] == look.WATER
        and mask[5, 15] == look.GRASS
        and mask[5, 25] == look.ROCK
    )


real = pytest.mark.skipif(
    not (build.DERIVED / "limo_1m.json").exists(), reason="run tools/geo/run first"
)


def highest(name, east, north, reach):
    height, meta = build.load(name)
    row = round((meta["north0_m"] - north) / meta["cell_m"])
    col = round((east - meta["east0_m"]) / meta["cell_m"])
    r = round(reach / meta["cell_m"])
    return height[max(row - r, 0) : row + r, max(col - r, 0) : col + r].max()


@real
@pytest.mark.parametrize("name", ["core_4m", "coast_16m"])
def test_herbeira_has_its_known_height_in_its_place(name):
    assert 610 < highest(name, -1862, -3349, 300) < 625


@real
def test_lidar_raster_agrees_with_the_older_ground_model_on_gentle_land():
    new, old = (build.load(name)[0] for name in ("limo_1m", "limo_1m_5mbase"))
    gentle = (look.slope(build.ndimage.gaussian_filter(old, 5), 1) < 20) & (old > 100)
    # Only where the old one is a ground model: further north it came from the surface model.
    gentle[:800] = False
    assert abs(np.median((new - old)[gentle])) < 0.4


@real
def test_garita_do_limo_has_the_height_of_the_ign_map():
    assert highest("limo_1m", 920, -780, 120) == pytest.approx(554, abs=2)


@real
@pytest.mark.parametrize("name", build.AREAS)
def test_rasters_have_no_holes(name):
    height, meta = build.load(name)
    distance, _ = build.load(name + "_coastdist")
    assert height.shape == distance.shape == (meta["height"], meta["width"])
    assert (
        np.isfinite(height).all()
        and np.isfinite(distance).all()
        and height.min() > -200
    )
    assert height[distance < -2 * meta["cell_m"]].min() > 0


@real
@pytest.mark.parametrize("names", [("limo_1m", "core_4m"), ("core_4m", "coast_16m")])
@pytest.mark.parametrize("suffix", ["", "_coastdist"])
def test_rasters_meet_at_their_borders(names, suffix):
    (fine, _), (coarse, _) = (build.load(name + suffix) for name in names)
    area, coarse_area = (build.AREAS[name] for name in names)
    met = build.match_border(fine, area, coarse, coarse_area, 1e-6)
    for side in (np.s_[0], np.s_[-1], np.s_[:, 0], np.s_[:, -1]):
        np.testing.assert_allclose(fine[side], met[side], atol=1e-2)
