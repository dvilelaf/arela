"""Rebuilds the detailed cliff of O Limo: cliff.py textures | mesh [column,row ...]"""

import hashlib
import json
import sys
import time
import urllib.request

import glb
import mesh
import numpy as np
import relief

OUT = relief.DERIVED / "limo_mesh"
TEXTURES = relief.DERIVED / "textures"
# Poly Haven, CC0 (docs/licenses.md): asset and what it is for.
SETS = {
    "dark_rock_02": "rock_dark",
    "rock_wall_02": "rock_ochre",
    "gray_rocks": "scree",
    "grass_ground": "heath",
    "sparse_grass": "scrub",
    "damp_beach_sand_02": "sand_wet",
}
MAPS = {
    "Diffuse": "colour",
    "nor_dx": "normal_dx",
    "arm": "ao_rough_metal",
    "Displacement": "height",
}


def md5(data):
    return hashlib.md5(data, usedforsecurity=False).hexdigest()


def fetch(url):
    request = urllib.request.Request(url, headers={"User-Agent": "texture-fetch/1.0"})
    with urllib.request.urlopen(request, timeout=120) as reply:
        return reply.read()


def textures():
    for asset, name in SETS.items():
        files = json.loads(fetch(f"https://api.polyhaven.com/files/{asset}"))
        folder = TEXTURES / name
        folder.mkdir(parents=True, exist_ok=True)
        for kind, label in MAPS.items():
            source, path = files[kind]["2k"]["jpg"], folder / f"{label}.jpg"
            if path.exists() and md5(path.read_bytes()) == source["md5"]:
                continue
            data = fetch(source["url"])
            if md5(data) != source["md5"]:
                raise SystemExit(f"{source['url']}: wrong checksum")
            path.write_bytes(data)
        print(name)


def wanted(meta):
    """Tiles with land or water within 40 m of it."""
    shore, _ = relief.read_raster(relief.DERIVED / "limo_1m_coastdist.f32")
    n = round(mesh.TILE / meta["cell_m"])
    near = np.flipud(shore < 40)
    rows, cols = (size // n for size in near.shape)
    return [
        (column, row)
        for row in range(rows)
        for column in range(cols)
        if near[row * n : (row + 1) * n, column * n : (column + 1) * n].any()
    ]


def fresh(path):
    """Where to write a file that others may be reading: publish() puts it in its place."""
    return path.with_name(path.name + ".new")


def publish(paths):
    for path in paths:
        fresh(path).replace(path)


def build(only=None):
    """All the tiles, one at a time, their index and the height raster; or just some tiles. The new
    files replace the old ones together, at the end."""
    surface = relief.load()
    meta, start = surface.meta, mesh.corner(surface.meta)
    OUT.mkdir(parents=True, exist_ok=True)
    top, index = np.full((meta["height"], meta["width"]), -np.inf, "f4"), []
    for column, row in only or wanted(meta):
        began = time.time()
        tile = mesh.build(surface, column, row)
        east, north = (start + np.array([column, row]) * mesh.TILE).tolist()
        path = OUT / f"limo_{column}_{row}.glb"
        glb.write(fresh(path), tile, (east, north, 0))
        mesh.raise_heights(top, meta, tile)
        entry = {
            "file": path.name,
            "origin_local_m": [east, north, 0],
            "origin_unreal_cm": [north * 100, east * 100, 0],
            "triangles": len(tile["triangles"]),
            "vertices": len(tile["position"]),
            **mesh.faults(tile),
            "borders": mesh.borders(tile),
        }
        index.append(entry)
        print(json.dumps(entry), f"{time.time() - began:.1f} s", flush=True)
    paths = [OUT / tile["file"] for tile in index]
    if only:
        return publish(paths)
    paths += [relief.DERIVED / f"limo_1m_detail.{kind}" for kind in ("f32", "json")]
    paths.append(OUT / "tiles.json")
    fresh(paths[-1]).write_text(json.dumps(index, indent=1) + "\n")
    top = np.where(
        np.isfinite(top), top, relief.read_raster(relief.DERIVED / "limo_1m.f32")[0]
    )
    top.astype("<f4").tofile(fresh(paths[-3]))
    fresh(paths[-2]).write_text(json.dumps(meta, indent=1) + "\n")
    publish(paths)
    print(sum(t["triangles"] for t in index), "triangles in", len(index), "tiles")


if __name__ == "__main__":
    step, *rest = sys.argv[1:] or ["-h"]
    if step == "textures":
        textures()
    elif step == "mesh":
        build([tuple(map(int, t.split(","))) for t in rest] or None)
    else:
        sys.exit(__doc__)
