"""Pictures of the rasters, to judge them by eye, and the rough class mask."""

import numpy as np
import sources
from PIL import Image
from scipy import ndimage

SHOTS = sources.CACHE / "shots/geo"
WATER, ROCK, SCRUB, GRASS = range(4)
COLOURS = [(40, 80, 130), (130, 125, 120), (70, 95, 45), (150, 170, 90)]


def slope(height, cell):
    """Degrees."""
    down, right = np.gradient(height, cell)
    return np.degrees(np.arctan(np.hypot(down, right)))


def hillshade(height, cell):
    """0 to 1, light from the north-west at 45 degrees."""
    down, right = np.gradient(height, cell)
    lit = (1 + (right + down) / 2**0.5) / np.sqrt(1 + right**2 + down**2) / 2**0.5
    return np.clip(lit, 0, 1)


def classes(photo, height, distance, cell):
    """Rough class of every pixel. Steep is rock; the rest depends on greenness and brightness."""
    rgb = np.asarray(photo.resize(height.shape[::-1], Image.Resampling.BOX), "f4")
    rgb = np.stack([ndimage.gaussian_filter(rgb[..., i], 1) for i in range(3)], -1)
    light = rgb.mean(-1)
    green = (2 * rgb[..., 1] - rgb[..., 0] - rgb[..., 2]) / (light + 1)
    steep = slope(height, cell)
    out = np.where(light < 95, SCRUB, GRASS)
    out[
        (steep > 50)
        | ((steep > 35) & (green < 0.05))
        | ((light > 165) & (green < 0.05))
    ] = ROCK
    out[distance > 0] = WATER
    return out.astype("u1")


def save_classes(mask, path):
    image = Image.fromarray(mask, "P")
    image.putpalette([c for colour in COLOURS for c in colour])
    image.save(path)


def oblique(height, colour, cell, eye, target, size=(1600, 900), fov=60):
    """Perspective view: every image column marches away from the eye and paints what rises above
    what is already painted. eye and target: (col, row, metres up), in pixels of the raster."""
    width, tall = size
    focal = width / 2 / np.tan(np.radians(fov / 2))
    ahead = np.subtract(target[:2], eye[:2]) * cell
    reach = np.hypot(*ahead)
    ahead = ahead / reach
    horizon = tall / 2 + (target[2] - eye[2]) / reach * focal
    side = (np.arange(width) - width / 2) / focal
    out = np.full((tall, width, 3), (190, 205, 220), "u1")
    floor = np.full(width, tall)
    rows = np.arange(tall)[:, None]
    far = 5.0
    while far < cell * max(height.shape) * 1.5:
        x = eye[0] + (ahead[0] - ahead[1] * side) * far / cell
        y = eye[1] + (ahead[1] + ahead[0] * side) * far / cell
        i, j = np.rint(y).astype(int), np.rint(x).astype(int)
        inside = (i >= 0) & (j >= 0) & (i < height.shape[0]) & (j < height.shape[1])
        i, j = np.where(inside, i, 0), np.where(inside, j, 0)
        z = ndimage.map_coordinates(height, (y, x), order=1, mode="nearest")
        top = np.clip(horizon - (z - eye[2]) / far * focal, 0, tall).astype(int)
        top = np.where(inside, top, tall)
        paint = (rows >= top) & (rows < floor)
        out[paint] = np.broadcast_to(colour[i, j], out.shape)[paint]
        floor = np.minimum(floor, top)
        far += max(cell / 2, far * 0.0015)
    return Image.fromarray(out)


def shots(name, height, distance, photo, cell):
    SHOTS.mkdir(parents=True, exist_ok=True)
    shade = hillshade(height, cell)
    grey = np.repeat((shade * 255).astype("u1")[..., None], 3, -1)
    grey[distance > 0] = grey[distance > 0] * (0.5, 0.7, 0.9)
    Image.fromarray(grey).save(SHOTS / f"{name}_hillshade.png")
    if name == "limo_1m":
        rgb = np.asarray(photo.resize(height.shape[::-1]), "f4")
        lit = np.clip(rgb * (0.4 + shade[..., None]) * 1.3, 0, 255).astype("u1")
        clay = (np.array([215, 205, 190]) * (0.25 + 0.75 * shade[..., None])).astype(
            "u1"
        )
        clay[distance > 0] = lit[distance > 0] = (45, 75, 100)
        sea = np.maximum(height, 0)
        for label, colour in (("photo", lit), ("clay", clay)):
            view = oblique(sea, colour, cell, (150, 100, 330), (1000, 1100, 220))
            view.save(SHOTS / f"limo_oblique_{label}.png")
