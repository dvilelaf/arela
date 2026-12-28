"""David's own models of Cedeira, painted, weathered and set on the ground: the lights of Robaleira
and Candieira, the statue of the fisherman's wife, the chapel, the cross, the mansion and the
bandstand. Their triangles: assets/landmarks, from tools/blender/landmarks.py.

Where they stand and how they are turned: measured on the PNOA orthophoto and the cadastre. Their
heights: the lamps of the port authority, and the ground. Stains, moss and wear are invented."""

import functools
import itertools
import sys
from pathlib import Path

import homes
import numpy as np
from homes import SQUARE
from relief import smoothstep
from scipy import ndimage
from scipy.spatial import cKDTree

ASSETS = Path(__file__).parents[2] / "assets/landmarks"
# East, north and height of the origin of each model, the azimuth of its +y axis, and how far
# around it the houses of the cadastre are left out.
PLACES = {
    "robaleira": (-11999.8, -11487.69, 18.7, 0.0, 0),
    "candieira": (-10233.96, -4805.16, 76.1, 40.0, 28),
    "pericoto": (-11382.5, -10679.3, 3.75, 172.6, 0),
    "peixeira": (-11382.5, -10679.3, 10.15, 172.6, 0),
    "ermita": (-11985.6, -10051.0, 126.0, -3.0, 8),
    "cruceiro": (-12009.2, -10059.9, 125.95, 0.0, 0),
    "palacete": (-10607.1, -10520.55, 5.0, 226.7, 14),
    "palco": (-10983.5, -10402.3, 13.7, 20.0, 0),
}
# They are not in the public repository (docs/licenses.md). Without them the coast is built all the same, with
# nothing in their places; the start is then a plate in the air where the light of Robaleira would be.
MISSING = [
    name for name in (*PLACES, "chalana") if not (ASSETS / f"{name}.npz").exists()
]
if MISSING:
    print(
        f"Without David's models of {', '.join(MISSING)}: see docs/licenses.md",
        file=sys.stderr,
    )
PLACES = {name: place for name, place in PLACES.items() if name not in MISSING}
# How the materials look: their colour and what the weather has done to them.
LIME = (0.66, 0.655, 0.62)
GRANITE, SCHIST = (0.39, 0.355, 0.295), (0.32, 0.295, 0.245)
STEEL, WHITE = (0.115, 0.10, 0.085), (0.62, 0.63, 0.62)
RED, SHEET = (0.27, 0.022, 0.02), (0.30, 0.036, 0.032)
TILES, GLASS = homes.TILES[2], homes.GLASS
PAINTS = {
    "robaleira": {
        "mamposteria": (SCHIST, "masonry"),
        "zocalo_gris": ((0.40, 0.40, 0.38), "lime"),
        "granito": (GRANITE, "granite"),
        "carpinteria": ((0.045, 0.05, 0.042), "plain"),
        "carpinteria_ventana": ((0.045, 0.05, 0.042), "plain"),
        "metal_linterna": (STEEL, "metal"),
        "optica": ((0.24, 0.26, 0.24, GLASS[3]), "plain"),
        "pintura_blanca_cupula": (WHITE, "metal"),
        "enfoscado_blanco": (LIME, "lime"),
        "teja_ceramica": (TILES, "tiles"),
    },
    "candieira": {
        "mamposteria": (SCHIST, "masonry"),
        "hormigon": ((0.40, 0.39, 0.35), "lime"),
        "asfalto": ((0.075, 0.075, 0.075), "granite"),
        "pintura_roja": (RED, "metal"),
        "carpinteria_blanca": (WHITE, "plain"),
        "metal_gris": ((0.19, 0.19, 0.17), "metal"),
        "cristal": (GLASS, "plain"),
        "lampara": ((0.20, 0.22, 0.21, GLASS[3]), "plain"),
        "cupula_blanca": (WHITE, "metal"),
        "chapa_roja": (SHEET, "metal"),
        "celosia_blanca": (WHITE, "plain"),
        "cal_blanca": (LIME, "lime"),
    },
    "pericoto": {"": ((0.30, 0.29, 0.26), "rock")},
    "peixeira": {"": ((0.54, 0.545, 0.53), "granite")},
    "cruceiro": {"": (GRANITE, "granite")},
    "ermita": {
        "cal": (LIME, "lime"),
        "teja": (TILES, "tiles"),
        "granito_oscuro": (np.array(GRANITE) * 0.7, "granite"),
        "bronce": ((0.12, 0.10, 0.05), "metal"),
        "granito": (GRANITE, "granite"),
        "puerta": ((0.10, 0.05, 0.025), "plain"),
        "vidrio": (GLASS, "plain"),
        "madera_oscura": ((0.06, 0.035, 0.02), "plain"),
        "hierro": ((0.03, 0.03, 0.03), "metal"),
    },
    "palacete": {
        "muros": ((0.62, 0.59, 0.50), "lime"),
        "granito": (GRANITE, "granite"),
        "cornisa": (np.array(LIME) * 0.9, "lime"),
        "pizarra": (homes.SLATE[0], "granite"),
        "carpinteria": (WHITE, "plain"),
        "vidrio": (GLASS, "plain"),
        "hierro_blanco": (WHITE, "plain"),
        "teja": (TILES, "tiles"),
        "recerco_oscuro": ((0.15, 0.14, 0.12), "plain"),
        "forja": ((0.03, 0.03, 0.03), "plain"),
    },
    "palco": {
        "granito": (GRANITE, "granite"),
        "fundicion": ((0.03, 0.075, 0.05), "metal"),
        "dorado": ((0.35, 0.22, 0.05), "metal"),
        "madera": ((0.16, 0.09, 0.045), "plain"),
        "chapa": ((0.30, 0.31, 0.32), "metal"),
        "globos": (WHITE, "plain"),
        "negro": ((0.02, 0.02, 0.02), "plain"),
    },
}
# The longest edge of a triangle, where the colour changes along it.
FINE = {"lime": 0.35, "masonry": 0.12, "granite": 0.25, "metal": 0.4, "rock": 0.22}

