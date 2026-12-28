"""Names of the coast from Vilarrube to Ortegal, on the key N (card N7).

  uv run python tools/geo/names.py download   the gazetteer, and OpenStreetMap only to compare
  uv run python tools/geo/names.py build      writes ArelaCore/Private/arela/places.cpp and a report

Every name and position written comes from the IGN gazetteer (NGBE, CC BY 4.0). OpenStreetMap is
ODbL: it only tells which places to look at twice, in a report that stays in the cache.
"""

import difflib
import json
import math
import sys
import textwrap
import unicodedata
import urllib.parse
import urllib.request
from pathlib import Path

import numpy as np
from pyproj import Transformer
from sources import DATA, fetch

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "unreal/Arela/Source/ArelaCore/Private/arela/places.cpp"
DERIVED = Path.home() / ".cache/arela/derived"
REPORT = Path.home() / ".cache/arela/shots/nomes/places.txt"
BOX = (-8.12, 43.60, -7.82, 43.80)  # lon, lat
NGBE = "https://api-features.ign.es/collections/namedplace/items"
OSM = "https://overpass-api.de/api/interpreter"

CAPE, ISLE, BEACH = "Saliente costero", "Isla marítima", "Playa"
WATER, HILL = "Entrante costero y estrecho marítimo", "Montaña"
TRIG, RANGE = "Vértice Geodésico", "Alineación montañosa"
TOWN, HAMLET = "Capital de municipio", "Núcleos de población"
SINGLE = "Entidad singular"
BUILT, PORT = "Edificación", "Instalación portuaria"

