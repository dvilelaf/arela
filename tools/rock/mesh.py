"""Tiles of the detailed surface: adaptive triangles, checks and the height raster."""

import hashlib
import itertools

import numpy as np
import relief

TILE = 250  # metres
BASE = 10  # metres, side of the coarsest cells
GRID = 1024  # positions are whole numbers of 1/1024 m, exact in float32 inside a tile
FLAT = 1e-4  # square metres; smaller triangles count as degenerate


class Patch:
    """Triangles over a square of the plan, cut until they are small enough on the measured surface.

    Whether an edge is cut depends only on its two ends, so two triangles that share an edge, in
    the same tile or in different ones, always agree and leave no crack between them."""

    def __init__(self, surface, cells, base=BASE, start=None):
        """cells: (n, 2) base cells, counted east and north from start, the corner of the raster if
        none is given."""
        self.surface = surface
        corners = np.array([[0, 0], [1, 0], [1, 1], [0, 1]])
        points = (cells[:, None] + corners).reshape(-1, 2)
        points, index = np.unique(points, axis=0, return_inverse=True)
        a, b, c, d = index.reshape(-1, 4).T
        self.plan = np.zeros((0, 2))
        self.position = np.zeros((0, 3))
        plan = points * float(base) + (corner(surface.meta) if start is None else start)
        self.add(plan)
        odd = cells.sum(1) % 2 == 1
        first = np.where(odd[:, None], np.stack([a, b, d], 1), np.stack([a, b, c], 1))
        second = np.where(odd[:, None], np.stack([b, c, d], 1), np.stack([a, c, d], 1))
        self.triangles = np.concatenate([first, second])
        self.cell = np.tile(np.arange(len(cells)), 2)
        self.refine()

    def add(self, plan):
        """Adds the vertices over these plan points and returns their numbers."""
        first = len(self.plan)
        self.plan = np.concatenate([self.plan, plan])
        self.position = np.concatenate([self.position, self.surface.measured(plan)[0]])
        return np.arange(first, len(self.plan))

    def refine(self):
        done, done_cell = [], []
        triangles, cell = self.triangles, self.cell
        for turn in itertools.count():
            if not len(triangles):
                break
            # Steps in the points lengthen the edges across them: be content with less and less, so
            # that it ends. A shared edge meets every turn in both tiles, so they still agree.
            ease = 1.5 ** max(0, turn - 8)
            sides = np.sort(triangles[:, [[0, 1], [1, 2], [2, 0]]].reshape(-1, 2), 1)
            key, index = np.unique(
                sides[:, 0] * len(self.plan) + sides[:, 1], return_inverse=True
            )
            a, b = key // len(self.plan), key % len(self.plan)
            middle = np.full(len(key), -1)
            length = np.linalg.norm(self.position[a] - self.position[b], axis=1)
            plan = (self.plan[a] + self.plan[b]) / 2
            cut = np.flatnonzero(length > self.surface.spacing(plan) * ease)
            middle[cut] = self.add(plan[cut])
            middle = middle[index].reshape(-1, 3)
            cuts = (middle >= 0).sum(1)
            done.append(triangles[cuts == 0])
            done_cell.append(cell[cuts == 0])
            triangles, cell = self.cut(triangles, cell, middle, cuts)
        self.triangles = np.concatenate(done)
        self.cell = np.concatenate(done_cell)

    def cut(self, triangles, cell, middle, cuts):
        out, out_cell = [], []

        def keep(which, *corners):
            out.append(np.stack(corners, 1))
            out_cell.append(cell[which])

        def turned(which, start):
            """Corners and middles of the triangles, from the given corner on."""
            order = (start[:, None] + np.arange(3)) % 3
            return (
                *np.take_along_axis(triangles[which], order, 1).T,
                *np.take_along_axis(middle[which], order, 1).T,
            )

        one = np.flatnonzero(cuts == 1)
        a, b, c, ab, _, _ = turned(one, np.argmax(middle[one] >= 0, 1))
        keep(one, a, ab, c)
        keep(one, ab, b, c)
        two = np.flatnonzero(cuts == 2)
        # From the whole side on: a-b whole, b-c and c-a cut. The quad is split by its short diagonal.
        a, b, c, _, bc, ca = turned(two, np.argmin(middle[two], 1))
        keep(two, ca, bc, c)
        p = self.position
        short = np.linalg.norm(p[a] - p[bc], axis=1) <= np.linalg.norm(
            p[b] - p[ca], axis=1
        )
        keep(two, a, b, np.where(short, bc, ca))
        keep(two, np.where(short, a, b), bc, ca)
        three = np.flatnonzero(cuts == 3)
        a, b, c, ab, bc, ca = turned(three, np.zeros(len(three), int))
        for corners in ((a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)):
            keep(three, *corners)
        return np.concatenate(out), np.concatenate(out_cell)


def face_vectors(position, triangles):
    a, b, c = (position[triangles[:, i]] for i in range(3))
    return np.cross(b - a, c - a)


def corner(meta):
    """South-west corner of the raster, a whole number of metres east and north."""
    west = meta["east0_m"] - meta["cell_m"] / 2
    south = meta["north0_m"] - (meta["height"] - 0.5) * meta["cell_m"]
    return np.array([round(west), round(south)])


