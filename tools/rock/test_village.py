"""Roads, rivers, quays, houses and lights over small invented grounds."""

import subprocess
import sys
from pathlib import Path

import harbour
import homes
import landmarks
import numpy as np
import pytest
import solids
import streets
import village
import works
from town import Shape

with_models = pytest.mark.skipif(
    bool(landmarks.MISSING), reason="David's models are not in the public repository"
)

SIDE, CELL = 200, 4.0  # a square of 800 m with its corner at the origin
TOP = SIDE * CELL


def plain(up):
    return np.full((SIDE, SIDE), up, "f4")


def height_at(raster, east, north):
    return raster[int((TOP - north) / CELL), int(east / CELL)]


def level_ground(up):
    return lambda east, north: np.full(np.shape(east), up, float)


def corners(shape):
    tile = shape.tile()
    return tile["position"][tile["triangles"]]


def river_down_a_slope():
    line = [(400, 700, 10), (400, 100, 20)]
    return works.River(line, lambda east, north: 0.2 + 0.004 * (north - 100))


def test_a_river_never_climbs_and_stays_over_the_waves_until_its_mouth():
    river = river_down_a_slope()
    assert (np.diff(river.level) <= 1e-9).all()
    assert river.level[:-20].min() >= 0.55
    assert river.level[-1] < 0  # it meets the sea


def test_a_river_has_one_bed_and_dry_banks():
    river, ground = river_down_a_slope(), plain(3.0)
    works.dig(ground, river, 0.0, TOP)
    for (east, north, _), level in zip(river.points[:-20:10], river.level[::10]):
        assert height_at(ground, east, north) < level - 0.4
        assert height_at(ground, east + 24, north) > level
        assert height_at(ground, east + 90, north) == 3.0


def test_flats_lower_than_the_river_get_a_bank():
    ground = plain(0.2)
    river = works.River([(400, 700, 10), (400, 100, 20)], level_ground(0.2))
    works.dig(ground, river, 0.0, TOP)
    assert height_at(ground, 420, 400) > river.level[50]


