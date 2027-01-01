#!/usr/bin/env python3
"""Offline deterministic translator from Calyx/Config/Weapons.json to CalyxWeaponData.cpp.

Generates immutable, strongly typed C++20 constexpr tuning tables in native UE units
(cm, seconds, degrees, cm/s) with zero runtime JSON parsing.

Usage:
  python game/unreal/scripts/weapon_data.py                 # generate CalyxWeaponData.cpp
  python game/unreal/scripts/weapon_data.py --check         # fail non-zero if C++ is stale
  python game/unreal/scripts/weapon_data.py --check-baseline # compare Config/Weapons.json to web baseline
  python game/unreal/scripts/weapon_data.py --self-test     # run offline validation/staleness tests
"""

from __future__ import annotations

import argparse
import copy
import difflib
import json
import math
import sys
import tempfile
from pathlib import Path
from typing import Any

SCRIPT_PATH = Path(__file__).resolve()
UNREAL_ROOT = SCRIPT_PATH.parent.parent
DEFAULT_INPUT = UNREAL_ROOT / "Calyx" / "Config" / "Weapons.json"
DEFAULT_OUTPUT = UNREAL_ROOT / "Calyx" / "Source" / "Calyx" / "CalyxWeaponData.cpp"
BASELINE_JSON = UNREAL_ROOT.parent / "packages" / "shared" / "src" / "content" / "weapons.json"

ACTION_ORDER = (
    "None",
    "Thrust1",
    "Thrust2",
    "Thrust3",
    "Lunge",
    "Taunt",
    "Slam",
    "Dome",
    "Arrow",
    "Fire",
    "Frost",
    "Tear",
    "Volley",
)

EXPECTED_COMBO_ACTIONS = ("thrust1", "thrust2", "thrust3")
EXPECTED_SPEAR_SKILLS = ("lunge", "taunt", "slam", "dome")
EXPECTED_BOW_SKILLS = ("fire", "frost", "tear", "volley")

COMBO_DISPLAY_NAMES = {
    "thrust1": "Thrust 1",
    "thrust2": "Thrust 2",
    "thrust3": "Thrust 3",
}


class ValidationError(ValueError):
    """Raised when Weapons.json fails schema or range validation."""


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


def _require_int(obj: dict[str, Any], key: str, path: str, min_val: int = 0) -> int:
    val = obj[key]
    if not _is_int(val):
        raise ValidationError(f"{path}.{key}: expected integer")
    if val < min_val:
        raise ValidationError(f"{path}.{key}: expected >= {min_val}, got {val}")
    return val


def _require_num(
    obj: dict[str, Any],
    key: str,
    path: str,
    min_val: float | None = None,
    max_val: float | None = None,
    strict_min: bool = False,
    strict_max: bool = False,
) -> float:
    val = obj[key]
    if not _is_number(val):
        raise ValidationError(f"{path}.{key}: expected finite number")
    fval = float(val)
    if min_val is not None:
        if (strict_min and fval <= min_val) or (not strict_min and fval < min_val):
            op = ">" if strict_min else ">="
            raise ValidationError(f"{path}.{key}: expected {op} {min_val}, got {fval}")
    if max_val is not None:
        if (strict_max and fval >= max_val) or (not strict_max and fval > max_val):
            op = "<" if strict_max else "<="
            raise ValidationError(f"{path}.{key}: expected {op} {max_val}, got {fval}")
    return fval


def _require_num_list(
    obj: dict[str, Any],
    key: str,
    path: str,
    length: int,
    min_val: float | None = None,
    max_val: float | None = None,
    strict_min: bool = False,
) -> list[float]:
    val = obj[key]
    if not isinstance(val, list) or len(val) != length:
        raise ValidationError(f"{path}.{key}: expected list of length {length}")
    out: list[float] = []
    for idx, item in enumerate(val):
        if not _is_number(item):
            raise ValidationError(f"{path}.{key}[{idx}]: expected finite number")
        fval = float(item)
        if min_val is not None:
            if (strict_min and fval <= min_val) or (not strict_min and fval < min_val):
                op = ">" if strict_min else ">="
                raise ValidationError(f"{path}.{key}[{idx}]: expected {op} {min_val}, got {fval}")
        if max_val is not None and fval > max_val:
            raise ValidationError(f"{path}.{key}[{idx}]: expected <= {max_val}, got {fval}")
        out.append(fval)
    return out


def _ms_to_sec(ms: float) -> float:
    return ms / 1000.0


def _m_to_cm(meters: float) -> float:
    return meters * 100.0


def _rad_to_deg(radians: float) -> float:
    return math.degrees(radians)


def _fmt_float(value: float) -> str:
    if abs(value) < 1e-12:
        return "0.0f"
    rounded = round(value, 7)
    if abs(rounded) < 1e-12:
        return "0.0f"
    text = f"{rounded:.7f}".rstrip("0")
    if text.endswith("."):
        text += "0"
    return f"{text}f"


def _cpp_text(value: str) -> str:
    escaped = value.replace("\\", "\\\\").replace('"', '\\"')
    return f'TEXT("{escaped}")'


