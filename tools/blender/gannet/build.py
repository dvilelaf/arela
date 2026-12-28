"""Builds a bird (the gannet, or that of bird.py) from nothing: textures, mesh, skeleton, actions and FBX files.

Run it through tools/blender/gannet/build.sh. Writes assets/<bird>/ and a .blend for the renders.

For Unreal: SK_<Bird>.fbx is the mesh and skeleton, each A_<Bird>_<action>.fbx one animation on it.
Import the normals (do not recompute them: they hide the steps between feather rows) and make the
material two-sided. T_<Bird>_N has green down, as Unreal expects; N and R are linear, not sRGB.
"""

import os
import sys

import bpy
import numpy as np
from mathutils import Matrix, Quaternion

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

from bird import BIRD, BLEND, NAME, OUT

# isort: split

import fish
import masks
import model
import rig
import textures
from model import SHIFT


def save_png(name, rgb):
    h, w = rgb.shape[:2]
    img = bpy.data.images.new(name, w, h, alpha=False)
    if not name.endswith("_BC"):
        img.colorspace_settings.name = "Non-Color"
    px = np.ones((h, w, 4), np.float32)
    px[..., :3] = np.clip(rgb, 0, 1)
    img.pixels.foreach_set(px.ravel())
    img.filepath_raw = os.path.join(OUT, name + ".png")
    img.file_format = "PNG"
    img.save()
    return img


def make_textures():
    at = textures.paint()
    normal = at.normal()
    normal[..., 1] = 1 - normal[..., 1]  # Unreal reads normal maps with green down
    return (
        save_png(f"T_{NAME}_BC", at.color),
        save_png(f"T_{NAME}_N", normal),
        save_png(f"T_{NAME}_R", np.repeat(at.rough[..., None], 3, 2)),
    )


def make_material(images):
    mat = bpy.data.materials.new(f"M_{NAME}")
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
    bc, nm, ro = (nt.nodes.new("ShaderNodeTexImage") for _ in range(3))
    bc.image, nm.image, ro.image = images
    nt.links.new(bc.outputs["Color"], bsdf.inputs["Base Color"])
    nt.links.new(ro.outputs["Color"], bsdf.inputs["Roughness"])
    flip = nt.nodes.new("ShaderNodeRGBCurve")
    flip.mapping.curves[1].points[0].location = (0, 1)
    flip.mapping.curves[1].points[1].location = (1, 0)
    nmap = nt.nodes.new("ShaderNodeNormalMap")
    nt.links.new(nm.outputs["Color"], flip.inputs["Color"])
    nt.links.new(flip.outputs["Color"], nmap.inputs["Color"])
    nt.links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])
    bsdf.inputs["Specular IOR Level"].default_value = 0.35
    return mat


def make_mesh():
    v, uv, f, w, soft = model.gannet()
    me = bpy.data.meshes.new(f"SK_{NAME}")
    me.from_pydata(v.tolist(), [], f.tolist())
    layer = me.uv_layers.new(name="UVMap")
    idx = np.empty(len(me.loops), np.int32)
    me.loops.foreach_get("vertex_index", idx)
    layer.data.foreach_set("uv", uv[idx].ravel().astype(np.float32))
    me.shade_smooth()
    own = np.empty(len(v) * 3)
    me.vertex_normals.foreach_get("vector", own)
    own = own.reshape(-1, 3) + soft
    me.normals_split_custom_set_from_vertices(
        (own / np.linalg.norm(own, axis=1, keepdims=True)).tolist()
    )
    if BIRD != "gannet":  # the material of Nor has them as formulas
        colour = me.color_attributes.new("Masks", "FLOAT_COLOR", "POINT")
        colour.data.foreach_set("color", masks.of(v, w).astype(np.float32).ravel())
    ob = bpy.data.objects.new(f"SK_{NAME}", me)
    bpy.context.collection.objects.link(ob)
    for i, n in enumerate(rig.NAMES):
        g = ob.vertex_groups.new(name=n)
        for k in np.nonzero(w[:, i])[0]:
            g.add([int(k)], float(w[k, i]), "REPLACE")
    print(NAME, "triangles:", sum(len(p.vertices) - 2 for p in me.polygons))
    return ob


def make_rig():
    # an armature object called "Armature" is dropped by Unreal, so "root" is the root bone
    arm = bpy.data.objects.new("Armature", bpy.data.armatures.new("Armature"))
    bpy.context.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode="EDIT")
    for n, (parent, head, end) in rig.BONES.items():
        b = arm.data.edit_bones.new(n)
        b.head, b.tail = np.array(head) - SHIFT, np.array(end) - SHIFT
        b.parent = arm.data.edit_bones[parent] if parent else None
    bpy.ops.object.mode_set(mode="OBJECT")
    for pb in arm.pose.bones:
        pb.rotation_mode = "QUATERNION"
    return arm


