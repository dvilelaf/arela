"""The decks of roads, level with the ground, the bridges that carry them over the rivers, and the
water of the rivers. Lines: tools/geo/lines.py; beds and shelves: works.py. Tracks and lanes have no
deck: ways.py paints them on the ground, and the gravel and the worn grass beside the decks.

The IGN cuts a road at every crossing. Here the pieces that go on into one another are one road
again (whole), with one curve and one profile (Road); only then is it cut, into tiles (lay)."""

import itertools

import numpy as np
from harbour import CONCRETE, PAINT, PAVING, STONE, mottled
from homes import GLASS
from scipy import ndimage, sparse
from scipy.linalg import solveh_banded
from scipy.optimize import linprog
from scipy.spatial import cKDTree
from works import (
    DECK,
    NEW_BRIDGE,
    QUAYS,
    STEP,
    WALLED,
    along,
    aside,
    distance,
    smoothstep,
)

ASPHALT, EARTH = (0.155, 0.153, 0.147), (0.27, 0.225, 0.155)
GRAVEL = (0.37, 0.35, 0.29)
# What stands beside the ground is paler than it: the same colour comes out some 2.5 times darker in
# the material of the houses. HEATH: the dry grass of the heights.
HEATH = (0.34, 0.31, 0.225)
FINE = 1.5  # metres between the points of a road that is made
KINK = 0.029  # most that the slope of a road changes at a point: 1.7 degrees
ROOT = 1.6  # metres that a bank goes on into the ground: what is drawn is up to 1.4 m under its heights
LIFT = 0.05  # metres of a deck over the ground
EDGE, WALK, KERB = (
    0.35,
    1.7,
    0.10,
)  # metres: level gravel beside the asphalt; pavement, its height
WATER = (0.030, 0.045, 0.038)
# Metres that a bridge may rise over the line between its ends, and the places of those that do more.
ARCH, ARCHED = 1.5, ()
OLD_BRIDGE = (-10811, -10312)  # A Ponte Vella: three arches of stone


def ribbon(shape, left, right, colour, keep=None, alpha=1.0, level=False):
    """A strip between two lines of points in space, as seen from above. colour: one, one for each
    step, or a pair with those of the points on the left and on the right. level: it takes the light
    of level ground."""
    a, b, c, d = left[:-1], right[:-1], right[1:], left[1:]
    faces = np.stack([np.stack([a, b, c], 1), np.stack([a, c, d], 1)], 1)
    if isinstance(colour, tuple) and np.ndim(colour[0]) > 0:
        sides = [np.broadcast_to(x, (len(left), 3)) for x in colour]
        ca, cb, cc, cd = sides[0][:-1], sides[1][:-1], sides[1][1:], sides[0][1:]
        colour = np.stack([np.stack([ca, cb, cc], 1), np.stack([ca, cc, cd], 1)], 1)
        colour = colour if keep is None else colour[keep]
        faces = faces if keep is None else faces[keep]
        if len(faces):
            up = (
                np.broadcast_to((0.0, 0.0, 1.0), (2 * len(faces), 3, 3))
                if level
                else None
            )
            shape.add(faces.reshape(-1, 3, 3), colour.reshape(-1, 3, 3), up)
        return
    colour = np.broadcast_to(np.asarray(colour, float), (len(a), 3))
    colour = np.column_stack([colour, np.full(len(a), alpha)])
    if keep is not None:
        faces, colour = faces[keep], colour[keep]
    if len(faces):
        shape.add(faces.reshape(-1, 3, 3), np.repeat(colour, 2, 0))