def test_the_street_beside_the_quay_wall_of_a_river_is_level(monkeypatch):
    river, ground = river_down_a_slope(), plain(3.0)
    monkeypatch.setattr(works, "WALLED", tuple(river.points[0, :2]))
    works.dig(ground, river, 0.0, TOP)
    row = ground[100]
    edge = 400 + river.half[len(river.half) // 2]
    at = lambda east: np.interp(east, (np.arange(SIDE) + 0.5) * CELL, row)
    assert at(edge) < river.level[len(river.level) // 2]  # the wall stands in the water
    assert at(edge + 8) == pytest.approx(3.0, abs=0.05)  # behind a walk of 5.5 m


def test_a_road_is_level_across_a_hillside():
    east = (np.arange(SIDE) + 0.5) * CELL
    ground = np.tile(east * 0.3, (SIDE, 1)).astype("f4")
    line = works.along([(400, 100, 120), (400, 700, 120)])
    works.shelf(ground, [(line, 8.0, True)], np.ones_like(ground), 0.0, TOP)
    row = ground[100]
    assert np.ptp(row[99:101]) < 0.4
    assert row[80] == pytest.approx(east[80] * 0.3)


def test_the_height_of_a_viaduct_does_not_lift_the_ground():
    ground = plain(5.0)
    line = works.along([(400, 100, 25), (400, 700, 25)])
    works.shelf(ground, [(line, 8.0, True)], np.ones_like(ground), 0.0, TOP)
    assert (ground == 5.0).all()


def test_a_road_with_a_deck_is_cut_into_a_slope_that_stands_over_it():
    ground = plain(5.0)
    line = works.along([(400, 100, 1.0), (400, 700, 1.0)])
    works.shelf(ground, [(line, 6.5, True)], np.ones_like(ground), 0.0, TOP)
    assert height_at(ground, 401, 400) == pytest.approx(1.0, abs=0.01)
    assert height_at(ground, 420, 400) == 5.0


def test_a_lane_that_climbs_beside_a_road_does_not_lift_the_ground_of_the_road():
    ground = plain(5.0)
    road = works.along([(400, 100, 5), (400, 700, 5)])
    lane = works.along([(405, 100, 6.8), (405, 700, 6.8)])
    several = [(road, 6.5, True), (lane, 5.2, True)]
    works.shelf(ground, several, np.ones_like(ground), 0.0, TOP)
    assert height_at(ground, 403, 400) == pytest.approx(5.0, abs=0.05)


def bridge_over(river, up):
    points = works.along([(340, 400, up), (460, 400, up)])
    ground = lambda east, north: np.where(abs(np.asarray(east) - 400) < 9, 0.0, up)
    return streets.Road(points, 6.0, True, ground, streets.trees_of([river]))


def test_a_road_crosses_a_river_on_a_bridge_over_its_water():
    road = bridge_over(river_down_a_slope(), 5.0)
    assert not road.bridge[0] and not road.bridge[-1]
    assert (road.up > 4.9).all()
    (span,) = streets.spans(road.bridge)
    shape = Shape()
    streets.bridge(shape, road, *span, np.random.default_rng(1))
    high = corners(shape)[..., 2]
    assert high.max() == pytest.approx(6.0, abs=0.1)
    assert high.min() > river_down_a_slope().level.max()  # room for the water


def test_a_hill_far_along_the_road_does_not_lift_its_bridge():
    def ground(east, north):
        east = np.asarray(east, float)
        hill = 110 * np.clip((east - 550) / 200, 0, 1)
        return np.where(abs(east - 400) < 45, 1.0, 9.0) + hill

    points = works.along([(200, 400, 9), (550, 400, 9), (750, 400, 119)])
    river = streets.trees_of([river_down_a_slope()])
    road = streets.Road(points, 7.5, True, ground, river)
    (span,) = streets.spans(road.bridge)
    assert streets.arched(road, *span) < 0.5
    assert road.up[slice(*span)] == pytest.approx(9, abs=0.5)


def test_no_bridge_that_arches_is_drawn_unless_it_is_in_the_list(monkeypatch):
    road = bridge_over(river_down_a_slope(), 5.0)
    (span,) = streets.spans(road.bridge)
    middle = road.plan[sum(span) // 2]
    road.up = road.up + 30 * np.exp(-(((road.plan[:, 0] - middle[0]) / 5) ** 2))
    random = np.random.default_rng(1)
    with pytest.raises(ValueError, match="rises"):
        streets.bridge(Shape(), road, *span, random)
    monkeypatch.setattr(streets, "ARCHED", (tuple(middle),))
    streets.bridge(Shape(), road, *span, random)


def test_a_road_lies_on_the_highest_ground_under_it():
    bumpy = lambda east, north: (
        10 + np.sin(np.asarray(east) / 7) + 0.2 * np.asarray(north)
    )
    points = works.along([(0, 0, 10), (90, 0, 10)])
    road = streets.Road(points, 5.0, True, bumpy, [])
    left, right = road.edge(2.5, 0.1), road.edge(-2.5, 0.1)
    for side in (left, right):
        assert (side[:, 2] > bumpy(side[:, 0], side[:, 1])).all()


def test_rocks_lie_on_the_side_of_the_sea_and_look_outwards():
    shape = Shape()
    line = [(0, 0), (60, 0)]  # the sea is to the south, on its right
    harbour.blocks(shape, line, (0, 12, 4, -2), np.random.default_rng(1), 2.0)
    faces = corners(shape)
    assert np.median(faces[..., 1]) < -3 and faces[..., 1].max() < 4
    middle = faces.reshape(-1, 36, 3).mean(1).repeat(12, 0)
    normal = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
    assert (((faces.mean(1) - middle) * normal).sum(1) >= 0).all()


def test_the_deck_of_a_quay_is_flat_and_covers_it():
    shape = Shape()
    ring = [(0, 0), (30, 0), (30, 20), (12, 20), (12, 8), (0, 8)]
    harbour.quay(shape, ring, 4.0, -4.0, harbour.PAVING, np.random.default_rng(1))
    faces = corners(shape)
    deck = faces[(faces[..., 2] == 4.0).all(1)]
    size = np.cross(deck[:, 1] - deck[:, 0], deck[:, 2] - deck[:, 0])[:, 2] / 2
    assert size.min() > 0 and size.sum() == pytest.approx(30 * 20 - 12 * 12)


@pytest.mark.parametrize("name", list(harbour.LIGHTS))
def test_every_light_has_its_lamp_where_the_lists_say(name):
    if name in landmarks.MISSING:
        pytest.skip("David's models are not in the public repository")
    east, north, lamp = harbour.LIGHTS[name]
    shape = Shape()
    if name in landmarks.PLACES:
        landmarks.add(shape, name)
    else:
        harbour.light(shape, name, level_ground(lamp - 8.0))
    tile = shape.tile()
    glass = tile["position"][tile["colour"][:, 3] == 0]
    near = np.hypot(*(glass[:, :2] - (east, north)).T) < 1.5
    assert glass[near, 2].min() <= lamp <= glass[near, 2].max() + 0.5


@with_models
def test_the_bird_starts_on_a_flat_clear_spot_of_robaleira():
    shape, perch = Shape(), landmarks.PERCH
    landmarks.add(shape, "robaleira")
    rail = corners(shape)
    landmarks.plate(shape)
    at = np.array([perch["east"], perch["north"], perch["up"]])
    # Its plate rests on the railing, and is flat.
    away = np.hypot(*(rail.reshape(-1, 3) - at)[:, :2].T)
    under = rail.reshape(-1, 3)[away < perch["flat_m"], 2]
    assert under.max() == pytest.approx(perch["up"] - 0.03, abs=0.02)
    faces = corners(shape)[len(rail) :]
    top = faces[(abs(faces[..., 2] - perch["up"]) < 1e-6).all(1)]
    size = np.cross(top[:, 1] - top[:, 0], top[:, 2] - top[:, 0])[:, 2] / 2
    assert size.sum() == pytest.approx(perch["flat_m"] ** 2)
    # Nothing stands where a bird of 0.9 m folds its wings, nor before its eyes.
    high = rail.reshape(-1, 3)
    high = (high[high[:, 2] > perch["up"] + 0.05] - at)[:, :2]

    def along(bearing):
        turn = np.radians(bearing)
        ahead = np.array([np.sin(turn), np.cos(turn)])
        return high @ ahead, high @ [ahead[1], -ahead[0]]

    ahead, side = along(perch["heading"])
    assert not ((abs(side) < 0.4) & (ahead > -0.5) & (ahead < 60)).any()
    # Nor between it and the camera, 2.2 m away.
    ahead, side = along(234)
    assert not ((abs(side) < 0.3) & (ahead > 0) & (ahead < 2.5)).any()


@pytest.mark.parametrize("name", list(landmarks.PLACES))
def test_the_models_of_david_keep_their_size_and_stand_where_they_are_placed(name):
    shape = Shape()
    landmarks.add(shape, name)
    east, north, up, _, _ = landmarks.PLACES[name]
    own = [v for k, v in landmarks.model(name).items() if k[-2:] != "|n"]
    own = np.concatenate([v.reshape(-1, 3) for v in own])
    made = corners(shape).reshape(-1, 3) - (east, north, up)
    assert made[:, 2].max() == pytest.approx(own[:, 2].max(), abs=1e-3)
    reach = np.hypot(*own[:, :2].T).max()
    assert reach - 1e-3 < np.hypot(*made[:, :2].T).max() < reach * 1.13


@pytest.mark.parametrize("kind", ["tile", "slate", "sheet", "metal", "terrace"])
def test_a_house_with_a_corner_inwards_is_covered(kind):
    ring = np.array([[0, 0], [14, 0], [14, 6], [7, 6], [7, 12], [0, 12]], float)
    shape = Shape()
    random = np.random.default_rng(3)
    homes.house(shape, ring, 2, np.full(6, 20.0), (kind, 1.0), random)
    faces = corners(shape)
    up = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])[:, 2] / 2
    high = faces[..., 2].min(1) > 24
    assert up[high & (up > 0)].sum() >= homes.area_of(ring) - 1e-6


def test_a_roof_is_of_tiles_unless_the_photograph_is_clearly_grey():
    dots = np.ones((20, 3))
    tiles, grey = dots * (0.75, 0.55, 0.47), dots * (0.60, 0.65, 0.68)
    shade = dots * (0.25, 0.30, 0.36)
    assert homes.roof_paint(tiles)[0] == "tile"
    assert homes.roof_paint(shade)[0] == "tile"
    assert homes.roof_paint(np.concatenate([shade, tiles[:12]]))[0] == "tile"
    assert homes.roof_paint(np.concatenate([grey, tiles[:3]]))[0] == "tile"
    assert homes.roof_paint(grey)[0] == "sheet"
    assert homes.roof_paint(np.concatenate([grey, tiles[:3]]), True)[0] == "sheet"
    assert homes.roof_paint(dots * (0.78, 0.82, 0.86))[0] == "metal"


def test_new_tiles_are_brighter_than_old_ones():
    dots = np.ones((20, 3))
    new = homes.roof_paint(dots * (0.80, 0.55, 0.45))[1]
    assert new > homes.roof_paint(dots * (0.62, 0.58, 0.55))[1] + 0.4


def test_quays_have_no_reefs_and_no_ground_over_their_deck():
    west, top = -12400.0, -10300.0
    shore = np.full((SIDE, SIDE), 120.0, "f4")
    ground, shares = plain(7.0), np.zeros((320, 320, 4), "u1")
    far = {"roads": [{"line": [[0, 0, 0], [9, 0, 0]], "width": 5, "paved": True}]}
    works.draw(ground, shore, shares, plain(1.0), west, top, far | {"rivers": []})
    row, col = int((top + 10850) / CELL), int((-12095 - west) / CELL)
    assert ground[row, col] < works.DECK - 1
    assert shares[int((top + 10900) / 2.5), int((-12130 - west) / 2.5), 3] == 255


def test_only_a_dip_between_two_banks_makes_a_viaduct():
    points = works.along([(0, 0, 30), (300, 0, 30)])
    dip = lambda east, north: 30 - 20.0 * (abs(np.asarray(east) - 150) < 50)
    low = lambda east, north: np.full(np.shape(east), 18.0)
    assert streets.Road(points, 6.0, True, dip, []).bridge.any()
    wrong = streets.Road(points, 6.0, True, low, [])
    assert not wrong.bridge.any() and wrong.up.max() == pytest.approx(18)


def test_a_wall_against_another_house_has_no_windows():
    ring = np.array([[0, 0], [12, 0], [12, 8], [0, 8]], float)

    def panes(shared):
        shape, random = Shape(), np.random.default_rng(1)
        ground = np.full(4, 20.0)
        homes.house(shape, ring, 3, ground, ("tile", 1.0), random, None, False, shared)
        tile = shape.tile()
        return tile["position"][tile["colour"][:, 3] == 0]

    assert (panes(None)[:, 1] < 0).any()
    south = panes(lambda place: place[1] < 0)
    assert len(south) and not (south[:, 1] < 0).any()


def test_rocks_are_dark_where_the_tide_wets_them():
    shape = Shape()
    random = np.random.default_rng(1)
    harbour.blocks(shape, [(0, 0), (80, 0)], (0, 14, 5, -2), random, 2.0)
    tile = shape.tile()
    up, light = tile["position"][:, 2], (tile["colour"][:, :3] ** 2).mean(1)
    assert np.median(light[up < 1]) < 0.35 * np.median(light[up > 4])


def test_no_bank_of_sand_breaks_the_surface_of_the_ria():
    west, top = -11600.0, -11100.0
    beach = np.linspace(-200, 596, SIDE)  # metres into the sea, from north to south
    shore = np.repeat(beach[:, None], SIDE, 1).astype("f4")
    height = np.random.default_rng(2).uniform(-0.8, 0.6, shore.shape).astype("f4")
    height[shore < -60] = 5.0
    shares = np.zeros((320, 320, 4), "u1")
    shares[..., 0] = 255
    works.sands(height, shore, shares, west, top)
    middle = height[:, SIDE // 2]
    assert (middle[shore[:, 0] > 8] < -0.3).all()
    assert (middle[shore[:, 0] < -12] > 0.3).all()
    assert (middle[shore[:, 0] < -60] == 5.0).all()


def test_a_road_that_meets_another_is_not_a_loose_end():
    def road(*points):
        return np.array([(*p, 0.0) for p in points], float), 5.2, True

    roads = [road((0, 0), (100, 0)), road((100, 4), (100, 90))]
    assert streets.loose_ends(roads) == [[True, False], [False, True]]


def test_without_the_models_of_david_the_coast_is_built_all_the_same(
    tmp_path, monkeypatch
):
    alone = tmp_path / "tools/rock/landmarks.py"
    alone.parent.mkdir(parents=True)
    alone.write_text(Path(landmarks.__file__).read_text())
    code = "import landmarks; assert not landmarks.PLACES and 'robaleira' in landmarks.MISSING"
    run = subprocess.run(
        [sys.executable, "-c", code],
        env={"PYTHONPATH": f"{alone.parent}:{Path(landmarks.__file__).parent}"},
        cwd=tmp_path,
        capture_output=True,
        text=True,
        check=True,
    )
    assert "Without David's models" in run.stderr

    monkeypatch.setattr(landmarks, "PLACES", {})
    monkeypatch.setattr(landmarks, "MISSING", ["robaleira", "chalana"])
    monkeypatch.setattr(landmarks, "ASSETS", tmp_path)
    shape = Shape()
    harbour.boats(shape, lambda east, north: east < 0, np.random.default_rng(1))
    assert len(corners(shape))
    assert solids.others()


def test_the_rocks_by_the_breakwater_have_relief():
    shape = Shape()
    landmarks.rocks(shape)
    faces = corners(shape)
    turned = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
    assert (turned[:, 2] > 0).all()
    for east, north, long, *_ in landmarks.ROCKS:
        near = np.hypot(*(faces.mean(1)[:, :2] - (east, north)).T) < long
        dry = faces[near].mean(1)[:, 2]
        assert dry.max() > 1 and dry[dry > 0].std() > 0.4


def test_a_river_raises_no_bank_in_the_sea_it_ends_in():
    ground = plain(-0.4)
    river = works.River([(400, 700, 10), (400, 100, 20)], level_ground(-0.4))
    works.dig(ground, river, 0.0, TOP)
    assert ground.max() < 0


def test_the_wall_of_the_sea_front_stands_in_the_water():
    west, top = -11600.0, -10300.0
    ground = np.full((SIDE, SIDE), 3.7, "f4")
    works.face_of_front(ground, west, top)
    middle = (np.array(works.FRONT[1]) + works.FRONT[2]) / 2

    def at(north):
        return ground[int((top - north) / CELL), int((middle[0] - west) / CELL)]

    assert at(middle[1] - 6) < 0
    assert at(middle[1] + 6) == pytest.approx(3.7)


def test_old_asphalt_covers_its_field_without_a_grid():
    shape, ring = Shape(), [(0, 0), (60, 0), (60, 40), (20, 40), (0, 20)]
    harbour.tarmac(shape, ring, 4.0, harbour.WORN, np.random.default_rng(1))
    faces = corners(shape)
    size = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])[:, 2] / 2
    assert size.min() > 0 and size.sum() == pytest.approx(homes.area_of(np.array(ring)))
    light = (shape.tile()["colour"][:, :3] / 255) ** 2
    assert 0.12 < light.min() and light.max() < 0.35


