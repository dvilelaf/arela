"""Creates the materials of the sea in /Game/Generated: M_Sea, M_SeaFoam, M_Spray and M_SeaCheck.

Run by Scripts/generate.py. ArelaSea.cpp makes the mesh and feeds the textures; docs/sea.md explains
the whole and docs/shore.md the swell. Everything here is in metres and in the core frame (x east, y
north), relative to an anchor
near the camera; only the outputs are in Unreal's frame.
"""

from pathlib import Path

import unreal

DIR = "/Game/Generated"
lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

# Of the Sea texture, kColumns in ArelaSea.cpp. No count that is read from it may pass this: a wrong one, from
# memory that nobody had filled, was a loop without end, and the card hung.
COLUMNS = 96

# Rows of the Sea texture, written by AArelaSea::FillData:
#   0  k.x, k.y, amplitude, steepness * amplitude / k      one wave per column, the swell first
#   1  phase now, phase in the last frame, omega, k
#   2, 3  first and second row of the transform from metres to the coordinates of a tiled texture
#   4  the numbers named below
#   5  centre of each level of the grid, how much of it has turned into the next, cell in the mesh
#   6  k.x, k.y, amplitude, 256ths of steepness + phase in turns: a wave in one read, for the pixels
#   7  the wake (arela/wake.h), newest first: water under the left tip and under the right one
#   8  age, strength of the ripples, foam of the left tip, foam of the right one
#   9  circle around each group of eight of its segments, and how many of them
#   10, 11, 12  the bird as rods, for its reflection: end and radius, other end and radius, paleness of both


def waves(wave):
    """The struct that reads all of them. wave: how it gives a wave of the swell to shore.hlsl."""
    here = Path(__file__)
    parts = ("shore_read.hlsl", "shore.hlsl")
    shore = "\n".join(here.with_name(name).read_text() for name in parts)
    return WAVES.replace("SHORE", shore).replace("WAVE", wave)


WAVES = """
struct S {
  Texture2D<float4> t, tiles, atlas, noise;
  SamplerState edges, wrap;
  float2 Ahead, Rank, Grain;
  float Pulse, Usual;
  float cell, ago;     // m, of the grid here; s before now, for the foam
  int which;           // 1 for the last frame
  float level;         // mip map of the pattern
  float4 wave(int i) { WAVE }
  float4 pattern(float2 uv) { return noise.SampleLevel(wrap, uv, level); }
SHORE
  float4 n(int i) { return t.Load(int3(i, 4, 0)); }
  int many(float count) { return clamp(count, 0, COLUMNS); }
  float2 tile(int i, float2 p) {
    float4 u = t.Load(int3(i, 2, 0)), v = t.Load(int3(i, 3, 0));
    return float2(dot(p, u.xy) + u.z, dot(p, v.xy) + v.z);
  }
  // Slopes read from a tile turned like tile i, back in the core frame.
  float2 back(int i, float2 s) {
    float2 u = normalize(t.Load(int3(i, 2, 0)).xy);
    return float2(u.x * s.x - u.y * s.y, u.y * s.x + u.x * s.y);
  }
  // The sums of the swell go from the vertices to the pixels without the phase of the main wave: what
  // is left changes over hundreds of metres, so it can be interpolated whatever the size of the cells.
  float main(float2 p) { return Pulse * Pulse / 9.81 * (Land.z + dot(p, Ahead)); }
  float2 turned(float2 v, float angle) {
    float sn, cs;
    sincos(angle, sn, cs);
    return float2(v.x * cs - v.y * sn, v.x * sn + v.y * cs);
  }
  // The same sum as arela::Ocean::displacement. Waves shorter than a few cells of the grid fade out.
  float3 move(float2 p, float spacing) {
    field(p);
    cell = spacing * max(length(More.xy), 1); // the swell shortens near land
    swell(p, Land.z, many(n(2).w));
    surf(p, Land, More);
    float3 d = 0;
    int count = many(n(1).x);
    for (int i = many(n(2).w); i < count; ++i) {
      float4 a = t.Load(int3(i, 0, 0)), b = t.Load(int3(i, 1, 0));
      float s, c;
      sincos(dot(a.xy, p) + b[which], s, c);
      d += float3(a.xy * a.w * c, a.z * s) * smoothstep(3, 6, 6.2832 / b.w / spacing);
    }
    d *= wind(Land.x, Land.y, More.w);
    d.z += Height;
    return d;
  }
} s;
s.t = Sea;
s.tiles = ShoreTiles;
s.atlas = Shore;
s.edges = ShoreSampler;
s.noise = Noise;
s.wrap = NoiseSampler;
s.Ahead = s.n(2).xy;
s.Pulse = s.n(2).z;
s.Rank = s.n(3).xy;
s.Usual = s.n(3).w;
s.Grain = s.n(10).xy;
s.cell = 1e-3;
s.ago = s.level = 0;
s.which = 0;
"""

# From the exact rows, faded by the grid: for the vertices.
VERTEX = """
    float4 a = t.Load(int3(i, 0, 0)), b = t.Load(int3(i, 1, 0));
    return float4(a.xy, a.z * smoothstep(3, 6, 6.2832 / (b.w * cell)), b[which]);
"""
# At another moment: for the foam.
MOMENT = """
    float4 a = t.Load(int3(i, 0, 0)), b = t.Load(int3(i, 1, 0));
    return float4(a.xyz, b.x + b.z * ago);
"""
# The textures that the struct needs.
FIELD = ["Sea", "ShoreTiles", "Shore", "Noise"]

