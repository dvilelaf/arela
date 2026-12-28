"""What moves and lets light through, as vertex colours for the material of the game (0..1):

red    loose: how much the wind shakes it (trailing edges, wingtips, tail)
green  thin: how much light goes through (flight feathers and tail)
blue   plumage: the soft feathers of the neck, the back and the belly, which a breeze ruffles
"""

import numpy as np
from common import COM_X, smooth
from planform import LE, SPAN, TE
from rig import NAMES


def of(v, w):
    """v: vertices in cm from the root; w: weights by rig.NAMES. One colour for each vertex."""
    x, y, half = v[:, 0] + COM_X, np.abs(v[:, 1]), SPAN / 2

    def share(*bones):
        return w[:, [i for i, n in enumerate(NAMES) if n.startswith(bones)]].sum(1)

    chord = np.clip((LE(y) - x) / np.maximum(LE(y) - TE(y), 3), 0, 1)
    hand = smooth(0.55 * half, 0.98 * half, y)
    open_wing = 1 - share(
        "root", "body", "neck", "head", "jaw", "tail", "foot", "web", "closed"
    )
    wing = open_wing * smooth(0.10 * half, 0.20 * half, y)
    end = x.min()
    tail = share("tail") * (1 - smooth(end + 2, end + 0.25 * np.ptp(x), x))
    loose = (
        wing * (smooth(0.5, 1, chord) * (0.45 + 0.4 * hand) + 0.5 * hand**2)
        + 0.6 * tail
    )
    thin = np.maximum(wing * np.maximum(smooth(0.42, 0.6, chord), hand), tail)
    soft = share("body", "neck", "closed") * (1 - wing)
    return np.clip(np.stack([loose, thin, soft, np.ones_like(x)], -1), 0, 1)