def test_the_water_of_the_river_meets_the_sea_under_the_last_bridge():
    river = works.River(works.TOWN_RIVER, lambda e, n: 0.3 + 0 * e)
    shape = Shape()
    streets.water(shape, river)
    assert corners(shape)[..., 1].min() > works.NEW_BRIDGE[1] - 12
    assert river.level[river.mouth] < 0


def test_the_breakwater_stands_in_deep_water():
    west, top = -12400.0, -10500.0
    side = SIDE
    ground = np.full((side, side), -0.4, "f4")
    works.foot_of_breakwater(ground, np.full((side, side), 30.0), west, top)

    def at(east, north):
        return ground[int((top - north) / CELL), int((east - west) / CELL)]

    assert at(-12130, -10940) < -4  # outside
    assert at(-12151, -10670) == pytest.approx(-0.4)  # by the castle
    assert at(-12060, -10900) == pytest.approx(-0.4)  # under the quay


@with_models
def test_the_rock_of_the_peixeira_has_relief_and_stays_whole():
    smooth = landmarks.model("pericoto")["roca"].astype(float)
    rough, normals, _ = landmarks.carve(smooth)
    moved = np.linalg.norm(rough - smooth, axis=2)
    assert moved.max() < 0.5 and moved.mean() > 0.05
    assert moved[(smooth[..., 2] > 6.35) | (smooth[..., 2] < 0.04)].max() < 1e-6
    # The same corner of two triangles goes to the same place.
    assert len(np.unique(rough.reshape(-1, 3).round(4), axis=0)) <= len(
        np.unique(smooth.reshape(-1, 3).round(3), axis=0)
    )
    assert np.linalg.norm(normals, axis=2).min() > 0.9


