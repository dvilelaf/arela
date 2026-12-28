"""Reads and writes the glTF binary files of the tiles."""

import json
import struct

import numpy as np

# Unreal reads glTF (x, y, z) metres as (x, z, y) centimetres, so x = north, y = up, z = east gives
# UE.X = north, UE.Y = east, UE.Z = up. This only turns our right-handed frame: the winding is kept.

GLTF = [1, 2, 0]


def write(path, tile, origin):
    """origin: east, north, up of the tile in local metres; the vertices are relative to it."""
    # Unreal stores vertex colours encoded as sRGB and its materials read them undecoded: writing
    # the decoded value makes the material see the mask itself. Alpha is left alone by both.
    mask = tile["colour"] / 255
    linear = np.where(mask <= 0.04045, mask / 12.92, ((mask + 0.055) / 1.055) ** 2.4)
    linear[:, 3] = mask[:, 3]
    arrays = [
        ("VEC3", 5126, (tile["position"] - origin)[:, GLTF].astype("<f4")),
        ("VEC3", 5126, tile["normal"][:, GLTF].astype("<f4")),
        ("VEC4", 5123, np.round(linear * 65535).astype("<u2")),
        ("SCALAR", 5125, tile["triangles"].astype("<u4").reshape(-1, 1)),
    ]
    views, accessors, size = [], [], 0
    for kind, component, data in arrays:
        accessors.append(
            {
                "bufferView": len(views),
                "componentType": component,
                "count": len(data),
                "type": kind,
            }
        )
        views.append(
            {
                "buffer": 0,
                "byteOffset": size,
                "byteLength": data.nbytes,
                "target": 34963 if kind == "SCALAR" else 34962,
            }
        )
        size += data.nbytes
    accessors[0]["min"] = arrays[0][2].min(0).tolist()
    accessors[0]["max"] = arrays[0][2].max(0).tolist()
    accessors[2]["normalized"] = True
    attributes = {"POSITION": 0, "NORMAL": 1, "COLOR_0": 2}
    document = {
        "asset": {"version": "2.0", "generator": "arela tools/rock"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": path.name.split(".")[0]}],
        "meshes": [
            {
                "name": path.name.split(".")[0],
                "primitives": [{"attributes": attributes, "indices": 3}],
            }
        ],
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": size}],
    }
    text = json.dumps(document).encode()
    text += b" " * (-len(text) % 4)
    with open(path, "wb") as out:
        out.write(struct.pack("<4sII", b"glTF", 2, 28 + len(text) + size))
        out.write(struct.pack("<I4s", len(text), b"JSON") + text)
        out.write(struct.pack("<I4s", size, b"BIN\0"))
        for _, _, data in arrays:
            out.write(data.tobytes())


def read(path, origin):
    """Position (local metres), normal, colour as in the file (0 to 1) and triangles."""
    raw = path.read_bytes()
    size = struct.unpack("<I", raw[12:16])[0]
    document, start = json.loads(raw[20 : 20 + size]), 28 + size
    out = []
    for accessor, view in zip(
        document["accessors"], document["bufferViews"], strict=True
    ):
        kind = {5126: "<f4", 5123: "<u2", 5125: "<u4"}[accessor["componentType"]]
        begin = start + view["byteOffset"]
        data = np.frombuffer(raw[begin : begin + view["byteLength"]], kind)
        out.append(data.reshape(accessor["count"], -1))
    back = np.argsort(GLTF)
    position = out[0][:, back].astype("f8") + origin
    return position, out[1][:, back], out[2] / 65535, out[3].reshape(-1, 3)