def whole(pieces):
    """The pieces of road that go on into one another, joined. pieces: points (east, north, height),
    width, paved, whether each end is loose, houses around each point. Gives the same, with a width
    for every point, and the points at which it was joined."""
    ends = [(i, e) for i in range(len(pieces)) for e in (0, -1)]
    place = np.array([pieces[i][0][e] for i, e in ends])
    way = []
    for i, e in ends:
        line = pieces[i][0][:, :2] if e == 0 else pieces[i][0][::-1, :2]
        far = line[min(3, len(line) - 1)] - line[0]
        way.append(far / max(np.hypot(*far), 1e-9))
    tree = cKDTree(place * (1, 1, 0.3))  # one over another do not meet
    meet = tree.query_ball_point(place * (1, 1, 0.3), 0.6, return_length=True)
    found = []
    for a, b in tree.query_pairs(0.6):
        (i, _), (j, _) = ends[a], ends[b]
        straight = -float(np.dot(way[a], way[b]))
        if i == j or pieces[i][2] != pieces[j][2]:
            continue
        if straight > (-0.2 if meet[a] == 2 else 0.6):
            found.append((straight - (pieces[i][1] != pieces[j][1]), a, b))
    after = {}
    for _, a, b in sorted(found, reverse=True):
        if a not in after and b not in after:
            after[a], after[b] = b, a
    out, done = [], set()
    # From the ends that go on into nothing; then the rings.
    for start in [a for a in range(len(ends)) if a not in after] + list(
        range(len(ends))
    ):
        if ends[start][0] in done:
            continue
        parts, at, count, joints = [], start, 0, []
        while at is not None and ends[at][0] not in done:
            i, e = ends[at]
            points, width, paved, loose, around = pieces[i]
            done.add(i)
            rows = np.column_stack([points, np.full(len(points), width), around])
            last = loose[-1 - e]
            if not parts:
                first = loose[e]
            parts.append((rows if e == 0 else rows[::-1])[1 if parts else 0 :])
            count += len(parts[-1])
            joints.append(count - 1)
            at = after.get(at ^ 1)
        rows = np.concatenate(parts)
        joints = rows[joints[:-1], :2]
        out.append((*rounded(rows), paved, (first, last), joints))
    return out


def rounded(rows):
    """Points every FINE metres of a line whose corners become curves, and the other columns:
    points, width and houses around."""
    line = along(rows, 1.0)
    if len(line) < 4:
        return line[:, :3], line[:, 3], line[:, 4]
    soft = ndimage.gaussian_filter1d(line, 5, axis=0, mode="nearest")
    ends = np.minimum(np.arange(len(line)), np.arange(len(line))[::-1])
    line += (soft - line) * np.clip(ends / 12, 0, 1)[:, None]
    line = along(line, FINE)
    return line[:, :3], line[:, 3], line[:, 4]


def profile(low, pins, step, firm=1e4):
    """The smoothest line that lies on the ground without going into it. low: the highest ground
    under every point. pins: heights that it must have, or nan.
    firm: how much they count; to lie on the ground, 300."""
    much = (6 / step) ** 4  # it goes over the hollows of some 6 m
    count, held = len(low), np.isfinite(pins)
    goal = np.where(held, pins, low)
    if count < 5:
        return goal
    bands = np.zeros((3, count))
    for k, a in enumerate((1.0, -2.0, 1.0)):
        for m, b in enumerate((1.0, -2.0, 1.0)):
            if m >= k:
                bands[2 - (m - k), m : count - 2 + m] += much * a * b
    up = goal
    for _ in range(25):
        weight = np.where(held, 1e5, np.where(up < goal, 40, 1.0))
        full = bands.copy()
        full[2] += weight
        up = solveh_banded(full, weight * goal)
    bend = KINK * step**2 / FINE
    if abs(np.diff(up, 2)).max() < bend and (goal - up).max() < 0.01:
        return up
    # A step in the ground is not one in the road: the nearest line that does not bend more than that.
    # Unknown: the line; how far it is from what it was; how far under the ground; and how much more
    # it bends, which is dear, but less so than to go through a hill beside a crossing.
    one, less = sparse.eye_array(count), sparse.eye_array(count - 2)
    curve = sparse.diags_array(
        [1.0, -2.0, 1.0], offsets=[0, 1, 2], shape=(count - 2, count)
    )
    rules = [
        [one, -one, None, None],
        [-one, -one, None, None],
        [-one, None, -one, None],
    ]
    rules += [[k * curve, None, None, -less] for k in (1, -1)]
    most = np.r_[up, -up, -goal, np.full(2 * (count - 2), bend)]
    cost = [np.zeros(count), np.where(held, firm, 1), np.where(held, 0, 300)]
    cost = np.concatenate([*cost, np.full(count - 2, 1000)])
    bounds = [(None, None)] * count + [(0, None)] * (3 * count - 2)
    rules = sparse.block_array(rules)
    return linprog(cost, rules, most, bounds=bounds, method="highs").x[:count]