# G = column and row of the vertex, L = level and whether it borders the finer level.
GRID = (
    waves(VERTEX)
    + """
float4 cam = s.n(0);
int level = round(L.x);
float cell = cam.w * exp2(level);
float4 own = s.t.Load(int3(level, 5, 0));
float2 corner = own.xy, g = G;
if (L.y > 0.5) g += (s.t.Load(int3(level - 1, 5, 0)).xy - corner) / cell;
float2 p = corner + g * cell;
float2 away = abs(p - cam.xy);
float far = max(away.x, away.y) / cell;
// Towards the outer edge the odd vertices slide onto the even ones, the grid of the next level.
p -= frac(g * 0.5) * 2 * cell * max(own.z, saturate((far - cam.z * 0.7) / (cam.z * 0.3 - 2)));
"""
)

OFFSET = (
    GRID
    + """
away = abs(p - cam.xy);
float spacing = max(cam.w * (1 + s.t.Load(int3(0, 5, 0)).z), max(away.x, away.y) * 2 / cam.z);
s.which = Which > 0.5 ? 1 : 0;
float3 d = s.move(p, spacing);
// A film over the sand that waves reach, where the pixels darken what is wet. It clears the ripples of
// the sand, that the field does not know.
d.z = lerp(d.z, max(d.z + 0.2, s.Land.y + 0.3), saturate(s.Reach * 4));
float3 to = float3(s.n(9).xy + p + d.xy, d.z);
float2 from = G * own.w;
return float3(to.y - from.y, to.x - from.x, to.z) * 100;
"""
)

# Place at rest, and the sums of the swell without their main phase.
REST = (
    GRID
    + """
s.field(p);
s.swell(p, s.Land.z, s.many(s.n(2).w));
float angle = -s.main(p);
Sum = s.turned(s.Sum, angle);
Along = s.turned(s.Along, angle);
Across = s.turned(s.Across, angle);
return p;
"""
)

# What the bird leaves on the water. px, py: the pixel; torn: noise -1..1. Lengths in metres, ages in seconds.
WAKE = """
struct FWake {
  float press, lost; // how much the water is ruffled; slopes too fine for the pixel
  float2 slope;      // of the crests along both edges of the streak
  float foam;
  void read(Texture2D<float4> t, float2 P, float2 px, float2 py, float torn) {
    press = lost = foam = 0;
    slope = 0;
    float4 all = t.Load(int3(12, 4, 0)); // circle around everything, groups
    float2 off = P - all.xy;
    [branch] if (dot(off, off) >= all.z * all.z) return;
    float size = 0.5 * (length(px) + length(py) * 0.3), d = 0, width = 1;
    float2 away = 0, lead = t.Load(int3(15, 4, 0)).xy; // speed, and metres that it begins ahead of the bird
    for (int g = 0; g < int(min(all.w, COLUMNS / 8)); ++g) {
      float4 c = t.Load(int3(g, 9, 0));
      off = P - c.xy;
      [branch] if (dot(off, off) < c.z * c.z) {
        float4 a = t.Load(int3(g * 8, 7, 0)), a2 = t.Load(int3(g * 8, 8, 0));
        for (int i = 1; i <= int(min(c.w, 8)); ++i) {
          float4 b = t.Load(int3(g * 8 + i, 7, 0)), b2 = t.Load(int3(g * 8 + i, 8, 0));
          // Ruffled water: a streak that opens backwards from a point ahead of the bird, like an arrow. By age
          // alone it would be as wide in front as behind, with a round end: rings on the water under him.
          float2 m = (a.xy + a.zw) * 0.5, e = (b.xy + b.zw) * 0.5 - m;
          float u = saturate(dot(P - m, e) / max(dot(e, e), 1e-6));
          float2 to = P - m - e * u;
          float4 now = lerp(a2, b2, u);
          float along = max(lead.x * now.x + lead.y, 0);
          float wide = 0.12 + 0.26 * min(along, 3) + 0.45 * max(now.x, 0);
          float here = now.y * exp(-dot(to, to) / (wide * wide) - max(now.x, 0) * 0.6) * smoothstep(0, 2.6, along);
          if (here > press) {
            press = here;
            width = wide;
            d = length(to);
            away = to / max(d, 0.05);
          }
          // Behind each tip, never joined to it, a thin line of foam that wears out in 2 to 3 s.
          for (int k = 0; k < 2 && g + i > 1; ++k) { // not ahead of the bird
            m = k ? a.zw : a.xy;
            e = (k ? b.zw : b.xy) - m;
            u = saturate(dot(P - m, e) / max(dot(e, e), 1e-6));
            now = lerp(a2, b2, u);
            float strong = k ? now.w : now.z;
            float wing = 0.015 + 0.02 * strong + 0.03 * max(now.x, 0); // half its width
            float far = length(P - m - e * u) + torn * (0.03 + 0.05 * now.x);
            float mark = smoothstep(wing + size, wing * 0.4 - size, far) * wing / (wing + size);
            float worn = saturate(1 - now.x / (2 + strong));
            foam = max(foam, mark * strong * worn * worn * smoothstep(0.03, 0.12, now.x));
          }
          a = b;
          a2 = b2;
        }
      }
    }
    // Crests along its edges, that part from each other as it opens.
    float k = 6.2832 / (0.16 + 0.16 * width), edge = (d - 0.8 * width) / (0.5 * width);
    float2 f = k * float2(dot(away, px), dot(away, py));
    float keep = exp(-0.3 * dot(f, f));
    float tilt = 0.30 * press * exp(-edge * edge) * saturate(0.5 + 1.4 * torn);
    slope = away * tilt * sin(k * (d - width) + 1.5 * torn) * keep;
    lost = tilt * tilt * 0.5 * (1 - keep * keep);
  }
};
"""