def parse_and_validate(data: Any) -> dict[str, Any]:
    """Validates Weapons.json and returns normalized native-unit tables."""
    root = _require_dict(
        data,
        "root",
        {
            "tickMs",
            "inputBufferMs",
            "swapDurationMs",
            "autoHolsterMs",
            "rollIFrameTicks",
            "fighter",
            "target",
            "weapons",
        },
    )

    tick_ms = _require_num(root, "tickMs", "root", min_val=0.0, strict_min=True)
    input_buffer_ms = _require_num(root, "inputBufferMs", "root", min_val=0.0)
    swap_duration_ms = _require_num(root, "swapDurationMs", "root", min_val=0.0, strict_min=True)
    auto_holster_ms = _require_num(root, "autoHolsterMs", "root", min_val=0.0, strict_min=True)
    roll_iframe_ticks = _require_int(root, "rollIFrameTicks", "root", min_val=0)
    tick_sec = _ms_to_sec(tick_ms)

    timing = {
        "TickSec": tick_sec,
        "InputBufferSec": _ms_to_sec(input_buffer_ms),
        "SwapDurationSec": _ms_to_sec(swap_duration_ms),
        "AutoHolsterSec": _ms_to_sec(auto_holster_ms),
        "RollIFrameTicks": roll_iframe_ticks,
        "RollIFrameSec": roll_iframe_ticks * tick_sec,
    }

    fighter_raw = _require_dict(
        root["fighter"],
        "fighter",
        {"maxHp", "regenDelayMs", "regenPerTick", "nonlethalRecoveryMs", "hurtDurationMs"},
    )
    regen_per_tick = _require_int(fighter_raw, "regenPerTick", "fighter", min_val=0)
    fighter = {
        "MaxHp": _require_int(fighter_raw, "maxHp", "fighter", min_val=1),
        "RegenDelaySec": _ms_to_sec(_require_num(fighter_raw, "regenDelayMs", "fighter", min_val=0.0)),
        "RegenPerTick": regen_per_tick,
        "RegenPerSec": regen_per_tick / tick_sec,
        "NonlethalRecoverySec": _ms_to_sec(_require_num(fighter_raw, "nonlethalRecoveryMs", "fighter", min_val=0.0)),
        "HurtDurationSec": _ms_to_sec(_require_num(fighter_raw, "hurtDurationMs", "fighter", min_val=0.0)),
    }

    target_raw = _require_dict(
        root["target"],
        "target",
        {
            "maxHp",
            "respawnMs",
            "engageTimeoutMs",
            "pulseCooldownMs",
            "pulseDamage",
            "exposedMultiplier",
            "quietHealDelayMs",
            "disengageHealPerTick",
        },
    )
    disengage_heal_per_tick = _require_int(target_raw, "disengageHealPerTick", "target", min_val=0)
    target = {
        "MaxHp": _require_int(target_raw, "maxHp", "target", min_val=1),
        "RespawnSec": _ms_to_sec(_require_num(target_raw, "respawnMs", "target", min_val=0.0)),
        "EngageTimeoutSec": _ms_to_sec(_require_num(target_raw, "engageTimeoutMs", "target", min_val=0.0, strict_min=True)),
        "PulseCooldownSec": _ms_to_sec(_require_num(target_raw, "pulseCooldownMs", "target", min_val=0.0)),
        "PulseDamage": _require_int(target_raw, "pulseDamage", "target", min_val=0),
        "ExposedMultiplier": _require_num(target_raw, "exposedMultiplier", "target", min_val=1.0),
        "QuietHealDelaySec": _ms_to_sec(_require_num(target_raw, "quietHealDelayMs", "target", min_val=0.0)),
        "DisengageHealPerTick": disengage_heal_per_tick,
        "DisengageHealPerSec": disengage_heal_per_tick / tick_sec,
    }

    weapons_raw = _require_dict(root["weapons"], "weapons", {"spear", "bow"})

    # ---- Spear & Kinetic Shield ----
    spear_raw = _require_dict(
        weapons_raw["spear"],
        "weapons.spear",
        {"name", "role", "comboResetMs", "guard", "combo", "skills"},
    )
    guard_raw = _require_dict(
        spear_raw["guard"],
        "weapons.spear.guard",
        {"raiseMs", "damageMultiplier", "blockChargeGain"},
    )
    spear = {
        "Name": _require_str(spear_raw, "name", "weapons.spear"),
        "Role": _require_str(spear_raw, "role", "weapons.spear"),
        "ComboResetSec": _ms_to_sec(_require_num(spear_raw, "comboResetMs", "weapons.spear", min_val=0.0, strict_min=True)),
        "Guard": {
            "RaiseSec": _ms_to_sec(_require_num(guard_raw, "raiseMs", "weapons.spear.guard", min_val=0.0)),
            "DamageMultiplier": _require_num(guard_raw, "damageMultiplier", "weapons.spear.guard", min_val=0.0, max_val=1.0),
            "BlockChargeGain": _require_int(guard_raw, "blockChargeGain", "weapons.spear.guard", min_val=0),
        },
    }

    moves: dict[str, dict[str, Any]] = {
        "None": _blank_move("None", "None", b_bow=False, skill_slot=-1),
    }

    combo_raw = spear_raw["combo"]
    if not isinstance(combo_raw, list) or len(combo_raw) != len(EXPECTED_COMBO_ACTIONS):
        raise ValidationError(f"weapons.spear.combo: expected {len(EXPECTED_COMBO_ACTIONS)} entries")
    for idx, expected_action in enumerate(EXPECTED_COMBO_ACTIONS):
        path = f"weapons.spear.combo[{idx}]"
        entry = _require_dict(
            combo_raw[idx],
            path,
            {"action", "damage", "reach", "halfAngle", "windupMs", "activeMs", "recoveryMs", "chainMs", "chargeGain"},
        )
        action_id = _require_str(entry, "action", path)
        if action_id != expected_action:
            raise ValidationError(f"{path}.action: expected '{expected_action}', got '{action_id}'")
        windup_sec = _ms_to_sec(_require_num(entry, "windupMs", path, min_val=0.0))
        active_sec = _ms_to_sec(_require_num(entry, "activeMs", path, min_val=0.0, strict_min=True))
        recovery_sec = _ms_to_sec(_require_num(entry, "recoveryMs", path, min_val=0.0))
        chain_sec = _ms_to_sec(_require_num(entry, "chainMs", path, min_val=0.0))
        enum_name = f"Thrust{idx + 1}"
        move = _blank_move(enum_name, COMBO_DISPLAY_NAMES[action_id], b_bow=False, skill_slot=-1)
        move.update(
            {
                "Damage": _require_int(entry, "damage", path, min_val=0),
                "WindupSec": windup_sec,
                "ActiveSec": active_sec,
                "RecoveryStartSec": windup_sec + active_sec,
                "RecoverySec": recovery_sec,
                "DurationSec": windup_sec + active_sec + recovery_sec,
                "ChainSec": chain_sec,
                "ReachCm": _m_to_cm(_require_num(entry, "reach", path, min_val=0.0, strict_min=True)),
                "HalfAngleDeg": _rad_to_deg(_require_num(entry, "halfAngle", path, min_val=0.0, max_val=math.pi, strict_min=True)),
                "ChargeGain": _require_int(entry, "chargeGain", path, min_val=0),
            }
        )
        moves[enum_name] = move

    spear_skills_raw = spear_raw["skills"]
    if not isinstance(spear_skills_raw, list) or len(spear_skills_raw) != len(EXPECTED_SPEAR_SKILLS):
        raise ValidationError(f"weapons.spear.skills: expected {len(EXPECTED_SPEAR_SKILLS)} entries")

    # Slot 0: Shock Lunge
    lunge_raw = _require_dict(
        spear_skills_raw[0],
        "weapons.spear.skills[0]",
        {"name", "action", "cooldownMs", "damage", "reach", "halfAngle", "windupMs", "activeMs", "recoveryMs", "chargeGain"},
    )
    if _require_str(lunge_raw, "action", "weapons.spear.skills[0]") != "lunge":
        raise ValidationError("weapons.spear.skills[0].action: expected 'lunge'")
    lunge_windup = _ms_to_sec(_require_num(lunge_raw, "windupMs", "weapons.spear.skills[0]", min_val=0.0))
    lunge_active = _ms_to_sec(_require_num(lunge_raw, "activeMs", "weapons.spear.skills[0]", min_val=0.0, strict_min=True))
    lunge_recovery = _ms_to_sec(_require_num(lunge_raw, "recoveryMs", "weapons.spear.skills[0]", min_val=0.0))
    moves["Lunge"] = _blank_move("Lunge", _require_str(lunge_raw, "name", "weapons.spear.skills[0]"), b_bow=False, skill_slot=0)
    moves["Lunge"].update(
        {
            "Damage": _require_int(lunge_raw, "damage", "weapons.spear.skills[0]", min_val=0),
            "CooldownSec": _ms_to_sec(_require_num(lunge_raw, "cooldownMs", "weapons.spear.skills[0]", min_val=0.0)),
            "WindupSec": lunge_windup,
            "ActiveSec": lunge_active,
            "RecoveryStartSec": lunge_windup + lunge_active,
            "RecoverySec": lunge_recovery,
            "DurationSec": lunge_windup + lunge_active + lunge_recovery,
            "ReachCm": _m_to_cm(_require_num(lunge_raw, "reach", "weapons.spear.skills[0]", min_val=0.0, strict_min=True)),
            "HalfAngleDeg": _rad_to_deg(
                _require_num(lunge_raw, "halfAngle", "weapons.spear.skills[0]", min_val=0.0, max_val=math.pi, strict_min=True)
            ),
            "ChargeGain": _require_int(lunge_raw, "chargeGain", "weapons.spear.skills[0]", min_val=0),
        }
    )

    # Slot 1: Pulse Taunt
    taunt_raw = _require_dict(
        spear_skills_raw[1],
        "weapons.spear.skills[1]",
        {"name", "action", "cooldownMs", "damage", "radius", "windupMs", "activeMs", "recoveryMs", "shieldMs", "chargeGain"},
    )
    if _require_str(taunt_raw, "action", "weapons.spear.skills[1]") != "taunt":
        raise ValidationError("weapons.spear.skills[1].action: expected 'taunt'")
    taunt_windup = _ms_to_sec(_require_num(taunt_raw, "windupMs", "weapons.spear.skills[1]", min_val=0.0))
    taunt_active = _ms_to_sec(_require_num(taunt_raw, "activeMs", "weapons.spear.skills[1]", min_val=0.0, strict_min=True))
    taunt_recovery = _ms_to_sec(_require_num(taunt_raw, "recoveryMs", "weapons.spear.skills[1]", min_val=0.0))
    moves["Taunt"] = _blank_move("Taunt", _require_str(taunt_raw, "name", "weapons.spear.skills[1]"), b_bow=False, skill_slot=1)
    moves["Taunt"].update(
        {
            "Damage": _require_int(taunt_raw, "damage", "weapons.spear.skills[1]", min_val=0),
            "CooldownSec": _ms_to_sec(_require_num(taunt_raw, "cooldownMs", "weapons.spear.skills[1]", min_val=0.0)),
            "WindupSec": taunt_windup,
            "ActiveSec": taunt_active,
            "RecoveryStartSec": taunt_windup + taunt_active,
            "RecoverySec": taunt_recovery,
            "DurationSec": taunt_windup + taunt_active + taunt_recovery,
            "RadiusCm": _m_to_cm(_require_num(taunt_raw, "radius", "weapons.spear.skills[1]", min_val=0.0, strict_min=True)),
            "ChargeGain": _require_int(taunt_raw, "chargeGain", "weapons.spear.skills[1]", min_val=0),
            "ShieldSec": _ms_to_sec(_require_num(taunt_raw, "shieldMs", "weapons.spear.skills[1]", min_val=0.0, strict_min=True)),
        }
    )

    # Slot 2: Arc Slam
    slam_raw = _require_dict(
        spear_skills_raw[2],
        "weapons.spear.skills[2]",
        {
            "name",
            "action",
            "cooldownMs",
            "damage",
            "empoweredChargeCost",
            "empoweredBonusDamage",
            "reach",
            "halfAngle",
            "windupMs",
            "activeMs",
            "recoveryMs",
            "exposedMs",
            "staggerDelayMs",
            "chargeGain",
        },
    )
    if _require_str(slam_raw, "action", "weapons.spear.skills[2]") != "slam":
        raise ValidationError("weapons.spear.skills[2].action: expected 'slam'")
    slam_windup = _ms_to_sec(_require_num(slam_raw, "windupMs", "weapons.spear.skills[2]", min_val=0.0))
    slam_active = _ms_to_sec(_require_num(slam_raw, "activeMs", "weapons.spear.skills[2]", min_val=0.0, strict_min=True))
    slam_recovery = _ms_to_sec(_require_num(slam_raw, "recoveryMs", "weapons.spear.skills[2]", min_val=0.0))
    moves["Slam"] = _blank_move("Slam", _require_str(slam_raw, "name", "weapons.spear.skills[2]"), b_bow=False, skill_slot=2)
    moves["Slam"].update(
        {
            "Damage": _require_int(slam_raw, "damage", "weapons.spear.skills[2]", min_val=0),
            "CooldownSec": _ms_to_sec(_require_num(slam_raw, "cooldownMs", "weapons.spear.skills[2]", min_val=0.0)),
            "WindupSec": slam_windup,
            "ActiveSec": slam_active,
            "RecoveryStartSec": slam_windup + slam_active,
            "RecoverySec": slam_recovery,
            "DurationSec": slam_windup + slam_active + slam_recovery,
            "ReachCm": _m_to_cm(_require_num(slam_raw, "reach", "weapons.spear.skills[2]", min_val=0.0, strict_min=True)),
            "HalfAngleDeg": _rad_to_deg(
                _require_num(slam_raw, "halfAngle", "weapons.spear.skills[2]", min_val=0.0, max_val=math.pi, strict_min=True)
            ),
            "ChargeGain": _require_int(slam_raw, "chargeGain", "weapons.spear.skills[2]", min_val=0),
            "EmpoweredChargeCost": _require_int(slam_raw, "empoweredChargeCost", "weapons.spear.skills[2]", min_val=0),
            "EmpoweredBonusDamage": _require_int(slam_raw, "empoweredBonusDamage", "weapons.spear.skills[2]", min_val=0),
            "ExposedSec": _ms_to_sec(_require_num(slam_raw, "exposedMs", "weapons.spear.skills[2]", min_val=0.0)),
            "StaggerDelaySec": _ms_to_sec(_require_num(slam_raw, "staggerDelayMs", "weapons.spear.skills[2]", min_val=0.0)),
        }
    )

    # Slot 3: Aegis Dome
    dome_raw = _require_dict(
        spear_skills_raw[3],
        "weapons.spear.skills[3]",
        {"name", "action", "cooldownMs", "radius", "durationMs", "windupMs", "activeMs", "recoveryMs"},
    )
    if _require_str(dome_raw, "action", "weapons.spear.skills[3]") != "dome":
        raise ValidationError("weapons.spear.skills[3].action: expected 'dome'")
    dome_windup = _ms_to_sec(_require_num(dome_raw, "windupMs", "weapons.spear.skills[3]", min_val=0.0))
    dome_active = _ms_to_sec(_require_num(dome_raw, "activeMs", "weapons.spear.skills[3]", min_val=0.0, strict_min=True))
    dome_recovery = _ms_to_sec(_require_num(dome_raw, "recoveryMs", "weapons.spear.skills[3]", min_val=0.0))
    moves["Dome"] = _blank_move("Dome", _require_str(dome_raw, "name", "weapons.spear.skills[3]"), b_bow=False, skill_slot=3)
    moves["Dome"].update(
        {
            "CooldownSec": _ms_to_sec(_require_num(dome_raw, "cooldownMs", "weapons.spear.skills[3]", min_val=0.0)),
            "WindupSec": dome_windup,
            "ActiveSec": dome_active,
            "RecoveryStartSec": dome_windup + dome_active,
            "RecoverySec": dome_recovery,
            "DurationSec": dome_windup + dome_active + dome_recovery,
            "RadiusCm": _m_to_cm(_require_num(dome_raw, "radius", "weapons.spear.skills[3]", min_val=0.0, strict_min=True)),
            "FieldDurationSec": _ms_to_sec(_require_num(dome_raw, "durationMs", "weapons.spear.skills[3]", min_val=0.0, strict_min=True)),
        }
    )

    # ---- Hunter Bow ----
    bow_raw = _require_dict(weapons_raw["bow"], "weapons.bow", {"name", "role", "draw", "skills"})
    draw_raw = _require_dict(
        bow_raw["draw"],
        "weapons.bow.draw",
        {
            "fullDrawMs",
            "minTapDraw",
            "minDamage",
            "maxDamage",
            "minSpeed",
            "maxSpeed",
            "weakMultiplier",
            "zoomWeakMultiplier",
            "looseDurationMs",
            "looseRecoveryStartMs",
        },
    )
    min_dmg = _require_int(draw_raw, "minDamage", "weapons.bow.draw", min_val=0)
    max_dmg = _require_int(draw_raw, "maxDamage", "weapons.bow.draw", min_val=0)
    if min_dmg > max_dmg:
        raise ValidationError(f"weapons.bow.draw: minDamage ({min_dmg}) > maxDamage ({max_dmg})")
    min_speed = _m_to_cm(_require_num(draw_raw, "minSpeed", "weapons.bow.draw", min_val=0.0, strict_min=True))
    max_speed = _m_to_cm(_require_num(draw_raw, "maxSpeed", "weapons.bow.draw", min_val=0.0, strict_min=True))
    if min_speed > max_speed:
        raise ValidationError(f"weapons.bow.draw: minSpeed ({min_speed}) > maxSpeed ({max_speed})")
    loose_dur = _ms_to_sec(_require_num(draw_raw, "looseDurationMs", "weapons.bow.draw", min_val=0.0, strict_min=True))
    loose_rec_start = _ms_to_sec(_require_num(draw_raw, "looseRecoveryStartMs", "weapons.bow.draw", min_val=0.0))
    if loose_rec_start > loose_dur:
        raise ValidationError("weapons.bow.draw: looseRecoveryStartMs > looseDurationMs")

    bow = {
        "Name": _require_str(bow_raw, "name", "weapons.bow"),
        "Role": _require_str(bow_raw, "role", "weapons.bow"),
        "Draw": {
            "FullDrawSec": _ms_to_sec(_require_num(draw_raw, "fullDrawMs", "weapons.bow.draw", min_val=0.0, strict_min=True)),
            "MinTapDraw": _require_num(draw_raw, "minTapDraw", "weapons.bow.draw", min_val=0.0, max_val=1.0, strict_min=True, strict_max=True),
            "MinDamage": min_dmg,
            "MaxDamage": max_dmg,
            "MinSpeedCmPerSec": min_speed,
            "MaxSpeedCmPerSec": max_speed,
            "WeakMultiplier": _require_num(draw_raw, "weakMultiplier", "weapons.bow.draw", min_val=1.0),
            "ZoomWeakMultiplier": _require_num(draw_raw, "zoomWeakMultiplier", "weapons.bow.draw", min_val=1.0),
            "LooseDurationSec": loose_dur,
            "LooseRecoveryStartSec": loose_rec_start,
        },
    }

    moves["Arrow"] = _blank_move("Arrow", "Arrow", b_bow=True, skill_slot=-1)
    moves["Arrow"].update(
        {
            "Damage": max_dmg,
            "ActiveSec": loose_rec_start,
            "RecoveryStartSec": loose_rec_start,
            "RecoverySec": loose_dur - loose_rec_start,
            "DurationSec": loose_dur,
            "SpeedCmPerSec": max_speed,
            "ProjectileCount": 1,
        }
    )

    bow_skills_raw = bow_raw["skills"]
    if not isinstance(bow_skills_raw, list) or len(bow_skills_raw) != len(EXPECTED_BOW_SKILLS):
        raise ValidationError(f"weapons.bow.skills: expected {len(EXPECTED_BOW_SKILLS)} entries")

    # Slot 0: Fire Arrow
    fire_raw = _require_dict(
        bow_skills_raw[0],
        "weapons.bow.skills[0]",
        {"name", "action", "cooldownMs", "damage", "speed", "durationMs", "recoveryStartMs", "burnDamage", "burnIntervalMs", "burnTicks"},
    )
    if _require_str(fire_raw, "action", "weapons.bow.skills[0]") != "fire":
        raise ValidationError("weapons.bow.skills[0].action: expected 'fire'")
    fire_dur = _ms_to_sec(_require_num(fire_raw, "durationMs", "weapons.bow.skills[0]", min_val=0.0, strict_min=True))
    fire_rec_start = _ms_to_sec(_require_num(fire_raw, "recoveryStartMs", "weapons.bow.skills[0]", min_val=0.0))
    if fire_rec_start > fire_dur:
        raise ValidationError("weapons.bow.skills[0]: recoveryStartMs > durationMs")
    moves["Fire"] = _blank_move("Fire", _require_str(fire_raw, "name", "weapons.bow.skills[0]"), b_bow=True, skill_slot=0)
    moves["Fire"].update(
        {
            "Damage": _require_int(fire_raw, "damage", "weapons.bow.skills[0]", min_val=0),
            "CooldownSec": _ms_to_sec(_require_num(fire_raw, "cooldownMs", "weapons.bow.skills[0]", min_val=0.0)),
            "ActiveSec": fire_rec_start,
            "RecoveryStartSec": fire_rec_start,
            "RecoverySec": fire_dur - fire_rec_start,
            "DurationSec": fire_dur,
            "SpeedCmPerSec": _m_to_cm(_require_num(fire_raw, "speed", "weapons.bow.skills[0]", min_val=0.0, strict_min=True)),
            "BurnDamage": _require_int(fire_raw, "burnDamage", "weapons.bow.skills[0]", min_val=0),
            "BurnIntervalSec": _ms_to_sec(_require_num(fire_raw, "burnIntervalMs", "weapons.bow.skills[0]", min_val=0.0, strict_min=True)),
            "BurnTicks": _require_int(fire_raw, "burnTicks", "weapons.bow.skills[0]", min_val=0),
            "ProjectileCount": 1,
        }
    )

    # Slot 1: Frost Arrow
    frost_raw = _require_dict(
        bow_skills_raw[1],
        "weapons.bow.skills[1]",
        {"name", "action", "cooldownMs", "damage", "speed", "durationMs", "recoveryStartMs", "exposedMs", "chillDelayMs"},
    )
    if _require_str(frost_raw, "action", "weapons.bow.skills[1]") != "frost":
        raise ValidationError("weapons.bow.skills[1].action: expected 'frost'")
    frost_dur = _ms_to_sec(_require_num(frost_raw, "durationMs", "weapons.bow.skills[1]", min_val=0.0, strict_min=True))
    frost_rec_start = _ms_to_sec(_require_num(frost_raw, "recoveryStartMs", "weapons.bow.skills[1]", min_val=0.0))
    if frost_rec_start > frost_dur:
        raise ValidationError("weapons.bow.skills[1]: recoveryStartMs > durationMs")
    moves["Frost"] = _blank_move("Frost", _require_str(frost_raw, "name", "weapons.bow.skills[1]"), b_bow=True, skill_slot=1)
    moves["Frost"].update(
        {
            "Damage": _require_int(frost_raw, "damage", "weapons.bow.skills[1]", min_val=0),
            "CooldownSec": _ms_to_sec(_require_num(frost_raw, "cooldownMs", "weapons.bow.skills[1]", min_val=0.0)),
            "ActiveSec": frost_rec_start,
            "RecoveryStartSec": frost_rec_start,
            "RecoverySec": frost_dur - frost_rec_start,
            "DurationSec": frost_dur,
            "SpeedCmPerSec": _m_to_cm(_require_num(frost_raw, "speed", "weapons.bow.skills[1]", min_val=0.0, strict_min=True)),
            "ExposedSec": _ms_to_sec(_require_num(frost_raw, "exposedMs", "weapons.bow.skills[1]", min_val=0.0)),
            "ChillDelaySec": _ms_to_sec(_require_num(frost_raw, "chillDelayMs", "weapons.bow.skills[1]", min_val=0.0)),
            "ProjectileCount": 1,
        }
    )

    # Slot 2: Tearblast Shot
    tear_raw = _require_dict(
        bow_skills_raw[2],
        "weapons.bow.skills[2]",
        {
            "name",
            "action",
            "cooldownMs",
            "damage",
            "blastDamage",
            "blastDelayMs",
            "speed",
            "durationMs",
            "recoveryStartMs",
            "exposedMs",
            "staggerDelayMs",
        },
    )
    if _require_str(tear_raw, "action", "weapons.bow.skills[2]") != "tear":
        raise ValidationError("weapons.bow.skills[2].action: expected 'tear'")
    tear_dur = _ms_to_sec(_require_num(tear_raw, "durationMs", "weapons.bow.skills[2]", min_val=0.0, strict_min=True))
    tear_rec_start = _ms_to_sec(_require_num(tear_raw, "recoveryStartMs", "weapons.bow.skills[2]", min_val=0.0))
    if tear_rec_start > tear_dur:
        raise ValidationError("weapons.bow.skills[2]: recoveryStartMs > durationMs")
    moves["Tear"] = _blank_move("Tear", _require_str(tear_raw, "name", "weapons.bow.skills[2]"), b_bow=True, skill_slot=2)
    moves["Tear"].update(
        {
            "Damage": _require_int(tear_raw, "damage", "weapons.bow.skills[2]", min_val=0),
            "CooldownSec": _ms_to_sec(_require_num(tear_raw, "cooldownMs", "weapons.bow.skills[2]", min_val=0.0)),
            "ActiveSec": tear_rec_start,
            "RecoveryStartSec": tear_rec_start,
            "RecoverySec": tear_dur - tear_rec_start,
            "DurationSec": tear_dur,
            "SpeedCmPerSec": _m_to_cm(_require_num(tear_raw, "speed", "weapons.bow.skills[2]", min_val=0.0, strict_min=True)),
            "ExposedSec": _ms_to_sec(_require_num(tear_raw, "exposedMs", "weapons.bow.skills[2]", min_val=0.0)),
            "StaggerDelaySec": _ms_to_sec(_require_num(tear_raw, "staggerDelayMs", "weapons.bow.skills[2]", min_val=0.0)),
            "BlastDamage": _require_int(tear_raw, "blastDamage", "weapons.bow.skills[2]", min_val=0),
            "BlastDelaySec": _ms_to_sec(_require_num(tear_raw, "blastDelayMs", "weapons.bow.skills[2]", min_val=0.0)),
            "ProjectileCount": 1,
        }
    )

    # Slot 3: Volley Rain
    volley_raw = _require_dict(
        bow_skills_raw[3],
        "weapons.bow.skills[3]",
        {"name", "action", "cooldownMs", "damage", "speeds", "yawOffsets", "pitchOffsets", "durationMs", "recoveryStartMs"},
    )
    if _require_str(volley_raw, "action", "weapons.bow.skills[3]") != "volley":
        raise ValidationError("weapons.bow.skills[3].action: expected 'volley'")
    volley_dur = _ms_to_sec(_require_num(volley_raw, "durationMs", "weapons.bow.skills[3]", min_val=0.0, strict_min=True))
    volley_rec_start = _ms_to_sec(_require_num(volley_raw, "recoveryStartMs", "weapons.bow.skills[3]", min_val=0.0))
    if volley_rec_start > volley_dur:
        raise ValidationError("weapons.bow.skills[3]: recoveryStartMs > durationMs")
    half_pi = math.pi * 0.5
    volley_speeds = _require_num_list(volley_raw, "speeds", "weapons.bow.skills[3]", 3, min_val=0.0, strict_min=True)
    volley_yaws = _require_num_list(volley_raw, "yawOffsets", "weapons.bow.skills[3]", 3, min_val=-half_pi, max_val=half_pi)
    volley_pitches = _require_num_list(volley_raw, "pitchOffsets", "weapons.bow.skills[3]", 3, min_val=-half_pi, max_val=half_pi)
    volley_shots = [
        {
            "SpeedCmPerSec": _m_to_cm(volley_speeds[i]),
            "YawOffsetDeg": _rad_to_deg(volley_yaws[i]),
            "PitchOffsetDeg": _rad_to_deg(volley_pitches[i]),
        }
        for i in range(3)
    ]
    moves["Volley"] = _blank_move("Volley", _require_str(volley_raw, "name", "weapons.bow.skills[3]"), b_bow=True, skill_slot=3)
    moves["Volley"].update(
        {
            "Damage": _require_int(volley_raw, "damage", "weapons.bow.skills[3]", min_val=0),
            "CooldownSec": _ms_to_sec(_require_num(volley_raw, "cooldownMs", "weapons.bow.skills[3]", min_val=0.0)),
            "ActiveSec": volley_rec_start,
            "RecoveryStartSec": volley_rec_start,
            "RecoverySec": volley_dur - volley_rec_start,
            "DurationSec": volley_dur,
            "SpeedCmPerSec": volley_shots[0]["SpeedCmPerSec"],
            "ProjectileCount": 3,
        }
    )

    return {
        "Timing": timing,
        "Fighter": fighter,
        "Target": target,
        "Spear": spear,
        "Bow": bow,
        "VolleyShots": volley_shots,
        "Moves": [moves[action] for action in ACTION_ORDER],
    }


