"""The models of the trees, their wind and their places, without the real data."""

import json
import struct

import pytest

np = pytest.importorskip("numpy")
for needed in ("scipy", "PIL"):
    pytest.importorskip(needed)

import floor
import grow
import plant
import strip
import ways
import wind


@pytest.fixture(scope="module", params=range(4), ids=grow.KINDS)
def kind(request):
    return request.param


@pytest.fixture(scope="module")
def upright(kind):
    return grow.model(kind, 1)


@pytest.fixture(scope="module")
def bent(kind):
    return grow.model(kind, 5)


def crown(tile):
    return tile["position"][tile["leaf"] > 0.5]


def test_the_levels_get_lighter_and_the_far_one_is_a_single_cluster(kind, upright):
    count = [len(t["triangles"]) for t in upright]
    most = 46000 if kind == 1 else 22000  # the needles of a pine
    assert count[0] < most and count[1] <= 1280 and count[2] <= 128


def test_the_levels_cover_the_same_and_have_the_same_colour(kind, upright):
    covers = [grow.cover(t, grow.TALL[kind]) for t in upright]
    assert covers[1:] == pytest.approx([covers[0]] * 2, rel=0.03)
    colours = [(t["colour"][t["leaf"] > 0.5] ** 2).mean(0) for t in upright]
    assert np.allclose(colours[1:], colours[0], rtol=0.06)


def test_a_tree_stands_in_the_ground_and_is_as_tall_as_it_says(kind, upright):
    for tile in upright:
        z = tile["position"][:, 2]
        assert z.min() < -0.5
        assert 0.85 * grow.TALL[kind] < z.max() < 1.25 * grow.TALL[kind]


def test_the_sea_wind_draws_the_crown_out_to_the_east_of_the_model(kind, upright, bent):
    tall = grow.TALL[kind]
    for tile in bent:
        assert crown(tile)[:, 0].mean() > 0.07 * tall
    assert abs(crown(upright[0])[:, 0].mean()) < 0.07 * tall


def test_a_file_has_all_that_the_wind_needs(tmp_path, upright):
    grow.write(tmp_path / "a.glb", upright[2])
    raw = (tmp_path / "a.glb").read_bytes()
    size = struct.unpack("<I", raw[12:16])[0]
    document = json.loads(raw[20 : 20 + size])
    assert struct.unpack("<I", raw[8:12])[0] == len(raw)
    names = list(document["meshes"][0]["primitives"][0]["attributes"])
    assert names == ["POSITION", "NORMAL", "COLOR_0", "TEXCOORD_0", "TEXCOORD_1"]


def blown(tile, tall, t, speed=12.0, foot=(100.0, 50.0), detail=1.0):
    air = np.array([speed, 0.0])
    parts = tile["position"], np.array(foot), tall, tile["uv0"], tile["uv1"]
    return wind.bend(*parts, air, air * t, t, detail)


def test_the_foot_stays_and_the_top_goes_with_the_wind(kind, upright):
    tile, tall = upright[1], grow.TALL[kind]
    shift = np.mean([blown(tile, tall, t) for t in range(0, 40, 3)], 0)
    wood = tile["leaf"] < 0.5
    foot = wood & (tile["position"][:, 2] < 0.02 * tall)
    assert abs(shift[foot]).max() < 0.01 * tall
    high = tile["position"][:, 2] > 0.8 * tall
    assert 0.01 * tall < shift[high, 0].mean() < 0.15 * tall


def test_no_wind_or_too_far_away_means_no_movement(upright):
    assert not blown(upright[1], 20, 7.0, speed=0.0).any()
    assert not blown(upright[1], 20, 7.0, detail=0.0).any()


def test_every_tree_moves_on_its_own(upright):
    top = [
        [blown(upright[2], 20, t, foot=foot)[-1, 0] for t in np.arange(0, 60, 0.5)]
        for foot in ((100.0, 50.0), (106.0, 52.0))
    ]
    assert np.corrcoef(top)[0, 1] < 0.9


def test_a_gust_travels_with_the_air():
    place = np.random.default_rng(1).uniform(0, 500, (400, 2))
    air = np.array([9.0, 4.0])
    now = wind.gust(place, 0 * air)[:, 0]
    later = wind.gust(place + 3 * air, 3 * air)[:, 0]
    still = wind.gust(place, 3 * air)[:, 0]
    assert np.corrcoef(now, later)[0, 1] > 0.93 > np.corrcoef(now, still)[0, 1]


