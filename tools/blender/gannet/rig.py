"""Bones, poses and skin weights of the gannet.

The bones of a wing, each side with _l or _r:
  shoulder, elbow, wrist   the real ones: upper arm, forearm and hand
  sheet0, sheet1, sheet2   at the shoulder, the elbow and the wrist: they hold the skin and the
                           feathers of the arm, which keep pointing backwards while the arm closes
  p0 .. p9                 the ten primaries, innermost first, on the hand
  t0 .. t9                 their outer half, so that a feather bends

A pose gives every bone a rotation relative to the rest pose (the glide), as a 3x3 matrix in bird
axes. In the air the game makes its own poses (arela/pose.h); those here are for the clips on water
and ground and for the birds in the distance. Wing angles are five, for the upper arm, the forearm,
the hand, the innermost primary and the outermost, written for the left wing and mirrored:
  sweep  in the plane of the wing, + turns the tip backwards
  lift   about the long axis of the bird, + raises the tip
  twist  about the span, + raises the leading edge
"""

import math

import body
import numpy as np
from common import COM_X, smooth
from planform import LE, PRIM_BASE, PRIM_TIP, TE, Z0, E, S, W, bone_point, s_of_y

ARM = ["shoulder", "elbow", "wrist"]
BEND = 0.42  # where along a primary its outer half begins


def _z(p):
    return np.array([p[0], p[1], float(Z0(p[1]))])


_x = COM_X

# name: (parent, head, tail)
BONES = {
    "root": (None, (_x, 0, 0), (_x, 0, 8)),
    "body": ("root", (_x, 0, 0), (_x + 10, 0, 0.2)),
    "neck1": ("body", (body.NECK1, 0, 0.5), (body.NECK2, 0, 1.3)),
    "neck2": ("neck1", (body.NECK2, 0, 1.3), (body.HEAD, 0, 1.5)),
    "head": ("neck2", (body.HEAD, 0, 1.5), (38.5, 0, 1.3)),
    "jaw": ("head", body.JAW, (46.5, 0, 0.0)),
    "tail": ("body", (body.TAIL_X, 0, 0.9), (-34, 0, 0.8)),
    "tail_l": ("tail", (body.TAIL_X - 0.5, 0.6, 0.9), (-34, 3.2, 0.6)),
    "tail_r": ("tail", (body.TAIL_X - 0.5, -0.6, 0.9), (-34, -3.2, 0.6)),
}
for _side, _m in (("l", 1), ("r", -1)):
    _hip, _ankle = body.FOOT * np.array([1, _m, 1]), body.ANKLE * np.array([1, _m, 1])
    BONES[f"foot_{_side}"] = ("body", tuple(_hip), tuple(_ankle))
    BONES[f"web_{_side}"] = (f"foot_{_side}", tuple(_ankle), (-28, 2.9 * _m, -2.6))
    BONES[f"closed_{_side}"] = ("body", (9, 5.5 * _m, 1.5), (-15, 5.5 * _m, 1.5))
    BONES[f"closedtip_{_side}"] = (f"closed_{_side}", (-11, 3 * _m, 2), (-30, _m, 1.6))
_joints = [_z(S), _z(E), _z(W), _z(bone_point(3.0))]
_far = [_z(p) for p in PRIM_TIP]
_near = [_z(p) for p in bone_point(PRIM_BASE)]
for _side, _m in (("l", 1), ("r", -1)):
    _wing = {
        n: ("body" if i == 0 else ARM[i - 1], _joints[i], _joints[i + 1])
        for i, n in enumerate(ARM)
    }
    for _i, _n in enumerate(ARM):
        _wing[f"sheet{_i}"] = (_n, _joints[_i], _joints[_i] - [6, 0, 0])
    for _i, (_a, _b) in enumerate(zip(_near, _far)):
        _c = _a + BEND * (_b - _a)
        _wing[f"p{_i}"] = ("wrist", _a, _c)
        _wing[f"t{_i}"] = (f"p{_i}", _c, _b)
    for _n, (_parent, _a, _b) in _wing.items():
        BONES[f"{_n}_{_side}"] = (
            _parent if _parent == "body" else f"{_parent}_{_side}",
            tuple(_a * [1, _m, 1]),
            tuple(_b * [1, _m, 1]),
        )
NAMES = list(BONES)


