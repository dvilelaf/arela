"""Creates in /Game/Generated the materials of the fish, their signs, the splashes and the sea from
inside. The code that uses them is in ArelaFish.cpp and ArelaSplash.cpp.

Run by scripts/ue-build through the editor's Python commandlet.
"""

import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True

from kit import (
    DIR,
    Prop,
    assets,
    custom,
    finish,
    fresh,
    lib,
    new_material,
    node,
    scalar,
    vector,
)

# Smooth noise 0..1 without textures. A struct, because functions cannot be nested in a custom node.
NOISE = """
struct FNoise {
  float cell(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }
  float at(float2 p) {
    float2 i = floor(p), f = p - i;
    f = f * f * (3 - 2 * f);
    return lerp(lerp(cell(i), cell(i + float2(1, 0)), f.x),
                lerp(cell(i + float2(0, 1)), cell(i + 1), f.x), f.y);
  }
  float rough(float2 p) { return at(p) * 0.55 + at(p * 2.3 + 7) * 0.3 + at(p * 5.1 + 3) * 0.15; }
} noise;
"""

# A cloud of fine drops: soft at first, torn into grains as it falls apart.
MIST = (
    NOISE
    + """
float2 c = Local.yz / 50;
float r = dot(c, c), n = noise.rough(c * 1.7 + Seed * 37);
float grain = noise.rough(c * 9 + Seed * 91);
float a = saturate((1 - r) * 1.3 + (n - 0.5) * 2.4 - 0.45 - Old * 0.7) * saturate((1 - r) * 2.5);
a *= lerp(1, smoothstep(0.3, 0.75, grain), saturate(0.35 + Old));
return a * saturate(Old * 12) * pow(1 - Old, 1.3) * Thick;
"""
)

DROP = """
float2 c = Local.yz / 50;
return pow(saturate(1 - dot(c, c)), 1.4) * saturate((1 - Old) * 5) * (0.35 + 0.45 * Seed);
"""

# Vapour behind a wing tip: a wisp, soft across, as strong as its Seed.
THREAD = """
float x = Local.y / 50;
return pow(saturate(1 - x * x), 2) * Seed * pow(1 - Old, 2) * saturate(Old * 20);
"""

# The sheet of water thrown up around the bird, torn at the rim into fingers.
CROWN = (
    NOISE
    + """
float v = Local.z / 100, a = atan2(Local.y, Local.x);
float2 round = float2(cos(a), sin(a));
float fingers = noise.at(round * 9 + Seed * 31) * 0.55 + noise.at(round * 23 + Seed * 17) * 0.45;
float edge = 0.28 + 0.85 * fingers;
float sheet = noise.rough(float2(a * 4, v * 3 - Old * 5) + Seed * 11);
float shape = smoothstep(edge, edge - 0.3, v) * lerp(0.5, 1, smoothstep(0.2, 0.75, v)) * smoothstep(0.06, 0.5, v);
float holes = smoothstep(Old * 0.85 - 0.25, Old * 0.85 + 0.2, sheet);
return shape * holes * saturate(Old * 14) * saturate((1 - Old) * 2.5) * (0.2 + 0.65 * sheet);
"""
)

# A bubble: a bright ring and a glint; masked, so that it is in the depth buffer.
BUBBLE = """
float2 c = Local.yz / 50;
float r = length(c);
float glint = 1 - smoothstep(0.1, 0.2, length(c - float2(-0.35, 0.4)));
return r > 1 ? 0 : max(smoothstep(0.72, 0.9, r), glint);
"""

