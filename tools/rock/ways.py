"""The picture from which ground.hlsl paints tracks, lanes and roads on the ground: strip/ways.png.

A pixel of 5 m does not hold a colour but the piece of the nearest road, as a straight line, so that
the shader knows to the centimetre how far any place is from its middle: R, azimuth of the normal of
the line (0 to 180 degrees); G, distance from the centre of the pixel to the line along that normal
(128 is 0, STEP metres each); B, half of its width (from 128 on, if it is paved); A, how much of it is
left, 0 where there is none."""

import numpy as np
from PIL import Image
from scipy import ndimage
from scipy.spatial import cKDTree
from works import along, near

CELL, SIDE = 5.0, 4096
STEP = 1 / 10  # metres of a step of G
WIDTH = 1 / 24  # metres of a step of B
REACH = 12.0  # metres from a road that know of it
LOST = 18.0  # metres in which a loose end is lost in the grass


def pieces(points, width, paved, loose, bridge=None):
    """width: one, or one for every point. bridge: the points that nothing is painted under. Points every metre: plan, normal, half width, paved and strength."""
    wide = np.broadcast_to(np.asarray(width, float), len(points))
    line = along(np.column_stack([points[:, :2], wide]), 1.0)
    line, wide = line[:, :2], line[:, 2]
    if len(line) < 4:
        return None
    # The IGN draws them with corners.
    soft = ndimage.gaussian_filter1d(line, 3, axis=0, mode="nearest")
    ends = np.minimum(np.arange(len(line)), np.arange(len(line))[::-1])
    line += (soft - line) * np.clip(ends / 6, 0, 1)[:, None]
    way = np.gradient(line, axis=0)
    way /= np.maximum(np.hypot(*way.T), 1e-9)[:, None]
    much, at = np.ones(len(line)), np.arange(len(line))
    for lost, away in zip(loose, (at, at[::-1]), strict=True):
        much = np.minimum(much, np.clip(away / LOST, 0, 1) if lost else 1)
    if bridge is not None and bridge.any():
        tree = cKDTree(points[:, :2])
        much = np.where(bridge[tree.query(line)[1]], 0, much)
    out = np.column_stack([line, -way[:, 1], way[:, 0], 0 * at, 0 * at, much])
    out[:, 4], out[:, 5] = wide / 2, paved
    # Where two roads meet, none goes on beyond the other.
    return out[0 if loose[0] else 1 : None if loose[1] else -1]


def picture(roads, west, top, side=SIDE):
    """roads: points, width, whether it is paved, whether each end is loose, and maybe its bridges."""
    found = [pieces(*road) for road in roads]
    points = np.concatenate([p for p in found if p is not None])
    out = np.zeros((side, side, 4), "u1")
    rows, cols, _, which = near(points, REACH, west, top, CELL, (side, side))
    centre = np.column_stack([west + (cols + 0.5) * CELL, top - (rows + 0.5) * CELL])
    line, normal, (half, paved, much) = (
        points[which, :2],
        points[which, 2:4],
        points[which, 4:].T,
    )
    normal = np.where(normal[:, :1] < 0, -normal, normal)  # towards the east
    azimuth = np.degrees(np.arctan2(normal[:, 0], normal[:, 1]))
    off = ((line - centre) * normal).sum(1)
    out[rows, cols, 0] = np.round(azimuth / 180 * 255)
    out[rows, cols, 1] = np.clip(np.round(128 + off / STEP), 0, 255)
    out[rows, cols, 2] = np.clip(np.round(half / WIDTH), 0, 127) + 128 * (paved > 0)
    out[rows, cols, 3] = np.round(much * 255)
    return out


def distance(ways, east, north, west, top):
    """What the shader reads at some places: metres to the middle of the road, and its strength."""
    x, y = (east - west) / CELL - 0.5, (top - north) / CELL - 0.5
    total, weights, much = np.zeros(x.shape), np.full(x.shape, 1e-6), np.zeros(x.shape)
    for i in (0, 1):
        for j in (0, 1):
            col, row = np.floor(x).astype(int) + i, np.floor(y).astype(int) + j
            weight = (1 - abs(x - col)) * (1 - abs(y - row))
            r, g, _, a = ways[row, col].astype(float).T
            turn = r / 255 * np.pi
            place = (
                east - west - (col + 0.5) * CELL,
                north - top + (row + 0.5) * CELL,
            )
            off = place[0] * np.sin(turn) + place[1] * np.cos(turn) - (g - 128) * STEP
            weight = weight * (a > 0)
            total += weight * abs(off)
            weights += weight
            much += weight * a / 255
    return total / weights, much


def save(path, roads, west, top):
    part = path.with_suffix(".part.png")
    Image.fromarray(picture(roads, west, top)).save(part, compress_level=1)
    part.replace(path)
