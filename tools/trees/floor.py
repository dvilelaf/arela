"""The ground under the woods, as they are planted: floor.py <folder>

Makes cover.png (B, wood) and colour.png of tools/geo/strip.py again in <folder>, from its forest.f32: litter
under every tree, and none where the model of heights saw trees that are not planted. The rest of both
pictures stays as it was. Only the two textures of the ground have to be imported again, no tile."""

import sys
from pathlib import Path

import numpy as np
from grow import FORMS, GROVE, GROVES
from PIL import Image
from scipy import ndimage

sys.path.insert(0, str(Path(__file__).parents[1] / "geo"))
import strip

# Ground under the crowns (m2, as modelled) of a gum, a pine and an oak, and of a grove of each.
CROWN = (34, 34, 76)
GROVE_CROWN = (120, 130, 130)


def wood(trees):
    """0 to 1: how much of a wood every pixel has. A tree alone makes about a half, which the ground
    material draws as a ragged patch; bushes make nothing."""
    kind = trees[:, 5].astype(int)
    area = np.zeros(len(trees))
    for i in range(3):
        area[(kind >= i * FORMS) & (kind < (i + 1) * FORMS)] = CROWN[i]
        first = GROVE + i * GROVES
        area[(kind >= first) & (kind < first + GROVES)] = GROVE_CROWN[i]
    area *= trees[:, 4] ** 2 / strip.CELL**2
    column = (trees[:, 0] - strip.BOX[0]) / strip.CELL
    row = (strip.BOX[3] - trees[:, 1]) / strip.CELL
    inside = (column >= 0) & (column < strip.SIDE) & (row >= 0) & (row < strip.SIDE)
    at = (row[inside].astype(int), column[inside].astype(int))
    crowns = np.zeros((strip.SIDE, strip.SIDE), "f4")
    np.add.at(crowns, at, area[inside])
    return np.clip(1.4 * ndimage.gaussian_filter(crowns, 1.6), 0, 1)


def repaint(shares, colour, trees):
    """The two pictures with the woods of trees. shares and colour: those of strip.py."""
    now = wood(trees)
    now *= 1 - np.maximum(shares[..., 0], shares[..., 3]) / 255  # not on sand and roads
    changed = abs(now - shares[..., 2] / 255) > 0.05
    # strip.py takes the wood from the height of the plants, at 4 m; this gives it that of now.
    side, n = strip.FIELDS[0].shape[0], strip.SIDE
    place = (np.arange(side) + 0.5) * n / side - 0.5
    grid = np.meshgrid(place, place, indexing="ij")
    share = ndimage.map_coordinates(now, grid, order=1, mode="nearest")
    strip.FIELDS[2] = (2.2 + 2 * share).astype("f4")
    new, colour = shares.copy(), colour.copy()
    piece = n // strip.PARTS
    for row in range(strip.PARTS):
        for column in range(strip.PARTS):
            here = np.s_[
                row * piece : (row + 1) * piece, column * piece : (column + 1) * piece
            ]
            if changed[here].any():
                _, one, two = strip.part((row, column))
                colour[here][changed[here]] = one[changed[here]]
                new[here][..., 1][changed[here]] = two[..., 1][changed[here]]
    new[..., 2] = np.round(255 * now)
    return new, colour


def load(old):
    """What strip.part() reads, from the results of strip.py."""
    raster = {}
    for name in ("height", "shore"):
        raster[name] = np.fromfile(old / f"{name}.f32", "<f4")
        side = round(raster[name].size ** 0.5)
        raster[name] = raster[name].reshape(side, side)
    area = (*strip.BOX, 4)
    slope = strip.look.slope(ndimage.gaussian_filter(raster["height"], 1), 4)
    houses = strip.sampled(strip.heights(strip.MODELS[1]), area)
    sand = Image.open(old / "cover.png").getchannel("R")
    sand = np.asarray(sand.resize((side, side), Image.Resampling.BOX), "f4") / 255
    strip.FIELDS = [*raster.values(), None, houses, slope, sand]
    strip.ROAD_LINES = []  # the roads stay as they are
    strip.PHOTO = np.zeros((strip.SIDE, strip.SIDE, 3), "u1")
    piece = strip.SIDE // strip.PARTS
    for name, box, column, row in strip.photo_parts():
        image = strip.sources.orthophoto(name, box, (piece, piece))
        at = np.s_[
            row * piece : (row + 1) * piece, column * piece : (column + 1) * piece
        ]
        strip.PHOTO[at] = np.asarray(image)


def main(folder):
    old = Path.home() / ".cache/arela/derived/strip"
    load(old)
    trees = np.fromfile(folder / "forest.f32", "<f4").reshape(-1, 6)
    pictures = [np.asarray(Image.open(old / f"{x}.png")) for x in ("cover", "colour")]
    for name, data in zip(("cover", "colour"), repaint(*pictures, trees), strict=True):
        part = folder / f"{name}.part.png"
        Image.fromarray(data).save(part, compress_level=1)
        part.replace(folder / f"{name}.png")  # a new file: it may be a link


if __name__ == "__main__":
    Image.MAX_IMAGE_PIXELS = None
    main(Path(sys.argv[1]))