# The bird mirrored in the water: a ray from the pixel among the rods of its body and wings. Unreal's own
# reflections only know what the screen shows, and take the bird for a wall: from its head a dark block hung.
MIRROR = """
struct FMirror {
  float hit, pale; // share of the pixel that sees the bird, and its mean albedo
  // From: the pixel, from the camera; blur: metres for each metre of way.
  void read(Texture2D<float4> t, float3 from, float3 R, float blur, float size) {
    hit = pale = 0;
    float4 bird = t.Load(int3(13, 4, 0)), more = t.Load(int3(14, 4, 0)); // middle and reach; rods, strength
    float3 to = bird.xyz - from;
    float ahead = max(dot(to, R), 0);
    [branch] if (more.x < 1 || length(to - R * ahead) > bird.w + ahead * blur) return;
    for (int i = 0; i < int(min(more.x, COLUMNS)); ++i) {
      float4 A = t.Load(int3(i, 10, 0)), B = t.Load(int3(i, 11, 0));
      float2 white = t.Load(int3(i, 12, 0)).xy;
      float3 q = A.xyz - from, e = B.xyz - A.xyz;
      float b = dot(e, R), c = dot(e, e), qr = dot(q, R);
      float u = saturate((b * qr - dot(e, q)) / max(c - b * b, 1e-5));
      float way = max(qr + b * u, 0), radius = lerp(A.w, B.w, u), soft = size + way * blur;
      float gap = length(q + e * u - R * way);
      float seen = smoothstep(radius + soft, radius - soft, gap) * min(1, 2 * radius / (radius + soft));
      pale += (1 - hit) * seen * lerp(white.x, white.y, u);
      hit += (1 - hit) * seen;
    }
    pale /= max(hit, 1e-4);
    hit *= more.y;
  }
};
"""

