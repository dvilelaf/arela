"""Bones and poses of the falcon: those of ../gannet/rig.py with its own places and angles."""

import math

import body
import numpy as np
from common import smooth
from nor import load
from planform import LE, TE, W

_nor = load("rig")
BONES, NAMES, GLIDE = _nor.BONES, _nor.NAMES, _nor.GLIDE
pose, rot, add_wing = _nor.pose, _nor.rot, _nor.add_wing

# (head, tail) of the bones whose height or side are not those of the gannet, on the left
_T = body.TAIL_X
_PLACES = {
    "neck1": ((body.NECK1, 0, 0.5), (body.NECK2, 0, 1.0)),
    "neck2": ((body.NECK2, 0, 1.0), (body.HEAD, 0, 1.4)),
    "head": ((body.HEAD, 0, 1.4), (20.5, 0, 1.4)),
    "jaw": (body.JAW, (21.9, 0, 0.4)),
    "tail": ((_T, 0, 0.75), (-14, 0, 0.7)),
    "tail_l": ((_T - 0.3, 0.35, 0.75), (-14, 1.8, 0.5)),
    "web_l": (body.ANKLE, (-11, 1.8, -1.6)),
    "closed_l": ((7, 4.2, 1.0), (-5, 3.6, 1.0)),
    "closedtip_l": ((-3.5, 2.2, 1.6), (-14, 0.8, 1.2)),
}
for _n, _ends in _PLACES.items():
    BONES[_n] = (BONES[_n][0], *_ends)
    if _n.endswith("_l"):
        _r = _n[:-1] + "r"
        BONES[_r] = (BONES[_r][0], *(tuple(np.array(p) * [1, -1, 1]) for p in _ends))

_weights = _nor.strip_weights


def strip_weights(kind, pts, t, s):
    """As the gannet's, but the arm goes over into the hand little by little: the last secondaries
    follow the first primary in part, and the first primaries the arm. In one step, a beat opened
    the wing like a scissor at the wrist."""
    w = _weights(kind, pts, t, s)
    if kind == "sheet":
        x, y = pts[..., 0], pts[..., 1]
        if (LE(y) - x).max() > 0.85 * (LE(y) - TE(y)).max():  # a secondary
            k = 0.60 * smooth(1.0, 2.0, s)
            w["p0"] = k * w["sheet2"]
            w["sheet2"] = (1 - k) * w["sheet2"]
        else:  # coverts past the wrist fold back with the hand, or they stand out from the shoulder
            k = smooth(W[1] - 2.5, W[1] + 1.5, y)
            w = {n: (1 - k) * v for n, v in w.items()}
            w["wrist"] = k
    elif (
        kind == "scap"
    ):  # almost of one piece, or the fold of the elbow opens a slot in them
        w = {"sheet0": 1 - 0.8 * w["sheet1"], "sheet1": 0.8 * w["sheet1"]}
    elif isinstance(kind, int) and kind < 5:
        k = (0.50, 0.36, 0.24, 0.14, 0.06)[kind]
        w = {n: (1 - k) * v for n, v in w.items()}
        w["sheet2"] = k + 0 * t
    return w


_nor.strip_weights = strip_weights

# The wings of the stoop: wrists at the neck, arms flush on the back, and the primaries under them,
# inside the body, out again only over the tail, where the tips meet.
DIVE = {
    "sweep": (84, -41, 93, 23, 54),
    "lift": (
        -20,
        -12,
        -12,
        -12,
        -15,
    ),  # those of the primaries follow the hand, as in the game
    "twist": (14, -10, -1, -1, -1),
}


def flap_wing(ph):
    """One beat, ph 0..1: 0 top, 0.5 bottom. Stiff, with a hand that flexes on the way up."""
    a = 2 * math.pi * ph
    up = max(0.0, -math.sin(a - 0.15)) ** 1.4  # 1 in the middle of the upstroke
    down = max(0.0, math.sin(a))
    return {
        "sweep": tuple(up * k for k in (18, -18, 27, 8, 34)),
        "lift": (
            6 + 30 * math.cos(a),
            3 + 32 * math.cos(a - 0.20),
            0 + 35 * math.cos(a - 0.50),
            -1 + 37 * math.cos(a - 0.66),
            -2 + 41 * math.cos(a - 0.80),
        ),
        "twist": tuple(8 * up - k * down for k in (2, 5, 9, 12, 14)),
    }


def _flap(f, n):
    a = 2 * math.pi * f / n
    return pose(
        flap_wing(f / n),
        pitch_body=1.2 * math.sin(a),
        neck=(-0.6 * math.sin(a), 0, -0.6 * math.sin(a)),
        tail=2 * math.sin(a),
        z=-0.7 * math.cos(a - 0.5),
    )


def _stand(f, n):
    k = math.sin(2 * math.pi * f / n)
    return pose(
        DIVE,  # out of sight: the closed wing is shown
        pitch_body=58 + 0.5 * k,
        neck=(8, 2, -62 - 0.5 * k),
        tail=4,
        spread=-4,
        feet=(42 - 0.5 * k, 42 - 0.5 * k),
        feet_out=2,
        webs=80,
        z=-4.0 + 0.05 * k,
        x=3.0,
    )


ACTIONS = {"stand": (60, _stand)}  # to be looked at: the game moves the bones itself
STILLS = {  # only for the renders
    "glide": lambda: pose(GLIDE),
    "beat0": lambda: _flap(0, 4),
    "beat1": lambda: _flap(1, 4),
    "beat2": lambda: _flap(2, 4),
    "beat3": lambda: _flap(3, 4),
    "arrow": lambda: pose(DIVE, neck=(-3, 0, 3), spread=-5),
}
