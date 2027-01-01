#!/usr/bin/env python3
"""Offline deterministic translator from Calyx/Config/Machines.json to CalyxMachineData.cpp.

Generates immutable, strongly typed C++20 constexpr tuning tables in native UE units
(cm, seconds, degrees, cm/s) with zero runtime JSON parsing.

Usage:
  python game/unreal/scripts/machine_data.py              # generate CalyxMachineData.cpp
  python game/unreal/scripts/machine_data.py --check      # fail non-zero if C++ is stale
  python game/unreal/scripts/machine_data.py --self-test  # run offline validation/staleness tests
"""

from __future__ import annotations

import argparse
import copy
import difflib
import json
import math
import sys
import tempfile
import zlib
from pathlib import Path
from typing import Any

SCRIPT_PATH = Path(__file__).resolve()
UNREAL_ROOT = SCRIPT_PATH.parent.parent
DEFAULT_INPUT = UNREAL_ROOT / "Calyx" / "Config" / "Machines.json"
DEFAULT_OUTPUT = UNREAL_ROOT / "Calyx" / "Source" / "Calyx" / "CalyxMachineData.cpp"

MACHINE_ORDER = (
    ("hound", "Hound"),
    ("fanear", "Fanear"),
    ("sower", "Sower"),
)
MAX_PARTS = 3
TIER_ORDER = (
    ("ordinary", "Ordinary"),
    ("alpha", "Alpha"),
    ("corrupted", "Corrupted"),
    ("apex", "Apex"),
)


class ValidationError(ValueError):
    """Raised when Machines.json fails schema or range validation."""


def _is_number(value: Any) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def _is_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _require_dict(obj: Any, path: str, expected_keys: set[str]) -> dict[str, Any]:
    if not isinstance(obj, dict):
        raise ValidationError(f"{path}: expected object")
    keys = set(obj.keys())
    missing = sorted(expected_keys - keys)
    extra = sorted(keys - expected_keys)
    if missing:
        raise ValidationError(f"{path}: missing required key(s): {', '.join(missing)}")
    if extra:
        raise ValidationError(f"{path}: unexpected key(s): {', '.join(extra)}")
    return obj


def _require_str(obj: dict[str, Any], key: str, path: str) -> str:
    val = obj[key]
    if not isinstance(val, str) or not val.strip():
        raise ValidationError(f"{path}.{key}: expected non-empty string")
    for ch in val:
        if ord(ch) < 32 or ord(ch) == 127:
            raise ValidationError(f"{path}.{key}: control character U+{ord(ch):04X} not allowed")
    return val


def _require_bool(obj: dict[str, Any], key: str, path: str) -> bool:
    val = obj[key]
    if not isinstance(val, bool):
        raise ValidationError(f"{path}.{key}: expected boolean")
    return val


def _require_int(obj: dict[str, Any], key: str, path: str, min_val: int = 0, max_val: int | None = None) -> int:
    val = obj[key]
    if not _is_int(val):
        raise ValidationError(f"{path}.{key}: expected integer")
    if val < min_val:
        raise ValidationError(f"{path}.{key}: expected >= {min_val}, got {val}")
    if max_val is not None and val > max_val:
        raise ValidationError(f"{path}.{key}: expected <= {max_val}, got {val}")
    return val


def _require_num(
    obj: dict[str, Any],
    key: str,
    path: str,
    min_val: float | None = None,
    max_val: float | None = None,
    strict_min: bool = False,
) -> float:
    val = obj[key]
    if not _is_number(val):
        raise ValidationError(f"{path}.{key}: expected finite number")
    fval = float(val)
    if min_val is not None:
        if (strict_min and fval <= min_val) or (not strict_min and fval < min_val):
            op = ">" if strict_min else ">="
            raise ValidationError(f"{path}.{key}: expected {op} {min_val}, got {fval}")
    if max_val is not None and fval > max_val:
        raise ValidationError(f"{path}.{key}: expected <= {max_val}, got {fval}")
    return fval


def _require_bit_mask(obj: dict[str, Any], key: str, path: str) -> int:
    val = obj[key]
    if not isinstance(val, list):
        raise ValidationError(f"{path}.{key}: expected list of bit indices (0..7)")
    mask = 0
    for idx, item in enumerate(val):
        if not _is_int(item) or item < 0 or item > 7:
            raise ValidationError(f"{path}.{key}[{idx}]: expected integer bit index in 0..7")
        bit_mask = 1 << item
        if mask & bit_mask:
            raise ValidationError(f"{path}.{key}[{idx}]: duplicate bit index {item}")
        mask |= bit_mask
    return mask


def _fmt_float(value: float) -> str:
    if abs(value) < 1e-12:
        return "0.0f"
    rounded = round(value, 6)
    if abs(rounded) < 1e-12:
        return "0.0f"
    text = f"{rounded:.6f}".rstrip("0")
    if text.endswith("."):
        text += "0"
    return f"{text}f"


def _cpp_text(value: str) -> str:
    escaped = value.replace("\\", "\\\\").replace('"', '\\"')
    return f'TEXT("{escaped}")'


def _cpp_bool(value: bool) -> str:
    return "true" if value else "false"


