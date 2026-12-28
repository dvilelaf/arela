// The swell near land. This text is the inside of a struct, in the shader (sea.py) and in C++
// (arela/hlsl.h): only words that both languages share. docs/shore.md explains the model.
//
// The struct around it gives:
//   float4 wave(int i)      east and north wave number, amplitude, phase now at the anchor
//   float4 pattern(float2 uv) the tiling texture of the sea: lace, bubbles, patches, ragged edges
//   float2 Ahead            direction in which the swell of the field travels in deep water
//   float Pulse             rad/s of the main swell
//   float Usual             m, its significant height in the open sea
//   float2 Rank             the luck of the waves at the anchor (arela::Ocean::frame)
//   float2 Grain            the anchor over 47 m, its fraction

// Sums of the swell at a point: the crest of the whole is where its angle is 0.
float2 Sum, Along, Across;

// p: metres from the anchor. extra: metres of deep water lost on the way (field).
void swell(float2 p, float extra, int count) {
  float2 side = float2(-Ahead.y, Ahead.x);
  float walked = extra + dot(p, Ahead), aside = dot(p, side);
  Sum = Along = Across = float2(0, 0);
  for (int i = 0; i < count; ++i) {
    float4 w = wave(i);
    float u = w.x * Ahead.x + w.y * Ahead.y, v = w.x * side.x + w.y * side.y;
    float s, c;
    sincos(u * walked + v * aside + w.w, s, c);
    float2 e = float2(s * w.z, -c * w.z);
    Sum = Sum + e;
    Along = Along + e * u;
    Across = Across + e * v;
  }
}

// Share that is left of the waves of the wind: less in shelter and in the shallows.
float wind(float distance, float ground, float open) {
  return lerp(0.35, 1, smoothstep(0.1, 0.75, open)) * smoothstep(-0.3, 5, -ground)
       * smoothstep(-2, 12, distance);
}

// Results of surf().
float Height;     // m, of the water
float2 Slope;     // of the water
float Fresh, Lace; // foam that breaks now, and what it leaves
float Wet;        // the water has been here a moment ago
float Film;       // m of moving water over the beach
float Reach;      // 1 on the part of a beach that waves can reach, 0 elsewhere
float2 Slide;     // m that the foam has been carried from where it was born
float Age;        // s since the last crest
float Hit;        // m of wave that has struck a rocky shore here

// A wave of height 1 around its mean. ahead: rad to the crest. n: 0 a sine, 1 about to break.
float shape(float ahead, float n) {
  float lean = ahead + 0.8 * n * (1 - cos(ahead)); // the front is steep and the back is long
  float sharp = 1 + 3 * n;
  return pow(max(0.5 + 0.5 * cos(lean), 1e-5), sharp) - 0.564 / sqrt(sharp + 0.27);
}

