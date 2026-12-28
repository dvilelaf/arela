"""Creates in /Game/Generated the birds that fly, the distant relief's photos and material, and the title.

Run by scripts/ue-build through the editor's Python commandlet.
"""

import os
import sys

import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

from kit import (
    DIR,
    Prop,
    assets,
    custom,
    finish,
    fresh,
    lib,
    load_file,
    new_material,
    node,
    scalar,
    texture,
    vector,
)

SOURCE = os.path.join(HERE, "../../../assets")
DERIVED = os.path.expanduser("~/.cache/arela/derived")
ACTIONS = ["float", "swim", "stand"]  # those that each one has
STILLS = ["glide", "beat0", "beat1", "beat2", "beat3", "arrow"]

# Where a point of the rest pose is on the bird, in cm: x to the bill, y to a wingtip. The curves are
# those of tools/blender/gannet/planform.py; the origin of the mesh is 4 cm ahead of theirs.
PLACE = """
float x = P.x + 4, y = abs(P.y);
float le = y < 45 ? 14.9 : lerp(15.8, -7.4, (y - 45) / 46);
float te = y < 45 ? lerp(-9, -3.3, saturate(y / 30)) : lerp(-3.2, -8.3, saturate((y - 45) / 28));
float chord = saturate((le - x) / max(le - te, 3));
float hand = smoothstep(50, 88, y);
float tail = (1 - smoothstep(8, 11, y)) * smoothstep(-24, -46, x);
float wing = smoothstep(9, 18, y);
"""

# Trailing edges, wingtips and tail tremble. A is in cm; Phase comes from the game, so that the
# rhythm can change without jumps.
LOOSE = (
    PLACE
    + "float loose = wing * (smoothstep(0.5, 1, chord) * (0.45 + 0.4 * hand) + 0.5 * hand * hand)"
    " + tail * 0.6;"
)
FLUTTER = """
float wave = 0.6 * sin(Phase + y * 0.42 + x * 0.21) + 0.4 * sin(Phase * 1.71 + P.y * 0.95);
return Up * wave * loose * A;
"""

# The wind in the plumage of the neck, the back and the belly: gusts travel from the bill to the
# tail, and inside each one the feathers rise and fall in short waves. x: how much they are raised
# (0..1), y: the wave (-1..1). The factors of Phase keep it whole when the game wraps it at 200 pi.
SKIN = (
    PLACE
    + "float skin = (1 - wing) * (1 - tail) * smoothstep(33, 26, x) * smoothstep(-13, -9, P.z);"
)
BREEZE = """
float gust = 0.5 + 0.5 * sin(Phase * 0.31 + x * 0.12 + sin(P.y * 0.3 + P.z * 0.2 + Phase * 0.07));
float wave = sin(Phase + x * 0.55 + 0.9 * sin(P.y * 0.6 + P.z * 0.45 + Phase * 0.23));
return float2(gust * gust, wave) * skin * A;
"""

# A raised feather shows its edge: the relief grows with the gust, and the light runs along the wave.
RELIEF = """
float3 n = normalize(N);
n.xy *= 1 + 1.6 * B.x;
n.x += 0.22 * B.x * B.y;
return normalize(n);
"""

# From the wrist out every feather is black. The coverts of the arm and those of the hand end there in
# a straight cut: the black begins a little before it, in uneven scallops, one for each covert.
HAND = """
float x = P.x + 4, y = abs(P.y);
float edge = 42.2 + 0.9 * sin(x * 1.3 + 1.1 * sin(x * 0.45)) + 0.5 * sin(x * 2.9 + 1) + 0.25 * sin(x * 9 + y * 3);
float black = smoothstep(-0.8, 0.8, y - edge);
return C * lerp(1, saturate(0.1 / max(C.r, max(C.g, max(C.b, 0.01)))), black);
"""

