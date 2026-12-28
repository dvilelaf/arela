"""Creates the materials of the sky in /Game/Generated: M_Cloud, M_SkyDome, M_Rain, M_Showers and M_Lamp.

Run by scripts/ue-build. ArelaSky.cpp paints the textures and moves the parameters; docs/sky.md explains
the whole. Unreal's frame: x north, y east, z up, centimetres.
"""

import unreal

DIR = "/Game/Generated"
lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
OUTPUT = unreal.CustomMaterialOutputType
PROP = unreal.MaterialProperty

# What a column of air holds. Map (38 km a side): R clouds, evenly spread from 0 to 1, so that the share of
# sky covered is just a threshold; G tops; B showers, evenly spread too.
#   Move: metres blown (north, east), metres the small noise has risen
#   Form: height of the base, thickness, how much of a flat sheet it is (0 towers, 1 sheet), extinction (1/m)
#   Fill: share covered, share under showers, bite of the small noise, lean of the rain (m per m of fall)
#   Lean: direction in which the rain falls (north, east), strength of the cap on the mountains
COLUMN = """
struct C {
  float4 at(Texture2D m, SamplerState s, float2 p, float mip) {
    float4 a = m.SampleLevel(s, p / 38000, mip);
    float4 b = m.SampleLevel(s, float2(p.y, -p.x) / 61000 + 0.31, mip);
    a.x = lerp(a.x, b.x, 0.28);
    // The mean of two even spreads is not even: put it back.
    a.x = smoothstep(0.08, 0.92, a.x);
    return a;
  }
  // The cloud that the wet north-easterly hangs on the ridge of A Capelada, and spills behind it.
  float ridge(float2 p) {
    float2 a = float2(-800, 700), b = float2(-3300, -1800), e = float2(-6900, -3700);
    float2 u = b - a, v = e - b;
    float2 n = p - a - u * saturate(dot(p - a, u) / dot(u, u));
    float2 f = p - b - v * saturate(dot(p - b, v) / dot(v, v));
    float2 d = dot(n, n) < dot(f, f) ? n : f;
    float side = dot(d, float2(0.6, -0.8)); // positive to the sea
    return exp(-dot(d, d) / (side > 0 ? 850000 : 900000)) * smoothstep(1300, -600, dot(p - a, normalize(a - e)));
  }
} c;
float3 p = P / 100;
float2 q = p.xy - Move.xy;
"""

# x: is there anything here, y: depth into the cloud 0..1, w: height of the tops.
SKIP = (
    COLUMN
    + """
float up = Altitude / 100;
float4 m = c.at(Map, MapSampler, q, 2.3); // the small shapes are for the noise: here they would be curtains
float edge = 1 - Fill.x * lerp(0.86, 1.12, Form.z);
float deep = saturate((m.x - edge) / 0.4 + 0.12 * Form.z * Fill.x);
float top = Form.y * lerp((0.22 + 0.78 * deep) * (0.55 + 0.9 * m.y), 0.75 + 0.5 * m.y, Form.z);
bool cloud = deep > 0 && up > Form.x - 60 && up < Form.x + top;
if (Lean.z > 0 && up > 400 && up < 900) {
  float on = c.ridge(p.xy) * Lean.z * (0.65 + 0.7 * m.y);
  if (on > 0.12 && !cloud) return float4(1, -on, 0, 1);
}
return float4(cloud, cloud ? deep : 0, 0, max(top, 1));
"""
)

