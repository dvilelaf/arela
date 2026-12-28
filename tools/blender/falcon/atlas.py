"""The tiles of the falcon's atlas, in the place of those of the gannet in common.TILES."""

from common import ATLAS, TILES

LONG = [
    "prim_top0",
    "prim_top1",
    "prim_top2",
    "prim_und0",
    "prim_und1",
    "prim_und2",
    "sec_top0",
    "sec_top1",
    "sec_top2",
    "sec_und0",
    "sec_und1",
    "tail_top0",
    "tail_top1",
    "tail_top2",
    "tail_und0",
    "tail_und1",
]
SHORT = [
    "cov_l0",
    "cov_l1",
    "cov_l2",
    "cov_m0",
    "cov_m1",
    "cov_m2",
    "cov_d0",
    "cov_d1",
    "cov_d2",
    "cov_u0",
    "cov_u1",
    "cov_u2",
    "scap0",
    "scap1",
    "scap2",
    "rump0",
    "rump1",
    "vent0",
    "vent1",
    "thigh0",
    "thigh1",
    "bill_up",
    "bill_low",
    "toe",
    "leg",
]

TILES.clear()
TILES["body"] = (0, ATLAS // 2, ATLAS, ATLAS // 2)
_x, _y = 0, ATLAS // 2 - 128  # rows of 128 pixels, filled from left to right
for _n, _w in (
    [(n, 512) for n in LONG]
    + [("arm", 1024)]
    + [(n, 256) for n in SHORT]
    + [("eye", 128), ("mouth", 128)]
):
    if _x + _w > ATLAS:
        _x, _y = 0, _y - 128
    TILES[_n] = (_x, _y, _w, 128)
    _x += _w
assert _y >= 0
