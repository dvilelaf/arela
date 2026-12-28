// Reads the shore field (docs/shore.md) in the shader. Like shore.hlsl, it is the inside of the struct
// of sea.py, which also holds:
//   Texture2D<float4> tiles   40 x 40: place in the atlas (column, row), lowest extra and its range
//   Texture2D<float4> atlas   arela::ShoreField::atlas()
//   SamplerState edges        bilinear, clamped
//   float4 n(int i)           the numbers of the frame
float4 Land, More; // distance, ground, extra, high; gradient of the path, sand, open

void field(float2 p) {
  float2 w = n(9).xy + p;
  float2 at = float2(w.x + 14848, 5120 - w.y) / 512;
  float half_ = n(3).z;
  float2 size = float2(2080, 2 * half_ + 812), a, b;
  float low = n(1).y, range = n(1).z;
  Land = float4(120, -64, 0, 1);
  More = float4(Ahead, 0, 1);
  float4 tile = 0;
  if (all(at >= 0) && all(at < 40)) tile = tiles.Load(int3(int2(at), 0));
  if (tile.w > 0) {
    a = tile.xy * 130 + 1 + frac(at) * 128;
    b = a + float2(0, half_);
    low = tile.z;
    range = tile.w;
  } else {
    a = float2(w.x + 18000, 8000 - w.y) / 32;
    if (any(a < 0) || any(a > float2(875, 812))) return; // open sea
    a = clamp(a, 0.5, float2(874.5, 811.5)) + float2(0, 2 * half_);
    b = a + float2(875, 0);
  }
  float4 u = atlas.SampleLevel(edges, a / size, 0), v = atlas.SampleLevel(edges, b / size, 0);
  Land = float4(u.x * 240 - 120, u.y * 80 - 64, u.z * range + low, u.w * 4);
  More = float4(v.xy * 16 - 8, v.zw);
}