# --- The bird -------------------------------------------------------------------

# A worn steel plate over the north-west corner of the railing of Robaleira. Looking towards 20, the
# harbour and the town lie ahead, and nothing stands between the bird and a camera 2.2 m to its 234.
PERCH = {"east": -12000.605, "north": -11481.206, "up": 25.53, "heading": 20.0}
PERCH["flat_m"] = 0.34


def plate(shape):
    ring = np.array([PERCH["east"], PERCH["north"]]) + SQUARE * PERCH["flat_m"] / 2
    top, worn = PERCH["up"], np.array((0.25, 0.25, 0.24))
    for a, b in zip(ring, np.roll(ring, -1, 0), strict=True):
        shape.quad((*a, top - 0.03), (*b, top - 0.03), (*b, top), (*a, top), worn * 0.6)
    shape.quad(*((*p, top) for p in ring), worn)
    shape.quad(*((*p, top - 0.03) for p in ring[::-1]), worn * 0.4)


# --- Paint ----------------------------------------------------------------------

CLOUD = np.random.default_rng(8).random((32, 32, 32))


def noise(at, size):
    """Smooth noise, 0 to 1. size: metres, one or one for each axis."""
    return ndimage.map_coordinates(CLOUD, (at / size).T, order=1, mode="grid-wrap")


def stones(at, size):
    """Which stone of a rough wall every point is in, 0 to 1, and how near it is to a joint."""
    at = at / size
    low, high = np.floor(at.min(0)).astype(int) - 1, np.ceil(at.max(0)).astype(int) + 2
    axes = np.meshgrid(*(np.arange(a, b) for a, b in zip(low, high, strict=True)))
    cell = np.stack([x.ravel() for x in axes], 1).astype(float)
    random = np.random.default_rng(3)
    cell += random.uniform(0.1, 0.9, cell.shape)
    away, which = cKDTree(cell).query(at, 2)
    return random.random(len(cell))[which[:, 0]], away[:, 1] - away[:, 0]


