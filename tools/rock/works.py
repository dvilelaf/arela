"""What people have built and what the rivers have dug, drawn into the rasters of the strip before
coast.py makes the ground: quays, the shelf of the roads, river beds, and the sea floor of the ria.

Roads and rivers: tools/geo/lines.py (IGN). Quays, castle and the river in Cedeira: measured by us on
the PNOA orthophoto, in local metres. Depths, banks and levels of the water are invented."""

import numpy as np
import relief
from relief import smoothstep
from scipy import ndimage
from scipy.spatial import cKDTree

LINES = relief.DERIVED / "strip/lines.json"
STEP = 3.0  # metres between the points of roads and rivers

# --- The harbour of Cedeira ---------------------------------------------------

DECK = 4.0  # height of the quays
PROMENADE = 3.6
# The line of the wave wall, from the foot of the castle to the head of the breakwater.
WAVE_WALL = [(-12151, -10682), (-12146, -10722), (-12136, -10776), (-12126, -10828)]
WAVE_WALL += [(-12115.6, -10880), (-12068, -10934.5), (-12021.4, -10988)]
HEAD = [(-12017.2, -10988.2), (-12015.4, -10984), (-12015.4, -10979.8)]
# The inner side of the head, with rocks as well.
INNER = [(-12020.8, -10974.4), (-12028, -10969), (-12034, -10961.2)]
INNER += [(-12032.8, -10951.6), (-12029.2, -10934.8), (-12025, -10925.8)]
INNER += [(-12016, -10921.6)]
FINGER = [(-12003.4, -10936), (-11999.4, -10933)]
BERTHS = [(-12109.7, -10806.6), (-11974.7, -10686), (-11980.6, -10690.5)]
# The road to the harbour, over a slope of rocks.
ROAD_EDGE = [(-11984.6, -10692.3), (-12044, -10629.3), (-11963, -10560)]
ROAD_EDGE += [(-11890, -10484)]
BEHIND = [(-11902, -10454), (-11964, -10500), (-12000, -10532), (-12062, -10578)]
BEHIND += [(-12085, -10607), (-12110.6, -10650), (-12126.8, -10660)]
BEHIND += [(-12144.8, -10679)]
HARBOUR = WAVE_WALL + HEAD + INNER + FINGER + BERTHS + ROAD_EDGE + BEHIND
OLD_QUAY = [(-11582.8, -10626), (-11610, -10718), (-11625.2, -10719.2)]
OLD_QUAY += [(-11625.2, -10723), (-11610, -10722), (-11582.8, -10734)]
OLD_QUAY += [(-11576, -10706), (-11568, -10708), (-11574.8, -10734)]
OLD_QUAY += [(-11546.8, -10744), (-11533, -10696), (-11494, -10708)]
OLD_QUAY += [(-11484, -10694), (-11450, -10688), (-11450, -10676)]
OLD_QUAY += [(-11490, -10660), (-11534, -10632)]
# The sea front from the old quay to the bridge.
FRONT = [(-11450, -10688), (-11300, -10663), (-11246, -10655), (-11087, -10665)]
FRONT += [(-11000, -10597), (-10934, -10551), (-10900, -10474)]
CASTLE = [(-12158.2, -10625.5), (-12150, -10642), (-12147, -10644.5)]
CASTLE += [(-12125, -10647.5), (-12107, -10632.5), (-12107.7, -10613.5)]
CASTLE += [(-12118, -10613), (-12141, -10616.5), (-12151, -10619)]
BATTERY = 22.8  # floor of the lower level of the castle
# The esplanade of the lighthouse of Ortegal.
ESPLANADE = 112.8
ORTEGAL = [(3963.1, 2060.0), (3985.2, 2035.7), (3989.3, 2036.3), (3988.2, 2049.3)]
ORTEGAL += [(3990.2, 2054.7), (3967.7, 2080.5), (3957.1, 2076.7)]
# Cut into the slopes: the yards of Robaleira and Candieira, and their floors.
YARD = [
    (-12007.1, -11499),
    (-11991.9, -11499),
    (-11991.9, -11478.9),
    (-12007.1, -11478.9),
]
CANDIEIRA = [(-10253.2, -4808), (-10224.7, -4831.9), (-10205.7, -4809.3)]
CANDIEIRA += [(-10234.2, -4785.4)]
SARRIDAL = (-12448.3, -10451.8)