DENSITY = (
    COLUMN
    + """
float up = Altitude / 100;
float away = length(P - Eye) / 100;
// Detail smaller than a traced pixel is only grain: read a coarser copy.
float foot = max(away * 0.0022, Shadow / 100 * 0.05);
float mip = clamp(log2(foot / 48), 0, 4), fine = clamp(log2(foot / 10), 0, 4);
float total = 0;
float open = 1; // hollows are darker: with the same light everywhere a cloud looks like clay
if (Skip.y > 0) {
  float h = (up - Form.x) / Skip.w;
  float3 n = float3(q, up - Move.z) / float3(5200, 5200, lerp(4200, 3000, Form.z));
  float big = Shape.SampleLevel(ShapeSampler, n, mip).x;
  h += (big - 0.5) * 0.30 * (1 - Form.z); // bellies under the towers
  // Flat dark base, round top; a sheet keeps its body up to a softer top.
  float swell = Map.SampleLevel(MapSampler, q / 21000, 1).y - 0.5; // bellies of a closed sky
  h += swell * 0.5 * Form.z + (Map.SampleLevel(MapSampler, q.yx / 11000, 2).y - 0.5) * 0.22;
  float ragged = (Map.SampleLevel(MapSampler, q / 9000, 2).x - 0.5) * 0.12;
  float tower = saturate((h + ragged) / 0.10) * pow(saturate((1 - h) / 0.85), 0.55);
  float sheet = saturate((h + ragged) / 0.16) * saturate((1 - h) / 0.45);
  float body = lerp(tower, sheet, Form.z) * saturate(Skip.y * lerp(3.4, 2.4, Form.z));
  float d = saturate((big - (1 - body)) / max(body, 0.05) * 1.35);
  if (d > 0) {
    float3 e = float3(q * 1.07, up - Move.z * 2.2) / 640;
    float small = Detail.SampleLevel(DetailSampler, e, fine).x * 0.62
                + Detail.SampleLevel(DetailSampler, e * 2.9 + 0.37, clamp(log2(foot / 3.4), 0, 5)).x * 0.38;
    small = smoothstep(0.2, 0.75, small);
    float wisp = lerp(small, 1 - small, saturate(h * 3)); // torn below, billows above
    d = saturate((d - wisp * Fill.z * (1 - d * 0.6)) / (1 - wisp * Fill.z * 0.8));
    // The base hangs in rags of up to a sixth of the cloud: a flat one looks like clay.
    d *= saturate((h + ragged - 0.17 * small * (1 - 0.5 * Form.z)) / 0.12);
    open = lerp(0.82, 1.08, small) * lerp(0.8, 1.15, big);
  }
  // Thin at the edges and in the little puffs: hard ones hang in the air like stones, with a bright line around.
  float puff = lerp(0.3, 1, saturate(max(Skip.y * 3.5, Form.z)));
  total = pow(d, lerp(1.7, 1, Form.z)) * puff * lerp(0.55, 1.15, saturate(h)) * Form.w;
}
if (Skip.y < 0) {
  // The cap: smooth on top like water over a weir, torn underneath.
  float3 n = float3(p.xy - Move.xy * 0.5, up) / float3(1500, 1500, 900);
  float big = Shape.SampleLevel(ShapeSampler, n, mip).x;
  float small = Detail.SampleLevel(DetailSampler, float3(p.xy - Move.xy * 0.7, up) / 520, fine + 1).x;
  float roof = 470 + 300 * saturate(-Skip.y) + 60 * (big - 0.5);
  float d = saturate((roof - up) / 110) * saturate((up - 440 - 130 * small) / 90);
  total = saturate(d * 1.5 - small * 0.35) * saturate(-Skip.y * 2.5 - 0.4 * (1 - big)) * 0.03;
  total *= smoothstep(150, 600, away); // rags beside the camera are only grain
}
if (Form.x < 100) total *= smoothstep(300, 1800, away + max(up - 200, 0) * 20);
return float2(total, open);
"""
)