def build(surface, column, row):
    """One tile, counted east and north from the corner of the raster: position (local metres),
    normal, colour, triangles (counter-clockwise seen from outside), and for every vertex the point
    of the measured surface it comes from and the direction outwards there."""
    side = TILE // BASE
    ring = np.stack(np.meshgrid(np.arange(-1, side + 1), np.arange(-1, side + 1)), -1)
    ring = ring.reshape(-1, 2)
    patch = Patch(surface, ring + np.array([column, row]) * side)
    return assemble(surface, patch, ((ring >= 0) & (ring < side)).all(1))


def assemble(surface, patch, inside, colours=relief.masks):
    """The tile of a patch: its triangles over the base cells that are inside, with the relief."""
    measured, outward, _ = surface.measured(patch.plan)
    position, covers = relief.detail(surface, patch.plan)
    patch.position = np.round(position * GRID) / GRID
    # Where the relief folds, its vertices go most of the way back to the measured surface. The ring
    # around the tile lets its neighbours do the same.
    for _ in range(8):
        fold = folded(patch.position, measured, outward, patch.triangles)
        bent = np.unique(patch.triangles[fold])
        back = measured[bent] + 0.3 * (patch.position[bent] - measured[bent])
        patch.position[bent] = np.round(back * GRID) / GRID
    faces = face_vectors(patch.position, patch.triangles)
    # Positions are whole multiples of 1/1024, so these sums are exact and the tiles agree on them.
    normal = np.stack(
        [
            np.bincount(
                patch.triangles.T.ravel(), np.tile(faces[:, i], 3), len(patch.plan)
            )
            for i in range(3)
        ],
        1,
    )
    normal /= np.linalg.norm(normal, axis=1, keepdims=True)
    used, triangles = np.unique(
        patch.triangles[inside[patch.cell]], return_inverse=True
    )
    position, normal = patch.position[used], normal[used]
    colour = colours(position, normal[:, 2], covers[used])
    return {
        "position": position,
        "normal": normal.astype("f4"),
        "colour": np.round(colour * 255).astype("u1"),
        "triangles": triangles.reshape(-1, 3).astype("u4"),
        "plan": patch.plan[used],
        "measured": measured[used],
        "outward": outward[used],
    }


def borders(tile):
    """A fingerprint of the vertices on each side of the tile: its neighbour must have the same."""
    out = {}
    for axis, names in enumerate((("west", "east"), ("south", "north"))):
        along = tile["plan"][:, axis]
        for name, value in zip(names, (along.min(), along.max()), strict=True):
            side = np.flatnonzero(along == value)
            side = side[np.argsort(tile["plan"][side, 1 - axis])]
            parts = (tile[k][side].tobytes() for k in ("position", "normal", "colour"))
            out[name] = hashlib.sha256(b"".join(parts)).hexdigest()[:16]
    return out


def folded(position, measured, outward, triangles):
    """Triangles that turned their back both on the way out of the rock and on what they were on the
    measured surface."""
    faces, before = (face_vectors(p, triangles) for p in (position, measured))
    out = outward[triangles].sum(1)
    return ((faces * out).sum(1) <= 0) & ((faces * before).sum(1) <= 0)


def faults(tile):
    """Number of flat and of flipped triangles, and the largest distance to the measured surface."""
    faces = face_vectors(tile["position"], tile["triangles"])
    fold = folded(*(tile[k] for k in ("position", "measured", "outward", "triangles")))
    moved = np.linalg.norm(tile["position"] - tile["measured"], axis=1).max()
    return {
        "degenerate": int((np.linalg.norm(faces, axis=1) / 2 < FLAT).sum()),
        "flipped": int(fold.sum()),
        "moved_m": round(float(moved), 3),
    }


# --- Height raster ------------------------------------------------------------


def raise_heights(top, meta, tile):
    """Raises every pixel of `top` to the highest point of the tile over it. Triangles are sampled
    every 0.3 m, so the result can be low by that much at most."""
    corners = tile["position"][tile["triangles"]]
    longest_side = np.linalg.norm(corners - np.roll(corners, 1, 1), axis=2).max(1)
    pieces = np.ceil(longest_side / 0.3).astype(int)
    for n in np.unique(pieces):
        i, j = np.mgrid[0 : n + 1, 0 : n + 1]
        i, j = i[i + j <= n] / n, j[i + j <= n] / n
        weights = np.column_stack([1 - i - j, i, j])
        chosen = corners[pieces == n]
        batch = max(1, 4_000_000 // len(weights))
        for k in range(0, len(chosen), batch):
            x, y, z = (weights @ chosen[k : k + batch]).reshape(-1, 3).T
            column = np.floor((x - meta["east0_m"]) / meta["cell_m"] + 0.5).astype(int)
            row = np.floor((meta["north0_m"] - y) / meta["cell_m"] + 0.5).astype(int)
            column = np.clip(column, 0, meta["width"] - 1)
            row = np.clip(row, 0, meta["height"] - 1)
            np.maximum.at(top, (row, column), z.astype("f4"))