# The sea from inside. Everything fades into the colour of the water; the sunlight comes in shafts
# through the waves; above, the window of the sky and around it the mirror of the deep.
UNDER = (
    NOISE
    + """
float3 D = -normalize(Eye);
float d = Depth / 100;
// The surface passes over the glass: a ragged line, Glass metres ahead of the eye.
float above = D.z * Glass - Level + 0.05 * Glass * (noise.rough(float2(Uv.x * 5, Time * 3)) - 0.5);
if (above > 0)
  return lerp(Scene, Scene * 0.55 + Glow * float3(0.10, 0.17, 0.18), exp(-above * 30 / max(Glass, 0.01)));
if (Level < 0)
  d = max(d, 10); // the eye is out, and this part of the glass is not
float surface = D.z > 0.01 && Level > 0 ? Level / D.z : 1e5;
bool leaves = surface < d;
d = min(d, surface);
const float3 K = float3(0.42, 0.115, 0.10);
float2 from = Camera.xy / 100;
float2 bend = Sun.xy / max(Sun.z, 0.3);
float t = Time;

float3 seen = Scene;
if (leaves) {
  float2 q = from + D.xy * surface;
  float2 e = float2(0.12, 0);
  float h = noise.rough(q * 0.9 + t * 0.35);
  float2 tilt = float2(noise.rough((q + e.xy) * 0.9 + t * 0.35) - h, noise.rough((q + e.yx) * 0.9 + t * 0.35) - h) / e.x;
  float rise = D.z - dot(tilt, D.xy) * 0.32;
  float window = smoothstep(0.60, 0.74, rise);
  float sun = pow(saturate(dot(normalize(D + float3(tilt * 0.22, 0)), Sun)), 60);
  float3 sky = Glow * (float3(0.62, 0.84, 0.92) + 9 * sun * float3(1, 0.93, 0.8));
  seen = lerp(Glow * float3(0.02, 0.105, 0.115) * (0.7 + 0.9 * h), sky, window);
}

// Light scattered on the way, with its shafts.
float shafts = 0;
const int Steps = 14;
float reach = min(d, 16);
float jitter = noise.cell(Pixel + frac(t * 7) * 61);
for (int i = 0; i < Steps; ++i) {
  float s = reach * (i + jitter) / Steps;
  float below = max(Level - D.z * s, 0);
  float2 p = from + D.xy * s + bend * below; // where its sunlight came in
  float n = noise.at(p * 1.25 + float2(t * 0.5, -t * 0.3)) * noise.at(p * 2.1 - float2(t * 0.4, t * 0.2)) * 2.2;
  shafts += pow(saturate(n), 2.6) * exp(-K.y * 1.6 * (s + below));
}
shafts *= reach / Steps;
float ahead = saturate(dot(D, Sun));
float3 body = float3(0.010, 0.105, 0.125) * exp(-0.06 * max(Level - D.z * 4, 0)) * (0.55 + 0.45 * saturate(D.z + 0.6));
float3 through = exp(-K * d);
float3 light = Glow * body * (1 - through) + Glow * float3(0.10, 0.30, 0.31) * shafts * (0.10 + 0.55 * pow(ahead, 3));
return seen * through + light;
"""
)

# Water that runs down the glass when the eye comes out, and bends the picture: Film goes from 1 to 0.
FILM = (
    NOISE
    + """
// Broad runs, much longer than wide, that move the picture a few pixels: they never tear an outline.
float2 p = float2(Uv.x * 9, Uv.y * 1.3 - Time * 1.5);
float2 off = float2(noise.at(p) - 0.5, noise.at(p + 17) - 0.5) * float2(0.004, 0.010);
return saturate(Uv + off * Film * Film);
"""
)

FISH = """
float side = saturate((Local.z + 0.4) / 1.6);
float bars = smoothstep(0.1, 0.6, sin(Local.x * 2.4 + sin(Local.z * 3) * 1.2)) * smoothstep(0.35, 0.8, side);
float3 back = lerp(float3(0.035, 0.12, 0.14), float3(0.01, 0.022, 0.03), bars);
float3 skin = lerp(float3(0.46, 0.49, 0.50), back, smoothstep(0.35, 0.75, side));
float eye = length(Local.xz - float2(9.6, 0.25));
skin = lerp(float3(0.5, 0.48, 0.36), skin, smoothstep(0.42, 0.5, eye));
return lerp(float3(0.01, 0.01, 0.01), skin, smoothstep(0.2, 0.28, eye));
"""

DARK = (
    NOISE
    + """
float2 c = Local.xy / 50;
float r = length(c), n = noise.rough(c * 2 + Seed * 23 + Time * 0.12);
return saturate(1.15 - r * 1.25 + (n - 0.5) * 1.3) * saturate((1 - r) * 3) * Strength * 0.55;
"""
)

GLINT = """
float2 c = Local.xy / 50;
float r = sqrt(abs(c.x)) + sqrt(abs(c.y) * 2.5); // a small star
return saturate(saturate(1 - r) * 3) * Strength;
"""

# The flank of a fish that turns over: each flash leans to a side of its own.
FLANK = """
float a = Seed * 6.283, lean = 0.75 * frac(Seed * 7.13);
return normalize(float3(cos(a) * lean, sin(a) * lean, 1));
"""