def rot(axis, deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return np.array(
        {
            "x": [[1, 0, 0], [0, c, -s], [0, s, c]],
            "y": [[c, 0, s], [0, 1, 0], [-s, 0, c]],
            "z": [[c, -s, 0], [s, c, 0], [0, 0, 1]],
        }[axis]
    )


def pitch(deg):
    return rot("y", -deg)  # + raises the front


# ---------------------------------------------------------------- poses

ZERO5 = (0, 0, 0, 0, 0)
GLIDE = {"sweep": ZERO5, "lift": ZERO5, "twist": ZERO5}
DIVE = {
    "sweep": (72, -52, 60, 19, 77),
    "lift": (-7, -13, -11, -10, -12),
    "twist": (0, 5, 11, 11, 11),
}


def mix(a, b, f):
    return {k: tuple(x + (y - x) * f for x, y in zip(a[k], b[k])) for k in a}


def flap_wing(ph):
    """One beat, ph 0..1: 0 top, 0.5 bottom. The hand follows late and flexes on the way up."""
    a = 2 * math.pi * ph
    up = max(0.0, -math.sin(a - 0.15)) ** 1.4  # 1 in the middle of the upstroke
    down = max(0.0, math.sin(a))
    return {
        "sweep": tuple(up * k for k in (20, -17, 26, 8, 40)),
        "lift": (
            7 + 30 * math.cos(a),
            4 + 31 * math.cos(a - 0.22),
            1 + 33 * math.cos(a - 0.55),
            0 + 35 * math.cos(a - 0.72),
            -1 + 38 * math.cos(a - 0.88),
        ),
        "twist": tuple(8 * up - k * down for k in (2, 5, 9, 12, 14)),
    }


def wing_matrices(w):
    """{bone: rotation} of the left wing."""
    sweep, lift, twist = (np.array(w[k], float) for k in ("sweep", "lift", "twist"))

    def turn(s, l, t):
        return rot("x", l) @ pitch(t) @ rot("z", s)

    d = {n: turn(sweep[i], lift[i], twist[i]) for i, n in enumerate(ARM)}
    d["sheet0"] = turn(0, 0.4 * lift[0], 0.3 * twist[0])
    d["sheet1"] = turn(0, lift[:2].mean(), twist[:2].mean())
    d["sheet2"] = turn(0, lift[1:3].mean(), twist[1:3].mean())
    for i in range(10):
        f = i / 9
        s, l, t = (k[3] + f * (k[4] - k[3]) for k in (sweep, lift, twist))
        d[f"p{i}"] = d[f"t{i}"] = turn(s, l, t)
    return d


def pose(
    wing,
    pitch_body=0,
    neck=(0, 0, 0),
    jaw=0,
    tail=0,
    spread=0,
    feet=(0, 0),
    feet_out=0,
    webs=0,
    z=0.0,
    x=0.0,
):
    """Returns ({bone: rotation relative to rest, in bird axes}, offset of the body)."""
    d = {"root": np.eye(3), "body": pitch(pitch_body)}
    d["neck1"] = d["body"] @ pitch(neck[0])
    d["neck2"] = d["neck1"] @ pitch(neck[1])
    d["head"] = d["neck2"] @ pitch(neck[2])
    d["jaw"] = d["head"] @ pitch(-jaw)
    d["tail"] = d["body"] @ pitch(-tail)  # + raises the tip
    d["tail_l"] = d["tail"] @ rot("z", -spread)
    d["tail_r"] = d["tail"] @ rot("z", spread)
    d["foot_l"] = d["body"] @ rot("x", feet_out) @ pitch(feet[0])
    d["foot_r"] = d["body"] @ rot("x", -feet_out) @ pitch(feet[1])
    for side in "lr":  # + turns the toes down and forwards
        d["web_" + side] = d["foot_" + side] @ pitch(webs)
        d["closed_" + side] = d["closedtip_" + side] = d["body"]
    mirror = np.diag([1.0, -1.0, 1.0])
    for n, m in wing_matrices(wing).items():
        d[n + "_l"] = d["body"] @ m
        d[n + "_r"] = d["body"] @ mirror @ m @ mirror
    return d, (x, 0.0, z)


def _flap(f, n):
    a = 2 * math.pi * f / n
    return pose(
        flap_wing(f / n),
        pitch_body=1.2 * math.sin(a),
        neck=(-0.6 * math.sin(a), 0, -0.6 * math.sin(a)),
        tail=2 * math.sin(a),
        z=-1.3 * math.cos(a - 0.5),
    )


def _float(f, n, paddle=0):
    a = 2 * math.pi * f / n
    k = math.sin(a)
    feet = (
        (72 + 5 * k, 72 - 5 * k)
        if not paddle
        else (62 + 34 * math.sin(a), 62 - 34 * math.sin(a))
    )
    return pose(
        DIVE,  # out of sight: the closed wing is shown
        pitch_body=4 + (0.8 if not paddle else 1.2) * k,
        neck=(46, 26, -72 + (0 if not paddle else 2.5 * math.sin(2 * a))),
        tail=5,
        spread=-3,
        feet=feet,
        feet_out=4,
        z=0.35 * math.cos(a),
        x=0 if not paddle else 0.3 * math.sin(2 * a),
    )


def _stand(f, n):
    k = math.sin(2 * math.pi * f / n)
    return pose(
        DIVE,  # out of sight: the closed wing is shown
        pitch_body=34 + 0.5 * k,
        neck=(30, 10, -74 - 0.5 * k),
        tail=20,
        spread=-3,
        feet=(76 - 0.5 * k, 76 - 0.5 * k),
        feet_out=2,
        webs=74,
        z=-8.2 + 0.08 * k,
        x=9.0,
    )


# name: (frames, function(frame, frames) -> pose). Frame `frames` repeats frame 0.
# These show the closed wing (closed.py) instead of the open one.
ACTIONS = {
    "float": (60, _float),
    "swim": (30, lambda f, n: _float(f, n, paddle=1)),
    "stand": (60, _stand),
}

# The birds in the distance: still meshes of the open wing.
STILLS = {
    "glide": lambda: pose(GLIDE),
    "beat0": lambda: _flap(0, 4),
    "beat1": lambda: _flap(1, 4),
    "beat2": lambda: _flap(2, 4),
    "beat3": lambda: _flap(3, 4),
    "arrow": lambda: pose(DIVE, neck=(-4, 0, 4), spread=-6),
}

# ---------------------------------------------------------------- weights


def _between(names, at, x):
    """Linear shares of x between neighbours of the rising list `at`."""
    return {n: np.interp(x, at, np.eye(len(at))[i]) for i, n in enumerate(names)}


def sheet_weights(s, x, y):
    """Skin and feathers of the arm. Between two joints they move as the straight bone does; the
    leading edge is a tendon from the shoulder to the wrist, which stays taut as the elbow closes."""
    sheets = ["sheet0", "sheet1", "sheet2"]
    along = _between(sheets, [0, 1, 2], np.clip(s, 0, 2))
    m = np.clip((y - S[1]) / (W[1] - S[1]), 0, 1)
    tendon = {"sheet0": 1 - m, "sheet1": 0 * m, "sheet2": m}
    k = 1 - smooth(0, 0.45, (LE(y) - x) / (LE(y) - TE(y)))
    return {n: (1 - k) * along[n] + k * tendon[n] for n in sheets}


def strip_weights(kind, pts, t, s):
    x, y = pts[..., 0], pts[..., 1]
    if isinstance(kind, int):  # a primary
        k = smooth(BEND - 0.16, BEND + 0.16, t)
        return {f"p{kind}": 1 - k, f"t{kind}": k}
    if kind == "hand":
        return _between([f"p{i}" for i in range(10)], PRIM_BASE, s)
    if kind == "manus":
        return {"wrist": 1.0}
    if kind == "scap":
        # As the arm below them: closing in faster than it, they would turn inside out.
        # And not the body: a standing bird hides them.
        k = np.clip(s_of_y(y), 0, 1)
        return {"sheet0": 1 - k, "sheet1": k}
    return sheet_weights(s, x, y)


def add_wing(mesh, strips, side):
    """Adds the strips of one wing to the mesh with their weights."""
    sfx, m = ("_l", 1) if side > 0 else ("_r", -1)

    def named(w):
        return {n if n == "body" else n + sfx: v for n, v in w.items()}

    for kind, pts, uv, t, s, flip, nrm in strips.items:
        mesh.grid(
            pts * [1, m, 1],
            uv,
            named(strip_weights(kind, pts, t, s)),
            flip=flip == (m > 0),
            normals=nrm * [1, m, 1],
        )
    arm, uv = strips.arm
    s = s_of_y(arm[..., 1])
    k = smooth(1.6, 2.6, s)
    w = {n: v * (1 - k) for n, v in sheet_weights(s, arm[..., 0], arm[..., 1]).items()}
    mesh.grid(arm * [1, m, 1], uv, named({**w, "wrist": k}), flip=m < 0)