def test_trees_differ_in_colour_but_not_wildly():
    foot = np.random.default_rng(2).uniform(-9000, 9000, (4000, 2))
    tint = wind.tint(foot)
    assert tint.std(0).min() > 0.08
    assert tint.min() > 0.45 and tint.max() < 1.8
    assert np.allclose(tint.mean(0), 1, atol=0.05)


def test_every_kind_has_its_place():
    #        tall, blue, sea, hollow, wood around, noise
    places = [(20, 0.9, 1500, 0, 1.0, 0), (12, 0.1, 200, 0, 0.9, 0)]
    places += [(9, 0.4, 1500, 7, 0.2, 0), (3, 0.5, 800, 0, 0.5, 0)]
    columns = np.array(places, float).T
    assert plant.kinds(*columns).tolist() == [0, 1, 2, 3]


def test_a_bent_tree_leans_where_it_is_told():
    # Unreal: X north, Y east, and a turn takes X towards Y.
    east, north = np.array([0.6, -1.0, 0.0]), np.array([0.8, 0.0, -1.0])
    turn = plant.turned(east, north)
    assert np.allclose(np.cos(turn), east) and np.allclose(-np.sin(turn), north)


def test_a_tree_on_a_slope_stands_on_the_ground_that_is_drawn(tmp_path, monkeypatch):
    side = np.linspace(0, 512, 65)
    x, y = (v.ravel() for v in np.meshgrid(side, side))
    corner = np.arange(64)[:, None] * 65 + np.arange(64)
    a = corner.ravel()
    tile = {
        "position": np.column_stack([1024 + x, 512 + y, 40 + 0.8 * x]),
        "normal": np.tile([0.0, 0, 1], (len(x), 1)),
        "colour": np.zeros((len(x), 4)),
        "triangles": np.column_stack([a, a + 1, a + 65]),
    }
    (tmp_path / "tiles").mkdir()
    plant.glb.write(tmp_path / "tiles/2_1.glb", tile, (1024, 512, 0))
    index = {"west": 0, "south": 0, "tile_m": 512}
    index["tiles"] = [{"file": "2_1.glb", "column": 2, "row": 1}]
    (tmp_path / "tiles/tiles.json").write_text(json.dumps(index))
    monkeypatch.setattr(plant, "STRIP", tmp_path)
    east, north = np.array([1124.0, 1400.0, 90.0]), np.array([600.0, 900.0, 90.0])
    foot = plant.footing(east, north, np.array([125.0, 345.0, 7.0]))
    # The last one has no tile: it keeps its height.
    assert foot == pytest.approx([120, 340.8, 7], abs=0.1)


def test_what_stands_round_the_light_holds_from_five_metres():
    for name, (tall, forms) in grow.heath.SHRUBS.items():
        for form in range(forms):
            tile = grow.shrub(name, form)
            assert 0.6 * tall < tile["position"][:, 2].max() < 1.4 * tall
            assert len(tile["triangles"]) < 16000
            corners = tile["position"][tile["triangles"]]
            edges = np.linalg.norm(corners - np.roll(corners, 1, 1), axis=2)
            # The narrow side: no leaf is broader than a finger.
            assert np.percentile(edges.min(1), 95) < 0.03
    fine, plain = grow.fine_pine(2), grow.model(1, 2)[0]
    assert len(fine["triangles"]) > 2 * len(plain["triangles"])


def test_no_tree_grows_where_the_waves_beat():
    # Land to the east of 400 m, an islet of 1 ha and an island of 9 ha; the swell stays north of 400 m.
    shore = np.full((200, 200), 50.0)
    shore[:, 100:] = shore[20:45, 20:45] = -50
    shore[60:135, 20:95] = shore[150:175, 50:75] = -50
    high = np.zeros((200, 200))
    high[:100] = 0.8

    def beaten(x, y, up):
        place = np.array([plant.WEST + x]), np.array([plant.TOP - y])
        return plant.beaten(*place, np.array([up]), shore, high)[0]

    assert beaten(130, 130, 20) and beaten(250, 650, 20)  # islets, in swell or not
    assert beaten(410, 20, 2) and not beaten(410, 20, 6)  # open shore, low or high
    assert not beaten(500, 20, 2)  # behind the shore
    assert not beaten(410, 700, 2)  # by calm water
    assert beaten(90, 260, 2) and not beaten(150, 300, 20)  # an island is land


