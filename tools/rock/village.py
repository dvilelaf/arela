"""Houses, roads, bridges, rivers, the harbour of Cedeira and the lights, in derived/strip/things:
village.py [check | near <east> <north> <metres>]

After coast.py. houses_<column>_<row>.glb (tiles of coast.py), houses.json, their names, and
perch.json, where the bird stands at the start (landmarks.PERCH). The colours
of the vertices are the square root of the real ones; their alpha is 0 on glass and water. With near,
only what is around a place. It also writes strip/ways.png, the tracks and roads that are painted on
the ground (ways.py)."""

import hashlib
import json
import sys
from pathlib import Path

import coast
import glb
import harbour
import homes
import landmarks
import numpy as np
import robaleira
import solids
import streets
import ways
import works
from PIL import Image
from scipy.ndimage import binary_dilation
from scipy.spatial import cKDTree
from town import OUT, Shape

VILLAGE = (-5074, -4856)  # San Andres de Teixido
OLD_TOWN = (-10990, -10400, 170)  # of Cedeira: east, north, radius
PHOTOS = Path.home() / ".cache/arela/data/geo"
AROUND = landmarks.PLACES.values()


class Photo:
    """The orthophoto over the buildings, 0.8 m, from tools/geo/roofs.py."""

    def __init__(self, fields):
        self.start, self.parts = fields.start, {}

    def __call__(self, east, north):
        place = (np.column_stack([east, north]) - self.start) / coast.TILE
        tile, out = np.floor(place).astype(int), np.zeros((len(place), 3))
        for key in set(map(tuple, tile.tolist())):
            if key not in self.parts:
                path = PHOTOS / f"ortho_roofs_{key[0]}_{key[1]}.jpg"
                self.parts[key] = np.asarray(Image.open(path).convert("RGB")) / 255
            photo, here = self.parts[key], (tile == key).all(1)
            col, row = ((place[here] - key) * len(photo)).astype(int).T
            out[here] = photo[len(photo) - 1 - row, col]
        return out


def inner_points(ring):
    """Some points inside a footprint."""
    low, high = ring.min(0), ring.max(0)
    axes = (np.linspace(a, b, 9)[1:-1] for a, b in zip(low, high, strict=True))
    east, north = (x.ravel() for x in np.meshgrid(*axes))
    ok = works.distance(ring, east, north) > 0.6
    return (east[ok], north[ok]) if ok.any() else tuple(ring.mean(0)[:, None])


def neighbours(rings):
    """A function that says whether a point is inside some building."""
    low = np.array([ring.min(0) for ring in rings])
    high = np.array([ring.max(0) for ring in rings])

    def shared(place):
        near = np.flatnonzero((low < place).all(1) & (high > place).all(1))
        return any(works.distance(rings[i], *place[:, None])[0] > 0 for i in near)

    return shared


class Known:
    """The roofs that are large enough to be judged on their own."""

    def __init__(self, photo, rings):
        rings = [r for r in rings if 35 <= abs(homes.area_of(r)) < 250]
        self.paints = [homes.roof_paint(photo(*inner_points(r))) for r in rings]
        self.tree = cKDTree(np.array([r.mean(0) for r in rings]).reshape(-1, 2))

    def query(self, place):
        away, which = self.tree.query(place, distance_upper_bound=18)
        return self.paints[which] if np.isfinite(away) else ("tile", 0.4)


def clear_of(ring):
    """Not where harbour.py or landmarks.py makes the building itself."""
    middle = ring.mean(0)
    if works.distance(works.CASTLE, *middle[:, None])[0] > -3:
        return False
    lights = np.array([place[:2] for place in harbour.LIGHTS.values()])
    if np.hypot(*(lights - middle).T).min() < 16:
        return False
    near = [np.hypot(x - middle[0], y - middle[1]) < r for x, y, _, _, r in AROUND]
    return not any(near)