def _parse_attack(raw: Any, path: str, *, allow_empty: bool) -> dict[str, Any]:
    obj = _require_dict(
        raw,
        path,
        {
            "name",
            "windupSec",
            "windupTrackFraction",
            "durationSec",
            "hitTimeSec",
            "engageRangeCm",
            "engageHalfAngleDeg",
            "reachCm",
            "halfAngleDeg",
            "lungeSpeedCmPerSec",
            "damage",
            "brokenEngageRangeCm",
            "brokenReachCm",
            "brokenHalfAngleDeg",
            "brokenLungeSpeedCmPerSec",
            "brokenDamage",
            "disabledByBrokenBits",
        },
    )
    dur = _require_num(obj, "durationSec", path, min_val=0.0, strict_min=not allow_empty)
    hit_time = _require_num(obj, "hitTimeSec", path, min_val=0.0)
    if hit_time > dur:
        raise ValidationError(f"{path}: hitTimeSec ({hit_time}) > durationSec ({dur})")
    return {
        "Name": _require_str(obj, "name", path),
        "WindupSec": _require_num(obj, "windupSec", path, min_val=0.0),
        "WindupTrackFraction": _require_num(obj, "windupTrackFraction", path, min_val=0.0, max_val=1.0),
        "DurationSec": dur,
        "HitTimeSec": hit_time,
        "EngageRangeCm": _require_num(obj, "engageRangeCm", path, min_val=0.0),
        "EngageHalfAngleDeg": _require_num(obj, "engageHalfAngleDeg", path, min_val=0.0, max_val=180.0),
        "ReachCm": _require_num(obj, "reachCm", path, min_val=0.0),
        "HalfAngleDeg": _require_num(obj, "halfAngleDeg", path, min_val=0.0, max_val=180.0),
        "LungeSpeedCmPerSec": _require_num(obj, "lungeSpeedCmPerSec", path, min_val=0.0),
        "Damage": _require_int(obj, "damage", path, min_val=0),
        "BrokenEngageRangeCm": _require_num(obj, "brokenEngageRangeCm", path, min_val=0.0),
        "BrokenReachCm": _require_num(obj, "brokenReachCm", path, min_val=0.0),
        "BrokenHalfAngleDeg": _require_num(obj, "brokenHalfAngleDeg", path, min_val=0.0, max_val=180.0),
        "BrokenLungeSpeedCmPerSec": _require_num(obj, "brokenLungeSpeedCmPerSec", path, min_val=0.0),
        "BrokenDamage": _require_int(obj, "brokenDamage", path, min_val=0),
        "DisabledByBrokenMask": _require_bit_mask(obj, "disabledByBrokenBits", path),
    }


def _parse_part(raw: Any, path: str, solo_hp: int) -> dict[str, Any]:
    obj = _require_dict(
        raw,
        path,
        {
            "bit",
            "name",
            "soloHp",
            "hpRatio",
            "minHp",
            "critMultiplier",
            "requiresBrokenBits",
            "breakable",
            "shockCell",
            "fuel",
        },
    )
    bit = _require_int(obj, "bit", path, min_val=0, max_val=7)
    breakable = _require_bool(obj, "breakable", path)
    part_hp = _require_int(obj, "soloHp", path, min_val=0)
    hp_ratio = _require_num(obj, "hpRatio", path, min_val=0.0, max_val=1.0)
    min_hp = _require_int(obj, "minHp", path, min_val=0)
    crit = _require_num(obj, "critMultiplier", path, min_val=1.75, max_val=2.0)
    req_mask = _require_bit_mask(obj, "requiresBrokenBits", path)
    if req_mask & (1 << bit):
        raise ValidationError(f"{path}: part cannot require its own bit ({bit}) to be broken")
    if breakable:
        if part_hp <= 0 or hp_ratio <= 0.0:
            raise ValidationError(f"{path}: breakable part must have positive soloHp and hpRatio")
        scaled_solo = max(min_hp, round(solo_hp * hp_ratio))
        if scaled_solo != part_hp:
            raise ValidationError(
                f"{path}: soloHp ({part_hp}) does not match round(soloHp * hpRatio) ({scaled_solo})"
            )
    else:
        if part_hp != 0 or hp_ratio != 0.0:
            raise ValidationError(f"{path}: non-breakable part must have soloHp=0 and hpRatio=0")
    return {
        "Bit": bit,
        "Name": _require_str(obj, "name", path),
        "SoloHp": part_hp,
        "HpRatio": hp_ratio,
        "MinHp": min_hp,
        "CritMultiplier": crit,
        "RequiresBrokenMask": req_mask,
        "bBreakable": breakable,
        "bShockCell": _require_bool(obj, "shockCell", path),
        "bFuel": _require_bool(obj, "fuel", path),
    }