# The textures are painted bright. In the sun a white of 0.35 keeps its relief, and the black of the
# tips, a little brown, turns neutral. Down scatters light: grazing views are lighter, like silk.
FEATHER = """
float v = max(C.r, max(C.g, C.b));
float3 dark = v * float3(0.1, 0.1, 0.107);
float white = smoothstep(0.14, 0.4, v);
return lerp(dark, C * (0.12 + 0.3 * v * v), white) * (1 + (0.15 + 0.2 * white) * F);
"""

# The black feathers are dull: with the sun low their shine was as pale as the ground, and the bird lost
# its wingtips. x: roughness, y: specular.
SHINE = """
float white = smoothstep(0.14, 0.4, max(C.r, max(C.g, C.b)));
return lerp(float2(0.85, 0.08), float2(lerp(0.42, 0.95, R), 0.3), white);
"""

# How much light a feather lets through: the flight feathers and the tail, not the arm nor the body.
THIN = PLACE + "return max(wing * max(smoothstep(0.42, 0.6, chord), hand), tail);"

# The curve of the earth as seen over a flat sea: beyond the horizon of the eye, land sinks by what
# the curve would hide. K is CURVATURE of tools/geo/far.py.
SINK = """
const float K = 6.828e-8;
float2 away = (P.xy - Eye.xy) / 100;
float beyond = max(0, length(away) - sqrt(max(Eye.z / 100, 1) / K));
return float3(0, 0, -100 * K * beyond * beyond);
"""

# The other birds (docs/birds.md) bring their real colour and, in the vertices, what the wind shakes, what
# lets light through and what a breeze ruffles: M is that mask.
OWN_LOOSE = "float x = P.x, y = abs(P.y), loose = M.r;"
OWN_SKIN = "float x = P.x, skin = M.b;"
OWN_FEATHER = """
float white = smoothstep(0.05, 0.25, max(C.r, max(C.g, C.b)));
return C * (1 + (0.15 + 0.2 * white) * F);
"""
OWN_SHINE = """
float white = smoothstep(0.05, 0.25, max(C.r, max(C.g, C.b)));
return float2(R, lerp(0.08, 0.3, white));
"""

# In full sun the slate of the falcon's back was as pale as a gull's: half as light, and with that hardly any
# sheen (OWN_SHINE); the cream below keeps most of its light, and its bars.
SLATE = """
return C * lerp(0.5, 0.85, smoothstep(0.2, 0.36, max(C.r, max(C.g, C.b))));
"""

PHOTO_UV = "return (float2(P.y, -P.x) / 100 - Box.xy) / Box.zw;"