def test_blocks_of_flats_have_different_windows():
    def panes(east):
        shape, ring = Shape(), [(east, 0), (east + 24, 0), (east + 24, 14), (east, 14)]
        random = np.random.default_rng(1)
        homes.house(shape, np.array(ring, float), 5, np.zeros(4), ("tile", 0.5), random)
        glass = shape.tile()
        return (glass["colour"][:, 3] == 0).sum(), random.random()

    (one, after), (two, after_two) = panes(0), panes(100)
    assert one != two
    assert after == after_two  # the rest of the town stays as it was


def test_a_road_lies_level_with_the_ground_uphill_too():
    def hill(east, north):
        return 10 + 0.12 * np.asarray(east)

    points = works.along([(0, 0, 10), (300, 0, 46)])
    road = streets.Road(points, 6.5, True, hill, [])
    middle = road.edge(0, streets.LIFT)
    over = middle[5:-5, 2] - hill(*middle[5:-5, :2].T)
    assert 0 < over.min() and over.max() < 0.1


def laid(road, deck=True, town=False):
    """The faces of the deck of a road."""
    shape, count = Shape(), len(road.up)
    tiles = [(shape, np.ones(count - 1, bool))]
    flags = (np.full(count, x) for x in (deck, town))
    random = np.random.default_rng(1)
    streets.lay(tiles, road, random, lambda at: np.zeros((len(at), 3)), *flags)
    return corners(shape) if shape.position else np.zeros((0, 3, 3))


