"""Renders of the detailed cliff, inside Blender: preview.py -- [view ...] (all of them by default).
Writes <view>_clay.png and <view>_rock.png to ~/.cache/arela/shots/rock/."""

import json
import sys
from pathlib import Path

import numpy as np

sys.path.append(str(Path(__file__).parent))
import glb

CACHE = Path.home() / ".cache/arela"
SHOTS = CACHE / "shots/rock"
# Local east and north of the target, the eye (east, north, metres above the sea; or a distance out
# from the wall), lens in mm, and how far away the tiles are loaded.
VIEWS = {
    "sea": ((800, 480), (180, 700, 45), 28, 900),
    "sea_south": ((560, -250), (-20, 60, 60), 28, 800),
    "wall_north": ((941, 515), 30, 24, 250),
    "wall_west": ((449, -462), 30, 24, 250),
    "buttress": ((767, 231), 50, 24, 300),
    "crags": ((560, -330), 45, 28, 300),
    "shore": ((150, -470), (60, -400, 16), 24, 300),
    "edge": ((900, 640), (1010, 250, 480), 24, 700),
}


def read_height():
    meta = json.loads((CACHE / "derived/limo_1m.json").read_text())
    data = np.fromfile(CACHE / "derived/limo_1m.f32", "<f4")
    data = data.reshape(meta["height"], meta["width"])

    def height(east, north):
        return float(
            data[round(meta["north0_m"] - north), round(east - meta["east0_m"])]
        )

    return height


def look(view, height):
    (east, north), eye, lens, reach = VIEWS[view]
    target = np.array([east, north, height(east, north)])
    if not isinstance(eye, tuple):
        slope = [
            (height(east + 6, north) - height(east - 6, north)) / 12,
            (height(east, north + 6) - height(east, north - 6)) / 12,
        ]
        out = np.array([-slope[0], -slope[1], 1.0])
        out[2] = 0.35 * np.hypot(*slope)  # a bird looks at the wall from slightly above
        eye = target + eye * out / np.linalg.norm(out)
    return np.array(eye, float), target, lens, reach


def load_tile(bpy, entry):
    position, normal, colour, triangles = glb.read(
        CACHE / "derived/limo_mesh" / entry["file"], entry["origin_local_m"]
    )
    data = bpy.data.meshes.new(entry["file"])
    data.vertices.add(len(position))
    data.vertices.foreach_set("co", position.astype("f4").ravel())
    data.loops.add(triangles.size)
    data.loops.foreach_set("vertex_index", triangles.astype("i4").ravel())
    data.polygons.add(len(triangles))
    data.polygons.foreach_set("loop_start", np.arange(0, triangles.size, 3, "i4"))
    rgb = colour[:, :3]
    rgb = np.where(rgb <= 0.0031308, rgb * 12.92, 1.055 * rgb ** (1 / 2.4) - 0.055)
    mask = data.attributes.new("mask", "FLOAT_COLOR", "POINT")
    mask.data.foreach_set(
        "color", np.column_stack([rgb, colour[:, 3]]).astype("f4").ravel()
    )
    data.update(calc_edges=True)
    data.normals_split_custom_set_from_vertices(normal.tolist())
    thing = bpy.data.objects.new(entry["file"], data)
    bpy.context.scene.collection.objects.link(thing)
    return thing


