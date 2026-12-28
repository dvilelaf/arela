"""The strip of the coast from Vilarrube to Ortegal: what grows and what is built on it.

strip.py download | cover    (tools/geo/run does both; docs/data.md)

cover writes, over BOX, in ~/.cache/arela/derived/strip:
- height, shore (metres to the shoreline, as <name>_coastdist): 4 m, format of docs/formats.md.
- relief: the same height, 8 m. plants: height of the vegetation, 4 m.
- colour.png: the colour of the ground as paint.py makes it from the orthophoto.
- cover.png: R sand, G meadow, B wood, A houses and roads."""

import json
import multiprocessing
import os
import sys
import urllib.parse
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor

import build
import look
import numpy as np
import paint
import sources
from PIL import Image, ImageDraw
from scipy import ndimage

# West, south, east, north: whole tiles of 512 m.
BOX = (-14848, -15360, 5632, 5120)
SIDE = 8192  # pixels of the pictures, 2.5 m each
CELL = (BOX[2] - BOX[0]) / SIDE
PARTS = 4  # requests along each side of the orthophoto
CADASTRE = "https://www.catastro.hacienda.gob.es/INSPIRE/Buildings/15"
OUT = build.DERIVED / "strip"
TOWNS = ("15022-CEDEIRA", "15088-VALDOVIÑO", "15095-CARIÑO")
MODELS = ("mdsn_v025", "mdsn_e025")
ROADS = "https://api-features.idee.es/collections/roadlink/items"


def utm30_box():
    x, y = build.local(build.TO_UTM30, *np.meshgrid([BOX[0], BOX[2]], [BOX[1], BOX[3]]))
    return x.min(), y.min(), x.max(), y.max()


def photo_parts():
    """(name, box in EPSG:25829, column, row) of every request."""
    side = (BOX[2] - BOX[0]) / PARTS
    for row in range(PARTS):
        for column in range(PARTS):
            west = build.ORIGIN[0] + BOX[0] + column * side
            north = build.ORIGIN[1] + BOX[3] - row * side
            box = (west, north - side, west + side, north)
            yield f"strip_{row}_{column}", box, column, row


def heights(name):
    """Heights over the ground of the vegetation or of the buildings, 2.5 m."""
    corner, cell = (-1005856.923, 4866831.867), 2.502227
    return sources.wcs(sources.MDS, name, utm30_box(), cell, corner)


def road_lines():
    """Centre lines of the roads, in local metres."""
    lon, lat = build.local(
        build.TO_LONLAT, *np.meshgrid([BOX[0], BOX[2]], [BOX[1], BOX[3]])
    )
    box = f"{lon.min():.4f},{lat.min():.4f},{lon.max():.4f},{lat.max():.4f}"
    out, start = [], 0
    while True:
        params = {"f": "json", "limit": 5000, "offset": start, "bbox": box}
        path = sources.DATA / f"roads_{start}.json"
        reply = json.loads(sources.fetch(sources.query(ROADS, params), path))
        for feature in reply["features"]:
            shape = feature["geometry"]
            lines = shape["coordinates"]
            for line in [lines] if shape["type"] == "LineString" else lines:
                lonlat = np.array(line)[:, :2]
                e, n = build.TO_LONLAT.transform(*lonlat.T, direction="INVERSE")
                out.append(np.column_stack([e - build.ORIGIN[0], n - build.ORIGIN[1]]))
        start += len(reply["features"])
        if not reply["features"] or start >= reply["numberMatched"]:
            return out


