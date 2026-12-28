"""The woods of tools/trees in /Game/Generated/Trees: their models, M_Woods and MPC_Wind.

Run by scripts/ue-build after limo.py, whose functions it uses."""

import json
import sys
from pathlib import Path

import unreal

sys.path.insert(0, str(Path(__file__).parent))
import kit
import limo

FOREST = limo.DERIVED / "strip/forest"
WIND = f"{limo.DIR}/MPC_Wind"
# A record of its own: that of limo.py may be a hard link to another worktree's.
limo.STAMP = limo.STAMP.parents[1] / "Trees/.made.json"
limo.made = json.loads(limo.STAMP.read_text()) if limo.STAMP.exists() else {}
Prop = unreal.MaterialProperty
# P: the vertex and O: the foot of the tree, in Unreal's world (cm; X north, Y east). H: its height (m).
# W: wind (m/s) and the way the air has gone (m), east and north. F: how far there is wind, and light
# through the leaves (m). ArelaCliff.cpp sets H, W and F.
START = """
ArelaTree tree;
float2 foot = O.yx / 100;
float3 p = (P - O).yxz / 100;
float near = 1 - smoothstep(0.6 * F.x, 0.97 * F.x, length(E - O) / 100);
"""
BEND = """
float3 o = tree.bend(p, foot, max(H, 0.3), U0, U1, W.xy, W.zw, T, near);
return o.yxz * 100;
"""
COLOUR = """
float3 c = V * V * tree.tint(foot);
float pale = saturate((V.b * V.b / max(V.g * V.g, 1e-4) - 0.32) * 2.4); // blue leaves have it
// The leaves carry the shade of the crown for the previews, and here the light makes it again:
// this gives it back. Greener too, because a low sun is red; the eucalyptus stays blue.
float grey = dot(c, float3(0.3, 0.6, 0.1));
float gum = smoothstep(0.35, 0.65, pale);
float3 leaf = max(lerp(grey, c, lerp(1.2, 0.9, gum)), 0) * lerp(float3(3.1, 3.5, 2.6), float3(3.5, 3.9, 4.7), gum);
c = lerp(c, leaf, A);
return tree.shimmer(c, A, pale, p, foot, U0.x, W.xy, W.zw, T, near);
"""


def wind():
    def make():
        if not limo.assets.does_asset_exist(WIND):
            limo.tools.create_asset(
                "MPC_Wind",
                limo.DIR,
                unreal.MaterialParameterCollection,
                unreal.MaterialParameterCollectionFactoryNew(),
            )
        items = []
        for name, value in (("Wind", (0, 0, 0, 0)), ("Far", (100, 150, 0, 0))):
            item = unreal.CollectionVectorParameter()
            item.set_editor_property("parameter_name", name)
            item.set_editor_property("default_value", unreal.LinearColor(*value))
            items.append(item)
        asset = limo.assets.load_asset(WIND)
        asset.set_editor_property("vector_parameters", items)

    limo.once(WIND, ["Wind Far"], make)


def material():
    code = Path(__file__).with_name("tree.hlsl").read_text() + START

    def make():
        mat = kit.new_material("M_Woods")
        for key, value in {
            "shading_model": unreal.MaterialShadingModel.MSM_FROM_MATERIAL_EXPRESSION,
            "two_sided": True,
            # As it comes, the normal is that of the crown on both sides of a leaf: the engine only
            # turns over those in tangent space.
            "tangent_space_normal": False,
            "used_with_nanite": True,
            "used_with_instanced_static_meshes": True,
            # For the bounds of Nanite (cm): the top of a tall tree in a gale.
            "max_world_position_offset_displacement": 400.0,
        }.items():
            mat.set_editor_property(key, value)

        def new(name, **values):
            return kit.node(mat, getattr(unreal, f"MaterialExpression{name}"), **values)

        place = unreal.MaterialPositionTransformSource
        foot = new(
            "TransformPosition",
            transform_source_type=place.TRANSFORMPOSSOURCE_INSTANCE,
            transform_type=place.TRANSFORMPOSSOURCE_WORLD,
        )
        zero = new("Constant3Vector", constant=unreal.LinearColor(0, 0, 0, 0))
        if not limo.lib.connect_material_expressions(zero, "", foot, ""):
            raise RuntimeError("M_Woods: the foot is not connected")
        colour = new("VertexColor")

        def shared(name):
            asset = limo.assets.load_asset(WIND)
            return new("CollectionParameter", collection=asset, parameter_name=name)

        offsets = unreal.WorldPositionIncludedOffsets
        inputs = {
            "P": new(
                "WorldPosition",
                world_position_shader_offset=offsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS,
            ),
            "O": foot,
            "E": new("CameraPositionWS"),
            "U0": new("TextureCoordinate", coordinate_index=0),
            "W": shared("Wind"),
            "F": shared("Far"),
            "T": new("Time"),
        }
        moved = {
            "U1": new("TextureCoordinate", coordinate_index=1),
            "H": new("PerInstanceCustomData", const_default_value=15.0),
        }
        seen = {"V": colour, "A": (colour, "A")}
        bend = kit.custom(mat, code + BEND, 3, inputs | moved)
        base = kit.custom(mat, code + COLOUR, 3, inputs | seen)
        through = kit.custom(
            mat,
            "return C * float3(1.05, 1.35, 0.45) * A;",
            3,
            {"C": base, "A": (colour, "A")},
        )
        # Light through the leaves only near: beyond, plain opaque.
        inside = kit.custom(
            mat,
            "return F.y - length(E - O) / 100;",
            1,
            {name: inputs[name] for name in "FEO"},
        )
        models = unreal.MaterialShadingModel
        model = new("If", const_b=0.0)
        for source, pin in (
            (inside, "A"),
            (
                new("ShadingModel", shading_model=models.MSM_TWO_SIDED_FOLIAGE),
                "AGreaterThanB",
            ),
            (new("ShadingModel", shading_model=models.MSM_DEFAULT_LIT), "ALessThanB"),
        ):
            if not limo.lib.connect_material_expressions(source, "", model, pin):
                raise RuntimeError(f"M_Woods: {pin} is not connected")
        for source, prop in (
            (model, Prop.MP_SHADING_MODEL),
            (base, Prop.MP_BASE_COLOR),
            (through, Prop.MP_SUBSURFACE_COLOR),
            (bend, Prop.MP_WORLD_POSITION_OFFSET),
            (new("VertexNormalWS"), Prop.MP_NORMAL),
            (new("Constant", r=0.8), Prop.MP_ROUGHNESS),
            (new("Constant", r=0.06), Prop.MP_SPECULAR),
        ):
            if not limo.lib.connect_material_property(source, "", prop):
                raise RuntimeError(f"M_Woods: {prop} not connected")
        kit.finish(mat)

    limo.once(
        f"{limo.DIR}/M_Woods", [code, BEND, COLOUR, Path(__file__).read_text()], make
    )


def main():
    wind()
    material()
    for line in (FOREST / "models.txt").read_text().splitlines():
        name = line.split()[0]
        limo.tile(
            FOREST / f"{name}.glb",
            f"{limo.DIR}/Trees/{name}",
            "M_Woods",
            area=True,
            fallback=0.1,
        )
    unreal.log("arela: trees ready")


if __name__ == "__main__":
    main()
