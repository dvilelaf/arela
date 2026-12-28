"""Gets the rock ready for Unreal, in derived/limo_ready: finish.py [check]

- The tiles of limo_mesh without their rows of teeth, with their large flat triangles cut and
  rounded, and a skirt behind every border: far away, or while it loads, Nanite simplifies each tile
  on its own. The ground moves some 0.3 m, up to 1.5 m at a tooth.
- A tuft of grass, and in tufts.f32 where each one goes: rows of east, north, up (local metres),
  turn, size, and the lean of the ground to the east and to the north.
- Every texture set packed in one picture: light, height and the two slopes of the normal.

check: exit 0 if everything is up to date."""

import hashlib
import json
import sys
from pathlib import Path

import glb
import numpy as np
import relief
from PIL import Image
from scipy import ndimage

SOURCE = relief.DERIVED / "limo_mesh"
TEXTURES = relief.DERIVED / "textures"
OUT = relief.DERIVED / "limo_ready"
SETS = ("rock_dark", "rock_ochre", "scree", "heath", "scrub", "sand_wet")
SKIRT = 3.0  # metres


def weld(position):
    """The vertices without repeats: their first appearance, and which one each vertex is."""
    keys = np.ascontiguousarray(np.round(position * 1024).astype("<i8"))
    keys = keys.view([("", "<i8")] * 3).ravel()
    _, first, same = np.unique(keys, return_index=True, return_inverse=True)
    return first, same.ravel()


