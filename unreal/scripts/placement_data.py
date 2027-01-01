#!/usr/bin/env python3
"""Turns Calyx/Config/Placements.json into CalyxPlacementData.cpp: where every machine in the valley stands.

    python scripts/placement_data.py              write the table
    python scripts/placement_data.py --check      fail when the C++ does not match the JSON
    python scripts/placement_data.py --self-test  try the bad rows that must be refused

Distances are centimetres in the game's own axes: X east, Y south. A position from a server log can be pasted in.
"""
from __future__ import annotations

import argparse
import copy
import math
import re
import sys
from pathlib import Path
from typing import Any

from machine_data import (DEFAULT_INPUT as MACHINES, MACHINE_ORDER, TIER_ORDER, UNREAL_ROOT, ValidationError, _cpp_bool,
                          _cpp_text, _fmt_float, _require_bool, _require_dict, _require_int, _require_num, _require_str,
                          load_json, parse_and_validate as parse_machines, source_crc)

INPUT = UNREAL_ROOT / "Calyx" / "Config" / "Placements.json"
OUTPUT = UNREAL_ROOT / "Calyx" / "Source" / "Calyx" / "CalyxPlacementData.cpp"
TEMPERS = {"wary": "Wary", "calm": "Calm"}
MAX_GROUP = 8
MAX_PATROL = 6
# The ground of docs/09-world-plan.md: metres east -450..990 and north -500..860.
WEST, EAST, NORTH, SOUTH = -45000, 99000, -86000, 50000
KEYS = {"id", "species", "level", "tier", "count", "xCm", "yCm", "yawDeg", "radiusCm", "spacingCm", "returnSec", "temper",
        "searchRings", "exact", "patrolCm"}


def _pick(row: dict[str, Any], key: str, path: str, choices: dict[str, str]) -> str:
    value = _require_str(row, key, path)
    if value not in choices:
        raise ValidationError(f'{path}.{key}: "{value}" is not one of {", ".join(sorted(choices))}')
    return choices[value]


def parse_and_validate(data: Any, max_level: int) -> list[dict[str, Any]]:
    root = _require_dict(data, "root", {"places"})
    if not isinstance(root["places"], list) or not root["places"]:
        raise ValidationError("places: expected a list with at least one row")
    places: list[dict[str, Any]] = []
    for idx, raw in enumerate(root["places"]):
        name = raw.get("id") if isinstance(raw, dict) else None
        path = f"places[{idx}] ({name})"
        row = _require_dict(raw, path, KEYS)
        place = {
            "Id": _require_str(row, "id", path),
            "Kind": _pick(row, "species", path, dict(MACHINE_ORDER)),
            "Level": _require_int(row, "level", path, min_val=1, max_val=max_level),
            "Tier": _pick(row, "tier", path, dict(TIER_ORDER)),
            "Count": _require_int(row, "count", path, min_val=1, max_val=MAX_GROUP),
            "X": _require_num(row, "xCm", path, min_val=WEST, max_val=EAST),
            "Y": _require_num(row, "yCm", path, min_val=NORTH, max_val=SOUTH),
            "Yaw": _require_num(row, "yawDeg", path, min_val=-180, max_val=180),
            "Radius": _require_num(row, "radiusCm", path, min_val=400, max_val=6000),
            "Spacing": _require_num(row, "spacingCm", path, min_val=0, max_val=2000),
            "Return": _require_num(row, "returnSec", path, min_val=0, max_val=86400),
            "Temper": _pick(row, "temper", path, TEMPERS),
            "Rings": _require_int(row, "searchRings", path, min_val=0, max_val=8),
            "Exact": _require_bool(row, "exact", path),
            "Patrol": [],
        }
        if not re.fullmatch(r"[a-z0-9]+(-[a-z0-9]+)*", place["Id"]):
            raise ValidationError(f"{path}.id: use small letters, digits and single dashes")
        if any(other["Id"] == place["Id"] for other in places):
            raise ValidationError(f"{path}.id: used twice")
        if (place["Count"] > 1) != (place["Spacing"] > 0):
            raise ValidationError(f"{path}.spacingCm: a group needs a distance between its machines, and a lone machine has none")
        if place["Count"] > 1 and place["Spacing"] < 250:
            raise ValidationError(f"{path}.spacingCm: machines closer than 250 stand inside each other")
        if place["Exact"] and (place["Count"] > 1 or place["Rings"]):
            raise ValidationError(f"{path}.exact: only a lone machine that searches no rings can stand on an exact spot")
        points = row["patrolCm"]
        if not isinstance(points, list) or len(points) == 1 or len(points) > MAX_PATROL:
            raise ValidationError(f"{path}.patrolCm: expected no points, or 2 to {MAX_PATROL}")
        for at, point in enumerate(points):
            if not isinstance(point, list) or len(point) != 2 or not all(
                    isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v) for v in point):
                raise ValidationError(f"{path}.patrolCm[{at}]: expected [x, y]")
            if math.dist(point, (place["X"], place["Y"])) > place["Radius"]:
                raise ValidationError(f"{path}.patrolCm[{at}]: outside the territory")
            place["Patrol"].append((float(point[0]), float(point[1])))
        places.append(place)
    return places