# Class of the gazetteer, kind in the game, rank (1 is seen from farthest) and the names, as the
# gazetteer has them. "a > b" shows b: the article or spelling of the Nomenclátor de Galicia, or
# the short name. Left out because the gazetteer has them hundreds of metres from their rock:
# Punta Robaliceira, O Tiñoso, Choupona, Punta Ardillosa.
CHOSEN = [
    (CAPE, "Cape", 1, "Cabo Ortegal; Punta Candieira; Punta do Limo"),
    (
        CAPE,
        "Cape",
        2,
        (
            "Punta Chirlateira; Punta Sarridal; Punta Robaleira; Punta Balteira; Punta Meda;"
            "Punta Tiñosa; Cabo Ortabade; Punta Burneira"
        ),
    ),
    (
        CAPE,
        "Cape",
        3,
        (
            "Punta do Carreiro; Punta Falcoeira; Punta Felgueira; Punta Folgueira;"
            "Punta San Domingo; Punta Pedregosa; O Cadro; Punta Gabeira; Punta do Castro;"
            "Punta Langosteira; Punta do Asalto"
        ),
    ),
    (
        CAPE,
        "Cape",
        4,
        (
            "Punta Castrelo; Punta Folgoso; Punta Xián; Punta Martín; Punta Fouciño; Pena Malveira;"
            "Punta do Seixo; Punta Chan da Ola; As Meas; Punta do Brual; Punta do Espigón;"
            "Punta Aburrida; Punta do Graxal; Punta Oural; Punta dos Aguillóns; Punta da Xoana;"
            "Punta do Serrón; Punta do Castro da Moura; Punta Reboredo; Punta do Congro;"
            "Punta de Figueiroa; Punta Sismundi; Punta do Cancho; Punta Cabalar; Albarda; Altar;"
            "As do Saín; As da Salsa; O Foleño; Os Armallos; Os Bois; Percebellosas; Os Bañós;"
            "O Cercado"
        ),
    ),
    (ISLE, "Islet", 2, "Illotes Aguillóns > Os Aguillóns; Illote Gabeira > A Gabeira"),
    (
        ISLE,
        "Islet",
        3,
        (
            "Os Galos de Candieira; Illa Malveira; Illotes Tarroiba; As Botas;"
            "Segaño; A Longa"
        ),
    ),
    (
        ISLE,
        "Islet",
        4,
        (
            "Insua Maior; Os Tres Irmáns; Cabalo Xoán; Rodicio; As Blancas > As Brancas; Vilamar;"
            "Illote Langosteira; Xandamón; A Moura; Sarnoso"
        ),
    ),
    (WATER, "Water", 1, "Ría de Cedeira; Ría de Ortigueira"),
    (WATER, "Water", 2, "Enseada de Santo André"),
    (WATER, "Water", 3, "Enseada do Esteiro"),
    (BEACH, "Beach", 1, "Praia de Vilarrube"),
    (BEACH, "Beach", 2, "Praia da Madalena"),
    (
        BEACH,
        "Beach",
        3,
        (
            "Praia de Cortes; Praia de Santo Isidro; Praia de Area Longa; Praia da Pescadoira;"
            "Praia da Concha; Praia de Basteira"
        ),
    ),
    (BEACH, "Beach", 4, "Praia de mi Señora > Praia de Mi Señora"),
    (RANGE, "Hill", 1, "Serra da Capelada"),
    (RANGE, "Hill", 2, "Monte Candieira"),
    (TRIG, "Hill", 1, "Monte Herbeira"),
    (TRIG, "Hill", 2, "Monte Eixil"),
    (
        HILL,
        "Hill",
        2,
        (
            "Monte Tarroiba; Pico Gargacido; Monte do Castrillón; Monte da Croa@-10823;"
            "Pico Reboredo; Monte Mazanteo"
        ),
    ),
    (
        HILL,
        "Hill",
        3,
        (
            "Coto da Garita; Coto Folgueira; Coto Palmido; Coto do Sisto; Coto Penido do Castelo;"
            "Coto Ameneiro; Coto da Poula"
        ),
    ),
    (TOWN, "Town", 1, "Cedeira; Cariño"),
    (HAMLET, "Village", 1, "Santo André de Teixido"),
    (
        HAMLET,
        "Village",
        3,
        (
            "Cordobelas; Vilar > O Vilar; Chímparra; Rabadán > O Rabadán; Trasmonte; Golmar;"
            "Nebril; Remesal; Espasante; Cariño de Arriba; Fontao; Figueiroa; Santallamar; Magoira;"
            "O Campo do Monte"
        ),
    ),
    (
        HAMLET,
        "Village",
        4,
        (
            "A Area; A Areosa; A Boca da Leira; A Laboreña; A Marabilla; A Ortigueira;"
            "A Corredoira@-9075; A Pardiñeira; A Cruz do Meixón; As Pontigas; Birizo;"
            "Campelo; Campo Da Cruz > O Campo da Cruz; Cotelo; Mosende; Murela; O Areado;"
            "O Barral@-10827; O Beco; O Bieiteiro; O Campanario; O Norbasco; O Souto Chao;"
            "Os Loureiros; Saa; Sagrón; San Miguel; Ventosa; Vilela"
        ),
    ),
    (
        SINGLE,
        "Village",
        4,
        (
            "A Arrasa; A Atalaia; A Golpa; A Graña; A Loira; A Madalena; A Vacariza; Agrochaíl;"
            "Ardeón; As Maciñeiras; Barreiros; Carreiro > O Carreiro; Cervetelo; Fermil; Figueiras;"
            "Frádegas; Malde; Montemeao; O Cabaneiro; O Cancelo; O Castro@1187; O Mouriscal;"
            "Vilacacín; Viladesuso; Vilanova@2529; Vimbieiro > O Vimbieiro"
        ),
    ),
    (BUILT, "Village", 3, "Teixidelo de Abaixo > Teixidelo; San Xiao do Trebo"),
    (BUILT, "Light", 2, "Faro de Candieira; Faro do Cabo Ortegal"),
    (BUILT, "Light", 3, "Faro de Robaleira"),
    (
        BUILT,
        "Building",
        2,
        (
            "Castelo da Concepción; Garita da Herbeira;"
            "Ermida de San Antonio de Corveiro > San Antonio de Corveiro"
        ),
    ),
    (
        BUILT,
        "Building",
        3,
        ("Capela de Santo Isidro; Garita de Eixil"),
    ),
    (PORT, "Harbour", 2, "Porto de Cedeira"),
]
# Not in the gazetteer, asked for by David: name, kind, rank, east, north, height. The black beach
# is the dark strip of sand in the PNOA orthophoto; the next two stand where
# tools/rock/landmarks.py puts his models, the statue on top of the rock; the last is the beacon of
# tools/rock/baliza.py.
OURS = [
    ("Praia de Teixidelo", "Beach", 2, -3330, -3425, 4),
    ("A Peixeira", "Building", 3, -11382, -10679, 13),
    ("O Pericoto", "Islet", 4, -11382, -10679, 5),
    ("Pedras de Media Mar", "Light", 3, -12824, -10913, 16),
]
# Kept in the list but not written in the game, and why. Out of here when its rock is modelled.
NO_ROCK = "no rock in our terrain, only water"
HIDDEN = dict.fromkeys(["Segaño", "Vilamar"], NO_ROCK)
# The gazetteer has these on open water: moved to the top of their rock in our terrain, east and north.
MOVED = {
    "Os Galos de Candieira": (-10254, -4518),
    "As Botas": (-10462, -4734),
    "Illotes Tarroiba": (-7823, -4526),
    "A Moura": (3189, 1458),
}
AT_SEA = {"Cape", "Islet", "Beach", "Harbour", "Light"}
FAR_FROM_SHORE = 200  # m
APART = 300  # m between both sources