DOME = """
float3 d = -V;
float px = max(length(fwidth(d)), 1e-5);
float3 light = Sky + min(Disk, Limit);
float low = smoothstep(-0.02, 0.10, d.z);

// Moon: a lit ball with its seas. Light comes from where the sun really is.
float3 mz = Moon.xyz;
float3 mx = normalize(cross(float3(0, 0, 1), mz)), my = cross(mz, mx);
float2 disc = float2(dot(d, mx), dot(d, my)) / Moon.w;
float r2 = dot(disc, disc);
float ball = 0;
if (dot(d, mz) > 0 && r2 < 1.2) {
  float3 n = mx * disc.x + my * disc.y - mz * sqrt(max(1 - r2, 0));
  float lit = smoothstep(-0.05, 0.25, dot(n, Sun.xyz));
  float2 u = disc * 0.23 + 0.37;
  float seas = Map.SampleLevel(MapSampler, u, 2).x * 0.65 + Map.SampleLevel(MapSampler, u * 2.7, 1).x * 0.35;
  ball = smoothstep(1, 1 - 2 * px / Moon.w, sqrt(r2));
  light += ball * (lit * lerp(0.42, 1, smoothstep(0.3, 0.62, seas)) + 0.004) * MoonLight.rgb;
}
float halo = exp(-acos(clamp(dot(d, mz), -1, 1)) * 26) * 0.012 + exp(-acos(clamp(dot(d, mz), -1, 1)) * 7) * 0.0016;
light += halo * MoonLight.rgb * MoonLight.a;

// Stars, fixed to the sky and not to the ground.
if (Night > 0.001) {
  float3 s = float3(dot(d, EastX.xyz), dot(d, EastY.xyz), dot(d, EastZ.xyz)); // equatorial frame
  float3 stars = 0;
  for (int k = 0; k < 2; ++k) {
    float grid = k ? 95 : 42;
    float3 g = s * grid, i = floor(g);
    float3 h = frac(i * float3(0.1031, 0.1030, 0.0973) + k * 0.17);
    h += dot(h, h.yxz + 33.33);
    h = frac((h.xxy + h.yxx) * h.zyx);
    float3 at = normalize(i + 0.2 + 0.6 * h);
    float size = max(px * 0.75, 0.00045);
    float a = length(s - at) / size;
    float power = pow(frac(h.x * 57.3 + h.y * 11.7), k ? 9 : 16) * (k ? 0.20 : 0.9);
    float blink = 1 + 0.35 * (1 - d.z) * sin(Clock * (5 + 6 * h.z) + h.x * 60);
    stars += exp(-a * a) * power * blink * lerp(float3(1, 0.82, 0.66), float3(0.72, 0.84, 1), h.z);
  }
  for (int b = 0; b < 40; ++b) {
    float4 t = Stars.Load(int3(b, 0, 0));
    float a = length(s - t.xyz) / max(px * 0.95, 0.0006);
    stars += exp(-a * a) * t.w;
  }
  // The Milky Way.
  float3 pole = float3(-0.8677, -0.1981, 0.4560), core = float3(-0.0549, -0.8734, -0.4838);
  float across = dot(s, pole), along = 0.5 + 0.5 * dot(s, core);
  float cloud = Shape.SampleLevel(ShapeSampler, s * 1.3, 0).x * 0.6 + Shape.SampleLevel(ShapeSampler, s * 4.1, 0).x * 0.4;
  float rift = smoothstep(0.42, 0.62, cloud);
  float way = exp(-across * across / 0.03) * (0.25 + 0.75 * along * along) * (0.35 + 0.9 * rift);
  stars += way * 0.05 * float3(0.85, 0.92, 1);
  light += (stars * low * (1 - ball) + float3(0.010, 0.014, 0.022) * (0.6 + 0.4 * (1 - saturate(d.z)))) * Night;
}

// High ice clouds: combed fibres 9 km up, lit by the sun long after it has set down here.
if (Ice.x > 0.001 && d.z > 0.01) {
  float2 g = At.xy / 100 - Ice.yz;
  float2 along = Comb.xy, side = float2(-Comb.y, Comb.x);
  float2 f = float2(dot(g, along), dot(g, side));
  f.y += 5200 * sin(f.x / 52000); // the wind up there bends slowly
  // Patches some 60 km wide, each made of parallel threads whose heads curl a little aside.
  float2 patch = f / float2(260000, 170000) + 0.13;
  float veil = smoothstep(0.45, 0.95, Map.SampleBias(MapSampler, patch, 4).y);
  float head = frac(f.x / 38000 + 0.35 * sin(f.y / 21000));
  f.y += 2600 * pow(saturate(head * 1.6 - 0.9), 2) * saturate((1 - head) * 8);
  float hair = Map.SampleBias(MapSampler, f / float2(700000, 34000), 1.5).y * 0.45
             + Map.SampleBias(MapSampler, f / float2(520000, 13000) + 0.4, 1).y * 0.33
             + Map.SampleBias(MapSampler, f / float2(300000, 5200) + 0.7, 0.5).y * 0.22;
  float tau = veil * (0.10 + smoothstep(0.32, 0.95, hair)) * Ice.x * 0.34;
  tau *= smoothstep(0.03, 0.3, d.z);
  float a = 1 - exp(-tau);
  float s = dot(d, Sun.xyz);
  float phase = 0.055 + 0.32 * pow(saturate(s), 18) + 0.09 * pow(saturate(s), 3);
  light = lerp(light, light * 0.25 + Lit * phase + Ambient * 0.9, a);
}
return light;
"""

# Where the view meets the level of the high clouds.
ICE_AT = "float3 d = -V; return Eye + d * (900000 / max(d.z + 0.03, 0.03));"

