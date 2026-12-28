"""The shore field: what the sea needs to know near land, baked once (docs/shore.md has the format).

Run it with tools/geo/run-shore, after tools/geo/run: 2.5 minutes.

For each point: smooth distance to the shoreline, height of the ground, path of the swell (metres of
deep water that would take it as long to cross), how high the swell gets, sand or rock, and shelter."""

import json
import sys
from pathlib import Path

import build
import look
import numpy as np
from PIL import Image
from scipy import ndimage

OUT = build.DERIVED / "shore"
STRIP = (-14848, -15360, 5632, 5120, 4)
COAST = build.COAST
GRAVITY = 9.81
PERIOD, FROM = 12.0, 315.0  # the swell that is traced: between those of the weathers
OMEGA = 2 * np.pi / PERIOD
DEEP = GRAVITY / OMEGA  # m/s
AHEAD = np.array([np.sin(np.radians(FROM + 180)), np.cos(np.radians(FROM + 180))])
TILE, CELL, FAR = 512, 4, 32  # m
SIDE = TILE // CELL + 2  # one texel of the neighbours on each side
REACH = 120  # m, distances are cut here
GROUND = (-64, 16)  # m
LIFT = 0.3  # 0.5 would be the real height
SPAN = 8000  # m that the swell can lose: up the rivers there is none left
TURN = 8  # the gradient of the path goes from -TURN to TURN


def smoothstep(low, high, x):
    return build.smoothstep((x - low) / (high - low))


def speed(depth, omega=OMEGA):
    """Phase and group speed of a wave of this frequency (Eckart, then two steps of Newton)."""
    a = omega**2 * np.maximum(depth, 0.05) / GRAVITY
    kh = a / np.sqrt(np.tanh(a))
    for _ in range(2):
        t = np.tanh(kh)
        kh -= (kh * t - a) / (t + kh * (1 - t * t))
    phase = omega * np.maximum(depth, 0.05) / kh
    return phase, phase * (0.5 + kh / np.sinh(np.minimum(2 * kh, 60)))


def rim(ahead):
    """The edges of a raster through which this swell comes in."""
    edges = []
    if ahead[0] > 0.01:
        edges.append(np.s_[:, 0])
    if ahead[0] < -0.01:
        edges.append(np.s_[:, -1])
    if ahead[1] < -0.01:
        edges.append(np.s_[0])
    if ahead[1] > 0.01:
        edges.append(np.s_[-1])
    return edges


def travel_time(start, slowness, cell, steps, edges):
    """Solves |grad T| = slowness by repeated upwind updates; the edges keep the values of start."""
    t = np.pad(start.astype("f4"), 1, constant_values=1e9)
    inner = t[1:-1, 1:-1]
    cost = (slowness * cell).astype("f4")
    kept = [start[edge].astype("f4") for edge in edges]
    for _ in range(steps):
        a = np.minimum(t[1:-1, :-2], t[1:-1, 2:])
        b = np.minimum(t[:-2, 1:-1], t[2:, 1:-1])
        gap = np.abs(a - b)
        both = (a + b + np.sqrt(np.maximum(2 * cost**2 - gap**2, 0))) / 2
        inner[:] = np.where(gap < cost, both, np.minimum(a, b) + cost)
        for edge, values in zip(edges, kept, strict=True):
            inner[edge] = values
    return inner


def plane(area, ahead):
    es, ns = np.meshgrid(*build.centres(area))
    return es * ahead[0] + ns * ahead[1]


def zoomed(raster, area, target):
    """A raster at the centres of another area, cubic; beyond its edge it goes on level."""
    es, ns = build.centres(target)
    ces, cns = build.centres(area)
    at = np.meshgrid((cns[0] - ns) / area[4], (es - ces[0]) / area[4], indexing="ij")
    return ndimage.map_coordinates(raster, at, order=3, mode="nearest", output="f4")


def swell_paths(depth, distance, area, ahead, start=None, steps=None, inside=False):
    """Deep-water metres walked by the swell on its way to each point. Land is a very slow sea, so
    the swell goes round it and not through. inside: all the edges of start are right."""
    phase, _ = speed(np.maximum(depth, 0) + 0.6)
    phase = np.maximum(phase * np.exp(np.minimum(distance + 4, 0) / 6), 0.05)
    flat = plane(area, ahead) / DEEP
    edges = rim(ahead)
    if start is None:  # too late everywhere but at the edges it comes from
        start = flat + 1e4
        for edge in edges:
            start[edge] = flat[edge]
    else:
        start = start / DEEP
        edges = [np.s_[0], np.s_[-1], np.s_[:, 0], np.s_[:, -1]] if inside else edges
    steps = steps or sum(depth.shape) * 5 // 4
    return travel_time(start, 1 / phase, area[4], steps, edges) * DEEP