// After swell(). land: distance, ground, extra, high. more: turn, sand, open.
void surf(float2 p, float4 land, float4 more) {
  float2 side = float2(-Ahead.y, Ahead.x);
  float size = length(Sum), phase = atan2(Sum.y, Sum.x);
  float depth = max(-land.y, 0), sand = more.z;
  float turn = 6.2831853;

  // Each wave has its own luck along its crest, and carries it to the shore: they never break all
  // at once. It travels as a wave of 12 s, near enough to all the swells.
  float carrier = 0.02795 * (land.z + dot(p, Ahead)) / turn;
  float2 at = float2(carrier / 6 + Rank.x, dot(p, side) / 560 + Rank.y);
  float open = 2 * size * land.w; // height that the wave would have if it did not break
  float feels = smoothstep(0.1, 0.5, open / (depth + 0.3));
  float4 fate = float4(0.5, 0.5, 0.5, 0.5);
  float torn = 0;
  if (feels > 0 || land.x < 60) { // the open sea does not ask
    fate = pattern(at);
    torn = pattern(p / 47 + Grain).w - 0.5;
  }
  float luck = fate.z;

  float tall = open * lerp(1, 0.5 + luck, feels);
  float room = 0.85 * depth + 0.12;
  float foot = smoothstep(55, 8, land.x) * (1 - sand); // boulders that the field does not know
  // What breaks sooner travels with the wave: with a pattern fixed to the floor, foam made a comb.
  float over = tall / room + ((fate.w - 0.5) * 0.3 + foot * 0.35) * feels;
  // Only near a beach does a wave break all along. Elsewhere it breaks in stretches of its crest,
  // some 40 to 140 m long, that travel with it.
  float whole = smoothstep(119, 70, land.x) * (0.5 + 0.5 * sand);
  float stretch = smoothstep(0.38, 0.62, fate.z * 0.55 + fate.w * 0.45);
  float broken = smoothstep(0.8, 1.3, over) * lerp(stretch, 1, whole);
  float n = max(saturate(1.15 * tall / (depth + 0.3) - 0.06), 0.22) * smoothstep(0.02, 0.2, open);
  tall = min(tall, room * lerp(1, 0.6, broken));

  // Water of the wave itself.
  Height = tall * shape(phase, n);
  float2 k = float2(0, 0);
  if (size > 1e-4)
    k = float2(dot(Sum, Along), dot(Sum, Across)) / (size * size);
  float steep = tall * (shape(phase + 0.05, n) - shape(phase - 0.05, n)) * 10;
  float2 shaped = float2(more.x, more.y) * (k.x * steep) + side * (k.y * steep);
  float2 plain = float2(more.x, more.y) * (-Along.y * land.w) + side * (-Across.y * land.w);
  Slope = plain + (shaped - plain) * saturate(n * 3);

  // Foam: a roller in front of the crest, and behind it what it leaves, that fades to lace.
  float behind = phase <= 0 ? -phase : turn - phase;
  Age = behind / Pulse;
  float period = turn / Pulse;
  float wide = 0.25 + 0.55 * broken + 0.35 * torn;
  float roller = phase > 0 ? smoothstep(wide, wide * 0.3, phase) : exp(-Age / 0.9);
  Fresh = broken * roller;
  Lace = broken * max(roller, 0.9 * exp(-Age / 5.5));

  // The shore. Every crest that arrives throws the water up the beach, or up the rock; it slows
  // down, stops and drains back before the next one.
  float strike = open * (0.5 + luck);
  float run = lerp(0.75 * strike, 0.5 * sqrt(strike), sand);
  float u = pow(saturate(Age / (0.94 * period)), 0.72);
  float level = run * 4 * u * (1 - u);
  float rough = torn * 0.35 * run;
  float up = max(land.y, -land.x * 0.022) + rough; // a beach always rises
  float close = smoothstep(16, 0, land.x);
  float film = level - up;
  Film = max(film, 0) * close * sand;
  Reach = smoothstep(0, 0.05, 0.6 * sqrt(Usual * land.w) - max(up, -land.x * 0.035)) * close * sand;
  float covered = smoothstep(-0.02, 0.06, film) * close;
  // Up to where this wave has been, the sand shines and keeps the lace for a while.
  float top = u < 0.5 ? level : run;
  Wet = smoothstep(-0.02, 0.05, top - up) * close;
  float left = Wet * exp(-Age / 5);

  float sheet = land.y + clamp(film * 0.6, -0.4, 0.4);
  float surge = Height + level * 0.8;
  Height = lerp(Height, lerp(surge, sheet, sand), close);
  Height = lerp(Height, min(Height, -0.1), smoothstep(-40, -70, land.x)); // no water in the dunes
  Slope = Slope * (1 - close * sand);

  // The edge that advances is white; when it drains, only its line and some lace stay.
  float edge = smoothstep(0.35 * run + 0.05, 0, film) * covered;
  float rising = smoothstep(0.62, 0.4, u);
  float bank = smoothstep(0.3 * run + 0.02, 0, run - up) * smoothstep(-0.03, 0.02, run - up);
  float swash = max(edge * max(rising, 0.35), covered * exp(-Age / 1.6));
  float marks = max(left * 0.62, bank * close * smoothstep(0.35, 0.55, u) * exp(-Age / 9));
  float felt = smoothstep(0.05, 0.4, strike);
  Fresh = lerp(Fresh, max(Fresh * smoothstep(0, 6, land.x), swash * felt), close * sand);
  Lace = lerp(Lace, max(Lace * covered, marks * felt), close * sand);

  // Rock: the water bursts against it, turns white and the belt spreads while it dies.
  float belt = (2.5 + 4 * strike) * (0.45 + 0.55 * saturate(Age / 2.5)) * (1 + torn);
  float wash = smoothstep(belt, belt * 0.25, land.x) * felt * (1 - sand);
  Fresh = max(Fresh, wash * exp(-Age / 1.8));
  Lace = max(Lace, wash * max(0.35, exp(-Age / 7)));
  Hit = (1 - sand) * strike * smoothstep(1, 3, depth + 2);

  // The foam rides up with the water and comes back with it.
  float carried = level / 0.07 * close * sand + (1 - exp(-Age / 3)) * -4 * wash;
  float2 way = float2(more.x, more.y);
  Slide = way * (carried / max(length(way), 0.01));
}