def test_no_tree_hides_the_view_from_the_perch(tmp_path, monkeypatch):
    side = np.linspace(0, 512, 65)
    x, y = (v.ravel() for v in np.meshgrid(side, side))
    a = (np.arange(64)[:, None] * 65 + np.arange(64)).ravel()
    corner = (-12200, -11700)
    tile = {
        "position": np.column_stack([corner[0] + x, corner[1] + y, 0 * x + 20]),
        "normal": np.tile([0.0, 0, 1], (len(x), 1)),
        "colour": np.tile([0.0, 255, 0, 255], (len(x), 1)),
        "triangles": np.column_stack([a, a + 1, a + 65]),
    }
    (tmp_path / "tiles").mkdir()
    plant.glb.write(tmp_path / "tiles/0_0.glb", tile, (*corner, 0))
    index = {"west": corner[0], "south": corner[1], "tile_m": 512}
    index["tiles"] = [{"file": "0_0.glb", "column": 0, "row": 0}]
    (tmp_path / "tiles/tiles.json").write_text(json.dumps(index))
    monkeypatch.setattr(plant, "STRIP", tmp_path)
    away = np.repeat([5.0, 59.0, 61.0], 8)
    turn = np.tile(np.arange(8) * np.pi / 4, 3)
    trees = np.zeros((24, 6))
    trees[:, 0] = plant.PERCH[0] + away * np.sin(turn)
    trees[:, 1] = plant.PERCH[1] + away * np.cos(turn)
    trees[:, 4:] = 1, grow.FORMS + 2
    left, low = plant.robaleira(trees)
    assert len(left) == 8
    assert np.linalg.norm(left[:, :2] - plant.PERCH, axis=1).min() > 60
    assert len(low) > 100 and (low[:, 5] >= grow.SHRUB).all()


def test_the_list_of_models_says_what_each_number_is():
    assert len(set(grow.MODELS)) == len(grow.MODELS)
    assert grow.MODELS[1 * grow.FORMS + 4] == "pine_4_0"
    assert grow.MODELS[grow.FINE + 4] == "pine_4_fine"
    assert grow.MODELS[grow.SHRUB] == "gorse_0"


def test_a_grove_is_four_trees_that_reach_into_a_slope():
    trees = [grow.model(1, form)[0] for form in range(grow.BENT)]
    for form in (0, 3):  # young and grown
        tile = grow.grove(1, form, trees)
        used = [trees[f] for f in ((0, 1, 0, 1) if form == 0 else (2, 3, 2, 3))]
        assert len(tile["triangles"]) == sum(len(t["triangles"]) for t in used)
        assert tile["triangles"].max() == len(tile["position"]) - 1
        assert tile["position"][:, 2].min() < -2
        top = crown(tile)
        # Every quarter of the square has a crown.
        for x in (-1, 1):
            for y in (-1, 1):
                assert ((top[:, 0] * x > 1) & (top[:, 1] * y > 1)).mean() > 0.05


@pytest.fixture
def small(monkeypatch):
    """A square of 200 pixels of 4 m instead of the whole strip."""
    monkeypatch.setattr(plant, "SIDE", 200)
    return np.zeros((200, 200))


def test_a_young_wood_is_seen_in_the_photograph(small):
    light = np.full((320, 320), 0.3)
    light[:, :160] = 0.07  # dark on the west half
    trees = np.zeros((100, 100))
    trees[:50] = 1  # WorldCover: trees on the north half
    slope = small.copy()
    slope[:50] = 50  # the farthest north is a shaded cliff
    tall = plant.canopy(small, light, trees, slope, small - 100)
    assert tall[60:90, 10:90].min() >= 5
    assert not tall[60:90, 110:].any() and not tall[110:].any()
    assert not tall[:45].any()


def test_turbines_are_not_trees_but_a_wood_and_a_tree_are(small):
    plants, height = small.copy(), small + 550
    plants[40, 40] = plants[80, 60] = 32
    plants[120, 40] = 9  # a tall lone tree
    plants[100:160, 100:160] = 25
    gone = plant.mills(plants, height)
    assert gone[40, 40] and gone[80, 60] and not gone[120, 40]
    assert not gone[100:160, 100:160].any()
    assert not plant.mills(plants, height - 500).any()


