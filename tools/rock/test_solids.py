"""What cannot be flown through agrees with the triangles that are drawn."""

import homes
import numpy as np
import pytest
import solids
import works
from homes import SQUARE
from town import Shape


def top(shape, place):
    """The highest solid over a point, as arela/solids.cpp finds it."""
    best = -np.inf
    for plan, slopes, _, share, away in shape.solids:
        inside = float(works.distance(plan, *np.array(place, float)[:, None])[0])
        if inside > 0:
            slopes, off = np.asarray(slopes), np.array(place) - plan[0]
            roof = (slopes[:, :2] @ off + slopes[:, 2]).min()
            best = max(best, roof + share * min(inside, away))
    return best


def drawn(shape, cell=0.1):
    field, low = solids.tops(np.concatenate(shape.position).reshape(-1, 3, 3), cell)

    def at(place):
        column, row = np.round((np.asarray(place) - low) / cell).astype(int)
        return field[row, column]

    return at


@pytest.mark.parametrize("seed", range(6))
@pytest.mark.parametrize("half", [(4, 3), (9, 4), (6, 6)])
def test_the_roof_of_a_house_is_where_it_is_drawn(seed, half):
    turn = 0.3 + seed
    turned = np.array([[np.cos(turn), np.sin(turn)], [-np.sin(turn), np.cos(turn)]])
    ring, shape = SQUARE * half @ turned, Shape()
    paint = ("terrace" if seed == 5 else "tile", 0.5)
    homes.house(
        shape, ring, 1 + seed % 3, np.zeros(4), paint, np.random.default_rng(seed)
    )
    height, random = drawn(shape), np.random.default_rng(1)
    off = []
    for u, v in random.uniform(-0.72, 0.72, (60, 2)):
        place = np.array([u, v]) * half @ turned
        off.append(top(shape, place) - height(place))
    assert np.median(np.abs(off)) < 0.12
    assert np.percentile(np.abs(off), 90) < 0.35  # chimneys and the edges of the cells


def test_a_model_is_cut_with_its_walls_upright_and_its_yard_empty():
    shape, cut = Shape(), Shape()
    for x, y, wide, long in (
        (0, 0, 10, 1),
        (0, 9, 10, 1),
        (0, 0, 1, 10),
        (9, 0, 1, 10),
    ):
        homes.box(
            shape,
            (x + wide / 2, y + long / 2),
            np.array([wide, long]) / 2,
            0,
            5,
            (1, 1, 1),
        )
    solids.slabs(cut, np.concatenate(shape.position).reshape(-1, 3, 3))
    assert len(cut.solids) == 1
    assert abs(top(cut, (0.5, 5)) - 5) < 0.01
    assert top(cut, (5, 5)) < 0
    assert top(cut, (-0.15, 5)) < 0
    assert top(cut, (0.15, 5)) > 4.9


def test_a_slope_is_followed_closely():
    shape, cut = Shape(), Shape()
    shape.add(
        [[(0, 0, 0), (8, 0, 0), (8, 8, 4)], [(0, 0, 0), (8, 8, 4), (0, 8, 4)]],
        (1, 1, 1),
    )
    solids.slabs(cut, np.concatenate(shape.position).reshape(-1, 3, 3))
    for y in np.linspace(1, 7, 13):
        assert abs(top(cut, (4, y)) - y / 2) < 0.13


def test_a_file_is_read_as_it_was_written(tmp_path):
    shape = Shape()
    shape.solid(SQUARE * 3.0, 5.0, 1.0)
    shape.solid(SQUARE * 2.0 + 900, 7.0, share=0.5, away=2.0)
    shape.quad((900, 0, 4), (910, 0, 4), (910, 9, 4), (900, 9, 5), (1, 1, 1))
    shape.floor(-1, lambda middles: middles[:, 1] > 4)
    shape.quad((900, 0, 4), (910, 0, 4), (910, 9, 4), (900, 9, 4), (1, 1, 1))
    shape.floor(-1, False)
    streets = np.concatenate([solids.pairs(*f) for f in shape.floors])
    solids.write(tmp_path / "a", shape.solids, streets)
    found, streets = solids.read(tmp_path / "a")
    assert len(found) == 2
    assert np.allclose(found[1][0], SQUARE * 2.0 + 900) and found[1][3:] == (0.5, 2)
    # One of the first two triangles hangs over something; the last two are one piece.
    assert streets["over"].tolist() == [0, 1, 0]
    assert streets["at"].tolist() == [[900, 0, 4]] * 3
    assert streets["to"][1].tolist() == [
        [10000, 0, 0],
        [9000, 9000, 9000],
        [0, 1000, 1000],
    ]
    assert streets["to"][2].tolist() == [[10000, 10000, 0], [0, 9000, 9000], [0, 0, 0]]
    parts, near = solids.piece((found, streets), np.array([[901, 1]]), (0, 0), 10)
    assert len(parts) == 1 and len(near) == 3
    parts, streets = solids.piece((found, streets), (), (900, 900), 10)
    assert len(parts) == 1 and not len(streets)


def test_feet_stand_on_streets_and_not_on_their_walls_nor_undersides():
    shape = Shape()
    homes.box(shape, (0, 0), np.array([2, 2]), 0, 5, (1, 1, 1))
    shape.floor(0)
    faces = np.concatenate([f for f, _ in shape.floors])
    assert len(faces) and np.allclose(faces[..., 2], 5)
