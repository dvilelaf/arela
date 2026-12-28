"""Buildings of the Spanish cadastre, from its INSPIRE files: houses.py <zip> <west> <south> <east>
<north> (EPSG:25829). Prints JSON: a list of [floors above ground, [[x, y], ...]], in metres.

It reads files made by others: run it with python -I. Only shapes and floors are taken."""

import json
import re
import sys
import zipfile

PART = re.compile(rb"<bu-ext2d:BuildingPart .*?</bu-ext2d:BuildingPart>", re.DOTALL)
RING = re.compile(rb"<gml:exterior>.*?<gml:posList[^>]*>([^<]*)<", re.DOTALL)
FLOORS = re.compile(rb"<bu-ext2d:numberOfFloorsAboveGround>(\d+)<")


def houses(text, box):
    """The parts of buildings whose first corner is in the box."""
    out = []
    for part in PART.findall(text):
        floors = FLOORS.search(part)
        for ring in RING.findall(part):
            values = [float(v) for v in ring.split()]
            corners = list(zip(values[::2], values[1::2], strict=True))[:-1]
            x, y = corners[0]
            if box[0] <= x < box[2] and box[1] <= y < box[3]:
                out.append([int(floors[1]) if floors else 1, corners])
    return out


def main():
    path, *box = sys.argv[1:]
    with zipfile.ZipFile(path) as files:
        name = next(n for n in files.namelist() if n.endswith(".buildingpart.gml"))
        if files.getinfo(name).file_size > 300_000_000:
            sys.exit("too large")
        json.dump(houses(files.read(name), [float(v) for v in box]), sys.stdout)


if __name__ == "__main__":
    main()