def carried(path, distance, cell, ahead):
    """Height of the swell against that of the open sea: its energy flows down the path, spreads and
    gathers with it, and stops at land."""
    gy, gx = np.gradient(path, -cell, cell)
    size = np.hypot(gx, gy) + 1e-9
    entry = np.zeros(path.shape, bool)
    for edge in rim(ahead):
        entry[edge] = True
    # A frame of still water, so that every cell has four neighbours.
    out_x, out_y = (np.pad(x / size, 1).ravel() for x in (gx, gy))
    entry, wet = (np.pad(x, 1).ravel() for x in (entry, distance > 0))
    flow, width = np.zeros(out_x.size), path.shape[1] + 2
    order = np.flatnonzero(wet)
    late = np.pad(path, 1).ravel()[order]
    order, late = order[np.argsort(late)], np.sort(late)
    # Cells in slices so thin that hardly any cell needs another one of its own slice.
    cuts = np.flatnonzero(np.diff(np.floor(late / (0.5 * cell)))) + 1
    for some in np.split(order, cuts):
        flow[some[entry[some]]] = 1
        some = some[~entry[some]]
        sides = [
            (some + step, np.maximum(sign * share[some + step], 0))
            for step, share, sign in (
                (-1, out_x, 1), (1, out_x, -1), (width, out_y, 1), (-width, out_y, -1),
            )
        ]  # fmt: skip
        out = np.abs(out_x[some]) + np.abs(out_y[some])
        for _ in range(3):  # those that do need each other
            flow[some] = sum(flow[at] * share for at, share in sides) / out
    return flow.reshape(path.shape[0] + 2, width)[1:-1, 1:-1]


def opened(distance, cell, reach=3000):
    """Share of the horizon that is sea as far as the wind needs to raise waves."""
    land = distance < 0
    total = np.zeros(land.shape, "f4")
    for angle in np.arange(16) * np.pi / 8:
        free = np.full(land.shape, 1, "f4")
        for step in range(int(reach / cell), 0, -1):  # nearest land last: it decides
            move = np.round(step * np.array([np.sin(angle), np.cos(angle)])).astype(int)
            hit = ndimage.shift(land, move, order=0, mode="constant", cval=0)
            free = np.where(hit, step * cell / reach, free)
        total += free / 16
    return total


def crossed(path, distance, cell):
    """1 where two fronts meet at an angle, as behind a shoal, and 0 elsewhere. The path keeps only
    the first one, so the crests bend there in a sharp V, which no sea does."""
    gy, gx = np.gradient(path, -cell, cell)
    size, wet = np.hypot(gx, gy) + 1e-9, (distance > 8).astype("f4")
    near = 40 / cell
    share = ndimage.gaussian_filter(wet, near) + 1e-3
    mean = (ndimage.gaussian_filter(g / size * wet, near) / share for g in (gx, gy))
    # The mean of directions that agree has length 1. A smooth bend loses 0.02, a V of 60 degrees 0.13.
    sharp = smoothstep(0.03, 0.09, 1 - np.hypot(*mean)) * wet
    wide = np.minimum(ndimage.gaussian_filter(sharp, 60 / cell) * 2.5, 1)
    return wide * smoothstep(10, 60, distance)


def filled(values, good, blur):
    """Values of the good pixels, and those of the nearest good one elsewhere, without creases."""
    at = ndimage.distance_transform_edt(
        ~good, return_distances=False, return_indices=True
    )
    near = values[tuple(at)]
    return np.where(good, near, ndimage.gaussian_filter(near, blur))


def smooth_distance(land, cell):
    """Signed distance to a curve drawn through a mask of square pixels, in fourths of a pixel."""
    soft = ndimage.gaussian_filter(land.astype("f4"), 0.8)
    rows, cols = soft.shape
    at = np.meshgrid(
        (np.arange(rows * 4) + 0.5) / 4 - 0.5,
        (np.arange(cols * 4) + 0.5) / 4 - 0.5,
        indexing="ij",
    )
    fine = ndimage.map_coordinates(soft, at, order=3, mode="nearest") > 0.5
    if not fine.any() or fine.all():
        return np.full(land.shape, -1e4 if fine.any() else 1e4, "f4")
    return ndimage.gaussian_filter(
        build.halve(build.signed_distance(fine, cell / 4), 4), 0.7
    )


