"""What covers the ground, from small painted photographs."""

import pytest

np = pytest.importorskip("numpy")
for needed in ("scipy", "pyproj", "PIL"):
    pytest.importorskip(needed)

import houses
import paint
import strip

SAND, FIELD, HEATH, WOOD = (
    (0.63, 0.60, 0.55),
    (0.33, 0.37, 0.30),
    (0.42, 0.41, 0.34),
    (0.04, 0.06, 0.08),
)


def scene(colour, size=120, **fields):
    flat = {"height": 3.0, "shore": -60.0, "slope": 2.0, "plants": 0.0, "houses": 0.0}
    out = {k: np.full((size, size), v, "f4") for k, v in (flat | fields).items()}
    return np.full((size, size, 3), colour, "f4"), out


def middle(shares):
    return shares[60, 60].round(1).tolist()


def test_a_beach_is_sand_and_a_pale_field_inland_is_not():
    photo, f = scene(SAND)
    names = ("height", "shore", "slope", "houses")
    assert strip.sandy(photo, *(f[k] for k in names), 2.5)[60, 60] > 0.9
    photo, f = scene(HEATH, shore=-900.0)
    assert strip.sandy(photo, *(f[k] for k in names), 2.5).max() == 0
    photo, f = scene(SAND, height=40.0)
    assert strip.sandy(photo, *(f[k] for k in names), 2.5).max() == 0


@pytest.mark.parametrize(
    ("colour", "fields", "expected"),
    [
        (FIELD, {"height": 60.0}, [0, 1, 0]),
        (HEATH, {"height": 60.0}, [0, 0, 0]),
        (WOOD, {"height": 60.0, "plants": 12.0}, [0, 0, 1]),
        (WOOD, {"height": 60.0, "plants": 12.0, "slope": 70.0}, [0, 0, 0]),
    ],
)
def test_classes(colour, fields, expected):
    photo, f = scene(colour, **fields)
    _, shares, _ = strip.classify(photo, **f, sand=np.zeros((120, 120), "f4"))
    assert middle(shares) == expected


def test_shadows_do_not_darken_the_guide():
    photo, f = scene(HEATH, height=60.0)
    photo[40:80, 40:80] *= 0.1
    colour, _, _ = strip.classify(photo, **f, sand=np.zeros((120, 120), "f4"))
    assert colour[60, 60].mean() > 0.5 * colour[10, 10].mean()


def test_the_water_takes_the_colour_of_the_land_next_to_it():
    photo, f = scene(HEATH, height=60.0)
    f["shore"][:, 70:] = 30
    photo[:, 70:] = (0, 0.1, 0.2)
    colour, _, _ = strip.classify(photo, **f, sand=np.zeros((120, 120), "f4"))
    assert np.allclose(colour[60, 72], HEATH, atol=0.05)


def test_reads_floors_and_corners_of_the_cadastre():
    part = (
        b'<bu-ext2d:BuildingPart gml:id="x"><gml:exterior><gml:LinearRing>'
        b'<gml:posList srsDimension="2" count="5"> 1 1 3 1 3 4 1 4 1 1</gml:posList>'
        b"</gml:LinearRing></gml:exterior>"
        b"<bu-ext2d:numberOfFloorsAboveGround>2</bu-ext2d:numberOfFloorsAboveGround>"
        b"</bu-ext2d:BuildingPart>"
    )
    assert houses.houses(part * 2, (0, 0, 9, 9))[1] == [
        2,
        [(1, 1), (3, 1), (3, 4), (1, 4)],
    ]
    assert houses.houses(part, (2, 0, 9, 9)) == []


def painted(photo, f, cell=2.5):
    clean, shares, shade = strip.classify(photo, **f, sand=np.zeros((120, 120), "f4"))
    east, north = np.meshgrid(np.arange(120) * cell, np.arange(120) * -cell)
    return paint.paint(clean, f["height"], f["slope"], shares, shade, east, north, cell)


def test_a_slope_in_shadow_gets_plants_of_several_colours():
    photo, f = scene((0.01, 0.012, 0.015), height=200.0, slope=35.0)
    out = painted(photo, f)
    assert 0.02 < out.mean() < 0.12
    red_or_green = out[..., 0] / out[..., 1]
    assert np.ptp(red_or_green) > 0.4


def test_a_field_is_greener_than_the_heath():
    field, heath = (painted(*scene(c, height=60.0)) for c in (FIELD, HEATH))
    share = [x[..., 1].mean() / x[..., 0].mean() for x in (field, heath)]
    assert share[0] > 1.25 > share[1]


def test_the_open_sea_keeps_its_depth_and_the_river_gets_a_channel():
    photo, f = scene((0.05, 0.12, 0.12), height=0.5)
    names = ("height", "shore", "slope")
    assert strip.channels(photo, *(f[k] for k in names), 4)[60, 60] > 0.9
    f["shore"][:] = 200
    assert strip.channels(photo, *(f[k] for k in names), 4).max() == 0


def test_a_needle_on_an_islet_goes_and_a_headland_stays():
    shore = np.full((200, 200), 50.0, "f4")
    shore[10:14, 10:14] = -6
    shore[80:, :] = -6
    out = strip.blunt(np.where(shore < 0, 60, -5).astype("f4"), shore)
    assert out[12, 12] < 25
    assert out[150, 100] == 60


def test_roads_have_the_width_of_their_class():
    import lines

    main = {"surfacecategory": "paved", "functionalclass": "firstClass"}
    street = {"surfacecategory": "paved", "functionalclass": None}
    track = {"surfacecategory": "unpaved", "functionalclass": None}
    wide, usual, narrow = (lines.road(x) for x in (main, street, track))
    assert wide["width"] > usual["width"] > narrow["width"]
    assert usual["paved"] and not narrow["paved"]