def shades(style, colour, at, normal, low):
    """The colour of every corner. at: metres in the frame of the model; low: height of its foot."""
    colour, up = np.asarray(colour, float), at[:, 2] - low
    if style == "plain":
        return np.broadcast_to(colour, (len(at), len(colour)))
    patch = noise(at, 1.7)[:, None]
    fine = noise(at, 0.3)[:, None]
    if style == "tiles":
        middle = np.repeat(at.reshape(-1, 3, 3).mean(1), 3, 0)
        face = np.repeat(normal.reshape(-1, 3, 3).mean(1), 3, 0)
        across = np.where(abs(face[:, 0]) > abs(face[:, 1]), middle[:, 1], middle[:, 0])
        cell = np.floor([across / 0.21, middle[:, 2] / 0.12]).astype(int) % 32
        one, two = CLOUD[(*cell, 0 * cell[0])], CLOUD[(*cell, 7 + 0 * cell[0])]
        paint = colour * (0.62 + 0.75 * one + 0.25 * (patch[:, 0] - 0.5))[:, None]
        moss = (two > 0.86)[:, None] * 0.55
        return paint * (1 - moss) + np.array((0.17, 0.15, 0.075)) * moss
    if style == "masonry":
        which, joint = stones(at, np.array((0.36, 0.36, 0.19)))
        paint = colour * (0.72 + 0.56 * which)[:, None] * (0.8 + 0.4 * fine)
        paint = paint * (0.45 + 0.55 * smoothstep(0.02, 0.12, joint))[:, None]
        lichen = smoothstep(0.6, 0.85, noise(at, 0.8))[:, None] * 0.4
        return paint * (1 - lichen) + np.array((0.33, 0.30, 0.17)) * lichen
    if style == "rock":  # bare above, dark and green where the sea reaches it
        steep = 1 - np.clip(normal[:, 2:], 0, 1)
        crack = noise(at @ np.array([[0.8, 0, 0.6], [0, 1, 0], [-0.6, 0, 0.8]]), 0.5)
        paint = colour * (0.55 + 0.5 * patch + 0.35 * fine) * (1.1 - 0.3 * steep)
        paint = paint * (1 - 0.45 * smoothstep(0.62, 0.8, crack))[:, None]
        moss = (smoothstep(0.5, 0.75, noise(at, 1.1)) * (1 - steep[:, 0]))[:, None]
        paint = paint * (1 - 0.6 * moss) + np.array((0.10, 0.115, 0.045)) * 0.6 * moss
        wet = smoothstep(-0.3, -1.6, up + 1.2 * (fine[:, 0] - 0.5))[:, None]
        return paint * (1 - wet) + np.array((0.045, 0.05, 0.03)) * wet
    drips = noise(at, np.array((0.2, 0.2, 2.4))) + 0.6 * noise(at, (0.8, 0.8, 3.0))
    drips = smoothstep(0.95, 1.4, drips)[:, None]
    under = (normal[:, 2] < -0.5)[:, None]
    if style == "granite":
        paint = colour * (0.72 + 0.35 * patch + 0.3 * fine) * (1 - 0.4 * drips)
        return paint * (1 - 0.35 * under)
    if style == "metal":
        rust = smoothstep(0.72, 0.9, 0.6 * noise(at, 0.45) + 0.5 * patch[:, 0])[:, None]
        paint = colour * (0.85 + 0.25 * patch) * (1 - 0.2 * drips)
        return paint * (1 - 0.5 * rust) + np.array((0.16, 0.075, 0.035)) * 0.5 * rust
    # Lime: drips from above, green damp at the foot, brown under the ledges.
    damp = (np.exp(-np.clip(up, 0, None) / 0.4) * noise(at, 0.5))[:, None]
    paint = colour * (0.94 + 0.1 * patch) * (1 - 0.35 * drips * (0.4 + patch))
    paint = paint * (1 - 0.6 * damp) + np.array((0.10, 0.12, 0.055)) * 0.6 * damp
    brown = under * (0.35 + 0.4 * fine)
    return paint * (1 - brown) + np.array((0.17, 0.11, 0.065)) * brown


def finer(corners, normals, size):
    """Halves the longest edges until they are shorter than size, but leaves slivers alone."""
    done = []
    while len(corners):
        sides = np.linalg.norm(np.roll(corners, -1, 1) - corners, axis=2)
        cross = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
        area = np.linalg.norm(cross, axis=1) / 2
        # A floor needs less than a wall.
        most = size * (1 + (abs(cross[:, 2]) > 1.6 * area))
        long = (area > most**2 / 4) & (sides.max(1) > most)
        done.append((corners[~long], normals[~long]))
        corners, normals, first = corners[long], normals[long], sides[long].argmax(1)
        halves = []
        for x in (corners, normals):
            i = np.arange(len(x))
            a, b, c = (x[i, (first + k) % 3] for k in range(3))
            m = (a + b) / 2
            halves.append(
                np.concatenate([np.stack([a, m, c], 1), np.stack([m, b, c], 1)])
            )
        corners, normals = halves
    return tuple(np.concatenate(x) for x in zip(*done, strict=True))