def drawn(fields, tiles, heights):
    """The height of the ground as it is drawn, or as it was measured beyond the tiles: a function
    of the plan."""
    which = np.full((40, 40), -1)
    for i, (column, row) in enumerate(tiles):
        which[column, row] = i

    def at(east, north):
        east, north = np.asarray(east, float), np.asarray(north, float)
        out = fields.at(fields.height, east, north, 4, 3)
        x, y = east - fields.start[0], north - fields.start[1]
        column, row = (np.floor(v / coast.TILE).astype(int) for v in (x, y))
        ok = (column >= 0) & (column < 40) & (row >= 0) & (row < 40)
        tile = np.where(ok, which[column.clip(0, 39), row.clip(0, 39)], -1)
        ok = tile >= 0
        col, line = x[ok] % coast.TILE / 2, (coast.TILE - y[ok] % coast.TILE) / 2
        i, j = np.minimum(line, 255).astype(int), np.minimum(col, 255).astype(int)
        u, v = col - j, line - i
        a, b, c, d = (
            heights[tile[ok], i + p, j + q] for p, q in ((0, 0), (0, 1), (1, 0), (1, 1))
        )
        out[ok] = (a * (1 - u) + b * u) * (1 - v) + (c * (1 - u) + d * u) * v
        return out

    return at


def crowded(lines, middles):
    """Every road as it is made, whole: see streets.whole. middles: of the houses, in a tree."""
    roads = [road for road in works.roads(lines) if len(road[0]) > 1]
    out = []
    for (points, width, paved), loose in zip(
        roads, streets.loose_ends(roads), strict=True
    ):
        around = middles.query_ball_point(points[:, :2], 32, return_length=True)
        if any(loose) and np.median(around) < 4 and width < 6:
            width, paved = 2.8, False  # the IGN calls them streets: they are tracks
        out.append((points, width, paved, loose, around))
    return streets.whole(out)


ROUNDS = 7  # in which a road comes up to those that meet it


def decked(road, around):
    """The points of a road that have a deck, main roads and bridges, and those with pavements. The rest
    is only painted on the ground, the streets of the villages too: they are steep and narrow, and the
    decks of a crossing would stand over one another, with drops where birds land."""

    def metres(x):
        return round(x / road.step)

    deck = streets.runs(
        road.paved & (road.width > works.DECKED), metres(12), metres(33)
    )
    town = streets.runs(deck & (around >= 8), metres(60), metres(90))
    if road.bridge.any():
        deck |= binary_dilation(road.bridge, iterations=max(metres(6), 1))
    return deck, town


