"""Roads and rivers of the strip, with the heights that the IGN gives them: lines.py

Writes derived/strip/lines.json, in local metres: {"roads": [{"line": [[east, north, up], ...],
"width", "paved"}], "rivers": [{"line"}]}. Rivers go downstream. The IGN does not give widths:
those of the roads are usual ones for their class."""

import json

import build
import numpy as np
import sources
import strip

WATER = "https://api-features.idee.es/collections/watercourselink/items"
WIDTHS = {"firstClass": 9.0, "secondClass": 7.5, "thirdClass": 6.5}
STREET, TRACK = 5.2, 3.0


def lonlat_box():
    corners = np.meshgrid([strip.BOX[0], strip.BOX[2]], [strip.BOX[1], strip.BOX[3]])
    lon, lat = build.local(build.TO_LONLAT, *corners)
    return f"{lon.min():.4f},{lat.min():.4f},{lon.max():.4f},{lat.max():.4f}"


def features(url, name):
    """All the pages of a collection over the strip."""
    out = []
    while True:
        params = {"f": "json", "limit": 5000, "offset": len(out), "bbox": lonlat_box()}
        path = sources.DATA / f"{name}_{len(out)}.json"
        reply = json.loads(sources.fetch(sources.query(url, params), path))
        out += reply["features"]
        if not reply["features"] or len(out) >= reply["numberMatched"]:
            return out


def lines(feature):
    """The parts of a line in local metres, to the centimetre."""
    shape = feature["geometry"]
    several = shape["type"] != "LineString"
    for part in shape["coordinates"] if several else [shape["coordinates"]]:
        lon, lat, up = np.array(part)[:, :3].T
        east, north = build.TO_LONLAT.transform(lon, lat, direction="INVERSE")
        place = np.column_stack([east - build.ORIGIN[0], north - build.ORIGIN[1], up])
        if len(place) > 1:
            yield place.round(2).tolist()


def road(properties):
    """Width in metres, and whether it is paved."""
    if properties["surfacecategory"] != "paved":
        return {"width": TRACK, "paved": False}
    return {"width": WIDTHS.get(properties["functionalclass"], STREET), "paved": True}


def main():
    roads = [
        {"line": line} | road(feature["properties"])
        for feature in features(strip.ROADS, "roads")
        for line in lines(feature)
    ]
    # The service repeats some of the rivers.
    rivers = {str(line): line for f in features(WATER, "rivers") for line in lines(f)}
    rivers = [{"line": line} for line in rivers.values()]
    out = {"roads": roads, "rivers": rivers}
    strip.OUT.mkdir(parents=True, exist_ok=True)
    (strip.OUT / "lines.json").write_text(json.dumps(out))
    print(len(roads), "roads,", len(rivers), "rivers")


if __name__ == "__main__":
    main()