SURFACE = (
    waves(MOMENT)
    + WAKE
    + MIRROR
    + """
float3 V = float3(Eye.y, Eye.x, Eye.z);
// Pixel on the mean surface, across and along the view: ddx would show the triangles of the grid.
float dot1 = Depth / 100 * 2 * ResolvedView.ClipToView[0][0] * ResolvedView.ViewSizeAndInvSize.z;
float2 ahead = normalize(V.xy + 1e-5);
float2 px = float2(-ahead.y, ahead.x) * dot1, py = ahead * dot1 / max(V.z, 0.05);
struct T {
  Texture2D<float4> data;
  float2 px, py;
  float4 get(Texture2D t, SamplerState ts, int i, float2 p) {
    float4 u = data.Load(int3(i, 2, 0)), v = data.Load(int3(i, 3, 0));
    float2 gx = float2(dot(px, u.xy), dot(px, v.xy)), gy = float2(dot(py, u.xy), dot(py, v.xy));
    return t.SampleGrad(ts, float2(dot(p, u.xy) + u.z, dot(p, v.xy) + v.z), gx, gy);
  }
} tile;
tile.data = Sea;
tile.px = px * ResolvedView.MaterialTextureDerivativeMultiply;
tile.py = py * ResolvedView.MaterialTextureDerivativeMultiply;

// The swell, and what it does on the shore.
s.level = max(log2(length(px) * 1024 / 47), 0);
s.field(P);
int swells = s.many(s.n(2).w);
float turn = s.main(P);
s.Sum = s.turned(Sum, turn);
s.Along = s.turned(Along, turn);
s.Across = s.turned(Across, turn);
// The reef of Pedras de Media Mar (tools/rock/baliza.py), that the baked field does not know: the swell breaks
// on its rocks. East and north from the beacon, and radius, in metres.
float4 land = s.Land;
float2 reef = s.n(9).xy + P + float2(12823.8, 10913);
land.x = min(land.x, min(length(reef - float2(2, 0)) - 8, length(reef - float2(9, -8)) - 4));
land.x = min(land.x, min(length(reef - float2(33, 16)) - 4, length(reef - float2(25, 9)) - 2.5));
s.surf(P, land, s.More);
// 0 up the rivers, where no swell comes and no horizon is seen, and 1 at sea: their water is still and dark, as
// that of the ribbon that village.py lays over them.
float salt = 1 - smoothstep(0.15, 0.02, s.Land.w) * smoothstep(0.1, 0.03, s.More.w);
float share = s.wind(s.Land.x, s.Land.y, s.More.w) * salt;
// 1 on the sand that waves have left: only a film, that darkens what is under it.
float film = saturate(s.Reach * 4) * (1 - smoothstep(0, 0.05, s.Film));

// The waves of the wind of the Ocean, each one faded by the size of the pixel along it. What a pixel cannot show
// is not lost: its slopes go to the roughness (lost), and the glitter widens with distance.
float2 slope = 0;
float stretch = 0, lost = s.n(8).x, lift = 0;
float distant = smoothstep(40, 160, Depth / 100);
int longs = s.many(s.n(9).w), count = distant < 1 ? s.many(s.n(8).z) : longs;
for (int i = swells; i < count; ++i) {
  float4 a = Sea.Load(int3(i, 6, 0));
  float k2 = dot(a.xy, a.xy);
  float2 f = float2(dot(a.xy, px), dot(a.xy, py));
  float keep = exp(-0.3 * dot(f, f)) * (i < longs ? 1 : 1 - distant);
  float sn, cs;
  sincos(dot(a.xy, P) + (frac(a.w) - 0.5) * 6.2831853, sn, cs);
  float up = a.z * share;
  slope += a.xy * up * cs * keep;
  stretch += floor(a.w) / 256 * up * sqrt(k2) * sn * keep;
  lift += up * sn;
  lost += i >= longs && distant > 0 ? 0 : up * up * k2 * 0.5 * (1 - keep * keep);
}
slope /= max(1 - stretch, 0.3);
lift += s.Height;
// From the air the lines of the swell must read. Its real slopes are of one or two degrees, so they are
// drawn steeper with distance; its fronts are rougher and its crests lighter, as they are at sea.
float afar = smoothstep(40, 140, Depth / 100);
float2 f0 = s.Pulse * s.Pulse / 9.81 * float2(dot(s.More.xy, px), dot(s.More.xy, py));
float keep0 = exp(-0.3 * dot(f0, f0)); // a pixel wider than the wave
slope += s.Slope * keep0 * (1 + afar / (1 + 10 * length(s.Slope)));
lost += dot(s.Slope, s.Slope) * (1 - keep0 * keep0);
float front = clamp(-dot(s.Slope, s.Ahead) * 12, -1, 1) * afar;
float back = clamp(1.6 * s.Height / max(s.Usual, 0.5), -1, 1) * afar * smoothstep(0, 12, s.Land.x);

// Gusts: the wind ruffles the water in patches that travel with it.
float4 wind = s.n(6);
float gust = tile.get(Noise, NoiseSampler, 6, P).z * 0.6
           + tile.get(Noise, NoiseSampler, 7, P).z * 0.4;
// In shelter the patches are stronger: there is little else, and even ripples look like hammered metal. In the
// open and from afar they are weak: a smooth one mirrors the pale sky of the horizon, and was a flat band with an edge.
float patchy = lerp(min(wind.w * 1.6, 0.8), min(wind.w, 0.4), share) * lerp(1, 0.4, smoothstep(40, 300, Depth / 100));
gust = 1.12 + patchy * (1.6 * smoothstep(0.15, 0.85, gust) - 0.8);
float4 torn = tile.get(Noise, NoiseSampler, 8, P) + tile.get(Noise, NoiseSampler, 9, P) - 1;
// Cat's paws of a few metres, near only: from afar their tile would show as a weave.
float paws = (0.4 + 0.6 * (1 - share)) * smoothstep(90, 30, Depth / 100);
gust *= lerp(1, lerp(0.35, 1.5, smoothstep(-0.45, 0.45, torn.z)), paws);
FWake wake;
wake.read(Sea, P, px, py, torn.w);
slope += wake.slope;
lost += wake.lost;

// Ripples: three spectra, each read twice with other angles and sizes so that no tile shows.
float ripple = (s.n(8).w * gust + 0.10 * wake.press) * 0.7071 * (1 + 0.3 * front) * (1 - 0.9 * film) * lerp(0.12, 1, salt);
float3 r[6];
r[0] = tile.get(Ripple0, Ripple0Sampler, 0, P).xyz;
r[1] = tile.get(Ripple0, Ripple0Sampler, 1, P).xyz;
// Seen from far away a small tile would repeat like a cloth: it hands its slopes to the roughness,
// and then its smallest mip map, the mean, is enough.
float3 gone = smoothstep(float3(1.6, 0.2, 0.03), float3(6, 0.8, 0.12), length(px) + 0.25 * length(py));
[branch] if (gone.y < 1) {
  r[2] = tile.get(Ripple1, Ripple1Sampler, 2, P).xyz;
  r[3] = tile.get(Ripple1, Ripple1Sampler, 3, P).xyz;
} else
  r[2] = r[3] = Ripple1.SampleLevel(Ripple1Sampler, 0, 20).xyz;
[branch] if (gone.z < 1) {
  r[4] = tile.get(Ripple2, Ripple2Sampler, 4, P).xyz;
  r[5] = tile.get(Ripple2, Ripple2Sampler, 5, P).xyz;
} else
  r[4] = r[5] = Ripple2.SampleLevel(Ripple2Sampler, 0, 20).xyz;
for (int j = 0; j < 6; ++j) {
  float2 q = (r[j].xy * 12 - 6) * (1 - gone[j / 2]);
  slope += s.back(j, q) * ripple;
  lost += max(r[j].z * 72 - dot(q, q), 0) * ripple * ripple;
}

// The waves of the wind from afar.
ripple = s.n(9).z * share * 0.7071;
[branch] if (distant > 0) for (int m = 11; m < 13; ++m) {
  float3 w = tile.get(Ripple3, Ripple3Sampler, m, P).xyz;
  float2 q = w.xy * 12 - 6;
  slope += s.back(m, q) * ripple * distant;
  lost += max(w.z * 72 - dot(q, q) * distant * distant, 0) * ripple * ripple;
}

// Foam: fresh in x, old in y, from the simulation near the camera or the coarse one around it.
float4 o = s.n(4);
float2 uv = (P - o.xy + torn.xw * o.w * 1.5) * o.z;
float inside = saturate((0.5 - max(abs(uv.x - 0.5), abs(uv.y - 0.5))) * 10);
float3 foam = FoamNear.SampleLevel(FoamNearSampler, uv, 0).xyz * inside;
o = s.n(5);
uv = (P - o.xy + torn.xw * o.w * 1.2) * o.z;
float around = saturate((0.5 - max(abs(uv.x - 0.5), abs(uv.y - 0.5))) * 10);
float3 typical = s.n(7).www * float3(share, 2.5 * share, 0);
// Whitecaps melt into the mean of all long before the window ends, 2 km away.
float melts = around * smoothstep(2000, 700, Depth / 100);
foam += lerp(typical, FoamFar.SampleLevel(FoamFarSampler, uv, 0).xyz, float3(melts, melts, around)) * (1 - inside);
float wet = saturate(max(foam.z, s.Wet));
foam.xy = max(foam.xy * (1 - film), float2(s.Fresh, s.Lace)) * salt;

// Thickness of the water over what is behind it: the last hand-breadths against the rock are foam,
// but not where no swell comes: rivers, harbours and pools.
float thick = max(Behind - Depth, 0) / 100 * max(V.z, 0.15);
float touch = smoothstep(1.2, 0, thick) * smoothstep(60, 5, land.x) * (1 - s.More.z);
touch *= smoothstep(0.02, 0.2, land.w);
foam.y = max(foam.y, touch * 0.75);

// The pattern: equalised textures, so that a threshold covers exactly the share it asks for.
float size = length(px) + 0.3 * length(py);
// The foam rides up the beach and drains back with the water.
float2 born = P - s.Slide;
float lace = 0.5, lace2 = 0.5, fine = 0.5;
[branch] if (max(max(foam.x, foam.y), wake.foam) > 0.05) { // most of the sea has none
  lace = tile.get(Noise, NoiseSampler, 8, born).x;
  lace2 = tile.get(Noise, NoiseSampler, 9, born).x;
  fine = tile.get(Noise, NoiseSampler, 10, born).y;
}
float blur = saturate(size / 1.6 - 0.25);
float old = saturate(foam.y * 0.8);
float web = saturate(lace * 0.45 + lace2 * 0.27 + fine * 0.28);
float veil = lerp(smoothstep(1 - old, 1.28 - old, web), old * 0.55, blur) * saturate(0.25 + foam.y);
float fresh = saturate(foam.x) * 0.82;
float cap = lerp(smoothstep(1 - fresh, 1.3 - fresh, fine * 0.6 + lace * 0.4), fresh * 0.75, blur);
float white = saturate(max(cap, veil * 0.8)) * (0.8 + 0.2 * fine);
// The line of a wing tip apart: as strong as a breaker it filled its pattern and was a burnt solid
// band. It is always in shreds, and less than half as white.
float shreds = wake.foam * (1 - film) * lerp(smoothstep(0.48, 0.72, fine * 0.6 + lace * 0.4), 0.35, blur);
float matt = max(white, shreds);
white = max(white, 0.4 * shreds);

// The part of the unresolved slopes that faces the viewer: near the horizon the waves show their
// near sides, which mirror a higher and darker sky (mean slope of the visible facets of a Gaussian sea).
float spread = sqrt(max(lost, 1e-5) * 0.5);
float rise = V.z / max(length(V.xy), 1e-3);
float e = clamp(rise / spread, -4, 4);
float cdf = 0.5 + 0.5 * sign(e) * sqrt(1 - exp(-0.6366 * e * e));
float pdf = 0.39894 * exp(-0.5 * e * e);
slope -= normalize(V.xy + 1e-5) * spread * cdf / max(e * cdf + pdf, 0.05);
float3 N = normalize(float3(-slope, 1));
// No facet mirrors what is under the horizon: that light has met another wave.
float3 R = reflect(-V, N);
R.z = max(abs(R.z) * 0.6 + R.z * 0.4, 0.03);
N = normalize(normalize(R) + V);

// Water: absorption takes the red first; near the coast it is murkier. Bubbles make it milky.
float murk = smoothstep(120, 0, s.Land.x) + 0.6 * smoothstep(-14, -1, s.Land.y);
float hs = max(s.n(8).y, 0.2);
float3 sun = ResolvedView.AtmosphereLightDirection[0].xyz;
float against = pow(saturate(dot(normalize(sun.yx + 1e-5), -normalize(V.xy + 1e-5))), 3) * saturate(1 - V.z * 1.6);
float crest = smoothstep(0.6, 1.6, lift / hs * 2 + length(slope) * 0.8);
float thin = crest * 1.2 * against * smoothstep(3000, 200, Depth / 100);
float3 scatter = float3(0.0005, 0.0012, 0.0016) * (1 + murk * 0.35) * (1 + 0.45 * back);
scatter += float3(0.0004, 0.0075, 0.0062) * thin;
scatter += float3(0.0085, 0.0105, 0.0105) * saturate(foam.y * 0.6 + fresh) * (0.3 + 0.7 * lace);
float3 absorb = float3(0.30, 0.088, 0.080) * (1 + murk * 0.8);

Normal = float3(N.y, N.x, N.z);
// Calm water is never a polished mirror: with 0.06 a sunlit cloud out of the picture was mirrored with
// its edge, as a brown patch that went with the bird. Near land the cliffs stay sharp.
Rough = lerp(clamp(pow(lost, 0.25), lerp(0.22, 0.06, s.n(15).z), 0.75), 0.9, matt);
// Unreal gives this material the sun without the shade of the clouds: under a closed sky the foam shone. There
// it keeps the share of the light that everything else gets, and thin and far foam lets the water through.
float closed = s.n(15).w;
float3 sunny = ResolvedView.AtmosphereLightIlluminanceOnGroundPostTransmittance[0].rgb * saturate(sun.z);
float3 sky_ = MaterialExpressionSkyLightEnvMapSample(float3(0, 0, 1), 1) * 3.14159;
White = float3(0.78, 0.8, 0.8) * lerp(1, (sky_ + 1e-4) / (sky_ + sunny + 1e-4), closed);
Foam = white * lerp(1, (0.55 + 0.45 * white) * smoothstep(6000, 500, Depth / 100), closed);
// Glitter: where the sun is mirrored the light comes from a few facets that flash, not from all.
float3 H = normalize(V + sun.yxz);
float2 aim = -H.xy / max(H.z, 0.05) - slope;
float glare = exp(-dot(aim, aim) / max(lost * 2.5, 1e-4));
float grain = exp2(ceil(log2(0.9 * sqrt(length(px) * length(py)))));
float2 id = floor((P + s.n(9).xy) / grain);
float3 q3 = frac(id.xyx * float3(0.1031, 0.1030, 0.0973));
q3 += dot(q3, q3.yzx + 33.33);
float luck = frac((q3.x + q3.y) * q3.z);
float flash = pow(1 - abs(2 * frac(luck + s.n(1).w * (0.5 + luck)) - 1), 5);
Specular = 0.255 * saturate(thick * 8 + 0.05) * lerp(1, 0.1 + 1.7 * flash, glare);
// Over rock the shallows are dark with weeds.
absorb *= 1 + 5 * (1 - s.More.z) * smoothstep(40, 5, s.Land.x) * smoothstep(3, 0.5, thick);
// Over sand the water has the colour of the field, and hides the edges of what is painted on the floor.
float milky = s.More.z * smoothstep(0.4, 1.8, -s.Land.y) * smoothstep(16, 5, -s.Land.y);
absorb *= 1 + 4 * milky;
scatter += float3(0.002, 0.010, 0.011) * milky;
absorb = lerp(3, absorb, salt);
scatter = lerp(float3(0.24, 0.36, 0.30), scatter, salt);
// The tiles invent a flat floor at 4 m round their reefs, that ends in a cliff 30 m from the shore: the light goes
// down to the depth of the field instead, but over what rises near the surface.
float deeper = clamp(-s.Land.y / max(thick, 0.1), 1, 5) - 1;
deeper = 1 + deeper * smoothstep(1.5, 3, thick) * (1 - s.More.z) * smoothstep(70, 45, s.Land.x);
absorb *= deeper;
scatter *= deeper;
// The bird mirrored, and around it while it floats the bare sky: there Unreal's reflections are not used.
Glow = 0;
float4 own = s.n(14);
[branch] if (own.x > 0) {
  float3 spot = -V * Depth / 100 / max(dot(-V, ResolvedView.ViewForward.yxz), 0.1);
  // The slopes of the pixels tore it into loose specks, even in calm: they bend it less than they should, and
  // the blur does the rest. The rougher the water of that place, the softer and dimmer.
  float rough = smoothstep(0.12, 0.5, s.n(7).z * share);
  R = reflect(-V, normalize(float3(N.xy * own.w * 0.35, N.z))); // own.w: arela/mirror.h
  FMirror mirror;
  mirror.read(Sea, spot, R, 1.4 * spread * own.w + 0.03 + 0.09 * rough, 0.5 * length(px));
  float4 bird = s.n(13);
  float alone = own.z * smoothstep(1.7, 1.1, length(spot - bird.xyz) / bird.w);
  float all = max(mirror.hit, alone) * (1 - white);
  [branch] if (all > 0) {
    float3 sunlit = ResolvedView.AtmosphereLightIlluminanceOnGroundPostTransmittance[0].rgb;
    float side = 0.5 - 0.5 * dot(R, sun.yxz);
    float3 body = MaterialExpressionSkyLightEnvMapSample(normalize(float3(-R.yx, 0.3)), 1) * 0.7;
    body = mirror.pale * (body + sunlit * side * side * 0.2);
    float3 moonlit = ResolvedView.AtmosphereLightIlluminanceOnGroundPostTransmittance[1].rgb;
    side = 0.5 - 0.5 * dot(R, ResolvedView.AtmosphereLightDirection[1].yxz);
    body += mirror.pale * moonlit * side * side * 0.2;
    float3 sky = MaterialExpressionSkyLightEnvMapSample(reflect(-V, N).yxz, Rough);
    float4 z = Rough * float4(-1, -0.0275, -0.572, 0.022) + float4(1, 0.0425, 1.04, -0.04); // Lazarov, 2013
    float z4 = min(z.x * z.x, exp2(-9.28 * saturate(dot(N, V)))) * z.x + z.y;
    float seen = 0.0204 * (z.z - 1.04 * z4) + 1.04 * z4 + z.w;
    // More than there would be, and the water under it darker: real water mirrors only some 4 % at this
    // angle, and nobody would see it.
    float own_ = mirror.hit / max(mirror.hit, alone);
    float3 mirrored = lerp(sky * seen, body * clamp(1.5 * seen, lerp(0.42, 0.13, rough), 0.5), own_);
    Glow = mirrored * all * saturate(thick * 8);
    Specular *= 1 - all;
    scatter *= 1 - all * lerp(seen, 0.55, own_);
  }
}
// Wet sand: a quarter darker, with some shine; where it is dry the film cannot be seen.
float path = max((Behind - Depth) / 100, 0.02);
Absorb = lerp(absorb, -log(1 - 0.25 * wet) / path, film) / 100;
Specular *= lerp(1, 0.8 * wet, film);
return scatter * (1 - film) / 100;
"""
)