def test_a_lane_without_deck_leaves_no_mesh():
    points = works.along([(0, 0, 10), (300, 0, 10)])
    road = streets.Road(points, 3.0, False, level_ground(10.0), [])
    assert not len(laid(road, deck=False))


def rolling(east, north):
    """Ground with a step of 40 cm at 150 m."""
    east = np.asarray(east, float)
    return 20 + 3 * np.sin(east / 40) + 0.4 * (east > 150) + 0.01 * np.asarray(north)


def test_a_road_cut_in_pieces_is_one_road_without_steps_nor_kinks():
    line = works.along([(0, 0, 0), (120, 10, 0), (300, 0, 0)])
    line[:, 2] = rolling(*line[:, :2].T)
    middle = len(line) // 2
    around = np.zeros(len(line))
    pieces = [
        (line[: middle + 1], 7.0, True, (True, False), around[: middle + 1]),
        (line[middle:][::-1], 6.4, True, (True, False), around[middle:]),
    ]
    ((points, width, _, paved, loose, joints),) = streets.whole(pieces)
    assert loose == (True, True) and len(joints) == 1
    assert np.hypot(*np.diff(points[:, :2], axis=0).T).max() < 2
    road = streets.Road(points, width, paved, rolling, [])
    slope = np.degrees(np.arctan(np.diff(road.up) / road.step))
    assert abs(np.diff(slope)).max() < 2
    assert (road.up > rolling(*road.plan.T) - 0.02).all()