def edges(triangles, count):
    """Every edge once (lower vertex first), and which one is each side of each triangle."""
    sides = np.sort(triangles[:, [[0, 1], [1, 2], [2, 0]]].reshape(-1, 2), 1)
    key, index = np.unique(sides[:, 0] * count + sides[:, 1], return_inverse=True)
    return np.stack([key // count, key % count], 1), index.reshape(-1, 3)


def normals(position, triangles):
    a, b, c = (position[triangles[:, i]] for i in range(3))
    faces = np.cross(b - a, c - a)
    total = np.stack(
        [
            np.bincount(triangles.ravel(), np.repeat(faces[:, axis], 3), len(position))
            for axis in range(3)
        ],
        1,
    )
    return total / np.maximum(np.linalg.norm(total, axis=1, keepdims=True), 1e-12)


def calm(position, triangles, rock, rounds=6, sharpest=(0.22, 0.45)):
    """Pulls the vertices that stand out like a tooth towards their neighbours: not at all under the
    first limit of sharpness, most of the way over the second. The outer border stays."""
    pairs, index = edges(triangles, len(position))
    fixed = np.zeros(len(position), bool)
    fixed[pairs[np.bincount(index.ravel()) == 1]] = True
    a, b = pairs.T
    count = np.bincount(pairs.ravel(), minlength=len(position))
    position = position.copy()
    for _ in range(rounds):
        side = np.linalg.norm(position[a] - position[b], axis=1)
        length = np.bincount(a, side, len(position)) + np.bincount(
            b, side, len(position)
        )
        pull = np.stack(
            [
                np.bincount(a, position[b, axis], len(position))
                + np.bincount(b, position[a, axis], len(position))
                for axis in range(3)
            ],
            1,
        )
        pull = pull / count[:, None] - position
        sharp = np.linalg.norm(pull, axis=1) / (length / count)
        share = 0.6 * relief.smoothstep(*sharpest, sharp) * rock
        share[fixed] = 0
        position += pull * share[:, None]
    return position


def unfold(position, triangles, rounds=12):
    """Opens the triangles that are folded over their neighbours, wherever they are. Seen from
    behind they are not drawn, but they throw a shadow."""
    pairs, index = edges(triangles, len(position))
    fixed = np.zeros(len(position), bool)
    fixed[pairs[np.bincount(index.ravel()) == 1]] = True
    count = np.bincount(pairs.ravel(), minlength=len(position))
    position = position.copy()
    for _ in range(rounds):
        a, b, c = (position[triangles[:, i]] for i in range(3))
        face = np.cross(b - a, c - a)
        around = normals(position, triangles)[triangles].mean(1)
        length = np.linalg.norm(face, axis=1) * np.linalg.norm(around, axis=1)
        bad = np.unique(triangles[(face * around).sum(1) < 0.4 * length])
        bad = bad[~fixed[bad]]
        if not len(bad):
            break
        touches = np.isin(pairs, bad)
        total = np.zeros_like(position)
        for here, there in ((0, 1), (1, 0)):
            which = pairs[touches[:, here]]
            np.add.at(total, which[:, here], position[which[:, there]])
        position[bad] += 0.7 * (total[bad] / count[bad, None] - position[bad])
    return position


def cut(position, normal, colour, triangles, owner, limit):
    """Cuts every edge longer than the limit at its vertices, once. The new points follow the bend
    of the normals, so that large flat triangles become round."""
    pairs, index = edges(triangles, len(position))
    a, b = pairs.T
    length = np.linalg.norm(position[a] - position[b], axis=1)
    chosen = np.flatnonzero(length > np.minimum(limit[a], limit[b]))
    a, b = a[chosen], b[chosen]
    middle = np.full(len(pairs), -1)
    middle[chosen] = len(position) + np.arange(len(chosen))
    half = (position[b] - position[a]) / 2
    rise = (half * normal[a]).sum(1)[:, None] * normal[a]
    rise -= (half * normal[b]).sum(1)[:, None] * normal[b]
    bend = np.clip(-rise / 2, -0.12 * length[chosen, None], 0.12 * length[chosen, None])
    points = position[a] + half + 0.6 * bend
    mixed = normal[a] + normal[b]
    mixed /= np.maximum(np.linalg.norm(mixed, axis=1, keepdims=True), 1e-9)

    middle = middle[index]
    cuts = (middle >= 0).sum(1)
    out, owners = [triangles[cuts == 0]], [owner[cuts == 0]]
    for n in (1, 2, 3):
        which = np.flatnonzero(cuts == n)
        # From the cut side on, if there is one; from the whole side on, if there are two.
        start = np.argmax((middle[which] >= 0) == (n != 2), 1)
        order = (start[:, None] + np.arange(3)) % 3
        p, q, r = np.take_along_axis(triangles[which], order, 1).T
        pq, qr, rp = np.take_along_axis(middle[which], order, 1).T
        pieces = {
            1: ((p, pq, r), (pq, q, r)),
            2: ((rp, qr, r), (p, q, qr), (p, qr, rp)),
            3: ((p, pq, rp), (pq, q, qr), (rp, qr, r), (pq, qr, rp)),
        }[n]
        for corners in pieces:
            out.append(np.stack(corners, 1))
            owners.append(owner[which])
    return (
        np.concatenate([position, points]),
        np.concatenate([normal, mixed]),
        np.concatenate([colour, (colour[a] + colour[b]) / 2]),
        np.concatenate(out),
        np.concatenate(owners),
    )


def rumple(position, normal, bare):
    """Bumps of 1.5 m and more on bare rock: shorter ones would come out as teeth again."""
    out = position.copy()
    where = np.flatnonzero(bare > 0.05)
    for i in range(0, len(where), 500_000):
        at = where[i : i + 500_000]
        q = position[at] @ relief.FRAME.T
        crest = abs(relief.noise(q, np.array([1.9, 5.0, 3.4]), 200))
        bump = 0.34 * (0.5 - np.minimum(2 * crest, 1))
        bump += 0.13 * relief.noise(q, np.array([1.5, 1.9, 1.7]), 201)
        out[at] += normal[at] * (bump * bare[at])[:, None]
    return out


def skirted(position, normal, colour, triangles):
    """The tile with a strip behind its border that goes into the ground."""
    _, index = edges(triangles, len(position))
    side, corner = np.nonzero(np.bincount(index.ravel())[index] == 1)
    a, b = triangles[side, corner], triangles[side, (corner + 1) % 3]
    top, place = np.unique(np.concatenate([a, b]), return_inverse=True)
    low_a, low_b = np.split(place + len(position), 2)
    strip = [np.stack([b, a, low_a], 1), np.stack([b, low_a, low_b], 1)]
    return (
        np.concatenate([position, position[top] - SKIRT * normal[top]]),
        np.concatenate([normal, normal[top]]),
        np.concatenate([colour, colour[top]]),
        np.concatenate([triangles, *strip]),
    )


def refine(position, colour, triangles, owner, limits=(1.5, 0.75), turf=(0.1, 0.6)):
    """No teeth, no flat triangles longer than the last limit on bare rock, and bumps. turf: from
    what share of turf on the ground is less bare, and not bare at all."""

    def bare():
        # On land, whatever is not turf. The colours are decoded, turf only a little less so.
        land = relief.smoothstep(-4, -1, position[:, 2])
        return land * (1 - relief.smoothstep(*turf, colour[:, 1]))

    position = unfold(calm(position, triangles, bare()), triangles)
    normal = normals(position, triangles)
    for limit in limits:
        longest = np.where(bare() > 0.3, limit, np.inf)
        position, normal, colour, triangles, owner = cut(
            position, normal, colour, triangles, owner, longest
        )
        # What is left of the edges of the large triangles.
        position = calm(position, triangles, bare(), 2, (0.02, 0.2))
        normal = normals(position, triangles)
    position = unfold(rumple(position, normal, bare()), triangles)
    normal = normals(position, triangles)
    return position, normal, colour, triangles, owner


def finish(tiles):
    """tiles: list of (position, linear colour, triangles) in local metres. Returns the same with
    normals: (position, normal, colour, triangles)."""
    starts = np.cumsum([0] + [len(t[0]) for t in tiles])
    position = np.concatenate([t[0] for t in tiles])
    colour = np.concatenate([t[1] for t in tiles]).astype("f4")
    triangles = np.concatenate(
        [t[2].astype("i8") + s for t, s in zip(tiles, starts[:-1], strict=True)]
    )
    owner = np.repeat(np.arange(len(tiles)), [len(t[2]) for t in tiles])
    first, same = weld(position)
    position, colour, triangles = position[first], colour[first], same[triangles]

    position, normal, colour, triangles, owner = refine(
        position, colour, triangles, owner
    )
    for tile in range(len(tiles)):
        used, own = np.unique(triangles[owner == tile], return_inverse=True)
        yield skirted(position[used], normal[used], colour[used], own.reshape(-1, 3))


def tuft():
    """Some blades of grass, 0.4 m tall, as a tile. The alpha of the colour is the height."""
    random = np.random.default_rng(5)
    count, levels = 64, np.array([0, 0.45, 0.8, 1])
    angle, turn, lean = random.random((3, count)) * 2 * np.pi
    root = (
        0.6 * np.sqrt(random.random(count)) * np.array([np.cos(angle), np.sin(angle)])
    )
    tall = 0.4 * (1.1 - 0.8 * np.hypot(*root)) * random.uniform(0.6, 1.1, count)
    width = 0.02 * np.array([1, 0.9, 0.6, 0.0])
    points = []
    for level, half in zip(levels, width, strict=True):
        out = root + 0.5 * tall * level**2 * np.array([np.cos(lean), np.sin(lean)])
        for side in (-half, half):
            at = out + side * np.array([np.cos(turn), np.sin(turn)])
            points.append(np.column_stack([*at, tall * level - 0.05]))
    position = np.stack(points, 1)
    strip = np.array([[0, 1, 3], [0, 3, 2], [2, 3, 5], [2, 5, 4], [4, 5, 7]])
    triangles = (strip + 8 * np.arange(count)[:, None, None]).reshape(-1, 3)
    position = position.reshape(-1, 3)
    colour = np.zeros((len(position), 4))
    colour[:, 1] = 255
    colour[:, 3] = 255 * np.tile(np.repeat(levels, 2), count)
    return {
        "position": position,
        "normal": normals(position, triangles),
        "colour": colour,
        "triangles": triangles,
    }


def near_cliff(height):
    """Raster: 1 at less than 60 m from steep ground, 0 from 140 m on."""
    slope = np.hypot(*np.gradient(ndimage.gaussian_filter(height, 3)))
    return 1 - relief.smoothstep(60, 140, ndimage.distance_transform_edt(slope < 1))


def tufts(position, normal, colour, triangles, near, meta, random):
    """Places for the tufts on the turf of a tile, up to 0.7 in every square metre."""
    corners = position[triangles]
    middle = corners.mean(1)
    area = np.linalg.norm(
        np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]), axis=1
    )
    row = np.clip(meta["north0_m"] - middle[:, 1], 0, near.shape[0] - 1).astype(int)
    column = np.clip(middle[:, 0] - meta["east0_m"], 0, near.shape[1] - 1).astype(int)
    grows = (colour[triangles, 1].min(1) > 0.5) & (normal[triangles, 2].min(1) > 0.6)
    many = random.poisson(
        0.35 * area * near[row, column] * (grows & (middle[:, 2] > 14))
    )
    which = np.repeat(np.arange(len(triangles)), many)
    share = random.dirichlet((1, 1, 1), len(which))
    lean = normal[triangles[which]].mean(1)
    return np.column_stack(
        [
            (corners[which] * share[..., None]).sum(1),
            random.random(len(which)) * 2 * np.pi,
            random.uniform(0.6, 1.5, len(which)),
            lean[:, :2],
        ]
    ).astype("<f4")