# Curtains of rain under the clouds, from 3.4 km to 30 km away. Close by, the haze and the drops around the
# camera are the rain.
#   Air: strength, share of the sun that the clouds let through
SHOWERS = (
    COLUMN
    + """
float3 d = -V, eye = Eye / 100;
float end = min(Depth / 100 / max(dot(d, View.ViewForward), 0.01), 30000);
float edge = 1 - Fill.x * lerp(0.86, 1.12, Form.z), closed = 1 - Air.y;
// In a storm the rain also hides the base of the far clouds, or their edge is a ruled line.
float roof = Form.x + 80 + 600 * closed;
// Only between the sea and the clouds.
if (d.z > 0) end = min(end, (roof - eye.z) / max(d.z, 1e-4));
float light = 1, white = 0;
for (float t = 3400; t < end; t *= 1.045) {
  float step = min(t * 0.045, end - t);
  float3 at = eye + d * (t + 0.5 * step);
  float fall = roof - at.z;
  float2 r = at.xy - Move.xy + Lean.xy * fall * Fill.w;
  float4 m = c.at(Map, MapSampler, r, 2);
  float rain = smoothstep(1 - Fill.y, 1, m.z) * smoothstep(edge - 0.1, edge + 0.4, m.x) * 1.6;
  rain = max(rain, 0.6 * closed); // a storm leaves no gap over the horizon
  if (rain < 0.01 || fall < 0) continue;
  float mip = max(log2(step / 12), 1);
  float veil = Map.SampleLevel(MapSampler, r / 2900, mip).x * Map.SampleLevel(MapSampler, r.yx / 7100, mip).x;
  float k = smoothstep(3500, 9000, t) * rain * (0.15 + 1.9 * veil) * lerp(0.00065, 0.0016, Fill.y * 2.5)
          * smoothstep(0, lerp(300, 900, closed), fall) * smoothstep(-250, 700, at.z); // it dries up on its way down
  float part = light * (1 - exp(-k * step));
  light -= part;
  white += part * exp(-t * Air.y / 11000); // on a clear day the haze in front hides the far ones
}
// Under a closed sky the curtains are as grey as the haze.
float3 glow = Ambient * lerp(float3(0.27, 0.24, 0.22), 0.75, Air.y) + Lit * Air.y * (0.03 + 0.30 * pow(saturate(dot(d, Sun.xyz)), 8));
return float4(glow, white * Air.x);
"""
)

# Falling drops on a tall cylinder around the camera, whose axis is the path of the drops past it.
RAIN = """
float lanes = 1100;
float2 g = float2(UV.x * lanes, UV.y * 32); // streaks of half a metre: what a drop falls in a frame
float lane = floor(g.x);
float3 h = frac(float3(lane * 0.1031, lane * 0.1130, lane * 0.0973));
h += dot(h, h.yzx + 33.33);
float2 r = frac((h.xy + h.yz) * h.zx);
float y = g.y * (0.7 + 0.6 * r.x) + Fall * (0.8 + 0.4 * r.y) + r.x * 17;
float cell = floor(y);
float w = frac(sin(cell * 12.9898 + lane * 78.233) * 43758.5453);
float drop = smoothstep(0, 0.3, frac(y)) * smoothstep(0.7, 0.3, frac(y));
float thin = smoothstep(0.5, 0.1, abs(frac(g.x) - 0.3 - 0.4 * w));
float a = drop * thin * step(1 - Amount * 0.3, w);
// Drops that come straight at the eye are not seen as lines.
float slant = length(cross(V, Axis.xyz));
return a * smoothstep(0.55, 0.95, slant) * smoothstep(0, 0.25, UV.y) * smoothstep(1, 0.75, UV.y) * 0.2;
"""

# A light far away is a point: never smaller than about a pixel and a half on screen.
LAMP_SIZE = """
float away = length(Middle - Eye);
return normalize(Local + 1e-4) * max(away * 0.0009 * Size - 50, 0);
"""
LAMP = """
float f = saturate(dot(N, V));
return Colour * pow(f, 3) * Power;
"""


def node(mat, cls, **properties):
    made = lib.create_material_expression(mat, cls, -900, 0)
    for name, value in properties.items():
        made.set_editor_property(name, value)
    return made


def join(source, output, target, pin):
    if not lib.connect_material_expressions(source, output, target, pin):
        raise RuntimeError(f"cannot connect {pin}")


def show(source, output, prop):
    if not lib.connect_material_property(source, output, prop):
        raise RuntimeError(f"cannot connect {prop}")


def custom(mat, code, output, inputs):
    """inputs: name -> expression, or (expression, output)."""
    made = node(mat, unreal.MaterialExpressionCustom, code=code, output_type=output)
    pins = []
    for name in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    made.set_editor_property("inputs", pins)
    for name, source in inputs.items():
        join(*(source if isinstance(source, tuple) else (source, "")), made, name)
    return made