def feathers(bird, colour, normal, rough):
    mat = new_material(f"M_{bird}")
    own = bird != "Gannet"
    mat.set_editor_property(
        "shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE
    )
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_skeletal_mesh", True)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("used_with_nanite", True)
    Sample = unreal.MaterialExpressionTextureSample
    types = unreal.MaterialSamplerType
    bc = node(mat, Sample, texture=colour)
    nm = node(mat, Sample, texture=normal, sampler_type=types.SAMPLERTYPE_NORMAL)
    ro = node(mat, Sample, texture=rough, sampler_type=types.SAMPLERTYPE_MASKS)
    rest = node(mat, unreal.MaterialExpressionPreSkinnedPosition)
    at = {"P": rest}
    if own:
        at["M"] = node(mat, unreal.MaterialExpressionVertexColor)
    thin = node(mat, unreal.MaterialExpressionVertexInterpolator)
    lib.connect_material_expressions(
        custom(mat, "return M.g;" if own else THIN, 1, at), "", thin, ""
    )
    rim = node(
        mat, unreal.MaterialExpressionFresnel, exponent=3.0, base_reflect_fraction=0.0
    )
    plumage = (bc, "RGB")
    if not own:
        place = node(mat, unreal.MaterialExpressionVertexInterpolator)
        lib.connect_material_expressions(rest, "", place, "")
        plumage = custom(mat, HAND, 3, {"C": plumage, "P": place})
    if bird == "Falcon":
        plumage = custom(mat, SLATE, 3, {"C": plumage})
    base = custom(mat, OWN_FEATHER if own else FEATHER, 3, {"C": plumage, "F": rim})
    through = custom(
        mat,
        "return (C * float3(1, 0.93, 0.8) * 0.35 * saturate(max(C.r, C.b) * 3 - 0.2)) * saturate(T);",
        3,
        {"C": plumage, "T": thin},
    )
    shine = custom(mat, OWN_SHINE if own else SHINE, 2, {"C": plumage, "R": (ro, "R")})
    raised = custom(
        mat,
        (OWN_SKIN if own else SKIN) + BREEZE,
        2,
        {
            **at,
            "A": scalar(mat, "Breeze", 0),
            "Phase": scalar(mat, "BreezePhase", 0),
        },
    )
    seen = node(mat, unreal.MaterialExpressionVertexInterpolator)
    lib.connect_material_expressions(raised, "", seen, "")
    relief = custom(mat, RELIEF, 3, {"N": (nm, "RGB"), "B": seen})
    flutter = custom(
        mat,
        (OWN_LOOSE if own else LOOSE) + FLUTTER,
        3,
        {
            **at,
            "Up": vector(mat, "Up", 0, 0, 1, 0),
            "A": scalar(mat, "Flutter", 0),
            "Phase": scalar(mat, "FlutterPhase", 0),
        },
    )
    moved = custom(
        mat,
        "return F + N * 0.3 * B.x * (0.4 + 0.6 * B.y);",  # cm
        3,
        {
            "F": flutter,
            "N": node(mat, unreal.MaterialExpressionVertexNormalWS),
            "B": raised,
        },
    )
    lib.connect_material_property(base, "", Prop.MP_BASE_COLOR)
    lib.connect_material_property(relief, "", Prop.MP_NORMAL)
    for prop, r in (Prop.MP_ROUGHNESS, True), (Prop.MP_SPECULAR, False):
        part = node(mat, unreal.MaterialExpressionComponentMask, r=r, g=not r)
        lib.connect_material_expressions(shine, "", part, "")
        lib.connect_material_property(part, "", prop)
    lib.connect_material_property(through, "", Prop.MP_SUBSURFACE_COLOR)
    lib.connect_material_property(moved, "", Prop.MP_WORLD_POSITION_OFFSET)
    finish(mat)
    return mat


def fbx(kind, skeleton=None):
    ui = unreal.FbxImportUI()
    ui.automated_import_should_detect_type = False
    ui.import_materials = ui.import_textures = ui.create_physics_asset = False
    ui.import_as_skeletal = True
    ui.mesh_type_to_import = kind
    ui.import_mesh = skeleton is None
    ui.import_animations = skeleton is not None
    ui.skeleton = skeleton
    data = ui.skeletal_mesh_import_data
    data.set_editor_property(
        "normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS
    )
    data.set_editor_property(
        "vertex_color_import_option", unreal.VertexColorImportOption.REPLACE
    )
    return ui


def bird(folder, name):
    source = f"{SOURCE}/{folder}"
    masks = unreal.TextureCompressionSettings.TC_MASKS
    normals = unreal.TextureCompressionSettings.TC_NORMALMAP
    mat = feathers(
        name,
        texture(f"{source}/T_{name}_BC.png", f"T_{name}_BC"),
        texture(f"{source}/T_{name}_N.png", f"T_{name}_N", normals, srgb=False),
        texture(f"{source}/T_{name}_R.png", f"T_{name}_R", masks, srgb=False),
    )
    kinds = unreal.FBXImportType
    fresh(f"SK_{name}_Skeleton")
    mesh = load_file(
        f"{source}/SK_{name}.fbx", f"SK_{name}", fbx(kinds.FBXIT_SKELETAL_MESH)
    )
    slots = mesh.get_editor_property("materials")
    for slot in slots:
        slot.set_editor_property("material_interface", mat)
    mesh.set_editor_property("materials", slots)
    assets.save_loaded_asset(mesh)
    skeleton = mesh.get_editor_property("skeleton")
    assets.save_loaded_asset(skeleton)
    unreal.log(f"arela: {name} {mesh.get_bounds()}")
    for action in ACTIONS:
        path = f"{source}/A_{name}_{action}.fbx"
        if not os.path.exists(path):
            continue
        clip = load_file(
            path, f"A_{name}_{action}", fbx(kinds.FBXIT_ANIMATION, skeleton)
        )
        unreal.log(f"arela: {action} {clip.get_editor_property('sequence_length')} s")
    return mat


