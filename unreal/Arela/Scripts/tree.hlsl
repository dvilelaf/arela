// The woods: how a tree moves in the wind and how it takes the light. Metres, seconds, world axes.
// tools/trees/wind.py is the same in Python, for the previews: change both.
//
// From the vertex (tools/trees/grow.py): uv0 = phase of the limb, give; uv1 = flutter, height share.
// From the game, in MPC_Wind: Wind.xy (m/s, where it goes) and Wind.zw, the way the air has gone
// since the start, added up frame by frame: Wind * Time would jump whenever the wind changes.
struct ArelaTree {
  float hash(float2 p) {
    p = frac(p * float2(0.1031, 0.1030));
    p += dot(p, p.yx + 33.33);
    return frac((p.x + p.y) * p.x);
  }
  float noise(float2 p) {
    float2 i = floor(p), f = p - i;
    f = f * f * (3 - 2 * f);
    return lerp(lerp(hash(i), hash(i + float2(1, 0)), f.x),
                lerp(hash(i + float2(0, 1)), hash(i + float2(1, 1)), f.x), f.y);
  }
  // Gusts of some 70 and 25 m that cross the wood with the air. 0 calm, 1 the heart of a gust.
  float gust(float2 p, float2 travel) {
    float g = 0.64 * noise((p - travel) / 74) + 0.36 * noise((p - 1.15 * travel) / 26 + 17.3);
    return smoothstep(0.30, 0.72, g);
  }
  // One number for each tree, from its foot.
  float seed(float2 foot) { return hash(floor(foot * 10)); }
  float force(float2 wind) { return min(length(wind) / 16, 1.3); }

  // Phase of the trembling of a leaf.
  float tremble(float3 p, float limb, float t) {
    return 6.2832 * (2.6 + 1.7 * limb) * t + dot(p, float3(7.1, 5.3, 9.7));
  }

  // World position offset (m). p: from the foot; tall: height of the model by its size.
  // detail: 1 near, 0 where offsets are switched off (300 m), so that nothing jumps there.
  float3 bend(float3 p, float2 foot, float tall, float2 uv0, float2 uv1, float2 wind, float2 travel,
              float t, float detail) {
    float own = seed(foot), power = force(wind) * detail;
    float g = gust(foot + p.xy, travel);
    float2 d = wind / max(length(wind), 0.01), side = float2(-d.y, d.x);
    // A tall tree swings slowly, a bush fast; each one in its own time.
    float beat = 2.1 / sqrt(tall) * (0.88 + 0.24 * own);
    float a = 6.2832 * (beat * t + own);
    float s2 = uv1.y * uv1.y * tall * power;
    float3 o = 0;
    o.xy = d * s2 * (0.018 + 0.050 * g + 0.020 * (0.35 + g) * sin(a));
    o.xy += side * s2 * 0.012 * (0.35 + g) * sin(1.31 * a + 2);
    // Limbs lag and nod.
    float b = 6.2832 * (beat * (1.7 + uv0.x) * t + uv0.x + own);
    float limb = uv0.y * tall * power * (0.25 + g);
    o += limb * float3(d * (0.55 * g + 0.42 * sin(b)), 0.40 * sin(b + 1.1) - 0.15 * g);
    o.z -= dot(o.xy, o.xy) / (2 * max(uv1.y * tall, 0.5)); // it bends, it does not stretch
    // Leaves tremble.
    float c = tremble(p, uv0.x, t);
    float leaf = 0.075 * uv1.x * power * (0.15 + g);
    return o + leaf * float3(sin(c), sin(1.3 * c + 1), sin(0.8 * c + 2));
  }

  // Colour of a tree among the others: lighter or darker, warmer or colder, in patches and alone.
  float3 tint(float2 foot) {
    float own = seed(foot), other = frac(own * 7.31);
    float patch = noise(foot / 130) * 0.6 + noise(foot / 41 + 5.1) * 0.4;
    float warm = 0.6 * (other - 0.5) + 0.9 * (patch - 0.5);
    return lerp(0.72, 1.32, own) * (1 + warm * float3(0.30, 0.06, -0.32));
  }

  // Leaves turn their pale side in a gust. Near, leaf by leaf; from afar, a light that crosses the
  // wood, which goes on where nothing moves any more. pale: how much this kind of tree does it.
  float3 shimmer(float3 colour, float leaf, float pale, float3 p, float2 foot, float limb, float2 wind,
                 float2 travel, float t, float detail) {
    float g = gust(foot + p.xy, travel) * force(wind);
    float spark = 0.5 + 0.5 * sin(0.5 * tremble(p, limb, t));
    float share = leaf * pale * g * lerp(0.42, spark * spark, detail);
    return lerp(colour, colour * float3(1.30, 1.28, 1.42) + 0.012, saturate(share));
  }
};
