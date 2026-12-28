"""The joins between rasters on synthetic ground, and the real far rasters against known heights."""

import pytest

np = pytest.importorskip("numpy")
for needed in ("scipy", "pyproj", "PIL"):
    pytest.importorskip(needed)

import build
import far

FINE = (-960, -960, 960, 960, 60)
COARSE = (-4800, -4800, 4800, 4800, 240)


def ground(area):
    es, ns = np.meshgrid(*build.centres(area))
    return es, ns


def test_the_coarse_raster_takes_the_fine_one_and_meets_it_without_a_step():
    es, ns = ground(COARSE)
    fine = (0.02 * ground(FINE)[0] + 100).astype("f4")  # 100 m above the coarse one
    out = far.surround((0.02 * es).astype("f4"), COARSE, fine, FINE, 1500)
    inside = far.outside_box(es, ns, FINE) == 0
    np.testing.assert_allclose(out[inside], 0.02 * es[inside] + 100, atol=0.1)
    far_away = far.outside_box(es, ns, FINE) > 1500
    np.testing.assert_allclose(out[far_away], 0.02 * es[far_away], atol=0.1)
    assert abs(np.diff(out, axis=1)).max() < 40  # the 100 m die out, they do not jump


def test_the_sea_gets_a_floor_and_a_distance():
    es, _ = ground(COARSE)
    depth = (np.full((2, 2), 50.0), (-12.0, 48.0, 8.0))
    height, distance = far.with_sea(np.where(es < 0, 30, 0).astype("f4"), COARSE, depth)
    assert (height[:, 0] == 30).all() and (distance[:, 0] < 0).all()
    assert (distance[:, -1] > 4000).all()
    np.testing.assert_allclose(height[:, -1], -50.1, atol=0.01)


def test_the_photo_loses_its_white_sea_and_clouds():
    photo = np.full((40, 40, 3), 90, "u1")
    photo[:, 20:] = 255  # the service's sea
    photo[5:8, 5:8] = 250  # a cloud on land
    distance = np.where(np.arange(40) < 20, -100.0, 100.0) * np.ones((40, 1))
    out = np.array(far.recolour(far.Image.fromarray(photo), distance.astype("f4"), 120))
    assert (out[:, 20:] == far.WATER).all()
    assert abs(out[6, 6].astype(int) - 90).max() <= 2


real = pytest.mark.skipif(
    not (build.DERIVED / "far_240m.json").exists(),
    reason="run tools/geo/far.py first",
)


def highest(name, east, north, reach):
    height, meta = build.load(name)
    row = round((meta["north0_m"] - north) / meta["cell_m"])
    col = round((east - meta["east0_m"]) / meta["cell_m"])
    r = round(reach / meta["cell_m"])
    return height[row - r : row + r + 1, col - r : col + r + 1].max()


@real
@pytest.mark.parametrize(
    ("name", "east", "north", "metres"),
    [
        ("mid_60m", -1862, -3349, 613),  # Herbeira
        ("far_240m", -1862, -3349, 613),
        ("far_240m", 27084, -31768, 1032),  # O Xistral
    ],
)
def test_known_heights_are_in_their_places(name, east, north, metres):
    # A mean over a wide cell takes the point off a summit.
    assert metres - 45 < highest(name, east, north, 1500) < metres + 5


@real
def test_far_reaches_110_km_around_the_coast_with_sea_in_it():
    west, south, east, north, _ = far.FAR
    assert west <= -12396 - 110_000 and east >= 3944 + 110_000
    assert south <= -12361 - 110_000 and north >= 2093 + 110_000
    height, meta = build.load("far_240m")
    assert height.shape == (meta["height"], meta["width"])
    assert np.isfinite(height).all()
    assert (height[: meta["height"] // 3] < 0).all()  # the Atlantic to the north


@real
@pytest.mark.parametrize(
    ("fine", "coarse"), [("coast_16m", "mid_60m"), ("mid_60m", "far_240m")]
)
def test_rasters_meet_at_their_borders(fine, coarse):
    areas = far.AREAS | {"coast_16m": build.COAST}
    inner, outer = build.load(fine)[0], build.load(coarse)[0]
    es, ns = np.meshgrid(*build.centres(areas[fine]))
    step = far.at(outer, areas[coarse], es, ns) - inner
    edge = np.concatenate([step[0], step[-1], step[:, 0], step[:, -1]])
    assert np.sqrt((edge**2).mean()) < 5