def render_cpp(places: list[dict[str, Any]], crc: int) -> str:
    rows = []
    for p in places:
        patrol = ", ".join(f"{{{_fmt_float(x)}, {_fmt_float(y)}}}" for x, y in p["Patrol"])
        rows.append(
            f"\tFCalPlacement{{ .Id = {_cpp_text(p['Id'])}, .Kind = ECalMachine::{p['Kind']}, .Level = {p['Level']}, "
            f".Tier = ECalTier::{p['Tier']}, .Count = {p['Count']},\n"
            f"\t\t.X = {_fmt_float(p['X'])}, .Y = {_fmt_float(p['Y'])}, .YawDeg = {_fmt_float(p['Yaw'])}, "
            f".RadiusCm = {_fmt_float(p['Radius'])}, .SpacingCm = {_fmt_float(p['Spacing'])}, .ReturnSec = {_fmt_float(p['Return'])},\n"
            f"\t\t.Temper = ECalTemper::{p['Temper']}, .SearchRings = {p['Rings']}, .bExact = {_cpp_bool(p['Exact'])}, "
            f".PatrolCount = {len(p['Patrol'])}" + (f", .Patrol = {{ {patrol} }}" if patrol else "") + " },")
    body = "\n".join(rows)
    return f"""// AUTO-GENERATED FILE -- DO NOT EDIT BY HAND.
// Source: game/unreal/Calyx/Config/Placements.json
// Generator: python game/unreal/scripts/placement_data.py
// Freshness check: python game/unreal/scripts/placement_data.py --check

#include "CalyxPlacementData.h"

namespace
{{
constexpr FCalPlacement GPlacements[] = {{
{body}
}};
}}

namespace CalyxPlacements
{{
TConstArrayView<FCalPlacement> All()
{{
	return GPlacements;
}}

uint32 SourceCrc()
{{
	return {crc}u;
}}
}}
"""


def model(path: Path = INPUT) -> tuple[list[dict[str, Any]], str]:
    max_level = parse_machines(load_json(MACHINES))["Growth"]["MaxLevel"]
    places = parse_and_validate(load_json(path), max_level)
    return places, render_cpp(places, source_crc(path.read_bytes().decode("utf-8")))


def self_test() -> int:
    raw = load_json(INPUT)
    parse_and_validate(raw, 20)
    group = next(i for i, p in enumerate(raw["places"]) if p["count"] > 1)
    walk = next(i for i, p in enumerate(raw["places"]) if p["patrolCm"])
    cases = {
        "unknown species": lambda d: d["places"][0].update(species="lynx"),
        "unknown tier": lambda d: d["places"][0].update(tier="titan"),
        "unknown temper": lambda d: d["places"][0].update(temper="angry"),
        "level 0": lambda d: d["places"][0].update(level=0),
        "level above the top": lambda d: d["places"][0].update(level=21),
        "nobody there": lambda d: d["places"][0].update(count=0),
        "too many": lambda d: d["places"][group].update(count=MAX_GROUP + 1),
        "off the map": lambda d: d["places"][0].update(xCm=1e6),
        "not a number": lambda d: d["places"][0].update(yCm="here"),
        "no territory": lambda d: d["places"][0].update(radiusCm=0),
        "negative return": lambda d: d["places"][0].update(returnSec=-1),
        "missing key": lambda d: d["places"][0].pop("yawDeg"),
        "misspelt key": lambda d: d["places"][0].update(levle=3),
        "same name twice": lambda d: d["places"][1].update(id=d["places"][0]["id"]),
        "group without spacing": lambda d: d["places"][group].update(spacingCm=0),
        "group on top of itself": lambda d: d["places"][group].update(spacingCm=90),
        "one patrol point": lambda d: d["places"][walk].update(patrolCm=[[0, 0]]),
        "patrol outside the territory": lambda d: d["places"][walk]["patrolCm"].append([0, 0]),
        "empty table": lambda d: d["places"].clear(),
    }
    for label, change in cases.items():
        bad = copy.deepcopy(raw)
        change(bad)
        try:
            parse_and_validate(bad, 20)
        except ValidationError:
            continue
        raise AssertionError(f"Accepted a bad row: {label}")
    print(f"SELF-TEST OK: {len(raw['places'])} places, {len(cases)} bad rows refused.")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    try:
        if args.self_test:
            return self_test()
        places, text = model()
    except ValidationError as problem:
        print(f"VALIDATION ERROR: {problem}", file=sys.stderr)
        return 2
    total = sum(p["Count"] for p in places)
    if args.check:
        if not OUTPUT.exists() or OUTPUT.read_bytes().decode("utf-8") != text:
            print("STALE: run python scripts/placement_data.py", file=sys.stderr)
            return 1
        print(f"OK: {OUTPUT.name} matches {INPUT.name} ({len(places)} places, {total} machines).")
        return 0
    OUTPUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"Wrote {OUTPUT.name}: {len(places)} places, {total} machines.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