def parse_and_validate(data: Any) -> dict[str, Any]:
    root = _require_dict(data, "root", {"status", "growth", "levelGap", "tiers", "machines"})

    growth_raw = _require_dict(root["growth"], "growth", {"healthPerLevel", "damagePerLevel", "maxLevel"})
    growth = {
        "HealthPerLevel": _require_num(growth_raw, "healthPerLevel", "growth", min_val=0.0, max_val=0.5),
        "DamagePerLevel": _require_num(growth_raw, "damagePerLevel", "growth", min_val=0.0, max_val=0.5),
        "MaxLevel": _require_int(growth_raw, "maxLevel", "growth", min_val=1, max_val=60),
    }

    gaps_raw = root["levelGap"]
    if not isinstance(gaps_raw, list) or len(gaps_raw) < 2:
        raise ValidationError("levelGap: expected a list of at least 2 rows")
    gaps: list[dict[str, Any]] = []
    for idx, raw in enumerate(gaps_raw):
        gpath = f"levelGap[{idx}]"
        g = _require_dict(raw, gpath, {"gap", "playerDamage", "machineDamage", "status", "breaksParts"})
        row = {
            "Gap": _require_int(g, "gap", gpath, min_val=0, max_val=60),
            "PlayerDamage": _require_num(g, "playerDamage", gpath, min_val=0.0, max_val=1.0, strict_min=True),
            "MachineDamage": _require_num(g, "machineDamage", gpath, min_val=1.0, max_val=10.0),
            "Status": _require_num(g, "status", gpath, min_val=0.0, max_val=1.0),
            "bBreaksParts": _require_bool(g, "breaksParts", gpath),
        }
        if row["Gap"] != idx:
            raise ValidationError(f"{gpath}.gap: rows must run 0, 1, 2, ... without a hole, got {row['Gap']}")
        if idx == 0 and (row["PlayerDamage"], row["MachineDamage"], row["Status"], row["bBreaksParts"]) != (1.0, 1.0, 1.0, True):
            raise ValidationError(f"{gpath}: a machine of the player's own level must change nothing")
        if idx and (
            row["PlayerDamage"] > gaps[-1]["PlayerDamage"]
            or row["MachineDamage"] < gaps[-1]["MachineDamage"]
            or row["Status"] > gaps[-1]["Status"]
        ):
            raise ValidationError(f"{gpath}: a wider gap must never be easier than the row before it")
        gaps.append(row)

    tiers_raw = _require_dict(root["tiers"], "tiers", {k for k, _ in TIER_ORDER})
    tiers: list[dict[str, Any]] = []
    for json_key, enum_name in TIER_ORDER:
        tpath = f"tiers.{json_key}"
        t = _require_dict(tiers_raw[json_key], tpath,
                          {"name", "health", "extraHealth", "damage", "size", "detect", "returnSec", "xp", "dropsNamedPart", "neverFlees"})
        if not isinstance(t["name"], str):
            raise ValidationError(f"{tpath}.name: expected text, empty for no prefix")
        tiers.append({
            "Tier": enum_name,
            "Name": t["name"],
            "Health": _require_num(t, "health", tpath, min_val=0.1, max_val=50.0),
            "ExtraHealth": _require_num(t, "extraHealth", tpath, min_val=0.0, max_val=5.0),
            "Damage": _require_num(t, "damage", tpath, min_val=0.1, max_val=10.0),
            "Size": _require_num(t, "size", tpath, min_val=0.5, max_val=2.0),
            "Detect": _require_num(t, "detect", tpath, min_val=0.1, max_val=5.0),
            "ReturnSec": _require_num(t, "returnSec", tpath, min_val=0.0),
            "Xp": _require_num(t, "xp", tpath, min_val=0.0, max_val=20.0),
            "bDropsNamedPart": _require_bool(t, "dropsNamedPart", tpath),
            "bNeverFlees": _require_bool(t, "neverFlees", tpath),
        })

    status_raw = _require_dict(
        root["status"],
        "status",
        {
            "threshold",
            "decayGraceSec",
            "decayPerSec",
            "frostPerArrow",
            "frostDurationSec",
            "frostDamageMultiplier",
            "shockPerLunge",
            "shockPerEmpoweredSlam",
            "shockStunSec",
            "firePerArrow",
            "fireDurationSec",
            "fuelFuseSec",
            "fuelExplosionDamage",
            "fuelExplosionRadiusCm",
        },
    )
    status = {
        "Threshold": _require_num(status_raw, "threshold", "status", min_val=0.0, strict_min=True),
        "DecayGraceSec": _require_num(status_raw, "decayGraceSec", "status", min_val=0.0),
        "DecayPerSec": _require_num(status_raw, "decayPerSec", "status", min_val=0.0),
        "FrostPerArrow": _require_num(status_raw, "frostPerArrow", "status", min_val=0.0, strict_min=True),
        "FrostDurationSec": _require_num(status_raw, "frostDurationSec", "status", min_val=0.0, strict_min=True),
        "FrostDamageMultiplier": _require_num(status_raw, "frostDamageMultiplier", "status", min_val=1.0),
        "ShockPerLunge": _require_num(status_raw, "shockPerLunge", "status", min_val=0.0, strict_min=True),
        "ShockPerEmpoweredSlam": _require_num(status_raw, "shockPerEmpoweredSlam", "status", min_val=0.0, strict_min=True),
        "ShockStunSec": _require_num(status_raw, "shockStunSec", "status", min_val=0.0, strict_min=True),
        "FirePerArrow": _require_num(status_raw, "firePerArrow", "status", min_val=0.0, strict_min=True),
        "FireDurationSec": _require_num(status_raw, "fireDurationSec", "status", min_val=0.0, strict_min=True),
        "FuelFuseSec": _require_num(status_raw, "fuelFuseSec", "status", min_val=0.0, strict_min=True),
        "FuelExplosionDamage": _require_int(status_raw, "fuelExplosionDamage", "status", min_val=1),
        "FuelExplosionRadiusCm": _require_num(status_raw, "fuelExplosionRadiusCm", "status", min_val=0.0, strict_min=True),
    }

    machines_raw = _require_dict(root["machines"], "machines", {k for k, _ in MACHINE_ORDER})
    machines: list[dict[str, Any]] = []

    for json_key, enum_name in MACHINE_ORDER:
        mpath = f"machines.{json_key}"
        m_raw = _require_dict(
            machines_raw[json_key],
            mpath,
            {"name", "level", "xpWeight", "group", "soloHp", "scaling", "bounds", "locomotion", "timers", "behavior", "primary", "secondary", "parts"},
        )
        solo_hp = _require_int(m_raw, "soloHp", mpath, min_val=1)
        group_raw = _require_dict(m_raw["group"], f"{mpath}.group", {"windupGapSec", "holders", "stampedeDamage", "packHealth"})
        scaling_raw = _require_dict(
            m_raw["scaling"],
            f"{mpath}.scaling",
            {"maxPlayers", "hpPerExtraPlayer", "hpPerGroupPlayer", "checkRadiusCm"},
        )
        bounds_raw = _require_dict(
            m_raw["bounds"],
            f"{mpath}.bounds",
            {"arenaRadiusCm", "leashRadiusCm", "detectRadiusCm", "minStandoffCm", "lootClaimRadiusCm"},
        )
        loco_raw = _require_dict(
            m_raw["locomotion"],
            f"{mpath}.locomotion",
            {
                "patrolSpeedCmPerSec",
                "chaseSpeedCmPerSec",
                "retreatSpeedCmPerSec",
                "patrolTurnDegPerSec",
                "chaseTurnDegPerSec",
                "windupTurnDegPerSec",
                "followupTurnDegPerSec",
                "cooldownTurnDegPerSec",
            },
        )
        timers_raw = _require_dict(
            m_raw["timers"],
            f"{mpath}.timers",
            {
                "patrolPauseSec",
                "cooldownPrimarySec",
                "cooldownDegradedSec",
                "breakStaggerSec",
                "resetDelaySec",
                "disengageSec",
                "patrolHealGraceSec",
            },
        )
        beh_raw = _require_dict(m_raw["behavior"], f"{mpath}.behavior", {"fleeWhenDegraded", "degradedBrokenBits"})

        parts_raw = m_raw["parts"]
        if not isinstance(parts_raw, list) or not (1 <= len(parts_raw) <= MAX_PARTS):
            raise ValidationError(f"{mpath}.parts: expected list of 1..{MAX_PARTS} parts")
        parts: list[dict[str, Any]] = []
        seen_bits: set[int] = set()
        for idx, p_raw in enumerate(parts_raw):
            part = _parse_part(p_raw, f"{mpath}.parts[{idx}]", solo_hp)
            if part["Bit"] in seen_bits:
                raise ValidationError(f"{mpath}.parts[{idx}]: duplicate part bit {part['Bit']}")
            if part["Bit"] != idx:
                raise ValidationError(
                    f"{mpath}.parts[{idx}]: part bit ({part['Bit']}) must equal 0-based part index ({idx})"
                )
            seen_bits.add(part["Bit"])
            parts.append(part)

        machines.append(
            {
                "Kind": enum_name,
                "Name": _require_str(m_raw, "name", mpath),
                "Level": _require_int(m_raw, "level", mpath, min_val=1, max_val=20),
                "XpWeight": _require_num(m_raw, "xpWeight", mpath, min_val=0.0, max_val=100.0),
                "GroupWindupGapSec": _require_num(group_raw, "windupGapSec", f"{mpath}.group", min_val=0.0, max_val=10.0),
                "GroupHolders": _require_int(group_raw, "holders", f"{mpath}.group", min_val=1, max_val=8),
                "StampedeDamage": _require_num(group_raw, "stampedeDamage", f"{mpath}.group", min_val=0.0, max_val=1.0),
                "PackHealth": _require_num(group_raw, "packHealth", f"{mpath}.group", min_val=0.1, max_val=1.0),
                "SoloHp": solo_hp,
                "Scaling": {
                    "MaxPlayers": _require_int(scaling_raw, "maxPlayers", f"{mpath}.scaling", min_val=1, max_val=64),
                    "HpPerExtraPlayer": _require_int(scaling_raw, "hpPerExtraPlayer", f"{mpath}.scaling", min_val=0),
                    "HpPerGroupPlayer": _require_int(scaling_raw, "hpPerGroupPlayer", f"{mpath}.scaling", min_val=0),
                    "CheckRadiusCm": _require_num(scaling_raw, "checkRadiusCm", f"{mpath}.scaling", min_val=0.0, strict_min=True),
                },
                "ArenaRadiusCm": _require_num(bounds_raw, "arenaRadiusCm", f"{mpath}.bounds", min_val=0.0, strict_min=True),
                "LeashRadiusCm": _require_num(bounds_raw, "leashRadiusCm", f"{mpath}.bounds", min_val=0.0, strict_min=True),
                "DetectRadiusCm": _require_num(bounds_raw, "detectRadiusCm", f"{mpath}.bounds", min_val=0.0, strict_min=True),
                "MinStandoffCm": _require_num(bounds_raw, "minStandoffCm", f"{mpath}.bounds", min_val=0.0),
                "LootClaimRadiusCm": _require_num(bounds_raw, "lootClaimRadiusCm", f"{mpath}.bounds", min_val=0.0, strict_min=True),
                "PatrolSpeedCmPerSec": _require_num(loco_raw, "patrolSpeedCmPerSec", f"{mpath}.locomotion", min_val=0.0),
                "ChaseSpeedCmPerSec": _require_num(loco_raw, "chaseSpeedCmPerSec", f"{mpath}.locomotion", min_val=0.0),
                "RetreatSpeedCmPerSec": _require_num(loco_raw, "retreatSpeedCmPerSec", f"{mpath}.locomotion", min_val=0.0),
                "PatrolTurnDegPerSec": _require_num(loco_raw, "patrolTurnDegPerSec", f"{mpath}.locomotion", min_val=0.0),
                "ChaseTurnDegPerSec": _require_num(loco_raw, "chaseTurnDegPerSec", f"{mpath}.locomotion", min_val=0.0),
                "WindupTurnDegPerSec": _require_num(loco_raw, "windupTurnDegPerSec", f"{mpath}.locomotion", min_val=0.0),
                "FollowupTurnDegPerSec": _require_num(loco_raw, "followupTurnDegPerSec", f"{mpath}.locomotion", min_val=0.0),
                "CooldownTurnDegPerSec": _require_num(loco_raw, "cooldownTurnDegPerSec", f"{mpath}.locomotion", min_val=0.0),
                "PatrolPauseSec": _require_num(timers_raw, "patrolPauseSec", f"{mpath}.timers", min_val=0.0),
                "CooldownPrimarySec": _require_num(timers_raw, "cooldownPrimarySec", f"{mpath}.timers", min_val=0.0),
                "CooldownDegradedSec": _require_num(timers_raw, "cooldownDegradedSec", f"{mpath}.timers", min_val=0.0),
                "BreakStaggerSec": _require_num(timers_raw, "breakStaggerSec", f"{mpath}.timers", min_val=0.0),
                "ResetDelaySec": _require_num(timers_raw, "resetDelaySec", f"{mpath}.timers", min_val=0.0, strict_min=True),
                "DisengageSec": _require_num(timers_raw, "disengageSec", f"{mpath}.timers", min_val=0.0),
                "PatrolHealGraceSec": _require_num(timers_raw, "patrolHealGraceSec", f"{mpath}.timers", min_val=0.0),
                "bFleeWhenDegraded": _require_bool(beh_raw, "fleeWhenDegraded", f"{mpath}.behavior"),
                "DegradedBrokenMask": _require_bit_mask(beh_raw, "degradedBrokenBits", f"{mpath}.behavior"),
                "Primary": _parse_attack(m_raw["primary"], f"{mpath}.primary", allow_empty=False),
                "Secondary": _parse_attack(m_raw["secondary"], f"{mpath}.secondary", allow_empty=True),
                "Parts": parts,
            }
        )

        if machines[-1]["Level"] > growth["MaxLevel"]:
            raise ValidationError(f"{mpath}.level: above growth.maxLevel ({growth['MaxLevel']})")

    return {"Status": status, "Growth": growth, "Gaps": gaps, "Tiers": tiers, "Machines": machines}


