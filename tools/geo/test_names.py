"""Choosing places from the gazetteer and telling which ones to look at twice."""

import pytest

pytest.importorskip("pyproj")

import names


def feature(tipo, label, lon=-7.87, lat=43.77):
    return {
        "properties": {"tipo": tipo, "etiqueta": label},
        "geometry": {"coordinates": [lon, lat]},
        "id": "1",
    }


def test_the_frame_is_the_one_of_the_game():
    # Cabo Ortegal in the gazetteer; docs/formats.md puts it at (3944, 2093).
    east, north = names.local(-7.86938457999992, 43.7725211420001)
    assert abs(east - 3944) < 150 and abs(north - 2093) < 150


def test_a_place_keeps_its_label_and_shows_its_name(monkeypatch):
    chosen = [(names.ISLE, "Islet", 2, "Illotes Aguillóns > Os Aguillóns; A Longa")]
    monkeypatch.setattr(names, "CHOSEN", chosen)
    found = names.choose(
        [feature(names.ISLE, "Illotes Aguillóns"), feature(names.ISLE, "A Longa")]
    )
    assert [p["name"] for p in found] == ["Os Aguillóns", "A Longa"]
    assert found[0]["label"] == "Illotes Aguillóns"


def test_a_name_that_is_missing_or_twice_stops_the_build(monkeypatch):
    chosen = [(names.HILL, "Hill", 2, "Monte da Croa; Pico Alto")]
    monkeypatch.setattr(names, "CHOSEN", chosen)
    with pytest.raises(SystemExit, match="Croa: 2 in(.|\n)*Alto: 0 in"):
        names.choose([feature(names.HILL, "Monte da Croa")] * 2)


def test_the_other_source_casts_doubts():
    place = {"label": "Punta Meda", "kind": "Cape", "east": 0, "north": 0, "shore": 5}
    same = names.second_source(place, [("Punta da Meda", 100, 0), ("O Cadro", 5, 0)])
    assert same[0] == "Punta da Meda" and names.doubts(place, same) == []
    far = names.second_source(place, [("Punta da Meda", 900, 0)])
    assert names.doubts(place, far) == ["900 m apart in OpenStreetMap"]
    assert names.doubts(place, names.second_source(place, [])) == [
        "not in OpenStreetMap"
    ]
    assert names.doubts(place | {"shore": 700}, same) == ["700 m from the shore"]


def test_a_hidden_name_stays_in_the_data_with_its_reason(monkeypatch):
    monkeypatch.setattr(names, "HIDDEN", {"Segaño": "no rock"})
    place = {"kind": "Islet", "rank": 3, "east": 1, "north": 2, "up": 0}
    lines = names.source([place | {"name": n} for n in ("Segaño", "A Longa")])
    lines = [line.strip() for line in lines.splitlines()]
    assert lines[lines.index("// Hidden, no rock:") + 1].startswith('// {"Segaño"')
    assert '{"A Longa", PlaceKind::Islet, 3, {1, 2, 0}},' in lines