def pave(roads, tiles, start, ground, rivers, land, at, wanted):
    """The decks and the bridges of the roads: the main ones first, whose height the others take
    where they meet. at: the shape of a place. Gives every road with its deck and where it is free."""
    random, known = np.random.default_rng(5), {tuple(t) for t in tiles}
    order = sorted(
        (
            road
            for road in roads
            if any(wanted(p) for p in road[0][::20]) and len(road[0]) > 1
        ),
        key=lambda road: (-np.median(road[1]).round(), -len(road[0])),
    )
    # Where every deck goes, before their heights.
    all_ = streets.Met()
    plain = [streets.Road(*road[:2], road[3], ground, rivers) for road in order]
    for road, (_, _, around, *_) in zip(plain, order, strict=True):
        all_.add(road, decked(road, around)[0])
    owner = np.repeat(np.arange(len(plain)), [len(rows) for rows in all_.rows])
    rows = np.concatenate(all_.rows)
    tree, out = cKDTree(rows[:, :2]), []

    def others(places, i, more):
        """The decks on which some places are, but for that of road i."""
        near, which = tree.query(places, 40, distance_upper_bound=12)
        rim = np.r_[rows[:, 7], 0][which] + more
        return near, which, (near < rim) & (np.r_[owner, i][which] != i)

    # A road that ends on another one comes after it.
    last, joined = [set() for _ in plain], []
    for i, road in enumerate(plain):
        _, which, on = others(road.plan[[0, -1]], i, 0)
        joined.append(on.any(1))
        inner = on & (np.r_[rows[:, 8], 0][which] > 6)
        last[i] = {int(owner[k]) for k in which[inner]}
    queue, left = [], list(range(len(plain)))
    while left:
        ready = [i for i in left if not last[i] & set(left)] or left[:1]
        queue += ready
        left = [i for i in left if i not in set(ready)]
    made, needs = {}, np.full((1, 3), -1e6)
    for turn in range(ROUNDS):
        met, calls = streets.Met(), cKDTree(needs[:, :2])
        firm = 1e4 if turn == ROUNDS - 1 else 100
        for i in queue:
            points, width, around, paved, *_ = order[i]
            found = met.at(np.column_stack([points[:, :2], plain[i].up]))
            near, which = calls.query(points[:, :2], 8, distance_upper_bound=6)
            up = np.r_[needs[:, 2], -np.inf][which]
            ok = (near < width[:, None] / 2 + 1) & (abs(up - plain[i].up[:, None]) < 3)
            least = np.where(ok, up, -np.inf).max(1)
            key = np.column_stack([found, least, np.full(len(least), firm)])
            if i not in made or not np.array_equal(made[i][0], key, equal_nan=True):
                pins = found[:, :3] - (0.006, 0, 0)
                road = streets.Road(
                    points, width, paved, ground, rivers, pins, least, firm
                )
                deck, town = decked(road, around)
                # The whole of its width, so that one that joins at a sharp angle has no corner cut.
                sides = [
                    met.at(road.edge(s * road.width / 2, 0))[:, 2] > -0.05
                    for s in (1, -1)
                ]
                inner = (found[:, 2] > 0.4) & (found[:, 3] > road.width / 2)
                inner &= sides[0] & sides[1]
                made[i] = key, road, deck, town, ~inner | road.bridge
            _, road, deck, _, free = made[i]
            met.add(road, deck & free)
            short = (road.short > 0.003) & deck & (found[:, 2] > 0)
            more = np.column_stack([road.plan, road.up + 0.3 * road.short + 0.006])[
                short
            ]
            needs = np.concatenate([needs, more])
    final = streets.Met()
    for i, (_, road, deck, _, free) in sorted(made.items()):
        final.add(road, deck & free)
    whose = np.repeat(np.arange(len(plain)), [len(some) for some in final.rows])
    drawn_ = np.concatenate(final.rows)
    laid = cKDTree(drawn_[:, :2])
    for i in queue:
        _, road, deck, town, free = made[i]
        out.append((road, deck, free, order[i][-1]))
        if not deck.any():
            continue

        def beside(places, i=i):
            return others(places, i, 1.2)[2].any(1)

        def covered(places, i=i):
            """Whether some places are in the asphalt of another road, and at its height."""
            which = laid.query(places[:, :2], 12)[1]
            row, far = drawn_[which], places[:, None, :2] - drawn_[which][..., :2]
            ahead = (far * row[..., 2:4]).sum(2)
            side = far[..., 1] * row[..., 2] - far[..., 0] * row[..., 3]
            up = row[..., 4] + row[..., 5] * ahead + row[..., 6] * side + streets.LIFT
            on = (abs(ahead) < 1) & (abs(side) < row[..., 7]) & (whose[which] != i)
            return (on & (abs(up - places[:, 2:]) < 0.12)).any(1)

        middle = (road.plan[1:] + road.plan[:-1]) / 2
        tile = np.floor((middle - start) / coast.TILE).astype(int)
        parts = []
        for key in sorted(set(map(tuple, tile.tolist())) & known):
            corner = start + (np.array(key) + 0.5) * coast.TILE
            parts.append((at(corner), (tile == key).all(1)))
        since = [len(shape.position) for shape, _ in parts]
        streets.lay(
            parts, road, random, land, deck, town, free, beside, joined[i], covered
        )
        for (shape, _), first in zip(parts, since, strict=True):
            streets.walked(shape, first, road)
        for first, last in streets.spans(road.bridge):
            if tuple(tile[min(first, len(tile) - 1)]) in known:
                streets.bridge(at(road.plan[first]), road, first, last, random)
    return out


