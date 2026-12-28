"""Measures O Limo and Herbeira against the criterion of the plan, on rasters of 4 m: O Limo from
the LiDAR, Herbeira from the 5 m model."""

import build
import numpy as np
from scipy import ndimage

# west, south, east, north of the stretch of coast of each candidate
SITES = {"O Limo": (-448, -1000, 1552, 1000), "Herbeira": (-3500, -4900, -1300, -2300)}


def window(raster, meta, box):
    rows = [
        round((meta["north0_m"] - north) / meta["cell_m"]) for north in (box[3], box[1])
    ]
    cols = [
        round((east - meta["east0_m"]) / meta["cell_m"]) for east in (box[0], box[2])
    ]
    return raster[rows[0] : rows[1], cols[0] : cols[1]]


def lift_slope(height, distance, cell):
    """Length in metres, along the coast, of the longest connected slope that faces between west and
    north and is steeper than 35 degrees at the scale of 60 m, which is what deflects the wind."""
    broad = ndimage.gaussian_filter(np.maximum(height, 0), 30 / cell)
    down, right = np.gradient(broad, cell)
    steep = np.degrees(np.arctan(np.hypot(down, right))) > 35
    facing = np.degrees(np.arctan2(-right, down)) % 360  # azimuth the slope looks at
    regions, count = ndimage.label(steep & (facing > 270) & (distance < 0))
    rows, cols = np.indices(height.shape)
    ne = (cols - rows) * cell / 2**0.5  # this coast runs to the north-east
    ids = np.arange(1, count + 1)
    return float(
        (ndimage.maximum(ne, regions, ids) - ndimage.minimum(ne, regions, ids)).max()
    )


def steepest_profile(height, i, j, cell, reach):
    """Heights from the shoreline pixel (i, j) to the highest ground in reach, and 200 m beyond."""
    rows, cols = np.indices(height.shape)
    near = np.hypot(rows - i, cols - j) * cell <= reach
    top = np.unravel_index(np.where(near, height, -np.inf).argmax(), height.shape)
    away = np.hypot(top[0] - i, top[1] - j)
    steps = np.arange(0, reach + 201, 20)
    line = [
        start + (end - start) / away * steps / cell
        for start, end in zip((i, j), top, strict=True)
    ]
    heights = ndimage.map_coordinates(height, line, order=1)
    return " ".join(f"{s}:{h:.0f}" for s, h in zip(steps, heights, strict=True))


def report():
    height, meta = build.load("core_4m")
    distance, _ = build.load("core_4m_coastdist")
    cell = meta["cell_m"]
    for name, box in SITES.items():
        if name == "O Limo":
            fine = (build.load("limo_1m" + suffix)[0] for suffix in ("", "_coastdist"))
            h, d = (build.halve(raster, cell) for raster in fine)
        else:
            h, d = window(height, meta, box), window(distance, meta, box)
        print(f"{name}: summit {h.max():.0f} m")
        for reach in (100, 150, 200, 300):
            best = build.wall(h, d, cell, reach)
            shore = best[best > 0]
            i, j = np.unravel_index(best.argmax(), best.shape)
            east, north = box[0] + (j + 0.5) * cell, box[3] - (i + 0.5) * cell
            print(
                f"  within {reach} m of the sea: best {shore.max():.0f} m at ({east:.0f}, {north:.0f}),"
                f" median {np.median(shore):.0f}; {(shore >= 300).mean():.0%} of the shore reaches 300 m"
            )
            if reach == 200:
                print("  profile there:", steepest_profile(h, i, j, cell, reach))
        steep = build.look.slope(h, cell)[d < 0]
        area = cell**2 / 1e4
        print(f"  over 60 degrees: {(steep > 60).sum() * area:.1f} ha in plan")
        print(
            f"  slope facing W-N, over 35 degrees: {lift_slope(h, d, cell):.0f} m continuous"
        )


if __name__ == "__main__":
    report()