# The wings of the gannets that pass: the gliding mesh bent along its span, in cm and radians.
# Pose is arm, hand, sweep and twist of arela::Wing; Look turns the head, ahead of x = 16.
WINGS = """
const int Steps = 10;
float y = abs(P.y), h = y / Steps, arm = 0;
float3 at = float3(P.x, 0, 0);
for (int i = 0; i < Steps; ++i) {
  float t = (i + 0.5) * h, hand = smoothstep(34, 56, t);
  arm = Pose.x * smoothstep(6, 18, t) + Pose.y * hand;
  float back = Pose.z * hand;
  at += h * float3(-sin(back), cos(back) * cos(arm), cos(back) * sin(arm));
}
at.yz += P.z * float2(-sin(arm), cos(arm));
at.z -= (P.x - 6) * Pose.w * smoothstep(14, 60, y);
at.y *= P.y < 0 ? -1 : 1;
float look = Look * smoothstep(16, 30, P.x);
at.xy += (P.x - 16) * float2(cos(look) - 1, sin(look)) + at.y * float2(-sin(look), cos(look) - 1);
return at - P;
"""


def local(mat):
    return node(mat, unreal.MaterialExpressionLocalPosition)


def datum(mat, index):
    return node(mat, unreal.MaterialExpressionPerInstanceCustomData, data_index=index)


def colour(mat, prop, *rgb):
    lib.connect_material_property(
        node(
            mat,
            unreal.MaterialExpressionConstant3Vector,
            constant=unreal.LinearColor(*rgb),
        ),
        "",
        prop,
    )


def number(mat, prop, value):
    lib.connect_material_property(
        node(mat, unreal.MaterialExpressionConstant, r=value), "", prop
    )


def water(name, code, *white, two_sided=False, soft=0):
    """White water in the air: translucent, lit by the light of the place."""
    mat = new_material(name)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property(
        "translucency_lighting_mode",
        unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL,
    )
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("two_sided", two_sided)
    pins = {"Local": local(mat), "Old": datum(mat, 0), "Seed": datum(mat, 1)}
    if "Thick" in code:
        pins["Thick"] = scalar(mat, "Thick", 0.32)
    # Near the lens it fades out: there a drop is a blot, and a sheet a wall with an edge.
    pins["Far"] = node(mat, unreal.MaterialExpressionPixelDepth)
    before, value = code.rsplit("return ", 1)
    shape = custom(mat, f"{before}return smoothstep(60, 150, Far) * {value}", 1, pins)
    if soft:  # cm over which it fades into the sea, instead of being cut by it
        fade = node(mat, unreal.MaterialExpressionDepthFade, fade_distance_default=soft)
        link(shape, fade, "Opacity")
        shape = fade
    lib.connect_material_property(shape, "", Prop.MP_OPACITY)
    colour(mat, Prop.MP_BASE_COLOR, *white)
    # The sky through the drops, in nits on a clear day: without it, the shaded side was brown smoke.
    day = {"Day": scalar(mat, "Day", 0)}
    sky = custom(mat, "return float3(1500, 1850, 2150) * Day;", 3, day)
    lib.connect_material_property(sky, "", Prop.MP_EMISSIVE_COLOR)
    finish(mat)


def bubbles():
    mat = new_material("M_Bubble")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    lib.connect_material_property(
        custom(mat, BUBBLE, 1, {"Local": local(mat)}), "", Prop.MP_OPACITY_MASK
    )
    glow = custom(
        mat, "return float3(2300, 3700, 3900) * Day;", 3, {"Day": scalar(mat, "Day", 1)}
    )
    lib.connect_material_property(glow, "", Prop.MP_EMISSIVE_COLOR)
    finish(mat)


def under():
    mat = new_material("M_Under")
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    mat.set_editor_property(
        "blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_BEFORE_DOF
    )
    ids = unreal.SceneTextureId
    scene = node(
        mat,
        unreal.MaterialExpressionSceneTexture,
        scene_texture_id=ids.PPI_POST_PROCESS_INPUT0,
    )
    depth = node(
        mat, unreal.MaterialExpressionSceneTexture, scene_texture_id=ids.PPI_SCENE_DEPTH
    )
    place = node(mat, unreal.MaterialExpressionScreenPosition)
    time = node(mat, unreal.MaterialExpressionTime)
    film = {"Uv": place, "Time": time, "Film": scalar(mat, "Film", 0)}
    link(custom(mat, FILM, 2, film), scene, "UVs")
    look = custom(
        mat,
        UNDER.replace("Depth / 100", "Depth.r / 100").replace("Scene", "Scene.rgb"),
        3,
        {
            "Scene": (scene, "Color"),
            "Depth": (depth, "Color"),
            "Eye": node(mat, unreal.MaterialExpressionCameraVectorWS),
            "Camera": node(mat, unreal.MaterialExpressionCameraPositionWS),
            "Time": time,
            "Uv": place,
            "Glass": scalar(mat, "Glass", 0.8),
            "Pixel": node(mat, unreal.MaterialExpressionPixelPosition)
            if hasattr(unreal, "MaterialExpressionPixelPosition")
            else node(mat, unreal.MaterialExpressionScreenPosition),
            "Level": scalar(mat, "Level", 2),
            "Glow": scalar(mat, "Glow", 7000),
            "Sun": vector(mat, "Sun", 0.5, 0.3, 0.7, 0),
        },
    )
    lib.connect_material_property(look, "", Prop.MP_EMISSIVE_COLOR)
    finish(mat)