def build(fields, tiles, heights, box, walls):
    """The shapes of every tile, and the roads. box: west, south, east, north. walls: measured height
    of the buildings, a function of the plan."""
    shapes, random = {}, np.random.default_rng(4)

    def at(place):
        key = np.floor((np.asarray(place) - fields.start) / coast.TILE).astype(int)
        return shapes.setdefault(tuple(key), Shape())

    ground = drawn(fields, tiles, heights)

    def wanted(place):
        return box[0] < place[0] < box[2] and box[1] < place[1] < box[3]

    def land(place):
        east, north = place[:, 0], place[:, 1]
        tint = [fields.at(fields.photo[..., i], east, north, 2.5) for i in range(3)]
        return (np.column_stack(tint) / 255) ** 2.2

    photo = Photo(fields)
    church, church_size, middles = None, 0, []
    buildings = homes.cadastre(fields)
    shared = neighbours([ring for _, ring in buildings])
    known = Known(photo, [ring for _, ring in buildings if wanted(ring[0])])
    for floors, ring in buildings:
        area = abs(homes.area_of(ring))
        if area < 9 or not wanted(ring[0]) or not clear_of(ring):
            continue
        inland = -fields.at(fields.shore, *ring[:1].T, 4)[0]
        if inland < 0 or inland > 2500:
            continue
        inside = inner_points(ring)
        stone = np.hypot(*(ring[0] - VILLAGE)) < 200  # where slate is common
        paint = homes.roof_paint(photo(*inside), area > 250 or stone)
        if area < 35:  # too small to tell: like the building it belongs to
            paint = known.query(ring.mean(0))
        tall = float(np.percentile(walls(*inside), 80))
        old = np.hypot(*(ring[0] - OLD_TOWN[:2])) < OLD_TOWN[2]
        shape, up = at(ring[0]), ground(*ring.T)
        homes.house(shape, ring, floors, up, paint, random, tall, old, shared)
        middles.append(ring.mean(0))
        if np.hypot(*(ring.mean(0) - VILLAGE)) < 90 and area > church_size:
            church, church_size = (ring, float(np.median(ground(*ring.T)))), area
    if church:
        homes.belfry(at(church[0][0]), *church)

    middles = cKDTree(np.array(middles).reshape(-1, 2))
    rivers = streets.trees_of(fields.rivers)
    roads = crowded(fields.lines, middles)
    pave(roads, tiles, fields.start, ground, rivers, land, at, wanted)
    for river in fields.rivers:
        if wanted(river.points[-1]):
            shape = at(river.points[len(river.points) // 2, :2])
            onward = streets.next_level(river, fields.rivers)
            streets.water(shape, river, ground, onward)
            for line in streets.banks(river):
                harbour.embankment(at(line[0]), line, ground, 5.5, 2.9, random)

    if wanted(works.BERTHS[0]):
        shape = at(works.BERTHS[0])
        harbour.breakwater(shape, random)
        landmarks.rocks(shape)
        harbour.quays(shape, ground, random)
        harbour.castle(shape, ground, random)

        def afloat(east, north):
            ok = fields.at(fields.shore, east, north, 4) > 14
            for ring, _ in works.QUAYS:
                ok &= works.distance(ring, east, north) < -14
            return ok

        harbour.boats(shape, afloat, random)
    for name, (east, north, _) in harbour.LIGHTS.items():
        if wanted((east, north)) and name not in landmarks.PLACES:
            harbour.light(at((east, north)), name, ground)
    for name, (east, north, *_) in landmarks.PLACES.items():
        if wanted((east, north)):
            landmarks.add(at((east, north)), name)
    if wanted(robaleira.TOWER):
        shape = at(robaleira.TOWER)
        if "robaleira" in landmarks.PLACES:
            landmarks.tiled_tower(shape)
        landmarks.plate(shape)
    # The footpaths of Robaleira are painted like the rest.
    lines = []
    for points, width, _, paved, loose, _ in roads:
        bridge = None
        if len(points) > 1:
            bridge = streets.Road(points, width, paved, ground, rivers).bridge
        lines.append((points, width, paved, loose, bridge))
    lines += [(*path, (False, False)) for path in robaleira.paths(ground)]
    return shapes, lines


def measured_walls():
    """Heights of the buildings in the 2.5 m model of the IGN."""
    sys.path.append(str(Path(__file__).parents[1] / "geo"))
    import build as geo
    import strip
    from scipy import ndimage

    grid = strip.heights("mdsn_e025")

    def at(east, north):
        x, y = geo.local(geo.TO_UTM30, np.asarray(east), np.asarray(north))
        return ndimage.map_coordinates(grid.data, grid.rowcol(x, y), order=1)

    return at


def write(shapes, start, out):
    """Saves the tiles, and gives their names and how many triangles they have."""
    names, total = [], 0
    for (column, row), shape in sorted(shapes.items()):
        if not shape.position:
            continue
        tile = shape.tile()
        name = f"houses_{column}_{row}.glb"
        corner = start + np.array([column, row]) * coast.TILE
        glb.write(out / name, tile, (*corner, 0))
        names.append(name)
        total += len(tile["triangles"])
    return names, total


def solid(shapes, path):
    """Saves what cannot be flown through."""
    found = [s for shape in shapes.values() for s in shape.solids] + solids.others()
    floors = [f for shape in shapes.values() for f in shape.floors]
    paved = np.concatenate(
        [np.zeros(0, solids.FACE), *(solids.pairs(*f) for f in floors)]
    )
    solids.write(path, found, paved)
    size = path.stat().st_size // 1000
    print(len(found), "solids,", len(paved), "pieces of street,", size, "kB")


def fingerprint():
    here = Path(__file__).parent
    mine = ("village", "homes", "harbour", "streets", "ways", "works", "town", "glb")
    mine += ("solids", "garita", "baliza")
    paths = [here / f"{x}.py" for x in (*mine, "landmarks", "robaleira")]
    paths += sorted(landmarks.ASSETS.glob("*.npz"))
    paths += [homes.READER, coast.OUT / "made.txt"]
    code = [hashlib.sha256(p.read_bytes()).hexdigest() for p in paths]
    return hashlib.sha256("".join(code).encode()).hexdigest()


def main(what):
    made, now = OUT / "village.txt", fingerprint()
    only = what[:1] == ["solids"]  # a path: writes them there and nothing else
    if made.exists() and made.read_text() == now and what[:1] != ["near"] and not only:
        return
    if what == ["check"]:
        sys.exit(1)
    OUT.mkdir(parents=True, exist_ok=True)
    fields = coast.Fields()
    index = json.loads((coast.OUT / "tiles.json").read_text())["tiles"]
    tiles = [(t["column"], t["row"]) for t in index]
    heights = np.fromfile(coast.OUT / "heights.f32", "<f4").reshape(-1, 257, 257)
    box = [*fields.start, *(fields.start + 40 * coast.TILE)]
    if what[:1] == ["near"]:
        east, north, reach = map(float, what[1:])
        box = [east - reach, north - reach, east + reach, north + reach]
    shapes, roads = build(fields, tiles, heights, box, measured_walls())
    if only:
        solid(shapes, Path(what[1]))
        return
    names, total = write(shapes, fields.start, OUT)
    print(total, "triangles of houses, roads and harbour in", len(names), "tiles")
    if what[:1] == ["near"]:
        return
    ways.save(coast.STRIP / "ways.png", roads, fields.west, fields.top)
    for old in OUT.glob("houses_*.glb"):
        if old.name not in names:
            old.unlink()
    solid(shapes, OUT / "solids.bin")
    (OUT / "houses.json").write_text(json.dumps(names))
    (OUT / "perch.json").write_text(json.dumps(landmarks.PERCH))
    made.write_text(now)


if __name__ == "__main__":
    main(sys.argv[1:])