class Nodes:
    """Just enough to write a material as expressions."""

    def __init__(self, bpy, name):
        self.bpy, self.material = bpy, bpy.data.materials.new(name)
        self.material.use_nodes = True
        self.tree = self.material.node_tree
        self.surface = self.tree.nodes["Principled BSDF"]

    def add(self, kind, inputs=None, output=0, **settings):
        node = self.tree.nodes.new(kind)
        for key, value in settings.items():
            setattr(node, key, value)
        for key, value in (inputs or {}).items():
            if hasattr(value, "links"):
                self.tree.links.new(value, node.inputs[key])
            else:
                node.inputs[key].default_value = value
        return node.outputs[output]

    def math(self, operation, a, b=0.0, clamp=False):
        return self.add(
            "ShaderNodeMath", {0: a, 1: b}, operation=operation, use_clamp=clamp
        )

    def mix(self, factor, a, b, blend="MIX"):
        return self.add("ShaderNodeMixRGB", {0: factor, 1: a, 2: b}, blend_type=blend)

    def step(self, value, low, high, first=0.0, last=1.0):
        """A smooth step from first to last."""
        return self.add(
            "ShaderNodeMapRange",
            {0: value, 1: low, 2: high, 3: first, 4: last},
            interpolation_type="SMOOTHSTEP",
        )

    def noise(self, size, detail=4.0, where=None):
        """0 to 1, with patches of the given size in metres."""
        where = where or self.add("ShaderNodeNewGeometry")
        wave = self.add(
            "ShaderNodeTexNoise", {"Vector": where, "Scale": 1 / size, "Detail": detail}
        )
        return self.add("ShaderNodeMapRange", {0: wave, 1: 0.35, 2: 0.65}, clamp=True)

    def scatter(self, metres, turn):
        """Where to read a texture of this size so that it never repeats: for each of the three
        world planes, two patterns of cells that turn and shift it at random, and their weights."""
        x, y, z = self.split(self.add("ShaderNodeNewGeometry"))
        normal = self.split(self.add("ShaderNodeNewGeometry", output=1))
        sides = [self.math("POWER", self.math("ABSOLUTE", n), 5) for n in normal]
        total = self.math("ADD", self.math("ADD", sides[0], sides[1]), sides[2])
        planes = []
        for (u, v), side in zip(((y, z), (x, z), (x, y)), sides, strict=True):
            flat = self.add("ShaderNodeCombineXYZ", {0: u, 1: v})
            reads = []
            for shift in (0.0, 71.3):
                at = self.add("ShaderNodeVectorMath", {0: flat, 1: (shift,) * 3})
                cells = {"Vector": at, "Scale": 1 / (1.2 * metres)}
                chance = self.add(
                    "ShaderNodeTexVoronoi", cells, 1, voronoi_dimensions="2D"
                )
                edge = self.add(
                    "ShaderNodeTexVoronoi",
                    cells,
                    voronoi_dimensions="2D",
                    feature="DISTANCE_TO_EDGE",
                )
                angle = self.math(
                    "MULTIPLY", self.math("SUBTRACT", self.split(chance)[2], 0.5), turn
                )
                scaled = self.add(
                    "ShaderNodeVectorMath",
                    {0: at, 1: (1 / metres,) * 3},
                    operation="MULTIPLY",
                )
                turned = self.add(
                    "ShaderNodeVectorRotate",
                    {"Vector": scaled, "Angle": angle},
                    rotation_type="Z_AXIS",
                )
                moved = self.add("ShaderNodeVectorMath", {0: turned, 1: chance})
                reads.append((moved, self.step(edge, 0.02, 0.16)))
            # The second pattern shows only along the borders of the first.
            planes.append((self.math("DIVIDE", side, total), reads))
        return planes

    def split(self, vector):
        return self.add("ShaderNodeSeparateXYZ", {0: vector}).node.outputs

    def picture(self, planes, name, label, mean):
        """Brightness of a texture at those places, 1 on average."""
        image = self.bpy.data.images.load(
            str(CACHE / f"derived/textures/{name}/{label}.jpg"), check_existing=True
        )
        if label != "colour":
            image.colorspace_settings.name = "Non-Color"
        whole = 0.0
        for side, ((first, inner), (second, _)) in planes:
            a, b = (
                self.add(
                    "ShaderNodeRGBToBW",
                    {0: self.add("ShaderNodeTexImage", {0: at}, image=image)},
                )
                for at in (first, second)
            )
            both = self.add("ShaderNodeMix", {0: inner, 2: b, 3: a})
            whole = self.math("ADD", whole, self.math("MULTIPLY", both, side))
        return self.math("DIVIDE", whole, mean)