def flat(mat, name):
    return node(
        mat,
        unreal.MaterialExpressionTextureObjectParameter,
        parameter_name=name,
        texture=unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"),
    )


def solid(mat, name):
    return node(
        mat,
        unreal.MaterialExpressionTextureObjectParameter,
        parameter_name=name,
        texture=unreal.load_asset("/Engine/EngineResources/DefaultVolumeTexture"),
        sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
    )


def four(mat, name):
    """All four numbers of a vector parameter."""
    data = node(mat, unreal.MaterialExpressionVectorParameter, parameter_name=name)
    whole = node(mat, unreal.MaterialExpressionAppendVector)
    join(data, "", whole, "A")
    join(data, "A", whole, "B")
    return whole


def number(mat, name):
    return node(mat, unreal.MaterialExpressionScalarParameter, parameter_name=name)


def cloud(mat):
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_VOLUME)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("used_with_volumetric_cloud", True)
    where = node(mat, unreal.MaterialExpressionCloudSampleAttribute)
    common = {
        "P": node(mat, unreal.MaterialExpressionWorldPosition),
        "Altitude": (where, "Altitude"),
        "Map": flat(mat, "Map"),
        **{name: four(mat, name) for name in ("Move", "Form", "Fill", "Lean")},
    }
    skip = custom(mat, SKIP, OUTPUT.CMOT_FLOAT4, common)
    out = node(
        mat,
        unreal.MaterialExpressionVolumetricAdvancedMaterialOutput,
        const_phase_g=0.64,
        const_phase_g2=-0.25,
        const_phase_blend=0.42,
        multi_scattering_approximation_octave_count=1,
        const_multi_scattering_contribution=0.6,
        const_multi_scattering_occlusion=0.45,
        const_multi_scattering_eccentricity=0.35,
        ground_contribution=False,
        gray_scale_material=False,
        ray_march_volume_shadow=True,
    )
    pins = [str(n) for n in lib.get_material_expression_input_names(out)]
    join(skip, "", out, next(n for n in pins if "onservative" in n))
    again = node(mat, unreal.MaterialExpressionVolumetricAdvancedMaterialInput)
    density = custom(
        mat,
        DENSITY,
        OUTPUT.CMOT_FLOAT2,
        {
            **common,
            "Skip": (again, "ConservativeDensity as Float4"),
            "Shadow": (where, "ShadowSampleDistance"),
            "Eye": node(mat, unreal.MaterialExpressionCameraPositionWS),
            "Shape": solid(mat, "Shape"),
            "Detail": solid(mat, "Detail"),
        },
    )
    for code, prop in (
        ("return A.x;", PROP.MP_SUBSURFACE_COLOR),
        ("return A.y;", PROP.MP_AMBIENT_OCCLUSION),
    ):
        show(custom(mat, code, OUTPUT.CMOT_FLOAT1, {"A": density}), "", prop)
    # A base gets the grey light of the whole sky, not only the blue of the zenith.
    white = custom(
        mat,
        "return lerp(float3(1, 0.90, 0.78), float3(1, 0.97, 0.93), smoothstep(0.1, 0.7, (Altitude / 100 - Form.x) / Skip.w)) * lerp(0.75, 1, saturate(A.y));",
        OUTPUT.CMOT_FLOAT3,
        {
            "Altitude": (where, "Altitude"),
            "A": density,
            "Form": common["Form"],
            "Skip": (again, "ConservativeDensity as Float4"),
        },
    )
    show(white, "", PROP.MP_BASE_COLOR)


def dome(mat):
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("is_sky", True)
    mat.set_editor_property("two_sided", True)
    view = node(mat, unreal.MaterialExpressionCameraVectorWS)
    eye = node(mat, unreal.MaterialExpressionCameraPositionWS)
    at = custom(mat, ICE_AT, OUTPUT.CMOT_FLOAT3, {"V": view, "Eye": eye})
    lit = node(mat, unreal.MaterialExpressionSkyAtmosphereLightIlluminance)
    join(at, "", lit, str(lib.get_material_expression_input_names(lit)[0]))
    vectors = ("Moon", "MoonLight", "Sun", "EastX", "EastY", "EastZ", "Ice", "Comb")
    show(
        custom(
            mat,
            DOME,
            OUTPUT.CMOT_FLOAT3,
            {
                "V": view,
                "Sky": node(mat, unreal.MaterialExpressionSkyAtmosphereViewLuminance),
                "Disk": node(
                    mat, unreal.MaterialExpressionSkyAtmosphereLightDiskLuminance
                ),
                "Ambient": node(
                    mat,
                    unreal.MaterialExpressionSkyAtmosphereDistantLightScatteredLuminance,
                ),
                "Lit": lit,
                "At": at,
                "Map": flat(mat, "Map"),
                "Stars": flat(mat, "Stars"),
                "Shape": solid(mat, "Shape"),
                "Limit": number(mat, "Limit"),
                "Night": number(mat, "Night"),
                "Clock": number(mat, "Clock"),
                **{name: four(mat, name) for name in vectors},
            },
        ),
        "",
        PROP.MP_EMISSIVE_COLOR,
    )


