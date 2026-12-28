"""Which tree stands where: plant.py [loose], plant.py thin <forest.f32> for the same with fewer trees
far from the shore and from David's route, plant.py clear <forest.f32> for the same without what stands
on a road, in the water or on something built, or plant.py scene <name> to cut a place out for preview.py.

Loose: the groves stand at random, not in rows like bricks.

Where something tall stands comes from the measured height of the plants and, where the wood is younger
than that measure, from the photograph (`canopy`). Every tree has a kind and a form of grow.py. Writes
strip/forest.f32: rows of east, north, up, turn, size and model (a number of grow.MODELS).
- The heart of the woods is made of groves, four trees in one model; borders, hedges and all that is
  near the shore or steep, of single trees.
- Single pines on the heath, where the photograph shows a dark dot and something stood already.
- Tall gorse and willow where the plants are of 1 to 3 m.
- Eucalyptus where the crowns in the photograph are bluer, pine where they are not and by the sea,
  oaks and chestnuts in hollows and among meadows, scrub where nothing is tall.
- The foot stands on the triangles of the tiles.
- Nothing on roads and tracks (strip/ways.png of tools/rock/village.py) nor within 2 m of their edges, in the
  water, nor on roofs, walls, quays and bridges (strip/things: houses_*.glb, solids.bin).
- No tree nor tall scrub on islets, nor low on a shore that the swell beats.
- By the sea and on the windward border of a wood, trees bent away from the sea."""

import json
import os
import sys
import zlib
from pathlib import Path

import numpy as np
import pyproj
from PIL import Image, ImageDraw
from scipy import interpolate, ndimage, spatial

sys.path.insert(0, str(Path(__file__).parents[1] / "rock"))
import glb
import grow
import solids
import ways
import wind

# ARELA_DERIVED: another folder, to try new data without touching what the game uses.
DERIVED = Path(os.environ.get("ARELA_DERIVED") or Path.home() / ".cache/arela/derived")
STRIP = DERIVED / "strip"
PHOTOS = Path.home() / ".cache/arela/data/geo"
LAND_COVER = Path.home() / ".cache/arela/data/landcover/wc21.tif"
LIGHT, ROUND = (-12000.0, -11488.0), 60.0  # Robaleira, where the game begins (m)
PERCH = (-11999.8, -11482.6)  # the lamp, where the gannet waits
WEST, TOP, SIDE, CELL = -14848.0, 5120.0, 5120, 4.0
SMALLEST = np.array([9.0, 6.5, 4.0, 0.0])  # metres, every kind
# David's flight of 27 December 2026, from the light of Robaleira to Ortegal: east and north.
ROUTE = [(-12000, -11481), (-12100, -10344), (-12058, -9536), (-10996, -7885)]
ROUTE += [(-10163, -6346), (-10295, -5106), (-9189, -4647), (-7937, -4849)]
ROUTE += [(-5902, -4990), (-3265, -3850), (-1561, -2579), (-125, -1308)]
ROUTE += [(1352, 59), (3211, 1093), (4031, 1413)]
GROVE_ROOM = 8.7  # metres between loose groves at least: as many as in rows
STEP = grow.GROVE_SIDE / 2  # metres from tree to tree
VERGE = 2.4  # metres from the edge of a road to the middle of a trunk
WET = 1.0  # metres over the sea: lower, the foot of a plant is in the water
LIMO = (-448.0, -1000.0, 1552.0, 1000.0)  # its ground has another raster
SIZES = np.array([(0.42, 1.45), (0.36, 1.4), (0.36, 1.4), (0.6, 1.7)])


def raster(name):
    return np.fromfile(STRIP / f"{name}.f32", "<f4").reshape(SIDE, SIDE)


def at(data, east, north, cell=CELL):
    place = ((TOP - north) / cell - 0.5, (east - WEST) / cell - 0.5)
    return ndimage.map_coordinates(data, place, order=1, mode="nearest")


def photograph():
    """Light of the ground without the blue of the air, in pixels of 2.5 m."""
    out = np.zeros((8192, 8192), "f4")
    for row in range(4):
        for column in range(4):
            image = Image.open(PHOTOS / f"ortho_strip_{row}_{column}.jpg")
            photo = (np.asarray(image, "f4") / 255) ** 2.2
            photo = np.maximum(photo - np.array([0.008, 0.032, 0.055], "f4"), 0)
            light = photo @ np.array([0.3, 0.6, 0.1], "f4")
            out[row * 2048 :, column * 2048 :][:2048, :2048] = light
    return out