def test_a_road_ends_at_the_height_of_the_one_it_meets():
    main = works.along([(0, 0, 0), (200, 0, 0)])
    met = streets.Met()
    one = streets.Road(main, 7.0, True, rolling, [])
    met.add(one, np.ones(len(one.up), bool))
    side = works.along([(60, 0, 23), (60, 80, 23)])
    found = met.at(side)
    other = streets.Road(side, 5.0, True, rolling, [], found[:, :3])
    on = np.isfinite(found[:, 0])
    assert on[0] and not on[10:].any()
    assert abs(other.up[on] - found[on, 0]).max() < 0.01


def test_only_a_hand_of_edge_goes_beyond_the_asphalt_and_the_rest_goes_straight_down():
    points = works.along([(0, 0, 10), (100, 0, 10)])
    dip = lambda east, north: 10 - 0.1 * (abs(np.asarray(north)) > 3)
    faces = laid(streets.Road(points, 6.5, True, dip, []))
    assert abs(faces[..., 1]).max() == pytest.approx(3.25 + streets.EDGE, abs=0.02)
    rim = faces[abs(faces[..., 1]).max(1) > 3.5]
    assert rim[..., 2].min() < 8.9  # no gap under it


def test_a_pavement_grows_out_of_the_road_and_goes_back_into_it():
    points = works.along([(0, 0, 10), (100, 0, 10)])
    road = streets.Road(points, 6.5, True, level_ground(10.0), [])
    faces = laid(road, town=True).reshape(-1, 3)
    for from_end, most in ((0.5, 0.5), (3, 1.3), (30, streets.WALK + 0.02)):
        end = faces[np.minimum(faces[:, 0], 100 - faces[:, 0]) < from_end]
        assert abs(end[:, 1]).max() < 3.25 + most
    assert abs(faces[:, 1]).max() > 3.25 + streets.WALK - 0.02


