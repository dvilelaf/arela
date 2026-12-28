"""What the bird cannot fly through, for arela/solids.h: solids.bin, beside the houses.

The tests of the core have a piece of it: python solids.py <solids.bin> <core/tests/data>.

The houses, quays, walls and bridges say themselves what they are, with Shape.solid. What David
modelled, the hut and the rocks are cut here into thin slabs from their triangles."""

import struct
import sys
from pathlib import Path

import baliza
import garita
import landmarks
import numpy as np
from homes import area_of
from scipy import ndimage
from town import Shape

STEP = 0.12  # metres between two cuts
CLOSED = 0.5  # metres: narrower holes than twice this are filled


# A piece of street: its first corner, millimetres to the other three, and whether it hangs over air.
FACE = np.dtype([("at", "<f4", 3), ("to", "<i2", (3, 3)), ("over", "<i2")])


def tops(triangles, cell):
    """The highest point over every cell of the plan, and where the first one is."""
    side = np.linalg.norm(np.diff(triangles[:, [0, 1, 2, 0]], axis=1), axis=2).max(1)
    low = triangles[..., :2].min((0, 1)) - 12 * cell
    size = np.ceil((triangles[..., :2].max((0, 1)) - low) / cell).astype(int) + 12
    out = np.full(size[::-1], -np.inf)
    pieces = np.maximum(np.ceil(side / (0.7 * cell)), 1).astype(int)
    for count in np.unique(pieces):
        i, j = np.nonzero(
            np.add.outer(np.arange(count + 1), np.arange(count + 1)) <= count
        )
        share = np.column_stack([i, j, count - i - j]) / count
        for part in np.array_split(
            triangles[pieces == count], max(len(share) // 200, 1)
        ):
            at = np.einsum("sk,tkd->tsd", share, part).reshape(-1, 3)
            column, row = np.round((at[:, :2] - low) / cell).astype(int).T
            np.maximum.at(out, (row, column), at[:, 2])
    return out, low


def rings(field):
    """The lines where a raster crosses 0, closed, with what is over 0 on their left."""
    sign, ahead = field > 0, {}
    kind = sign[:-1, :-1] + 2 * sign[:-1, 1:] + 4 * sign[1:, 1:] + 8 * sign[1:, :-1]
    # Sides of a cell: 0 south, 1 east, 2 north, 3 west; from which to which the line goes.
    ways = {1: [(0, 3)], 2: [(1, 0)], 3: [(1, 3)], 4: [(2, 1)], 5: [(0, 3), (2, 1)]}
    ways |= {6: [(2, 0)], 7: [(2, 3)], 8: [(3, 2)], 9: [(0, 2)], 10: [(1, 0), (3, 2)]}
    ways |= {11: [(1, 2)], 12: [(3, 1)], 13: [(0, 1)], 14: [(3, 0)]}
    for row, column in np.argwhere((kind > 0) & (kind < 15)).tolist():
        edges = [(row, column, 0), (row, column + 1, 1), (row + 1, column, 0)]
        edges.append((row, column, 1))
        for a, b in ways[kind[row, column]]:
            ahead[edges[a]] = edges[b]
    out = []
    while ahead:
        first, at = ahead.popitem()
        line = [first]
        while at != first:
            line.append(at)
            at = ahead.pop(at)
        row, column, up = np.array(line).T
        a, b = field[row, column], field[row + up, column + 1 - up]
        share = a / (a - b)
        out.append(np.column_stack([column + share * (1 - up), row + share * up]))
    return out


def simple(ring, most):
    """The ring without the corners that are nearer than this to the line of the others."""

    def keep(line):
        if len(line) < 3:
            return line[:-1]
        way = line[-1] - line[0]
        long = np.hypot(*way)
        off = line - line[0]
        away = abs(off[:, 0] * way[1] - off[:, 1] * way[0]) / max(long, 1e-9)
        if long < 1e-9:
            away = np.hypot(*off.T)
        k = int(away.argmax())
        if away[k] <= most:
            return line[:1]
        return np.concatenate([keep(line[: k + 1]), keep(line[k:])])

    far = int(np.hypot(*(ring - ring[0]).T).argmax())
    return np.concatenate(
        [keep(ring[: far + 1]), keep(np.concatenate([ring[far:], ring[:1]]))]
    )


def outlines(field):
    """Plans of what is over 0 in a raster, in cells. A hole hangs from its rim by a slit."""
    found = [simple(r, 0.7) for r in rings(field)]
    found = [r for r in found if len(r) > 2]
    outer = [r for r in found if area_of(r) > 0]
    for hole in sorted((r for r in found if area_of(r) < -20), key=lambda r: -len(r)):
        gaps = [np.hypot(*(r[:, None] - hole[None]).transpose(2, 0, 1)) for r in outer]
        k = min(range(len(outer)), key=lambda i: gaps[i].min())
        i, j = np.unravel_index(gaps[k].argmin(), gaps[k].shape)
        r = outer[k]
        turned = np.concatenate([hole[j:], hole[: j + 1]])
        outer[k] = np.concatenate([r[: i + 1], turned, r[i:]])
    return [r for r in outer if abs(area_of(r)) > 8]


def slabs(shape, triangles, cell=0.1):
    """Cuts a model into slabs, thick where its walls are upright. cell: metres, of the plan."""
    triangles = np.asarray(triangles, float)
    field, low = tops(triangles, cell)
    turn = np.arange(-6, 7) * cell
    disk = np.hypot(*np.meshgrid(turn, turn)) <= CLOSED
    floor = triangles[..., 2].min()
    field = ndimage.grey_closing(
        np.where(np.isfinite(field), field, floor - 1), footprint=disk
    )
    levels = np.arange(floor + STEP / 2, field.max() + STEP, STEP)
    begun, last = None, None
    for level in [*levels, levels[-1] + STEP]:
        now = field > level
        if last is not None:
            if np.count_nonzero(now ^ last) <= 10:
                continue  # still the wall of the cut below
            top = float(np.median(field[last & ~now]))
            for ring in outlines(np.clip(field - (level - STEP), -0.3, 0.3)):
                under = None if begun == levels[0] else begun - STEP
                shape.solid(low + ring * cell, top, under)
        begun, last = level, now


def others():
    """Everything that does not say itself what it is."""
    shape = Shape()
    for name in landmarks.PLACES:
        parts = landmarks.model(name)
        corners = [v for k, v in parts.items() if not k.endswith("|n")]
        corners = np.concatenate([c.reshape(-1, 3) for c in corners]).astype(float)
        slabs(shape, landmarks.placed(corners, name).reshape(-1, 3, 3))
    rocks = Shape()
    landmarks.rocks(rocks)
    hut, beacon = Shape(), Shape()
    garita.build(hut, garita.drawn())
    baliza.build(beacon)
    for made in (rocks, hut, beacon):
        slabs(shape, np.concatenate(made.position).reshape(-1, 3, 3), 0.25)
    return shape.solids


def pairs(faces, over):
    """Triangles as arela/solids.h keeps them: two by two where the second goes on from the first."""
    same = (faces[:-1, 0] == faces[1:, 0]).all(1) & (faces[:-1, 2] == faces[1:, 1]).all(
        1
    )
    first = np.r_[same & (over[:-1] == over[1:]), False][: len(faces)]
    first[1:] &= ~first[:-1]
    alone = ~first
    alone[1:] &= ~first[:-1]
    fourth = np.where(first[:, None], np.roll(faces, -1, 0)[:, 2], faces[:, 2])
    keep = first | alone
    corners = np.concatenate([faces, fourth[:, None]], 1)[keep]
    out = np.zeros(len(corners), FACE)
    out["at"], out["over"] = corners[:, 0], over[keep]
    steps = np.round(1000 * (corners[:, 1:] - out["at"][:, None].astype(float)))
    assert np.abs(steps).max(initial=0) < 32768
    out["to"] = steps.transpose(0, 2, 1)
    return out


def write(path, solids, streets=None):
    """streets: rows of FACE."""
    out = [b"SOLIDS02", struct.pack("<I", len(solids))]
    for plan, slopes, low, share, away in solids:
        out.append(struct.pack("<2H3f", len(plan), len(slopes), low, share, away))
        out += [np.asarray(x, "<f4").tobytes() for x in (plan, slopes)]
    streets = np.zeros(0, FACE) if streets is None else streets
    out += [struct.pack("<I", len(streets)), streets.tobytes()]
    path.write_bytes(b"".join(out))


def read(path):
    data, at, out = path.read_bytes(), 12, []
    for _ in range(struct.unpack_from("<I", data, 8)[0]):
        corners, slopes, low, share, away = struct.unpack_from("<2H3f", data, at)
        plan = np.frombuffer(data, "<f4", 2 * corners, at + 16).reshape(-1, 2)
        at += 16 + plan.nbytes
        roof = np.frombuffer(data, "<f4", 3 * slopes, at).reshape(-1, 3)
        at += roof.nbytes
        out.append((plan, roof, low, share, away))
    return out, np.frombuffer(data, FACE, offset=at + 4)


def piece(found, places=(), middle=(-10990, -10400), reach=230):
    """The old town of Cedeira, and what there is round other places."""
    parts, streets = found
    corners = streets["at"][:, :2]
    near = (np.abs(corners - middle) < reach).all(1)
    keep = [bool((np.abs(s[0] - middle).max(1) < reach).any()) for s in parts]
    low = np.array([s[0].min(0) for s in parts]).reshape(-1, 2)
    high = np.array([s[0].max(0) for s in parts]).reshape(-1, 2)
    for place in places:
        near |= (np.abs(corners - place) < 5).all(1)
        keep |= ((low < place + 3) & (high > place - 3)).all(1)
    return [s for s, k in zip(parts, keep, strict=True) if k], streets[near]


if __name__ == "__main__":
    data = Path(sys.argv[2])
    places = np.loadtxt(data / "streets.txt")[:, :2]
    parts, streets = piece(read(Path(sys.argv[1])), places)
    write(data / "solids.bin", parts + others(), streets)
