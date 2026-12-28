"""Poses of the gull, on the skeleton of the gannet (see its rig.py for the bones and the angles)."""

import math

from common import smooth
from gannet_module import gannet

_gannet = gannet("rig")
BONES, NAMES, pose, add_wing = (
    _gannet.BONES,
    _gannet.NAMES,
    _gannet.pose,
    _gannet.add_wing,
)

_weights = _gannet.strip_weights


def strip_weights(kind, pts, t, s):
    """As the gannet's, but the arm goes over into the hand little by little, so that the closed wrist
    has neither a step nor a gap."""
    w = _weights(kind, pts, t, s)
    if kind == "sheet":
        k = 0.5 * smooth(1.35, 2.0, s)
        w["p0"] = k * w["sheet2"]
        w["sheet2"] = (1 - k) * w["sheet2"]
    elif isinstance(kind, int) and kind < 3:
        k = (0.42, 0.22, 0.08)[kind]
        w = {n: (1 - k) * v for n, v in w.items()}
        w["sheet2"] = k + 0 * t
    return w


_gannet.strip_weights = strip_weights

DIVE = {
    "sweep": (72, -44, 84, 18, 70),
    "lift": (-7, -13, -11, -10, -12),
    "twist": (0, 5, 11, 11, 11),
}
# against the wind: bent wings, open tail and hanging legs
HOVER = {
    "sweep": (-14, 4, 16, 4, 30),
    "lift": (30, 14, -4, -8, -14),
    "twist": (14, 12, 8, 4, 0),
}


def _float(f, n, paddle=0):
    """High on the water, which is at height 0, with the tail and the wingtips out of it."""
    a = 2 * math.pi * f / n
    k = math.sin(a)
    feet = (64 + 34 * k, 64 - 34 * k) if paddle else (74 + 5 * k, 74 - 5 * k)
    return pose(
        DIVE,  # out of sight: the closed wing is shown
        pitch_body=3 + (1.2 if paddle else 0.8) * k,
        neck=(58, 32, -92 + (2.5 * math.sin(2 * a) if paddle else 0)),
        tail=3,
        spread=-9,
        feet=feet,
        feet_out=4,
        z=3.4 + 0.35 * math.cos(a),
        x=0.3 * math.sin(2 * a) if paddle else 0,
    )


def _stand(f, n):
    """At ease: a leg a little before the other, toes turned out, and the feet flat and still while the
    body breathes over them."""
    k = math.sin(2 * math.pi * f / n)
    turns, at = pose(
        DIVE,  # out of sight: the closed wing is shown
        pitch_body=12 + 0.4 * k,
        neck=(62, 26, -99 - 0.4 * k),
        tail=3,
        spread=-9,
        feet=(86 - 0.4 * k, 86 - 0.4 * k),
        feet_out=2,
        webs=96,
        z=-2.0 + 0.08 * k,
        x=2.0,
    )
    for side, leg, out in (("l", 103, 10), ("r", 94, -7)):
        turns["foot_" + side] = _gannet.rot("x", 0.2 * out) @ _gannet.pitch(leg)
        turns["web_" + side] = _gannet.rot("z", out) @ _gannet.pitch(194)
    return turns, at


ACTIONS = {
    "float": (60, _float),
    "swim": (30, lambda f, n: _float(f, n, paddle=1)),
    "stand": (60, _stand),
}

# The open wing, only for the renders.
STILLS = {
    **_gannet.STILLS,
    "arrow": lambda: pose(DIVE, neck=(-4, 0, 4), spread=-9),
    "hover": lambda: pose(
        HOVER, 24, (-6, -8, -14), tail=-16, spread=9, feet=(48, 56), feet_out=3, webs=22
    ),
}