def _render_attack(a: dict[str, Any], indent: str) -> str:
    return "\n".join(
        [
            "FCalMachineAttack{",
            (
                f"{indent}\t.Name = {_cpp_text(a['Name'])}, .WindupSec = {_fmt_float(a['WindupSec'])}, "
                f".WindupTrackFraction = {_fmt_float(a['WindupTrackFraction'])}, "
                f".DurationSec = {_fmt_float(a['DurationSec'])}, .HitTimeSec = {_fmt_float(a['HitTimeSec'])},"
            ),
            (
                f"{indent}\t.EngageRangeCm = {_fmt_float(a['EngageRangeCm'])}, "
                f".EngageHalfAngleDeg = {_fmt_float(a['EngageHalfAngleDeg'])}, "
                f".ReachCm = {_fmt_float(a['ReachCm'])}, .HalfAngleDeg = {_fmt_float(a['HalfAngleDeg'])}, "
                f".LungeSpeedCmPerSec = {_fmt_float(a['LungeSpeedCmPerSec'])}, .Damage = {a['Damage']},"
            ),
            (
                f"{indent}\t.BrokenEngageRangeCm = {_fmt_float(a['BrokenEngageRangeCm'])}, "
                f".BrokenReachCm = {_fmt_float(a['BrokenReachCm'])}, "
                f".BrokenHalfAngleDeg = {_fmt_float(a['BrokenHalfAngleDeg'])}, "
                f".BrokenLungeSpeedCmPerSec = {_fmt_float(a['BrokenLungeSpeedCmPerSec'])}, "
                f".BrokenDamage = {a['BrokenDamage']}, .DisabledByBrokenMask = {a['DisabledByBrokenMask']}u,"
            ),
            f"{indent}}}",
        ]
    )