# --- Rivers -------------------------------------------------------------------

# The Condomiñas from the footbridge of Cedeira to its mouth: middle and width of its water.
TOWN_RIVER = [(-10324, -9690, 7), (-10328, -9722, 8), (-10348, -9758, 8)]
TOWN_RIVER += [(-10384, -9796, 10), (-10416, -9796, 10), (-10430, -9810, 10)]
TOWN_RIVER += [(-10438, -9850, 11), (-10456, -9886, 12), (-10488, -9910, 14)]
TOWN_RIVER += [(-10528, -9916, 18), (-10560, -9926, 24), (-10584, -9962, 28)]
TOWN_RIVER += [(-10593, -10014, 28), (-10621, -10065, 32), (-10700, -10170, 31)]
TOWN_RIVER += [(-10807, -10297, 37), (-10811, -10312, 38), (-10845, -10378, 40)]
TOWN_RIVER += [(-10872, -10441, 42), (-10878, -10462, 40), (-10898, -10515, 39)]
WALLED = (-10593, -10014)  # quay walls from here down to the last bridge
# Rivers of the IGN that are wide enough to be seen: where the line ends, and its width there.
WIDTHS = {(-9927, -9444): 5, (-10375, -9797): 7, (-10228, -12733): 5}
WIDTHS |= {(-12927, -13633): 6, (-12912, -11948): 9, (-11703, -12332): 18}
WIDTHS |= {(-12067, -11939): 40}

DECKED = 6.0  # metres: a paved road wider than this has a deck, the others are painted

# West, south, east and north of the flats of Vilarrube, where the ground model has scraps of water.
FLATS = (-13000, -13600, -9950, -11960)


def along(line, step=STEP):
    """Points every few metres along a line; the columns after the first two follow."""
    line = np.asarray(line, float)
    at = np.r_[0, np.cumsum(np.hypot(*np.diff(line[:, :2], axis=0).T))]
    count = max(int(at[-1] / step), 1) + 1
    where = np.linspace(0, at[-1], count)
    return np.column_stack([np.interp(where, at, column) for column in line.T])


def distance(ring, east, north):
    """Metres to a closed line, positive inside."""
    ring = np.asarray(ring, float)
    best, inside = np.full(east.shape, np.inf), np.zeros(east.shape, bool)
    for a, b in zip(ring, np.roll(ring, -1, 0), strict=True):
        side = b - a
        t = ((east - a[0]) * side[0] + (north - a[1]) * side[1]) / (side @ side)
        t = np.clip(t, 0, 1)
        away = np.hypot(east - a[0] - t * side[0], north - a[1] - t * side[1])
        best = np.minimum(best, away)
        if a[1] != b[1]:
            cross = a[0] + (north - a[1]) / side[1] * side[0]
            inside ^= ((a[1] > north) != (b[1] > north)) & (east < cross)
    return np.where(inside, best, -best)


def aside(line, away):
    """A line moved to its left."""
    line = np.asarray(line, float)
    side = np.gradient(line[:, :2], axis=0)
    side /= np.maximum(np.hypot(*side.T), 1e-9)[:, None]
    return line[:, :2] + away * np.column_stack([-side[:, 1], side[:, 0]])


NEW_BRIDGE = (-10878, -10466)  # A Ponte Nova: the water of the sea begins under it


class River:
    """Points down a river: plan, half width and level of the water."""

    def __init__(self, line, ground):
        self.points = along(line)
        self.half = self.points[:, 2] / 2
        # Water never climbs on its way down. In the estuaries it stands over the waves of the
        # sea, whose foam would fill the river, and it meets them in its last 50 m.
        bed = ndimage.uniform_filter1d(ground(*self.points[:, :2].T), 9, mode="nearest")
        level = np.maximum(np.minimum.accumulate(bed) - 0.35, 0.55)
        self.sea = ground(*self.points[-1:, :2].T)[0] < 0.5
        self.mouth = len(level) - 1
        if self.sea:
            away = np.hypot(*(self.points[:, :2] - NEW_BRIDGE).T)
            if away.min() < 20:
                self.mouth = away.argmin() + 1
            left = (self.mouth - np.arange(len(level))) * STEP
            level = level - 1.0 * (1 - smoothstep(0, 50, left))
        self.level = level