def download():
    for name, box, _, _ in photo_parts():
        sources.orthophoto(name, box, (SIDE // PARTS, SIDE // PARTS))
    for town in TOWNS:
        code = town[:5]
        url = f"{CADASTRE}/{urllib.parse.quote(town)}/A.ES.SDGC.BU.{code}.zip"
        sources.fetch(url, sources.DATA / f"cadastre/{code}.zip")
    road_lines()
    with ThreadPoolExecutor(2) as pool:
        list(pool.map(heights, MODELS))


def sampled(grid, area):
    """A grid of EPSG:25830 at the centres of an area."""
    es, ns = build.centres(area)
    out = np.empty((len(ns), len(es)), "f4")
    for i in range(0, len(ns), 512):
        x, y = build.local(build.TO_UTM30, *np.meshgrid(es, ns[i : i + 512]))
        at = grid.rowcol(x, y)
        out[i : i + 512] = ndimage.map_coordinates(grid.data, at, order=1)
    return out


def grown(values, known, sizes=(2, 5, 14, 40)):
    """Fills the unknown pixels of (rows, columns, channels) from the known ones around."""
    out, left = values * known[..., None], ~known
    for size in sizes:
        weight = ndimage.gaussian_filter(known.astype("f4"), size)
        found = left & (weight > 0.02)
        for i in range(values.shape[2]):
            near = ndimage.gaussian_filter(values[..., i] * known, size)
            out[found, i] = near[found] / weight[found]
        left &= ~found
    return out, left


def clear(photo):
    """Linear colours without the blue of the air between the plane and the ground."""
    photo = (photo.astype("f4") / 255) ** 2.2
    clean = np.maximum(photo - np.array([0.008, 0.032, 0.055], "f4"), 0)
    return clean * np.array([1, 0.98, 1.05], "f4")


def shares_of(photo):
    """Light, greenness and warmth of a clear photograph."""
    light = photo @ np.array([0.3, 0.6, 0.1], "f4")
    total = photo.sum(-1) + 0.02
    green = (photo[..., 1] - photo[..., 0]) / total
    warm = (photo[..., 0] - photo[..., 2]) / total
    return light, green, warm


def sandy(photo, height, shore, slope, houses, cell):
    """Sand, dry at low tide: low, flat, pale, not bluish like foam, and in large patches only."""
    step = build.smoothstep
    light, _, warm = (ndimage.gaussian_filter(x, 3 / cell) for x in shares_of(photo))
    # Far from the water, only what is as white as nothing but dry sand is.
    least = 0.29 + 0.11 * step((-shore - 330) / 120)
    sand = step((light - least) / 0.12) * step((warm + 0.09) / 0.05) * (light < 0.85)
    sand *= step((9 - height) / 4) * step((14 - slope) / 6) * (houses < 1.5)
    sand *= step((shore + 2400) / 300)
    # At the foot of a cliff it is foam, or boulders.
    cliff = ndimage.gaussian_filter((slope > 32).astype("f4"), 30 / cell)
    sand *= 1 - step((cliff - 0.05) / 0.15)
    keep = ndimage.binary_opening(sand > 0.4, iterations=round(5 / cell))
    labels, count = ndimage.label(keep)
    size = np.bincount(labels.ravel(), minlength=count + 1) * cell**2
    size[0] = 0
    keep = ndimage.binary_dilation(size[labels] > 5000, iterations=round(10 / cell))
    return np.where(keep, sand, 0).astype("f4")


def channels(photo, height, shore, slope, cell):
    """Water that the ground model takes for land: the channels of the rivers and tidal flats."""
    step = build.smoothstep
    red, green = (ndimage.gaussian_filter(photo[..., i], 5 / cell) for i in (0, 1))
    water = step((0.68 - red / (green + 1e-3)) / 0.12) * step((1.6 - height) / 0.6)
    # The sea has its own depth.
    water *= step((10 - slope) / 4) * (shore > -2500) * (shore < -8)
    keep = ndimage.binary_opening(water > 0.5, iterations=1)
    return np.where(ndimage.binary_dilation(keep, iterations=2), water, 0)


def blunt(height, shore):
    """Islets without the needles that the model of surfaces grows on them (birds, spray, noise)."""
    labels, count = ndimage.label(shore < 0)
    size = np.bincount(labels.ravel(), minlength=count + 1)[labels] * 16
    islet = (shore < 0) & (size < 40000)
    return np.where(islet, np.minimum(height, 9 + 2.0 * -shore), height).astype("f4")


def classify(photo, height, shore, slope, plants, houses, sand):
    """The photograph (linear) without shadows, water and roofs, the shares of sand, meadow and wood,
    and where there was a shadow. photo: clear; everything on the same pixels."""
    step = build.smoothstep
    light, green, _ = shares_of(photo)
    calm = [ndimage.gaussian_filter(x, 1.5) for x in (light, green)]
    # The beach goes on under the water, and over the flats that the tide covers.
    drowned = np.maximum(step((shore + 4) / 8), step((1.1 - height) / 0.4))
    wet = grown(sand[..., None], (drowned < 0.5) | (sand > 0.5), (4, 10, 25, 60))[0]
    under = step((wet[..., 0] - 0.15) / 0.3) * drowned * step((12 - slope) / 6)
    sand = np.maximum(sand, under)
    wood = step((ndimage.gaussian_filter(plants, 1.5) - 2.2) / 2.0) * (1 - sand)
    wood *= step((56 - slope) / 12)
    meadow = step((calm[1] + 0.005) / 0.035) * step((calm[0] - 0.10) / 0.08)
    meadow *= (1 - wood) * (1 - sand) * step((40 - slope) / 12)
    meadow *= step((height - 1.5) / 1.5)
    # In the shadows the photograph only says a little of how light it was.
    known = (shore < -6) & (light < 0.75) & (houses < 1.5)
    shade = 1 - step((light - 0.05) / 0.05) * step(
        (0.03 - photo[..., 2] + photo[..., 0]) / 0.03
    )
    usual = 0.27 * (1 - wood) + 0.09 * wood
    tint = np.array([1.06, 1.03, 0.76], "f4") + wood[..., None] * np.array(
        [-0.21, 0.06, -0.18], "f4"
    )
    light = np.where(shade > 0, light + shade * 0.85 * (usual - light), light)
    colour = photo + shade[..., None] * (light[..., None] * tint - photo)
    colour, left = grown(colour.astype("f4"), known)
    colour[left] = (0.24, 0.23, 0.17)
    shade = np.where(known, shade, 1).astype("f4")
    return colour, np.stack([sand, meadow, wood], -1), shade


def draw(size, corner):
    """Share of house or road of every pixel of a square whose north-west corner is given."""
    image = Image.new("L", (size, size))
    pen = ImageDraw.Draw(image)
    for line in ROAD_LINES:
        at = (line - corner) * (1, -1) / CELL
        if (at.max(0) > 0).all() and (at.min(0) < size).all():
            pen.line([tuple(p) for p in at.tolist()], fill=150, width=2)
    return np.asarray(image, "f4") / 255


def part(place):
    """One of the PARTS x PARTS pieces of the two pictures, with some context around."""
    row, column = place
    side, edge = SIDE // PARTS, 160
    west = BOX[0] + (column * side - edge) * CELL
    north = BOX[3] - (row * side - edge) * CELL
    size = side + 2 * edge
    top, left = row * side, column * side
    rows, cols = (
        np.clip(np.arange(size) + first - edge, 0, SIDE - 1) for first in (top, left)
    )
    photo = clear(PHOTO[np.ix_(rows, cols)])
    at = np.arange(size) * CELL + CELL / 2
    rows = (BOX[3] - (north - at)) / 4 - 0.5
    cols = (west + at - BOX[0]) / 4 - 0.5
    grid = np.meshgrid(rows.astype("f4"), cols.astype("f4"), indexing="ij")
    height, shore, plants, houses, slope, sand = (
        ndimage.map_coordinates(x, grid, order=1, mode="nearest") for x in FIELDS
    )
    colour, cover, shade = classify(photo, height, shore, slope, plants, houses, sand)
    places = np.meshgrid((west + at).astype("f4"), (north - at).astype("f4"))
    colour = paint.paint(colour, height, slope, cover, shade, *places, CELL)
    built = np.maximum(
        draw(size, np.array([west, north])), build.smoothstep((houses - 1.2) / 1.2)
    )
    built *= shore < 4
    inner = np.s_[edge : edge + side, edge : edge + side]
    colour = np.round(np.clip(colour, 0, 1) ** (1 / 2.2) * 255).astype("u1")
    cover = np.dstack([cover, built])
    return (
        place,
        colour[inner],
        np.round(np.clip(cover, 0, 1) * 255).astype("u1")[inner],
    )


def cover():
    global PHOTO, FIELDS, ROAD_LINES
    OUT.mkdir(parents=True, exist_ok=True)
    side = SIDE // PARTS
    PHOTO = np.zeros((SIDE, SIDE, 3), "u1")
    for name, box, column, row in photo_parts():
        image = np.asarray(sources.orthophoto(name, box, (side, side)))
        PHOTO[row * side : (row + 1) * side, column * side : (column + 1) * side] = (
            image
        )
    area = (*BOX, 4)
    height, shore = build.Coast().sample(area, 0)
    slope = look.slope(ndimage.gaussian_filter(height, 1), 4)
    plants, houses = (sampled(heights(name), area) for name in MODELS)
    small = Image.fromarray(PHOTO).resize(height.shape[::-1], Image.Resampling.BOX)
    sand = sandy(clear(np.asarray(small)), height, shore, slope, houses, 4)
    # Banks that the shoreline, at mean sea level, leaves in the water, stand half a metre out.
    bank = (sand > 0.5) & (shore > 0)
    height = np.where(bank, np.maximum(height, 0.6 * sand), height).astype("f4")
    height = np.where(
        sand > 0, height + sand * (ndimage.gaussian_filter(height, 2) - height), height
    ).astype("f4")
    clean = clear(np.asarray(small))
    water = channels(clean, height, shore, slope, 4) * (1 - sand)
    height = np.where(water > 0, height + water * (-1.3 - height), height).astype("f4")
    height = blunt(height, shore)
    land = ((shore < 0) | bank) & (height > 0)
    shore = build.signed_distance(build.drop_specks(land, 6), 4)
    # Plantations younger than the model of heights are only dark in the photograph.
    dark = ndimage.gaussian_filter(clean @ np.array([0.3, 0.6, 0.1], "f4"), 2.5)
    dark = build.smoothstep((0.115 - dark) / 0.04) * (slope < 32) * (height < 400)
    seen = np.random.default_rng(2).normal(size=height.shape).astype("f4")
    seen = 7.5 + 9 * ndimage.gaussian_filter(seen, 12) * 12
    plants = np.maximum(plants, np.where(dark > 0.5, np.clip(seen, 4, 13), 0))
    plants = np.where((shore < 0) & (houses < 1.5), np.maximum(plants, 0), 0)
    # On cliffs the model takes rock for trees.
    plants = plants.astype("f4") * build.smoothstep((55 - slope) / 10)
    build.DERIVED, whole = OUT, build.DERIVED
    build.save("height", height, area)
    build.save("shore", shore, area)
    build.save("relief", build.halve(height, 2), (*BOX, 8))
    build.save("plants", plants, area)
    build.DERIVED = whole
    FIELDS = [height, shore, plants, houses, slope, sand]
    ROAD_LINES = road_lines()
    colour, shares = np.zeros((SIDE, SIDE, 3), "u1"), np.zeros((SIDE, SIDE, 4), "u1")
    places = [(row, column) for row in range(PARTS) for column in range(PARTS)]
    # Some 3 GB each. Unlike Pool, this fails when one is killed, instead of waiting for ever.
    fork = multiprocessing.get_context("fork")
    with ProcessPoolExecutor(2, mp_context=fork) as pool:
        for (row, column), one, two in pool.map(part, places):
            at = np.s_[
                row * side : (row + 1) * side, column * side : (column + 1) * side
            ]
            colour[at], shares[at] = one, two
    for name, data in (("colour", colour), ("cover", shares)):
        path = OUT / f"{name}.part.png"
        Image.fromarray(data).save(path, compress_level=1)
        os.replace(path, OUT / f"{name}.png")


if __name__ == "__main__":
    {"download": download, "cover": cover}[sys.argv[1]]()