# One step of the foam. Data = shift of the window (texture), dt, seconds ago; N = number of the window.
# Red: fresh. Green: old. Blue: how wet the sand is.
FOAM = (
    waves(MOMENT)
    + """
float4 o = s.n(N);
float2 p = o.xy + UV / o.z;
s.ago = Data.w;
s.field(p);
float bend = 0, power = 1e-8;
int count = s.many(s.n(1).x), swells = s.many(s.n(2).w);
for (int i = 0; i < count; ++i) {
  float4 a = Sea.Load(int3(i, 0, 0)), b = Sea.Load(int3(i, 1, 0));
  float bent = i < swells ? s.Land.z * dot(a.xy, s.Ahead) : 0;
  float sn = sin(dot(a.xy, p) + bent + b.x + b.z * Data.w);
  // The short waves do not break, and the swell only helps: its long crests drew the whitecaps in rows.
  float tilt = a.w * b.w * b.w / (1 + b.w * b.w * 2.8) * (i < swells ? 0.2 : 1);
  bend += tilt * sn;
  power += tilt * tilt * 0.5;
}
float4 k = s.n(7);
float ragged = (Noise.SampleLevel(NoiseSampler, s.tile(8, p), 0).w - 0.5) * 0.7;
// Groups of some 50 m, and hardly any of the broad gusts (tile 6): with 1.2 of those, one part of the sea
// had twenty times the whitecaps of the next, with an edge between them.
float groups = Noise.SampleLevel(NoiseSampler, s.tile(7, p), 0).w - 0.5;
float ragged2 = Noise.SampleLevel(NoiseSampler, s.tile(6, p), 0).z - 0.5;
float level = bend / sqrt(power) + ragged * 1.1 + groups * 1.6 + ragged2 * 0.2;
float fresh = smoothstep(k.y, k.y + 0.7, level) * s.wind(s.Land.x, s.Land.y, s.More.w);
float wet = 0;
[branch] if (s.More.z > 0.1 && abs(s.Land.x) < 60) {
  s.swell(p, s.Land.z, swells);
  s.surf(p, s.Land, s.More);
  wet = s.Wet * s.More.z;
}

float2 at = UV + Data.xy;
float3 was = any(at < 0) || any(at > 1) ? 0 : Before.SampleLevel(BeforeSampler, at, 0).xyz;
float2 e = float2(o.w * o.z, 0);
float around = 0.25 * (Before.SampleLevel(BeforeSampler, at + e.xy, 0).y + Before.SampleLevel(BeforeSampler, at - e.xy, 0).y
                     + Before.SampleLevel(BeforeSampler, at + e.yx, 0).y + Before.SampleLevel(BeforeSampler, at - e.yx, 0).y);
was.y = lerp(was.y, around, saturate(Data.z * 0.25));
was *= exp(-Data.z / float3(1.5, 13, 70));
return float3(max(was.x, fresh), max(was.y, fresh * 0.95), max(was.z, wet));
"""
)