def _render_part(p: dict[str, Any], indent: str) -> str:
    return (
        f"{indent}FCalMachinePart{{ "
        f".Bit = {p['Bit']}u, .Name = {_cpp_text(p['Name'])}, .SoloHp = {p['SoloHp']}, "
        f".HpRatio = {_fmt_float(p['HpRatio'])}, .MinHp = {p['MinHp']}, "
        f".CritMultiplier = {_fmt_float(p['CritMultiplier'])}, .RequiresBrokenMask = {p['RequiresBrokenMask']}u, "
        f".bBreakable = {_cpp_bool(p['bBreakable'])}, .bShockCell = {_cpp_bool(p['bShockCell'])}, "
        f".bFuel = {_cpp_bool(p['bFuel'])} }},"
    )


def _render_machine(m: dict[str, Any]) -> str:
    sc = m["Scaling"]
    part_lines = [_render_part(p, "\t\t\t") for p in m["Parts"]]
    while len(part_lines) < MAX_PARTS:
        part_lines.append("\t\t\tFCalMachinePart{},")
    parts_block = "\n".join(part_lines)
    primary_cpp = _render_attack(m["Primary"], "\t\t")
    secondary_cpp = _render_attack(m["Secondary"], "\t\t")

    return "\n".join(
        [
            f"\t// {m['Kind']}",
            "\tFCalMachine{",
            f"\t\t.Kind = ECalMachine::{m['Kind']}, .Name = {_cpp_text(m['Name'])}, .Level = {m['Level']}, .SoloHp = {m['SoloHp']},",
            (
                f"\t\t.XpWeight = {_fmt_float(m['XpWeight'])}, .GroupWindupGapSec = {_fmt_float(m['GroupWindupGapSec'])}, "
                f".GroupHolders = {m['GroupHolders']}, .StampedeDamage = {_fmt_float(m['StampedeDamage'])}, .PackHealth = {_fmt_float(m['PackHealth'])},"
            ),
            (
                f"\t\t.Scaling = FCalEncounterScaling{{ .MaxPlayers = {sc['MaxPlayers']}, "
                f".HpPerExtraPlayer = {sc['HpPerExtraPlayer']}, .HpPerGroupPlayer = {sc['HpPerGroupPlayer']}, "
                f".CheckRadiusCm = {_fmt_float(sc['CheckRadiusCm'])} }},"
            ),
            (
                f"\t\t.ArenaRadiusCm = {_fmt_float(m['ArenaRadiusCm'])}, .LeashRadiusCm = {_fmt_float(m['LeashRadiusCm'])}, "
                f".DetectRadiusCm = {_fmt_float(m['DetectRadiusCm'])}, .MinStandoffCm = {_fmt_float(m['MinStandoffCm'])}, "
                f".LootClaimRadiusCm = {_fmt_float(m['LootClaimRadiusCm'])},"
            ),
            (
                f"\t\t.PatrolSpeedCmPerSec = {_fmt_float(m['PatrolSpeedCmPerSec'])}, "
                f".ChaseSpeedCmPerSec = {_fmt_float(m['ChaseSpeedCmPerSec'])}, "
                f".RetreatSpeedCmPerSec = {_fmt_float(m['RetreatSpeedCmPerSec'])}, "
                f".PatrolTurnDegPerSec = {_fmt_float(m['PatrolTurnDegPerSec'])},"
            ),
            (
                f"\t\t.ChaseTurnDegPerSec = {_fmt_float(m['ChaseTurnDegPerSec'])}, "
                f".WindupTurnDegPerSec = {_fmt_float(m['WindupTurnDegPerSec'])}, "
                f".FollowupTurnDegPerSec = {_fmt_float(m['FollowupTurnDegPerSec'])}, "
                f".CooldownTurnDegPerSec = {_fmt_float(m['CooldownTurnDegPerSec'])},"
            ),
            (
                f"\t\t.PatrolPauseSec = {_fmt_float(m['PatrolPauseSec'])}, "
                f".CooldownPrimarySec = {_fmt_float(m['CooldownPrimarySec'])}, "
                f".CooldownDegradedSec = {_fmt_float(m['CooldownDegradedSec'])}, "
                f".BreakStaggerSec = {_fmt_float(m['BreakStaggerSec'])},"
            ),
            (
                f"\t\t.ResetDelaySec = {_fmt_float(m['ResetDelaySec'])}, "
                f".DisengageSec = {_fmt_float(m['DisengageSec'])}, "
                f".PatrolHealGraceSec = {_fmt_float(m['PatrolHealGraceSec'])},"
            ),
            f"\t\t.bFleeWhenDegraded = {_cpp_bool(m['bFleeWhenDegraded'])}, .DegradedBrokenMask = {m['DegradedBrokenMask']}u,",
            f"\t\t.Primary = {primary_cpp},",
            f"\t\t.Secondary = {secondary_cpp},",
            f"\t\t.PartCount = {len(m['Parts'])},",
            "\t\t.Parts = {",
            parts_block,
            "\t\t},",
            "\t},",
        ]
    )