class Road:
    """The surface of a road: its middle line in space, how it leans, and where a bridge carries it.
    met: for every point, what Met.at says of the roads made before. least: heights under which it may not be."""

    def __init__(
        self, points, width, paved, ground, rivers, met=None, least=-np.inf, firm=1e4
    ):
        self.paved, self.plan = paved, points[:, :2]
        count = len(points)
        self.width = np.broadcast_to(np.asarray(width, float), count)
        self.left = aside(self.plan, 1.0) - self.plan
        step = max(np.hypot(*np.diff(self.plan, axis=0).T).mean(), 0.1)
        self.step = step
        shares = np.linspace(-0.5, 0.5, 7)
        away = shares[:, None] * (self.width + 2 * EDGE)
        rows = [self.plan + self.left * a[:, None] for a in away]
        under = np.stack([ground(*row.T) for row in rows])
        lean = np.zeros(count)
        if count > 4:
            lean = (under[4:].mean(0) - under[:3].mean(0)) / (away[4:] - away[:3]).mean(
                0
            )
            lean = ndimage.gaussian_filter1d(lean, 8 / step).clip(-0.07, 0.07)
        up = under.max(0)
        for ring, _ in QUAYS:
            quay = distance(ring, *self.plan.T) > -1
            up, lean = np.where(quay, np.maximum(up, DECK), up), np.where(quay, 0, lean)
        off = points[:, 2] - under[3]
        self.bridge = np.zeros(count, bool)
        # Where the road flies over a dip between two banks. Elsewhere its height is a mistake.
        for a, b in spans(off > 2.0) if paved else []:
            banks_ = a > 0 and b + 1 < len(off) and off[a : b + 1].max() > 6
            self.bridge[a : b + 1] = banks_
        self.level = np.full(count, -np.inf)
        for tree, half, level in rivers:
            far, which = tree.query(self.plan, distance_upper_bound=40)
            over = np.isfinite(far)
            over[over] = far[over] < half[which[over]] + 1
            self.bridge |= over
            self.level[over] = level[which[over]]
        # A bridge reaches six metres into the ground at both ends.
        if self.bridge.any():
            reach = max(round(6 / step), 1)
            self.bridge = ndimage.binary_dilation(self.bridge, iterations=reach)
            flat = ndimage.gaussian_filter1d(self.bridge.astype(float), 8 / step)
            lean = lean * (1 - flat / flat.max()) * ~self.bridge
        held = np.full(count, np.nan)
        if met is not None:
            held, other, inside = met.T
            # Beside the other road it goes on in its plane, unless the ground is higher.
            aside_ = (inside < 0) & ((under - away * other).max(0) > held + 0.1)
            held = np.where(aside_, np.nan, held)
            held = np.where(self.bridge & (inside < 0), np.nan, held)
            known = np.flatnonzero(np.isfinite(held))
            if len(known):
                near_ = cKDTree(known[:, None]).query(np.arange(count)[:, None])
                share = 1 - smoothstep(0, 12, near_[0] * step)
                lean = lean + share * (other[known[near_[1]]] - lean)
        leaning = (under - away * lean).max(0)
        leaning = np.where(up > under.max(0), up, leaning)
        # The height measured on the bridge itself. Its slab, of a metre, stays out of the water.
        deck = np.where(off > -6, points[:, 2], under[3])
        deck = np.maximum(deck, self.level + 1.2)
        raised = np.where(self.bridge, np.maximum(deck, up), leaning)
        raised = np.maximum(raised, least)
        self.up = profile(raised, held, step, firm)
        # Where it cannot go down to the other road, that one has to come up.
        self.short = np.nan_to_num(self.up - held)
        self.lean, self.under, self.ground = lean, under[3], ground

    def edge(self, away, lift):
        """A line beside its middle, to the left. away, lift: one, or one for every point."""
        away = np.broadcast_to(np.asarray(away, float), len(self.up))
        plan = self.plan + self.left * away[:, None]
        return np.column_stack([plan, self.up + self.lean * away + lift])


