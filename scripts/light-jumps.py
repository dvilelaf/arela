"""Jumps of light in a video: light-jumps.py <video> <output.csv>

The picture is cut in 16 x 9 regions of 100 pieces each. A region jumps when most of its pieces turn lighter, or darker,
together from one picture to the next (the median of their changes, 0 to 255) and by more than the usual around that
moment. So an edge or the bird crossing it does not count. The CSV has a line for each picture, with the largest jump,
where it is (column from the left, row from the top) and how many regions jump.
"""

import subprocess
import sys

import numpy as np

COLUMNS, ROWS, SIDE, AROUND = (
    16,
    9,
    10,
    15,
)  # SIDE: pieces along a region; AROUND: pictures to each side
WORTH = 2.0  # levels: about what is seen as a flicker in a flat area


def main():
    video, table = sys.argv[1:]
    scale = f"scale={COLUMNS * SIDE}:{ROWS * SIDE}:flags=area,format=gray16le"
    raw = subprocess.run(
        [
            "ffmpeg",
            "-loglevel",
            "error",
            "-i",
            video,
            "-vf",
            scale,
            "-f",
            "rawvideo",
            "-",
        ],
        capture_output=True,
        check=True,
    ).stdout
    light = (
        np.frombuffer(raw, "<u2").reshape(-1, ROWS, SIDE, COLUMNS, SIDE).astype("f4")
        / 257
    )
    step = np.median(np.diff(light, axis=0), axis=(2, 4)).reshape(-1, ROWS * COLUMNS)
    padded = np.pad(step, ((AROUND, AROUND), (0, 0)), mode="edge")
    windows = np.lib.stride_tricks.sliding_window_view(padded, 2 * AROUND + 1, axis=0)
    jump = np.abs(step - np.median(windows, axis=2))
    where, worst, many = jump.argmax(1), jump.max(1), (jump > WORTH).sum(1)
    lines = ["t,jump,column,row,regions\n"]
    lines += [
        f"{(i + 1) / 60:.3f},{worst[i]:.2f},{where[i] % COLUMNS},{where[i] // COLUMNS},{many[i]}\n"
        for i in range(len(step))
    ]
    with open(table, "w") as out:
        out.writelines(lines)
    print(
        f"light: {(many > 0).sum()} of {len(light)} pictures have a region that jumps over {WORTH:g} levels"
    )
    for i in np.argsort(-worst)[:8]:
        place = f"column {where[i] % COLUMNS}, row {where[i] // COLUMNS}"
        print(f"  {(i + 1) / 60:7.2f} s: {worst[i]:5.1f} at {place}; {many[i]} regions")


main()