# Puff of drops: a round cloud torn by the foam texture, thinner as it ages.
SPRAY = """
float2 c = Local.yz / 50;
float edge = 1 - dot(c, c);
float2 uv = c * 0.11 + float2(Seed, Seed * 7.3);
float n = Noise.Sample(NoiseSampler, uv).x * 0.55 + Noise.Sample(NoiseSampler, uv * 2.7 + 0.3).y * 0.45;
float a = saturate(edge * 0.9 + n * 1.5 - 1.1 - Old * 0.6) * saturate(edge * 2);
return saturate(a) * saturate(Old * 12) * (1 - Old) * 0.85;
"""

CHECK = (
    waves(VERTEX)
    + """
float2 p = s.n(0).xy + (UV - 0.5) * 40;
return 50 + s.move(p, s.n(0).w);
"""
)

OUTPUT = unreal.CustomMaterialOutputType
PROP = unreal.MaterialProperty


def node(mat, cls, x=-900, y=0, **properties):
    made = lib.create_material_expression(mat, cls, x, y)
    for name, value in properties.items():
        made.set_editor_property(name, value)
    return made


def join(source, output, target, pin):
    if not lib.connect_material_expressions(source, output, target, pin):
        raise RuntimeError(f"cannot connect {pin}")


def show(source, output, prop):
    if not lib.connect_material_property(source, output, prop):
        raise RuntimeError(f"cannot connect {prop}")


