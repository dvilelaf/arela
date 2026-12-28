"""Brings the strip from Vilarrube to Ortegal into /Game/Generated/Coast: ground_<tile>, houses_<tile>,
tree_<kind>, and the materials of what stands on the ground.

Run by scripts/ue-build after limo.py, whose functions and record of what is made it uses. The editor
keeps the memory of what it imports, so this stops after some minutes; ue-build runs it again until it
says that the coast is ready."""

import json
import sys
import time
from pathlib import Path

import unreal

sys.path.insert(0, str(Path(__file__).parent))
import limo

MINUTES = 3  # for the tiles; what is made already does not count
MOST = 60  # tiles: 114 filled 12 GiB
STRIP = limo.DERIVED / "strip"
FOLDER = f"{limo.DIR}/Coast"
# V: square root of the colour. The normal of a leaf is that of the crown, on both of its sides.
TREE = """
float3 c = V * V;
float odd = frac(sin(dot(floor(O.xy / 100), float2(12.9898, 78.233))) * 43758.5453);
N = normalize(W) * Parameters.TwoSidedSign;
R = 0.8;
return c * lerp(0.72, 1.3, odd) * lerp(float3(1, 1, 1), float3(1.18, 1.02, 0.75), frac(odd * 7.3));
"""
# Weathered walls and roofs, and glass that shines.
HOUSE = """
float3 p = P / 100;
float3 i = floor(p / 0.9), f = frac(p / 0.9);
float n = frac(sin(dot(i, float3(12.9898, 78.233, 37.719))) * 43758.5453);
N = normalize(W);
// Rows on the red roofs and patches of plaster, not on paving, asphalt or rock.
float flat = smoothstep(0.985, 0.995, N.z), roof = smoothstep(0.15, 0.25, N.z) * step(1.25 * V.b, V.r);
float rows = 0.92 + 0.08 * step(0.25, frac((p.x + p.y) * 0.7 + p.z * 1.6));
rows = lerp(1, rows, roof * (1 - flat));
n = lerp(n, 0.5, flat);
R = lerp(0.12, 0.85, A) * lerp(1, 0.6, RAIN);
return V * V * lerp(1, lerp(0.93, 1.05, n) * rows * (1 - 0.35 * RAIN), A);
"""


def material(path, code, trees):
    def make():
        lib, assets = limo.lib, limo.assets
        if assets.does_asset_exist(path):
            mat = assets.load_asset(path)
            lib.delete_all_material_expressions(mat)
        else:
            folder, name = path.rsplit("/", 1)
            mat = limo.tools.create_asset(
                name, folder, unreal.Material, unreal.MaterialFactoryNew()
            )
        node = lib.create_material_expression(mat, unreal.MaterialExpressionCustom)
        node.set_editor_property("code", code)
        node.set_editor_property(
            "output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3
        )
        extra = []
        for name, size in (("N", "CMOT_FLOAT3"), ("R", "CMOT_FLOAT1")):
            item = unreal.CustomOutput()
            item.set_editor_property("output_name", name)
            item.set_editor_property(
                "output_type", getattr(unreal.CustomMaterialOutputType, size)
            )
            extra.append(item)
        node.set_editor_property("additional_outputs", extra)

        def new(cls):
            return lib.create_material_expression(mat, cls)

        colour = new(unreal.MaterialExpressionVertexColor)
        rain = new(unreal.MaterialExpressionCollectionParameter)
        rain.set_editor_property(
            "collection", assets.load_asset(f"{limo.DIR}/MPC_Ground")
        )
        rain.set_editor_property("parameter_name", "RAIN")
        sources = {
            "V": (colour, ""),
            "A": (colour, "A"),
            "P": (new(unreal.MaterialExpressionWorldPosition), ""),
            "O": (new(unreal.MaterialExpressionObjectPositionWS), ""),
            "W": (new(unreal.MaterialExpressionVertexNormalWS), ""),
            "RAIN": (rain, ""),
        }
        pins = []
        for pin in sources:
            item = unreal.CustomInput()
            item.set_editor_property("input_name", pin)
            pins.append(item)
        node.set_editor_property("inputs", pins)
        for pin, (source, output) in sources.items():
            if not lib.connect_material_expressions(source, output, node, pin):
                raise RuntimeError(f"{path}: {pin} not connected")
        mat.set_editor_property("tangent_space_normal", False)
        mat.set_editor_property("used_with_nanite", True)
        mat.set_editor_property("used_with_instanced_static_meshes", True)
        mat.set_editor_property("two_sided", True)
        properties = unreal.MaterialProperty
        for output, prop in (
            ("return", properties.MP_BASE_COLOR),
            ("N", properties.MP_NORMAL),
            ("R", properties.MP_ROUGHNESS),
        ):
            if not lib.connect_material_property(node, output, prop):
                raise RuntimeError(f"{path}: {output} not connected")
        if trees:
            shine = new(unreal.MaterialExpressionConstant)
            shine.set_editor_property("r", 0.2)
            lib.connect_material_property(shine, "", properties.MP_SPECULAR)
        errors = lib.recompile_material(mat)
        if errors:
            raise RuntimeError(f"{path}: {errors}")

    limo.once(path, [code, "1"], make)


def main():
    end = time.time() + 60 * MINUTES
    material(f"{limo.DIR}/M_Tree", TREE, True)
    material(f"{limo.DIR}/M_House", HOUSE, False)
    things = STRIP / "things"
    for source in sorted(things.glob("tree_*.glb")):
        limo.tile(source, f"{FOLDER}/{source.stem}", "M_Tree", area=True, fallback=0.1)
    index = json.loads((STRIP / "tiles/tiles.json").read_text())
    work = []
    for entry in index["tiles"]:
        source = STRIP / "tiles" / entry["file"]
        work.append((f"ground_{source.stem}", source, "M_Cliff", entry["sha"], 0.03))
    for name in json.loads((things / "houses.json").read_text()):
        work.append((Path(name).stem, things / name, "M_House", None, 0.2))
    # From west to east, so that every stretch is whole as soon as it can be.
    work.sort(key=lambda item: int(item[0].split("_")[1]))
    before = dict(limo.made)
    for name, source, material_name, version, fallback in work:
        new = sum(before.get(path) != key for path, key in limo.made.items())
        if time.time() > end or new >= MOST:
            return
        limo.tile(
            source,
            f"{FOLDER}/{name}",
            material_name,
            version=version,
            fallback=fallback,
        )
    kept = {item[0] for item in work}
    # Tiles of an earlier strip.
    for path in limo.assets.list_assets(FOLDER, recursive=False):
        path = path.split(".")[0]
        name = path.rsplit("/", 1)[1]
        if name.startswith(("ground_", "houses_")) and name not in kept:
            limo.assets.delete_asset(path)
            limo.made.pop(path, None)
    unreal.log("arela: coast ready")


main()