def source_crc(text: str) -> int:
    """The same number on every machine, whatever line endings git chose."""
    return zlib.crc32(text.replace("\r\n", "\n").encode("utf-8"))


def render_cpp(model: dict[str, Any], crc: int = 0) -> str:
    st = model["Status"]
    gr = model["Growth"]
    gaps_cpp = "\n".join(
        f"\tFCalLevelGap{{ .Gap = {g['Gap']}, .PlayerDamage = {_fmt_float(g['PlayerDamage'])}, "
        f".MachineDamage = {_fmt_float(g['MachineDamage'])}, .Status = {_fmt_float(g['Status'])}, "
        f".bBreaksParts = {_cpp_bool(g['bBreaksParts'])} }},"
        for g in model["Gaps"]
    )
    tiers_cpp = "\n".join(
        f"\tFCalTier{{ .Tier = ECalTier::{t['Tier']}, .Name = {_cpp_text(t['Name'])}, .Health = {_fmt_float(t['Health'])}, .ExtraHealth = {_fmt_float(t['ExtraHealth'])}, "
        f".Damage = {_fmt_float(t['Damage'])}, .Size = {_fmt_float(t['Size'])}, .Detect = {_fmt_float(t['Detect'])}, "
        f".ReturnSec = {_fmt_float(t['ReturnSec'])}, .Xp = {_fmt_float(t['Xp'])}, .bDropsNamedPart = {_cpp_bool(t['bDropsNamedPart'])}, "
        f".bNeverFlees = {_cpp_bool(t['bNeverFlees'])} }},"
        for t in model["Tiers"]
    )
    tier_asserts = "\n".join(
        f"static_assert(GTiers[static_cast<uint8>(ECalTier::{enum_name})].Tier == ECalTier::{enum_name});"
        for _, enum_name in TIER_ORDER
    )
    machines_cpp = "\n".join(_render_machine(m) for m in model["Machines"])
    kind_asserts = "\n".join(
        f"static_assert(GMachines[static_cast<uint8>(ECalMachine::{enum_name})].Kind == ECalMachine::{enum_name});"
        for _, enum_name in MACHINE_ORDER
    )
    part_asserts = "\n".join(
        f"static_assert(GMachines[static_cast<uint8>(ECalMachine::{m['Kind']})].Parts[{idx}].Bit == {idx}u);"
        for m in model["Machines"]
        for idx in range(len(m["Parts"]))
    )

    return f'''// AUTO-GENERATED FILE -- DO NOT EDIT BY HAND.
// Source: game/unreal/Calyx/Config/Machines.json
// Generator: python game/unreal/scripts/machine_data.py
// Freshness check: python game/unreal/scripts/machine_data.py --check

#include "CalyxMachineData.h"
#include "Calyx.h"

namespace
{{
constexpr FCalStatusTuning GStatus{{
	.Threshold = {_fmt_float(st["Threshold"])},
	.DecayGraceSec = {_fmt_float(st["DecayGraceSec"])},
	.DecayPerSec = {_fmt_float(st["DecayPerSec"])},
	.FrostPerArrow = {_fmt_float(st["FrostPerArrow"])},
	.FrostDurationSec = {_fmt_float(st["FrostDurationSec"])},
	.FrostDamageMultiplier = {_fmt_float(st["FrostDamageMultiplier"])},
	.ShockPerLunge = {_fmt_float(st["ShockPerLunge"])},
	.ShockPerEmpoweredSlam = {_fmt_float(st["ShockPerEmpoweredSlam"])},
	.ShockStunSec = {_fmt_float(st["ShockStunSec"])},
	.FirePerArrow = {_fmt_float(st["FirePerArrow"])},
	.FireDurationSec = {_fmt_float(st["FireDurationSec"])},
	.FuelFuseSec = {_fmt_float(st["FuelFuseSec"])},
	.FuelExplosionDamage = {st["FuelExplosionDamage"]},
	.FuelExplosionRadiusCm = {_fmt_float(st["FuelExplosionRadiusCm"])},
}};

constexpr FCalGrowth GGrowth{{
	.HealthPerLevel = {_fmt_float(gr["HealthPerLevel"])},
	.DamagePerLevel = {_fmt_float(gr["DamagePerLevel"])},
	.MaxLevel = {gr["MaxLevel"]},
}};

// Row 0 is a machine of the player's own level or below. The last row is that gap and anything wider.
constexpr FCalLevelGap GLevelGaps[] = {{
{gaps_cpp}
}};

constexpr FCalTier GTiers[CalyxMachines::TierCount] = {{
{tiers_cpp}
}};

constexpr FCalMachine GMachines[CalyxMachines::MachineCount] = {{
{machines_cpp}
}};

static_assert(UE_ARRAY_COUNT(GMachines) == CalyxMachines::MachineCount);
static_assert(GStatus.Threshold > 0.0f);
static_assert(GStatus.FrostDurationSec > 0.0f && GStatus.FrostDamageMultiplier >= 1.0f);
static_assert(GStatus.ShockStunSec > 0.0f && GStatus.FuelFuseSec > 0.0f);
{tier_asserts}
{kind_asserts}
{part_asserts}
}}

namespace CalyxMachines
{{
bool IsValid(ECalMachine Kind)
{{
	return static_cast<uint8>(Kind) < static_cast<uint8>(MachineCount);
}}

const FCalMachine& Get(ECalMachine Kind)
{{
	const uint8 Index = static_cast<uint8>(Kind);
	if (Index >= static_cast<uint8>(MachineCount))
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxMachines::Get: invalid ECalMachine (%u); returning Hound"), static_cast<uint32>(Index));
		return GMachines[0];
	}}
	return GMachines[Index];
}}

const FCalStatusTuning& Status()
{{
	return GStatus;
}}

const FCalGrowth& Growth()
{{
	return GGrowth;
}}

TConstArrayView<FCalLevelGap> LevelGaps()
{{
	return GLevelGaps;
}}

const FCalTier& Tier(ECalTier InTier)
{{
	const uint8 Index = static_cast<uint8>(InTier);
	return GTiers[Index < static_cast<uint8>(TierCount) ? Index : 0];
}}

uint32 SourceCrc()
{{
	return {crc}u;
}}

TConstArrayView<FCalMachinePart> Parts(ECalMachine Kind)
{{
	const FCalMachine& Machine = Get(Kind);
	return TConstArrayView<FCalMachinePart>(Machine.Parts, Machine.PartCount);
}}

const FCalMachinePart* FindPartByBit(ECalMachine Kind, uint8 Bit)
{{
	for (const FCalMachinePart& Part : Parts(Kind))
	{{
		if (Part.Bit == Bit)
		{{
			return &Part;
		}}
	}}
	return nullptr;
}}

bool IsPartExposed(const FCalMachinePart& Part, uint8 BrokenMask)
{{
	return (BrokenMask & Part.RequiresBrokenMask) == Part.RequiresBrokenMask;
}}

bool IsAttackAvailable(const FCalMachineAttack& Attack, uint8 BrokenMask)
{{
	return Attack.DurationSec > 0.0f && (BrokenMask & Attack.DisabledByBrokenMask) == 0;
}}

int32 ScaleMaxHp(ECalMachine Kind, int32 PlayerCount)
{{
	const FCalMachine& Machine = Get(Kind);
	if (PlayerCount < 1)
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxMachines::ScaleMaxHp: invalid PlayerCount (%d); clamping to 1"), PlayerCount);
	}}
	const int32 N = FMath::Clamp(PlayerCount, 1, Machine.Scaling.MaxPlayers);
	return Machine.SoloHp
		+ (N - 1) * Machine.Scaling.HpPerExtraPlayer
		+ FMath::Max(0, N - 2) * Machine.Scaling.HpPerGroupPlayer;
}}

int32 ScalePartHp(const FCalMachinePart& Part, int32 ScaledMaxHp)
{{
	if (!Part.bBreakable || ScaledMaxHp <= 0)
	{{
		return 0;
	}}
	return FMath::Max(Part.MinHp, FMath::RoundToInt(static_cast<float>(ScaledMaxHp) * Part.HpRatio));
}}
}}
'''