def stills(mat):
    kinds = unreal.FBXImportType
    for name in [f"SM_Gannet_{pose}" for pose in STILLS] + ["SM_Fish"]:
        ui = unreal.FbxImportUI()
        ui.automated_import_should_detect_type = False
        ui.import_materials = ui.import_textures = ui.import_as_skeletal = False
        ui.mesh_type_to_import = kinds.FBXIT_STATIC_MESH
        data = ui.static_mesh_import_data
        data.set_editor_property("combine_meshes", True)
        data.set_editor_property("build_nanite", True)
        data.set_editor_property("generate_lightmap_u_vs", False)
        data.set_editor_property("auto_generate_collision", False)
        data.set_editor_property(
            "normal_import_method",
            unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS,
        )
        still = load_file(f"{SOURCE}/gannet/{name}.fbx", name, ui)
        still.set_material(0, mat)
        assets.save_loaded_asset(still)
        unreal.log(f"arela: {name} {still.get_bounds()}")


def far():
    for name in ("mid_60m", "far_240m"):
        texture(f"{DERIVED}/{name}_ortho.png", f"T_{name}")
    mat = new_material("M_Far")
    place = node(mat, unreal.MaterialExpressionWorldPosition)
    eye = node(mat, unreal.MaterialExpressionCameraPositionWS)
    box = vector(mat, "Box", 0, 0, 1, 1)
    size = vector(mat, "Size", 1, 1, 0, 0)
    uv = custom(
        mat,
        PHOTO_UV.replace("Box.zw", "Size.xy"),
        2,
        {"P": place, "Box": box, "Size": size},
    )
    photo = node(
        mat,
        unreal.MaterialExpressionTextureSampleParameter2D,
        parameter_name="Photo",
        texture=assets.load_asset(f"{DIR}/T_mid_60m"),
    )
    lib.connect_material_expressions(uv, "", photo, "UVs")
    lib.connect_material_property(photo, "RGB", Prop.MP_BASE_COLOR)
    lib.connect_material_property(
        node(mat, unreal.MaterialExpressionConstant, r=0.95), "", Prop.MP_ROUGHNESS
    )
    lib.connect_material_property(
        node(mat, unreal.MaterialExpressionConstant, r=0.1), "", Prop.MP_SPECULAR
    )
    sink = custom(mat, SINK, 3, {"P": place, "Eye": eye})
    lib.connect_material_property(sink, "", Prop.MP_WORLD_POSITION_OFFSET)
    finish(mat)


unreal.SystemLibrary.execute_console_command(
    None, "Interchange.FeatureFlags.Import.FBX 0"
)
stills(bird("gannet", "Gannet"))
for folder, name in ("falcon", "Falcon"), ("gull", "Gull"):
    if os.path.exists(f"{SOURCE}/{folder}/SK_{name}.fbx"):
        bird(folder, name)
far()
texture(
    f"{HERE}/word.png",
    "T_Word",
    unreal.TextureCompressionSettings.TC_EDITOR_ICON,
    mip_gen_settings=unreal.TextureMipGenSettings.TMGS_SHARPEN0,
)
unreal.log("arela: gannet generated")