def _blank_move(action: str, name: str, *, b_bow: bool, skill_slot: int) -> dict[str, Any]:
    return {
        "Action": action,
        "Name": name,
        "bBow": b_bow,
        "SkillSlot": skill_slot,
        "Damage": 0,
        "CooldownSec": 0.0,
        "WindupSec": 0.0,
        "ActiveSec": 0.0,
        "RecoveryStartSec": 0.0,
        "RecoverySec": 0.0,
        "DurationSec": 0.0,
        "ChainSec": 0.0,
        "ReachCm": 0.0,
        "HalfAngleDeg": 0.0,
        "RadiusCm": 0.0,
        "SpeedCmPerSec": 0.0,
        "ChargeGain": 0,
        "EmpoweredChargeCost": 0,
        "EmpoweredBonusDamage": 0,
        "ShieldSec": 0.0,
        "FieldDurationSec": 0.0,
        "ExposedSec": 0.0,
        "StaggerDelaySec": 0.0,
        "ChillDelaySec": 0.0,
        "BurnDamage": 0,
        "BurnIntervalSec": 0.0,
        "BurnTicks": 0,
        "BlastDamage": 0,
        "BlastDelaySec": 0.0,
        "ProjectileCount": 0,
    }


def _render_move(m: dict[str, Any]) -> str:
    b_bow = "true" if m["bBow"] else "false"
    lines = [
        f"\t// {m['Action']}",
        "\tFCalMove{",
        f"\t\t.Action = ECalAction::{m['Action']}, .Name = {_cpp_text(m['Name'])}, .bBow = {b_bow}, .SkillSlot = {m['SkillSlot']},",
        (
            f"\t\t.Damage = {m['Damage']}, .CooldownSec = {_fmt_float(m['CooldownSec'])}, "
            f".WindupSec = {_fmt_float(m['WindupSec'])}, .ActiveSec = {_fmt_float(m['ActiveSec'])},"
        ),
        (
            f"\t\t.RecoveryStartSec = {_fmt_float(m['RecoveryStartSec'])}, .RecoverySec = {_fmt_float(m['RecoverySec'])}, "
            f".DurationSec = {_fmt_float(m['DurationSec'])}, .ChainSec = {_fmt_float(m['ChainSec'])},"
        ),
        (
            f"\t\t.ReachCm = {_fmt_float(m['ReachCm'])}, .HalfAngleDeg = {_fmt_float(m['HalfAngleDeg'])}, "
            f".RadiusCm = {_fmt_float(m['RadiusCm'])}, .SpeedCmPerSec = {_fmt_float(m['SpeedCmPerSec'])},"
        ),
        (
            f"\t\t.ChargeGain = {m['ChargeGain']}, .EmpoweredChargeCost = {m['EmpoweredChargeCost']}, "
            f".EmpoweredBonusDamage = {m['EmpoweredBonusDamage']},"
        ),
        (
            f"\t\t.ShieldSec = {_fmt_float(m['ShieldSec'])}, .FieldDurationSec = {_fmt_float(m['FieldDurationSec'])}, "
            f".ExposedSec = {_fmt_float(m['ExposedSec'])}, .StaggerDelaySec = {_fmt_float(m['StaggerDelaySec'])}, "
            f".ChillDelaySec = {_fmt_float(m['ChillDelaySec'])},"
        ),
        (
            f"\t\t.BurnDamage = {m['BurnDamage']}, .BurnIntervalSec = {_fmt_float(m['BurnIntervalSec'])}, "
            f".BurnTicks = {m['BurnTicks']}, .BlastDamage = {m['BlastDamage']}, "
            f".BlastDelaySec = {_fmt_float(m['BlastDelaySec'])}, .ProjectileCount = {m['ProjectileCount']},"
        ),
        "\t},",
    ]
    return "\n".join(lines)