def rain(mat):
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    drops = custom(
        mat,
        RAIN,
        OUTPUT.CMOT_FLOAT1,
        {
            "UV": node(mat, unreal.MaterialExpressionTextureCoordinate),
            "V": node(mat, unreal.MaterialExpressionCameraVectorWS),
            "Axis": four(mat, "Axis"),
            "Fall": number(mat, "Fall"),
            "Amount": number(mat, "Amount"),
        },
    )
    show(drops, "", PROP.MP_OPACITY)
    glow = node(
        mat, unreal.MaterialExpressionSkyAtmosphereDistantLightScatteredLuminance
    )
    show(glow, "", PROP.MP_EMISSIVE_COLOR)


def showers(mat):
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    # The haze in front colours them, whatever its light: with a grey of their own they were a dark band over
    # the horizon while a storm came in.
    mat.set_editor_property("use_translucency_vertex_fog", True)
    mat.set_editor_property("compute_fog_per_pixel", True)
    eye = node(mat, unreal.MaterialExpressionCameraPositionWS)
    lit = node(mat, unreal.MaterialExpressionSkyAtmosphereLightIlluminance)
    join(eye, "", lit, str(lib.get_material_expression_input_names(lit)[0]))
    veil = custom(
        mat,
        SHOWERS,
        OUTPUT.CMOT_FLOAT4,
        {
            "P": node(mat, unreal.MaterialExpressionWorldPosition),
            "V": node(mat, unreal.MaterialExpressionCameraVectorWS),
            "Eye": eye,
            "Depth": node(mat, unreal.MaterialExpressionSceneDepth),
            "Map": flat(mat, "Map"),
            "Lit": lit,
            "Ambient": node(
                mat,
                unreal.MaterialExpressionSkyAtmosphereDistantLightScatteredLuminance,
            ),
            **{
                name: four(mat, name)
                for name in ("Move", "Form", "Fill", "Lean", "Air", "Sun")
            },
        },
    )
    show(
        custom(mat, "return A.rgb;", OUTPUT.CMOT_FLOAT3, {"A": veil}),
        "",
        PROP.MP_EMISSIVE_COLOR,
    )
    show(
        custom(mat, "return A.a;", OUTPUT.CMOT_FLOAT1, {"A": veil}), "", PROP.MP_OPACITY
    )


def lamp(mat):
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    size = custom(
        mat,
        LAMP_SIZE,
        OUTPUT.CMOT_FLOAT3,
        {
            "Middle": node(mat, unreal.MaterialExpressionObjectPositionWS),
            "Eye": node(mat, unreal.MaterialExpressionCameraPositionWS),
            "Local": node(mat, unreal.MaterialExpressionVertexNormalWS),
            "Size": number(mat, "Size"),
        },
    )
    show(size, "", PROP.MP_WORLD_POSITION_OFFSET)
    colour = node(mat, unreal.MaterialExpressionVectorParameter, parameter_name="Tint")
    show(
        custom(
            mat,
            LAMP,
            OUTPUT.CMOT_FLOAT3,
            {
                "N": node(mat, unreal.MaterialExpressionVertexNormalWS),
                "V": node(mat, unreal.MaterialExpressionCameraVectorWS),
                "Colour": colour,
                "Power": number(mat, "Power"),
            },
        ),
        "",
        PROP.MP_EMISSIVE_COLOR,
    )


def material(name, build):
    path = f"{DIR}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    mat = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    build(mat)
    lib.recompile_material(mat)
    assets.save_asset(path)


material("M_Cloud", cloud)
material("M_SkyDome", dome)
material("M_Rain", rain)
material("M_Showers", showers)
material("M_Lamp", lamp)
unreal.log("arela: sky generated")
