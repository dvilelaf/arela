"""Which bird is built: that of the variable BIRD, the gannet without it.

The folder of another bird, tools/blender/<bird>/, holds only the modules that differ from those here,
and they are found first.
"""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BIRD = os.environ.get("BIRD") or "gannet"
NAME = BIRD.capitalize()
if BIRD != "gannet":
    sys.path.insert(0, os.path.join(HERE, "..", BIRD))
OUT = os.path.normpath(
    os.environ.get("BIRD_OUT") or os.path.join(HERE, "../../../assets", BIRD)
)
BLEND = os.path.expanduser(f"~/.cache/arela/derived/{BIRD}/{BIRD}.blend")