class Met:
    """The decks that are made already, so that the next ones meet them at their height."""

    def __init__(self):
        self.rows = []

    def add(self, road, deck):
        """deck: for every point, whether it has one."""
        slope = np.gradient(road.up) / road.step if len(road.up) > 1 else 0 * road.up
        way = np.column_stack([road.left[:, 1], -road.left[:, 0]])
        at = np.arange(len(deck)) * road.step
        rows = [road.plan, way, road.up, slope, road.lean, road.width / 2]
        rows.append(np.minimum(at, at[::-1]))
        self.rows.append(np.column_stack(rows)[deck])

    def at(self, points):
        """For every point of a line: height of the deck it is on, or nan; how much that one climbs
        to the left of the line; how far inside its edge the point is; and how far that is from its
        ends."""
        out = np.full((len(points), 4), np.nan)
        out[:, 2:] = -np.inf
        if not any(map(len, self.rows)):
            return out
        rows = np.concatenate(self.rows)
        _, which = cKDTree(rows[:, :2]).query(points[:, :2], 6)
        row = rows[which]
        far = points[:, None, :2] - row[..., :2]
        ahead = (far * row[..., 2:4]).sum(2)
        side = (far * np.stack([-row[..., 3], row[..., 2]], 2)).sum(2)
        up = row[..., 4] + row[..., 5] * ahead + row[..., 6] * side
        inside = row[..., 7] - abs(side)
        # The first point beside which the place is; of those of another floor, none.
        ok = (abs(ahead) < 1.2) & (abs(up - points[:, None, 2]) < 2.5) & (inside > -2)
        first = ok.argmax(1)
        here = ok.any(1)
        k = np.arange(len(points)), first
        left = aside(points, 1.0) - points[:, :2]
        climb = (
            row[..., 5][k][:, None] * row[..., 2:4][k]
            + row[..., 6][k][:, None] * np.stack([-row[..., 3], row[..., 2]], 2)[k]
        )
        out[here, 0] = up[k][here]
        out[here, 1] = (climb * left).sum(1)[here]
        out[here, 2] = inside[k][here]
        out[here, 3] = row[..., 8][k][here]
        return out


def loose_ends(roads_):
    """For every road, whether its first and its last point meet no other one."""
    whole = np.concatenate([points[:, :2] for points, _, _ in roads_])
    owner = np.repeat(np.arange(len(roads_)), [len(p) for p, _, _ in roads_])
    tree = cKDTree(whole)
    return [
        [
            all(owner[k] == i for k in tree.query_ball_point(p[e, :2], 12))
            for e in (0, -1)
        ]
        for i, (p, _, _) in enumerate(roads_)
    ]


def runs(flags, gap, least):
    """The flags without holes of up to gap points, nor runs shorter than least."""
    flags = flags.copy()
    for a, b in spans(~flags):
        flags[a : b + 1] |= a > 0 and b + 1 < len(flags) and b - a + 1 <= gap
    for a, b in spans(flags):
        flags[a : b + 1] = b - a + 1 >= least
    return flags


def ramp(flags, reach):
    """From 0 at the ends of every run to 1 at reach points from them."""
    out = np.zeros(len(flags))
    for a, b in spans(flags):
        at = np.arange(b - a + 1)
        out[a : b + 1] = np.minimum(at, at[::-1])
    return smoothstep(0, reach, out)


