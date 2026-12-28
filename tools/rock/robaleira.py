"""Footpaths around the light of Robaleira, where the game begins, measured by us on the PNOA
orthophoto (0.1 m). What grows there: tools/trees."""

import numpy as np
from works import along

TOWER = np.array([-11999.8, -11482.6])
# From the wood to the door, and round the west side to the rocks.
PATHS = [
    [
        (-11979.6, -11523),
        (-11979.8, -11514),
        (-11981.2, -11504.5),
        (-11985.8, -11498),
        (-11992, -11495.6),
    ]
    + [(-11999, -11496), (-12008, -11496.8), (-12011.3, -11497)],
    [
        (-12021, -11508),
        (-12015.5, -11503.6),
        (-12011.3, -11497),
        (-12009.6, -11487),
        (-12008.6, -11474),
    ],
]


def paths(ground):
    """As the roads of streets.py want them: points with their height, width, paved."""
    out = []
    for path in PATHS:
        plan = along(path, 1.0)[:, :2]
        out.append((np.column_stack([plan, ground(*plan.T)]), 0.9, False))
    return out