def rock_material(bpy):
    """The recipe of docs/rock.md. The textures only give light and dark; the colours are here."""
    n = Nodes(bpy, "rock")
    mask = n.add("ShaderNodeAttribute", attribute_name="mask")
    parts = n.tree.nodes.new("ShaderNodeSeparateColor")
    n.tree.links.new(mask, parts.inputs[0])
    rock, scrub, wet = parts.outputs
    open_air = n.add("ShaderNodeAttribute", output=3, attribute_name="mask")
    distance = n.add("ShaderNodeCameraData", output=2)
    close = n.step(distance, 50, 250, 1, 0)
    middle = n.step(distance, 300, 1200, 1, 0.35)

    def scaled(name, sizes, turn, means):
        """Light and dark, and height, of a texture at two scales; the small one fades away."""
        out = []
        near, far = (n.scatter(size, turn) for size in sizes)
        for label, mean in zip(("colour", "height"), means, strict=True):
            a = n.add(
                "ShaderNodeMix",
                {0: close, 2: 1.0, 3: n.picture(near, name, label, mean)},
            )
            b = n.add(
                "ShaderNodeMix",
                {0: middle, 2: 1.0, 3: n.picture(far, name, label, mean)},
            )
            out.append((a, b, n.math("MULTIPLY", a, b)))
        return out

    (_, _, stone), (small, large, _) = scaled(
        "rock_dark", (3.1, 13), 0.9, (0.0313, 0.6)
    )
    (_, _, loose), (pebble, _, _) = scaled("scree", (2.3, 9), 6.28, (0.175, 0.4))
    (_, _, grass), (blade, _, _) = scaled("heath", (2.7, 11), 6.28, (0.122, 0.344))

    # Rock: dark greenish grey, in bands along the layers; ochre only in patches.
    layers = n.add(
        "ShaderNodeCombineXYZ",
        {
            i: n.add(
                "ShaderNodeVectorMath",
                {0: n.add("ShaderNodeNewGeometry"), 1: axis},
                1,
                operation="DOT_PRODUCT",
            )
            for i, axis in enumerate(
                ((0.96, -0.08, 0.26), (-0.006, -0.066, 0), (0.017, -0.001, -0.064))
            )
        },
    )
    tone = n.mix(n.noise(38), (0.030, 0.037, 0.029, 1), (0.064, 0.074, 0.056, 1))
    tone = n.mix(
        n.math("MULTIPLY", n.noise(2.6, where=layers), 0.5),
        tone,
        (0.098, 0.105, 0.080, 1),
    )
    rust = n.math(
        "ADD",
        n.math("MULTIPLY", n.noise(17), 0.6),
        n.math("MULTIPLY", n.noise(2.3), 0.4),
    )
    rust = n.step(rust, 0.66, 0.95, 0, 0.8)
    tone = n.mix(rust, tone, (0.120, 0.083, 0.044, 1))
    ground = n.mix(n.noise(21), (0.052, 0.074, 0.021, 1), (0.090, 0.098, 0.034, 1))
    ground = n.mix(
        n.step(n.noise(6), 0.35, 1.0, 0, 0.6), ground, (0.024, 0.037, 0.014, 1)
    )

    def lit(colour, light):
        return n.mix(1.0, colour, light, "MULTIPLY")

    def border(share, above, below):
        """Turns a soft share into a ragged border: what stands higher wins."""
        doubt = n.math(
            "MULTIPLY", n.math("MULTIPLY", share, n.math("SUBTRACT", 1.0, share)), 4
        )
        push = n.math(
            "ADD",
            n.math("SUBTRACT", above, below),
            n.math("SUBTRACT", n.noise(1.3), 0.5),
        )
        push = n.math(
            "ADD", push, n.math("SUBTRACT", 0.6, open_air)
        )  # soil gathers in the cracks
        return n.step(
            n.math(
                "ADD", share, n.math("MULTIPLY", doubt, n.math("MULTIPLY", push, 0.6))
            ),
            0.4,
            0.6,
        )

    bare = n.math(
        "DIVIDE",
        rock,
        n.math("MAXIMUM", n.math("SUBTRACT", 1.0, scrub), 0.01),
        clamp=True,
    )
    is_rock = border(bare, small, pebble)
    is_turf = border(scrub, blade, small)
    colour = n.mix(is_rock, lit((0.075, 0.080, 0.068, 1), loose), lit(tone, stone))
    colour = n.mix(is_turf, colour, lit(ground, grass))
    colour = lit(colour, n.add("ShaderNodeMapRange", {0: open_air, 3: 0.35, 4: 1.0}))
    colour = n.mix(wet, colour, lit(colour, (0.32, 0.34, 0.34, 1)))
    height = n.math("ADD", n.math("MULTIPLY", small, 0.35), large)
    height = n.add(
        "ShaderNodeMix", {0: is_rock, 2: n.math("MULTIPLY", pebble, 0.4), 3: height}
    )
    height = n.add(
        "ShaderNodeMix",
        {0: is_turf, 2: height, 3: n.math("ADD", n.math("MULTIPLY", blade, 0.5), 0.7)},
    )
    bump = n.add("ShaderNodeBump", {"Height": height, "Distance": 0.6, "Strength": 0.9})
    rough = n.add("ShaderNodeMapRange", {0: wet, 3: 0.92, 4: 0.35})
    for name, value in (("Base Color", colour), ("Normal", bump), ("Roughness", rough)):
        n.tree.links.new(value, n.surface.inputs[name])
    return n.material