def beach(distance):
    """Depth of a beach at this distance from its shoreline (Dean's profile for medium sand)."""
    return 0.08 * np.maximum(distance, 0) ** (2 / 3)


def felt(sea, sand, distance):
    """Depth that the waves feel: that of a beach in front of the sand. Far out it is the real one: the
    sand is that of the nearest shore, and each cove had a shoal with straight edges 1 km out."""
    near = sand * smoothstep(400, 150, distance)
    return sea + near * (np.minimum(sea, 0.1 + beach(distance)) - sea)


class Ground:
    """What the game draws, on the pixels of STRIP: rivers, quays and beaches included."""

    def __init__(self):
        sys.path.append(str(Path(__file__).parents[1] / "rock"))
        import coast

        fields = coast.Fields()
        self.height = fields.flat
        self.land = build.drop_specks(self.height > 0, 6)
        self.limo()
        self.away = build.signed_distance(self.land, CELL)
        sand = Image.fromarray(fields.cover[..., 0])
        sand = np.asarray(sand.resize(self.land.shape[::-1], Image.Resampling.BOX))
        slope = look.slope(ndimage.gaussian_filter(self.height, 1), CELL)
        self.sand = self.beaches(sand / 255, slope, np.abs(self.away) < 30)
        sea = felt(np.maximum(-self.height, 0.1), self.sand, self.away)
        self.height = np.where(self.land, np.maximum(self.height, 0.05), -sea)
        self.height = self.height.astype("f4")

    def limo(self):
        """O Limo is drawn from its own raster of 1 m."""
        fine, _ = build.load("limo_1m")
        shore, _ = build.load("limo_1m_coastdist")
        top = (STRIP[3] - build.LIMO[3]) // CELL
        left = (build.LIMO[0] - STRIP[0]) // CELL
        size = fine.shape[0] // CELL
        inner = np.s_[10 : size - 10, 10 : size - 10]
        here = np.s_[top : top + size, left : left + size]
        self.land[here][inner] = (build.halve(shore, CELL) < 0)[inner]
        self.height[here][inner] = build.halve(fine, CELL)[inner]
        self.height[here] = np.where(
            self.land[here], np.maximum(self.height[here], 0.05), self.height[here]
        )

    @staticmethod
    def beaches(sand, slope, rim):
        """How sandy the nearest shoreline is, from 0 to 1."""
        steep = ndimage.gaussian_filter(np.where(rim, slope, 0), 6) / (
            ndimage.gaussian_filter(rim.astype("f4"), 6) + 1e-3
        )
        # The photograph sees the dry sand only: the flat shore around it is sand as well.
        about = ndimage.gaussian_filter(sand, 25)
        share = smoothstep(0.02, 0.1, about) * smoothstep(20, 9, steep)
        coarse = build.halve(share.astype("f4"), 2)
        near = build.halve(rim.astype("f4"), 2) > 0.5
        whole = ndimage.gaussian_filter(filled(coarse, near, 8), 4)
        return whole.repeat(2, 0).repeat(2, 1)