def test_groves_fill_the_heart_and_single_trees_the_rest(small):
    tall = small.copy()
    tall[50:150, 50:150] = 12
    tall[20, :] = 8  # a hedge
    built = tall > 99
    built[90:110] = True  # a road through the wood
    random = np.random.default_rng(1)
    out = plant.places(tall, tall, small - 1000, small, built, random)
    row = (plant.TOP - out[:, 1]) / 4
    column = (out[:, 0] - plant.WEST) / 4
    grove = out[:, 3] > 0
    assert grove.sum() > 500
    assert (abs(row[grove] - 100) < 50).all() and (abs(column[grove] - 100) < 50).all()
    assert not ((row > 90) & (row < 110)).any()
    assert (row < 23).sum() > 80 and not grove[row < 23].any()
    # Trees on the wood without the road: about one every 27 square metres.
    inside = (row > 52) & (row < 88) & (column > 52) & (column < 148)
    count = np.where(grove, 4, 1)[inside].sum()
    assert count * plant.STEP**2 / (36 * 96 * 16) == pytest.approx(1, abs=0.12)
    # On a cliff or by the shore no tree is a part of a grove.
    steep = plant.places(tall, tall, small - 1000, small + 35, built, random)
    shore = plant.places(tall, tall, small - 100, small, built, random)
    assert not steep[:, 3].any() and not shore[:, 3].any()


def test_a_lone_pine_is_a_dark_dot_where_something_was_measured(small):
    light = np.full((320, 320), 0.3)
    for row, column in ((80, 80), (80, 200), (200, 80)):
        light[row : row + 2, column : column + 2] = 0.05
    plants, slope = small.copy(), small.copy()
    plants[50, 50] = plants[125, 50] = 1.5
    slope[120:] = 45
    east, north, tall = plant.lone_pines(light, plants, small, slope)
    assert len(east) >= 1 and np.ptp(east) < 5 and 3 < tall.max() < 8
    assert east[0] == pytest.approx(plant.WEST + 202, abs=4)
    assert north[0] == pytest.approx(plant.TOP - 202, abs=4)


def test_writing_does_not_touch_what_a_link_points_to(tmp_path):
    shared, hard, soft = (tmp_path / n for n in ("shared", "hard", "soft"))
    shared.write_text("old")
    hard.hardlink_to(shared)
    soft.symlink_to(shared)
    for link in (hard, soft):
        grow.replace(link, "new")
        assert link.read_text() == "new" and shared.read_text() == "old"


def test_places_apart_leave_no_room_over():
    random = np.random.default_rng(3)
    spot = random.uniform(0, 200, (6000, 2))
    keep = plant.apart(spot, 8.0, random)
    tree = plant.spatial.cKDTree(spot[keep])
    assert tree.query(spot[keep], k=2)[0][:, 1].min() >= 8
    assert tree.query(spot)[0].max() < 8


def test_loose_groves_stand_in_no_rows_and_are_as_many(small):
    tall = small.copy()
    tall[20:180, 20:180] = 12
    built = tall > 99
    rows, loose = (
        plant.places(
            *(tall, tall, small - 1000, small, built, np.random.default_rng(1), way)
        )
        for way in (False, True)
    )
    many = [np.where(p[:, 3] > 0, 4, 1).sum() for p in (rows, loose)]
    assert many[1] == pytest.approx(many[0], rel=0.15)
    spot = loose[loose[:, 3] > 0, :2]
    assert plant.spatial.cKDTree(spot).query(spot, k=2)[0][:, 1].min() >= 8.7
    # Folded on the step of the rows, the groves in rows gather and the loose ones do not.
    gather = [
        abs(np.exp(2j * np.pi * p[p[:, 3] > 0, 1] / grow.GROVE_SIDE).mean())
        for p in (rows, loose)
    ]
    assert gather[0] > 0.4 and gather[1] < 0.08


def test_thinning_takes_only_the_heart_of_the_far_woods():
    random = np.random.default_rng(4)
    line = np.arange(0, 600, 5.2)
    wood = np.stack(np.meshgrid(line, line), -1).reshape(-1, 2) + (-9000, -9000)
    hedge = np.column_stack([line, 0 * line]) + (-7000, -9000)
    foot = np.concatenate([wood, hedge])
    trees = np.zeros((len(foot), 6), "f4")
    trees[:, :2], trees[:, 4] = foot, 0.6
    far = plant.thinner(trees, np.full(len(foot), 4000.0), random)
    in_wood = far[:, 0] < -7500
    assert 0.3 < in_wood.sum() / len(wood) < 0.7
    assert (~in_wood).sum() == len(hedge)
    assert np.median(far[in_wood, 4]) > 0.7
    near = plant.thinner(trees, np.full(len(foot), 1000.0), random)
    assert np.array_equal(near, trees)


