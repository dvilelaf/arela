"""The relief of 8 m that the game draws where the strip has no tile, out at sea and inland: the ground
that works.py has worked, as the tiles have it, and under the sea bent to meet the reefs that coast.py
has invented in them. strip.py writes the one of before: in the ria of Cedeira its floor was 2 m
higher than that of the tiles, a straight step in the colour of the sea.
Again after every change of works.py or of the tiles (tools/rock/run bed). Writes strip/relief.f32, no
mesh."""

import json

import coast
import numpy as np
import relief

CELL = 8
SIDE = coast.TILE // CELL  # cells of a tile
REACH = 8  # cells, how far from a tile the floor bends


def halved(flat):
    rows, cols = flat.shape
    return flat.reshape(rows // 2, 2, cols // 2, 2).mean((1, 3), dtype="f8")


def meet(ground, tiles, edges):
    """Bends the sea floor to the heights of the tiles on their outer borders. ground: north first;
    tiles: (column, row) from the south-west; edges: heights of each, 257 x 257, north first."""
    rows, cols = ground.shape
    off, total, nearest = np.zeros((3, rows, cols))
    known = set(tiles)
    # The same for the four borders: the raster is turned until the border is the northern one.
    for turn in range(4):
        views = [np.rot90(x, turn) for x in (ground, off, total, nearest)]
        base, off_, total_, nearest_ = views
        for (column, row), heights in zip(tiles, edges, strict=True):
            out = [(0, 1), (1, 0), (0, -1), (-1, 0)][turn]
            if (column + out[0], row + out[1]) in known:
                continue
            corner = [
                (rows - (row + 1) * SIDE, column * SIDE),
                (cols - (column + 1) * SIDE, rows - (row + 1) * SIDE),
                (row * SIDE, cols - (column + 1) * SIDE),
                (column * SIDE, row * SIDE),
            ][turn]
            top, left = corner
            if top < 1:
                continue
            # Heights every 2 m, at the middle of the cells.
            line = np.rot90(heights, turn)[0, 2::4]
            here = np.s_[left : left + SIDE]
            plain = (base[top - 1, here] + base[top, here]) / 2
            wet = relief.smoothstep(-0.3, -1.3, np.maximum(line, plain))
            first, last = max(left - REACH, 0), min(left + SIDE + REACH, base.shape[1])
            low = max(top - REACH, 0)
            along = np.clip(np.arange(first, last) - left, 0, SIDE - 1)
            beyond = np.arange(first, last) - left - along
            away = np.hypot(np.arange(top - 1, low - 1, -1)[:, None] - top + 1, beyond)
            fade = 1 - relief.smoothstep(0, REACH, away)
            some = np.s_[low:top, first:last]
            weight = (fade / (away + 0.2))[::-1]
            off_[some] += weight * ((line - plain) * wet)[along]
            total_[some] += weight
            nearest_[some] = np.maximum(nearest_[some], fade[::-1])
            # The border runs between two cells: the one inside, which is not drawn, bends as well.
            off_[top, here] += (line - plain) * wet * 5
            total_[top, here] += 5
            nearest_[top, here] = 1
    return ground + off / np.maximum(total, 1e-9) * nearest


def main():
    strip = relief.DERIVED / "strip"
    tiles = json.loads((strip / "tiles/tiles.json").read_text())["tiles"]
    edges = np.fromfile(strip / "tiles/heights.f32", "<f4").reshape(-1, 257, 257)
    places = [(tile["column"], tile["row"]) for tile in tiles]
    ground = meet(halved(coast.Fields().flat), places, edges)
    part = strip / "relief.new"
    ground.astype("<f4").tofile(part)
    # A link to the data of another folder is not followed.
    part.replace(strip / "relief.f32")


if __name__ == "__main__":
    main()