def lay(
    tiles,
    road,
    random,
    land,
    deck,
    town=None,
    free=None,
    beside=None,
    joined=(False, False),
    covered=None,
):
    """The deck of a road: asphalt, its lines, the level edge or the pavement, and what goes from
    there down into the ground. tiles: the shape of every tile and the steps of the road that are
    in it. land: colour of the ground at a plan. deck: the points that have one. town: those with
    pavements. free: those where it does not lie on another deck. beside: a function that says
    whether a plan is on another road. joined: whether each end is on another deck. covered:
    a function that says whether a place is in the asphalt of another road, at its height."""
    count = len(road.up)
    town = np.zeros(count, bool) if town is None else town
    free = np.ones(count, bool) if free is None else free
    half, step = road.width / 2, road.step
    draw = deck[:-1] & deck[1:] & (free[:-1] | free[1:])
    if not draw.any():
        return
    # Where a deck ends and only the painted road goes on, it dives into the ground.
    reach = max(round(7 / step), 1)
    sunk = 1 - ramp(np.r_[True, deck, True], reach)[1:-1]
    sunk[: reach + 1] = 0 if deck[0] else sunk[: reach + 1]
    sunk[-reach - 1 :] = 0 if deck[-1] else sunk[-reach - 1 :]
    for end, inwards, other in ((0, 1, joined[0]), (count - 1, -1, joined[1])):
        if deck[end] and free[end] and not other:
            at = np.arange(min(reach + 1, count))
            k = end + inwards * at
            sunk[k] = np.maximum(sunk[k], 1 - smoothstep(0, reach, at))
    sunk = np.where(road.bridge, 0, sunk)
    lowest = np.min([road.ground(*road.edge(a, 0)[:, :2].T) for a in (half, -half)], 0)
    lift = LIFT - sunk * (road.up + LIFT - np.minimum(lowest, road.under) + 0.08)

    def put(left, right, colour, where, level=False):
        for shape, steps in tiles:
            ribbon(shape, left, right, colour, where & steps, level=level)

    tone = ndimage.gaussian_filter1d(random.normal(0, 1, count), 12 / step)
    tone = tone / max(tone.std(), 1e-9) * 0.05
    core = np.array(ASPHALT if road.paved else EARTH) * (1 + tone[:, None])
    dust = ndimage.gaussian_filter1d(random.uniform(0, 1, (2, count)), 3 / step, axis=1)
    left, middle, right = (road.edge(a, lift) for a in (half, 0, -half))
    gravel = np.array(GRAVEL if road.paved else EARTH)
    worn = [core + (gravel - core) * (0.3 * d)[:, None] for d in dust]
    put(left, middle, (worn[0], core), draw)
    put(middle, right, (core, worn[1]), draw)
    out = draw & ~(road.bridge[:-1] & road.bridge[1:])
    abutment = road.bridge
    if road.bridge.any():
        abutment = ndimage.binary_dilation(road.bridge, iterations=round(12 / step))
    for s, near_ in zip((1, -1), worn, strict=True):
        walk = town & deck & free & ~road.bridge & road.paved
        # It grows out of the edge of the road, and goes back into it; low where a street comes in.
        wide = ramp(walk, 10 / step)
        low_ = np.zeros(count)
        if beside is not None:
            low_ = ndimage.maximum_filter1d(
                beside(road.edge(s * (half + WALK), 0)[:, :2]).astype(float), 3
            )
            low_ = ndimage.gaussian_filter1d(low_, 1.5 / step)
        kerb = lift + KERB * wide * (1 - low_).clip(0, 1)
        inner, top = road.edge(s * half, lift), road.edge(s * half, kerb)
        side = EDGE + (WALK - EDGE) * wide
        rim = road.edge(s * (half + side), kerb)
        paint = gravel + (np.array(PAVING) * 0.72 - gravel) * wide[:, None]
        shown = out
        if covered is not None:  # a crossing is open
            hidden = covered(road.edge(s * (half + 0.2), lift))
            shown = out & ~(hidden[:-1] & hidden[1:])
        # Down into the ground: upright, or a bank where it is more than a kerb would hide.
        high = rim[:, 2] - road.ground(*rim[:, :2].T)
        # Beside a bridge it stays upright, as an abutment.
        high = np.where(abutment, 0, high)
        tall = high - 0.35 * wide
        far = np.clip(2.6 * tall * smoothstep(0.15, 0.25, tall), 0, 6)
        if count > 5:
            far = ndimage.maximum_filter1d(far, 2 * round(8 / step) + 1)
            far = ndimage.gaussian_filter1d(far, 8 / step)
        far = np.where(abutment, 0, far)
        # The bank lies on the ground at its toe, and from there it goes straight down, out of sight.
        toe, foot = (
            rim[:, :2] + road.left * (s * a)[:, None]
            for a in (far, far + np.minimum(far, 0.1))
        )
        low = np.minimum(road.ground(*toe.T), rim[:, 2])
        toe = np.column_stack([toe, np.maximum(low - 0.05, rim[:, 2] - 8)])
        foot = np.column_stack([foot, np.maximum(low - ROOT, rim[:, 2] - 8.1)])
        # Of the colour of what grows there, and with the light of the level ground.
        grass = land(foot)
        grass = ndimage.gaussian_filter1d(grass, 10 / step, axis=0)
        light = grass.mean(1, keepdims=True).clip(1e-3)
        grass = 0.7 * np.array(HEATH) + 0.3 * grass / light * np.mean(HEATH)
        grass = np.where(abutment[:, None], np.array(CONCRETE) * 0.8, grass)
        # In five rows, so that it has patches as the ground has.
        patchy = ndimage.gaussian_filter(random.normal(0, 1, (5, count)), (0.6, 1.2))
        patchy = 1 + 0.13 * (patchy / max(patchy.std(), 1e-9)).clip(-2, 2)
        lines = [rim + (toe - rim) * t for t in np.linspace(0, 1, 4)] + [foot]
        rows = [
            (line, grass * dark[:, None])
            for line, dark in zip(lines, patchy, strict=True)
        ]
        for (a, ca), (b, cb), where in (
            ((inner, near_), (top, paint * 0.8), out & (wide[:-1] + wide[1:] > 0)),
            ((top, paint), (rim, paint), shown),
            *((a, b, shown) for a, b in itertools.pairwise(rows)),
        ):
            level = a is not inner and a is not top
            put(*((b, a, (cb, ca)) if s > 0 else (a, b, (ca, cb))), where, level)
    lined = draw & (road.width[:-1] > 6) & (road.width[1:] > 6) & road.paved
    dash = np.arange(count - 1) * step % 9 < 3
    for a, wide, where in (
        (half - 0.35, 0.08, lined),
        (0.35 - half, 0.08, lined),
        (0 * half, 0.07, lined & dash),
    ):
        if covered is not None:  # none across the asphalt of another
            hidden = covered(road.edge(a, lift))
            where = where & ~(hidden[:-1] | hidden[1:])
        put(
            road.edge(a + wide, lift + 0.015),
            road.edge(a - wide, lift + 0.015),
            PAINT,
            where,
        )


