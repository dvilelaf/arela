"""The modules of the gannet that this bird completes: `load("rig")` is ../gannet/rig.py, although
there is a rig.py here, working on the planform and the body of the falcon."""

import importlib.util
import os

GANNET = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../gannet")


def load(name):
    spec = importlib.util.spec_from_file_location(
        f"nor_{name}", os.path.join(GANNET, f"{name}.py")
    )
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module