def texture(mat, name):
    return node(
        mat,
        unreal.MaterialExpressionTextureObjectParameter,
        parameter_name=name,
        texture=unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"),
    )


def custom(mat, code, output, inputs, extra=()):
    made = node(
        mat,
        unreal.MaterialExpressionCustom,
        -400,
        code=code.replace("COLUMNS", str(COLUMNS)),
    )
    made.set_editor_property("output_type", output)
    pins, outputs = [], []
    for name in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    made.set_editor_property("inputs", pins)
    for name, kind in extra:
        item = unreal.CustomOutput()
        item.set_editor_property("output_name", name)
        item.set_editor_property("output_type", kind)
        outputs.append(item)
    made.set_editor_property("additional_outputs", outputs)
    for name, source in inputs.items():
        join(source, "", made, name)
    return made


def material(name, build):
    path = f"{DIR}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    mat = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    build(mat)
    lib.recompile_material(mat)
    assets.save_asset(path)


def sea(mat):
    mat.set_editor_property(
        "shading_model", unreal.MaterialShadingModel.MSM_SINGLE_LAYER_WATER
    )
    mat.set_editor_property("tangent_space_normal", False)
    mat.set_editor_property("num_customized_u_vs", 4)
    field = {name: texture(mat, name) for name in FIELD}
    grid = {
        **field,
        "G": node(mat, unreal.MaterialExpressionTextureCoordinate, coordinate_index=0),
        "L": node(mat, unreal.MaterialExpressionTextureCoordinate, coordinate_index=1),
    }
    which = node(mat, unreal.MaterialExpressionPreviousFrameSwitch)
    join(node(mat, unreal.MaterialExpressionConstant, r=0), "", which, "Current Frame")
    join(node(mat, unreal.MaterialExpressionConstant, r=1), "", which, "Previous Frame")
    offset = custom(mat, OFFSET, OUTPUT.CMOT_FLOAT3, {**grid, "Which": which})
    show(offset, "", PROP.MP_WORLD_POSITION_OFFSET)
    sums = ["Sum", "Along", "Across"]
    rest = custom(
        mat, REST, OUTPUT.CMOT_FLOAT2, grid, [(n, OUTPUT.CMOT_FLOAT2) for n in sums]
    )
    show(rest, "", PROP.MP_CUSTOMIZED_U_VS0)
    show(rest, "Sum", PROP.MP_CUSTOMIZED_U_VS1)
    show(rest, "Along", PROP.MP_CUSTOMIZED_U_VS2)
    show(rest, "Across", PROP.MP_CUSTOMIZED_U_VS3)

    names = [
        "Ripple0",
        "Ripple1",
        "Ripple2",
        "Ripple3",
        "FoamNear",
    ]
    surface = custom(
        mat,
        SURFACE,
        OUTPUT.CMOT_FLOAT3,
        {
            **field,
            **{name: texture(mat, name) for name in [*names, "FoamFar"]},
            "P": node(mat, unreal.MaterialExpressionTextureCoordinate),
            **{
                name: node(
                    mat,
                    unreal.MaterialExpressionTextureCoordinate,
                    coordinate_index=i + 1,
                )
                for i, name in enumerate(sums)
            },
            "Eye": node(mat, unreal.MaterialExpressionCameraVectorWS),
            "Depth": node(mat, unreal.MaterialExpressionPixelDepth),
            "Behind": node(mat, unreal.MaterialExpressionSceneDepthWithoutWater),
        },
        [
            ("Normal", OUTPUT.CMOT_FLOAT3),
            ("Rough", OUTPUT.CMOT_FLOAT1),
            ("Foam", OUTPUT.CMOT_FLOAT1),
            ("Specular", OUTPUT.CMOT_FLOAT1),
            ("Absorb", OUTPUT.CMOT_FLOAT3),
            ("Glow", OUTPUT.CMOT_FLOAT3),
            ("White", OUTPUT.CMOT_FLOAT3),
        ],
    )
    water = node(mat, unreal.MaterialExpressionSingleLayerWaterMaterialOutput, 0)
    pins = [str(n) for n in lib.get_material_expression_input_names(water)]
    join(surface, "", water, pins[0])
    join(surface, "Absorb", water, pins[1])
    join(node(mat, unreal.MaterialExpressionConstant, r=0.15), "", water, pins[2])
    show(surface, "Normal", PROP.MP_NORMAL)
    show(surface, "Rough", PROP.MP_ROUGHNESS)
    show(surface, "Foam", PROP.MP_OPACITY)
    show(surface, "Specular", PROP.MP_SPECULAR)
    show(surface, "Glow", PROP.MP_EMISSIVE_COLOR)
    show(surface, "White", PROP.MP_BASE_COLOR)


