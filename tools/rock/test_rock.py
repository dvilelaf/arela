"""The detailed cliff on a small synthetic coast, and the real tiles if they have been built."""

import json
from collections import Counter

import pytest

np = pytest.importorskip("numpy")
spatial = pytest.importorskip("scipy.spatial")
ndimage = pytest.importorskip("scipy.ndimage")

import cliff
import glb
import mesh
import relief

META = {"width": 100, "height": 100, "cell_m": 1, "east0_m": -47.5, "north0_m": 99.5}


@pytest.fixture(scope="module")
def coast():
    """100 m of coast: sea in the west, a wall of rock with a notch under a brow, and heath above."""
    east, row = np.meshgrid(np.arange(100.0), np.arange(100.0))
    foot = 25 + 6 * np.sin(row / 11)
    height = np.where(east < foot, (east - foot) * 0.4, 0)
    height += 80 / (1 + np.exp(-(east - foot - 22) / 6)) - 80 / (1 + np.exp(22 / 6))
    x, y = (
        a.ravel() for a in np.meshgrid(np.arange(-47, 51, 0.4), np.arange(1, 99, 0.4))
    )
    z = ndimage.map_coordinates(height, [99.5 - y, x + 47.5], order=1)
    notch = (z > 30) & (z < 36) & (abs(y - 50) < 15)
    points = np.column_stack([x + 2 * notch, y, z]).astype("f4")
    green = np.where(height > 65, 0.2, -0.1).astype("f4")
    surface = relief.Surface(
        height.astype("f4"),
        (foot - east).astype("f4"),
        META,
        points,
        green,
        np.ones_like(green),
    )
    surface.points = points
    return surface


@pytest.fixture(scope="module")
def tiles(coast):
    old, mesh.TILE = mesh.TILE, 50
    yield {(c, r): mesh.build(coast, c, r) for c in (0, 1) for r in (0, 1)}
    mesh.TILE = old