def plain_material(bpy, name, colour, rough):
    n = Nodes(bpy, name)
    n.surface.inputs["Base Color"].default_value = (*colour, 1)
    n.surface.inputs["Roughness"].default_value = rough
    return n.material


def main():  # pragma: no cover, needs Blender
    import bpy
    from mathutils import Vector

    views = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 14
    scene.cycles.use_denoising = True
    scene.cycles.max_bounces = 3
    scene.render.resolution_x, scene.render.resolution_y = 1440, 810
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.exposure = 0.9
    scene.world = bpy.data.worlds.new("sky")
    scene.world.use_nodes = True
    sky = scene.world.node_tree.nodes["Background"]
    sky.inputs[0].default_value, sky.inputs[1].default_value = (
        (0.55, 0.68, 0.85, 1),
        0.7,
    )
    sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
    sun.data.energy, sun.data.angle, sun.data.color = 4.0, 0.01, (1, 0.9, 0.76)
    # Afternoon, from the west-south-west: it rakes the wall.
    sun.rotation_euler = Vector((-0.75, -0.45, 0.5)).to_track_quat("Z", "Y").to_euler()
    scene.collection.objects.link(sun)
    camera = bpy.data.objects.new("eye", bpy.data.cameras.new("eye"))
    camera.data.clip_end = 5000
    scene.collection.objects.link(camera)
    scene.camera = camera
    bpy.ops.mesh.primitive_plane_add(size=8000)
    bpy.context.object.data.materials.append(
        plain_material(bpy, "sea", (0.012, 0.035, 0.045), 0.15)
    )

    height = read_height()
    tiles = [(np.add(t["origin_local_m"][:2], 125), t) for t in tile_list()]
    clay, rock = plain_material(bpy, "clay", (0.2, 0.2, 0.2), 0.9), rock_material(bpy)
    loaded = {}
    SHOTS.mkdir(parents=True, exist_ok=True)
    for view in views or VIEWS:
        eye, target, lens, reach = look(view, height)
        camera.location, camera.data.lens = eye, lens
        aim = Vector(target - eye)
        camera.rotation_euler = aim.to_track_quat("-Z", "Y").to_euler()
        for centre, entry in tiles:
            seen = np.linalg.norm(centre - target[:2]) < reach + 125
            if seen and entry["file"] not in loaded:
                loaded[entry["file"]] = load_tile(bpy, entry)
            elif not seen and entry["file"] in loaded:
                bpy.data.meshes.remove(loaded.pop(entry["file"]).data)
        for label, material in (("clay", clay), ("rock", rock)):
            for thing in loaded.values():
                thing.data.materials.clear()
                thing.data.materials.append(material)
            scene.render.filepath = str(SHOTS / f"{view}_{label}.png")
            bpy.ops.render.render(write_still=True)


def tile_list():
    """The files present, with their origin: also works after building only some tiles."""
    for path in sorted((CACHE / "derived/limo_mesh").glob("limo_*.glb")):
        column, row = map(int, path.stem.split("_")[1:])
        yield {
            "file": path.name,
            "origin_local_m": [column * 250 - 448, row * 250 - 1000, 0],
        }


if __name__ == "__main__":
    main()