def load_json(path: Path) -> Any:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError as exc:
        raise ValidationError(f"input file not found: {path}") from exc
    except json.JSONDecodeError as exc:
        raise ValidationError(f"invalid JSON in {path}: {exc}") from exc


def run_generate(input_path: Path, output_path: Path, check_only: bool) -> int:
    data = load_json(input_path)
    model = parse_and_validate(data)
    expected = render_cpp(model, source_crc(input_path.read_bytes().decode("utf-8")))

    if check_only:
        if not output_path.exists():
            print(f"STALE: generated file does not exist: {output_path}", file=sys.stderr)
            return 1
        actual = output_path.read_bytes().decode("utf-8")
        if actual != expected:
            print(f"STALE: {output_path} does not match {input_path}", file=sys.stderr)
            diff = list(
                difflib.unified_diff(
                    actual.splitlines(keepends=True),
                    expected.splitlines(keepends=True),
                    fromfile=str(output_path),
                    tofile="expected",
                    n=2,
                )
            )
            sys.stderr.writelines(diff[:60])
            if len(diff) > 60:
                sys.stderr.write(f"... ({len(diff) - 60} more diff lines)\n")
            print("Run: python game/unreal/scripts/machine_data.py", file=sys.stderr)
            return 1
        print(f"OK: {output_path.name} is up to date with {input_path.name} ({len(model['Machines'])} machines).")
        return 0

    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(expected, encoding="utf-8", newline="\n")
    print(f"Wrote {output_path} ({len(model['Machines'])} machines, {len(expected)} bytes).")
    return 0


