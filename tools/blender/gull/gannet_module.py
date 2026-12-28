"""The modules of the gannet that the gull extends: here there is another one with the same name."""

import importlib.util
import os

HERE = os.path.dirname(os.path.abspath(__file__))


def gannet(name):
    path = os.path.join(HERE, "..", "gannet", name + ".py")
    spec = importlib.util.spec_from_file_location("gannet_" + name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module