def encoded(linear):
    """The opposite of what glb.write does to a mask, so that it writes back the same colours."""
    curve = np.where(
        linear <= 0.0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - 0.055
    )
    return np.column_stack([curve[:, :3], linear[:, 3]]) * 255


def pack(name):
    """R light (square root of brightness over 4 times its mean), G height (over twice its mean),
    B and A the slopes of the normal, as in the file."""

    def read(label):
        return np.asarray(Image.open(TEXTURES / name / f"{label}.jpg"), "f4") / 255

    light = read("colour")[..., :3] ** 2.2 @ np.array([0.21, 0.72, 0.07], "f4")
    light *= read("ao_rough_metal")[..., 0]
    height = read("height")
    height = height if height.ndim == 2 else height[..., 0]
    normal = read("normal_dx")
    out = [
        np.sqrt(light / light.mean() / 4),
        height / height.mean() / 2,
        normal[..., 0],
        normal[..., 1],
    ]
    out = np.clip(np.stack(out, -1), 0, 1)
    return Image.fromarray(np.round(out * 255).astype("u1"), "RGBA")


def fingerprint():
    """Changes when any source or this file does."""
    here = Path(__file__).parent
    paths = [here / "finish.py", here / "glb.py", here / "relief.py"]
    paths += sorted(SOURCE.glob("*.glb"))
    paths += [TEXTURES / name / "colour.jpg" for name in SETS]
    code = [hashlib.sha256(p.read_bytes()).hexdigest() for p in paths]
    return hashlib.sha256("".join(code).encode()).hexdigest()