def local(lon, lat):
    e, n = Transformer.from_crs(4326, 25829, always_xy=True).transform(lon, lat)
    return e - 587000, n - 4845000


def plain(name):
    """Without accents, articles and generic words, to compare two spellings."""
    low = unicodedata.normalize("NFD", name.lower())
    words = "".join(c for c in low if not unicodedata.combining(c)).split()
    drop = [
        "a",
        "o",
        "as",
        "os",
        "de",
        "da",
        "do",
        "das",
        "dos",
        "punta",
        "monte",
        "coto",
        "praia",
        "illote",
        "illotes",
    ]
    return " ".join(w for w in words if w not in drop) or low


def choose(features):
    """The chosen places as dicts. Fails when a name is not in the gazetteer exactly once."""
    known = {}
    for f in features:
        p = f["properties"]
        east, north = local(*f["geometry"]["coordinates"][:2])
        known.setdefault((p["tipo"], p["etiqueta"]), []).append((east, north, f["id"]))
    places, wrong = [], []
    for tipo, kind, rank, names in CHOSEN:
        for item in names.split(";"):
            label, _, shown = (s.strip() for s in item.partition(">"))
            label, _, near = label.partition("@")  # which one of several, by its east
            found = known.get((tipo, label), [])
            if near:
                found = [f for f in found if abs(f[0] - float(near)) < 50]
            if len(found) != 1:
                wrong.append(f"{tipo}, {label}: {len(found)} in the gazetteer")
                continue
            east, north, ident = found[0]
            places.append(
                {"name": shown or label, "label": label, "kind": kind, "rank": rank}
                | {"east": east, "north": north, "id": ident}
            )
    if wrong:
        raise SystemExit("\n".join(wrong))
    return places


class Relief:
    """One raster of derived/strip."""

    def __init__(self, name):
        self.head = json.loads((DERIVED / f"strip/{name}.json").read_text())
        shape = self.head["height"], self.head["width"]
        self.grid = np.memmap(DERIVED / f"strip/{name}.f32", "<f4", "r", shape=shape)

    def around(self, east, north, radius):
        cell = self.head["cell_m"]
        col = round((east - self.head["east0_m"]) / cell)
        row = round((self.head["north0_m"] - north) / cell)
        r = math.ceil(radius / cell)
        return self.grid[max(row - r, 0) : row + r + 1, max(col - r, 0) : col + r + 1]


def second_source(place, others):
    """The entry of the other source most like this one within 1.5 km: name, metres apart, likeness."""
    best = ("", 0, 0.0)
    for name, east, north in others:
        apart = math.hypot(east - place["east"], north - place["north"])
        like = difflib.SequenceMatcher(None, plain(place["label"]), plain(name)).ratio()
        if apart < 1500 and (like, -apart) > (best[2], -best[1]):
            best = (name, apart, like)
    return best


