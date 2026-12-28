// The ground of the whole game: rock, loose stones and turf (docs/rock.md, "Material recipe").
// limo.py makes two materials of it: M_Cliff, whose masks are vertex colours, and M_Terrain (RELIEF),
// whose masks come from the slope, by the rule that the cliff follows on its own border.
// GRASS is for the blades: the colour of the turf under them, darker at the foot (A).
// Unreal's axes in metres: x north, y east, z up. Every texture is read with an explicit level:
// Nanite shades in compute, and the cells below would break the derivatives anyway.

struct Ground {
  float3 p, n, view, side; // side: weights of the planes that face x, y and z
  float px;                // metres covered by one pixel
  float slant;

  float2 hash2(float2 c) {
    float3 q = frac(c.xyx * float3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return frac((q.xx + q.yz) * q.zy);
  }
  float hash3(float3 c) {
    c = frac(c * 0.1031);
    c += dot(c, c.zyx + 31.32);
    return frac((c.x + c.y) * c.z);
  }
  // 0 to 1, in patches of the given size, already with some contrast.
  float noise(float3 q, float size) {
    q = q / size + 100;
    float3 c = floor(q), f = q - c;
    f = f * f * (3 - 2 * f);
    float4 a = float4(hash3(c), hash3(c + float3(1, 0, 0)), hash3(c + float3(0, 1, 0)), hash3(c + float3(1, 1, 0)));
    c.z += 1;
    float4 b = float4(hash3(c), hash3(c + float3(1, 0, 0)), hash3(c + float3(0, 1, 0)), hash3(c + float3(1, 1, 0)));
    a = lerp(a, b, f.z);
    a.xy = lerp(a.xz, a.yw, f.x);
    float v = saturate((lerp(a.x, a.y, f.y) - 0.5) * 1.5 + 0.5);
    return lerp(0.5, v, saturate(size / px * 0.5 - 0.5)); // to its mean below two pixels
  }

  // A texture on one plane, turned and shifted at random in every cell of a triangular grid.
  // Returns light (1 on average), height (1 on average) and the slopes of the normal.
  float4 plane2(Texture2D t, SamplerState s, float2 uv, float size, float turn, float level) {
    float2 g = uv / (size * 0.8);
    g = float2(g.x - g.y * 0.57735, g.y * 1.1547);
    float2 c = floor(g), f = g - c;
    float3 w;
    float2 c1, c2, c3;
    if (f.x + f.y < 1) {
      w = float3(1 - f.x - f.y, f.y, f.x);
      c1 = c; c2 = c + float2(0, 1); c3 = c + float2(1, 0);
    } else {
      w = float3(f.x + f.y - 1, 1 - f.y, 1 - f.x);
      c1 = c + 1; c2 = c + float2(1, 0); c3 = c + float2(0, 1);
    }
    w = w * w * w; w = w * w;
    w /= w.x + w.y + w.z;
    w = max(w - 0.06, 0);
    w /= w.x + w.y + w.z;
    float2 cells[3] = {c1, c2, c3};
    float4 sum = 0;
    [loop] for (int i = 0; i < 3; ++i) {
      [branch] if (w[i] > 0) {
        float2 h = hash2(cells[i] + size * 17);
        float sn, cs;
        sincos((h.x - 0.5) * turn, sn, cs);
        float2 at = float2(cs * uv.x - sn * uv.y, sn * uv.x + cs * uv.y) / size + h;
        float4 v = t.SampleLevel(s, at, level);
        float2 k = v.zw * 2 - 1.004;
        sum += w[i] * float4(v.x * v.x * 4, v.y * 2, cs * k.x + sn * k.y, cs * k.y - sn * k.x);
      }
    }
    return sum;
  }

  // The same on the three planes. bump gets the change of the normal, in the world.
  float2 wrap(Texture2D t, SamplerState s, float size, float turn, inout float3 bump, float strong) {
    float level = log2(px * 2048 / size) + slant + View.MaterialTextureMipBias;
    float2 sum = 0;
    [branch] if (side.x > 0) {
      float4 v = plane2(t, s, float2(p.y, -p.z), size, turn, level);
      sum += side.x * v.xy;
      bump += side.x * strong * float3(0, v.z, -v.w);
    }
    [branch] if (side.y > 0) {
      float4 v = plane2(t, s, float2(p.x, -p.z) + 37, size, turn, level);
      sum += side.y * v.xy;
      bump += side.y * strong * float3(v.z, 0, -v.w);
    }
    [branch] if (side.z > 0) {
      float4 v = plane2(t, s, p.xy + 71, size, turn, level);
      sum += side.z * v.xy;
      bump += side.z * strong * float3(v.z, v.w, 0);
    }
    return sum;
  }

  // Two sizes, multiplied. The small one fades out from 50 to 250 m; the large one, to a third.
  // Returns light, height of the small one, height of the large one.
  float3 layer(Texture2D t, SamplerState s, float2 sizes, float turn, float2 fade, float strong, out float3 bump) {
    bump = 0;
    float2 a = 1, b = wrap(t, s, sizes.y, turn, bump, strong * lerp(0.5, 1, fade.y));
    b = lerp(1, b, fade.y);
    [branch] if (fade.x > 0)
      a = lerp(1, wrap(t, s, sizes.x, turn, bump, strong * fade.x), fade.x);
    return float3(a.x * b.x, a.y, b.y);
  }

  // A picture seen from above: true where this place falls inside it.
  bool photo(Texture2D t, SamplerState s, float4 box, float pixels, inout float4 colour) {
    float2 uv = float2((p.y - box.x) / box.z, (box.y - p.x) / box.w);
    if (any(uv < 0.001) || any(uv > 0.999))
      return false;
    colour = t.SampleLevel(s, uv, max(0, log2(px * pixels / box.z) + View.MaterialTextureMipBias));
    return true;
  }
} g;

g.p = P / 100;
g.n = normalize(W);
#if GRASS
  float3 blade_n = g.n;
  g.n = float3(0, 0, 1);
#endif
g.view = normalize(C);
g.px = max(D / 100 * 2 * View.ClipToView[0][0] * View.ViewSizeAndInvSize.z, 1e-4);
g.slant = min(-0.5 * log2(max(abs(dot(g.n, g.view)), 0.05)), 1.5);
g.side = pow(abs(g.n), 5);
g.side /= g.side.x + g.side.y + g.side.z;
g.side = max(g.side - 0.05, 0);
g.side /= g.side.x + g.side.y + g.side.z;
float3 m = g.p;
float away = D / 100;

// --- Masks -------------------------------------------------------------------
// Tracks, lanes and roads (tools/rock/ways.py): every pixel of TWays holds a piece of line. way: how much of the
// ground is one; middle: metres to its middle line; aside: which way that grows; half_: half of its width.
float way = 0, paved = 0, middle = 99, half_ = 1;
float2 aside = 0;
#if !GRASS
{
  float4 box = BOX_STRIP;
  float2 at = float2(m.y - box.x, box.y - m.x) / 5 - 0.5, c = floor(at), f = at - c;
  float4 sum = 0;
  if (all(c >= 0) && all(c < 4095)) {
    [loop] for (int i = 0; i < 4; ++i) {
      float2 k = c + float2(i & 1, i >> 1);
      float4 v = TWays.Load(int3(k, 0)) * 255;
      [branch] if (v.a > 0.5) {
        float2 w = lerp(1 - f, f, float2(i & 1, i >> 1)), n;
        sincos(v.r / 255 * 3.14159265, n.x, n.y); // east, north
        float off = dot(float2(m.y - box.x - (k.x + 0.5) * 5, m.x - box.y + (k.y + 0.5) * 5), n) - (v.g - 128) / 10;
        float share = w.x * w.y;
        sum += share * float4(1, abs(off), fmod(v.b, 128) / 24, v.b > 127.5);
        way += share * v.a / 255;
        aside += share * sign(off) * n;
      }
    }
    if (sum.x > 0.001) {
      sum /= sum.x;
      middle = sum.y; half_ = sum.z; paved = sum.w;
    }
  }
}
#endif
// What covers the ground (tools/geo/strip.py): R sand, G meadow, B wood, A houses and roads.
float4 cover = 0, seen = 0;
bool distantPhoto = false;
bool known = g.photo(TCover, TCoverSampler, BOX_STRIP, 8192, cover);
if (known)
  g.photo(TColour, TColourSampler, BOX_STRIP, 8192, seen);
else if (g.photo(OCoast, OCoastSampler, BOX_COAST, 4096, seen)) {
  known = distantPhoto = true;
  seen.rgb = max(seen.rgb - float3(0.008, 0.032, 0.055), 0);
}
float yard = smoothstep(0.62, 0.8, cover.a); // without the roads, which are 0.6 there, all 5 m wide
// Straight pixels of 2.5 m would show up close.
cover = smoothstep(0.35, 0.65, cover + 0.35 * (g.noise(m, 2.1) - 0.5) + 0.2 * (g.noise(m, 0.6) - 0.5));
cover.g *= 1 - 0.7 * smoothstep(150, 300, m.z); // on the heights, rough pasture
cover.a = lerp(cover.a, min(cover.a, yard), smoothstep(0, 0.5, way));
// Worn edges, and a width that comes and goes; a paved one keeps its own.
float worn_ = way * (1 - paved);
float edge_ = half_ * (1 + worn_ * 0.7 * (g.noise(m, 19) - 0.5)) - middle;
edge_ += lerp(1.3, 0.35, paved) * (g.noise(m, 2.3) - 0.5) + lerp(0.7, 0.25, paved) * (g.noise(m, 0.6) - 0.5);
float trod = way * smoothstep(-1, 1, edge_ / max(lerp(0.45, 0.12, paved), g.px * exp2(g.slant)));
float margin = way * smoothstep(-lerp(1.6, 3.2, paved), 0, edge_);
// The way along the coast: Vilarrube -25000, Cedeira -21500, San Andres -10000, Herbeira -5300, Ortegal 6000.
float along = m.x + m.y;
#if RELIEF
  float slope = degrees(acos(saturate(g.n.z)));
  float rock = smoothstep(0.35, 0.65, 0.62 + (slope - 55) / 45 + 0.6 * smoothstep(60, 72, slope));
  float low = smoothstep(9, 22, m.z + 10 * (g.noise(m, 9) - 0.5));
  float grows = max(low, smoothstep(0.90, 0.97, g.n.z) * smoothstep(1, 2.5, m.z));
  float scrub = (1 - rock) * grows;
  float exposed = 1 - grows, open = 1;
#elif GRASS
  float rock = 0, scrub = 1, exposed = 0, open = lerp(0.8, 1, A);
#else
  float rock = V.r, scrub = V.g, exposed = saturate(4 * V.b), open = A;
#endif
// The mask of the beaches has holes along the shore of the bay of Cedeira.
[branch] if (known && !distantPhoto && m.z < 2) {
  float bay = 1 - smoothstep(0.85, 1.1, length((m.yx - float2(-10720, -10800)) / float2(230, 330)));
  cover.r = max(cover.r, bay * smoothstep(0.93, 0.97, g.n.z) * (1 - smoothstep(1.0, 1.6, m.z)) * (1 - cover.a) * (1 - rock));
}
// The masks take all the low ground for shingle. Where it is flat, behind beaches and in the valleys, plants grow;
// below open cliffs, only from some metres up.
[branch] if (known && !distantPhoto && m.z < 30) {
  float least = lerp(0.8, 6, smoothstep(-15000, -13000, along));
  float plain = smoothstep(0.93, 0.975, g.n.z) * smoothstep(least, least + 0.8, m.z) * (1 - rock);
  scrub = max(scrub, plain);
  exposed *= 1 - plain;
}
// The town of Cedeira stands behind walls: worn earth and short grass above the tide, no shingle and no spray.
float town = 0;
[branch] if (known && !distantPhoto && m.z < 25) {
  town = 1 - smoothstep(0.85, 1.05, length((m.yx - float2(-11300, -10450)) / float2(1250, 750)));
  town *= smoothstep(1.2, 1.8, m.z) * (1 - smoothstep(12, 25, m.z)) * smoothstep(0.72, 0.84, g.n.z) * (1 - rock);
  scrub = max(scrub, town);
  exposed *= 1 - town;
}
#if !GRASS
// Small outcrops and stones among the heath of the heights; none in fields, woods and yards.
[branch] if (known && !distantPhoto && m.z > 40) {
  float crag = 0.5 * g.noise(m, 23) + 0.3 * g.noise(m, 5) + 0.2 * g.noise(m, 1.2);
  crag = smoothstep(0.66, 0.74, crag + 0.05 * smoothstep(150, 450, m.z));
  float stray = smoothstep(0.80, 0.90, 0.45 * g.noise(m, 11) + 0.55 * g.noise(m, 0.8));
  crag = max(crag, stray) * smoothstep(40, 110, m.z) * (1 - cover.g) * (1 - cover.b) * (1 - cover.a) * (1 - margin);
  rock = max(rock, crag);
  scrub *= 1 - crag;
}
#endif
rock *= 1 - cover.r;
scrub *= 1 - cover.r;
// The swell keeps the rock wet up to some height, and lichen blackens it above.
float reach = 2.5 + 2.2 * SWELL, over = m.z + 5 * (g.noise(m, 8) - 0.5);
float wet = exposed * (1 - smoothstep(0.2 * reach, reach, over));
float black = exposed * (1 - smoothstep(reach + 1, reach + 9, over));

float2 fade = float2(1 - smoothstep(50, 250, away), lerp(1, 0.35, smoothstep(300, 1200, away)));
float3 bump, stoneBump = 0, turfBump = 0;
float ragged = g.noise(m, 1.3) - 0.5 + 0.8 * (g.noise(m, 4.7) - 0.5) + 0.6 - open;

// --- Rock --------------------------------------------------------------------
float3 stone = 0, stoneSize = 1, colour = 0;
float smoothness = 0;
float3 bed = float3(dot(m, float3(-0.08, 0.96, 0.26)), dot(m, float3(-0.066, -0.006, 0)), dot(m, float3(-0.001, 0.017, -0.064)));
float isTurf = scrub;
[branch] if (scrub < 0.985) {
  // Dark and rusty at Herbeira, banded from O Limo to Ortegal, paler and warmer from San Andres on.
  float rusty = smoothstep(-9000, -6500, along) * smoothstep(-1500, -3500, along);
  float banded = smoothstep(2500, 4500, along), pale = smoothstep(-11000, -15000, along);
  float rust = 0.09 * rusty + 0.6 * g.noise(m, 17) + 0.4 * g.noise(m, 2.3);
  rust = 0.6 * smoothstep(0.62, 0.95, rust) * smoothstep(0.25, 0.75, g.noise(m, 0.8));
  float3 tone = lerp(float3(0.045, 0.051, 0.048), float3(0.085, 0.092, 0.080), g.noise(m, 38));
  tone = lerp(tone, float3(0.098, 0.103, 0.088), (0.5 + 0.35 * banded) * g.noise(bed, 2.6));
  tone *= 1 - 0.22 * rusty - 0.15 * banded;
  tone *= lerp(1, float3(1.55, 1.38, 1.18), pale);
  tone = lerp(tone, lerp(float3(0.110, 0.084, 0.058), float3(0.120, 0.074, 0.042), rusty), rust);
  // Pale lichen on what the rain and the sun reach.
  tone = lerp(tone, float3(0.145, 0.148, 0.130), 0.40 * smoothstep(0.62, 0.9, g.noise(m, 0.7) * 0.5 + g.noise(m, 5) * 0.5) * open * (1 - wet));
  float bare = saturate(rock / max(1 - scrub, 0.01));
  float isRock = bare;
  float3 loose = 1;
  [branch] if (bare > 0.02) {
    stoneSize = g.layer(TRock, TRockSampler, float2(3.1, 13), 0.9, fade * float2(1, 0.65), 1.1, bump);
    [branch] if (rust > 0.02 && fade.x > 0) {
      float3 other = 0;
      float2 v = g.wrap(TOchre, TOchreSampler, 2.6, 0.9, other, 0.9);
      stoneSize.x = lerp(stoneSize.x, v.x * stoneSize.z, rust * fade.x);
    }
    stoneBump = bump;
  }
  [branch] if (bare < 0.98) {
    loose = g.layer(TScree, TScreeSampler, float2(2.3, 9), 6.28, fade, 1.0, bump);
    // Sand between the stones at the water.
    float sand = smoothstep(0.75, 0.95, g.n.z) * (1 - smoothstep(1.5, 4, m.z)) * smoothstep(0.55, 0.9, 1.5 - open - 0.4 * loose.y);
    [branch] if (sand > 0.01) {
      float3 other = 0;
      float2 v = g.wrap(TSand, TSandSampler, 1.9, 6.28, other, 0.6);
      loose.x = lerp(loose.x, v.x * 1.3, sand);
      bump = lerp(bump, other, sand);
    }
    float push = stoneSize.y - loose.y + ragged;
    isRock = smoothstep(0.4, 0.6, bare + 4 * bare * (1 - bare) * 0.6 * push);
  }
  stone = lerp(float3(0.078, 0.080, 0.073) * loose.x, tone * stoneSize.x, isRock);
  stoneBump = lerp(bump, stoneBump, isRock);
  stoneSize.y = lerp(loose.y, stoneSize.y, isRock);
  stone *= 1 - 0.45 * black;
}

float soaked = 0;
// --- Beaches -----------------------------------------------------------------
[branch] if (cover.r > 0.01) {
  float3 beachBump;
  float3 grain = g.layer(TSand, TSandSampler, float2(1.9, 14), 6.28, fade, 0.7, beachBump);
  float3 tone = lerp(float3(0.56, 0.450, 0.295), float3(0.47, 0.370, 0.235), g.noise(m, 26));
  // Wet where the last waves came, with dark lines of seaweed.
  float damp = 1 - smoothstep(0.5, 0.95 + 0.15 * SWELL, m.z + 0.5 * (g.noise(m, 14) - 0.5));
  // What the tide has just left is a mirror, with drier banks.
  soaked = cover.r * (1 - smoothstep(0.35, 0.75, m.z + 0.5 * (g.noise(m, 31) - 0.5) + 0.2 * (g.noise(m, 5) - 0.5)));
  float weed = smoothstep(0.35, 0, abs(m.z - 2.1 - 0.5 * (g.noise(m, 20) - 0.5))) * smoothstep(0.55, 0.8, g.noise(m, 1.7));
  tone = lerp(tone, float3(0.265, 0.210, 0.140), damp) * (1 - 0.5 * weed);
  tone *= lerp(1, float3(0.66, 0.68, 0.72), soaked);
  stone = lerp(stone, tone * lerp(1, grain.x, 0.6 - 0.4 * soaked), cover.r);
  stoneBump = lerp(stoneBump, beachBump * (1 - 0.95 * soaked), cover.r);
  stoneSize.y = lerp(stoneSize.y, grain.y, cover.r);
  wet = lerp(wet, 0, cover.r);
  smoothness = cover.r * damp;
}

// --- Below the tide line: sand, and rock dark with weed where it is steep --------
// No plant of the land grows there, whatever the map says. Beaches have their own wet sand down to the water.
float tide = m.z + 0.8 * (g.noise(m, 4) - 0.5) + 0.3 * (g.noise(m, 0.9) - 0.5) + 1.2 * cover.r;
float bed_ = 1 - smoothstep(-0.3, 0.8, tide);
// Above it, a band that the waves keep wet.
wet = max(wet, 0.55 * (1 - smoothstep(0.8, 2.0, tide)) * (1 - cover.r) * (1 - town));
[branch] if (bed_ > 0) {
  // The mask of the beaches ends in straight lines out at sea: under the water only slope and depth count.
  float sunk = 1 - smoothstep(-1.6, -0.4, m.z + 0.8 * (g.noise(m, 13) - 0.5));
  float steep = max(1 - smoothstep(0.78, 0.92, g.n.z + 0.1 * (g.noise(m, 3) - 0.5)), rock); // the flat ledges of a reef are no sand
  float weedy = smoothstep(0.52, 0.68, 0.6 * g.noise(m, 34) + 0.4 * g.noise(m, 8));
  weedy *= max(1 - smoothstep(0.955, 0.985, g.n.z + 0.02 * (g.noise(m, 60) - 0.5)), smoothstep(-6, -13, m.z));
  weedy = max(weedy * lerp(1 - cover.r, 1, sunk), steep);
  float3 weeds = lerp(float3(0.038, 0.041, 0.026), float3(0.072, 0.068, 0.042), g.noise(m, 1.6));
  float3 floor_ = float3(0.235, 0.198, 0.138);
  // Salt marsh: mud and glasswort where the tide comes and there is no beach.
  float marsh = (1 - cover.r) * (1 - steep) * smoothstep(0, 0.25, m.z);
  floor_ = lerp(floor_, lerp(float3(0.115, 0.096, 0.062), float3(0.078, 0.092, 0.036), smoothstep(0.4, 0.6, 0.6 * g.noise(m, 15) + 0.4 * g.noise(m, 3))), marsh);
  stone = lerp(stone, lerp(floor_, weeds, weedy * (1 - marsh)), bed_);
  stoneBump *= 1 - bed_ * (1 - steep);
  wet *= 1 - bed_;
  smoothness = lerp(smoothness, lerp(0.45, 0.8, weedy), max(sunk, bed_ * (1 - cover.r)));
  soaked *= 1 - sunk;
  // The mask of the hollows is known only where there are tiles: under the sea their borders would show.
  open = lerp(open, 1, sunk);
  scrub *= 1 - bed_;
  isTurf = min(isTurf, scrub);
}

// --- Turf --------------------------------------------------------------------
float3 turf = 0;
[branch] if (scrub > 0.015) {
  float3 blade = g.layer(THeath, THeathSampler, float2(2.7, 11), 6.28, float2(fade.x, lerp(1, 0.6, smoothstep(300, 1200, away))), 1.5, turfBump);
  // From afar, the same mottling in patches of some metres: without it the turf is a blur.
  float mid = smoothstep(90, 350, away);
  [branch] if (mid > 0) {
    float2 v = g.wrap(THeath, THeathSampler, 43, 6.28, turfBump, 1.6 * mid);
    blade.x *= lerp(1, pow(max(v.x, 0.05), 1.3), mid);
    blade.y = lerp(blade.y, 0.4 * blade.y + 0.6 * v.y, mid);
  }
  // Up close, single tufts: a third, smaller size, with more contrast.
  float near = GRASS ? 0 : 1 - smoothstep(25, 90, away);
  [branch] if (near > 0) {
    float2 v = g.wrap(TScrub, TScrubSampler, 0.9, 6.28, turfBump, 1.6 * near);
    blade.x *= lerp(1, pow(max(v.x, 0.05), 1.2), near);
    blade.y = lerp(blade.y, 0.5 * blade.y + 0.5 * v.y, near);
  }
  float3 tone;
  bool painted = known && !distantPhoto;
  if (painted) // tools/geo/paint.py: dry and green grass, gorse, heath, bracken and fields
  {
    tone = seen.rgb;
    // The green of April on this wind-burnt ground is an olive one, but for the fields.
    tone.g -= lerp(0.55, 0.25, cover.g) * max(tone.g - 1.04 * tone.r, 0);
    // Tussocks: pale tips and dark gaps, at half a metre, two and seven.
    float tuft = 0.40 * g.noise(m, 0.55) + 0.35 * g.noise(m, 1.9) + 0.25 * g.noise(m, 7);
    float rough = 1 - 0.65 * cover.g;
    tone *= 1 + rough * 1.5 * (tuft - 0.5);
    tone = lerp(tone, tone * float3(1.22, 1.06, 0.86), rough * smoothstep(0.55, 0.75, g.noise(m + 90, 2.6)));
    tone *= lerp(0.90, 1.10, g.noise(m, 21));
    // Dunes: pale low ground, sand among the marram grass.
    float pale = dot(seen.rgb, float3(0.3, 0.6, 0.1));
    float dune = smoothstep(0.050, 0.075, pale) * (1 - smoothstep(9, 13, m.z)) * (1 - cover.g) * (1 - cover.b);
    dune *= 1 - smoothstep(0.8, 1.15, length((m.yx - float2(-12650, -12480)) / float2(950, 480))); // Vilarrube
    float open_ = smoothstep(0.42, 0.62, 0.35 * g.noise(m, 9) + 0.35 * g.noise(m, 2.2) + 0.3 * smoothstep(0.065, 0.110, pale));
    tone = lerp(tone, lerp(float3(0.185, 0.165, 0.080), float3(0.46, 0.38, 0.26), open_) * lerp(0.8, 1.2, tuft), dune);
    float worn = smoothstep(0.40, 0.62, 0.5 * g.noise(m, 12) + 0.3 * g.noise(m, 3) + 0.2 * g.noise(m, 0.7));
    tone = lerp(tone, lerp(float3(0.082, 0.092, 0.043), float3(0.155, 0.130, 0.094), worn) * lerp(0.85, 1.15, tuft), 0.85 * town * (1 - cover.b));
  }
  else {
  tone = lerp(float3(0.050, 0.062, 0.027), float3(0.088, 0.086, 0.043), g.noise(m, 21));
  tone = lerp(tone, float3(0.120, 0.106, 0.062), 0.5 * smoothstep(0.45, 0.9, g.noise(m, 3.1)));
  float bright = dot(seen.rgb, float3(0.3, 0.6, 0.1));
  // The photograph gives the colour on the flat, less on slopes.
  float trust = known ? lerp(0.25, 0.85, smoothstep(0.62, 0.86, g.n.z)) : 0;
  float3 guide = max(lerp(bright, seen.rgb, 1.45), 0) * float3(0.30, 0.285, 0.25);
  tone = lerp(tone, max(guide, float3(0.012, 0.019, 0.008)), trust);
  }
  // The floor of a wood is litter and bracken, and from afar it is its own canopy.
  float canopy = cover.b * smoothstep(250, 900, away);
  tone = lerp(tone, lerp(float3(0.040, 0.036, 0.020), float3(0.032, 0.048, 0.022) * lerp(0.6, 1.5, g.noise(m, 11)), saturate(canopy)), 0.9 * cover.b);
  // The borders of the patches follow the tufts.
  float bush = smoothstep(0.55, 0.72, 0.6 * g.noise(m, 6) + 0.25 * g.noise(m, 1.4) + 0.15 * g.noise(m, 0.4) + 0.2 * (blade.y - 1));
  bush *= (painted ? 0.5 : 0.6) * (1 - town) * (1 - cover.g) * (1 - cover.b);
  float3 dark = lerp(float3(0.024, 0.036, 0.016), float3(0.046, 0.036, 0.029), smoothstep(0.4, 0.7, g.noise(m + 50, 9)));
  [branch] if (bush > 0.02 && fade.x > 0) {
    float3 other = 0;
    float2 v = g.wrap(TScrub, TScrubSampler, 2.0, 6.28, other, 1.6);
    blade.x = lerp(blade.x, v.x * blade.z, bush * fade.x);
    blade.y = lerp(blade.y, v.y + 0.4, bush * fade.x);
    turfBump = lerp(turfBump, other, bush * fade.x);
  }
  tone = lerp(tone, dark, bush);
  // Bleached tips and dark feet.
  tone *= lerp(float3(0.72, 0.78, 0.80), float3(1.28, 1.20, 1.10), saturate(blade.y - 0.5));
  float push = blade.y - stoneSize.y + ragged;
  isTurf = smoothstep(0.34, 0.66, scrub + 4 * scrub * (1 - scrub) * 0.6 * push);
  turf = tone * blade.x;
#if GRASS
  turf = tone * lerp(0.95, 1.3, A);
#endif
}

colour = lerp(stone, turf, isTurf);
// Roads and yards.
colour = lerp(colour, lerp(float3(0.085, 0.084, 0.082), float3(0.17, 0.162, 0.145), g.noise(m, 9)) * lerp(0.8, 1.2, g.noise(m, 0.7)), cover.a * 0.9);
#if !GRASS
[branch] if (margin > 0.01) {
  float grain = g.noise(m, 0.35), patchy = g.noise(m, 7), near_ = saturate(1.3 - g.px / 0.45);
  // Sand and loose stones, for who stands on it.
  float grit = 0.55 * g.noise(m, 0.05) + 0.45 * g.noise(m, 0.13), pebble = smoothstep(0.72, 0.9, g.noise(m + 7, 0.08));
  // The margins: short dry grass and stones that the wheels throw out.
  float3 dry = lerp(float3(0.120, 0.112, 0.056), float3(0.175, 0.150, 0.098), 0.6 * patchy + 0.4 * grain);
  colour = lerp(colour, dry, margin * lerp(0.45, 0.65, paved) * lerp(0.6, 1.2, grain));
  // Beside the asphalt, gravel that ends raggedly in worn grass (its deck has only a hand of it: streets.py).
  float gravel = paved * way * smoothstep(-0.35, 0.15, edge_ + 0.35 + 1.3 * patchy * g.noise(m, 1.4) + 0.5 * (grain - 0.5));
  colour = lerp(colour, float3(0.185, 0.172, 0.145) * lerp(0.75, 1.25, 0.5 * grain + 0.5 * grit), gravel * lerp(0.55, 0.9, grain));
  // Earth: two ruts with grass between them, more of it where fewer people pass.
  float used = smoothstep(0.25, 0.7, 0.6 * g.noise(m, 90) + 0.4 * g.noise(m, 23));
  float rut = smoothstep(0.50, 0.12, abs(middle - 0.75)), crown = smoothstep(0.55, 0.2, middle);
  rut = lerp(0.4, rut, near_);
  crown = lerp(0.3, crown, near_) * smoothstep(0.2, 0.6, 0.5 * patchy + 0.3 * grain + 0.45 - 0.5 * used);
  float3 earth = lerp(float3(0.215, 0.178, 0.122), float3(0.150, 0.135, 0.108), g.noise(m, 31));
  earth *= lerp(0.8, 1.2, grain) * lerp(1.06, 0.84, rut) * lerp(0.92, 1.08, g.noise(m, 3)) * lerp(0.78, 1.22, grit);
  earth = lerp(earth, float3(0.29, 0.27, 0.225), 0.6 * pebble);
  float bare = trod * (1 - 0.85 * crown) * lerp(0.62, 1, max(used, 0.8 * rut)) * lerp(0.8, 1.1, grit);
  // Asphalt of many ages, paler where the wheels go; as dark as that of the decks, whose material is darker.
  float3 tar = lerp(float3(0.047, 0.046, 0.044), float3(0.072, 0.070, 0.066), 0.6 * g.noise(m, 37) + 0.4 * patchy);
  tar *= lerp(0.93, 1.07, grain) * (1 + 0.10 * near_ * smoothstep(0.5, 0.1, abs(middle - 0.9)));
  colour = lerp(colour, lerp(earth, tar, paved), lerp(bare, trod, paved));
  float flat = trod * lerp(0.6, 0.92, paved);
  stoneBump *= 1 - flat;
  turfBump *= 1 - flat;
  // The sides of the ruts, some 6 cm deep.
  float side_ = clamp((middle - 0.75) / 0.2, -1, 1) * smoothstep(0.5, 0.25, abs(middle - 0.75));
  stoneBump.xy -= aside.yx * side_ * 0.35 * trod * near_ * (1 - paved);
  turfBump.xy -= aside.yx * side_ * 0.35 * trod * near_ * (1 - paved);
}
#endif
colour *= lerp(0.35, 1, open);
colour *= lerp(1, float3(0.32, 0.34, 0.34), wet);
bump = lerp(stoneBump, turfBump, isTurf);
bump -= g.n * dot(bump, g.n);
#if GRASS
  bump = 0.5 * blade_n * (blade_n.z < 0 ? -1 : 1);
#endif
N = normalize(lerp(g.n, float3(0, 0, 1), 0.9 * soaked * (1 - isTurf)) + bump); // a film of water lies level
#if GRASS
  N *= Parameters.TwoSidedSign; // Unreal turns it round on the back of a blade
#endif
// Rain wets everything: the rock shines, the turf only darkens.
float rained = RAIN * lerp(0.6, 1, saturate(g.n.z + 0.3));
colour *= 1 - 0.42 * rained * (1 - wet);
wet = max(wet, 0.8 * rained);
R = lerp(lerp(0.92, 0.35, max(wet * (1 - 0.6 * isTurf), smoothness)), 0.08, soaked * (1 - isTurf));
return clamp(colour, 0.003, 0.6);
