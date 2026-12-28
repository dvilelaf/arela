"""The helpers of the gannet, with the tiles of the gull in the atlas: name -> (x, y, width, height)
in pixels, y from the bottom."""

from gannet_module import gannet

_gannet = gannet("common")
ATLAS, COM_X, Mesh = _gannet.ATLAS, _gannet.COM_X, _gannet.Mesh
curve, smooth, tile_uv = _gannet.curve, _gannet.smooth, _gannet.tile_uv

_names = [
    *(f"prim_top{i}" for i in range(4, 10)),  # P5 to P10 have each their pattern
    *("prim_in0", "prim_in1"),
    *(f"prim_und{i}" for i in range(4, 10)),
    *("prim_in_und", "sec_und", "sec_top0", "sec_top1"),
    *("cov_g0", "cov_g1", "cov_g2", "cov_w0"),
    *("tail_top", "tail_und", "scap", "bill_up", "bill_low", "foot"),
]
TILES = _gannet.TILES  # tile_uv looks there
for _name in [n for n, (_, _, w, h) in TILES.items() if (w, h) == (512, 128)]:
    del TILES[_name]
for _i, _name in enumerate(_names):
    TILES[_name] = ((_i % 4) * 512, 1024 - 128 * (_i // 4 + 1), 512, 128)
TILES["leg"], TILES["tert"] = (1280, 0, 256, 128), (1536, 0, 512, 128)
