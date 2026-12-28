"""The lines from which the ground paints its roads."""

import numpy as np
import pytest
import ways

SIDE = 128  # pixels: a square of 640 m with its north-west corner at (0, 640)
TOP = SIDE * ways.CELL


def road(*points, width=3.0, paved=False, loose=(False, False)):
    line = np.array([(*p, 0.0) for p in points], float)
    return line, width, paved, loose


def read(picture, east, north):
    return ways.distance(picture, np.array(east, float), np.array(north, float), 0, TOP)


@pytest.mark.parametrize("end", [(500, 520), (500, 100), (110, 540), (500, 333)])
def test_the_distance_to_a_straight_track_is_exact(end):
    start = np.array([100.0, 333.0])
    picture = ways.picture([road(start, end)], 0, TOP, SIDE)
    way = (np.array(end) - start) / np.hypot(*(np.array(end) - start))
    along = start + way * np.linspace(30, 150, 60)[:, None]
    for off in (0, 0.75, -1.5, 4.0):
        place = along + off * np.array([-way[1], way[0]])
        away, much = read(picture, *place.T)
        assert away == pytest.approx(abs(off), abs=0.12)
        assert much == pytest.approx(1, abs=0.01)


def test_a_bend_keeps_its_middle():
    turn = np.linspace(0, np.pi / 2, 30)
    bend = np.column_stack([200 + 40 * np.cos(turn), 200 + 40 * np.sin(turn)])
    picture = ways.picture([road(*bend)], 0, TOP, SIDE)
    away, _ = read(picture, *bend[5:-5].T)
    assert away.max() < 0.45


def test_a_loose_end_is_lost_in_the_grass_and_a_meeting_does_not_go_beyond():
    main = road((100, 300), (500, 300), width=6.0, paved=True)
    lane = road((300, 300), (300, 500), loose=(False, True))
    picture = ways.picture([main, lane], 0, TOP, SIDE)
    _, much = read(picture, [300, 300, 300, 300], [400, 495, 510, 285])
    assert much[0] == pytest.approx(1, abs=0.01)
    assert much[1] < 0.5
    assert much[2] == much[3] == 0
    paved = picture[..., 2] >= 128
    assert paved.any() and (~paved & (picture[..., 3] > 0)).any()


def test_under_a_bridge_nothing_is_painted():
    _, width, paved, loose = road((100, 333), (400, 333))
    line = np.column_stack(
        [np.linspace(100, 400, 301), np.full(301, 333.0), np.zeros(301)]
    )
    under = abs(line[:, 0] - 250) < 20
    picture = ways.picture([(line, width, paved, loose, under)], 0, TOP, SIDE)
    _, much = read(picture, [250, 240, 260, 200, 300], [333] * 5)
    assert much == pytest.approx([0, 0, 0, 1, 1])
