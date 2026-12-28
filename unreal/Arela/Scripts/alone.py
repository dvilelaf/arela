"""Brings what has a mesh of its own into /Game/Generated: the Garita da Herbeira and the beacon of Pedras
de Media Mar, so that they need nothing else of the coast to be imported again. Run by scripts/ue-build
after coast.py, whose M_House they wear; the reef of the beacon wears M_Cliff."""

import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import limo

for source in sorted(Path(os.environ["ARELA_ALONE"]).glob("*.glb")):
    worn = "M_Cliff" if source.stem == "Arrecife" else "M_House"
    limo.tile(source, f"{limo.DIR}/{source.stem}", worn, fallback=0.2)
