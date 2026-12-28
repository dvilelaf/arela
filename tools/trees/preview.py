"""Looks at the trees in Blender: sheet | levels | hill <scene.npz> [view ...] | breeze

Run by tools/trees/run. The light is that of a clear afternoon, some 20 degrees high."""

import json
import struct
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector

CACHE = Path.home() / ".cache/arela"
TREES = CACHE / "derived/strip/forest"
SHOTS = CACHE / "shots/arboles"
KINDS = ("gum", "pine", "oak", "scrub")
TO_SUN = Vector((-0.78, -0.42, 0.36))  # from the west-south-west


def read(path):
    raw = path.read_bytes()
    size = struct.unpack("<I", raw[12:16])[0]
    document, start = json.loads(raw[20 : 20 + size]), 28 + size
    out = []
    for accessor, view in zip(
        document["accessors"], document["bufferViews"], strict=True
    ):
        kind = {5126: "<f4", 5123: "<u2", 5125: "<u4"}[accessor["componentType"]]
        at = start + view["byteOffset"]
        data = np.frombuffer(raw[at : at + view["byteLength"]], kind)
        out.append(data.reshape(accessor["count"], -1))
    position, normal, colour, uv0, uv1, triangles = out
    colour = colour / 65535
    curve = 1.055 * np.maximum(colour, 1e-9) ** (1 / 2.4) - 0.055
    seen = np.where(colour <= 0.0031308, colour * 12.92, curve)
    colour = np.column_stack([seen[:, :3] ** 2, colour[:, 3]])
    turned = [2, 0, 1]
    triangles = triangles.reshape(-1, 3)
    return position[:, turned], normal[:, turned], colour, uv0, uv1, triangles


def mesh_of(name, position, triangles, attributes, material, normal=None):
    mesh = bpy.data.meshes.new(name)
    mesh.vertices.add(len(position))
    mesh.vertices.foreach_set("co", np.ascontiguousarray(position, "f4").ravel())
    mesh.loops.add(triangles.size)
    corners = np.ascontiguousarray(triangles, "i4").ravel()
    mesh.loops.foreach_set("vertex_index", corners)
    mesh.polygons.add(len(triangles))
    starts = np.arange(len(triangles), dtype="i4") * 3
    mesh.polygons.foreach_set("loop_start", starts)
    fields = {"FLOAT_VECTOR": "vector", "FLOAT_COLOR": "color"}
    for key, (kind, data) in attributes.items():
        layer = mesh.attributes.new(key, kind, "POINT")
        layer.data.foreach_set(fields[kind], np.ascontiguousarray(data, "f4").ravel())
    mesh.update(calc_edges=True)
    if normal is not None:
        mesh.normals_split_custom_set_from_vertices(normal.tolist())
    mesh.materials.append(material)
    return mesh


def tree_mesh(name, material):
    position, normal, colour, _, _, triangles = read(TREES / f"{name}.glb")
    extra = {"c": ("FLOAT_COLOR", colour)}
    return mesh_of(name, position, triangles, extra, material, normal)


class Nodes:
    def __init__(self, tree):
        self.tree = tree

    def __call__(self, kind, inputs=(), **settings):
        node = self.tree.nodes.new(kind)
        for key, value in settings.items():
            setattr(node, key, value)
        for key, value in dict(inputs).items():
            if isinstance(value, bpy.types.NodeSocket):
                self.tree.links.new(value, node.inputs[key])
            else:
                node.inputs[key].default_value = value
        return node

    def times(self, a, b):
        node = self("ShaderNodeVectorMath", operation="MULTIPLY")
        for i, value in enumerate((a, b)):
            if isinstance(value, bpy.types.NodeSocket):
                self.tree.links.new(value, node.inputs[i])
            else:
                node.inputs[i].default_value = value
        return node.outputs[0]


