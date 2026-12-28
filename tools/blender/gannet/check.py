"""Checks the exported files in assets/<bird>/ as an importer sees them. Exits with an error if any fails."""

import os
import sys

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

from bird import NAME, OUT

# isort: split

import planform
import rig

failed = []


def check(ok, text):
    print(NAME, "ok  " if ok else "FAIL", text)
    if not ok:
        failed.append(text)


def load(name):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.unit_settings.scale_length = 0.01
    bpy.context.scene.render.fps = 30
    bpy.ops.wm.fbx_import(filepath=os.path.join(OUT, name))
    return next(o for o in bpy.data.objects if o.type == "ARMATURE")


def bones_ok(arm, name):
    check(
        {b.name for b in arm.data.bones} == set(rig.NAMES),
        f"{name}: the {len(rig.NAMES)} bones and no other",
    )


def check_mesh():
    arm = load(f"SK_{NAME}.fbx")
    bones_ok(arm, f"SK_{NAME}")
    ob = next(o for o in bpy.data.objects if o.type == "MESH")
    me = ob.data
    tris = sum(len(p.vertices) - 2 for p in me.polygons)
    check(25_000 <= tris <= 70_000, f"{tris} triangles, 25-70k")
    # the file is in centimetres (UnitScaleFactor 1); this importer always gives metres
    v = np.array([ob.matrix_world @ x.co for x in me.vertices]) * 100
    lo, hi = v.min(0), v.max(0)
    check(
        abs(hi[1] - lo[1] - planform.SPAN) < 0.025 * planform.SPAN,
        f"span {hi[1] - lo[1]:.1f} cm",
    )
    check(
        abs(hi[0] - lo[0] - planform.LENGTH) < 0.025 * planform.LENGTH,
        f"length {hi[0] - lo[0]:.1f} cm",
    )
    root = arm.matrix_world @ arm.data.bones["root"].head_local
    check(root.length < 0.01, "root at the origin")
    head = arm.matrix_world @ arm.data.bones["head"].head_local * 100
    left = arm.matrix_world @ arm.data.bones["wrist_l"].head_local * 100
    check(head.x > 0.2 * planform.LENGTH and abs(head.y) < 0.1, "faces +X")
    check(left.y > 0.11 * planform.SPAN, "_l is the left side")
    sums = np.array([sum(g.weight for g in x.groups) for x in me.vertices])
    check(
        sums.min() > 0.99 and sums.max() < 1.01,
        f"every vertex weighted, sums {sums.min():.3f}-{sums.max():.3f}",
    )
    check(
        max(sum(g.weight > 0 for g in x.groups) for x in me.vertices) <= 4,
        "at most 4 bones per vertex",
    )
    uv = np.array([d.uv for d in me.uv_layers[0].data])
    check(
        len(me.uv_layers) == 1 and uv.min() >= 0 and uv.max() <= 1,
        "one UV map inside 0-1",
    )
    check(len(me.materials) == 1, "one material")


def check_action(name, frames):
    path = f"A_{NAME}_{name}.fbx"
    arm = load(path)
    bones_ok(arm, path)
    check(len(bpy.data.actions) == 1, f"{path}: one take")
    act = bpy.data.actions[0]
    check(name in act.name.split("|"), f"{path}: take is called {act.name}")
    n = act.frame_range[1] - act.frame_range[0]
    check(n == frames, f"{path}: {n:.0f} frames")
    sc = bpy.context.scene
    poses, scale = [], 0
    for f in range(int(act.frame_range[0]), int(act.frame_range[1]) + 1):
        sc.frame_set(f)
        poses.append(np.array([pb.matrix for pb in arm.pose.bones]))
        scale = max(
            scale,
            max(
                abs(s - 1)
                for pb in arm.pose.bones
                if not pb.name.startswith(
                    ("closed", "shoulder")
                )  # these show or hide a wing
                for s in pb.matrix_basis.to_scale()
            ),
        )
    check(scale < 1e-3, f"{path}: no scale on any bone")
    check(
        np.abs(poses[0] - poses[-1]).max() < 0.02,
        f"{path}: last frame equals the first",
    )


def main():
    for t in ("BC", "N", "R"):
        img = bpy.data.images.load(os.path.join(OUT, f"T_{NAME}_{t}.png"))
        check(max(img.size) <= 2048, f"T_{NAME}_{t} is {img.size[0]} x {img.size[1]}")
    check_mesh()
    for name, (frames, _) in rig.ACTIONS.items():
        check_action(name, frames)
    print(NAME, f"{len(failed)} checks failed" if failed else "all checks passed")
    sys.exit(1 if failed else 0)


main()
