import re
from pathlib import Path

import chart
import numpy as np

HEADER = Path(__file__).parents[2] / "unreal/Arela/Source/Arela/ArelaMap.h"


def test_the_game_reads_the_map_with_the_same_borders():
    text = HEADER.read_text()

    def number(name):
        return float(re.search(rf"\b{name} = (-?\d+)", text)[1])

    assert tuple(map(number, ("West", "South", "East", "North"))) == chart.BOUNDS
    assert number("High") == chart.HIGH


def test_land_stands_out_from_the_sea_and_the_border_is_soft():
    area = (-18000, -18000, 10000, 8000, 160)
    rows, columns = 26000 // 160, 28000 // 160
    distance = np.broadcast_to(
        (87 - np.arange(columns)) * 160.0, (rows, columns)
    ).astype("f4")
    height = np.where(distance < 0, 200.0, -30.0)  # the sea to the west
    picture = chart.draw(height, distance, area, 200)
    west, south, east, north = chart.BOUNDS
    assert picture.shape == (200, round(200 * (east - west) / (north - south)), 4)
    middle = picture[100]
    assert middle[190, :3].mean() > 1.5 * middle[70, :3].mean()
    assert middle[190, 3] > 0.9 and middle[70, 3] > 0.7
    edge = np.concatenate([picture[0], picture[-1], picture[:, 0], picture[:, -1]])
    assert edge[:, 3].max() < 0.02
