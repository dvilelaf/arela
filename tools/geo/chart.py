"""The small map of "go to" in the pause: sea, land and a hint of relief, seen from above.

uv run python tools/geo/chart.py    after tools/geo/run

Writes unreal/Arela/Content/Map/coast_<height>.png, one for each size of screen: Slate has no
smaller copies of its images; bird.png, the arrow of the bird, that
looks north; and shade.png, what lies soft and dark behind a name. The game places on it what it says with BOUNDS, the same as in
ArelaMap.h.
"""

from pathlib import Path

import build
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

BOUNDS = (-17600, -15400, 8000, 5000)  # west, south, east, north, local metres
HIGH = 940  # on a screen 1080 high
OUT = Path(__file__).parents[2] / "unreal/Arela/Content/Map"

DEEP, SHALLOW = (0.05, 0.13, 0.17), (0.12, 0.29, 0.32)
LOW, TOP = (0.33, 0.36, 0.27), (0.56, 0.52, 0.41)
FOAM = (0.86, 0.85, 0.79)


def smooth(low, high, value):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def mix(a, b, share):
    return np.asarray(a) + (np.asarray(b) - np.asarray(a)) * share[..., None]


def draw(height, distance, area, high):
    """RGBA, 0 to 1, from the heights and the metres to the shore, less than 0 on land."""
    west, south, east, north = BOUNDS
    cell = (north - south) / high  # m of a dot
    wide = round((east - west) / cell)
    es, ns = build.centres(area)
    at = np.meshgrid(
        north - (np.arange(high) + 0.5) * cell,
        west + (np.arange(wide) + 0.5) * cell,
        indexing="ij",
    )
    rowcol = ((ns[0] - at[0]) / area[4], (at[1] - es[0]) / area[4])

    def take(raster, blur):  # blur in m
        raster = ndimage.gaussian_filter(raster, blur / area[4])
        return ndimage.map_coordinates(raster, rowcol, order=1, mode="nearest")

    off = take(distance, 14)  # m from the shore, less than 0 on land
    ground = take(np.maximum(height, 0), 45)

    # Light from the north west, as maps have it; the slopes twice as steep.
    down, right = np.gradient(ground, cell)
    x, y = -2.2 * right, 2.2 * down
    light = (-0.5 * x + 0.5 * y + 0.707) / np.sqrt(1 + x * x + y * y)
    land = (
        mix(LOW, TOP, smooth(0, 520, ground))
        * (0.38 + 0.74 * np.clip(light, 0, 1.2))[..., None]
    )
    # A faint line every 100 m.
    slope = np.hypot(down, right) * cell + 1e-6
    turn = (
        np.abs((ground / 100 + 0.5) % 1 - 0.5) * 100 / slope
    )  # dots from the nearest one
    inked = (
        np.clip(1.1 - turn, 0, 1)
        * smooth(50, 90, ground)
        * smooth(0.6, 1.6, slope * HIGH / high)
    )
    land = mix(land, np.ones_like(land) * 0.92, 0.10 * inked)

    sea = mix(SHALLOW, DEEP, smooth(0, 2600, off))
    # Lines that follow the shore and die out, like those of old charts.
    dot = (north - south) / HIGH
    for i, away in enumerate((5.5, 13, 23, 36)):
        line = np.clip(1.15 - np.abs(off / dot - away) / 0.55, 0, 1)
        sea = mix(sea, FOAM, line * (0.24, 0.16, 0.10, 0.06)[i])

    share = np.clip(0.5 - off / cell, 0, 1)
    colour = sea * (1 - share[..., None]) + land * share[..., None]
    shore = np.clip(1.25 - np.abs(off) / (0.8 * dot), 0, 1)
    colour = mix(colour, FOAM, 0.8 * shore)

    # It fades into the picture behind.
    v, u = np.meshgrid(
        np.linspace(-1, 1, high), np.linspace(-1, 1, wide), indexing="ij"
    )
    rim = 1 - smooth(0.70, 1, (np.abs(u) ** 4 + np.abs(v) ** 4) ** 0.25)
    ink = rim * (0.80 * (1 - share) + 0.95 * share)
    return np.dstack([np.clip(colour, 0, 1), ink])


def arrow(size=96, fine=8):
    """The bird on the map: wings back, the gold of the head of a gannet, a dark rim."""
    k = size * fine / 40
    wings = [(20, 4), (30, 32), (20, 26), (10, 32)]
    picture = Image.new("RGBA", (size * fine,) * 2, (12, 18, 20, 0))
    pen = ImageDraw.Draw(picture)
    shape = [(x * k, y * k) for x, y in wings]
    pen.line(
        [*shape, *shape[:2]], fill=(12, 18, 20, 230), width=round(3 * k), joint="curve"
    )
    pen.polygon(shape, fill=(247, 205, 118, 255))
    return picture.resize((size, size), Image.Resampling.LANCZOS)


def shade(size=72):
    """A round spot that fades to nothing; the game stretches its middle to the length of a name."""
    y, x = np.mgrid[-1 : 1 : size * 1j, -1 : 1 : size * 1j]
    ink = np.clip(1 - x * x - y * y, 0, 1) ** 2
    colour = np.dstack([np.full_like(ink, c) for c in (0.02, 0.05, 0.065)] + [ink])
    return Image.fromarray((colour * 255).round().astype(np.uint8))


def main():
    height, distance = (
        build.load(name)[0] for name in ("coast_16m", "coast_16m_coastdist")
    )
    OUT.mkdir(exist_ok=True)
    for high in (HIGH, 2 * HIGH):
        colour = draw(height, distance, build.COAST, high)
        picture = Image.fromarray((colour * 255).round().astype(np.uint8))
        picture.save(OUT / f"coast_{high}.png", optimize=True)
    arrow().save(OUT / "bird.png", optimize=True)
    shade().save(OUT / "shade.png", optimize=True)


if __name__ == "__main__":
    main()