def skirt(corners, depth, spread=0.0):
    """Walls from the lower rim of a model down into the ground, or into the sea."""
    flat = corners[(corners[..., 2] < corners[..., 2].min() + 0.02).all(1)].round(3)
    points, which = np.unique(flat.reshape(-1, 3), axis=0, return_inverse=True)
    which = which.reshape(-1, 3)
    edges = np.concatenate([which[:, [i, (i + 1) % 3]] for i in range(3)])
    twin = {(b, a) for a, b in edges.tolist()}
    rim = np.array([e for e in edges.tolist() if tuple(e) not in twin])
    a, b = points[rim[:, 0]], points[rim[:, 1]]  # clockwise from above: b is the first
    middle = points.mean(0)
    foot = [p + (p - middle) * (spread, spread, 0) - (0, 0, depth) for p in (a, b)]
    faces = [np.stack([b, a, foot[0]], 1), np.stack([b, foot[0], foot[1]], 1)]
    return np.concatenate(faces)


@functools.cache
def model(name):
    return dict(np.load(ASSETS / f"{name}.npz"))


def carve(corners):
    """Beds of schist on edge and cracks, cut into the smooth rock of O Pericoto, but not under the
    plinth nor at its rim. Every corner moves by its place alone, so that no seam opens. Gives the
    corners, their normals and how far out each one is, 0 to 1."""
    at = corners.reshape(-1, 3)
    bed = (
        at @ np.array([[0.82, 0.25, 0.51], [-0.29, 0.96, 0.0], [-0.49, -0.15, 0.86]]).T
    )
    ribs = smoothstep(0.35, 0.6, noise(bed, np.array((0.55, 3.5, 3.0))))
    blocks_ = smoothstep(0.35, 0.65, noise(bed + 20, np.array((1.6, 1.3, 1.1))))
    crack = 1 - smoothstep(0.0, 0.07, abs(noise(bed + 50, 1.5) - 0.5))
    out = np.clip(0.45 * ribs + 0.55 * blocks_ - 0.5 * crack, 0, 1)
    points, which = np.unique(at.round(3), axis=0, return_inverse=True)
    which = which.reshape(-1, 3)

    def normals(of):
        cross = np.cross(of[:, 1] - of[:, 0], of[:, 2] - of[:, 0])
        total = np.zeros((len(points), 3))
        for i in range(3):
            np.add.at(total, which[:, i], cross)
        total /= np.maximum(np.linalg.norm(total, axis=1, keepdims=True), 1e-9)
        return total[which]

    free = smoothstep(0.05, 0.8, at[:, 2]) * smoothstep(6.3, 5.6, at[:, 2])
    push = (0.75 * (out - 0.6) * free).reshape(-1, 3, 1)
    done = corners + normals(corners) * push
    return done, normals(done), out


def placed(at, name):
    """From the frame of a model to local metres."""
    east, north, up, azimuth, _ = PLACES[name]
    c, s = np.cos(np.radians(azimuth)), np.sin(np.radians(azimuth))
    return at @ np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]) + (east, north, up)


def add(shape, name):
    parts, paints = model(name), PAINTS[name]
    turn = np.array(PLACES[name][:3])
    # The walls under the two lights, and the foot of the rock, which stands in the sea.
    deep = {"robaleira": (4.0, 0), "candieira": (5.0, 0), "pericoto": (5.5, 0.12)}
    for part, corners in parts.items():
        if part.endswith("|n"):
            continue
        if (name, part) == ("robaleira", "cristal"):  # the lantern: see below
            continue
        colour, style = paints.get(part) or paints[""]
        corners, normals = corners.astype(float), parts[part + "|n"].astype(float)
        if part == "cristal":  # the panes of the lantern are clean: only air
            low = corners[..., 2].max(1) < 11
            corners, normals = corners[low], normals[low]
        if name in deep and part in ("mamposteria", "roca"):
            wall = skirt(corners, *deep[name])
            out = np.cross(wall[:, 1] - wall[:, 0], wall[:, 2] - wall[:, 0])
            out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)
            corners = np.concatenate([corners, wall])
            normals = np.concatenate([normals, np.repeat(out[:, None], 3, 1)])
        if name == "pericoto":
            corners, normals, _ = carve(corners)
        shown = (corners[..., 2] > corners[..., 2].min() + 0.001).any(1)
        corners, normals = corners[shown], normals[shown]  # not the underside
        if style in FINE:
            size = FINE[style] * (1 if name == "robaleira" else 1.5)
            corners, normals = finer(corners, normals, size)
        paint = shades(
            style, colour, corners.reshape(-1, 3), normals.reshape(-1, 3), 0.3
        )
        if name == "pericoto":  # dark in the cracks, pale on the edges
            paint = paint * (0.5 + 0.8 * carve(corners)[2])[:, None]
        normals = placed(normals.reshape(-1, 3), name) - turn
        corners = placed(corners.reshape(-1, 3), name)
        shape.add(corners, paint.reshape(-1, 3, paint.shape[-1]), normals)


