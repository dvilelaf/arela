"""The orthophoto over the tiles that have buildings, fine enough to see the colour of a roof: roofs.py

Pictures of 640 pixels (0.8 m) for squares of 512 m of the strip, ortho_roofs_<column>_<row>.jpg, for
tools/rock/village.py. Columns and rows are those of the tiles of tools/rock/coast.py."""

import json
import subprocess
import sys
from pathlib import Path

import build
import numpy as np
import sources
import strip

TILE, PIXELS = 512, 640
READER = Path(__file__).with_name("houses.py")


def tiles(rings, corner):
    """Columns and rows, from a corner, of the tiles with some corner of a footprint."""
    places = np.concatenate([np.array(ring) for ring in rings])
    return sorted(
        {tuple(x) for x in np.floor((places - corner) / TILE).astype(int).tolist()}
    )


def main():
    corner = np.array(strip.BOX[:2]) + build.ORIGIN
    box = (*corner, *(np.array(strip.BOX[2:]) + build.ORIGIN))
    rings = []
    for path in sorted((sources.DATA / "cadastre").glob("*.zip")):
        command = [sys.executable, "-I", str(READER), str(path), *map(str, box)]
        reply = subprocess.run(command, capture_output=True, check=True)
        rings += [ring for _, ring in json.loads(reply.stdout)]
    found = tiles(rings, corner)
    for column, row in found:
        west, south = corner + np.array([column, row]) * TILE
        square = (west, south, west + TILE, south + TILE)
        sources.orthophoto(f"roofs_{column}_{row}", square, (PIXELS, PIXELS))
    print(len(found), "pictures of roofs")


if __name__ == "__main__":
    main()