def drawn(mat, code, names, extra=None):
    """A material that is drawn on a render target."""
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    inputs = {name: texture(mat, name) for name in names}
    inputs["UV"] = node(mat, unreal.MaterialExpressionTextureCoordinate)
    inputs.update(extra or {})
    made = custom(mat, code, OUTPUT.CMOT_FLOAT3, inputs)
    show(made, "", PROP.MP_EMISSIVE_COLOR)


def foam(mat):
    data = node(mat, unreal.MaterialExpressionVectorParameter, parameter_name="Data")
    whole = node(mat, unreal.MaterialExpressionAppendVector)
    join(data, "", whole, "A")
    join(data, "A", whole, "B")
    window = node(mat, unreal.MaterialExpressionScalarParameter, parameter_name="N")
    drawn(
        mat,
        FOAM,
        [*FIELD, "Before"],
        {"Data": whole, "N": window},
    )


def check(mat):
    drawn(mat, CHECK, FIELD)


def spray(mat):
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property(
        "translucency_lighting_mode",
        unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL,
    )
    mat.set_editor_property("used_with_instanced_static_meshes", True)

    def data(index):
        return node(
            mat, unreal.MaterialExpressionPerInstanceCustomData, data_index=index
        )

    shape = custom(
        mat,
        SPRAY,
        OUTPUT.CMOT_FLOAT1,
        {
            "Noise": texture(mat, "Noise"),
            "Local": node(mat, unreal.MaterialExpressionLocalPosition),
            "Old": data(0),
            "Seed": data(1),
        },
    )
    soft = node(mat, unreal.MaterialExpressionDepthFade, fade_distance_default=150)
    join(shape, "", soft, "Opacity")
    show(soft, "", PROP.MP_OPACITY)
    white = node(
        mat,
        unreal.MaterialExpressionConstant3Vector,
        constant=unreal.LinearColor(0.85, 0.87, 0.88),
    )
    show(white, "", PROP.MP_BASE_COLOR)


material("M_Sea", sea)
material("M_Spray", spray)
material("M_SeaFoam", foam)
material("M_SeaCheck", check)
unreal.log("arela: sea generated")