def render_cpp(model: dict[str, Any]) -> str:
    t = model["Timing"]
    f = model["Fighter"]
    tg = model["Target"]
    sp = model["Spear"]
    gd = sp["Guard"]
    bw = model["Bow"]
    dr = bw["Draw"]
    vs = model["VolleyShots"]
    moves_cpp = "\n".join(_render_move(m) for m in model["Moves"])
    action_asserts = "\n".join(
        f"static_assert(GMoves[static_cast<uint8>(ECalAction::{action})].Action == ECalAction::{action});"
        for action in ACTION_ORDER
    )
    volley_rows = "\n".join(
        (
            f"\tFCalVolleyShot{{ .SpeedCmPerSec = {_fmt_float(shot['SpeedCmPerSec'])}, "
            f".YawOffsetDeg = {_fmt_float(shot['YawOffsetDeg'])}, "
            f".PitchOffsetDeg = {_fmt_float(shot['PitchOffsetDeg'])} }},"
        )
        for shot in vs
    )

    return f'''// AUTO-GENERATED FILE -- DO NOT EDIT BY HAND.
// Source: game/unreal/Calyx/Config/Weapons.json
// Generator: python game/unreal/scripts/weapon_data.py
// Freshness check: python game/unreal/scripts/weapon_data.py --check

#include "CalyxWeaponData.h"
#include "Calyx.h"

namespace
{{
constexpr FCalTiming GTiming{{
	.TickSec = {_fmt_float(t["TickSec"])},
	.InputBufferSec = {_fmt_float(t["InputBufferSec"])},
	.SwapDurationSec = {_fmt_float(t["SwapDurationSec"])},
	.AutoHolsterSec = {_fmt_float(t["AutoHolsterSec"])},
	.RollIFrameTicks = {t["RollIFrameTicks"]},
	.RollIFrameSec = {_fmt_float(t["RollIFrameSec"])},
}};

constexpr FCalFighter GFighter{{
	.MaxHp = {f["MaxHp"]},
	.RegenDelaySec = {_fmt_float(f["RegenDelaySec"])},
	.RegenPerTick = {f["RegenPerTick"]},
	.RegenPerSec = {_fmt_float(f["RegenPerSec"])},
	.NonlethalRecoverySec = {_fmt_float(f["NonlethalRecoverySec"])},
	.HurtDurationSec = {_fmt_float(f["HurtDurationSec"])},
}};

constexpr FCalTarget GTarget{{
	.MaxHp = {tg["MaxHp"]},
	.RespawnSec = {_fmt_float(tg["RespawnSec"])},
	.EngageTimeoutSec = {_fmt_float(tg["EngageTimeoutSec"])},
	.PulseCooldownSec = {_fmt_float(tg["PulseCooldownSec"])},
	.PulseDamage = {tg["PulseDamage"]},
	.ExposedMultiplier = {_fmt_float(tg["ExposedMultiplier"])},
	.QuietHealDelaySec = {_fmt_float(tg["QuietHealDelaySec"])},
	.DisengageHealPerTick = {tg["DisengageHealPerTick"]},
	.DisengageHealPerSec = {_fmt_float(tg["DisengageHealPerSec"])},
}};

constexpr FCalSpear GSpear{{
	.Name = {_cpp_text(sp["Name"])},
	.Role = {_cpp_text(sp["Role"])},
	.ComboResetSec = {_fmt_float(sp["ComboResetSec"])},
	.Guard = FCalGuard{{
		.RaiseSec = {_fmt_float(gd["RaiseSec"])},
		.DamageMultiplier = {_fmt_float(gd["DamageMultiplier"])},
		.BlockChargeGain = {gd["BlockChargeGain"]},
	}},
}};

constexpr FCalBow GBow{{
	.Name = {_cpp_text(bw["Name"])},
	.Role = {_cpp_text(bw["Role"])},
	.Draw = FCalBowDraw{{
		.FullDrawSec = {_fmt_float(dr["FullDrawSec"])},
		.MinTapDraw = {_fmt_float(dr["MinTapDraw"])},
		.MinDamage = {dr["MinDamage"]},
		.MaxDamage = {dr["MaxDamage"]},
		.MinSpeedCmPerSec = {_fmt_float(dr["MinSpeedCmPerSec"])},
		.MaxSpeedCmPerSec = {_fmt_float(dr["MaxSpeedCmPerSec"])},
		.WeakMultiplier = {_fmt_float(dr["WeakMultiplier"])},
		.ZoomWeakMultiplier = {_fmt_float(dr["ZoomWeakMultiplier"])},
		.LooseDurationSec = {_fmt_float(dr["LooseDurationSec"])},
		.LooseRecoveryStartSec = {_fmt_float(dr["LooseRecoveryStartSec"])},
	}},
}};

constexpr FCalVolleyShot GVolleyShots[CalyxWeapons::VolleyShotCount] = {{
{volley_rows}
}};

constexpr FCalVolleyShot GZeroVolleyShot{{}};

constexpr ECalAction GComboSteps[CalyxWeapons::ComboCount] = {{
	ECalAction::Thrust1,
	ECalAction::Thrust2,
	ECalAction::Thrust3,
}};

constexpr ECalAction GSpearSkills[CalyxWeapons::SkillSlotCount] = {{
	ECalAction::Lunge,
	ECalAction::Taunt,
	ECalAction::Slam,
	ECalAction::Dome,
}};

constexpr ECalAction GBowSkills[CalyxWeapons::SkillSlotCount] = {{
	ECalAction::Fire,
	ECalAction::Frost,
	ECalAction::Tear,
	ECalAction::Volley,
}};

constexpr FCalMove GMoves[CalyxWeapons::ActionCount] = {{
{moves_cpp}
}};

static_assert(UE_ARRAY_COUNT(GMoves) == CalyxWeapons::ActionCount);
static_assert(UE_ARRAY_COUNT(GComboSteps) == CalyxWeapons::ComboCount);
static_assert(UE_ARRAY_COUNT(GSpearSkills) == CalyxWeapons::SkillSlotCount);
static_assert(UE_ARRAY_COUNT(GBowSkills) == CalyxWeapons::SkillSlotCount);
static_assert(UE_ARRAY_COUNT(GVolleyShots) == CalyxWeapons::VolleyShotCount);
static_assert(GTiming.TickSec > 0.0f);
static_assert(GBow.Draw.MinDamage <= GBow.Draw.MaxDamage);
static_assert(GBow.Draw.MinSpeedCmPerSec <= GBow.Draw.MaxSpeedCmPerSec);
static_assert(GBow.Draw.MinTapDraw > 0.0f && GBow.Draw.MinTapDraw < 1.0f);
static_assert(GVolleyShots[0].SpeedCmPerSec == GMoves[static_cast<uint8>(ECalAction::Volley)].SpeedCmPerSec);
{action_asserts}

float NormalizedDrawT(float DrawAlpha, const TCHAR* CallerName)
{{
	if (!FMath::IsFinite(DrawAlpha))
	{{
		UE_LOG(LogCalyx, Warning, TEXT("%s: non-finite DrawAlpha; clamping to 0.0"), CallerName);
		DrawAlpha = 0.0f;
	}}
	const float Clamped = FMath::Clamp(FMath::Max(GBow.Draw.MinTapDraw, DrawAlpha), 0.0f, 1.0f);
	const float Denom = FMath::Max(1e-6f, 1.0f - GBow.Draw.MinTapDraw);
	return FMath::Clamp((Clamped - GBow.Draw.MinTapDraw) / Denom, 0.0f, 1.0f);
}}
}}

namespace CalyxWeapons
{{
bool IsValid(ECalAction Action)
{{
	return static_cast<uint8>(Action) < static_cast<uint8>(ActionCount);
}}

const FCalMove& Get(ECalAction Action)
{{
	const uint8 Index = static_cast<uint8>(Action);
	if (Index >= static_cast<uint8>(ActionCount))
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Get: invalid ECalAction (%u); returning None"), static_cast<uint32>(Index));
		return GMoves[0];
	}}
	return GMoves[Index];
}}

ECalAction Skill(bool bBow, int32 Slot)
{{
	if (Slot < 0 || Slot >= SkillSlotCount)
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Skill: invalid slot %d for %s (expected 0..%d); returning None"), Slot, bBow ? TEXT("Bow") : TEXT("Spear"), SkillSlotCount - 1);
		return ECalAction::None;
	}}
	return bBow ? GBowSkills[Slot] : GSpearSkills[Slot];
}}

ECalAction ComboStep(int32 StepIndex)
{{
	if (StepIndex < 0 || StepIndex >= ComboCount)
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::ComboStep: invalid step %d (expected 0..%d); returning None"), StepIndex, ComboCount - 1);
		return ECalAction::None;
	}}
	return GComboSteps[StepIndex];
}}

bool IsBow(ECalAction Action)
{{
	const uint8 Index = static_cast<uint8>(Action);
	if (Index >= static_cast<uint8>(ActionCount))
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::IsBow: invalid ECalAction (%u); returning false"), static_cast<uint32>(Index));
		return false;
	}}
	return GMoves[Index].bBow;
}}

const FCalTiming& Timing()
{{
	return GTiming;
}}

const FCalFighter& Fighter()
{{
	return GFighter;
}}

const FCalTarget& Target()
{{
	return GTarget;
}}

const FCalSpear& Spear()
{{
	return GSpear;
}}

const FCalBow& Bow()
{{
	return GBow;
}}

const FCalBowDraw& Draw()
{{
	return GBow.Draw;
}}

TConstArrayView<FCalVolleyShot> VolleyShots()
{{
	return TConstArrayView<FCalVolleyShot>(GVolleyShots, VolleyShotCount);
}}

const FCalVolleyShot& VolleyShot(int32 Index)
{{
	if (Index < 0 || Index >= VolleyShotCount)
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::VolleyShot: invalid index %d (expected 0..%d); returning zeroed shot"), Index, VolleyShotCount - 1);
		return GZeroVolleyShot;
	}}
	return GVolleyShots[Index];
}}

int32 EvalDrawDamage(float DrawAlpha)
{{
	const float T = NormalizedDrawT(DrawAlpha, TEXT("CalyxWeapons::EvalDrawDamage"));
	const float Raw = static_cast<float>(GBow.Draw.MinDamage)
		+ static_cast<float>(GBow.Draw.MaxDamage - GBow.Draw.MinDamage) * T;
	return FMath::RoundToInt(Raw);
}}

float EvalDrawSpeedCmPerSec(float DrawAlpha)
{{
	const float T = NormalizedDrawT(DrawAlpha, TEXT("CalyxWeapons::EvalDrawSpeedCmPerSec"));
	return GBow.Draw.MinSpeedCmPerSec + (GBow.Draw.MaxSpeedCmPerSec - GBow.Draw.MinSpeedCmPerSec) * T;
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
    expected = render_cpp(model)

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
            print("Run: python game/unreal/scripts/weapon_data.py", file=sys.stderr)
            return 1
        print(f"OK: {output_path.name} is up to date with {input_path.name} ({len(model['Moves'])} actions).")
        return 0

    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(expected, encoding="utf-8", newline="\n")
    print(f"Wrote {output_path} ({len(model['Moves'])} actions, {len(expected)} bytes).")
    return 0


def run_check_baseline(input_path: Path, baseline_path: Path) -> int:
    local_data = load_json(input_path)
    base_data = load_json(baseline_path)
    if local_data == base_data:
        print(f"OK: {input_path} matches baseline {baseline_path} exactly.")
        return 0
    local_txt = json.dumps(local_data, indent=2, sort_keys=True).splitlines(keepends=True)
    base_txt = json.dumps(base_data, indent=2, sort_keys=True).splitlines(keepends=True)
    print(f"DRIFT: {input_path} differs from baseline {baseline_path}:", file=sys.stderr)
    sys.stderr.writelines(
        difflib.unified_diff(base_txt, local_txt, fromfile=str(baseline_path), tofile=str(input_path), n=2)
    )
    return 1


def run_self_test(input_path: Path, baseline_path: Path) -> int:
    """Runs offline unit tests covering unit conversions, validation errors, determinism, and --check."""
    raw = load_json(input_path)
    model = parse_and_validate(raw)

    # 1. Verify key conversions from baseline design numbers.
    assert math.isclose(model["Timing"]["TickSec"], 0.05)
    assert math.isclose(model["Timing"]["InputBufferSec"], 0.18)
    assert math.isclose(model["Timing"]["SwapDurationSec"], 0.5)
    assert math.isclose(model["Timing"]["AutoHolsterSec"], 5.0)
    assert model["Timing"]["RollIFrameTicks"] == 7
    assert math.isclose(model["Timing"]["RollIFrameSec"], 0.35)

    assert model["Fighter"]["MaxHp"] == 100
    assert math.isclose(model["Fighter"]["RegenPerSec"], 20.0)
    assert model["Target"]["MaxHp"] == 500
    assert math.isclose(model["Target"]["ExposedMultiplier"], 1.5)
    assert math.isclose(model["Target"]["DisengageHealPerSec"], 60.0)

    by_action = {m["Action"]: m for m in model["Moves"]}
    assert len(by_action) == 13
    assert math.isclose(by_action["Thrust1"]["ReachCm"], 270.0)
    assert math.isclose(by_action["Thrust1"]["HalfAngleDeg"], math.degrees(0.58))
    assert math.isclose(by_action["Thrust1"]["DurationSec"], 0.35)
    assert math.isclose(by_action["Thrust3"]["ChainSec"], 0.5)
    assert by_action["Slam"]["EmpoweredChargeCost"] == 30
    assert by_action["Slam"]["EmpoweredBonusDamage"] == 25
    assert math.isclose(by_action["Slam"]["ExposedSec"], 5.0)
    assert math.isclose(by_action["Slam"]["StaggerDelaySec"], 2.2)
    assert math.isclose(by_action["Taunt"]["RadiusCm"], 650.0)
    assert math.isclose(by_action["Taunt"]["ShieldSec"], 2.6)
    assert math.isclose(by_action["Dome"]["DurationSec"], 0.45)
    assert math.isclose(by_action["Dome"]["FieldDurationSec"], 3.5)
    assert math.isclose(by_action["Dome"]["RadiusCm"], 450.0)
    assert by_action["Arrow"]["Damage"] == 46
    assert math.isclose(by_action["Arrow"]["SpeedCmPerSec"], 4200.0)
    assert math.isclose(by_action["Arrow"]["RecoverySec"], 0.15)
    assert by_action["Fire"]["BurnDamage"] == 12
    assert math.isclose(by_action["Fire"]["BurnIntervalSec"], 0.75)
    assert by_action["Fire"]["BurnTicks"] == 4
    assert math.isclose(by_action["Frost"]["ExposedSec"], 6.0)
    assert math.isclose(by_action["Frost"]["ChillDelaySec"], 0.25)
    assert by_action["Tear"]["BlastDamage"] == 34
    assert math.isclose(by_action["Tear"]["BlastDelaySec"], 0.35)
    assert by_action["Volley"]["ProjectileCount"] == 3
    assert [round(s["SpeedCmPerSec"]) for s in model["VolleyShots"]] == [3800, 3500, 3200]
    assert math.isclose(model["VolleyShots"][1]["YawOffsetDeg"], math.degrees(0.025))
    assert math.isclose(model["VolleyShots"][2]["YawOffsetDeg"], math.degrees(-0.025))
    assert math.isclose(model["VolleyShots"][1]["PitchOffsetDeg"], math.degrees(0.01))

    # 2. Determinism check.
    cpp_a = render_cpp(model)
    cpp_b = render_cpp(parse_and_validate(copy.deepcopy(raw)))
    assert cpp_a == cpp_b, "Output is not deterministic"

    # 3. Round-trip generate + --check + stale detection in temp dir.
    with tempfile.TemporaryDirectory(prefix="calyx_weapon_data_") as tmp:
        tmp_dir = Path(tmp)
        tmp_in = tmp_dir / "Weapons.json"
        tmp_out = tmp_dir / "CalyxWeaponData.cpp"
        tmp_in.write_text(json.dumps(raw, indent=2), encoding="utf-8", newline="\n")
        assert run_generate(tmp_in, tmp_out, check_only=False) == 0
        assert run_generate(tmp_in, tmp_out, check_only=True) == 0
        # Mutate output -> --check must fail.
        tmp_out.write_text(tmp_out.read_text(encoding="utf-8") + "\n// stale\n", encoding="utf-8", newline="\n")
        assert run_generate(tmp_in, tmp_out, check_only=True) == 1
        # Regenerate -> --check passes again.
        assert run_generate(tmp_in, tmp_out, check_only=False) == 0
        assert run_generate(tmp_in, tmp_out, check_only=True) == 0
        # Mutate input tuning value -> --check must catch stale C++.
        mutated = copy.deepcopy(raw)
        mutated["weapons"]["spear"]["combo"][0]["damage"] = 99
        tmp_in.write_text(json.dumps(mutated, indent=2), encoding="utf-8", newline="\n")
        assert run_generate(tmp_in, tmp_out, check_only=True) == 1

    # 4. Invalid schema inputs must raise ValidationError.
    bad_cases: list[tuple[str, Any]] = []
    c1 = copy.deepcopy(raw)
    del c1["tickMs"]
    bad_cases.append(("missing tickMs", c1))

    c2 = copy.deepcopy(raw)
    c2["extraField"] = 123
    bad_cases.append(("unexpected root key", c2))

    c3 = copy.deepcopy(raw)
    c3["weapons"]["spear"]["combo"][0]["damage"] = True
    bad_cases.append(("bool as int", c3))

    c4 = copy.deepcopy(raw)
    c4["weapons"]["bow"]["draw"]["minTapDraw"] = 1.0
    bad_cases.append(("minTapDraw >= 1", c4))

    c5 = copy.deepcopy(raw)
    c5["weapons"]["bow"]["draw"]["minDamage"] = 50
    bad_cases.append(("minDamage > maxDamage", c5))

    c6 = copy.deepcopy(raw)
    c6["weapons"]["bow"]["skills"][3]["speeds"] = [38, 35]
    bad_cases.append(("volley wrong array len", c6))

    c7 = copy.deepcopy(raw)
    c7["weapons"]["spear"]["skills"][0]["action"] = "wrong"
    bad_cases.append(("wrong skill action id", c7))

    c8 = copy.deepcopy(raw)
    c8["weapons"]["bow"]["skills"][0]["recoveryStartMs"] = 999
    bad_cases.append(("recoveryStartMs > durationMs", c8))

    c9 = copy.deepcopy(raw)
    c9["weapons"]["spear"]["skills"][0]["name"] = "Bad\nName"
    bad_cases.append(("control char in string", c9))

    for label, case in bad_cases:
        try:
            parse_and_validate(case)
        except ValidationError:
            pass
        else:
            raise AssertionError(f"Expected ValidationError for case: {label}")

    # 5. Baseline parity check if baseline exists.
    if baseline_path.exists():
        assert run_check_baseline(input_path, baseline_path) == 0

    print(f"SELF-TEST OK: verified conversions, determinism, --check staleness, and {len(bad_cases)} invalid-input cases.")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate or verify CalyxWeaponData.cpp from Weapons.json.")
    parser.add_argument("--input", type=Path, default=DEFAULT_INPUT, help="Path to Unreal Weapons.json")
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT, help="Path to CalyxWeaponData.cpp")
    parser.add_argument("--baseline", type=Path, default=BASELINE_JSON, help="Path to shared baseline weapons.json")
    parser.add_argument("--check", action="store_true", help="Verify output is up to date without writing")
    parser.add_argument("--check-baseline", action="store_true", help="Compare input JSON against shared baseline JSON")
    parser.add_argument("--self-test", action="store_true", help="Run offline validation and staleness self-tests")
    args = parser.parse_args(argv)

    try:
        if args.self_test:
            return run_self_test(args.input, args.baseline)
        if args.check_baseline:
            return run_check_baseline(args.input, args.baseline)
        return run_generate(args.input, args.output, check_only=args.check)
    except ValidationError as exc:
        print(f"VALIDATION ERROR: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