def doubts(place, other):
    found = []
    name, apart, like = other
    if like < 0.7:
        found.append("not in OpenStreetMap")
    else:
        if like < 1:
            found.append(f"OpenStreetMap writes «{name}»")
        if apart > APART and place["kind"] not in ("Water", "Hill"):
            found.append(f"{apart:.0f} m apart in OpenStreetMap")
    if place["kind"] in AT_SEA and place["shore"] > FAR_FROM_SHORE:
        found.append(f"{place['shore']:.0f} m from the shore")
    return found


def osm_names(elements):
    names = []
    for x in elements:
        at, tags = x.get("center", x), x["tags"]
        if "lon" in at:
            name = tags.get("name:gl") or tags.get("name") or tags.get("seamark:name")
            names.append((name, *local(at["lon"], at["lat"])))
    return names


def source(places):
    rows = "".join(
        (
            f"    // Hidden, {HIDDEN[p['name']]}:\n    // "
            if p["name"] in HIDDEN
            else "    "
        )
        + f'{{"{p["name"]}", PlaceKind::{p["kind"]}, {p["rank"]}, '
        f"{{{p['east']:.0f}, {p['north']:.0f}, {p['up']:.0f}}}}},\n"
        for p in places
    )
    return (
        "// Written by tools/geo/names.py: change the list there.\n"
        "// Names and positions: «NGBE CC-BY 4.0 ign.es», but for the last ones, ours. Heights: our relief.\n"
        "// Some islets are moved to their rock in our terrain.\n"
        '#include "arela/names.h"\n\nnamespace arela {\n\n'
        "const std::vector<Place> &places() {\n"
        "    static const std::vector<Place> kPlaces = {\n"
        + textwrap.indent(rows, "    ")
        + "    };\n    return kPlaces;\n}\n\n} // namespace arela\n"
    )


def download():
    west, south, east, north = BOX
    fetch(
        f"{NGBE}?f=json&limit=2000&bbox={west},{south},{east},{north}",
        DATA / "ngbe.json",
    )
    box = f"({south},{west},{north},{east})"
    keys = ["natural", "place", "man_made", "historic", "waterway", "leisure"]
    ask = "".join(f'nwr["name"]["{k}"]{box};' for k in keys)
    ask = f'[out:json][timeout:90];({ask}nwr["seamark:name"]{box};);out center tags;'
    if not (DATA / "names_osm.json").exists():
        # A plain client name: this server refuses the browser-like one of fetch().
        request = urllib.request.Request(
            f"{OSM}?data={urllib.parse.quote(ask)}",
            headers={"User-Agent": "geodata script"},
        )
        with urllib.request.urlopen(request, timeout=120) as reply:
            (DATA / "names_osm.json").write_bytes(reply.read())


def build():
    places = choose(json.loads((DATA / "ngbe.json").read_text())["features"])
    others = osm_names(json.loads((DATA / "names_osm.json").read_text())["elements"])
    height, shore = Relief("height"), Relief("shore")
    lines = []
    for p in places:
        p["east"], p["north"] = MOVED.get(p["name"], (p["east"], p["north"]))
        at = p["east"], p["north"]
        top = {"Hill": 60, "Cape": 60, "Islet": 32}.get(p["kind"], 20)
        p["up"] = max(0.0, float(height.around(*at, top).max()))
        p["shore"] = float(np.abs(shore.around(*at, 4)).min())
        found = doubts(p, second_source(p, others))
        if p["name"] in HIDDEN:
            found.append(f"hidden: {HIDDEN[p['name']]}")
        lines.append(
            f"{p['rank']} {p['kind']:8} {p['name']:28} {at[0]:7.0f} {at[1]:7.0f} {p['up']:4.0f} m"
            + ("   ? " + "; ".join(found) if found else "")
        )
    for name, kind, rank, east, north, up in OURS:
        places.append(
            {"name": name, "kind": kind, "rank": rank}
            | {"east": east, "north": north, "up": up}
        )
        lines.append(f"{rank} {kind:8} {name:28} {east:7} {north:7} {up:4.0f} m   ours")
    OUT.write_text(source(places))
    REPORT.parent.mkdir(parents=True, exist_ok=True)
    REPORT.write_text("\n".join(lines) + "\n")
    print(
        f"{len(places)} places, {sum('?' in line for line in lines)} to look at: {REPORT}"
    )


if __name__ == "__main__":
    {"download": download, "build": build}[sys.argv[1]]()