def leaf_material():
    """Two-sided foliage as Unreal has it: the light on a leaf, and what comes through it."""
    material = bpy.data.materials.new("tree")
    material.use_nodes = True
    n = Nodes(material.node_tree)
    n.tree.nodes.clear()
    colour = n("ShaderNodeAttribute", attribute_name="c")
    tint = n("ShaderNodeAttribute", attribute_name="tint", attribute_type="INSTANCER")
    # The normal of the crown on both sides of a leaf: Blender turns it over on the back.
    seen = n("ShaderNodeNewGeometry")
    side = n(
        "ShaderNodeMath",
        {0: seen.outputs["Backfacing"], 1: -2.0, 2: 1.0},
        operation="MULTIPLY_ADD",
    )
    turned = n.times(seen.outputs["Normal"], side.outputs[0])
    mixed = n.times(colour.outputs["Color"], tint.outputs["Vector"])
    face = n("ShaderNodeBsdfDiffuse", {"Color": mixed, "Normal": turned})
    back = n.times(mixed, (0.80, 0.95, 0.42))
    behind = n.times(turned, (-1, -1, -1))
    through = n("ShaderNodeBsdfDiffuse", {"Color": back, "Normal": behind})
    both = n("ShaderNodeAddShader", {0: face.outputs[0], 1: through.outputs[0]})
    pick = n(
        "ShaderNodeMixShader",
        {0: colour.outputs["Alpha"], 1: face.outputs[0], 2: both.outputs[0]},
    )
    n("ShaderNodeOutputMaterial", {"Surface": pick.outputs[0]})
    return material


def ground_material():
    material = bpy.data.materials.new("ground")
    material.use_nodes = True
    n = Nodes(material.node_tree)
    colour = n("ShaderNodeAttribute", attribute_name="c")
    surface = n.tree.nodes["Principled BSDF"]
    surface.inputs["Roughness"].default_value = 1
    surface.inputs["Specular IOR Level"].default_value = 0.1
    n.tree.links.new(colour.outputs["Color"], surface.inputs["Base Color"])
    return material


def planted(name, mesh, rows):
    """An object that draws the mesh at every row: east, north, up, turn, size, red, green, blue."""
    source = bpy.data.objects.new(f"{name}_model", mesh)
    points = bpy.data.meshes.new(f"{name}_places")
    points.vertices.add(len(rows))
    points.vertices.foreach_set("co", np.ascontiguousarray(rows[:, :3], "f4").ravel())
    spin = np.zeros((len(rows), 3), "f4")
    spin[:, 2] = -rows[:, 3]  # Unreal turns clockwise
    for key, data in (("spin", spin), ("tint", rows[:, 5:8])):
        layer = points.attributes.new(key, "FLOAT_VECTOR", "POINT")
        layer.data.foreach_set("vector", np.ascontiguousarray(data, "f4").ravel())
    layer = points.attributes.new("size", "FLOAT", "POINT")
    layer.data.foreach_set("value", np.ascontiguousarray(rows[:, 4], "f4"))
    thing = bpy.data.objects.new(name, points)
    bpy.context.scene.collection.objects.link(thing)
    group = bpy.data.node_groups.new(name, "GeometryNodeTree")
    for way in ("INPUT", "OUTPUT"):
        group.interface.new_socket(
            "Geometry", in_out=way, socket_type="NodeSocketGeometry"
        )
    n = Nodes(group)
    begin, end = n("NodeGroupInput"), n("NodeGroupOutput")
    named = "GeometryNodeInputNamedAttribute"
    model = n("GeometryNodeObjectInfo", {"Object": source})
    turn = n(named, {"Name": "spin"}, data_type="FLOAT_VECTOR")
    turn = n("FunctionNodeEulerToRotation", {0: turn.outputs[0]})
    size = n(named, {"Name": "size"}, data_type="FLOAT")
    dots = n("GeometryNodeMeshToPoints", {"Mesh": begin.outputs[0]})
    copies = n(
        "GeometryNodeInstanceOnPoints",
        {
            "Points": dots.outputs[0],
            "Instance": model.outputs["Geometry"],
            "Rotation": turn.outputs[0],
            "Scale": size.outputs[0],
        },
    )
    group.links.new(copies.outputs[0], end.inputs[0])
    thing.modifiers.new("plant", "NODES").node_group = group
    return thing