def walked(shape, since, road):
    """The feet of the bird stand on what lay() has drawn, exactly. since: the pieces before it."""
    tree = cKDTree(road.plan)
    shape.floor(since, lambda places: road.bridge[tree.query(places)[1]])


def spans(flags):
    """First and last index of every run of true values."""
    edge = np.flatnonzero(np.diff(np.r_[0, flags.astype(int), 0]))
    return list(zip(edge[::2], edge[1::2] - 1, strict=True))


def arched(road, first, last):
    """How far a bridge rises over the straight line between its two ends."""
    up = road.up[first : last + 1]
    return (up - np.linspace(up[0], up[-1], len(up))).max()


def bridge(shape, road, first, last, random):
    """The deck, parapets and piers under one stretch of a road."""
    middle = road.plan[(first + last) // 2]
    known = any(np.hypot(*(middle - place)) < 25 for place in ARCHED)
    if (rise := arched(road, first, last)) > ARCH and not known:
        raise ValueError(f"the bridge at {middle.round()} rises {rise:.1f} m")
    line = np.column_stack([road.plan, road.up])[first : last + 1]
    if len(line) < 3:
        return
    fine = along(line, 0.75)
    plan, up = fine[:, :2], fine[:, 2]
    at = np.r_[0, np.cumsum(np.hypot(*np.diff(plan, axis=0).T))]
    long, half = at[-1], road.width[first : last + 1].mean() / 2 + 0.9
    middle = plan[len(plan) // 2]
    old = np.hypot(*(middle - OLD_BRIDGE)) < 25
    new = np.hypot(*(middle - NEW_BRIDGE)) < 25
    colour = STONE if old else CONCRETE
    level = road.level[first : last + 1]
    level = level[np.isfinite(level)].min() if np.isfinite(level).any() else None
    ground = road.under[first : last + 1].min()
    foot = min(ground, level if level is not None else ground) - 1.5
    # How low the deck hangs along the way: arches of stone, or a slab on piers.
    count = 3 if old or new else max(round(long / 18), 1)
    share = at / long * count
    inside = 2 * (share % 1) - 1  # -1 to 1 along every span
    if old:
        spring = (level if level is not None else ground) - 0.3
        open_ = abs(inside) < 0.84
        arch = np.sqrt(np.clip(1 - (inside / 0.84) ** 2, 0, 1))
        low = np.where(open_, spring + (up - 0.75 - spring) * arch, foot)
    else:
        low = up - (0.75 if new else 1.0)
    sides, since = [aside(plan, s * half) for s in (1, -1)], len(shape.position)
    paints = np.array([mottled(colour, random, 0.07) for _ in range(len(plan) - 1)])
    for s, side in zip((1, -1), sides, strict=True):
        top, bottom = np.column_stack([side, up + 1.0]), np.column_stack([side, low])
        pair = (bottom, top) if s > 0 else (top, bottom)
        ribbon(shape, *pair, paints)
        inner = np.column_stack([aside(plan, s * (half - 0.35)), up + 1.0])
        pair = (top, inner) if s > 0 else (inner, top)
        ribbon(shape, *pair, paints * 1.12)
        base = inner - (0, 0, 1.0)
        pair = (inner, base) if s > 0 else (base, inner)
        ribbon(shape, *pair, paints)
        # The walk between the parapet and the asphalt.
        edge = np.column_stack([aside(plan, s * (half - 1.0)), up + 0.2])
        base = base + (0, 0, 0.2)
        pair = (base, edge) if s > 0 else (edge, base)
        ribbon(shape, *pair, np.array(PAVING) * 0.8)
    inner = [aside(plan, s * (half - 0.35)) for s in (1, -1)]
    for i in range(len(plan) - 1):
        for a, b, rise in (
            (*sides, -0.05),  # just under what is drawn: see walked()
            (sides[0], inner[0], 1.0),
            (sides[1], inner[1], 1.0),
        ):
            deck = [a[i], a[i + 1], b[i + 1], b[i]]
            shape.solid(
                deck, float(up[i : i + 2].mean()) + rise, float(low[i : i + 2].min())
            )
    shape.floor(since)
    left, right = (np.column_stack([side, low]) for side in sides)
    ribbon(shape, right, left, paints * 0.6)
    if old:
        return
    for i in range(1, count):
        k = int(np.argmin(abs(share - i)))
        side = plan[min(k + 1, len(plan) - 1)] - plan[k - 1]
        side = side / np.hypot(*side)
        across = np.array([-side[1], side[0]])
        deep = 0.7 if long < 60 else 0.9
        ring = [
            plan[k] + side * s * deep + across * t * (half - 0.6)
            for s, t in ((-1, -1), (1, -1), (1, 1), (-1, 1))
        ]
        for a, b in zip(ring, ring[1:] + ring[:1], strict=True):
            shape.quad(
                (*a, foot), (*b, foot), (*b, low[k]), (*a, low[k]), paints[k] * 0.9
            )


def reaches(river, ground, level, wide=5.0, most=90):
    """How far the water of a river goes at each point beyond its half width, to the left and to the
    right, until it is inside its banks; and whether it finds one."""
    points = river.points
    normal = aside(points, 1.0) - points[:, :2]
    along_ = np.column_stack([normal[:, 1], -normal[:, 0]])
    steps = np.arange(0, most + 1.0)
    out, found = [], []
    for s in (1, -1):
        up = [
            ground(
                *(points[:, :2] + normal * (s * (river.half + d))[:, None] + near_).T
            )
            for d in steps
            for near_ in (2 * along_, -2 * along_)
        ]
        up = np.min(np.reshape(up, (len(steps), 2, -1)), 1)
        # Inside for three metres, or it is only a stone.
        dry = ndimage.minimum_filter1d(up, 3, axis=0, origin=-1) > level + 0.3
        far = np.where(dry.any(0), dry.argmax(0) + 2.0, most)
        out.append(np.maximum(far, wide))
        found.append(dry.any(0))
    return out, found


def next_level(river, rivers):
    """The level of the river in which one ends, or nothing if it ends in the sea."""
    for other in rivers:
        away = np.hypot(*(other.points[:, :2] - river.points[-1, :2]).T)
        if other is not river and away.min() < 10 and away.argmin() < len(away) - 1:
            return other.level[away.argmin()]
    return None


def water(shape, river, ground=None, onward=None, wide=5.0):
    """The still water of a river. Its alpha is 0, as that of glass, so it shines. ground: a function
    of the plan, whose banks hide its edges. onward: the level of the river in which it ends, if
    not in the sea."""
    points, count = river.points, len(river.points)
    end, level = river.mouth + 1, river.level
    normal = aside(points, 1.0) - points[:, :2]
    at = np.arange(count)
    if onward is not None and river.sea:
        end = count
        level = level + 1.0 * (1 - smoothstep(0, 50, (count - 1 - at) * STEP))
    more, edges = [np.full(count, wide)] * 2, [level, level]
    if ground is not None:
        low = level < 0.6
        more, found = reaches(river, ground, level, wide)
        # It widens a metre in every metre at most. Where it finds no bank, it slopes down little by
        # little: on the flats under the sea, up in the valleys into the ground.
        spread = np.where(low, 1.0, 0.4) * STEP
        for i, s in enumerate((1, -1)):
            most = np.where(found[i], more[i], np.where(low, 45, wide))
            far = np.min(most + abs(at[:, None] - at) * spread[:, None], 1)
            foot = points[:, :2] + normal * (s * (river.half + far))[:, None]
            sunk = np.where(low, -0.45, ground(*foot.T) - 1.5)
            open_ = ~found[i] | (far < more[i] - 1)
            more[i] = far
            edges[i] = np.where(open_, np.minimum(level, sunk), level)
    first = np.hypot(*(points[:, :2] - WALLED).T).argmin()
    if np.hypot(*(points[first, :2] - WALLED)) < 5:
        # The quay walls stand exactly on its edges.
        more = [np.where(at < first, far, 0.3) for far in more]
        edges = [np.where(at < first, edge, level) for edge in edges]
    sides = [
        (river.half + more[0], edges[0]),
        (0.8 * river.half, level),
        (-0.8 * river.half, level),
        (-river.half - more[1], edges[1]),
    ]
    rows = [
        np.column_stack([points[:, :2] + normal * a[:, None], up]) for a, up in sides
    ]
    rows = [row[:end] for row in rows]
    if onward is not None:  # its end goes under the water of the other
        way = points[-1, :2] - points[-2, :2]
        way = np.r_[way / np.hypot(*way) * 8, onward - 0.05 - level[-1]]
        rows = [np.concatenate([row, row[-1:] + way]) for row in rows]
    if ground is not None and level[0] > 0.6:  # and it comes out of the ground
        way = points[0, :2] - points[1, :2]
        way = way / np.hypot(*way) * 8
        up = min(float(ground(*(points[0, :2] + way)[:, None])[0]), level[0]) - 1.5
        first_ = [np.r_[row[0, :2] + way, up][None] for row in rows]
        rows = [np.concatenate(pair) for pair in zip(first_, rows, strict=True)]
    for a, b in itertools.pairwise(rows):
        ribbon(shape, a, b, WATER, alpha=GLASS[3])


def banks(river):
    """The two lines of the quay walls of Cedeira, with the water on their right, or nothing."""
    points = river.points
    first = np.hypot(*(points[:, :2] - WALLED).T).argmin()
    if np.hypot(*(points[first, :2] - WALLED)) > 5:
        return []
    line, half = points[first:, :2], river.half[first:, None]
    normal = aside(line, 1.0) - line
    # They end at the last bridge: then come the beach and the sea front.
    end = np.hypot(*(line - NEW_BRIDGE).T).argmin() + 2
    left, right = ((line + normal * half * x)[:end] for x in (1, -1))
    return [left[::2], right[::-1][::2]]


def trees_of(rivers):
    return [(cKDTree(r.points[:, :2]), r.half, r.level) for r in rivers]
