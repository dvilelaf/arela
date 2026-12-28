"""A recorded flight as the keys of flight_sound.cpp: how fast, how high and how near the rock."""

import csv
import json
from pathlib import Path

import numpy as np

DERIVED = Path.home() / ".cache/arela/derived"
RELIEF = ["limo_1m", "core_4m", "coast_16m"]  # finest first
RADII = (0.0, 4.0, 10.0, 25.0, 60.0, 150.0, 400.0)
WATER = {2: 1, 3: 2, 4: 3}  # arela::BirdMode Underwater, Floating and Perched


def ground(east, north, folder=DERIVED):
    """Height of the relief at those points; -30 where there is none."""
    out = np.full(east.shape, -30.0)
    for name in reversed(RELIEF):
        meta = json.loads((folder / f"{name}.json").read_text())
        shape = (meta["height"], meta["width"])
        raster = np.memmap(folder / f"{name}.f32", "<f4", "r", shape=shape)
        row = np.round((meta["north0_m"] - north) / meta["cell_m"]).astype(int)
        column = np.round((east - meta["east0_m"]) / meta["cell_m"]).astype(int)
        inside = (row >= 0) & (row < shape[0]) & (column >= 0) & (column < shape[1])
        out[inside] = np.maximum(raster[row[inside], column[inside]], -30)
    return out


def rock(east, north, up, folder=DERIVED):
    """Metres to the nearest rock, looked for in the same places as AArelaBird::MakeSound."""
    nearest = np.full(len(up), 1e4)
    for angle in np.arange(16) * np.pi / 8:
        for r in RADII:
            high = ground(east + r * np.sin(angle), north + r * np.cos(angle), folder)
            away = np.hypot(r, np.maximum(0, up - high))
            nearest = np.where(high < 0, nearest, np.minimum(nearest, away))
    return nearest


def keys(path, folder=DERIVED):
    """The keys of a telemetry.csv, thirty a second."""
    names = ["t", "airspeed", "fold", "up", "load", "stroke", "mode", "east", "north"]
    with path.open() as file:
        rows = [[r[n] for n in names] for r in csv.DictReader(file) if r["step"]]
    # The last line may be cut short.
    table = dict(zip(names, np.array(rows, float).T, strict=True))
    first = np.unique(np.floor(table["t"] * 30), return_index=True)[1]
    t, speed, fold, up, load, stroke, mode, east, north = (
        table[n][first] for n in names
    )
    near = rock(east, north, up, folder)
    water = [WATER.get(int(m), 0) for m in mode]
    lines = np.column_stack([t, speed, fold, up, near, load, stroke, water])
    return "\n".join(" ".join(f"{v:.7g}" for v in line) for line in lines)