def stage(width, height):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.eevee.taa_render_samples = 32
    scene.render.resolution_x, scene.render.resolution_y = width, height
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Medium High Contrast"
    scene.view_settings.exposure = 0.1
    scene.world = bpy.data.worlds.new("sky")
    scene.world.use_nodes = True
    n = Nodes(scene.world.node_tree)
    sky = n.tree.nodes["Background"]
    # Blue above, pale at the horizon.
    way = n("ShaderNodeTexCoord")
    parts = n("ShaderNodeSeparateXYZ", {0: way.outputs["Generated"]})
    ramp = n("ShaderNodeValToRGB", {0: parts.outputs[2]})
    low, high = ramp.color_ramp.elements
    low.color, high.color = (0.80, 0.84, 0.86, 1), (0.20, 0.38, 0.72, 1)
    high.position = 0.55
    n.tree.links.new(ramp.outputs[0], sky.inputs[0])
    sky.inputs[1].default_value = 0.85
    sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
    sun.data.energy, sun.data.angle, sun.data.color = 5.0, 0.012, (1, 0.86, 0.66)
    sun.rotation_euler = TO_SUN.to_track_quat("Z", "Y").to_euler()
    scene.collection.objects.link(sun)
    camera = bpy.data.objects.new("eye", bpy.data.cameras.new("eye"))
    camera.data.clip_end = 20000
    scene.collection.objects.link(camera)
    scene.camera = camera
    return scene


def look(eye, target, lens):
    camera = bpy.context.scene.camera
    camera.location, camera.data.lens = eye, lens
    aim = Vector(target) - Vector(eye)
    camera.rotation_euler = aim.to_track_quat("-Z", "Y").to_euler()


def shoot(name):
    SHOTS.mkdir(parents=True, exist_ok=True)
    bpy.context.scene.render.filepath = str(SHOTS / f"{name}.png")
    bpy.ops.render.render(write_still=True)


def floor():
    square = np.array([[-900, -900, 0], [900, -900, 0], [900, 900, 0], [-900, 900, 0]])
    colour = {"c": ("FLOAT_COLOR", np.tile([0.13, 0.15, 0.06, 1], (4, 1)))}
    faces = np.array([[0, 1, 2], [0, 2, 3]])
    mesh = mesh_of("floor", square, faces, colour, ground_material())
    bpy.context.scene.collection.objects.link(bpy.data.objects.new("floor", mesh))


def sheet():
    """Every form of every kind, near."""
    stage(1920, 1800)
    floor()
    leaf = leaf_material()
    for row, kind in enumerate(KINDS):
        for form in range(6):
            north = -row * 26 + (8 if row == 3 else 0)
            place = [(form - 2.5) * 13.5, north, 0, 0, 1, 1, 1, 1]
            name = f"{kind}_{form}_0"
            planted(name, tree_mesh(name, leaf), np.array([place], float))
    look((0, -190, 78), (0, -34, 4), 58)
    shoot("sheet")


def levels():
    """The three levels side by side."""
    stage(1920, 1000)
    floor()
    leaf = leaf_material()
    for i, kind in enumerate(KINDS[:3]):
        for level in range(3):
            name = f"{kind}_1_{level}"
            east = (i * 3 + level - 4) * 14 + (i - 1) * 5
            place = np.array([[east, 0, 0, 0, 1, 1, 1, 1]], float)
            planted(name, tree_mesh(name, leaf), place)
    look((0, -150, 22), (0, 0, 9), 38)
    shoot("levels")