def set_pose(arm, turns, off, closed, before=None):
    """Puts the bones in a pose of rig.py, with either the open or the closed wing shown."""
    turned = {}
    for n, (parent, _, _) in rig.BONES.items():
        rest = arm.data.bones[n].matrix_local.to_3x3()
        rel = turns[parent].T @ turns[n] if parent else turns[n]
        q = (rest.inverted() @ Matrix(rel.tolist()) @ rest).to_quaternion()
        if before and before[n].dot(q) < 0:
            q = Quaternion([-c for c in q])
        turned[n] = q
        pb = arm.pose.bones[n]
        pb.rotation_quaternion = q
        if n.startswith(("closed", "shoulder")):
            pb.scale = [1.0 if n.startswith("closed") == closed else 1e-3] * 3
        if n == "body":
            pb.location = rest.inverted() @ Matrix.Translation(off).translation
    return turned


def make_actions(arm):
    arm.animation_data_create()
    for name, (frames, fn) in rig.ACTIONS.items():
        act = bpy.data.actions.new(name)
        act.use_fake_user = True
        arm.animation_data.action = act
        last = None
        for f in range(frames + 1):
            last = set_pose(arm, *fn(f % frames, frames), closed=True, before=last)
            for n in rig.BONES:
                pb = arm.pose.bones[n]
                pb.keyframe_insert("rotation_quaternion", frame=f, group=n)
                if n.startswith(("closed", "shoulder")):
                    pb.keyframe_insert("scale", frame=f, group=n)
                if n == "body":
                    pb.keyframe_insert("location", frame=f, group=n)
        act.use_frame_range = True
        act.frame_start, act.frame_end = 0, frames
        act.use_cyclic = True


def export(arm, ob):
    sc = bpy.context.scene
    opts = {
        "use_selection": True,
        "global_scale": 1.0,
        "apply_unit_scale": True,
        "apply_scale_options": "FBX_SCALE_NONE",
        "axis_forward": "-Z",
        "axis_up": "Y",
        "add_leaf_bones": False,
        "primary_bone_axis": "Y",
        "secondary_bone_axis": "X",
        "mesh_smooth_type": "FACE",
        "colors_type": "LINEAR",
        "path_mode": "STRIP",
        "bake_anim_use_nla_strips": False,
        "bake_anim_use_all_actions": False,
        "bake_anim_simplify_factor": 0.0,
        "bake_anim_force_startend_keying": True,
    }
    arm.animation_data.action = None
    for pb in arm.pose.bones:
        pb.matrix_basis = Matrix()
    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    ob.select_set(True)
    bpy.ops.export_scene.fbx(
        filepath=os.path.join(OUT, f"SK_{NAME}.fbx"),
        bake_anim=False,
        object_types={"ARMATURE", "MESH"},
        **opts,
    )
    ob.select_set(False)
    for name, (frames, _) in rig.ACTIONS.items():
        arm.animation_data.action = bpy.data.actions[name]
        sc.frame_start, sc.frame_end = 0, frames
        sc.name = name  # the exporter names the take after the scene
        bpy.ops.export_scene.fbx(
            filepath=os.path.join(OUT, f"A_{NAME}_{name}.fbx"),
            bake_anim=True,
            object_types={"ARMATURE"},
            **opts,
        )


def export_still(name, me):
    ob = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(ob)
    bpy.ops.object.select_all(action="DESELECT")
    ob.select_set(True)
    bpy.ops.export_scene.fbx(
        filepath=os.path.join(OUT, name + ".fbx"),
        use_selection=True,
        global_scale=1.0,
        apply_unit_scale=True,
        apply_scale_options="FBX_SCALE_NONE",
        axis_forward="-Z",
        axis_up="Y",
        mesh_smooth_type="FACE",
        path_mode="STRIP",
        bake_anim=False,
        object_types={"MESH"},
    )
    bpy.data.objects.remove(ob)


def keep_stills(arm):
    """The stills as actions of one frame, for the renders."""
    for name, still in rig.STILLS.items():
        act = bpy.data.actions.new(name)
        act.use_fake_user = True
        arm.animation_data.action = act
        set_pose(arm, *still(), closed=False)
        for pb in arm.pose.bones:
            for path in ("rotation_quaternion", "scale", "location"):
                pb.keyframe_insert(path, frame=0, group=pb.name)


def export_stills(arm, ob):
    arm.animation_data.action = None
    for name, still in rig.STILLS.items():
        set_pose(arm, *still(), closed=False)
        bpy.context.view_layer.update()
        seen = ob.evaluated_get(bpy.context.evaluated_depsgraph_get())
        export_still(f"SM_{NAME}_{name}", bpy.data.meshes.new_from_object(seen))
    v, _, f, _, _ = fish.build().arrays(["root"])
    me = bpy.data.meshes.new("SM_Fish")
    me.from_pydata(v.tolist(), [], f.tolist())
    me.uv_layers.new(name="UVMap")
    me.shade_smooth()
    export_still("SM_Fish", me)


def main():
    os.makedirs(OUT, exist_ok=True)
    os.makedirs(os.path.dirname(BLEND), exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.unit_settings.scale_length = (
        0.01  # one Blender unit is one centimetre, as in Unreal
    )
    sc.render.fps = 30
    mat = make_material(make_textures())
    ob = make_mesh()
    ob.data.materials.append(mat)
    arm = make_rig()
    ob.parent = arm
    ob.modifiers.new("Armature", "ARMATURE").object = arm
    make_actions(arm)
    export(arm, ob)
    if BIRD == "gannet":  # the flocks and the fish
        export_stills(arm, ob)
    keep_stills(arm)
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)


main()