def fish():
    mat = new_material("M_Fish")
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("used_with_nanite", True)
    mat.set_editor_property("two_sided", True)
    skin = custom(mat, FISH, 3, {"Local": local(mat)})
    lib.connect_material_property(skin, "", Prop.MP_BASE_COLOR)
    number(mat, Prop.MP_METALLIC, 0.35)
    number(mat, Prop.MP_ROUGHNESS, 0.3)
    finish(mat)
    mesh = unreal.EditorAssetLibrary.load_asset("/Game/Generated/SM_Fish")
    mesh.set_material(0, mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mesh)


def sign(name, code, blend, *rgb):
    mat = new_material(name)
    mat.set_editor_property("blend_mode", blend)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    pins = {
        "Local": local(mat),
        "Strength": datum(mat, 0),
        "Seed": datum(mat, 1),
        "Time": node(mat, unreal.MaterialExpressionTime),
    }
    lib.connect_material_property(custom(mat, code, 1, pins), "", Prop.MP_OPACITY)
    # Nothing shines by itself: Day is the light there is, and without it this would be a lamp.
    glow = custom(mat, f"return float3{rgb} * Day;", 3, {"Day": scalar(mat, "Day", 1)})
    lib.connect_material_property(glow, "", Prop.MP_EMISSIVE_COLOR)
    finish(mat)


def glint():
    """Bare silver, lit by the sun, the clouds' shadows and the sky like everything else."""
    mat = new_material("M_FishGlint")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("dither_opacity_mask", True)
    mat.set_editor_property("tangent_space_normal", False)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    seed = datum(mat, 1)
    shape = custom(mat, GLINT, 1, {"Local": local(mat), "Strength": datum(mat, 0)})
    lib.connect_material_property(shape, "", Prop.MP_OPACITY_MASK)
    lib.connect_material_property(
        custom(mat, FLANK, 3, {"Seed": seed}), "", Prop.MP_NORMAL
    )
    colour(mat, Prop.MP_BASE_COLOR, 0.78, 0.83, 0.84)
    number(mat, Prop.MP_METALLIC, 0.5)
    number(mat, Prop.MP_ROUGHNESS, 0.42)
    finish(mat)


def link(source, target, pin):
    if not lib.connect_material_expressions(source, "", target, pin):
        raise RuntimeError(f"no pin {pin} in {target}")


def flock():
    """The feathers of gannet.py on wings that the game bends, bird by bird."""
    fresh("M_GannetFlock")
    mat = assets.duplicate_asset(f"{DIR}/M_Gannet", f"{DIR}/M_GannetFlock")
    # Room for Nanite to cull: a wingtip moves 80 cm, and far birds are drawn larger.
    mat.set_editor_property("max_world_position_offset_displacement", 200)
    rest = node(mat, unreal.MaterialExpressionPreSkinnedPosition)
    moves = []
    for first in (0, 5):  # now, and in the last picture
        numbers = {n: datum(mat, first + i) for i, n in enumerate("ABCD")}
        numbers["Look"] = datum(mat, first + 4)
        code = "float4 Pose = float4(A, B, C, D);" + WINGS
        moves.append(custom(mat, code, 3, {"P": rest, **numbers}))
    both = node(mat, unreal.MaterialExpressionPreviousFrameSwitch)
    link(moves[0], both, "Current Frame")
    link(moves[1], both, "Previous Frame")
    world = node(
        mat,
        unreal.MaterialExpressionTransform,
        transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE,
        transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD,
    )
    link(both, world, "")
    lib.connect_material_property(world, "", Prop.MP_WORLD_POSITION_OFFSET)
    finish(mat)


water("M_Mist", MIST, 0.9, 0.92, 0.93, soft=25)
water("M_Drop", DROP, 0.92, 0.95, 0.96)
water("M_Thread", THREAD, 0.95, 0.96, 0.97)
water("M_Crown", CROWN, 0.82, 0.88, 0.9, two_sided=True, soft=10)
bubbles()
under()
fish()
sign("M_FishDark", DARK, unreal.BlendMode.BLEND_TRANSLUCENT, 6, 45, 60)
glint()
flock()
unreal.log("arela: life generated")