def hill(path, *views):
    """A place of the coast as plant.py cuts it out: its ground, its trees, and eyes over it."""
    scene = stage(1920, 1080)
    data = np.load(path)
    colour = {"c": ("FLOAT_COLOR", data["colour"])}
    earth = mesh_of(
        "ground", data["ground"], data["triangles"], colour, ground_material()
    )
    scene.collection.objects.link(bpy.data.objects.new("ground", earth))
    leaf, trees = leaf_material(), data["trees"]
    for view in views or ("50", "100"):
        eye = data[f"eye_{view}"]
        far = np.linalg.norm(trees[:, :3] - eye, axis=1) * data["jitter"]
        level = np.digitize(far, data["change"])
        # Only what the eye sees and what may throw its shadow there.
        ahead = data[f"target_{view}"][:2] - eye[:2]
        way = trees[:, :2] - eye[:2]
        cosine = way @ ahead / np.linalg.norm(ahead) / np.maximum(far, 1e-3)
        level = np.where((cosine > 0.5) | (far < 60), level, -1)
        made = []
        for key in np.unique((trees[:, 8] * 10 + level)[level >= 0]).astype(int):
            form, near = divmod(int(key), 10)
            name = str(data["names"][form])
            if name.endswith("_0") and form < 24:
                name = f"{name[:-1]}{near}"
            rows = trees[(trees[:, 8] == form) & (level == near)]
            mesh = bpy.data.meshes.get(name) or tree_mesh(name, leaf)
            made.append(planted(f"p_{name}_{view}", mesh, rows))
        look(eye, data[f"target_{view}"], 24)
        shoot(f"{Path(str(path)).stem}_{view}")
        for thing in made:
            bpy.data.objects.remove(thing)


def breeze(speed="11", frames="96"):
    """A wood on a rise with the wind of tree.hlsl, 24 pictures a second, for ffmpeg."""
    import wind

    scene = stage(1280, 720)
    scene.eevee.taa_render_samples = 8
    floor()
    leaf = leaf_material()
    random, trees = np.random.default_rng(8), []
    for i in range(150):
        foot = np.array([random.uniform(-75, 75), random.uniform(0, 120)])
        gum = foot[0] + random.normal(0, 14) < 10
        kind = random.choice(
            4, p=[0.8, 0.1, 0.05, 0.05] if gum else [0.05, 0.7, 0.2, 0.05]
        )
        size, turn = random.uniform(0.7, 1.1), random.uniform(0, 6.3)
        near = 0 if foot[1] < 28 else 1
        name = f"{KINDS[kind]}_{random.integers(4)}_{near}"
        position, normal, colour, uv0, uv1, triangles = read(TREES / f"{name}.glb")
        c, s = np.cos(turn), np.sin(turn)
        spin = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
        position = position @ spin.T * size
        colour = colour.copy()
        colour[:, :3] *= wind.tint(foot)
        extra = {
            "c": ("FLOAT_COLOR", colour),
            "tint": ("FLOAT_VECTOR", np.ones_like(position)),
        }
        mesh = mesh_of(f"{name}_{i}", position, triangles, extra, leaf, normal @ spin.T)
        thing = bpy.data.objects.new(f"{name}_{i}", mesh)
        thing["tint"] = (1.0, 1.0, 1.0)
        thing.location = (*foot, 0)
        scene.collection.objects.link(thing)
        tall = (22, 16, 12, 3.6)[kind] * size
        pale = (0.9, 0.35, 0.5, 0.6)[kind]
        trees.append((mesh, position, colour, foot, tall, uv0, uv1, pale))
    look((0, -62, 24), (0, 40, 9), 30)
    air = float(speed) * np.array([0.94, 0.34])
    scene.render.image_settings.file_format = "JPEG"
    for frame in range(int(frames)):
        t = 20 + frame / 24
        for mesh, position, colour, foot, tall, uv0, uv1, pale in trees:
            moved = position + wind.bend(
                position, foot, tall, uv0, uv1, air, air * t, t
            )
            mesh.vertices.foreach_set("co", moved.astype("f4").ravel())
            lit = colour.copy()
            lit[:, :3] = wind.shimmer(
                *(colour[:, :3], colour[:, 3:], pale, position, foot, uv0[:, :1]),
                *(air, air * t, t),
            )
            mesh.attributes["c"].data.foreach_set("color", lit.astype("f4").ravel())
            mesh.update()
        scene.render.filepath = str(SHOTS / f"breeze/{frame:03}.jpg")
        bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).parent))
    what, *rest = sys.argv[sys.argv.index("--") + 1 :]
    {"sheet": sheet, "levels": levels, "hill": hill, "breeze": breeze}[what](*rest)