def rivers(ground, lines):
    """ground: a function of east and north."""
    out = [River(TOWN_RIVER, ground)]
    for line in lines["rivers"]:
        line = np.array(line["line"])
        for end, width in WIDTHS.items():
            if np.hypot(*(line[-1, :2] - end)) < 5:
                # They grow over their last 600 m.
                left = np.cumsum(np.hypot(*np.diff(line[::-1, :2], axis=0).T))
                left = np.r_[left[::-1], 0]
                line[:, 2] = np.maximum(
                    width * (1 - 0.5 * np.clip(left / 600, 0, 1)), 4
                )
                out.append(River(line, ground))
    return out


def roads(lines):
    """(points: east, north, height of the IGN; width; paved) of every road."""
    return [(along(r["line"]), r["width"], r["paved"]) for r in lines["roads"]]


def near(points, reach, west, top, cell, shape):
    """Rows and columns of the pixels within reach of some points, their distance to the nearest one
    and which one it is."""
    mask = np.zeros(shape, bool)
    rows = np.floor((top - points[:, 1]) / cell).astype(int)
    cols = np.floor((points[:, 0] - west) / cell).astype(int)
    ok = (rows >= 0) & (rows < shape[0]) & (cols >= 0) & (cols < shape[1])
    mask[rows[ok], cols[ok]] = True
    grow = int(np.ceil(reach / cell)) + 1
    rows, cols = np.nonzero(ndimage.maximum_filter(mask, 2 * grow + 1))
    place = np.column_stack([west + (cols + 0.5) * cell, top - (rows + 0.5) * cell])
    away, which = cKDTree(points[:, :2]).query(place, distance_upper_bound=reach)
    ok = np.isfinite(away)
    return rows[ok], cols[ok], away[ok], which[ok]


def shelf(height, roads_, inside, west, top, cell=4.0):
    """Cuts and fills the ground so that every road lies level across. The roads with a deck come
    last, so that no lane that climbs beside them leaves its ground in their way."""
    for wide in (False, True):
        some = [road for road in roads_ if (road[2] and road[1] > DECKED) == wide]
        if not some:
            continue
        points = np.concatenate([p for p, _, _ in some])
        half = np.concatenate([np.full(len(p), w / 2) for p, w, _ in some])
        rows = ((top - points[:, 1]) / cell).astype(int).clip(0, height.shape[0] - 1)
        cols = ((points[:, 0] - west) / cell).astype(int).clip(0, height.shape[1] - 1)
        # A bridge leaves the ground as it is, and so does a mistake in the height of a lane. The
        # ground over a road with a deck is a slope that the 5 m model has not seen cut.
        off = points[:, 2] - height[rows, cols]
        ok = (off < 2.0) & (off > (-9.0 if wide else -2.0))
        if not ok.any():
            continue
        points, half = points[ok], half[ok]
        r, c, away, which = near(points, 16, west, top, cell, height.shape)
        much = 1 - smoothstep(2.5, 10.5, away - half[which])
        much = much * inside[r, c]
        height[r, c] += much * (points[which, 2] - height[r, c])


def dig(height, river, west, top, cell=4.0):
    """The bed of a river and its banks, a little higher than the flats around."""
    r, c, away, which = near(river.points, 45, west, top, cell, height.shape)
    level, out = river.level[which], away - river.half[which]
    # The quay walls of Cedeira stand in the plane of the river's edge, and the walk behind them is
    # 5.5 m wide: under it the ground comes up, whole again for the street beside it.
    first = np.hypot(*(river.points[:, :2] - WALLED).T).argmin()
    walls = np.hypot(*(river.points[first, :2] - WALLED)) < 5
    dry = smoothstep(0, 5, out)
    dry = np.where(walls & (which >= first), smoothstep(1, 5.5, out), dry)
    old = height[r, c]
    bank = np.maximum(old, level + 0.4 * (1 - smoothstep(7, 22, out)))
    bank = np.where((old < level - 1.2) | (old < 0), old, bank)  # not across the sea
    height[r, c] = level - 0.8 + dry * (bank - level + 0.8)


