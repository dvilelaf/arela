"""The ground under the feet of the bird, read from the tiles that are drawn: footing.py

Writes footing.u16 beside heights.f32: 513 x 513 heights for every tile of tiles.json, 1 m apart,
rows from north to south, in steps of 2 cm over -100 m. It is the surface itself where a bird can
stand; on steeper rock it stays within SLACK of the highest point around, so that nobody flies into
the wall. The same for O Limo, as limo_1m_footing.f32. Run it again when the tiles have changed: the
game ignores a footing that is older than they are.
"""

import json
import os
import shutil
import struct
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from scipy import ndimage

# ARELA_DERIVED: another folder, to try new data without touching what the game uses.
DERIVED = Path(os.environ.get("ARELA_DERIVED") or Path.home() / ".cache/arela/derived")
TILES = DERIVED / "strip/tiles"
LIMO, LIMO_SIDE = 2000, 250  # m, the square and its tiles
SIDE, FINE = 512, 2  # m; samples in a metre
SLACK = 1.0  # m
BOTTOM = -100.0  # m
KINDS = {5126: "<f4", 5125: "<u4", 5123: "<u2"}


def mesh(path):
    """Triangles of a tile, n x 3 x 3: metres to the east and north of its corner, and height."""
    raw = path.read_bytes()
    size = struct.unpack("<I", raw[12:16])[0]
    head, body = json.loads(raw[20 : 20 + size]), raw[28 + size :]

    def read(index, width):
        a = head["accessors"][index]
        view = head["bufferViews"][a["bufferView"]]
        start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        kind = KINDS[a["componentType"]]
        return np.frombuffer(body, kind, a["count"] * width, start).reshape(-1, width)

    found = []
    for part in (p for m in head["meshes"] for p in m["primitives"]):
        at = read(part["attributes"]["POSITION"], 3)[:, [2, 0, 1]].astype("f8")
        found.append(at[read(part["indices"], 1).reshape(-1, 3)])
    return np.concatenate(found)


def surface(corners, side=SIDE, fine=FINE):
    """The highest point of the triangles over each sample; -inf where there is none."""
    top = np.full((side * fine + 1,) * 2, -np.inf)
    plan = corners[..., :2] * fine
    low = np.ceil(plan.min(1) - 1e-6).astype(int)
    reach = np.floor(plan.max(1) + 1e-6).astype(int) - low
    a, b, c = plan[:, 0], plan[:, 1] - plan[:, 0], plan[:, 2] - plan[:, 0]
    area = b[:, 0] * c[:, 1] - b[:, 1] * c[:, 0]
    good = (np.abs(area) > 1e-9) & (reach >= 0).all(1)
    for i in range(reach[good, 0].max(initial=-1) + 1):
        for j in range(reach[good, 1].max(initial=-1) + 1):
            k = np.flatnonzero(good & (reach[:, 0] >= i) & (reach[:, 1] >= j))
            if not len(k):
                continue
            at = low[k] + (i, j)
            d = at - a[k]
            u = (d[:, 0] * c[k, 1] - d[:, 1] * c[k, 0]) / area[k]
            v = (b[k, 0] * d[:, 1] - b[k, 1] * d[:, 0]) / area[k]
            inside = (u > -1e-6) & (v > -1e-6) & (u + v < 1 + 1e-6)
            inside &= ((at >= 0) & (at <= side * fine)).all(1)
            z = corners[k, :, 2]
            z = z[:, 0] + u * (z[:, 1] - z[:, 0]) + v * (z[:, 2] - z[:, 0])
            np.maximum.at(top, (at[inside, 1], at[inside, 0]), z[inside])
    return top


def footing(top, fine=FINE):
    """1 m apart: the surface, but never more than SLACK below the highest point within 1 m."""
    highest = ndimage.maximum_filter(top, 2 * fine + 1, mode="nearest")
    return np.maximum(top, highest - SLACK)


def work(task):
    name, plain = task
    ground = footing(surface(mesh(TILES / name)))[::-FINE, ::FINE]
    plain = ndimage.zoom(plain, (SIDE + 1) / len(plain), order=1)
    ground = np.where(np.isfinite(ground), ground, plain)
    return np.clip(np.round((ground - BOTTOM) * 50), 0, 65535).astype("<u2").tobytes()


def limo():
    top = np.full((LIMO * FINE + 1,) * 2, -np.inf)
    for path in (DERIVED / "limo_ready").glob("limo_*.glb"):
        column, row = (int(n) * LIMO_SIDE * FINE for n in path.stem.split("_")[1:3])
        place = np.s_[row:, column:]
        tile = surface(mesh(path), LIMO_SIDE)
        part = top[place][: len(tile), : len(tile)]
        np.maximum(part, tile, out=part)
    ground = footing(top)[1::FINE, 1::FINE][
        ::-1
    ]  # its samples are in the middle of each metre
    plain = np.fromfile(DERIVED / "limo_1m_detail.f32", "<f4").reshape(LIMO, LIMO)
    ground = np.where(np.isfinite(ground), ground, plain).astype("<f4")
    shutil.copy(DERIVED / "limo_1m_detail.json", DERIVED / "limo_1m_footing.json")
    part = DERIVED / "limo_1m_footing.new"
    part.write_bytes(ground.tobytes())
    part.replace(DERIVED / "limo_1m_footing.f32")


def main():
    limo()
    tiles = json.loads((TILES / "tiles.json").read_text())["tiles"]
    plain = np.fromfile(TILES / "heights.f32", "<f4").reshape(len(tiles), 257, 257)
    tasks = zip((t["file"] for t in tiles), plain, strict=True)
    part = TILES / "footing.new"
    with (
        ProcessPoolExecutor(int(os.environ.get("JOBS", "4"))) as pool,
        part.open("wb") as out,
    ):
        for done in pool.map(work, tasks):
            out.write(done)
    part.replace(TILES / "footing.u16")


if __name__ == "__main__":
    main()