def tiled_tower(shape):
    """White tiles on the three faces of the tower of Robaleira that look at the sea."""
    turn = np.radians([90, 30, -30, -90])
    out = np.column_stack([np.sin(turn), np.cos(turn)])
    axis, random = np.array((0, 5.09)), np.random.default_rng(6)
    for a, b in itertools.pairwise(out):
        rows, cols = 32, 11
        for i in range(rows):
            for j in range(cols):
                corners = []
                for u, v in ((0, 0), (1, 0), (1, 1), (0, 1)):
                    v = (i + 0.03 + 0.94 * v) / rows
                    u = (j + 0.03 + 0.94 * u) / cols
                    radius = 1.66 + (1.16 - 1.66) * v + 0.008
                    plan = axis + (a + (b - a) * u) * radius
                    corners.append((*plan, 0.75 + 4.75 * v))
                paint = np.array((0.70, 0.71, 0.70)) * random.normal(1, 0.015)
                shape.quad(*placed(np.array(corners), "robaleira"), paint)


# Two rocks by the root of the breakwater: east, north, half length, half width, height, azimuth.
ROCKS = [(-12180, -10701, 15, 9, 2.6, 60), (-12196, -10676, 11, 6, 1.5, 70)]


def rocks(shape, places=ROCKS):
    """Slabs of schist on edge, bare above and dark with weed where the tide reaches."""
    for east, north, long, wide, tall, azimuth in places:
        axis = np.arange(-1.3, 1.301, 0.55 / long)
        u, v = np.meshgrid(axis, axis, indexing="ij")
        at = np.column_stack([u.ravel() * long, v.ravel() * wide, 0 * u.ravel()])
        at[:, :2] += 1.6 * np.column_stack(
            [noise(at + 40 * i, 6.0) - 0.5 for i in (1, 2)]
        )
        away = np.hypot(at[:, 0] / long, at[:, 1] / wide)
        ribs = 1 - 2 * abs(noise(at, np.array((9.0, 2.2, 9.0))) - 0.5) * 2
        up = tall * (1 - away**2) + 1.5 * ribs + 0.8 * (noise(at + 9, 1.1) - 0.5)
        at[:, 2] = np.maximum(up - 0.9, -5) - 4 * smoothstep(0.9, 1.3, away)
        c, s = np.cos(np.radians(azimuth)), np.sin(np.radians(azimuth))
        turn = np.array(
            [[s, c, 0], [-c, s, 0], [0, 0, 1]]
        )  # its length lies along the azimuth
        grid = (at @ turn).reshape(*u.shape, 3)
        a, b, c_, d = grid[:-1, :-1], grid[1:, :-1], grid[1:, 1:], grid[:-1, 1:]
        faces = np.stack([a, b, c_, a, c_, d], 2).reshape(-1, 3, 3)
        normal = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
        normal /= np.linalg.norm(normal, axis=1, keepdims=True)
        normal = np.repeat(normal, 3, 0)
        paint = shades("rock", (0.27, 0.25, 0.205), faces.reshape(-1, 3), normal, 2.2)
        shape.add(faces + (east, north, 0), paint.reshape(-1, 3, 3))


def boat(shape, east, north, turn, random):
    """One of the open boats of the ria."""
    hull = [
        (0.62, 0.62, 0.60),
        (0.03, 0.12, 0.30),
        (0.05, 0.22, 0.13),
        (0.35, 0.05, 0.04),
    ]
    main, second = (np.array(hull[i]) for i in random.choice(4, 2, replace=False))
    paints = {
        "madera": (0.24, 0.15, 0.08),
        "chalana_rojo": second,
        "chalana_azul_oscuro": np.array((0.10, 0.03, 0.03)),
        "chalana_blanco": main,
        "chalana_azul": main * 0.85,
    }
    c, s = np.cos(turn), np.sin(turn)
    size = random.uniform(1.0, 1.3)
    spin = np.array([[s, -c, 0], [c, s, 0], [0, 0, 1]])
    for part, paint in paints.items():
        corners, normals = (
            model("chalana")[part + x].reshape(-1, 3) for x in ("", "|n")
        )
        corners = corners * size @ spin + (east, north, -0.17)
        shape.add(corners, paint, normals.astype(float) @ spin)