def test_the_floor_of_the_woods_follows_the_trees_both_ways(monkeypatch):
    monkeypatch.setattr(strip, "SIDE", 400)
    side = np.arange(12) * 9.0
    grid = np.stack(np.meshgrid(side, side), -1).reshape(-1, 2) + (100, -400)
    places = np.vstack([grid, [(600, -100), (700, -700)]]) + (
        strip.BOX[0],
        strip.BOX[3],
    )
    trees = np.zeros((len(places), 6), "f4")
    trees[:, :2], trees[:, 4] = places, 1
    trees[:-2, 5] = (
        grow.GROVE + grow.GROVES
    )  # a wood of pines, a pine alone and a bush alone
    trees[-2:, 5] = grow.FORMS, 3 * grow.FORMS
    wood = floor.wood(trees)

    def at(east, south):
        return wood[int(south / strip.CELL), int(east / strip.CELL)]

    assert wood[126:154, 46:74].min() > 0.75  # no holes between its trees
    assert 0.3 < at(600, 100) < 0.65
    assert at(700, 700) == 0
    assert at(200, 700) == 0  # nothing where nothing stands


def test_no_trunk_stands_on_a_road_and_the_rest_of_its_grove_stays(monkeypatch):
    monkeypatch.setattr(plant, "ground", lambda east, north: 0 * east)
    monkeypatch.setattr(plant, "footing", lambda east, north, up: up)
    start = np.array([plant.WEST, plant.TOP])
    line = start + [(100, -150), (300, -350)]
    road = np.column_stack([line, [0, 0]]), 5.0, True, (False, False)
    picture = ways.picture([road], *start, side=128)
    random = np.random.default_rng(1)
    trees = np.zeros((3000, 6), "f4")
    trees[:, :2] = start + random.uniform((60, -400), (340, -100), (3000, 2))
    trees[:, 3], trees[:, 4] = random.uniform(0, 6.28, 3000), 1
    trees[:, 5] = random.choice([0, grow.GROVE + 1, grow.GROVE + 2 * grow.GROVES], 3000)

    def feet(trees):
        out = []
        for row in trees.astype(float):
            model = int(row[5]) - grow.GROVE
            four = grow.quartet(*divmod(model, grow.GROVES)) if model >= 0 else []
            c, s = np.cos(row[3]), np.sin(row[3])
            turned = [
                row[:2] + (c * x + s * y, c * y - s * x)
                for _, _, _, (x, y), _, _ in four
            ]
            out += turned or [row[:2]]
        return np.array(out)

    def off(foot):  # from the road, which goes down to the right
        east, south = (foot - line[0]).T * [[1], [-1]]
        along = (east + south) / 2**0.5
        inside = (along > 5) & (along < 278)
        return (abs(east - south) / 2**0.5)[inside]

    before, after = (
        off(feet(trees)),
        off(
            feet(plant.cleared(trees, lambda foot, bush: plant.on_roads(foot, picture)))
        ),
    )
    assert before.min() < 0.5
    assert after.min() > 2.5 + 2  # half of the road and two metres
    assert (before > 5.3).sum() == (after > 5.3).sum()  # nobody else goes


def test_nothing_stands_on_a_wall_or_in_the_water(tmp_path, monkeypatch):
    monkeypatch.setattr(plant, "STRIP", tmp_path)
    (tmp_path / "things").mkdir()
    start = np.array([plant.WEST, plant.TOP - 40 * 512]) + 512 * np.array([3, 4])
    wall = np.array([[10, 10, 5], [30, 10, 5], [30, 13, 5], [10, 13, 5]], "f4")
    tile = {"position": wall + (*start, 0), "normal": wall * 0 + (0, 0, 1)}
    tile |= {
        "colour": np.full((4, 4), 255.0),
        "triangles": np.array([[0, 1, 2], [0, 2, 3]]),
    }
    plant.glb.write(tmp_path / "things/houses_3_4.glb", tile, (*start, 0))
    keep = start + [(50, 50), (60, 50), (60, 60), (50, 60)]
    solid = keep, np.zeros((0, 3)), 0.0, 0.0, 0.0
    plant.solids.write(tmp_path / "things/solids.bin", [solid])
    foot = start + [(20, 11.5), (20, 14.1), (20, 14.1), (20, 16), (600, 11), (55, 55)]
    room = np.array([0.75, 0.75, 1.5, 1.5, 1.5, 0.75])
    known = [True, False, True, False, False, True]
    assert plant.on_works(foot, room).tolist() == known

    height = np.zeros((plant.SIDE, plant.SIDE), "f4")
    monkeypatch.setattr(plant, "raster", lambda name: height)
    monkeypatch.setattr(plant, "ground", lambda east, north: east - start[0])
    monkeypatch.setattr(plant, "footing", lambda east, north, up: up)
    assert plant.in_water(start + [(0.4, 0), (3, 0)]).tolist() == [True, False]
