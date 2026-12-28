"""Renders a bird for review into ~/.cache/arela/shots/<bird>/.

build.sh shots [name ...]      names of SHOTS; none = all
"""

import math
import os
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True

from bird import BIRD, BLEND

# isort: split

from planform import SPAN

ROOT = os.path.expanduser("~/.cache/arela")
OUT = os.path.join(ROOT, "shots", BIRD)

# name: (action, frame, camera position, target, lens in mm, sun azimuth from +X towards +Y in degrees).
# For a bird of the span of the gannet: places are scaled to that of each one.
SHOTS = {
    "game": ("glide", 0, (-400, 0, 95), (30, 0, 10), 23, 115),
    "behind": ("glide", 0, (-330, 0, 55), (0, 0, 3), 55, 115),
    "side": ("glide", 0, (0, -330, 20), (0, 0, 0), 85, -60),
    "below": ("glide", 0, (-10, -30, -330), (0, 0, 0), 55, 60),
    "above": ("glide", 0, (-20, -60, 330), (0, 0, 0), 55, -70),
    "threequarter": ("glide", 0, (190, -230, 90), (0, 0, 2), 60, -60),
    "rear_quarter": ("glide", 0, (-230, 170, 110), (0, 0, 2), 60, 100),
    "head": ("glide", 0, (62, -62, 14), (31, 0, 1), 85, -50),
    "head_side": ("glide", 0, (31, -90, 4), (31, 0, 1), 95, -60),
    "ref05": ("glide", 0, (-40, -190, 260), (0, 0, 3), 55, -70),
    "ref12": ("glide", 0, (230, -110, 175), (0, 0, 2), 55, -70),
    "ref02": ("glide", 0, (60, 120, -330), (0, 0, 0), 48, 60),
    "ref04": ("beat1", 0, (40, -290, 90), (0, 0, 0), 62, -60),
    "flap_top": ("beat0", 0, (-270, 190, 60), (0, 0, 2), 50, 100),
    "flap_down": ("beat1", 0, (-270, 190, 60), (0, 0, 2), 50, 100),
    "flap_bottom": ("beat2", 0, (-270, 190, 60), (0, 0, 2), 50, 100),
    "flap_up": ("beat3", 0, (-270, 190, 60), (0, 0, 2), 50, 100),
    "flap_up_side": ("beat3", 0, (60, -300, 60), (0, 0, 2), 55, -60),
    "float": ("float", 0, (90, -270, 60), (4, 0, 6), 80, -60),
    "float_rear": ("float", 0, (-220, -150, 110), (0, 0, 5), 80, -110),
    "stand": ("stand", 0, (90, -230, 20), (-4, 0, -8), 75, -60),
    "stand_rear": ("stand", 0, (-190, -140, 90), (-6, 0, -8), 80, -110),
    "stand_feet": ("stand", 0, (70, -70, -10), (4, 0, -26), 85, -50),
    "stand_front": ("stand", 0, (210, 60, 15), (-2, 0, -8), 75, 40),
    "arrow": ("arrow", 0, (-200, 150, 110), (-4, 0, 1), 75, 100),
    "arrow_above": ("arrow", 0, (-20, -60, 260), (-3, 0, 0), 75, -70),
    "arrow_side": ("arrow", 0, (0, -260, 20), (-3, 0, 0), 85, -60),
    "eye": ("glide", 0, (52, -42, 8), (34, 0, 2), 130, -50),
    "swim": ("swim", 7, (90, -270, 10), (4, 0, 2), 80, -60),
}


def world(sc):
    w = bpy.data.worlds.new("sky")
    sc.world = w
    w.use_nodes = True
    nt = w.node_tree
    bg = nt.nodes["Background"]
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    geo = nt.nodes.new("ShaderNodeTexCoord")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    mapr = nt.nodes.new("ShaderNodeMapRange")
    mapr.inputs["From Min"].default_value = -1
    nt.links.new(geo.outputs["Generated"], sep.inputs[0])
    nt.links.new(sep.outputs["Z"], mapr.inputs["Value"])
    nt.links.new(mapr.outputs[0], ramp.inputs[0])
    nt.links.new(ramp.outputs[0], bg.inputs[0])
    e = ramp.color_ramp.elements
    e[0].position, e[0].color = 0.0, (0.012, 0.040, 0.062, 1)  # sea below
    e[1].position, e[1].color = 1.0, (0.16, 0.30, 0.55, 1)  # sky above
    for pos, col in (
        (0.47, (0.035, 0.085, 0.115, 1)),
        (0.497, (0.10, 0.16, 0.19, 1)),
        (0.503, (0.75, 0.62, 0.48, 1)),
        (0.60, (0.36, 0.46, 0.58, 1)),
    ):
        k = e.new(pos)
        k.color = col
    bg.inputs[1].default_value = 1.0


def main():
    names = sys.argv[sys.argv.index("--") + 1 :] or list(SHOTS)
    bpy.ops.wm.open_mainfile(filepath=BLEND)
    os.makedirs(OUT, exist_ok=True)
    bpy.ops.preferences.addon_enable(module="cycles")
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.samples = 40
    sc.cycles.use_denoising = True
    sc.render.threads_mode, sc.render.threads = "FIXED", 12
    sc.render.resolution_x, sc.render.resolution_y = 1280, 800
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Medium High Contrast"
    world(sc)
    sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
    sun.data.energy, sun.data.angle, sun.data.color = (
        4.2,
        math.radians(0.6),
        (1, 0.80, 0.58),
    )
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    cam.data.clip_start, cam.data.clip_end = 1, 1e5
    sc.collection.objects.link(sun)
    sc.collection.objects.link(cam)
    sc.camera = cam
    arm = bpy.data.objects["Armature"]
    for name in names:
        action, frame, pos, target, lens, az = SHOTS[name]
        pos, target = (Vector(p) * SPAN / 180 for p in (pos, target))
        arm.animation_data.action = bpy.data.actions[action]
        sc.frame_set(frame)
        cam.location, cam.data.lens = pos, lens
        cam.rotation_euler = (target - pos).to_track_quat("-Z", "Y").to_euler()
        el = math.radians(16)
        a = math.radians(az)
        to_sun = Vector(
            (math.cos(a) * math.cos(el), math.sin(a) * math.cos(el), math.sin(el))
        )
        sun.rotation_euler = to_sun.to_track_quat("Z", "Y").to_euler()
        sc.view_settings.exposure = 1.5 if pos[2] < -200 else 0.0  # against the sky
        sc.render.filepath = os.path.join(OUT, name + ".png")
        bpy.ops.render.render(write_still=True)
    sys.stdout.flush()
    os._exit(0)  # Blender can hang for minutes when it quits after Cycles


main()