def test_no_piece_of_deck_is_short():
    flags = np.zeros(100, bool)
    flags[10:15] = flags[40:62] = flags[64:80] = True
    assert streets.spans(streets.runs(flags, 3, 20)) == [(40, 79)]


def test_the_streets_of_a_village_lie_on_the_ground_and_only_main_roads_are_decks():
    line = works.along([(0, 0, 10), (300, 0, 10)])
    many = np.full(len(line), 12)
    street = streets.Road(line, 5.2, True, level_ground(10.0), [])
    main = streets.Road(line, 6.5, True, level_ground(10.0), [])
    assert not village.decked(street, many)[0].any()
    deck, town = village.decked(main, many)
    assert deck.all() and town.all()
    assert not village.decked(main, many // 3)[1].any()  # no pavement among fields


def test_over_a_hollow_a_road_has_a_bank_as_light_as_the_ground():
    def hollow(east, north):
        return 10 - 2.0 * np.exp(-(((np.asarray(east) - 100) / 4) ** 2))

    road = streets.Road(works.along([(0, 0, 10), (200, 0, 10)]), 6.5, True, hollow, [])
    shape, count = Shape(), len(road.up)
    tiles = [(shape, np.ones(count - 1, bool))]
    grass = lambda at: np.full((len(at), 3), 0.1)
    streets.lay(tiles, road, np.random.default_rng(1), grass, np.ones(count, bool))
    tile = shape.tile()
    away = abs(tile["position"][:, 1])
    bank = tile["position"][away > 3.25 + streets.EDGE + 0.1]
    assert len(bank) and abs(bank[:, 1]).max() < 3.25 + streets.EDGE + 6.1
    foot = np.unique(bank.round(3), axis=0)
    foot = foot[abs(foot[:, 1]) > abs(foot[:, 1]).max() - 0.05]
    assert (foot[:, 2] < hollow(*foot[:, :2].T) - 1).all()  # well into the ground
    assert (tile["normal"][away > 3.25 + streets.EDGE + 0.1][:, 2] > 0.99).all()


def crossing():
    """The faces of two roads that meet at a sharp angle on level ground, and their lines of paint."""
    far = 300 * np.array([np.cos(0.4), np.sin(0.4)])
    main = works.along([(300, 400, 10), (700, 400, 10)], streets.FINE)
    end = (500 + far[0], 400 + far[1], 10)
    side = works.along([(500, 400, 10), end], streets.FINE)
    many = lambda line: (line, np.full(len(line), 7.0), np.zeros(len(line)), True)
    roads = [(*many(line), (False, False), []) for line in (main, side)]
    shape = Shape()
    tiles = [(c, r) for c in range(2) for r in range(2)]
    land = lambda at: np.zeros((len(at), 3))
    args = roads, tiles, np.zeros(2), level_ground(10.0), [], land
    village.pave(*args, lambda place: shape, lambda place: True)
    tile = shape.tile()
    paint = np.sqrt(np.array(streets.PAINT[:3])) * 255
    lines = (abs(tile["colour"][:, :3] - paint) < 2).all(1).reshape(-1, 3).all(1)
    return corners(shape), lines


def test_a_road_that_joins_at_a_sharp_angle_has_all_its_width_until_it_is_inside():
    faces, lines = crossing()
    way = np.array([np.cos(0.4), np.sin(0.4)])
    outer = np.array([500, 400]) + way * 12 + 3.0 * np.array([way[1], -way[0]])
    a, b, c = (faces[:, i, :2] - outer for i in range(3))
    cross = lambda p, q: p[:, 0] * q[:, 1] - p[:, 1] * q[:, 0]
    turns = np.stack([cross(a, b), cross(b, c), cross(c, a)])
    over = (turns >= 0).all(0) & (faces[..., 2].min(1) > 10)
    assert over.any()
    # No line is painted across the asphalt of the other.
    middle = faces[lines].mean(1)
    assert len(middle)
    on = (abs(middle[:, 1] - 400) < 2.8) & (abs(middle[:, 1] - 400) > 0.3)
    assert not on.any()


def test_the_edge_of_a_road_slopes_down_to_the_ground_beside_it():
    points = works.along([(0, 0, 10), (100, 0, 10)])
    hill = lambda east, north: 10 + 0.1 * np.clip(np.asarray(north), -5, 5)
    road = streets.Road(points, 6.5, True, hill, [])
    road.lean[:] = 0
    faces = laid(road)
    low = faces[(faces[..., 1] < -3.7).all(1) & (faces[:, :, 0].min(1) > 30)]
    rise = np.cross(low[:, 1] - low[:, 0], low[:, 2] - low[:, 0])
    seen = low[..., 2].min(1) > hill(0, -5) - 0.1
    assert seen.any()
    assert (abs(rise[seen, 2]) > 0.3 * np.linalg.norm(rise[seen], axis=1)).all()


def outer_edges(ground):
    """The points of the outer edges of the water of a river that ends in the sea."""
    river = works.River([(400, 700, 10), (400, 100, 20)], level_ground(0.2))
    shape = Shape()
    streets.water(shape, river, ground)
    points = np.unique(corners(shape).reshape(-1, 3).round(3), axis=0)
    return points[abs(points[:, 0] - 400) > 11]


def test_the_water_of_a_river_reaches_its_banks_however_wide_its_bed_is():
    bed = lambda east, north: np.where(abs(np.asarray(east) - 400) < 28, -1.0, 3.0)
    rim = outer_edges(bed)
    assert len(rim) and (bed(*rim[:, :2].T) > rim[:, 2] + 1).all()


def test_the_water_of_a_river_without_banks_goes_down_under_the_sea():
    rim = outer_edges(level_ground(-1.0))
    assert len(rim) and rim[:, 2].max() < -0.4


def test_a_river_that_ends_in_another_keeps_its_level():
    one = works.River([(400, 700, 10), (400, 400, 10)], level_ground(0.2))
    two = works.River([(400, 400, 10), (400, 100, 10)], level_ground(0.2))
    assert streets.next_level(one, [one, two]) == two.level[0]
    assert streets.next_level(two, [one, two]) is None
    shape = Shape()
    streets.water(shape, one, level_ground(3.0), two.level[0])
    assert corners(shape)[..., 2].min() > two.level[0] - 0.1