def run_self_test(input_path: Path) -> int:
    raw = load_json(input_path)
    model = parse_and_validate(raw)

    by_kind = {m["Kind"]: m for m in model["Machines"]}
    assert set(by_kind.keys()) == {"Hound", "Fanear", "Sower"}

    # Hound parity with ScrapHound.cpp (Bit 0 = Jaw Spring 0x01, Bit 1 = Shock Cell 0x02)
    hound = by_kind["Hound"]
    assert hound["SoloHp"] == raw["machines"]["hound"]["soloHp"]
    assert hound["Primary"]["Damage"] < 25 and hound["Primary"]["BrokenDamage"] < hound["Primary"]["Damage"]
    assert hound["Secondary"]["Damage"] < 25 and hound["Secondary"]["DisabledByBrokenMask"] == 0x01
    assert hound["DegradedBrokenMask"] == 0x01
    assert math.isclose(hound["Primary"]["WindupSec"], 0.85)
    assert hound["Parts"][0]["Bit"] == 0 and hound["Parts"][0]["SoloHp"] == round(0.3 * hound["SoloHp"])
    assert math.isclose(hound["Parts"][0]["CritMultiplier"], 1.75)
    assert hound["Parts"][1]["Bit"] == 1 and hound["Parts"][1]["bShockCell"]

    # Fanear checks (Bit 0 = Left Fan 0x01, Bit 1 = Right Fan 0x02, Bit 2 = Sensor Eye 0x04)
    fanear = by_kind["Fanear"]
    assert math.isclose(fanear["Primary"]["WindupSec"], 1.45)
    assert fanear["Primary"]["DisabledByBrokenMask"] == 0x03
    assert fanear["DegradedBrokenMask"] == 0x03
    assert math.isclose(fanear["Secondary"]["DurationSec"], 0.55)
    assert fanear["Secondary"]["DisabledByBrokenMask"] == 0
    fanear_bits = {p["Bit"]: p for p in fanear["Parts"]}
    assert fanear_bits[0]["bBreakable"] and fanear_bits[1]["bBreakable"] and not fanear_bits[2]["bBreakable"]

    # Sower checks (Bit 0 = Shoulder Plow 0x01, Bit 1 = Fuel Cartridge 0x02)
    sower = by_kind["Sower"]
    assert math.isclose(sower["Primary"]["WindupSec"], 1.65)
    assert math.isclose(sower["Primary"]["DurationSec"], 0.85)
    assert sower["Primary"]["DisabledByBrokenMask"] == 0x01
    assert sower["DegradedBrokenMask"] == 0x01
    assert sower["bFleeWhenDegraded"]
    sower_bits = {p["Bit"]: p for p in sower["Parts"]}
    assert sower_bits[0]["bBreakable"]
    assert sower_bits[1]["bFuel"] and sower_bits[1]["RequiresBrokenMask"] == 0x01

    # Every part of the level rule that the owner fixed
    gaps = [(g["PlayerDamage"], g["MachineDamage"], g["Status"], g["bBreaksParts"]) for g in model["Gaps"]]
    assert gaps == [(1.0, 1.0, 1.0, True), (0.9, 1.1, 0.9, True), (0.55, 1.45, 0.55, True), (0.3, 1.9, 0.3, True), (0.1, 2.5, 0.0, False)]
    alpha = model["Tiers"][1]
    assert [t["Xp"] for t in model["Tiers"]] == [1.0, 3.0, 1.5, 4.0]  # docs/11-levels-and-experience.md
    assert alpha["Health"] > 3.0 and alpha["ExtraHealth"] < 1.0 and alpha["ReturnSec"] == 900.0 and alpha["bDropsNamedPart"]

    def refused(change) -> bool:
        bad = copy.deepcopy(raw)
        change(bad)
        try:
            parse_and_validate(bad)
        except ValidationError:
            return True
        return False

    assert refused(lambda d: d["levelGap"].pop(2))
    assert refused(lambda d: d["levelGap"][0].update(playerDamage=0.9))
    assert refused(lambda d: d["levelGap"][3].update(playerDamage=0.8))
    assert refused(lambda d: d["tiers"].pop("alpha"))
    assert refused(lambda d: d["growth"].update(healthPerLevel=-0.1))

    # Status tuning checks
    st = model["Status"]
    assert math.isclose(st["FrostDurationSec"], 8.0)
    assert math.isclose(st["FrostDamageMultiplier"], 1.5)
    assert math.isclose(st["ShockStunSec"], 3.5)
    assert math.isclose(st["FuelFuseSec"], 2.0)

    # Determinism + --check staleness round-trip
    cpp_a = render_cpp(model)
    cpp_b = render_cpp(parse_and_validate(copy.deepcopy(raw)))
    assert cpp_a == cpp_b

    with tempfile.TemporaryDirectory(prefix="calyx_machine_data_") as tmp:
        tmp_dir = Path(tmp)
        tmp_in = tmp_dir / "Machines.json"
        tmp_out = tmp_dir / "CalyxMachineData.cpp"
        tmp_in.write_text(json.dumps(raw, indent=2), encoding="utf-8", newline="\n")
        assert run_generate(tmp_in, tmp_out, check_only=False) == 0
        assert run_generate(tmp_in, tmp_out, check_only=True) == 0
        tmp_out.write_text(tmp_out.read_text(encoding="utf-8") + "\n// stale\n", encoding="utf-8", newline="\n")
        assert run_generate(tmp_in, tmp_out, check_only=True) == 1
        assert run_generate(tmp_in, tmp_out, check_only=False) == 0
        mutated = copy.deepcopy(raw)
        mutated["machines"]["hound"]["soloHp"] = 999
        mutated["machines"]["hound"]["parts"][0]["soloHp"] = round(999 * 0.3)
        tmp_in.write_text(json.dumps(mutated, indent=2), encoding="utf-8", newline="\n")
        assert run_generate(tmp_in, tmp_out, check_only=True) == 1

    # Invalid input rejection cases
    bad_cases: list[tuple[str, Any]] = []
    c1 = copy.deepcopy(raw)
    del c1["status"]["fuelFuseSec"]
    bad_cases.append(("missing status key", c1))

    c2 = copy.deepcopy(raw)
    c2["machines"]["hound"]["parts"][0]["critMultiplier"] = 1.5
    bad_cases.append(("critMultiplier below 1.75", c2))

    c3 = copy.deepcopy(raw)
    c3["machines"]["hound"]["parts"][0]["critMultiplier"] = 2.5
    bad_cases.append(("critMultiplier above 2.0", c3))

    c4 = copy.deepcopy(raw)
    c4["machines"]["hound"]["parts"][0]["soloHp"] = 50
    bad_cases.append(("soloHp ratio mismatch", c4))

    c5 = copy.deepcopy(raw)
    c5["machines"]["sower"]["parts"][1]["requiresBrokenBits"] = [1]
    bad_cases.append(("self-referential requiresBrokenBits", c5))

    c6 = copy.deepcopy(raw)
    c6["machines"]["fanear"]["primary"]["hitTimeSec"] = 9.0
    bad_cases.append(("hitTimeSec > durationSec", c6))

    c7 = copy.deepcopy(raw)
    c7["machines"]["hound"]["parts"][1]["bit"] = 0
    bad_cases.append(("duplicate part bit", c7))

    c8 = copy.deepcopy(raw)
    c8["machines"]["hound"]["parts"][1]["bit"] = 2
    bad_cases.append(("non-sequential part index bit", c8))

    for label, case in bad_cases:
        try:
            parse_and_validate(case)
        except ValidationError:
            pass
        else:
            raise AssertionError(f"Expected ValidationError for case: {label}")

    print(f"SELF-TEST OK: verified 3 machines, determinism, --check staleness, and {len(bad_cases)} invalid-input cases.")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate or verify CalyxMachineData.cpp from Machines.json.")
    parser.add_argument("--input", type=Path, default=DEFAULT_INPUT, help="Path to Unreal Machines.json")
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT, help="Path to CalyxMachineData.cpp")
    parser.add_argument("--check", action="store_true", help="Verify output is up to date without writing")
    parser.add_argument("--self-test", action="store_true", help="Run offline validation and staleness self-tests")
    args = parser.parse_args(argv)

    try:
        if args.self_test:
            return run_self_test(args.input)
        return run_generate(args.input, args.output, check_only=args.check)
    except ValidationError as exc:
        print(f"VALIDATION ERROR: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