def loose_edges(tiles):
    """Edges, by the position of their ends, that no other triangle runs the opposite way."""
    count = Counter()
    for position, triangles in tiles:
        keys = np.round(position * mesh.GRID).astype("i8")
        used = triangles[:, [[0, 1], [1, 2], [2, 0]]].reshape(-1, 2).astype("i8")
        low, high = used.min(1), used.max(1)
        way = np.where(used[:, 0] < used[:, 1], 1, -1)
        key, index = np.unique(low * len(position) + high, return_inverse=True)
        net = np.bincount(index, way).astype(int)
        assert np.bincount(index).max() <= 2
        for k, n in zip(key[net != 0], net[net != 0], strict=True):
            a, b = tuple(keys[k // len(position)]), tuple(keys[k % len(position)])
            if a > b:
                a, b, n = b, a, -n
            count[a, b] += int(n)
    return [edge for edge, n in count.items() if n]


def test_tiles_join_without_holes(tiles):
    left = loose_edges((t["position"], t["triangles"]) for t in tiles.values())
    ends = np.array(left).reshape(-1, 3) / mesh.GRID
    # Only the outline of the four tiles is open, and nothing moves there.
    outline = np.isin(ends[:, 0], (-48, 52)) | np.isin(ends[:, 1], (0, 100))
    assert len(left) > 40 and outline.all()


def test_shared_vertices_are_identical(tiles):
    west, east = tiles[0, 0], tiles[1, 0]
    found = {tuple(p): i for i, p in enumerate(west["position"])}
    pairs = [
        (found[tuple(p)], i)
        for i, p in enumerate(east["position"])
        if tuple(p) in found
    ]
    border = (east["plan"][:, 0] == 2).sum()
    assert len(pairs) == border > 20
    ours, theirs = np.array(pairs).T
    for what in ("normal", "colour"):
        assert (west[what][ours] == east[what][theirs]).all()


def test_triangles_are_sound_and_close_to_the_survey(tiles):
    for tile in tiles.values():
        assert mesh.faults(tile)["degenerate"] == 0
        assert mesh.faults(tile)["flipped"] == 0
        assert mesh.faults(tile)["moved_m"] <= relief.LIMIT
        assert np.allclose(np.linalg.norm(tile["normal"], axis=1), 1, atol=1e-5)


def surface_points(position, triangles):
    """Vertices, middles of the edges and centres of the triangles."""
    corners = position[triangles]
    middles = (corners + np.roll(corners, 1, 1)) / 2
    return np.concatenate([position, middles.reshape(-1, 3), corners.mean(1)])


def test_mesh_goes_through_the_measured_points(coast, tiles):
    near = coast.points[
        (abs(coast.points[:, 0] - 2) < 25) & (abs(coast.points[:, 1] - 50) < 25)
    ]
    every = np.concatenate(
        [surface_points(t["position"], t["triangles"]) for t in tiles.values()]
    )
    distance, _ = spatial.cKDTree(every).query(near)
    assert np.percentile(distance, 90) < 0.8 and distance.max() < 2


def test_wall_is_rough_and_heath_is_smooth(tiles):
    moved = np.concatenate(
        [np.linalg.norm(t["position"] - t["measured"], axis=1) for t in tiles.values()]
    )
    place = np.concatenate([t["measured"] for t in tiles.values()])
    colour = np.concatenate([t["colour"] for t in tiles.values()])
    inner = (abs(place[:, 0] - 2) < 25) & (abs(place[:, 1] - 50) < 25)
    wall = inner & (place[:, 2] > 20) & (place[:, 2] < 60)
    heath = (place[:, 2] > 77) & (abs(place[:, 1] - 50) < 25)
    assert np.percentile(moved[wall], 95) > 0.4
    assert moved[heath].max() < 0.25
    assert colour[wall, 0].mean() > 100 and colour[heath, 1].min() > 200
    assert colour[place[:, 2] < 0, 2].min() > 100  # wet


def test_same_input_same_mesh(coast, tiles):
    again = mesh.build(coast, 0, 1)
    for what, values in again.items():
        assert (values == tiles[0, 1][what]).all(), what


def test_heights_cover_the_mesh(tiles):
    top = np.full((100, 100), -np.inf, "f4")
    for tile in tiles.values():
        mesh.raise_heights(top, META, tile)
    assert np.isfinite(top).all()
    x, y, z = np.concatenate([t["position"] for t in tiles.values()]).T
    column = np.clip(np.floor(x + 48).astype(int), 0, 99)
    row = np.clip(np.floor(100 - y).astype(int), 0, 99)
    assert (top[row, column] >= z.astype("f4")).all()


def test_glb_round_trip(tiles, tmp_path):
    tile, origin = tiles[1, 1], (2, 50, 0)
    glb.write(tmp_path / "a.glb", tile, origin)
    position, normal, colour, triangles = glb.read(tmp_path / "a.glb", origin)
    assert (position == tile["position"]).all() and (normal == tile["normal"]).all()
    assert (triangles == tile["triangles"]).all()
    assert (colour[:, 3] * 255).round().astype("u1").tolist() == tile["colour"][
        :, 3
    ].tolist()
    # In the file: x north, y up, z east. Unreal swaps the last two and gets north, east, up.
    raw = (tmp_path / "a.glb").read_bytes()
    size = int.from_bytes(raw[12:16], "little")
    assert json.loads(raw[20 : 20 + size])["accessors"][0]["count"] == len(position)
    first = np.frombuffer(raw[28 + size : 40 + size], "<f4")
    assert first.tolist() == (tile["position"][0] - origin)[[1, 2, 0]].tolist()


@pytest.fixture(scope="module")
def real():
    index = cliff.OUT / "tiles.json"
    if not index.exists():
        pytest.skip("the real tiles have not been built")
    return json.loads(index.read_text())


def test_real_tiles_are_sound(real):
    assert 6e6 <= sum(t["triangles"] for t in real) <= 10e6
    for tile in real:
        assert tile["degenerate"] == tile["flipped"] == 0, tile["file"]
        assert tile["moved_m"] <= relief.LIMIT
        east, north, _ = tile["origin_local_m"]
        assert tile["origin_unreal_cm"] == [north * 100, east * 100, 0]


def test_real_neighbours_share_their_border(real):
    by_origin = {tuple(t["origin_local_m"][:2]): t["borders"] for t in real}
    shared = 0
    for (east, north), borders in by_origin.items():
        for ours, theirs, step in (
            ("east", "west", (250, 0)),
            ("north", "south", (0, 250)),
        ):
            neighbour = by_origin.get((east + step[0], north + step[1]))
            if neighbour:
                assert borders[ours] == neighbour[theirs], (east, north, ours)
                shared += 1
    assert shared > 60


def busiest(real):
    """The tile with most triangles, read back from its file."""
    tile = max(real, key=lambda t: t["triangles"])
    position, _, _, triangles = glb.read(
        cliff.OUT / tile["file"], tile["origin_local_m"]
    )
    return tile["origin_local_m"], position, triangles


def test_real_tile_is_closed_but_for_its_outline(real):
    (east, north, _), position, triangles = busiest(real)
    ends = np.array(loose_edges([(position, triangles)])).reshape(-1, 3) / mesh.GRID
    # The outline moves with the rock, up to the distance of the measured points to the base.
    side = np.min(
        [abs(ends[:, 0] - e) for e in (east, east + 250)]
        + [abs(ends[:, 1] - n) for n in (north, north + 250)],
        0,
    )
    assert len(ends) > 500 and side.max() < relief.FAR


def test_real_tile_goes_through_the_lidar(real):
    (east, north, _), position, triangles = busiest(real)
    cloud = np.load(relief.DERIVED / "limo_points/points.npy", mmap_mode="r")
    first = np.load(relief.DERIVED / "limo_points/first.npy")
    solid = np.load(relief.DERIVED / "limo_points/solid.npy", mmap_mode="r")
    # Blocks of 50 m from local (-1000, -1000), 60 in a row: one in the middle of the tile.
    block = int((north + 1125) // 50 * 60 + (east + 1125) // 50)
    part = slice(first[block], first[block + 1])
    points = np.array(cloud[part])[np.array(solid[part])]
    points = np.column_stack([points[axis] for axis in "xyz"])
    distance, _ = spatial.cKDTree(surface_points(position, triangles)).query(points)
    assert len(points) > 2000
    assert np.median(distance) < 0.4 and np.percentile(distance, 95) < 1.2


def test_real_detail_raster_is_not_below_the_mesh(real):
    top, meta = relief.read_raster(relief.DERIVED / "limo_1m_detail.f32")
    survey, same = relief.read_raster(relief.DERIVED / "limo_1m.f32")
    assert meta == same and np.isfinite(top).all()
    x, y, z = busiest(real)[1].T
    column = np.floor(x - meta["east0_m"] + 0.5).astype(int)
    row = np.floor(meta["north0_m"] - y + 0.5).astype(int)
    assert (top[row, column] >= z.astype("f4")).all()
    assert abs(np.median(top - survey)) < 0.5
