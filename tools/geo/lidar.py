"""The LiDAR of O Limo (PNOA third coverage, 2024): a compact copy of the points, by blocks."""

import json
import sys

import laspy
import numpy as np
import sources
from scipy import ndimage

LAZ = sources.CACHE / "data/lidar"
POINTS = sources.CACHE / "derived/limo_points"
ORIGIN = np.array([587000, 4845000, 0])  # EPSG:25829
BLOCK = 50  # metres
WAVES = 2.0  # metres: the tide was at 0.76 when the strips were flown
WEST, SOUTH, EAST, NORTH = -1000, -1000, 2000, 1000  # local metres
GROUND, NOISE, WATER = 2, 7, 9


def blocks(x, y):
    """Number of the block of each point: rows from the south, columns from the west."""
    row, column = np.floor((y - SOUTH) / BLOCK), np.floor((x - WEST) / BLOCK)
    return (row * ((EAST - WEST) // BLOCK) + column).astype(int)


def convert():
    """Copies the last returns of the LAZ files, without the noise, sorted by block."""
    parts = []
    for path in sorted(LAZ.glob("*.LAZ")):
        with laspy.open(path) as reader:
            scale, offset = reader.header.scales, reader.header.offsets - ORIGIN
            for chunk in reader.chunk_iterator(1_000_000):
                kind = np.asarray(chunk.classification)
                z = np.asarray(chunk.Z) * scale[2] + offset[2]
                last = np.asarray(chunk.return_number == chunk.number_of_returns)
                keep = last & (kind != NOISE) & (z > -8) & (z < 570)
                out = np.empty(keep.sum(), POINT)
                for i, axis in enumerate("xyz"):
                    raw = np.asarray(getattr(chunk, axis.upper()))[keep]
                    out[axis] = raw * scale[i] + offset[i]
                for band in ("red", "green", "blue", "nir"):
                    out[band] = np.asarray(getattr(chunk, band))[keep] >> 8
                out["kind"] = kind[keep]
                out["strip"] = np.asarray(chunk.point_source_id)[keep] % 256
                parts.append(out)
    points = np.concatenate(parts)
    del parts
    block = blocks(points["x"], points["y"])
    inside = (block >= 0) & (points["x"] < EAST) & (points["y"] < NORTH)
    order = np.argsort(np.where(inside, block, np.iinfo(int).max), kind="stable")
    order = order[: inside.sum()]
    count = (EAST - WEST) // BLOCK * ((NORTH - SOUTH) // BLOCK)
    first = np.concatenate(
        [[0], np.cumsum(np.bincount(block[inside], minlength=count))]
    )
    POINTS.mkdir(parents=True, exist_ok=True)
    np.save(POINTS / "first.npy", first)
    np.save(POINTS / "points.npy", points[order])
    print(json.dumps({"points": len(order)}))


POINT = np.dtype(
    [(axis, "f4") for axis in "xyz"]
    + [(band, "u1") for band in ("red", "green", "blue", "nir", "kind", "strip")]
)


def near(west, south, east, north):
    """The points inside a box, in local metres."""
    first = np.load(POINTS / "first.npy")
    points = np.load(POINTS / "points.npy", mmap_mode="r")
    columns = (EAST - WEST) // BLOCK
    c0, c1 = max((west - WEST) // BLOCK, 0), min((east - WEST) // BLOCK, columns - 1)
    r0, r1 = (
        max((south - SOUTH) // BLOCK, 0),
        min((north - SOUTH) // BLOCK, (NORTH - SOUTH) // BLOCK - 1),
    )
    rows = [
        points[first[r * columns + int(c0)] : first[r * columns + int(c1) + 1]]
        for r in range(int(r0), int(r1) + 1)
    ]
    out = np.concatenate(rows)
    inside = (
        (out["x"] >= west)
        & (out["x"] < east)
        & (out["y"] >= south)
        & (out["y"] < north)
    )
    return out[inside]


def greenness(points):
    """Vegetation index, -1 to 1: rock is under 0.1, plants above 0.2, also in the shade."""
    red, nir = points["red"].astype("f4"), points["nir"].astype("f4")
    return (nir - red) / (nir + red + 1)


def fill(values, known):
    """Smooth values for the unknown pixels, from the nearest known ones around."""
    out, left = np.where(known, values, 0).astype("f4"), ~known
    for sigma in (0.7, 1.5, 3, 6, 12, 25, 50):
        if not left.any():
            break
        weight = ndimage.gaussian_filter(known.astype("f4"), sigma)
        near = ndimage.gaussian_filter(np.where(known, values, 0).astype("f4"), sigma)
        found = left & (weight > 0.02)
        out[found] = near[found] / weight[found]
        left &= ~found
    return out


def pixel(points):
    """Pixel of each point in a raster of 1 m over the whole area, rows from the north."""
    column = np.floor(points["x"] - WEST).astype(int)
    row = np.ceil(NORTH - points["y"]).astype(int) - 1
    return np.clip(row, 0, NORTH - SOUTH - 1) * (EAST - WEST) + column


def average(at, values, shape):
    """Mean of the values that fall in each pixel, and how many there are."""
    size = shape[0] * shape[1]
    count = np.bincount(at, minlength=size)
    total = np.bincount(at, values, size)
    return (total / np.maximum(count, 1)).reshape(shape).astype("f4"), count.reshape(
        shape
    )


def slope(height):
    return np.hypot(*np.gradient(height))


def solid(points):
    """Which points are ground or rock, and the raster of 1 m they give (height, water).

    The supplier's classes hold on gentle ground, but on the cliffs they take rock for plants and
    even buildings. There a point also counts when it is not green, nor what surrounds it. Anywhere,
    it counts when it lies on the surface that the points accepted before it draw."""
    shape = (NORTH - SOUTH, EAST - WEST)
    at, kind, z = pixel(points), points["kind"], points["z"]
    ground, wet = kind == GROUND, kind == WATER
    # In the overlap of two strips the supplier leaves the waves unclassified.
    water = sea(at, wet | (~ground & (z < WAVES)), shape)
    dry = ~wet & ~water.ravel()[at]
    # Without plants: what is steep in the raster of all the points, and dull around.
    everything, count = average(at[dry], z[dry], shape)
    everything = fill(everything, (count > 0) | water)
    green, count = average(at, greenness(points), shape)
    around = ndimage.gaussian_filter(green, 2) / np.maximum(
        ndimage.gaussian_filter((count > 0).astype("f4"), 2), 0.01
    )
    steep = slope(ndimage.gaussian_filter(everything, 2)) > 0.9
    cliff = ndimage.binary_dilation(steep, iterations=8) & (around < 0.1)
    rock = dry & cliff.ravel()[at] & (greenness(points) < 0.15)

    row, column = np.divmod(at, shape[1])
    east, north = points["x"] - (column + 0.5 + WEST), points["y"] - (NORTH - row - 0.5)
    # A point well above ground that shows through is a plant: rock hides what is under it.
    mean, count = average(at[ground], z[ground], shape)
    under = ndimage.gaussian_filter(fill(mean, (count > 0) | water), 1.5)
    above = (z - under.ravel()[at]) / np.sqrt(1 + slope(under).ravel()[at] ** 2)
    shows = ndimage.uniform_filter(count.astype("f4"), 5) > 0.2
    rock &= ~(shows.ravel()[at] & (above > 1) & (kind != 6))
    good = dry & (ground | rock)
    for reach in (0.4, 0.4, 0.6, 0):
        # Every point is taken along the slope to the centre of its pixel.
        mean, count = average(at[good], z[good], shape)
        for _ in range(2):
            height = fill(mean, (count > 0) | water)
            down, right = np.gradient(ndimage.gaussian_filter(height, 1))
            tilt = right.ravel()[at] * east - down.ravel()[at] * north
            mean, count = average(at[good], (z - tilt)[good], shape)
        height = fill(mean, (count > 0) | water)
        if reach:
            away = z - tilt - height.ravel()[at]
            away /= np.sqrt(1 + right.ravel()[at] ** 2 + down.ravel()[at] ** 2)
            good = dry & (ground | rock | (abs(away) < reach))
    return good, height, water


def sea(at, wet, shape):
    """Pixels where most points are water, without specks smaller than 100 square metres."""
    count = np.bincount(at, minlength=shape[0] * shape[1]).reshape(shape)
    drops = np.bincount(at[wet], minlength=shape[0] * shape[1]).reshape(shape)
    share = ndimage.gaussian_filter(drops.astype("f4"), 1)
    share /= np.maximum(ndimage.gaussian_filter(count.astype("f4"), 1), 1e-3)
    # Pixels without points take after the nearest one that has some.
    nearest = ndimage.distance_transform_edt(
        count == 0, return_distances=False, return_indices=True
    )
    water = (share > 0.5)[tuple(nearest)]
    water[:NORTH, :-WEST] = True  # the square without a file, all sea
    for value in (True, False):
        regions, n = ndimage.label(water == value)
        small = np.bincount(regions.ravel(), minlength=n + 1) < 100
        water[small[regions] & (regions > 0)] = not value
    return water


def surface():
    """Writes the raster of 1 m, and marks the points that are ground or rock."""
    points = np.load(POINTS / "points.npy")
    good, height, water = solid(points)
    np.save(POINTS / "solid.npy", good)
    np.savez(POINTS / "surface.npz", height=height, water=water)
    print(json.dumps({"solid": int(good.sum()), "of": len(good)}))


def raster():
    """Height and water of the whole area, from the north-west corner."""
    with np.load(POINTS / "surface.npz") as saved:
        return saved["height"], saved["water"]


if __name__ == "__main__":
    convert() if "surface" not in sys.argv else None
    surface()
