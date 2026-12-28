"""Blender: landmarks.py -- <in.blend> <out.npz> <most triangles, or 0 for all>

Takes David's models of Cedeira (the 3d-models repository, opened as a copy) to the triangles that
tools/rock/landmarks.py paints and places: for every material, its corners in metres, Z up, and
their normals ("<material>|n"). No texture is taken."""

import sys

import bpy
import numpy as np

source, out, most = sys.argv[sys.argv.index("--") + 1 :]
bpy.ops.wm.open_mainfile(filepath=source, load_ui=False, use_scripts=False)
objects = [
    o for o in bpy.context.scene.objects if o.type == "MESH" and not o.hide_render
]
for o in objects:
    o.data.calc_loop_triangles()
total = sum(len(o.data.loop_triangles) for o in objects)
if 0 < int(most) < total:
    for o in objects:
        o.modifiers.new("less", "DECIMATE").ratio = int(most) / total
graph, parts = bpy.context.evaluated_depsgraph_get(), {}
for o in objects:
    mesh = o.evaluated_get(graph).to_mesh()
    mesh.calc_loop_triangles()
    count = len(mesh.loop_triangles) * 3
    if not count:
        continue
    at = np.empty(len(mesh.vertices) * 3)
    mesh.vertices.foreach_get("co", at)
    vertices, loops = np.empty(count, "i4"), np.empty(count, "i4")
    mesh.loop_triangles.foreach_get("vertices", vertices)
    mesh.loop_triangles.foreach_get("loops", loops)
    turn = np.array(o.matrix_world)
    corners = at.reshape(-1, 3)[vertices] @ turn[:3, :3].T + turn[:3, 3]
    normals = np.array([n.vector for n in mesh.corner_normals])[loops]
    normals = normals @ np.linalg.inv(turn[:3, :3])
    normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)
    slots = [s.material for s in o.material_slots if s.material]
    name = slots[0].name.split(".")[0] if slots else o.name
    parts.setdefault(name, []).append((corners, normals))
found = {}
for name, pieces in parts.items():
    for i, (end, kind) in enumerate((("", "f4"), ("|n", "f2"))):
        rows = np.concatenate([p[i] for p in pieces])
        found[name + end] = rows.reshape(-1, 3, 3).astype(kind)
np.savez_compressed(out, **found)
print(out, {k: len(v) for k, v in found.items() if not k.endswith("|n")})