def on_coast(ground, cell):
    """Depth (positive down) and distance on COAST: those of the strip, and the old ones around."""
    area = (*COAST[:4], cell)
    times = cell // COAST[4]
    height, distance = (build.load("coast_16m" + s)[0].copy() for s in build.SUFFIXES)
    top, left = (COAST[3] - STRIP[3]) // 16, (STRIP[0] - COAST[0]) // 16
    size = ground.height.shape[0] // 4
    here = np.s_[top : top + size, left : left + size]
    height[here] = build.halve(ground.height, 4)
    distance[here] = build.halve(ground.away, 4)
    rows, cols = (n // times * times for n in height.shape)
    parts = [build.halve(x[:rows, :cols], times) for x in (-height, distance)]
    west, _, _, north, _ = COAST
    return *parts, (west, north - rows * 16, west + cols * 16, north, cell), area


def swell(ground):
    """Path and height of the swell on the pixels of 8 m of STRIP and of 32 m of COAST."""
    path, area = None, None
    for cell in (64, 32, 16):
        depth, distance, here, _ = on_coast(ground, cell)
        steps = None if path is None else 150
        start = None if path is None else zoomed(path - plane(area, AHEAD), area, here)
        if start is not None:
            start = start + plane(here, AHEAD)
        path, area = swell_paths(depth, distance, here, AHEAD, start, steps), here
        if cell == FAR:
            far = [path, depth, distance, here]
    fine = (*STRIP[:4], 8)
    start = zoomed(path - plane(area, AHEAD), area, fine) + plane(fine, AHEAD)
    depth, distance = build.halve(-ground.height, 2), build.halve(ground.away, 2)
    path = swell_paths(depth, distance, fine, AHEAD, start, 60, True)

    # The height comes from several directions around the main one: a real swell is a fan.
    depth, distance, coarse, _ = on_coast(ground, 64)
    energy, total = 0, 0
    for turn in (-36, -24, -12, 0, 12, 24, 36):
        angle = np.radians(FROM + 180 + turn)
        ahead = np.array([np.sin(angle), np.cos(angle)])
        flow = carried(swell_paths(depth, distance, coarse, ahead), distance, 64, ahead)
        weight = np.cos(np.radians(turn * 2)) ** 2
        energy, total = energy + weight * flow, total + weight
    # The bays get more than the real share, 0.09 to 0.24 and 0.3 to 0.5: a flat edge looks dead.
    height = filled(np.clip(energy / total, 0, 4) ** LIFT, distance > 32, 1)
    return path, height, far, coarse


def ashore(away, cell):
    """1 near open water, 0 up the rivers and in the pools: the swell does not go there."""
    gap = ndimage.distance_transform_edt(away < 48) * cell
    return smoothstep(170, 70, gap).astype("f4")


def packed(ground, path, height, coarse):
    """The eight channels on a whole grid: those of 8 m stay there until each tile needs them."""
    fine = (*STRIP[:4], 8)
    away = build.halve(ground.away, 2)
    extra = filled(path - plane(fine, AHEAD), away > 4, 2).astype("f4")
    extra = np.clip(ndimage.gaussian_filter(extra, 1), 0, SPAN)
    high = zoomed(height, coarse, fine) * ashore(away, 8)
    high *= 1 - 0.9 * crossed(path, away, 8)
    return extra, high


def shoaling(depth):
    return np.sqrt(DEEP / 2 / speed(np.maximum(depth, 0.8))[1])


def gradient(extra, cell):
    """Gradient of the path, east and north."""
    gy, gx = np.gradient(extra, -cell, cell)
    return gx + AHEAD[0], gy + AHEAD[1]


def limits(low, span):
    """What 0 and 65535 mean in each channel."""
    return (-REACH, GROUND[0], low, 0, -TURN, -TURN, 0, 0), (
        REACH, GROUND[1], low + span, 4, TURN, TURN, 1, 1,
    )  # fmt: skip


def sixteen(x, low, high):
    return np.round(np.clip((x - low) / (high - low), 0, 1) * 65535).astype("<u2")


def bake():
    OUT.mkdir(parents=True, exist_ok=True)
    ground = Ground()
    path, height, far, coarse = swell(ground)
    extra, high = packed(ground, path, height, coarse)
    print("height of the swell against the open sea:", np.percentile(high, [5, 50, 95]))
    depth, distance, area = far[1], far[2], far[3]
    free = opened(distance, FAR)

    # The far level: everything on 32 m. At its edges the sea is the plain one again.
    es, ns = np.meshgrid(*build.centres(area))
    rim = np.minimum.reduce([es - area[0], area[2] - es, ns - area[1], area[3] - ns])
    calm = smoothstep(0, 1500, rim)
    far_extra = filled(far[0] - plane(area, AHEAD), distance > 0, 1)
    far_extra = np.clip(far_extra, 0, SPAN) * calm
    far_high = zoomed(height, coarse, area) * shoaling(depth)
    far_high *= 1 - 0.9 * crossed(far[0], distance, FAR)
    far_high = 1 + (far_high - 1) * calm
    sand = np.zeros_like(depth)
    top, left = (COAST[3] - STRIP[3]) // FAR, (STRIP[0] - COAST[0]) // FAR
    size = ground.sand.shape[0] // 8
    sand[top : top + size, left : left + size] = build.halve(ground.sand, 8)
    far_layers = [
        np.clip(distance, -REACH, REACH), -depth, far_extra, far_high,
        *gradient(far_extra, FAR), sand, free,
    ]  # fmt: skip

    # The near level: tiles of 4 m wherever there is a shore or shallow water, and one more around.
    shallow = (ground.height > -14) & (ground.away > -40)
    count = shallow.shape[0] * CELL // TILE
    step = TILE // CELL
    used = shallow.reshape(count, step, count, step).any((1, 3))
    inner, used = used, ndimage.binary_dilation(used, np.ones((3, 3)))
    texels, tiles = [], []
    margin = 48
    padded = [
        np.pad(x, margin, mode="edge")
        for x in (ground.land, ground.height, ground.sand)
    ]
    for row, col in np.argwhere(used):
        cut = np.s_[
            row * step : (row + 1) * step + 2 * margin,
            col * step : (col + 1) * step + 2 * margin,
        ]
        land, floor, sandy = (x[cut] for x in padded)
        west = STRIP[0] + col * TILE - margin * CELL
        north = STRIP[3] - row * TILE + margin * CELL
        side = land.shape[0] * CELL
        here = (west, north - side, west + side, north, CELL)
        dist = smooth_distance(land, CELL)
        fine = (*STRIP[:4], 8)
        one = [
            np.clip(dist, -REACH, REACH),
            ndimage.gaussian_filter(floor, 0.6),
            zoomed(extra, fine, here),
            zoomed(high, fine, here) * shoaling(-ndimage.gaussian_filter(floor, 2)),
        ]
        two = [*gradient(one[2], CELL), sandy, zoomed(free, area, here)]
        # Where the next tile is missing this one turns into the far level, so nothing jumps.
        es, ns = np.meshgrid(*build.centres(here))
        edge = np.full(land.shape, 1e9)
        for r, c, gap in (
            (row - 1, col, STRIP[3] - row * TILE - ns),
            (row + 1, col, ns - STRIP[3] + (row + 1) * TILE),
            (row, col - 1, es - STRIP[0] - col * TILE),
            (row, col + 1, STRIP[0] + (col + 1) * TILE - es),
        ):
            if not (0 <= r < count and 0 <= c < count and used[r, c]):
                edge = np.minimum(edge, gap)
        for r in (row - 1, row + 1):
            for c in (col - 1, col + 1):
                if not (0 <= r < count and 0 <= c < count and used[r, c]):
                    y = ns - STRIP[3] + (row + (r > row)) * TILE
                    x = es - STRIP[0] - (col + (c > col)) * TILE
                    edge = np.minimum(edge, np.hypot(x, y))
        if edge.min() < 1e9:
            near = smoothstep(4, 400, edge)
            at = ((area[3] - ns) / FAR - 0.5, (es - area[0]) / FAR - 0.5)
            for group, others in ((one, far_layers[:4]), (two, far_layers[4:])):
                for i, other in enumerate(others):
                    outer = ndimage.map_coordinates(other, at, order=1, mode="nearest")
                    group[i] = outer + (group[i] - outer) * near
        keep = np.s_[margin - 1 : margin - 1 + SIDE, margin - 1 : margin - 1 + SIDE]
        one, two = [x[keep] for x in one], [x[keep] for x in two]
        low = float(np.floor(one[2].min()))
        span = float(np.ceil(one[2].max() - low + 1))
        tiles.append([int(col), int(row), low, span])
        lows, highs = limits(low, span)
        texels.append(
            np.stack(
                [sixteen(*x) for x in zip(one + two, lows, highs, strict=True)], -1
            )
        )
    build.replace(OUT / "near.u16", np.stack(texels).tobytes())
    low = float(np.floor(far_extra.min()))
    span = float(np.ceil(far_extra.max() - low + 1))
    lows, highs = limits(low, span)
    far = np.stack([sixteen(*x) for x in zip(far_layers, lows, highs, strict=True)], -1)
    build.replace(OUT / "far.u16", far.tobytes())
    build.replace(OUT / "tiles.f32", np.array(tiles, "<f4").tobytes())
    head = {
        "ahead_east": AHEAD[0], "ahead_north": AHEAD[1], "west_m": STRIP[0], "north_m": STRIP[3],
        "tile_m": TILE, "cell_m": CELL, "count": int(count), "far_west_m": area[0],
        "far_north_m": area[3], "far_cell_m": FAR, "far_width": depth.shape[1],
        "far_height": depth.shape[0], "far_low": low, "far_span": span,
    }  # fmt: skip
    build.replace(OUT / "head.f32", np.array(list(head.values()), "<f4").tobytes())
    build.replace(OUT / "shore.json", (json.dumps(head, indent=1) + "\n").encode())
    print(
        f"{len(tiles)} tiles ({inner.sum()} with shallows), {len(tiles) * SIDE**2 * 16 / 1e6:.0f} MB"
    )


if __name__ == "__main__":
    bake()