def land(height, ring, floor, shore, east, north):
    """A quay: flat under its deck, and nothing in the way of its walls on the side of the sea."""
    inside = distance(ring, east, north)
    wet = ndimage.maximum_filter(shore, 5) > -6
    edge = (inside < 7) & (inside > -7) & wet
    height[...] = np.where(inside > 0, floor - 1.6, height)
    height[...] = np.where(edge, np.minimum(height, -2.5), height)


def cover(shares, river, west, top, cell=2.5):
    """Neither sand nor grass nor trees in a river."""
    r, c, away, which = near(river.points, 30, west, top, cell, shares.shape[:2])
    keep = smoothstep(1, 6, away - river.half[which])
    shares[r, c] = np.round(shares[r, c] * keep[:, None]).astype("u1")
    shares[r, c, 3] = np.where(away < river.half[which] + 3, 255, shares[r, c, 3])


def window(ring, west, top, cell, shape, edge=40):
    """The part of a raster around a ring, and the plan of its pixels."""
    (w, s), (e, n) = np.min(ring, 0) - edge, np.max(ring, 0) + edge
    rows = np.clip(np.array([top - n, top - s]) // cell, 0, shape[0]).astype(int)
    cols = np.clip(np.array([w - west, e - west]) // cell, 0, shape[1]).astype(int)
    rows, cols = slice(*rows), slice(*cols)
    place = np.meshgrid(
        west + (np.arange(cols.start, cols.stop) + 0.5) * cell,
        top - (np.arange(rows.start, rows.stop) + 0.5) * cell,
    )
    return (rows, cols), *place


QUAYS = ((HARBOUR, DECK), (OLD_QUAY, DECK))
YARDS = ((CASTLE, BATTERY), (ORTEGAL, ESPLANADE))
CUTS = ((YARD, 18.92), (CANDIEIRA, 79.42))


# The ria as far as the lights of Robaleira and Sarridal, whose floor is sand: west, south, east,
# north. The orthophoto shows only two rocks apart from the shore: landmarks.ROCKS.
RIA = ((-12500, -11700, -10600, -10430), (-11850, -11960, -10600, -11700))


def sands(height, shore, shares, west, top):
    """The beaches of the ria go into the water in one slope, Dean's profile, as in the card of the
    waves (docs/shore.md): no bank breaks the surface."""
    smooth = ndimage.gaussian_filter(shore, 2)
    for box in RIA:
        corners = [box[:2], (box[2], box[3])]
        at, *_ = window(corners, west, top, 4.0, height.shape, 0)
        out = smooth[at]
        floor = 0.06 * np.clip(out, 0, 4) + 0.08 * np.clip(out, 0, None) ** (2 / 3)
        _, east, north = window(corners, west, top, 4.0, height.shape, 0)
        rows, cols = (top - north) / 2.5 - 0.5, (east - west) / 2.5 - 0.5
        sand = ndimage.map_coordinates(shares[..., 0], (rows, cols), order=1) > 90
        # The cliffs of Robaleira stand in the water: no flat shelf at its level.
        steep = (east < -11850) & (north < -11200) & (height[at] < 6)
        dry = np.clip(-out, 0, 40) * np.where(sand, 0.045, np.where(steep, 0.35, -99))
        height[at] = np.where(
            out > 0, np.minimum(height[at], -floor), np.maximum(height[at], dry)
        )
        at, east, north = window(corners, west, top, 2.5, shares.shape, 0)
        rows, cols = (top - north) / 4.0 - 0.5, (east - west) / 4.0 - 0.5
        sea = ndimage.map_coordinates(smooth, (rows, cols), order=1, mode="nearest") > 0
        shares[at][sea, 3] = 255  # and no reefs


def face_of_front(height, west, top, cell=4.0):
    """No slope of earth before the wall of the sea front: the 5 m model smooths it away."""
    line = along(FRONT, 2.0)[:, :2]
    r, c, _, which = near(line, 13, west, top, cell, height.shape)
    side = line[which] - aside(line, 1)[which]  # one metre towards the sea
    place = np.column_stack([west + (c + 0.5) * cell, top - (r + 0.5) * cell])
    out = ((place - line[which]) * side).sum(1)
    sea = out > 0.5
    height[r[sea], c[sea]] = np.minimum(height[r[sea], c[sea]], -0.5 - 0.03 * out[sea])


def foot_of_breakwater(height, shore, west, top, cell=4.0):
    """Deep water at the foot of the armour. The depth is invented: the elevation model draws a
    shoal there, and ships berth behind."""
    line = along([*WAVE_WALL[1:], *HEAD, *INNER], 3.0)[:, :2]
    r, c, away, _ = near(line, 110, west, top, cell, height.shape)
    place = np.column_stack([west + (c + 0.5) * cell, top - (r + 0.5) * cell])
    deep = np.minimum(1.2 + 0.1 * away, 5.0) - 0.12 * np.maximum(away - 60, 0)
    # Not at the castle, where the rocks of the shore begin.
    deep *= smoothstep(50, 110, np.hypot(*(place - WAVE_WALL[0]).T))
    sea = (distance(HARBOUR, *place.T) < 0) & (shore[r, c] > 0)
    r, c, deep = r[sea], c[sea], deep[sea]
    height[r, c] = np.where(deep > 0, np.minimum(height[r, c], -deep), height[r, c])


def draw(height, shore, shares, inside, west, top, lines):
    """Everything, into the height (4 m) and the cover (2.5 m) of the strip. inside: 0 to 1, how much
    a pixel may change without opening a step on the outer border of the tiles."""
    # Channels cut into pieces: the flats are dry but for the rivers drawn below, and the open sea.
    w, s, e, n = FLATS
    at = (
        slice(max(int((top - n) / 4), 0), max(int((top - s) / 4), 0)),
        slice(max(int((w - west) / 4), 0), max(int((e - west) / 4), 0)),
    )
    wet = height[at] < 0.2
    if wet.size:
        open_ = (
            ndimage.distance_transform_edt(np.pad(wet, 1, mode="edge"))[1:-1, 1:-1] > 20
        )
        sea = ndimage.distance_transform_edt(~open_) < 21 if open_.any() else open_
        height[at] = np.where(wet & ~sea, 0.25, height[at])
    sands(height, shore, shares, west, top)
    face_of_front(height, west, top)
    foot_of_breakwater(height, shore, west, top)
    shelf(height, roads(lines), inside, west, top)
    for ring, floor in (*QUAYS, *YARDS):
        at, east, north = window(ring, west, top, 4.0, height.shape)
        if min(east.shape) == 0:
            continue
        if ring in (CASTLE, ORTEGAL):
            low = distance(ring, east, north) > 0.5
            height[at] = np.where(low, floor - 0.6, height[at])
        else:
            land(height[at], ring, floor, shore[at], east, north)
        at, east, north = window(ring, west, top, 2.5, shares.shape)
        away = distance(ring, east, north)
        shares[at][away > -60, 0] = 0
        shares[at][away > -2] = (0, 0, 0, 255)
        # No reefs next to a quay.
        rows, cols = (top - north) / 4.0 - 0.5, (east - west) / 4.0 - 0.5
        wet = ndimage.map_coordinates(shore, (rows, cols), order=1, mode="nearest") > 0
        shares[at][(away > -39) & wet, 3] = 255
    for ring, floor in CUTS:
        at, east, north = window(ring, west, top, 4.0, height.shape)
        bank = np.maximum(-distance(ring, east, north) - 1.5, 0) * 0.7
        height[at] = np.minimum(height[at], floor + bank)
    # The rock under the light of Sarridal, which the 5 m model has worn away: its lamp stands at
    # 41 m on a tower of 7 m.
    at, east, north = window([SARRIDAL], west, top, 4.0, height.shape)
    away = np.hypot(east - SARRIDAL[0], north - SARRIDAL[1])
    knoll = 34 - 0.045 * np.maximum(away - 3, 0) ** 2
    height[at] = np.where(away < 22, np.maximum(height[at], knoll), height[at])

    def ground(east, north):
        place = ((top - north) / 4.0 - 0.5, (east - west) / 4.0 - 0.5)
        return ndimage.map_coordinates(height, place, order=1, mode="nearest")

    found = rivers(ground, lines)
    for river in found:
        dig(height, river, west, top)
        cover(shares, river, west, top)
    return found
