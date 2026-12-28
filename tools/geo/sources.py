"""Downloads of the open IGN and EMODnet services, cached tile by tile. No other site is used."""

import io
import json
import math
import time
import urllib.parse
import urllib.request
from pathlib import Path

import numpy as np
from PIL import Image

CACHE = Path.home() / ".cache/arela"
DATA = CACHE / "data/geo"
MDT = "https://servicios.idee.es/wcs-inspire/mdt"
MDS = "https://wcs-mds.idee.es/mds"
PNOA = "https://www.ign.es/wms-inspire/pnoa-ma"
SHORE = "https://api-features.idee.es/collections/landwaterboundary/items"
EMODNET = "https://ows.emodnet-bathymetry.eu/wcs"
Image.MAX_IMAGE_PIXELS = None


def fetch(url, path):
    """Bytes of a GET, from the cache when already downloaded."""
    if path.exists():
        return path.read_bytes()
    request = urllib.request.Request(
        url, headers={"User-Agent": "Mozilla/5.0 (geodata script)"}
    )
    for attempt in range(4):
        try:
            with urllib.request.urlopen(request, timeout=180) as reply:
                body = reply.read()
            break
        except OSError:
            if attempt == 3:
                raise
            time.sleep(10 * (attempt + 1))
    path.parent.mkdir(parents=True, exist_ok=True)
    part = path.with_suffix(".part")
    part.write_bytes(body)
    part.rename(path)
    time.sleep(0.5)  # be gentle with public servers
    return body


def query(url, params):
    return url + "?" + urllib.parse.urlencode(params, safe="(),:/")


def parse_asc(text):
    """Values of an ArcInfo ASCII grid, also when wrapped in the multipart reply of the WCS."""
    lines = text[text.index("ncols") :].splitlines()
    width, height = int(lines[0].split()[1]), int(lines[1].split()[1])
    first = next(
        i for i, line in enumerate(lines) if line[:1] in " -0123456789" and i > 1
    )
    values = np.array(" ".join(lines[first : first + height]).split(), "f4")
    return values.reshape(height, width)


class Grid:
    """North-up raster in EPSG:25830. x0, y0: outer corner of the first (north-west) pixel."""

    def __init__(self, data, x0, y0, cell):
        self.data, self.x0, self.y0, self.cell = data, x0, y0, cell

    def rowcol(self, x, y):
        return (self.y0 - y) / self.cell - 0.5, (x - self.x0) / self.cell - 0.5


def wcs(url, coverage, box, cell, corner, tile=800):
    """Mosaic of a coverage over box = (x0, y0, x1, y1). The ASCII format keeps the decimals that the
    TIFF of this service rounds to whole metres; requests follow the native pixels, so that the
    server does not resample. corner: outer north-west corner of the native grid."""
    c0, c1 = (math.floor((x - corner[0]) / cell / tile) for x in (box[0], box[2]))
    r0, r1 = (math.floor((corner[1] - y) / cell / tile) for y in (box[3], box[1]))
    c0, r0 = max(c0, 0), max(r0, 0)
    out = np.zeros(((r1 - r0 + 1) * tile, (c1 - c0 + 1) * tile), "f4")
    for r in range(r0, r1 + 1):
        for c in range(c0, c1 + 1):
            path = DATA / coverage / f"{r}_{c}.npy"
            if not path.exists():
                x, y = corner[0] + c * tile * cell, corner[1] - r * tile * cell
                params = {
                    "service": "WCS",
                    "version": "2.0.1",
                    "request": "GetCoverage",
                    "format": "application/asc",
                    "coverageId": coverage,
                }
                subsets = f"&subset=x({x:.3f},{x + tile * cell:.3f})&subset=y({y - tile * cell:.3f},{y:.3f})"
                raw = path.with_suffix(".asc")
                body = fetch(query(url, params) + subsets, raw)
                values = parse_asc(body.decode())
                assert values.shape == (tile, tile), (coverage, r, c, values.shape)
                np.save(path, values)
                raw.unlink()
            i, j = (r - r0) * tile, (c - c0) * tile
            out[i : i + tile, j : j + tile] = np.load(path)
    return Grid(out, corner[0] + c0 * tile * cell, corner[1] - r0 * tile * cell, cell)


def ground_5m(box):
    return wcs(MDT, "Elevacion25830_5", box, 5.0, (-19452.5, 4865682.5))


def surface_5m(box):
    return wcs(MDS, "mds05", box, 5.004461, (-1010637.771, 4866830.527))


def objects(box):
    """Height of vegetation and buildings over the ground, 2.5 m."""
    corner, cell = (-1005856.923, 4866831.867), 2.502227
    plants = wcs(MDS, "mdsn_v025", box, cell, corner)
    plants.data = np.maximum(plants.data, wcs(MDS, "mdsn_e025", box, cell, corner).data)
    return plants


def shoreline(lonlat_box):
    """Official shoreline at mean sea level: list of (n, 2) longitude-latitude arrays."""
    params = {"f": "json", "limit": 5000, "bbox": ",".join(map(str, lonlat_box))}
    reply = json.loads(fetch(query(SHORE, params), DATA / "shoreline.json"))
    assert reply["numberMatched"] == len(reply["features"])
    lines = []
    for feature in reply["features"]:
        shape = feature["geometry"]
        parts = (
            [shape["coordinates"]]
            if shape["type"] == "LineString"
            else shape["coordinates"]
        )
        lines += [np.array(part)[:, :2] for part in parts]
    return lines


def sea_floor(lonlat_box):
    """EMODnet mean depth, about 115 m, and its (west, north, step) in degrees (pixel corners)."""
    west, south, east, north = lonlat_box
    params = "service=WCS&version=2.0.1&request=GetCoverage&coverageId=emodnet__mean&format=image/tiff"
    url = f"{EMODNET}?{params}&subset=Lat({south},{north})&subset=Long({west},{east})"
    image = Image.open(io.BytesIO(fetch(url, DATA / "emodnet.tif")))
    affine = image.tag_v2[34264]  # GeoTIFF ModelTransformation
    return np.array(image, "f4"), (affine[3], affine[7], affine[0])


def orthophoto(name, box, size):
    """PNOA orthophoto over box in EPSG:25829, size = (width, height)."""
    params = {
        "service": "WMS",
        "version": "1.3.0",
        "request": "GetMap",
        "layers": "OI.OrthoimageCoverage",
        "styles": "",
        "crs": "EPSG:25829",
        "bbox": ",".join(map(str, box)),
        "width": size[0],
        "height": size[1],
        "format": "image/jpeg",
    }
    return Image.open(
        io.BytesIO(fetch(query(PNOA, params), DATA / f"ortho_{name}.jpg"))
    ).convert("RGB")
