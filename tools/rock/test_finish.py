import finish
import numpy as np


def sheet(west, spike=0.0):
    """A 10 m square of flat bare rock every 2 m, with one vertex out of place."""
    x, y = np.meshgrid(np.arange(6) * 2.0, np.arange(6) * 2.0)
    position = np.column_stack([x.ravel() + west, y.ravel(), np.full(36, 20.0)])
    position[14, 2] += spike
    at = np.arange(36).reshape(6, 6)
    a, b, c, d = (
        q.ravel() for q in (at[:-1, :-1], at[:-1, 1:], at[1:, 1:], at[1:, :-1])
    )
    triangles = np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)])
    return position, np.tile([1.0, 0, 0, 1], (36, 1)), triangles


def open_edges(position, triangles):
    first, same = finish.weld(position)
    pairs, index = finish.edges(same[triangles], len(first))
    lone = pairs[np.bincount(index.ravel()) == 1]
    return position[first][lone]


def test_two_tiles_stay_joined_and_get_skirts():
    tiles = list(finish.finish([sheet(0), sheet(10)]))
    position = np.concatenate([t[0] for t in tiles])
    triangles = np.concatenate([tiles[0][3], tiles[1][3] + len(tiles[0][0])])
    lone = open_edges(position, triangles)
    # The only open edges are the feet of the skirts.
    assert len(lone) and (lone[..., 2] < 20 - finish.SKIRT + 1).all()
    seam = [{tuple(p) for p in t[0] if p[0] == 10 and p[2] > 18} for t in tiles]
    assert seam[0] and seam[0] == seam[1]


def test_flat_triangles_are_cut_and_face_the_same_way():
    ((position, normal, _, triangles),) = finish.finish([sheet(0)])
    top = triangles[(position[triangles][..., 2] > 18).all(1)]
    sides = position[top] - position[np.roll(top, 1, 1)]
    assert np.linalg.norm(sides, axis=2).max() < 1.6
    assert (normal[:, 2] > 0.4).all()
    assert (np.cross(sides[:, 1], sides[:, 2])[:, 2] > 0).all()


def test_a_tooth_goes_down_and_flat_ground_stays():
    position, _, triangles = sheet(0, spike=3)
    after = finish.calm(position, triangles, np.ones(36))
    assert after[14, 2] < 21
    flat, _, triangles = sheet(0)
    assert np.allclose(finish.calm(flat, triangles, np.ones(36)), flat)


def test_colours_survive_the_file(tmp_path):
    linear = np.random.default_rng(1).random((50, 4))
    tile = {
        "position": np.zeros((50, 3)),
        "normal": np.zeros((50, 3)),
        "colour": finish.encoded(linear),
        "triangles": np.arange(48).reshape(-1, 3),
    }
    finish.glb.write(tmp_path / "t.glb", tile, (0, 0, 0))
    back = finish.glb.read(tmp_path / "t.glb", (0, 0, 0))[2]
    assert np.allclose(back, linear, atol=1e-4)


def test_cut_edges_bend_outwards_on_a_round_stone():
    corners = np.array([[2.0, 0, 0], [0, 2, 0], [0, 0, 2]])
    points = finish.cut(
        corners,
        corners / 2,
        np.ones((3, 4)),
        np.array([[0, 1, 2]]),
        np.zeros(1, int),
        np.ones(3),
    )[0]
    assert (np.linalg.norm(points[3:], axis=1) > 1.5).all()  # 1.41 if left flat


def test_tufts_only_on_turf_near_the_cliff_and_on_the_ground():
    position, colour, triangles = sheet(0)
    normal = np.tile([0.0, 0, 1], (36, 1))
    meta = {"east0_m": 0.5, "north0_m": 9.5}
    near = np.ones((10, 10))
    near[:, 5:] = 0
    args = (triangles, near, meta, np.random.default_rng(1))
    assert len(finish.tufts(position, normal, colour, *args)) == 0
    colour[:, 1] = 1
    places = finish.tufts(position, normal, colour, *args)
    assert 10 < len(places) < 70
    assert places[:, 0].max() < 8 and np.allclose(places[:, 2], 20)


def test_a_folded_triangle_opens():
    position, _, triangles = sheet(0)
    position[14, 0] += 5  # over its neighbour
    after = finish.unfold(position, triangles)
    a, b, c = (after[triangles[:, i]] for i in range(3))
    assert (np.cross(b - a, c - a)[:, 2] > 0).all()