def main():
    made = OUT / "made.txt"
    now = fingerprint()
    if made.exists() and made.read_text() == now:
        return
    if sys.argv[1:] == ["check"]:
        sys.exit(1)
    OUT.mkdir(parents=True, exist_ok=True)
    made.unlink(missing_ok=True)
    for name in SETS:
        pack(name).save(OUT / f"T_{name}.png", compress_level=1)
    index = json.loads((SOURCE / "tiles.json").read_text())
    tiles = []
    for tile in index:
        position, _, colour, triangles = glb.read(
            SOURCE / tile["file"], tile["origin_local_m"]
        )
        tiles.append((position, colour, triangles))
    glb.write(OUT / "tuft.glb", tuft(), (0, 0, 0))
    height, meta = relief.read_raster(relief.DERIVED / "limo_1m_detail.f32")
    near, random, places = near_cliff(height), np.random.default_rng(1), []
    total = 0
    for tile, (position, normal, colour, triangles) in zip(
        index, finish(tiles), strict=True
    ):
        parts = {"position": position, "normal": normal, "triangles": triangles}
        parts["colour"] = encoded(colour)
        glb.write(OUT / tile["file"], parts, tile["origin_local_m"])
        total += len(triangles)
        places.append(tufts(position, normal, colour, triangles, near, meta, random))
    places = np.concatenate(places)
    places.tofile(OUT / "tufts.f32")
    print(len(places), "tufts;", total, "triangles in", len(index), "tiles")
    made.write_text(now)


if __name__ == "__main__":
    main()