def woodland():
    """Share of trees of ESA WorldCover 2021 (pixels of 10 m), in pixels of 8 m. It takes gorse for
    trees, so by itself it says little."""
    Image.MAX_IMAGE_PIXELS = None
    tags = Image.open(LAND_COVER).tag_v2
    wide, high = tags[322], tags[323]
    middle = np.arange(SIDE // 2) * 2 * CELL + CELL
    east, north = np.meshgrid(WEST + 587000 + middle, TOP + 4845000 - middle)
    turned = pyproj.Transformer.from_crs(25829, 4326, always_xy=True)
    lon, lat = turned.transform(east, north)
    x = ((lon - tags[33922][3]) / tags[33550][0]).astype(int)
    y = ((tags[33922][4] - lat) / tags[33550][1]).astype(int)
    which = y // high * -(-tags[256] // wide) + x // wide
    out = np.zeros(x.shape, "u1")
    with open(LAND_COVER, "rb") as raw:
        for tile in np.unique(which):
            raw.seek(tags[324][tile])
            data = np.frombuffer(zlib.decompress(raw.read(tags[325][tile])), "u1")
            here = which == tile
            out[here] = data.reshape(high, wide)[y[here] % high, x[here] % wide]
    return ndimage.gaussian_filter((out == 10).astype("f4"), 0.6)


def mills(plants, height):
    """Where the model of heights has a wind turbine: something of 20 m and more, alone on the heights."""
    lone = (plants > 8) & (ndimage.uniform_filter((plants > 3).astype("f4"), 25) < 0.06)
    labels, count = ndimage.label(ndimage.binary_dilation(lone, iterations=2))
    of = range(1, count + 1)
    tall = ndimage.maximum(plants, labels, of) > 20
    high = ndimage.mean(height, labels, of) > 400
    return np.concatenate([[False], tall & high])[labels]


def canopy(plants, light, trees, slope, shore):
    """Height of the plants today. Where the photograph is as dark as a wood and WorldCover has trees,
    a wood has grown since the plants were measured: its height, by patches, is invented."""
    light = ndimage.gaussian_filter(light, 2.4, truncate=2.5)
    place = (np.arange(SIDE) + 0.5) * 1.6 - 0.5
    place = np.meshgrid(place, place, indexing="ij")
    dark = ndimage.map_coordinates(light, place, order=1, mode="nearest")
    dark = 1 - wind.smoothstep(0.12, 0.19, dark)
    trees = np.repeat(np.repeat(trees, 2, 0), 2, 1)
    grown = dark * wind.smoothstep(0.3, 0.7, trees)
    grown *= (1 - wind.smoothstep(27, 34, slope)) * (shore < -6)
    random = np.random.default_rng(2)
    tall = random.normal(size=(SIDE // 8, SIDE // 8))
    tall = ndimage.zoom(ndimage.gaussian_filter(tall, 2.5), 8, order=1)
    tall = np.clip(9.5 + 3.2 * tall / tall.std(), 5, 15)
    return np.where(grown > 0.5, np.maximum(plants, tall), plants).astype("f4")


def lone_pines(light, plants, tall, slope):
    """Dark dots on open ground where something was measured: east, north and height."""
    found, edge = [], 20
    for top in range(0, len(light), 1024):  # in bands, for the memory
        first = max(top - edge, 0)
        band = light[first : top + 1024 + edge]
        dot = (band < 0.6 * ndimage.uniform_filter(band, 17)) & (band < 0.15)
        size = ndimage.uniform_filter(dot.astype("f4"), 5)
        calm = ndimage.gaussian_filter(band, 0.8)
        dot &= calm == ndimage.minimum_filter(calm, 3)
        row, column = np.nonzero(dot)
        mine = (row + first >= top) & (row + first < top + 1024)
        found.append(np.stack([row + first, column, size[row, column]])[:, mine])
    row, column, size = np.concatenate(found, 1)
    east, north = WEST + (column + 0.5) * 2.5, TOP - (row + 0.5) * 2.5
    place = ((TOP - north) / CELL).astype(int), ((east - WEST) / CELL).astype(int)
    some = ndimage.maximum_filter(plants, 3)[place]
    free = ndimage.maximum_filter(tall, 3)[place] < 3
    keep = free & (some > 0.6) & (slope[place] < 28)
    height = np.maximum(some, 3.2 + 5 * size)[keep]
    return east[keep], north[keep], np.clip(height, 3.4, 8.0)


def apart(place, radius, random):
    """Which of these places to keep so that none is nearer to another than radius (m, one for each,
    or for all) and no room is left over: the look of trees that nobody planted in rows."""
    radius = np.broadcast_to(radius, len(place))
    pairs = spatial.cKDTree(place).query_pairs(
        radius.max(initial=0), output_type="ndarray"
    )
    away = np.linalg.norm(place[pairs[:, 0]] - place[pairs[:, 1]], axis=1)
    pairs = pairs[away < np.minimum(radius[pairs[:, 0]], radius[pairs[:, 1]])]
    rank = random.permutation(len(place))
    kept, left = np.zeros(len(place), bool), np.ones(len(place), bool)
    while len(pairs):  # who comes first among its neighbours stays, and they go
        first = left.copy()
        a, b = pairs.T
        first[np.where(rank[a] < rank[b], b, a)] = False
        kept |= first
        left &= ~first
        left[b[first[a]]] = left[a[first[b]]] = False
        pairs = pairs[left[a] & left[b]]
    return kept | left


def places(tall, plants, shore, slope, built, random, loose=False):
    """Every tree or grove: east, north, height (m) and whether it is a grove."""
    sea = -shore
    heart = ndimage.uniform_filter((tall > 4.5).astype("f4"), 3) > 0.85
    heart &= (slope < 25) & (sea > 250) & ~ndimage.maximum_filter(built, 5)
    crowns = ndimage.maximum_filter(tall, 3)
    bushes = ndimage.uniform_filter((plants > 1).astype("f4"), 5)
    across = np.arange(WEST + STEP / 2, WEST + SIDE * CELL - 1, STEP)
    lines = np.arange(TOP - SIDE * CELL + STEP / 2, TOP - 1, STEP)
    across, lines = across[: len(across) // 2 * 2], lines[: len(lines) // 2 * 2]
    out = []

    def of(data, east, north):
        line = ((TOP - north) / CELL).astype(int).clip(0, SIDE - 1)
        return data[line, ((east - WEST) / CELL).astype(int).clip(0, SIDE - 1)]

    middles = None
    if loose:
        found = []
        for top in range(
            0, SIDE, 256
        ):  # in bands, for the memory: they clear each other below
            row, column = np.nonzero(heart[top : top + 256])
            row, column = np.repeat(row + top, 2), np.repeat(column, 2)
            x = WEST + (column + random.random(len(row))) * CELL
            y = TOP - (row + random.random(len(row))) * CELL
            spot = np.column_stack([x, y])
            spot = spot[np.linalg.norm(spot - LIGHT, axis=1) > 320]
            if len(spot):
                found.append(spot[apart(spot, GROVE_ROOM, random)])
        spot = np.concatenate(found) if found else np.zeros((0, 2))
        spot = spot[apart(spot, GROVE_ROOM, random)]
        middles = spatial.cKDTree(spot)
        high = of(tall, *spot.T)
        out.append(np.column_stack([spot, high, np.ones(len(spot))]))
    for block in np.split(lines, np.arange(200, len(lines), 200)):
        east, north = np.meshgrid(across, block)
        inside = of(heart, east, north)
        far = np.hypot(east - LIGHT[0], north - LIGHT[1]) > 320
        four = inside & far
        # Every second row starts one tree further on, like bricks.
        four[2::4] = np.roll(four[2::4], -1, 1)
        four[3::4] = np.roll(four[3::4], -1, 1)
        four = four.reshape(len(block) // 2, 2, -1, 2).all((1, 3))
        four[:, -1] = False
        four &= not loose
        x = east.reshape(len(block) // 2, 2, -1, 2).mean((1, 3))
        x[1::2] += STEP
        x, y = x[four], north.reshape(len(block) // 2, 2, -1, 2).mean((1, 3))[four]
        x, y = (v + random.uniform(-2.0, 2.0, x.size) for v in (x, y))
        out.append(np.column_stack([x, y, of(tall, x, y), np.ones(x.size)]))
        alone = ~np.repeat(np.repeat(four, 2, 0), 2, 1)
        alone[2::4] = np.roll(alone[2::4], 1, 1)
        alone[3::4] = np.roll(alone[3::4], 1, 1)
        x = east[alone] + random.uniform(-2.2, 2.2, alone.sum())
        y = north[alone] + random.uniform(-2.2, 2.2, alone.sum())
        if loose:
            free = middles.query(np.column_stack([x, y]), distance_upper_bound=6.5)[0]
            x, y = x[free > 6.5], y[free > 6.5]
        high, here = of(crowns, x, y), of(tall, x, y)
        away, thick = of(sea, x, y), of(bushes, x, y)
        tree = (high > 3.2) & (here > 2.2)
        bush = ~tree & (here > 1.1) & (thick > 0.35)
        bush &= random.random(x.size) < 0.6 - 0.35 * wind.smoothstep(700, 1500, away)
        keep = (tree | bush) & (away > 6) & ~of(built, x, y)
        height = np.where(tree, high, np.clip(1.3 * here, 2.2, 3.6))
        out.append(np.column_stack([x, y, height, np.zeros(x.size)])[keep])
    return np.concatenate(out)


def blueness(plants):
    """How blue the lit crowns are around every place, in pixels of 20 m, from 0 to 1 by order."""
    tall = plants > 5
    out = []
    for row in range(4):
        line = []
        for column in range(4):
            image = Image.open(PHOTOS / f"ortho_strip_{row}_{column}.jpg")
            photo = (np.asarray(image.resize((1280, 1280), 4), "f4") / 255) ** 2.2
            photo = np.maximum(photo - np.array([0.008, 0.032, 0.055], "f4"), 0)
            here = tall[row * 1280 :, column * 1280 :][:1280, :1280]
            light = photo.sum(-1)
            lit = here & (light > np.median(light[here]) if here.any() else False)
            parts = [
                (photo[..., i] * lit).reshape(256, 5, 256, 5).sum((1, 3))
                for i in (1, 2)
            ]
            line.append(np.stack(parts))
        out.append(np.concatenate(line, 2))
    green, blue = ndimage.gaussian_filter(np.concatenate(out, 1), (0, 2, 2))
    ratio = blue / (green + 1e-3)
    order = np.sort(ratio[green > 0.2])
    return (np.searchsorted(order, ratio) / len(order)).astype("f4")


def kinds(tall, blue, sea, hollow, share, noise):
    """Kind of every tree, from its height, the photograph, how far the sea is (m), how deep in a
    hollow it stands (m), how much wood there is around it (0 to 1) and some noise (-1 to 1)."""
    near = 1 - wind.smoothstep(150, 700, sea)
    gum = blue - 0.5 + 0.30 * noise - 0.45 * near
    gum = gum + 0.45 * wind.smoothstep(9, 17, tall)
    oak = 0.055 * np.clip(hollow, -4, 9) + 0.75 * (0.62 - share) - 0.5 * near
    oak = oak - 0.30 * noise - 0.8 * wind.smoothstep(12, 17, tall)
    pine = 0.02 + 0.33 * near
    choice = np.stack([gum, pine, oak], -1)
    choice[tall[:, None] < SMALLEST[:3]] = -9
    kind = choice.argmax(-1)
    low = tall < 4.6 + 1.3 * near + 0.8 * noise
    return np.where(low | (choice.max(-1) == -9), 3, kind)


def swell():
    """Height of the swell at sea against that of the open sea (docs/shore.md), in pixels of 4 m."""
    out = np.zeros((SIDE, SIDE), "f4")
    tiles = np.fromfile(DERIVED / "shore/tiles.f32", "<f4").reshape(-1, 4).astype(int)
    near = np.memmap(DERIVED / "shore/near.u16", "<u2", "r").reshape(-1, 130, 130, 8)
    for (column, row, *_), texels in zip(tiles, near, strict=True):
        place = np.s_[row * 128 :, column * 128 :]
        out[place][:128, :128] = texels[1:-1, 1:-1, 3] / 65535 * 4
    return out


def beaten(east, north, up, shore, high):
    """Where the waves let nothing tall grow: islets under 4 ha, and less than 4 m above the sea
    with swell within 40 m. By calm water, up the rivers and deep in the rias, trees stay."""
    place = ((TOP - north) / CELL).astype(int), ((east - WEST) / CELL).astype(int)
    lands, _ = ndimage.label(shore < 0, np.ones((3, 3)))
    size = np.bincount(lands.ravel()) * CELL**2 / 1e4
    islet = (lands[place] > 0) & (size[lands[place]] < 4)
    near = ndimage.maximum_filter(np.where(shore > 0, high, 0), int(40 / CELL) * 2 + 1)
    return islet | ((up < 4) & (near[place] > 0.5))


def turned(east, north):
    """Turn (as Unreal takes it, clockwise) that points a bent model, which leans to its local east."""
    return np.arctan2(-north, east)


def footing(east, north, up):
    """The ground under every tree, from the triangles that are drawn. trees.f32 has it from
    heights.f32, the highest point of every 2 m: on slopes the trees hung up to 2 m over the ground."""
    index = json.loads((STRIP / "tiles/tiles.json").read_text())
    place = np.column_stack([east, north])
    out, size = up.copy(), index["tile_m"]
    which = np.floor((place - (index["west"], index["south"])) / size).astype(int)
    key = which[:, 0] * 1000 + which[:, 1]
    for tile in index["tiles"]:
        mine = np.flatnonzero(key == tile["column"] * 1000 + tile["row"])
        if not len(mine):
            continue
        corner = np.array([tile["column"], tile["row"]]) * size
        corner = corner + (index["west"], index["south"])
        ground = glb.read(STRIP / "tiles" / tile["file"], (*corner, 0))[0]
        # Flat coordinates near zero: the triangulation wants them.
        flat = interpolate.LinearNDInterpolator(ground[:, :2] - corner, ground[:, 2])
        found = flat(place[mine] - corner)
        good = np.isfinite(found)
        out[mine[good]] = found[good]
    return out - 0.08


def robaleira(trees):
    """Round the light where the game begins: no tree, for the view from its gallery, and gorse,
    heather and bracken on the turf of the tiles."""
    random, light = np.random.default_rng(21), np.array(LIGHT)
    away = np.linalg.norm(trees[:, :2] - PERCH, axis=1)
    # Seen from close, the brushes of a young pine are stars: grown ones, however small.
    trees[
        (away < 150)
        & (trees[:, 5] // grow.FORMS == 1)
        & (trees[:, 5] % grow.FORMS < 2),
        5,
    ] += 2
    trees = trees[away >= ROUND]
    index = json.loads((STRIP / "tiles/tiles.json").read_text())
    origin, size = np.array([index["west"], index["south"]]), index["tile_m"]
    parts = []
    for tile in index["tiles"]:
        corner = origin + np.array([tile["column"], tile["row"]]) * size
        if ((corner - ROUND < light) & (light < corner + size + ROUND)).all():
            read = glb.read(STRIP / "tiles" / tile["file"], (*corner, 0))
            close = np.linalg.norm(read[0][:, :2] - light, axis=1) < ROUND + 20
            curve = 1.055 * np.maximum(read[2], 1e-9) ** (1 / 2.4) - 0.055
            green = np.where(read[2] <= 0.0031308, read[2] * 12.92, curve)[:, 1]
            parts.append(np.column_stack([read[0], green])[close])
    ground = np.concatenate(parts)
    shape = interpolate.LinearNDInterpolator(ground[:, :2] - light, ground[:, 2:])
    away = ROUND * np.sqrt(random.random(9000))
    turn = random.uniform(0, 2 * np.pi, len(away))
    spot = np.column_stack([np.cos(turn), np.sin(turn)]) * away[:, None]
    up, green = shape(spot).T
    slope = [shape(spot + d)[:, 0] - up for d in ((0.5, 0), (0, 0.5))]
    steep = 2 * np.hypot(*slope)
    noise = [wind.noise((spot + light) / 9 + k)[:, 0] for k in (3, 70)]
    noise = [n + random.normal(0, 0.07, len(spot)) for n in noise]
    # Gorse in thickets, bracken in others, heather between them; thinner towards the end.
    kind = np.where(noise[0] > 0.60, 0, np.where(noise[1] > 0.70, 2, 1))
    keep = (green > 0.55) & (up > 5) & (steep < 0.9) & (away > 7)
    keep &= random.random(len(spot)) < np.array([0.50, 0.85, 0.40])[kind]
    keep &= random.random(len(spot)) < 1.25 - away / ROUND
    keep &= (noise[1] > 0.30) | (kind != 1)  # bare turf
    # A bush does not grow in another.
    keep = np.flatnonzero(keep)
    room = np.array([0.42, 0.24, 0.34])[kind[keep]]
    pairs = spatial.cKDTree(spot[keep]).query_pairs(0.84, output_type="ndarray")
    apart = np.linalg.norm(spot[keep][pairs[:, 0]] - spot[keep][pairs[:, 1]], axis=1)
    pairs = pairs[apart < (room[pairs[:, 0]] + room[pairs[:, 1]])]
    free = np.ones(len(keep), bool)
    for a, b in pairs.tolist():
        free[b] &= not free[a]
    keep = keep[free]
    forms = np.array([f for _, f in grow.heath.SHRUBS.values()])
    first = grow.SHRUB + np.concatenate([[0], np.cumsum(forms)[:-1]])
    model = first[kind[keep]] + random.integers(0, 99, len(keep)) % forms[kind[keep]]
    scale = np.clip(random.lognormal(0, 0.22, len(keep)), 0.55, 1.5)
    rows = [spot[keep] + light, up[keep] - 0.03, random.uniform(0, 6.283, len(keep))]
    return trees, np.column_stack([*rows, scale, model])


def ground(east, north):
    """The ground beyond the tiles, as the game draws it: 8 m, or 1 m at O Limo."""
    relief = np.fromfile(STRIP / "relief.f32", "<f4").reshape(SIDE // 2, SIDE // 2)
    up = at(relief, east, north, 8)
    west, south, right, top = LIMO
    here = (east > west) & (east < right) & (north > south) & (north < top)
    limo = np.fromfile(DERIVED / "limo_1m_footing.f32", "<f4").reshape(2000, 2000)
    place = top - north[here] - 0.5, east[here] - west - 0.5
    up[here] = ndimage.map_coordinates(limo, place, order=1, mode="nearest")
    return up


def on_roads(foot, picture):
    """Which places (east, north) are on a road or within VERGE of its edge. picture: ways.png, whose
    pixels hold each a piece of the nearest road."""
    row, column = np.nonzero(picture[..., 3] > 40)
    azimuth, off, half, _ = picture[row, column].astype(float).T
    azimuth *= np.pi / 255
    normal = np.column_stack([np.sin(azimuth), np.cos(azimuth)])
    middle = np.column_stack(
        [WEST + (column + 0.5) * ways.CELL, TOP - (row + 0.5) * ways.CELL]
    )
    middle += normal * ((off - 128) * ways.STEP)[:, None]
    along = normal[:, ::-1] * (1, -1)
    points = (middle[:, None] + along[:, None] * np.arange(-3, 4)[:, None]).reshape(
        -1, 2
    )
    # In classes of a quarter of a metre.
    half = np.ceil(4 * ways.WIDTH * (half % 128)).repeat(7)
    out = np.zeros(len(foot), bool)
    for width in np.unique(half):
        near = spatial.cKDTree(points[half == width])
        away = near.query(foot, distance_upper_bound=width / 4 + VERGE)[0]
        out |= np.isfinite(away)
    return out


def in_water(foot):
    """Which places have the sea or a ria over them, or so near that the waves wet them."""
    out = at(raster("height"), *foot.T) < 4
    low = foot[out]
    out[out] = footing(*low.T, ground(*low.T)) < WET
    return out


def on_works(foot, room):
    """Which places have under them, or within room (m, one for each), something that is drawn over the
    ground: roofs, walls, quays, bridges, decks and the water of the rivers (things/houses_*.glb); and
    what has a mesh of its own, as the castle of Cedeira (things/solids.bin)."""
    out, cell, edge = np.zeros(len(foot), bool), 0.5, 64
    tree = spatial.cKDTree(foot)
    plans = [plan for plan, *_ in solids.read(STRIP / "things/solids.bin")[0]]
    middles = np.array([plan.mean(0) for plan in plans]).reshape(-1, 2)
    for path in sorted((STRIP / "things").glob("houses_*.glb")):
        index = np.array(path.stem.split("_")[1:], int)
        corner = np.array([WEST, TOP - 40 * 512]) + 512 * index
        near = tree.query_ball_point(corner + 256, 256 + edge, p=np.inf)
        if not near:
            continue
        points, _, _, triangles = glb.read(path, (*corner, 0))
        side = int((512 + 2 * edge) / cell)
        drawn = Image.new("1", (side, side), 1)
        pen = ImageDraw.Draw(drawn)
        plan = (points[:, :2] - corner + edge) / cell
        for corners in plan[triangles].reshape(-1, 6).tolist():
            pen.polygon(corners, fill=0)
        for i in np.flatnonzero((abs(middles - corner - 256) < 256 + edge).all(1)):
            pen.polygon(((plans[i] - corner + edge) / cell).ravel().tolist(), fill=0)
        away = ndimage.distance_transform_edt(np.asarray(drawn)) * cell
        place = ((foot[near] - corner + edge) / cell).astype(int).clip(0, side - 1)
        out[near] |= away[place[:, 1], place[:, 0]] <= room[near]
    return out


def obstructed(foot, bush):
    """Which places are on a road, in water or on something built. bush: they reach farther round them."""
    kinds = {
        "road": on_roads(foot, np.asarray(Image.open(STRIP / "ways.png"))),
        "water": in_water(foot),
        "works": on_works(foot, np.where(bush, 1.5, 0.75)),
    }
    for name, bad in kinds.items():
        print(name, (bad & ~bush).sum(), "trees", (bad & bush).sum(), "bushes")
    return np.logical_or.reduce(list(kinds.values()))


def cleared(trees, bad):
    """The trees without those that stand where bad(places, which are bushes) says. What is left of a
    grove goes on as single trees."""
    trees = trees.astype(float)
    kind = trees[:, 5].astype(int) - grow.GROVE
    grove = kind >= 0
    single = trees[~grove]
    kind_ = single[:, 5]
    bush = ((kind_ >= 3 * grow.FORMS) & (kind_ < grow.FINE)) | (kind_ >= grow.SHRUB)
    feet, flags, fours = [single[:, :2]], [bush], []
    for model in range(3 * grow.GROVES):
        rows = trees[kind == model]
        c, s = np.cos(rows[:, 3]), np.sin(rows[:, 3])
        four = []
        for which, turn, size, (x, y), _, _ in grow.quartet(
            *divmod(model, grow.GROVES)
        ):
            tree = rows.copy()  # the game turns them clockwise
            tree[:, 0] += (c * x + s * y) * rows[:, 4]
            tree[:, 1] += (c * y - s * x) * rows[:, 4]
            tree[:, 3] = (rows[:, 3] - turn) % (2 * np.pi)
            tree[:, 4] *= size
            tree[:, 5] = model // grow.GROVES * grow.FORMS + which
            four.append(tree)
        fours.append((rows, np.stack(four)))
        feet.append(fours[-1][1][..., :2].reshape(-1, 2))
        flags.append(np.zeros(len(feet[-1]), bool))
    gone = bad(np.concatenate(feet), np.concatenate(flags))
    gone = np.split(gone, np.cumsum([len(f) for f in feet])[:-1])
    whole, alone = [single[~gone[0]]], []
    for (rows, four), lost in zip(fours, gone[1:], strict=True):
        lost = lost.reshape(4, -1)
        some = lost.any(0)
        whole.append(rows[~some])
        alone.append(four[:, some][~lost[:, some]])
    alone = np.concatenate(alone)
    east, north = alone[:, :2].T
    alone[:, 2] = footing(east, north, ground(east, north))
    return in_order(np.concatenate([*whole, alone]))


def in_order(trees):
    """By tile and model, as the game reads them."""
    order = np.lexsort([trees[:, 5], trees[:, 1] // 1024, trees[:, 0] // 1024])
    return trees[order].astype("<f4")


def aside(east, north):
    """How far (m) a place is from the shore and from David's route, whichever is nearer. Of the
    shores 4.5 km from the route and more, those of the ria of Ortigueira, only 300 m count."""
    way = np.array(ROUTE, float)
    ends = np.concatenate(
        [[0], np.cumsum(np.linalg.norm(np.diff(way, axis=0), axis=1))]
    )
    along = np.arange(0, ends[-1], 50)
    way = np.column_stack([np.interp(along, ends, way[:, i]) for i in (0, 1)])
    route = spatial.cKDTree(way).query(np.column_stack([east, north]))[0]
    shore = -at(raster("shore"), east, north)
    other = wind.smoothstep(3000, 4500, route) * wind.smoothstep(300, 700, shore)
    return np.minimum(route, shore + 2300 * other)


def thinner(trees, away, random):
    """Fewer and larger trees in the heart of the woods, from 1.2 km of the shore and of the route on;
    all of it at 2.6 km. Borders, hedges, lone trees and pines on the heath stay as they are."""
    far = wind.smoothstep(1200, 2600, away)
    kind = trees[:, 5]
    grove = (kind >= grow.GROVE) & (kind < grow.GROVE + 3 * grow.GROVES)
    bush = (kind >= 3 * grow.FORMS) & (kind < grow.FINE)
    single = kind < 3 * grow.FORMS
    # Single trees thin out only where there is a wood round them.
    foot = trees[:, :2].astype(float)
    weight = np.where(grove, 4.0, 1.0) * (grove | single)
    cell = np.floor((foot - (WEST, TOP - SIDE * CELL)) / 40).astype(int)
    count = np.zeros((SIDE * int(CELL) // 40 + 1,) * 2)
    np.add.at(count, tuple(cell.T), weight)
    thick = count[tuple(cell.T)] / (40 / STEP) ** 2 > 0.6
    size = np.ones(len(trees))
    keep = ~bush | (random.random(len(trees)) > 0.85 * far)
    for mine, room, more in ((grove, 11.6, 1.3), (single & thick, 6.4, 1.22)):
        mine = np.flatnonzero(mine & (far > 0.05))
        keep[mine] = apart(foot[mine], 4 + (room - 4) * far[mine], random)
        size[mine] = 1 + (more - 1) * far[mine]
    out = trees.copy()
    most = np.concatenate(
        [SIZES[:, 1].repeat(grow.FORMS), np.full(len(grow.MODELS), 2)]
    )
    most[grow.GROVE :][: 3 * grow.GROVES] = SIZES[:3, 1].repeat(grow.GROVES)
    out[:, 4] = np.minimum(
        out[:, 4] * size, np.maximum(most[kind.astype(int)], out[:, 4])
    )
    return out[keep]


def forest(loose=False):
    random = np.random.default_rng(11)
    plants, height, coast = raster("plants"), raster("height"), raster("shore")
    plants[mills(plants, height)] = 0
    down, right = np.gradient(ndimage.gaussian_filter(height, 1), CELL)
    slope = np.degrees(np.arctan(np.hypot(down, right)))
    del down, right
    light = photograph()
    tall = canopy(plants, light, woodland(), slope, coast)
    cover = np.asarray(Image.open(STRIP / "cover.png"))[..., 3]  # houses and roads
    line = (np.arange(SIDE) * 1.6 + 0.8).astype(int)
    built = cover[np.ix_(line, line)] > 90
    pines = lone_pines(light, plants, tall, slope)
    del light, cover
    trees = places(tall, plants, coast, slope, built, random, loose)
    lone = np.column_stack([*pines, np.zeros(len(pines[0]))])
    first = len(trees)
    trees = np.concatenate([trees, lone])
    east, north, high = trees[:, :3].T
    grove = trees[:, 3] > 0
    blue = at(blueness(tall), east, north, 20)
    share = ndimage.uniform_filter((tall > 3).astype("f4"), 25)
    around = at(share, east, north)
    border = ndimage.uniform_filter((tall > 2.5).astype("f4"), 5)
    del plants, tall, share, slope, built
    mean = ndimage.gaussian_filter(height[::4, ::4], 12)
    hollow = at(mean, east, north, 16) - at(height, east, north)
    del height
    shore = coast[::4, ::4]
    sea = -at(shore, east, north, 16)
    down, right = np.gradient(ndimage.gaussian_filter(shore, 14))
    away = np.stack([-at(right, east, north, 16), at(down, east, north, 16)], -1)
    away /= np.maximum(np.linalg.norm(away, axis=1, keepdims=True), 1e-6)

    foot = np.column_stack([east, north])
    noise = 2.4 * (wind.noise(foot / 210 + 40)[:, 0] - 0.5)
    noise += 1.0 * (wind.noise(foot / 60 + 90)[:, 0] - 0.5)
    noise += random.normal(0, 0.16, len(trees))
    kind = kinds(high, blue, sea, hollow, around, np.clip(noise, -1.2, 1.2))
    kind[first:] = 1  # on the heath, pines
    kind[grove & (kind == 3)] = 1

    open_side = 1 - at(border, *(foot - 22 * away).T)
    bare = open_side * (1 - 0.65 * wind.smoothstep(300, 1500, sea))
    bare += 0.7 * (1 - wind.smoothstep(60, 320, sea))
    bent = ~grove & (random.random(len(trees)) < np.clip(bare, 0, 0.35))
    form = np.where(
        bent,
        random.integers(grow.BENT, grow.FORMS, len(trees)),
        random.integers(0, grow.BENT, len(trees)),
    )
    pine = (kind == 1) & ~bent  # the young ones are forms 0 and 1
    form = np.where(pine, form % 2 + 2 * (high > 10.5), form)
    turn = random.uniform(0, 2 * np.pi, len(trees))
    turn[bent] = (turned(*away.T) + random.normal(0, 0.75, len(trees)))[bent]
    size = high / np.array(grow.TALL)[kind] * random.lognormal(0, 0.10, len(trees))
    size *= np.where(bent, 0.88, 1.0)
    size = np.clip(size, *SIZES[kind].T)
    # A grove of small trees would leave its square half empty.
    size = np.where(grove, np.maximum(size, np.array([0.7, 0.68, 0.66, 1])[kind]), size)
    model = kind * grow.FORMS + form
    model = np.where(grove, grow.GROVE + kind * grow.GROVES + form, model)
    up = footing(east, north, ground(east, north))
    out = np.column_stack([east, north, up, turn, size, model])
    out = out[~beaten(east, north, up, coast, swell())]
    out = np.concatenate(robaleira(out))
    return in_order(out)


def scene(name, trees, eyes, reach=1700.0):
    """The ground (as the tiles have it) and the trees in front of some eyes."""
    middle = np.mean([e[:2] for e in eyes.values()], 0)
    keep = np.linalg.norm(trees[:, :2] - middle, axis=1) < reach
    rows = trees[keep].astype(float)
    colours = wind.tint(rows[:, :2])
    out = {"trees": np.column_stack([rows[:, :5], colours, rows[:, 5]])}
    height, step = raster("height"), 1
    r, c = (int((TOP - middle[1]) / CELL), int((middle[0] - WEST) / CELL))
    n = int(reach / CELL)
    row = np.arange(max(r - n, 0), min(r + n, SIDE), step)
    column = np.arange(max(c - n, 0), min(c + n, SIDE), step)
    cols, lines = np.meshgrid(column, row)
    east, north = WEST + (cols + 0.5) * CELL, TOP - (lines + 0.5) * CELL
    ground = np.column_stack([east.ravel(), north.ravel(), height[lines, cols].ravel()])
    Image.MAX_IMAGE_PIXELS = None
    photo = np.asarray(Image.open(STRIP / "colour.png"))
    at_ = [(x + 0.5) * CELL * photo.shape[0] / (SIDE * CELL) for x in (lines, cols)]
    shown = (photo[at_[0].astype(int), at_[1].astype(int)] / 255.0) ** 2.2
    out["colour"] = np.column_stack([shown.reshape(-1, 3), np.ones(shown.size // 3)])
    wide = len(column)
    a = (np.arange(len(row) - 1)[:, None] * wide + np.arange(wide - 1)).ravel()
    faces = [[a, a + wide, a + 1], [a + 1, a + wide, a + wide + 1]]
    out["triangles"] = np.concatenate([np.stack(f, 1) for f in faces])
    out["ground"] = ground
    for view, (e, n, u, azimuth, elevation) in eyes.items():
        turn, rise = np.radians(azimuth), np.radians(elevation)
        ahead = np.array([np.sin(turn), np.cos(turn), np.tan(rise)])
        out[f"eye_{view}"] = np.array([e, n, u], float)
        out[f"target_{view}"] = out[f"eye_{view}"] + 100 * ahead
    if name == "robaleira":  # near the eye only the drawn triangles will do
        corner = np.floor((middle - (WEST, -15360)) / 512).astype(int)
        origin = (*(corner * 512 + (WEST, -15360)), 0)
        path = STRIP / f"tiles/{corner[0]}_{corner[1]}.glb"
        out["ground"], _, mask, out["triangles"] = glb.read(path, origin)
        turf = np.clip(mask[:, 1:2] * 1.3, 0, 1)
        shown = turf * (0.075, 0.092, 0.032) + (1 - turf) * (0.085, 0.080, 0.066)
        out["colour"] = np.column_stack([shown, np.ones(len(shown))])
    out["names"] = np.array(grow.MODELS)
    out["change"] = np.array([260.0, 1000.0])
    out["jitter"] = np.random.default_rng(5).uniform(0.88, 1.14, len(rows))
    path = Path.home() / f".cache/arela/shots/arboles/{name}.npz"
    path.parent.mkdir(parents=True, exist_ok=True)
    np.savez(path, **out)
    print(path, len(rows), "trees")


def main():
    path = STRIP / "forest.f32"
    if sys.argv[1:2] == ["scene"]:
        # name, then name of the eye, east, north, up, azimuth and elevation of each
        name, *rest = sys.argv[2:]
        eyes = {
            rest[i]: [float(x) for x in rest[i + 1 : i + 6]]
            for i in range(0, len(rest), 6)
        }
        trees = np.fromfile(path, "<f4").reshape(-1, 6)
        return scene(name, trees, eyes)
    if sys.argv[1:2] == ["thin"]:
        trees = np.fromfile(sys.argv[2], "<f4").reshape(-1, 6)
        trees = thinner(trees, aside(*trees[:, :2].T), np.random.default_rng(5))
    elif sys.argv[1:2] == ["clear"]:
        trees = np.fromfile(sys.argv[2], "<f4").reshape(-1, 6)
    else:
        trees = forest(loose=sys.argv[1:] == ["loose"])
    before = len(trees)
    trees = cleared(trees, obstructed)
    print(before, "instances,", len(trees), "after clearing")
    # Other folders hold hard links to the file before: it is replaced, not written over.
    trees.tofile(path.with_suffix(".new"))
    path.with_suffix(".new").replace(path)
    count = np.bincount(trees[:, 5].astype(int), minlength=len(grow.MODELS))
    print(dict(zip(grow.MODELS[grow.FINE :], count[grow.FINE :].tolist(), strict=True)))
    print("groves", dict(zip(grow.KINDS, count[grow.GROVE :].reshape(3, -1).sum(1))))
    count = count[: grow.FINE].reshape(4, 6)
    for name, forms in zip(grow.KINDS, count, strict=True):
        print(name, forms.sum(), "of them bent", forms[grow.BENT :].sum())


if __name__ == "__main__":
    main()
