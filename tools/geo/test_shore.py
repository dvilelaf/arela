"""The shore field on made-up coasts, and the seams of the real one."""

import pytest

np = pytest.importorskip("numpy")
for needed in ("scipy", "pyproj", "PIL"):
    pytest.importorskip(needed)

import build
import shore

AREA = (0, -2000, 2000, 0, 20)


def test_a_slower_sea_near_the_beach_turns_the_swell_towards_it():
    es, _ = np.meshgrid(*build.centres(AREA))
    depth = np.maximum((2000 - es) / 20, 0.5)  # the beach is in the east
    path = shore.swell_paths(depth, np.full(es.shape, 99.0), AREA, shore.AHEAD)
    south, east = np.gradient(path, 20)
    deep, shallow = np.s_[40:60, 5], np.s_[40:60, 95]
    # In the open the swell goes to the south-east as it came; at the beach, almost to the east.
    np.testing.assert_allclose(east[deep] / south[deep], 1, atol=0.1)
    assert (east[shallow] / np.abs(south[shallow])).min() > 2.5
    assert (path - shore.plane(AREA, shore.AHEAD)).min() > -1


def test_the_swell_loses_its_height_behind_a_cape():
    es, ns = np.meshgrid(*build.centres(AREA))
    land = (ns > -1000) & (ns < -900) & (es > 600)
    distance = build.signed_distance(land, 20)
    south = np.array([0.0, -1.0])
    path = shore.swell_paths(np.full(es.shape, 200.0), distance, AREA, south)
    flow = shore.carried(path, distance, 20, south)
    assert flow[60:80, 5:15].min() > 0.8  # beside it
    assert flow[56:60, 70:].max() < 0.15  # behind it


def test_only_where_two_fronts_meet_the_swell_fades():
    es, ns = np.meshgrid(*build.centres((0, 0, 1600, 1600, 8)))
    away = np.full(es.shape, 500.0)
    # Two fronts, each 30 degrees off the north, that meet at east 800.
    met = shore.crossed(ns * np.cos(0.52) + np.abs(es - 800) * -np.sin(0.52), away, 8)
    assert met[:, 98:102].min() > 0.9
    assert met[:, :60].max() < 0.01
    # A bay that turns the swell in an arc of 400 m keeps it.
    arc = shore.crossed(np.hypot(es - 800, ns + 400), away, 8)
    assert arc.max() < 0.05


def test_a_beach_makes_no_shoal_far_out():
    away = np.array([50.0, 150, 400, 900])
    out = shore.felt(np.full(4, 30.0), np.ones(4), away)
    assert out[:2] == pytest.approx(0.1 + shore.beach(away[:2]))
    assert (out[2:] == 30).all()
    assert (
        shore.felt(np.full(4, 1.0), np.ones(4), away) <= 1
    ).all()  # a shallow bay stays


def test_the_shoreline_has_no_steps():
    es, ns = np.meshgrid(*build.centres((0, 0, 400, 400, 4)))
    real = (ns - 0.3 * es - 100) / np.hypot(1, 0.3)
    out = shore.smooth_distance(real < 0, 4)
    near = np.s_[10:-10, 10:-10]
    at = np.abs(real[near]) < 20
    assert np.abs(out[near] - real[near])[at].max() < 1.2  # pixels of 4 m


def test_the_swell_does_not_go_up_a_river():
    es, ns = np.meshgrid(*build.centres((0, 0, 1600, 1600, 8)))
    river = np.abs(ns - 800) < 16
    away = build.signed_distance((es > 600) & ~river, 8)
    share = shore.ashore(away, 8)
    assert share[:, :70].min() == 1  # the bay and its beaches
    assert share[river & (es > 800)].max() == 0


@pytest.fixture(scope="module")
def field():
    if not (shore.OUT / "near.u16").exists():
        pytest.skip("no baked shore")
    side = shore.SIDE
    texels = np.memmap(shore.OUT / "near.u16", "<u2", "r").reshape(-1, side, side, 8)
    tiles = np.fromfile(shore.OUT / "tiles.f32", "<f4").reshape(-1, 4)
    return texels, tiles


def test_neighbour_tiles_share_their_borders(field):
    texels, tiles = field
    at = {(int(c), int(r)): i for i, (c, r, _, _) in enumerate(tiles)}
    checked = 0
    for (c, r), i in at.items():
        if (j := at.get((c + 1, r))) is None:
            continue
        left, right = (texels[i, 1:-1, -2:] / 65535, texels[j, 1:-1, :2] / 65535)
        for channel, span in ((0, 240), (1, 80), (3, 4), (6, 1), (7, 1)):
            gap = np.abs(left[..., channel] - right[..., channel]).max() * span
            assert gap < 0.01 * span, (c, r, channel)
        extra = [
            x[..., 2] * tiles[k, 3] + tiles[k, 2] for x, k in ((left, i), (right, j))
        ]
        assert np.abs(extra[0] - extra[1]).max() < 0.5, (c, r)
        checked += 1
    assert checked > 100
