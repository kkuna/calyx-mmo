#!/usr/bin/env python3
"""Offline deterministic translator from Calyx/Config/Weapons.json to CalyxWeaponData.cpp.

Generates immutable, strongly typed C++20 constexpr tuning tables in native UE units
(cm, seconds, degrees, cm/s) with zero runtime JSON parsing.

Usage:
  python game/unreal/scripts/weapon_data.py                 # generate CalyxWeaponData.cpp
  python game/unreal/scripts/weapon_data.py --check         # fail non-zero if C++ is stale
  python game/unreal/scripts/weapon_data.py --check-baseline # show how the spear and bow differ from the old browser prototype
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

WEAPON_ORDER = ("Spear", "Bow", "Maul", "Pulse", "Mender")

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
    "MaulSwing",
    "MaulSmash",
    "Cleave",
    "Whirlwind",
    "Leap",
    "Overdrive",
    "PulseBolt",
    "PulseLob",
    "Blaze",
    "Tether",
    "Nova",
    "Beam",
    "MenderBolt",
    "HealBeam",
    "Circle",
    "Purge",
    "Mark",
    "Beacon",
)

ACTION_WEAPONS = {
    "None": "Spear",
    "Thrust1": "Spear",
    "Thrust2": "Spear",
    "Thrust3": "Spear",
    "Lunge": "Spear",
    "Taunt": "Spear",
    "Slam": "Spear",
    "Dome": "Spear",
    "Arrow": "Bow",
    "Fire": "Bow",
    "Frost": "Bow",
    "Tear": "Bow",
    "Volley": "Bow",
    "MaulSwing": "Maul",
    "MaulSmash": "Maul",
    "Cleave": "Maul",
    "Whirlwind": "Maul",
    "Leap": "Maul",
    "Overdrive": "Maul",
    "PulseBolt": "Pulse",
    "PulseLob": "Pulse",
    "Blaze": "Pulse",
    "Tether": "Pulse",
    "Nova": "Pulse",
    "Beam": "Pulse",
    "MenderBolt": "Mender",
    "HealBeam": "Mender",
    "Circle": "Mender",
    "Purge": "Mender",
    "Mark": "Mender",
    "Beacon": "Mender",
}

EXPECTED_COMBO_ACTIONS = ("thrust1", "thrust2", "thrust3")
EXPECTED_SPEAR_SKILLS = ("lunge", "taunt", "slam", "dome")
EXPECTED_BOW_SKILLS = ("fire", "frost", "tear", "volley")
EXPECTED_MAUL_SKILLS = ("cleave", "whirlwind", "leap", "overdrive")
EXPECTED_PULSE_SKILLS = ("blaze", "tether", "nova", "beam")
EXPECTED_MENDER_SKILLS = ("circle", "purge", "mark", "beacon")

COMBO_DISPLAY_NAMES = {
    "thrust1": "Thrust 1",
    "thrust2": "Thrust 2",
    "thrust3": "Thrust 3",
}


# FCalPacing's members in the order CalyxPacing.h declares them.
PACING_ORDER = (
    "AttackTimeScale",
    "SharedCooldownSec",
    "KeptPressSec",
    "FullDrawSec",
    "SnapDrawAt",
    "FullDrawAt",
    "SteadyDrawTimeScale",
    "SteadyWeakScale",
    "MeleeMoveShare",
    "CastMoveShare",
    "DrawnMoveShare",
    "ChargingMoveShare",
    "HealBeamMoveShare",
    "MeleeStepCm",
    "MeleeStepSpeedCmPerSec",
    "HeavyHitShare",
)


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


def _require_phase_timings(entry: dict[str, Any], path: str) -> tuple[float, float, float]:
    windup = _ms_to_sec(_require_num(entry, "windupMs", path, min_val=0.0))
    active = _ms_to_sec(_require_num(entry, "activeMs", path, min_val=0.0, strict_min=True))
    recovery = _ms_to_sec(_require_num(entry, "recoveryMs", path, min_val=0.0))
    return windup, active, recovery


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
            "pacing",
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

    pacing_raw = _require_dict(
        root["pacing"],
        "pacing",
        {
            "attackTimeScale",
            "sharedCooldownMs",
            "fullDrawAt",
            "steadyDrawTimeScale",
            "steadyWeakScale",
            "heavyHitShare",
            "moveShares",
            "meleeStep",
        },
    )
    shares_raw = _require_dict(pacing_raw["moveShares"], "pacing.moveShares", {"melee", "cast", "drawn", "charging", "healBeam"})
    step_raw = _require_dict(pacing_raw["meleeStep"], "pacing.meleeStep", {"distance", "speed"})
    # InputBufferSec, FullDrawSec and SnapDrawAt are filled from their own places in the file below.
    pacing = {
        "AttackTimeScale": _require_num(pacing_raw, "attackTimeScale", "pacing", min_val=0.25, max_val=4.0),
        "SharedCooldownSec": _ms_to_sec(_require_num(pacing_raw, "sharedCooldownMs", "pacing", min_val=0.0, max_val=10000.0)),
        "KeptPressSec": _ms_to_sec(input_buffer_ms),
        "FullDrawAt": _require_num(pacing_raw, "fullDrawAt", "pacing", min_val=0.0, max_val=1.0, strict_min=True),
        "SteadyDrawTimeScale": _require_num(pacing_raw, "steadyDrawTimeScale", "pacing", min_val=0.25, max_val=1.0),
        "SteadyWeakScale": _require_num(pacing_raw, "steadyWeakScale", "pacing", min_val=1.0, max_val=4.0),
        "HeavyHitShare": _require_num(pacing_raw, "heavyHitShare", "pacing", min_val=0.0, max_val=1.0, strict_min=True),
        "MeleeMoveShare": _require_num(shares_raw, "melee", "pacing.moveShares", min_val=0.0, max_val=1.0),
        "CastMoveShare": _require_num(shares_raw, "cast", "pacing.moveShares", min_val=0.0, max_val=1.0),
        "DrawnMoveShare": _require_num(shares_raw, "drawn", "pacing.moveShares", min_val=0.0, max_val=1.0),
        "ChargingMoveShare": _require_num(shares_raw, "charging", "pacing.moveShares", min_val=0.0, max_val=1.0),
        "HealBeamMoveShare": _require_num(shares_raw, "healBeam", "pacing.moveShares", min_val=0.0, max_val=1.0),
        "MeleeStepCm": _m_to_cm(_require_num(step_raw, "distance", "pacing.meleeStep", min_val=0.0, max_val=2.0)),
        "MeleeStepSpeedCmPerSec": _m_to_cm(_require_num(step_raw, "speed", "pacing.meleeStep", min_val=0.0, max_val=8.0, strict_min=True)),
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

    weapons_raw = _require_dict(root["weapons"], "weapons", {"spear", "bow", "maul", "pulse", "mender"})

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
        windup_sec, active_sec, recovery_sec = _require_phase_timings(entry, path)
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
    lunge_windup, lunge_active, lunge_recovery = _require_phase_timings(lunge_raw, "weapons.spear.skills[0]")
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
    taunt_windup, taunt_active, taunt_recovery = _require_phase_timings(taunt_raw, "weapons.spear.skills[1]")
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
    slam_windup, slam_active, slam_recovery = _require_phase_timings(slam_raw, "weapons.spear.skills[2]")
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
    dome_windup, dome_active, dome_recovery = _require_phase_timings(dome_raw, "weapons.spear.skills[3]")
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

    if bow["Draw"]["MinTapDraw"] >= pacing["FullDrawAt"]:
        raise ValidationError("weapons.bow.draw.minTapDraw: expected below pacing.fullDrawAt")
    pacing["FullDrawSec"] = bow["Draw"]["FullDrawSec"]
    pacing["SnapDrawAt"] = bow["Draw"]["MinTapDraw"]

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
        {"name", "action", "cooldownMs", "damage", "speed", "drawMs", "durationMs", "recoveryStartMs", "burnDamage", "burnIntervalMs", "burnTicks"},
    )
    if _require_str(fire_raw, "action", "weapons.bow.skills[0]") != "fire":
        raise ValidationError("weapons.bow.skills[0].action: expected 'fire'")
    fire_dur = _ms_to_sec(_require_num(fire_raw, "durationMs", "weapons.bow.skills[0]", min_val=0.0, strict_min=True))
    fire_rec_start = _ms_to_sec(_require_num(fire_raw, "recoveryStartMs", "weapons.bow.skills[0]", min_val=0.0))
    if fire_rec_start > fire_dur:
        raise ValidationError("weapons.bow.skills[0]: recoveryStartMs > durationMs")
    fire_draw = _ms_to_sec(_require_num(fire_raw, "drawMs", "weapons.bow.skills[0]", min_val=0.0))
    moves["Fire"] = _blank_move("Fire", _require_str(fire_raw, "name", "weapons.bow.skills[0]"), b_bow=True, skill_slot=0)
    moves["Fire"].update(
        {
            "Damage": _require_int(fire_raw, "damage", "weapons.bow.skills[0]", min_val=0),
            "CooldownSec": _ms_to_sec(_require_num(fire_raw, "cooldownMs", "weapons.bow.skills[0]", min_val=0.0)),
            "WindupSec": fire_draw,
            "ActiveSec": fire_rec_start,
            "RecoveryStartSec": fire_draw + fire_rec_start,
            "RecoverySec": fire_dur - fire_rec_start,
            "DurationSec": fire_draw + fire_dur,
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
        {"name", "action", "cooldownMs", "damage", "speed", "drawMs", "durationMs", "recoveryStartMs", "exposedMs", "chillDelayMs"},
    )
    if _require_str(frost_raw, "action", "weapons.bow.skills[1]") != "frost":
        raise ValidationError("weapons.bow.skills[1].action: expected 'frost'")
    frost_dur = _ms_to_sec(_require_num(frost_raw, "durationMs", "weapons.bow.skills[1]", min_val=0.0, strict_min=True))
    frost_rec_start = _ms_to_sec(_require_num(frost_raw, "recoveryStartMs", "weapons.bow.skills[1]", min_val=0.0))
    if frost_rec_start > frost_dur:
        raise ValidationError("weapons.bow.skills[1]: recoveryStartMs > durationMs")
    frost_draw = _ms_to_sec(_require_num(frost_raw, "drawMs", "weapons.bow.skills[1]", min_val=0.0))
    moves["Frost"] = _blank_move("Frost", _require_str(frost_raw, "name", "weapons.bow.skills[1]"), b_bow=True, skill_slot=1)
    moves["Frost"].update(
        {
            "Damage": _require_int(frost_raw, "damage", "weapons.bow.skills[1]", min_val=0),
            "CooldownSec": _ms_to_sec(_require_num(frost_raw, "cooldownMs", "weapons.bow.skills[1]", min_val=0.0)),
            "WindupSec": frost_draw,
            "ActiveSec": frost_rec_start,
            "RecoveryStartSec": frost_draw + frost_rec_start,
            "RecoverySec": frost_dur - frost_rec_start,
            "DurationSec": frost_draw + frost_dur,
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
            "drawMs",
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
    tear_draw = _ms_to_sec(_require_num(tear_raw, "drawMs", "weapons.bow.skills[2]", min_val=0.0))
    moves["Tear"] = _blank_move("Tear", _require_str(tear_raw, "name", "weapons.bow.skills[2]"), b_bow=True, skill_slot=2)
    moves["Tear"].update(
        {
            "Damage": _require_int(tear_raw, "damage", "weapons.bow.skills[2]", min_val=0),
            "CooldownSec": _ms_to_sec(_require_num(tear_raw, "cooldownMs", "weapons.bow.skills[2]", min_val=0.0)),
            "WindupSec": tear_draw,
            "ActiveSec": tear_rec_start,
            "RecoveryStartSec": tear_draw + tear_rec_start,
            "RecoverySec": tear_dur - tear_rec_start,
            "DurationSec": tear_draw + tear_dur,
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
        {"name", "action", "cooldownMs", "damage", "speeds", "yawOffsets", "pitchOffsets", "drawMs", "durationMs", "recoveryStartMs"},
    )
    if _require_str(volley_raw, "action", "weapons.bow.skills[3]") != "volley":
        raise ValidationError("weapons.bow.skills[3].action: expected 'volley'")
    volley_dur = _ms_to_sec(_require_num(volley_raw, "durationMs", "weapons.bow.skills[3]", min_val=0.0, strict_min=True))
    volley_rec_start = _ms_to_sec(_require_num(volley_raw, "recoveryStartMs", "weapons.bow.skills[3]", min_val=0.0))
    if volley_rec_start > volley_dur:
        raise ValidationError("weapons.bow.skills[3]: recoveryStartMs > durationMs")
    volley_draw = _ms_to_sec(_require_num(volley_raw, "drawMs", "weapons.bow.skills[3]", min_val=0.0))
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
            "WindupSec": volley_draw,
            "ActiveSec": volley_rec_start,
            "RecoveryStartSec": volley_draw + volley_rec_start,
            "RecoverySec": volley_dur - volley_rec_start,
            "DurationSec": volley_draw + volley_dur,
            "SpeedCmPerSec": volley_shots[0]["SpeedCmPerSec"],
            "ProjectileCount": 3,
        }
    )

    # ---- Shock-Maul (Bruiser) ----
    maul_raw = _require_dict(weapons_raw["maul"], "weapons.maul", {"name", "role", "primary", "smash", "skills"})
    maul_primary_raw = _require_dict(
        maul_raw["primary"],
        "weapons.maul.primary",
        {"name", "action", "damage", "reach", "halfAngle", "windupMs", "activeMs", "recoveryMs"},
    )
    if _require_str(maul_primary_raw, "action", "weapons.maul.primary") != "maulSwing":
        raise ValidationError("weapons.maul.primary.action: expected 'maulSwing'")
    ms_windup, ms_active, ms_recovery = _require_phase_timings(maul_primary_raw, "weapons.maul.primary")
    moves["MaulSwing"] = _blank_move("MaulSwing", _require_str(maul_primary_raw, "name", "weapons.maul.primary"), b_bow=False, skill_slot=-1)
    moves["MaulSwing"].update(
        {
            "Damage": _require_int(maul_primary_raw, "damage", "weapons.maul.primary", min_val=1),
            "WindupSec": ms_windup,
            "ActiveSec": ms_active,
            "RecoveryStartSec": ms_windup + ms_active,
            "RecoverySec": ms_recovery,
            "DurationSec": ms_windup + ms_active + ms_recovery,
            "ReachCm": _m_to_cm(_require_num(maul_primary_raw, "reach", "weapons.maul.primary", min_val=0.0, strict_min=True)),
            "HalfAngleDeg": _rad_to_deg(
                _require_num(maul_primary_raw, "halfAngle", "weapons.maul.primary", min_val=0.0, max_val=math.pi, strict_min=True)
            ),
        }
    )

    maul_smash_raw = _require_dict(
        maul_raw["smash"],
        "weapons.maul.smash",
        {
            "name",
            "action",
            "fullChargeMs",
            "minTapCharge",
            "minDamage",
            "maxDamage",
            "reach",
            "halfAngle",
            "windupMs",
            "activeMs",
            "recoveryMs",
            "staggerDelayMs",
        },
    )
    if _require_str(maul_smash_raw, "action", "weapons.maul.smash") != "maulSmash":
        raise ValidationError("weapons.maul.smash.action: expected 'maulSmash'")
    smash_min_dmg = _require_int(maul_smash_raw, "minDamage", "weapons.maul.smash", min_val=1)
    smash_max_dmg = _require_int(maul_smash_raw, "maxDamage", "weapons.maul.smash", min_val=1)
    if smash_min_dmg > smash_max_dmg:
        raise ValidationError(f"weapons.maul.smash: minDamage ({smash_min_dmg}) > maxDamage ({smash_max_dmg})")
    smash_windup, smash_active, smash_recovery = _require_phase_timings(maul_smash_raw, "weapons.maul.smash")
    moves["MaulSmash"] = _blank_move("MaulSmash", _require_str(maul_smash_raw, "name", "weapons.maul.smash"), b_bow=False, skill_slot=-1)
    moves["MaulSmash"].update(
        {
            "Damage": smash_max_dmg,
            "WindupSec": smash_windup,
            "ActiveSec": smash_active,
            "RecoveryStartSec": smash_windup + smash_active,
            "RecoverySec": smash_recovery,
            "DurationSec": smash_windup + smash_active + smash_recovery,
            "ReachCm": _m_to_cm(_require_num(maul_smash_raw, "reach", "weapons.maul.smash", min_val=0.0, strict_min=True)),
            "HalfAngleDeg": _rad_to_deg(
                _require_num(maul_smash_raw, "halfAngle", "weapons.maul.smash", min_val=0.0, max_val=math.pi, strict_min=True)
            ),
            "StaggerDelaySec": _ms_to_sec(_require_num(maul_smash_raw, "staggerDelayMs", "weapons.maul.smash", min_val=0.0)),
        }
    )

    maul_skills_raw = maul_raw["skills"]
    if not isinstance(maul_skills_raw, list) or len(maul_skills_raw) != len(EXPECTED_MAUL_SKILLS):
        raise ValidationError(f"weapons.maul.skills: expected {len(EXPECTED_MAUL_SKILLS)} entries")

    # Slot 0: Rending Cleave (single hit)
    cleave_raw = _require_dict(
        maul_skills_raw[0],
        "weapons.maul.skills[0]",
        {"name", "action", "cooldownMs", "damage", "reach", "halfAngle", "windupMs", "activeMs", "recoveryMs", "exposedMs"},
    )
    if _require_str(cleave_raw, "action", "weapons.maul.skills[0]") != "cleave":
        raise ValidationError("weapons.maul.skills[0].action: expected 'cleave'")
    cl_windup, cl_active, cl_recovery = _require_phase_timings(cleave_raw, "weapons.maul.skills[0]")
    cleave_dmg = _require_int(cleave_raw, "damage", "weapons.maul.skills[0]", min_val=1)
    moves["Cleave"] = _blank_move("Cleave", _require_str(cleave_raw, "name", "weapons.maul.skills[0]"), b_bow=False, skill_slot=0)
    moves["Cleave"].update(
        {
            "Damage": cleave_dmg,
            "CooldownSec": _ms_to_sec(_require_num(cleave_raw, "cooldownMs", "weapons.maul.skills[0]", min_val=0.0, strict_min=True)),
            "WindupSec": cl_windup,
            "ActiveSec": cl_active,
            "RecoveryStartSec": cl_windup + cl_active,
            "RecoverySec": cl_recovery,
            "DurationSec": cl_windup + cl_active + cl_recovery,
            "ReachCm": _m_to_cm(_require_num(cleave_raw, "reach", "weapons.maul.skills[0]", min_val=0.0, strict_min=True)),
            "HalfAngleDeg": _rad_to_deg(
                _require_num(cleave_raw, "halfAngle", "weapons.maul.skills[0]", min_val=0.0, max_val=math.pi, strict_min=True)
            ),
            "ExposedSec": _ms_to_sec(_require_num(cleave_raw, "exposedMs", "weapons.maul.skills[0]", min_val=0.0, strict_min=True)),
        }
    )

    # Slot 1: Whirlwind Surge (repeated-tick AoE)
    ww_raw = _require_dict(
        maul_skills_raw[1],
        "weapons.maul.skills[1]",
        {
            "name",
            "action",
            "cooldownMs",
            "tickDamage",
            "tickIntervalMs",
            "tickCount",
            "radius",
            "moveSpeedMultiplier",
            "windupMs",
            "activeMs",
            "recoveryMs",
        },
    )
    if _require_str(ww_raw, "action", "weapons.maul.skills[1]") != "whirlwind":
        raise ValidationError("weapons.maul.skills[1].action: expected 'whirlwind'")
    ww_windup, ww_active, ww_recovery = _require_phase_timings(ww_raw, "weapons.maul.skills[1]")
    ww_tick_dmg = _require_int(ww_raw, "tickDamage", "weapons.maul.skills[1]", min_val=1)
    ww_tick_interval_sec = _ms_to_sec(_require_num(ww_raw, "tickIntervalMs", "weapons.maul.skills[1]", min_val=0.0, strict_min=True))
    ww_tick_count = _require_int(ww_raw, "tickCount", "weapons.maul.skills[1]", min_val=2)
    if ww_tick_count * ww_tick_interval_sec > ww_active + 1e-6:
        raise ValidationError("weapons.maul.skills[1]: tickCount * tickIntervalMs exceeds activeMs")
    if ww_tick_dmg >= cleave_dmg:
        raise ValidationError(
            f"weapons.maul.skills[1]: per-tick tickDamage ({ww_tick_dmg}) must be less than single-hit cleave damage ({cleave_dmg})"
        )
    moves["Whirlwind"] = _blank_move("Whirlwind", _require_str(ww_raw, "name", "weapons.maul.skills[1]"), b_bow=False, skill_slot=1)
    moves["Whirlwind"].update(
        {
            "Damage": ww_tick_dmg,
            "CooldownSec": _ms_to_sec(_require_num(ww_raw, "cooldownMs", "weapons.maul.skills[1]", min_val=0.0, strict_min=True)),
            "WindupSec": ww_windup,
            "ActiveSec": ww_active,
            "RecoveryStartSec": ww_windup + ww_active,
            "RecoverySec": ww_recovery,
            "DurationSec": ww_windup + ww_active + ww_recovery,
            "RadiusCm": _m_to_cm(_require_num(ww_raw, "radius", "weapons.maul.skills[1]", min_val=0.0, strict_min=True)),
        }
    )

    # Slot 2: Breaker Leap (single-hit landing AoE + part-tear bonus)
    leap_raw = _require_dict(
        maul_skills_raw[2],
        "weapons.maul.skills[2]",
        {
            "name",
            "action",
            "cooldownMs",
            "damage",
            "reach",
            "radius",
            "leapSpeed",
            "partTearMultiplier",
            "windupMs",
            "activeMs",
            "recoveryMs",
            "staggerDelayMs",
        },
    )
    if _require_str(leap_raw, "action", "weapons.maul.skills[2]") != "leap":
        raise ValidationError("weapons.maul.skills[2].action: expected 'leap'")
    lp_windup, lp_active, lp_recovery = _require_phase_timings(leap_raw, "weapons.maul.skills[2]")
    lp_reach_cm = _m_to_cm(_require_num(leap_raw, "reach", "weapons.maul.skills[2]", min_val=0.0, strict_min=True))
    lp_radius_cm = _m_to_cm(_require_num(leap_raw, "radius", "weapons.maul.skills[2]", min_val=0.0, strict_min=True))
    lp_speed_cm = _m_to_cm(_require_num(leap_raw, "leapSpeed", "weapons.maul.skills[2]", min_val=0.0, strict_min=True))
    moves["Leap"] = _blank_move("Leap", _require_str(leap_raw, "name", "weapons.maul.skills[2]"), b_bow=False, skill_slot=2)
    moves["Leap"].update(
        {
            "Damage": _require_int(leap_raw, "damage", "weapons.maul.skills[2]", min_val=1),
            "CooldownSec": _ms_to_sec(_require_num(leap_raw, "cooldownMs", "weapons.maul.skills[2]", min_val=0.0, strict_min=True)),
            "WindupSec": lp_windup,
            "ActiveSec": lp_active,
            "RecoveryStartSec": lp_windup + lp_active,
            "RecoverySec": lp_recovery,
            "DurationSec": lp_windup + lp_active + lp_recovery,
            "ReachCm": lp_reach_cm,
            "RadiusCm": lp_radius_cm,
            "SpeedCmPerSec": lp_speed_cm,
            "StaggerDelaySec": _ms_to_sec(_require_num(leap_raw, "staggerDelayMs", "weapons.maul.skills[2]", min_val=0.0)),
        }
    )

    # Slot 3: Overdrive (self-buff, 0 direct hit damage)
    od_raw = _require_dict(
        maul_skills_raw[3],
        "weapons.maul.skills[3]",
        {
            "name",
            "action",
            "cooldownMs",
            "durationMs",
            "attackSpeedMultiplier",
            "bonusShockDamage",
            "shockBuildupPerHit",
            "windupMs",
            "activeMs",
            "recoveryMs",
        },
    )
    if _require_str(od_raw, "action", "weapons.maul.skills[3]") != "overdrive":
        raise ValidationError("weapons.maul.skills[3].action: expected 'overdrive'")
    od_windup, od_active, od_recovery = _require_phase_timings(od_raw, "weapons.maul.skills[3]")
    od_field_sec = _ms_to_sec(_require_num(od_raw, "durationMs", "weapons.maul.skills[3]", min_val=0.0, strict_min=True))
    moves["Overdrive"] = _blank_move("Overdrive", _require_str(od_raw, "name", "weapons.maul.skills[3]"), b_bow=False, skill_slot=3)
    moves["Overdrive"].update(
        {
            "CooldownSec": _ms_to_sec(_require_num(od_raw, "cooldownMs", "weapons.maul.skills[3]", min_val=0.0, strict_min=True)),
            "WindupSec": od_windup,
            "ActiveSec": od_active,
            "RecoveryStartSec": od_windup + od_active,
            "RecoverySec": od_recovery,
            "DurationSec": od_windup + od_active + od_recovery,
            "FieldDurationSec": od_field_sec,
        }
    )

    maul = {
        "Name": _require_str(maul_raw, "name", "weapons.maul"),
        "Role": _require_str(maul_raw, "role", "weapons.maul"),
        "Charge": {
            "FullChargeSec": _ms_to_sec(_require_num(maul_smash_raw, "fullChargeMs", "weapons.maul.smash", min_val=0.0, strict_min=True)),
            "MinTapCharge": _require_num(
                maul_smash_raw, "minTapCharge", "weapons.maul.smash", min_val=0.0, max_val=1.0, strict_min=True, strict_max=True
            ),
            "MinDamage": smash_min_dmg,
            "MaxDamage": smash_max_dmg,
        },
        "Whirlwind": {
            "TickDamage": ww_tick_dmg,
            "TickIntervalSec": ww_tick_interval_sec,
            "TickCount": ww_tick_count,
            "MoveSpeedMultiplier": _require_num(
                ww_raw, "moveSpeedMultiplier", "weapons.maul.skills[1]", min_val=0.0, max_val=1.0, strict_min=True
            ),
        },
        "Leap": {
            "SpeedCmPerSec": lp_speed_cm,
            "MaxDistanceCm": lp_reach_cm,
            "ImpactRadiusCm": lp_radius_cm,
            "PartTearMultiplier": _require_num(leap_raw, "partTearMultiplier", "weapons.maul.skills[2]", min_val=1.0),
        },
        "Overdrive": {
            "DurationSec": od_field_sec,
            "AttackSpeedMultiplier": _require_num(od_raw, "attackSpeedMultiplier", "weapons.maul.skills[3]", min_val=1.0, strict_min=True),
            "BonusShockDamage": _require_int(od_raw, "bonusShockDamage", "weapons.maul.skills[3]", min_val=1),
            "ShockBuildupPerHit": _require_num(od_raw, "shockBuildupPerHit", "weapons.maul.skills[3]", min_val=0.0),
        },
    }

    # ---- Pulse Staff (Control & AoE DPS) ----
    pulse_raw = _require_dict(weapons_raw["pulse"], "weapons.pulse", {"name", "role", "primary", "lob", "skills"})
    pulse_primary_raw = _require_dict(
        pulse_raw["primary"],
        "weapons.pulse.primary",
        {"name", "action", "damage", "speed", "windupMs", "activeMs", "recoveryMs"},
    )
    if _require_str(pulse_primary_raw, "action", "weapons.pulse.primary") != "pulseBolt":
        raise ValidationError("weapons.pulse.primary.action: expected 'pulseBolt'")
    pb_windup, pb_active, pb_recovery = _require_phase_timings(pulse_primary_raw, "weapons.pulse.primary")
    pulse_bolt_dmg = _require_int(pulse_primary_raw, "damage", "weapons.pulse.primary", min_val=1)
    moves["PulseBolt"] = _blank_move("PulseBolt", _require_str(pulse_primary_raw, "name", "weapons.pulse.primary"), b_bow=False, skill_slot=-1)
    moves["PulseBolt"].update(
        {
            "Damage": pulse_bolt_dmg,
            "WindupSec": pb_windup,
            "ActiveSec": pb_active,
            "RecoveryStartSec": pb_windup + pb_active,
            "RecoverySec": pb_recovery,
            "DurationSec": pb_windup + pb_active + pb_recovery,
            "SpeedCmPerSec": _m_to_cm(_require_num(pulse_primary_raw, "speed", "weapons.pulse.primary", min_val=0.0, strict_min=True)),
            "ProjectileCount": 1,
        }
    )

    pulse_lob_raw = _require_dict(
        pulse_raw["lob"],
        "weapons.pulse.lob",
        {
            "name",
            "action",
            "fullChargeMs",
            "minTapCharge",
            "minDamage",
            "maxDamage",
            "minSpeed",
            "maxSpeed",
            "minRadius",
            "maxRadius",
            "windupMs",
            "activeMs",
            "recoveryMs",
        },
    )
    if _require_str(pulse_lob_raw, "action", "weapons.pulse.lob") != "pulseLob":
        raise ValidationError("weapons.pulse.lob.action: expected 'pulseLob'")
    lob_min_dmg = _require_int(pulse_lob_raw, "minDamage", "weapons.pulse.lob", min_val=1)
    lob_max_dmg = _require_int(pulse_lob_raw, "maxDamage", "weapons.pulse.lob", min_val=1)
    if lob_min_dmg > lob_max_dmg:
        raise ValidationError(f"weapons.pulse.lob: minDamage ({lob_min_dmg}) > maxDamage ({lob_max_dmg})")
    lob_min_speed = _m_to_cm(_require_num(pulse_lob_raw, "minSpeed", "weapons.pulse.lob", min_val=0.0, strict_min=True))
    lob_max_speed = _m_to_cm(_require_num(pulse_lob_raw, "maxSpeed", "weapons.pulse.lob", min_val=0.0, strict_min=True))
    if lob_min_speed > lob_max_speed:
        raise ValidationError(f"weapons.pulse.lob: minSpeed ({lob_min_speed}) > maxSpeed ({lob_max_speed})")
    lob_min_radius = _m_to_cm(_require_num(pulse_lob_raw, "minRadius", "weapons.pulse.lob", min_val=0.0, strict_min=True))
    lob_max_radius = _m_to_cm(_require_num(pulse_lob_raw, "maxRadius", "weapons.pulse.lob", min_val=0.0, strict_min=True))
    if lob_min_radius > lob_max_radius:
        raise ValidationError(f"weapons.pulse.lob: minRadius ({lob_min_radius}) > maxRadius ({lob_max_radius})")
    lob_windup, lob_active, lob_recovery = _require_phase_timings(pulse_lob_raw, "weapons.pulse.lob")
    moves["PulseLob"] = _blank_move("PulseLob", _require_str(pulse_lob_raw, "name", "weapons.pulse.lob"), b_bow=False, skill_slot=-1)
    moves["PulseLob"].update(
        {
            "Damage": lob_max_dmg,
            "WindupSec": lob_windup,
            "ActiveSec": lob_active,
            "RecoveryStartSec": lob_windup + lob_active,
            "RecoverySec": lob_recovery,
            "DurationSec": lob_windup + lob_active + lob_recovery,
            "RadiusCm": lob_max_radius,
            "SpeedCmPerSec": lob_max_speed,
            "ProjectileCount": 1,
        }
    )

    pulse_skills_raw = pulse_raw["skills"]
    if not isinstance(pulse_skills_raw, list) or len(pulse_skills_raw) != len(EXPECTED_PULSE_SKILLS):
        raise ValidationError(f"weapons.pulse.skills: expected {len(EXPECTED_PULSE_SKILLS)} entries")

    # Slot 0: Blaze Bomb (impact + repeated-tick fire ground pool)
    blaze_raw = _require_dict(
        pulse_skills_raw[0],
        "weapons.pulse.skills[0]",
        {
            "name",
            "action",
            "cooldownMs",
            "damage",
            "speed",
            "radius",
            "fieldDurationMs",
            "burnDamage",
            "burnIntervalMs",
            "burnTicks",
            "fireBuildupPerTick",
            "windupMs",
            "activeMs",
            "recoveryMs",
        },
    )
    if _require_str(blaze_raw, "action", "weapons.pulse.skills[0]") != "blaze":
        raise ValidationError("weapons.pulse.skills[0].action: expected 'blaze'")
    bl_windup, bl_active, bl_recovery = _require_phase_timings(blaze_raw, "weapons.pulse.skills[0]")
    bl_field_sec = _ms_to_sec(_require_num(blaze_raw, "fieldDurationMs", "weapons.pulse.skills[0]", min_val=0.0, strict_min=True))
    bl_burn_dmg = _require_int(blaze_raw, "burnDamage", "weapons.pulse.skills[0]", min_val=1)
    bl_burn_interval = _ms_to_sec(_require_num(blaze_raw, "burnIntervalMs", "weapons.pulse.skills[0]", min_val=0.0, strict_min=True))
    bl_burn_ticks = _require_int(blaze_raw, "burnTicks", "weapons.pulse.skills[0]", min_val=2)
    if bl_burn_ticks * bl_burn_interval > bl_field_sec + 1e-6:
        raise ValidationError("weapons.pulse.skills[0]: burnTicks * burnIntervalMs exceeds fieldDurationMs")
    moves["Blaze"] = _blank_move("Blaze", _require_str(blaze_raw, "name", "weapons.pulse.skills[0]"), b_bow=False, skill_slot=0)
    moves["Blaze"].update(
        {
            "Damage": _require_int(blaze_raw, "damage", "weapons.pulse.skills[0]", min_val=1),
            "CooldownSec": _ms_to_sec(_require_num(blaze_raw, "cooldownMs", "weapons.pulse.skills[0]", min_val=0.0, strict_min=True)),
            "WindupSec": bl_windup,
            "ActiveSec": bl_active,
            "RecoveryStartSec": bl_windup + bl_active,
            "RecoverySec": bl_recovery,
            "DurationSec": bl_windup + bl_active + bl_recovery,
            "RadiusCm": _m_to_cm(_require_num(blaze_raw, "radius", "weapons.pulse.skills[0]", min_val=0.0, strict_min=True)),
            "SpeedCmPerSec": _m_to_cm(_require_num(blaze_raw, "speed", "weapons.pulse.skills[0]", min_val=0.0, strict_min=True)),
            "FieldDurationSec": bl_field_sec,
            "BurnDamage": bl_burn_dmg,
            "BurnIntervalSec": bl_burn_interval,
            "BurnTicks": bl_burn_ticks,
            "ProjectileCount": 1,
        }
    )

    # Slot 1: Shock Tether (single-hit projectile + root/slow/shock)
    tether_raw = _require_dict(
        pulse_skills_raw[1],
        "weapons.pulse.skills[1]",
        {
            "name",
            "action",
            "cooldownMs",
            "damage",
            "speed",
            "radius",
            "fieldDurationMs",
            "rootMs",
            "slowMs",
            "slowMultiplier",
            "shockBuildup",
            "staggerDelayMs",
            "windupMs",
            "activeMs",
            "recoveryMs",
        },
    )
    if _require_str(tether_raw, "action", "weapons.pulse.skills[1]") != "tether":
        raise ValidationError("weapons.pulse.skills[1].action: expected 'tether'")
    te_windup, te_active, te_recovery = _require_phase_timings(tether_raw, "weapons.pulse.skills[1]")
    te_root_sec = _ms_to_sec(_require_num(tether_raw, "rootMs", "weapons.pulse.skills[1]", min_val=0.0, strict_min=True))
    te_slow_sec = _ms_to_sec(_require_num(tether_raw, "slowMs", "weapons.pulse.skills[1]", min_val=0.0, strict_min=True))
    if te_slow_sec < te_root_sec:
        raise ValidationError("weapons.pulse.skills[1]: slowMs must be >= rootMs")
    moves["Tether"] = _blank_move("Tether", _require_str(tether_raw, "name", "weapons.pulse.skills[1]"), b_bow=False, skill_slot=1)
    moves["Tether"].update(
        {
            "Damage": _require_int(tether_raw, "damage", "weapons.pulse.skills[1]", min_val=1),
            "CooldownSec": _ms_to_sec(_require_num(tether_raw, "cooldownMs", "weapons.pulse.skills[1]", min_val=0.0, strict_min=True)),
            "WindupSec": te_windup,
            "ActiveSec": te_active,
            "RecoveryStartSec": te_windup + te_active,
            "RecoverySec": te_recovery,
            "DurationSec": te_windup + te_active + te_recovery,
            "RadiusCm": _m_to_cm(_require_num(tether_raw, "radius", "weapons.pulse.skills[1]", min_val=0.0, strict_min=True)),
            "SpeedCmPerSec": _m_to_cm(_require_num(tether_raw, "speed", "weapons.pulse.skills[1]", min_val=0.0, strict_min=True)),
            "FieldDurationSec": _ms_to_sec(_require_num(tether_raw, "fieldDurationMs", "weapons.pulse.skills[1]", min_val=0.0, strict_min=True)),
            "StaggerDelaySec": _ms_to_sec(_require_num(tether_raw, "staggerDelayMs", "weapons.pulse.skills[1]", min_val=0.0)),
            "ProjectileCount": 1,
        }
    )

    # Slot 2: Cryo Nova (single-hit AoE frost burst)
    nova_raw = _require_dict(
        pulse_skills_raw[2],
        "weapons.pulse.skills[2]",
        {"name", "action", "cooldownMs", "damage", "reach", "radius", "exposedMs", "chillDelayMs", "frostBuildup", "windupMs", "activeMs", "recoveryMs"},
    )
    if _require_str(nova_raw, "action", "weapons.pulse.skills[2]") != "nova":
        raise ValidationError("weapons.pulse.skills[2].action: expected 'nova'")
    nv_windup, nv_active, nv_recovery = _require_phase_timings(nova_raw, "weapons.pulse.skills[2]")
    nova_dmg = _require_int(nova_raw, "damage", "weapons.pulse.skills[2]", min_val=1)
    if bl_burn_dmg >= nova_dmg:
        raise ValidationError(
            f"weapons.pulse.skills[0]: per-tick burnDamage ({bl_burn_dmg}) must be less than single-hit nova damage ({nova_dmg})"
        )
    moves["Nova"] = _blank_move("Nova", _require_str(nova_raw, "name", "weapons.pulse.skills[2]"), b_bow=False, skill_slot=2)
    moves["Nova"].update(
        {
            "Damage": nova_dmg,
            "CooldownSec": _ms_to_sec(_require_num(nova_raw, "cooldownMs", "weapons.pulse.skills[2]", min_val=0.0, strict_min=True)),
            "WindupSec": nv_windup,
            "ActiveSec": nv_active,
            "RecoveryStartSec": nv_windup + nv_active,
            "RecoverySec": nv_recovery,
            "DurationSec": nv_windup + nv_active + nv_recovery,
            "ReachCm": _m_to_cm(_require_num(nova_raw, "reach", "weapons.pulse.skills[2]", min_val=0.0, strict_min=True)),
            "RadiusCm": _m_to_cm(_require_num(nova_raw, "radius", "weapons.pulse.skills[2]", min_val=0.0, strict_min=True)),
            "ExposedSec": _ms_to_sec(_require_num(nova_raw, "exposedMs", "weapons.pulse.skills[2]", min_val=0.0, strict_min=True)),
            "ChillDelaySec": _ms_to_sec(_require_num(nova_raw, "chillDelayMs", "weapons.pulse.skills[2]", min_val=0.0)),
        }
    )

    # Slot 3: Overload Beam (channeled repeated-tick piercing beam)
    beam_raw = _require_dict(
        pulse_skills_raw[3],
        "weapons.pulse.skills[3]",
        {
            "name",
            "action",
            "cooldownMs",
            "tickDamage",
            "tickIntervalMs",
            "tickCount",
            "reach",
            "radius",
            "shockBuildupPerTick",
            "windupMs",
            "activeMs",
            "recoveryMs",
        },
    )
    if _require_str(beam_raw, "action", "weapons.pulse.skills[3]") != "beam":
        raise ValidationError("weapons.pulse.skills[3].action: expected 'beam'")
    bm_windup, bm_active, bm_recovery = _require_phase_timings(beam_raw, "weapons.pulse.skills[3]")
    bm_tick_dmg = _require_int(beam_raw, "tickDamage", "weapons.pulse.skills[3]", min_val=1)
    bm_tick_interval = _ms_to_sec(_require_num(beam_raw, "tickIntervalMs", "weapons.pulse.skills[3]", min_val=0.0, strict_min=True))
    bm_tick_count = _require_int(beam_raw, "tickCount", "weapons.pulse.skills[3]", min_val=2)
    if bm_tick_count * bm_tick_interval > bm_active + 1e-6:
        raise ValidationError("weapons.pulse.skills[3]: tickCount * tickIntervalMs exceeds activeMs")
    if bm_tick_dmg >= pulse_bolt_dmg:
        raise ValidationError(
            f"weapons.pulse.skills[3]: per-tick tickDamage ({bm_tick_dmg}) must be less than single-hit pulseBolt damage ({pulse_bolt_dmg})"
        )
    bm_reach_cm = _m_to_cm(_require_num(beam_raw, "reach", "weapons.pulse.skills[3]", min_val=0.0, strict_min=True))
    bm_width_cm = _m_to_cm(_require_num(beam_raw, "radius", "weapons.pulse.skills[3]", min_val=0.0, strict_min=True))
    moves["Beam"] = _blank_move("Beam", _require_str(beam_raw, "name", "weapons.pulse.skills[3]"), b_bow=False, skill_slot=3)
    moves["Beam"].update(
        {
            "Damage": bm_tick_dmg,
            "CooldownSec": _ms_to_sec(_require_num(beam_raw, "cooldownMs", "weapons.pulse.skills[3]", min_val=0.0, strict_min=True)),
            "WindupSec": bm_windup,
            "ActiveSec": bm_active,
            "RecoveryStartSec": bm_windup + bm_active,
            "RecoverySec": bm_recovery,
            "DurationSec": bm_windup + bm_active + bm_recovery,
            "ReachCm": bm_reach_cm,
            "RadiusCm": bm_width_cm,
        }
    )

    pulse = {
        "Name": _require_str(pulse_raw, "name", "weapons.pulse"),
        "Role": _require_str(pulse_raw, "role", "weapons.pulse"),
        "Charge": {
            "FullChargeSec": _ms_to_sec(_require_num(pulse_lob_raw, "fullChargeMs", "weapons.pulse.lob", min_val=0.0, strict_min=True)),
            "MinTapCharge": _require_num(
                pulse_lob_raw, "minTapCharge", "weapons.pulse.lob", min_val=0.0, max_val=1.0, strict_min=True, strict_max=True
            ),
            "MinDamage": lob_min_dmg,
            "MaxDamage": lob_max_dmg,
            "MinSpeedCmPerSec": lob_min_speed,
            "MaxSpeedCmPerSec": lob_max_speed,
            "MinRadiusCm": lob_min_radius,
            "MaxRadiusCm": lob_max_radius,
        },
        "Blaze": {
            "PoolTickDamage": bl_burn_dmg,
            "PoolTickIntervalSec": bl_burn_interval,
            "PoolTicks": bl_burn_ticks,
            "FireBuildupPerTick": _require_num(blaze_raw, "fireBuildupPerTick", "weapons.pulse.skills[0]", min_val=0.0, strict_min=True),
        },
        "Tether": {
            "RootSec": te_root_sec,
            "SlowSec": te_slow_sec,
            "SlowMultiplier": _require_num(
                tether_raw, "slowMultiplier", "weapons.pulse.skills[1]", min_val=0.0, max_val=1.0, strict_min=True, strict_max=True
            ),
            "ShockBuildup": _require_num(tether_raw, "shockBuildup", "weapons.pulse.skills[1]", min_val=0.0, strict_min=True),
        },
        "Nova": {
            "FrostBuildup": _require_num(nova_raw, "frostBuildup", "weapons.pulse.skills[2]", min_val=0.0, strict_min=True),
        },
        "Beam": {
            "TickDamage": bm_tick_dmg,
            "TickIntervalSec": bm_tick_interval,
            "TickCount": bm_tick_count,
            "RangeCm": bm_reach_cm,
            "WidthCm": bm_width_cm,
            "ShockBuildupPerTick": _require_num(beam_raw, "shockBuildupPerTick", "weapons.pulse.skills[3]", min_val=0.0),
        },
    }

    # ---- Mender's Staff (Support & Healer) ----
    mender_raw = _require_dict(weapons_raw["mender"], "weapons.mender", {"name", "role", "primary", "healBeam", "skills"})
    mender_primary_raw = _require_dict(
        mender_raw["primary"],
        "weapons.mender.primary",
        {"name", "action", "damage", "speed", "windupMs", "activeMs", "recoveryMs"},
    )
    if _require_str(mender_primary_raw, "action", "weapons.mender.primary") != "menderBolt":
        raise ValidationError("weapons.mender.primary.action: expected 'menderBolt'")
    mb_windup, mb_active, mb_recovery = _require_phase_timings(mender_primary_raw, "weapons.mender.primary")
    moves["MenderBolt"] = _blank_move("MenderBolt", _require_str(mender_primary_raw, "name", "weapons.mender.primary"), b_bow=False, skill_slot=-1)
    moves["MenderBolt"].update(
        {
            "Damage": _require_int(mender_primary_raw, "damage", "weapons.mender.primary", min_val=1),
            "WindupSec": mb_windup,
            "ActiveSec": mb_active,
            "RecoveryStartSec": mb_windup + mb_active,
            "RecoverySec": mb_recovery,
            "DurationSec": mb_windup + mb_active + mb_recovery,
            "SpeedCmPerSec": _m_to_cm(_require_num(mender_primary_raw, "speed", "weapons.mender.primary", min_val=0.0, strict_min=True)),
            "ProjectileCount": 1,
        }
    )

    heal_beam_raw = _require_dict(
        mender_raw["healBeam"],
        "weapons.mender.healBeam",
        {"name", "action", "healPerTick", "tickIntervalMs", "reach", "halfAngle", "threatPerHeal", "windupMs", "activeMs", "recoveryMs"},
    )
    if _require_str(heal_beam_raw, "action", "weapons.mender.healBeam") != "healBeam":
        raise ValidationError("weapons.mender.healBeam.action: expected 'healBeam'")
    hb_windup, hb_active, hb_recovery = _require_phase_timings(heal_beam_raw, "weapons.mender.healBeam")
    hb_tick_interval = _ms_to_sec(_require_num(heal_beam_raw, "tickIntervalMs", "weapons.mender.healBeam", min_val=0.0, strict_min=True))
    if hb_tick_interval > hb_active + 1e-6:
        raise ValidationError("weapons.mender.healBeam: tickIntervalMs exceeds activeMs")
    hb_reach_cm = _m_to_cm(_require_num(heal_beam_raw, "reach", "weapons.mender.healBeam", min_val=0.0, strict_min=True))
    hb_half_angle_deg = _rad_to_deg(
        _require_num(heal_beam_raw, "halfAngle", "weapons.mender.healBeam", min_val=0.0, max_val=math.pi, strict_min=True)
    )
    hb_heal_per_tick = _require_int(heal_beam_raw, "healPerTick", "weapons.mender.healBeam", min_val=1)
    moves["HealBeam"] = _blank_move("HealBeam", _require_str(heal_beam_raw, "name", "weapons.mender.healBeam"), b_bow=False, skill_slot=-1)
    moves["HealBeam"].update(
        {
            "WindupSec": hb_windup,
            "ActiveSec": hb_active,
            "RecoveryStartSec": hb_windup + hb_active,
            "RecoverySec": hb_recovery,
            "DurationSec": hb_windup + hb_active + hb_recovery,
            "ReachCm": hb_reach_cm,
            "HalfAngleDeg": hb_half_angle_deg,
        }
    )

    mender_skills_raw = mender_raw["skills"]
    if not isinstance(mender_skills_raw, list) or len(mender_skills_raw) != len(EXPECTED_MENDER_SKILLS):
        raise ValidationError(f"weapons.mender.skills: expected {len(EXPECTED_MENDER_SKILLS)} entries")

    # Slot 0: Verdant Circle (deployable repeated-tick AoE heal)
    circle_raw = _require_dict(
        mender_skills_raw[0],
        "weapons.mender.skills[0]",
        {
            "name",
            "action",
            "cooldownMs",
            "reach",
            "radius",
            "durationMs",
            "healPerTick",
            "tickIntervalMs",
            "tickCount",
            "threatPerHeal",
            "windupMs",
            "activeMs",
            "recoveryMs",
        },
    )
    if _require_str(circle_raw, "action", "weapons.mender.skills[0]") != "circle":
        raise ValidationError("weapons.mender.skills[0].action: expected 'circle'")
    ci_windup, ci_active, ci_recovery = _require_phase_timings(circle_raw, "weapons.mender.skills[0]")
    ci_reach_cm = _m_to_cm(_require_num(circle_raw, "reach", "weapons.mender.skills[0]", min_val=0.0, strict_min=True))
    ci_radius_cm = _m_to_cm(_require_num(circle_raw, "radius", "weapons.mender.skills[0]", min_val=0.0, strict_min=True))
    ci_field_sec = _ms_to_sec(_require_num(circle_raw, "durationMs", "weapons.mender.skills[0]", min_val=0.0, strict_min=True))
    ci_heal_per_tick = _require_int(circle_raw, "healPerTick", "weapons.mender.skills[0]", min_val=1)
    ci_tick_interval = _ms_to_sec(_require_num(circle_raw, "tickIntervalMs", "weapons.mender.skills[0]", min_val=0.0, strict_min=True))
    ci_tick_count = _require_int(circle_raw, "tickCount", "weapons.mender.skills[0]", min_val=2)
    if ci_tick_count * ci_tick_interval > ci_field_sec + 1e-6:
        raise ValidationError("weapons.mender.skills[0]: tickCount * tickIntervalMs exceeds durationMs")
    moves["Circle"] = _blank_move("Circle", _require_str(circle_raw, "name", "weapons.mender.skills[0]"), b_bow=False, skill_slot=0)
    moves["Circle"].update(
        {
            "CooldownSec": _ms_to_sec(_require_num(circle_raw, "cooldownMs", "weapons.mender.skills[0]", min_val=0.0, strict_min=True)),
            "WindupSec": ci_windup,
            "ActiveSec": ci_active,
            "RecoveryStartSec": ci_windup + ci_active,
            "RecoverySec": ci_recovery,
            "DurationSec": ci_windup + ci_active + ci_recovery,
            "ReachCm": ci_reach_cm,
            "RadiusCm": ci_radius_cm,
            "FieldDurationSec": ci_field_sec,
        }
    )

    # Slot 1: Purge Pulse (cleanse + single instant AoE burst heal)
    purge_raw = _require_dict(
        mender_skills_raw[1],
        "weapons.mender.skills[1]",
        {"name", "action", "cooldownMs", "radius", "burstHeal", "threatPerHeal", "windupMs", "activeMs", "recoveryMs"},
    )
    if _require_str(purge_raw, "action", "weapons.mender.skills[1]") != "purge":
        raise ValidationError("weapons.mender.skills[1].action: expected 'purge'")
    pg_windup, pg_active, pg_recovery = _require_phase_timings(purge_raw, "weapons.mender.skills[1]")
    pg_radius_cm = _m_to_cm(_require_num(purge_raw, "radius", "weapons.mender.skills[1]", min_val=0.0, strict_min=True))
    pg_burst_heal = _require_int(purge_raw, "burstHeal", "weapons.mender.skills[1]", min_val=1)
    if ci_heal_per_tick >= pg_burst_heal:
        raise ValidationError(
            f"weapons.mender.skills[0]: per-tick healPerTick ({ci_heal_per_tick}) must be less than single burstHeal ({pg_burst_heal})"
        )
    if hb_heal_per_tick >= pg_burst_heal:
        raise ValidationError(
            f"weapons.mender.healBeam: per-tick healPerTick ({hb_heal_per_tick}) must be less than single burstHeal ({pg_burst_heal})"
        )
    moves["Purge"] = _blank_move("Purge", _require_str(purge_raw, "name", "weapons.mender.skills[1]"), b_bow=False, skill_slot=1)
    moves["Purge"].update(
        {
            "CooldownSec": _ms_to_sec(_require_num(purge_raw, "cooldownMs", "weapons.mender.skills[1]", min_val=0.0, strict_min=True)),
            "WindupSec": pg_windup,
            "ActiveSec": pg_active,
            "RecoveryStartSec": pg_windup + pg_active,
            "RecoverySec": pg_recovery,
            "DurationSec": pg_windup + pg_active + pg_recovery,
            "RadiusCm": pg_radius_cm,
        }
    )

    # Slot 2: Hunter's Mark (weakpoint amp debuff)
    mark_raw = _require_dict(
        mender_skills_raw[2],
        "weapons.mender.skills[2]",
        {"name", "action", "cooldownMs", "reach", "exposedMs", "partyDamageMultiplier", "windupMs", "activeMs", "recoveryMs"},
    )
    if _require_str(mark_raw, "action", "weapons.mender.skills[2]") != "mark":
        raise ValidationError("weapons.mender.skills[2].action: expected 'mark'")
    mk_windup, mk_active, mk_recovery = _require_phase_timings(mark_raw, "weapons.mender.skills[2]")
    mk_reach_cm = _m_to_cm(_require_num(mark_raw, "reach", "weapons.mender.skills[2]", min_val=0.0, strict_min=True))
    mk_exposed_sec = _ms_to_sec(_require_num(mark_raw, "exposedMs", "weapons.mender.skills[2]", min_val=0.0, strict_min=True))
    moves["Mark"] = _blank_move("Mark", _require_str(mark_raw, "name", "weapons.mender.skills[2]"), b_bow=False, skill_slot=2)
    moves["Mark"].update(
        {
            "CooldownSec": _ms_to_sec(_require_num(mark_raw, "cooldownMs", "weapons.mender.skills[2]", min_val=0.0, strict_min=True)),
            "WindupSec": mk_windup,
            "ActiveSec": mk_active,
            "RecoveryStartSec": mk_windup + mk_active,
            "RecoverySec": mk_recovery,
            "DurationSec": mk_windup + mk_active + mk_recovery,
            "ReachCm": mk_reach_cm,
            "ExposedSec": mk_exposed_sec,
        }
    )

    # Slot 3: Revive Beacon (long-range ally shield + rapid revive boost)
    beacon_raw = _require_dict(
        mender_skills_raw[3],
        "weapons.mender.skills[3]",
        {
            "name",
            "action",
            "cooldownMs",
            "reach",
            "radius",
            "shieldMs",
            "durationMs",
            "reviveSpeedMultiplier",
            "reviveHealBonus",
            "windupMs",
            "activeMs",
            "recoveryMs",
        },
    )
    if _require_str(beacon_raw, "action", "weapons.mender.skills[3]") != "beacon":
        raise ValidationError("weapons.mender.skills[3].action: expected 'beacon'")
    bc_windup, bc_active, bc_recovery = _require_phase_timings(beacon_raw, "weapons.mender.skills[3]")
    bc_reach_cm = _m_to_cm(_require_num(beacon_raw, "reach", "weapons.mender.skills[3]", min_val=0.0, strict_min=True))
    bc_radius_cm = _m_to_cm(_require_num(beacon_raw, "radius", "weapons.mender.skills[3]", min_val=0.0, strict_min=True))
    bc_shield_sec = _ms_to_sec(_require_num(beacon_raw, "shieldMs", "weapons.mender.skills[3]", min_val=0.0, strict_min=True))
    bc_field_sec = _ms_to_sec(_require_num(beacon_raw, "durationMs", "weapons.mender.skills[3]", min_val=0.0, strict_min=True))
    moves["Beacon"] = _blank_move("Beacon", _require_str(beacon_raw, "name", "weapons.mender.skills[3]"), b_bow=False, skill_slot=3)
    moves["Beacon"].update(
        {
            "CooldownSec": _ms_to_sec(_require_num(beacon_raw, "cooldownMs", "weapons.mender.skills[3]", min_val=0.0, strict_min=True)),
            "WindupSec": bc_windup,
            "ActiveSec": bc_active,
            "RecoveryStartSec": bc_windup + bc_active,
            "RecoverySec": bc_recovery,
            "DurationSec": bc_windup + bc_active + bc_recovery,
            "ReachCm": bc_reach_cm,
            "RadiusCm": bc_radius_cm,
            "ShieldSec": bc_shield_sec,
            "FieldDurationSec": bc_field_sec,
        }
    )

    mender = {
        "Name": _require_str(mender_raw, "name", "weapons.mender"),
        "Role": _require_str(mender_raw, "role", "weapons.mender"),
        "HealBeam": {
            "HealPerTick": hb_heal_per_tick,
            "TickIntervalSec": hb_tick_interval,
            "RangeCm": hb_reach_cm,
            "HalfAngleDeg": hb_half_angle_deg,
            "ThreatPerHeal": _require_num(heal_beam_raw, "threatPerHeal", "weapons.mender.healBeam", min_val=0.0, max_val=2.0),
        },
        "Circle": {
            "HealPerTick": ci_heal_per_tick,
            "TickIntervalSec": ci_tick_interval,
            "TickCount": ci_tick_count,
            "RangeCm": ci_reach_cm,
            "RadiusCm": ci_radius_cm,
            "DurationSec": ci_field_sec,
            "ThreatPerHeal": _require_num(circle_raw, "threatPerHeal", "weapons.mender.skills[0]", min_val=0.0, max_val=2.0),
        },
        "Purge": {
            "BurstHeal": pg_burst_heal,
            "RadiusCm": pg_radius_cm,
            "ThreatPerHeal": _require_num(purge_raw, "threatPerHeal", "weapons.mender.skills[1]", min_val=0.0, max_val=2.0),
        },
        "Mark": {
            "RangeCm": mk_reach_cm,
            "DurationSec": mk_exposed_sec,
            "PartyDamageMultiplier": _require_num(mark_raw, "partyDamageMultiplier", "weapons.mender.skills[2]", min_val=1.0, strict_min=True),
        },
        "Beacon": {
            "RangeCm": bc_reach_cm,
            "RadiusCm": bc_radius_cm,
            "ShieldSec": bc_shield_sec,
            "DurationSec": bc_field_sec,
            "ReviveSpeedMultiplier": _require_num(beacon_raw, "reviveSpeedMultiplier", "weapons.mender.skills[3]", min_val=1.0, strict_min=True),
            "ReviveHealBonus": _require_int(beacon_raw, "reviveHealBonus", "weapons.mender.skills[3]", min_val=0),
        },
    }

    return {
        "Timing": timing,
        "Pacing": pacing,
        "Fighter": fighter,
        "Target": target,
        "Spear": spear,
        "Bow": bow,
        "Maul": maul,
        "Pulse": pulse,
        "Mender": mender,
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
    pacing_rows = "\n".join(f"\t.{key} = {_fmt_float(model['Pacing'][key])}," for key in PACING_ORDER)
    f = model["Fighter"]
    tg = model["Target"]
    sp = model["Spear"]
    gd = sp["Guard"]
    bw = model["Bow"]
    dr = bw["Draw"]
    ml = model["Maul"]
    ml_ch = ml["Charge"]
    ml_ww = ml["Whirlwind"]
    ml_lp = ml["Leap"]
    ml_od = ml["Overdrive"]
    pl = model["Pulse"]
    pl_ch = pl["Charge"]
    pl_bl = pl["Blaze"]
    pl_te = pl["Tether"]
    pl_nv = pl["Nova"]
    pl_bm = pl["Beam"]
    md = model["Mender"]
    md_hb = md["HealBeam"]
    md_ci = md["Circle"]
    md_pg = md["Purge"]
    md_mk = md["Mark"]
    md_bc = md["Beacon"]
    vs = model["VolleyShots"]

    moves_cpp = "\n".join(_render_move(m) for m in model["Moves"])
    action_weapons_cpp = "\n".join(
        f"\tECalyxWeapon::{ACTION_WEAPONS[action]}, // {idx}: {action}"
        for idx, action in enumerate(ACTION_ORDER)
    )
    action_asserts = "\n".join(
        (
            f"static_assert(static_cast<uint8>(ECalAction::{action}) == {idx}u);\n"
            f"static_assert(GMoves[{idx}].Action == ECalAction::{action});"
        )
        for idx, action in enumerate(ACTION_ORDER)
    )
    bow_asserts = "\n".join(
        f"static_assert(GMoves[static_cast<uint8>(ECalAction::{action})].bBow == {'true' if ACTION_WEAPONS[action] == 'Bow' else 'false'});"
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
#include "CalyxPacing.h"

namespace
{{
const FCalPacing GPacing{{
{pacing_rows}
}};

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

constexpr FCalMaul GMaul{{
	.Name = {_cpp_text(ml["Name"])},
	.Role = {_cpp_text(ml["Role"])},
	.Charge = FCalMaulCharge{{
		.FullChargeSec = {_fmt_float(ml_ch["FullChargeSec"])},
		.MinTapCharge = {_fmt_float(ml_ch["MinTapCharge"])},
		.MinDamage = {ml_ch["MinDamage"]},
		.MaxDamage = {ml_ch["MaxDamage"]},
	}},
	.Whirlwind = FCalMaulWhirlwind{{
		.TickDamage = {ml_ww["TickDamage"]},
		.TickIntervalSec = {_fmt_float(ml_ww["TickIntervalSec"])},
		.TickCount = {ml_ww["TickCount"]},
		.MoveSpeedMultiplier = {_fmt_float(ml_ww["MoveSpeedMultiplier"])},
	}},
	.Leap = FCalMaulLeap{{
		.SpeedCmPerSec = {_fmt_float(ml_lp["SpeedCmPerSec"])},
		.MaxDistanceCm = {_fmt_float(ml_lp["MaxDistanceCm"])},
		.ImpactRadiusCm = {_fmt_float(ml_lp["ImpactRadiusCm"])},
		.PartTearMultiplier = {_fmt_float(ml_lp["PartTearMultiplier"])},
	}},
	.Overdrive = FCalMaulOverdrive{{
		.DurationSec = {_fmt_float(ml_od["DurationSec"])},
		.AttackSpeedMultiplier = {_fmt_float(ml_od["AttackSpeedMultiplier"])},
		.BonusShockDamage = {ml_od["BonusShockDamage"]},
		.ShockBuildupPerHit = {_fmt_float(ml_od["ShockBuildupPerHit"])},
	}},
}};

constexpr FCalPulse GPulse{{
	.Name = {_cpp_text(pl["Name"])},
	.Role = {_cpp_text(pl["Role"])},
	.Charge = FCalPulseCharge{{
		.FullChargeSec = {_fmt_float(pl_ch["FullChargeSec"])},
		.MinTapCharge = {_fmt_float(pl_ch["MinTapCharge"])},
		.MinDamage = {pl_ch["MinDamage"]},
		.MaxDamage = {pl_ch["MaxDamage"]},
		.MinSpeedCmPerSec = {_fmt_float(pl_ch["MinSpeedCmPerSec"])},
		.MaxSpeedCmPerSec = {_fmt_float(pl_ch["MaxSpeedCmPerSec"])},
		.MinRadiusCm = {_fmt_float(pl_ch["MinRadiusCm"])},
		.MaxRadiusCm = {_fmt_float(pl_ch["MaxRadiusCm"])},
	}},
	.Blaze = FCalPulseBlaze{{
		.PoolTickDamage = {pl_bl["PoolTickDamage"]},
		.PoolTickIntervalSec = {_fmt_float(pl_bl["PoolTickIntervalSec"])},
		.PoolTicks = {pl_bl["PoolTicks"]},
		.FireBuildupPerTick = {_fmt_float(pl_bl["FireBuildupPerTick"])},
	}},
	.Tether = FCalPulseTether{{
		.RootSec = {_fmt_float(pl_te["RootSec"])},
		.SlowSec = {_fmt_float(pl_te["SlowSec"])},
		.SlowMultiplier = {_fmt_float(pl_te["SlowMultiplier"])},
		.ShockBuildup = {_fmt_float(pl_te["ShockBuildup"])},
	}},
	.Nova = FCalPulseNova{{
		.FrostBuildup = {_fmt_float(pl_nv["FrostBuildup"])},
	}},
	.Beam = FCalPulseBeam{{
		.TickDamage = {pl_bm["TickDamage"]},
		.TickIntervalSec = {_fmt_float(pl_bm["TickIntervalSec"])},
		.TickCount = {pl_bm["TickCount"]},
		.RangeCm = {_fmt_float(pl_bm["RangeCm"])},
		.WidthCm = {_fmt_float(pl_bm["WidthCm"])},
		.ShockBuildupPerTick = {_fmt_float(pl_bm["ShockBuildupPerTick"])},
	}},
}};

constexpr FCalMender GMender{{
	.Name = {_cpp_text(md["Name"])},
	.Role = {_cpp_text(md["Role"])},
	.HealBeam = FCalMenderHealBeam{{
		.HealPerTick = {md_hb["HealPerTick"]},
		.TickIntervalSec = {_fmt_float(md_hb["TickIntervalSec"])},
		.RangeCm = {_fmt_float(md_hb["RangeCm"])},
		.HalfAngleDeg = {_fmt_float(md_hb["HalfAngleDeg"])},
		.ThreatPerHeal = {_fmt_float(md_hb["ThreatPerHeal"])},
	}},
	.Circle = FCalMenderCircle{{
		.HealPerTick = {md_ci["HealPerTick"]},
		.TickIntervalSec = {_fmt_float(md_ci["TickIntervalSec"])},
		.TickCount = {md_ci["TickCount"]},
		.RangeCm = {_fmt_float(md_ci["RangeCm"])},
		.RadiusCm = {_fmt_float(md_ci["RadiusCm"])},
		.DurationSec = {_fmt_float(md_ci["DurationSec"])},
		.ThreatPerHeal = {_fmt_float(md_ci["ThreatPerHeal"])},
	}},
	.Purge = FCalMenderPurge{{
		.BurstHeal = {md_pg["BurstHeal"]},
		.RadiusCm = {_fmt_float(md_pg["RadiusCm"])},
		.ThreatPerHeal = {_fmt_float(md_pg["ThreatPerHeal"])},
	}},
	.Mark = FCalMenderMark{{
		.RangeCm = {_fmt_float(md_mk["RangeCm"])},
		.DurationSec = {_fmt_float(md_mk["DurationSec"])},
		.PartyDamageMultiplier = {_fmt_float(md_mk["PartyDamageMultiplier"])},
	}},
	.Beacon = FCalMenderBeacon{{
		.RangeCm = {_fmt_float(md_bc["RangeCm"])},
		.RadiusCm = {_fmt_float(md_bc["RadiusCm"])},
		.ShieldSec = {_fmt_float(md_bc["ShieldSec"])},
		.DurationSec = {_fmt_float(md_bc["DurationSec"])},
		.ReviveSpeedMultiplier = {_fmt_float(md_bc["ReviveSpeedMultiplier"])},
		.ReviveHealBonus = {md_bc["ReviveHealBonus"]},
	}},
}};

constexpr FCalWeaponInfo GWeaponInfos[CalyxRoster::WeaponCount] = {{
	FCalWeaponInfo{{
		.Weapon = ECalyxWeapon::Spear,
		.Name = GSpear.Name,
		.Role = GSpear.Role,
		.PrimaryAction = ECalAction::Thrust1,
		.SecondaryAction = ECalAction::None,
	}},
	FCalWeaponInfo{{
		.Weapon = ECalyxWeapon::Bow,
		.Name = GBow.Name,
		.Role = GBow.Role,
		.PrimaryAction = ECalAction::Arrow,
		.SecondaryAction = ECalAction::None,
	}},
	FCalWeaponInfo{{
		.Weapon = ECalyxWeapon::Maul,
		.Name = GMaul.Name,
		.Role = GMaul.Role,
		.PrimaryAction = ECalAction::MaulSwing,
		.SecondaryAction = ECalAction::MaulSmash,
	}},
	FCalWeaponInfo{{
		.Weapon = ECalyxWeapon::Pulse,
		.Name = GPulse.Name,
		.Role = GPulse.Role,
		.PrimaryAction = ECalAction::PulseBolt,
		.SecondaryAction = ECalAction::PulseLob,
	}},
	FCalWeaponInfo{{
		.Weapon = ECalyxWeapon::Mender,
		.Name = GMender.Name,
		.Role = GMender.Role,
		.PrimaryAction = ECalAction::MenderBolt,
		.SecondaryAction = ECalAction::HealBeam,
	}},
}};

constexpr FCalWeaponInfo GInvalidWeaponInfo{{}};

constexpr FCalVolleyShot GVolleyShots[CalyxWeapons::VolleyShotCount] = {{
{volley_rows}
}};

constexpr FCalVolleyShot GZeroVolleyShot{{}};

constexpr ECalAction GComboSteps[CalyxWeapons::ComboCount] = {{
	ECalAction::Thrust1,
	ECalAction::Thrust2,
	ECalAction::Thrust3,
}};

constexpr ECalAction GWeaponSkills[CalyxRoster::WeaponCount][CalyxWeapons::SkillSlotCount] = {{
	// Spear
	{{ ECalAction::Lunge, ECalAction::Taunt, ECalAction::Slam, ECalAction::Dome }},
	// Bow
	{{ ECalAction::Fire, ECalAction::Frost, ECalAction::Tear, ECalAction::Volley }},
	// Maul
	{{ ECalAction::Cleave, ECalAction::Whirlwind, ECalAction::Leap, ECalAction::Overdrive }},
	// Pulse
	{{ ECalAction::Blaze, ECalAction::Tether, ECalAction::Nova, ECalAction::Beam }},
	// Mender
	{{ ECalAction::Circle, ECalAction::Purge, ECalAction::Mark, ECalAction::Beacon }},
}};

constexpr ECalAction GPrimaryActions[CalyxRoster::WeaponCount] = {{
	ECalAction::Thrust1,
	ECalAction::Arrow,
	ECalAction::MaulSwing,
	ECalAction::PulseBolt,
	ECalAction::MenderBolt,
}};

constexpr ECalAction GSecondaryActions[CalyxRoster::WeaponCount] = {{
	ECalAction::None,
	ECalAction::None,
	ECalAction::MaulSmash,
	ECalAction::PulseLob,
	ECalAction::HealBeam,
}};

constexpr ECalyxWeapon GActionWeapons[CalyxWeapons::ActionCount] = {{
{action_weapons_cpp}
}};

constexpr FCalMove GMoves[CalyxWeapons::ActionCount] = {{
{moves_cpp}
}};

static_assert(CalyxWeapons::ActionCount == 31);
static_assert(CalyxRoster::WeaponCount == 5);
static_assert(UE_ARRAY_COUNT(GMoves) == CalyxWeapons::ActionCount);
static_assert(UE_ARRAY_COUNT(GActionWeapons) == CalyxWeapons::ActionCount);
static_assert(UE_ARRAY_COUNT(GWeaponSkills) == CalyxRoster::WeaponCount);
static_assert(UE_ARRAY_COUNT(GWeaponSkills[0]) == CalyxWeapons::SkillSlotCount);
static_assert(UE_ARRAY_COUNT(GPrimaryActions) == CalyxRoster::WeaponCount);
static_assert(UE_ARRAY_COUNT(GSecondaryActions) == CalyxRoster::WeaponCount);
static_assert(UE_ARRAY_COUNT(GWeaponInfos) == CalyxRoster::WeaponCount);
static_assert(UE_ARRAY_COUNT(GComboSteps) == CalyxWeapons::ComboCount);
static_assert(UE_ARRAY_COUNT(GVolleyShots) == CalyxWeapons::VolleyShotCount);
static_assert(GTiming.TickSec > 0.0f);
static_assert(GBow.Draw.MinDamage <= GBow.Draw.MaxDamage);
static_assert(GBow.Draw.MinSpeedCmPerSec <= GBow.Draw.MaxSpeedCmPerSec);
static_assert(GBow.Draw.MinTapDraw > 0.0f && GBow.Draw.MinTapDraw < 1.0f);
static_assert(GMaul.Charge.MinDamage <= GMaul.Charge.MaxDamage);
static_assert(GMaul.Charge.MinTapCharge > 0.0f && GMaul.Charge.MinTapCharge < 1.0f);
static_assert(GPulse.Charge.MinDamage <= GPulse.Charge.MaxDamage);
static_assert(GPulse.Charge.MinSpeedCmPerSec <= GPulse.Charge.MaxSpeedCmPerSec);
static_assert(GPulse.Charge.MinRadiusCm <= GPulse.Charge.MaxRadiusCm);
static_assert(GPulse.Charge.MinTapCharge > 0.0f && GPulse.Charge.MinTapCharge < 1.0f);
static_assert(GVolleyShots[0].SpeedCmPerSec == GMoves[static_cast<uint8>(ECalAction::Volley)].SpeedCmPerSec);
static_assert(GMoves[static_cast<uint8>(ECalAction::MaulSmash)].Damage == GMaul.Charge.MaxDamage);
static_assert(GMoves[static_cast<uint8>(ECalAction::PulseLob)].Damage == GPulse.Charge.MaxDamage);
static_assert(GMoves[static_cast<uint8>(ECalAction::PulseLob)].SpeedCmPerSec == GPulse.Charge.MaxSpeedCmPerSec);
static_assert(GMoves[static_cast<uint8>(ECalAction::PulseLob)].RadiusCm == GPulse.Charge.MaxRadiusCm);
static_assert(GMoves[static_cast<uint8>(ECalAction::Whirlwind)].Damage == GMaul.Whirlwind.TickDamage);
static_assert(GMaul.Whirlwind.TickCount > 1 && GMaul.Whirlwind.TickDamage < GMoves[static_cast<uint8>(ECalAction::Cleave)].Damage);
static_assert(GMoves[static_cast<uint8>(ECalAction::Blaze)].BurnDamage == GPulse.Blaze.PoolTickDamage);
static_assert(GMoves[static_cast<uint8>(ECalAction::Blaze)].BurnTicks == GPulse.Blaze.PoolTicks);
static_assert(GMoves[static_cast<uint8>(ECalAction::Beam)].Damage == GPulse.Beam.TickDamage);
static_assert(GPulse.Beam.TickCount > 1 && GPulse.Beam.TickDamage < GMoves[static_cast<uint8>(ECalAction::PulseBolt)].Damage);
static_assert(GMoves[static_cast<uint8>(ECalAction::Overdrive)].Damage == 0);
static_assert(GMoves[static_cast<uint8>(ECalAction::HealBeam)].Damage == 0);
static_assert(GMoves[static_cast<uint8>(ECalAction::Circle)].Damage == 0);
static_assert(GMoves[static_cast<uint8>(ECalAction::Purge)].Damage == 0);
static_assert(GMoves[static_cast<uint8>(ECalAction::Mark)].Damage == 0);
static_assert(GMoves[static_cast<uint8>(ECalAction::Beacon)].Damage == 0);
static_assert(GMender.Circle.TickCount > 1 && GMender.Circle.HealPerTick < GMender.Purge.BurstHeal);
static_assert(GMender.HealBeam.HealPerTick < GMender.Purge.BurstHeal);
{action_asserts}
{bow_asserts}

float NormalizedAlphaT(float Alpha, float MinTap, const TCHAR* CallerName)
{{
	if (!FMath::IsFinite(Alpha))
	{{
		UE_LOG(LogCalyx, Warning, TEXT("%s: non-finite charge alpha; clamping to 0.0"), CallerName);
		Alpha = 0.0f;
	}}
	const float Clamped = FMath::Clamp(FMath::Max(MinTap, Alpha), 0.0f, 1.0f);
	const float Denom = FMath::Max(1e-6f, 1.0f - MinTap);
	return FMath::Clamp((Clamped - MinTap) / Denom, 0.0f, 1.0f);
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

ECalAction Skill(ECalyxWeapon Weapon, int32 Slot)
{{
	if (!CalyxRoster::Valid(Weapon))
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Skill: invalid ECalyxWeapon (%u); returning None"), static_cast<uint32>(Weapon));
		return ECalAction::None;
	}}
	if (Slot < 0 || Slot >= SkillSlotCount)
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Skill: invalid slot %d for %s (expected 0..%d); returning None"), Slot, CalyxRoster::Label(Weapon), SkillSlotCount - 1);
		return ECalAction::None;
	}}
	return GWeaponSkills[static_cast<uint8>(Weapon)][Slot];
}}

ECalAction Skill(bool bBow, int32 Slot)
{{
	return Skill(bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear, Slot);
}}

ECalyxWeapon WeaponFor(ECalAction Action)
{{
	const uint8 Index = static_cast<uint8>(Action);
	if (Index >= static_cast<uint8>(ActionCount))
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::WeaponFor: invalid ECalAction (%u); returning Spear"), static_cast<uint32>(Index));
		return ECalyxWeapon::Spear;
	}}
	return GActionWeapons[Index];
}}

ECalAction Primary(ECalyxWeapon Weapon)
{{
	if (!CalyxRoster::Valid(Weapon))
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Primary: invalid ECalyxWeapon (%u); returning None"), static_cast<uint32>(Weapon));
		return ECalAction::None;
	}}
	return GPrimaryActions[static_cast<uint8>(Weapon)];
}}

ECalAction Secondary(ECalyxWeapon Weapon)
{{
	if (!CalyxRoster::Valid(Weapon))
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Secondary: invalid ECalyxWeapon (%u); returning None"), static_cast<uint32>(Weapon));
		return ECalAction::None;
	}}
	return GSecondaryActions[static_cast<uint8>(Weapon)];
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

const FCalPacing& Pacing()
{{
	return GPacing;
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

const FCalMaul& Maul()
{{
	return GMaul;
}}

const FCalPulse& Pulse()
{{
	return GPulse;
}}

const FCalMender& Mender()
{{
	return GMender;
}}

const FCalWeaponInfo& WeaponInfo(ECalyxWeapon Weapon)
{{
	if (!CalyxRoster::Valid(Weapon))
	{{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::WeaponInfo: invalid ECalyxWeapon (%u); returning empty info"), static_cast<uint32>(Weapon));
		return GInvalidWeaponInfo;
	}}
	return GWeaponInfos[static_cast<uint8>(Weapon)];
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
	const float T = NormalizedAlphaT(DrawAlpha, GBow.Draw.MinTapDraw, TEXT("CalyxWeapons::EvalDrawDamage"));
	const float Raw = static_cast<float>(GBow.Draw.MinDamage)
		+ static_cast<float>(GBow.Draw.MaxDamage - GBow.Draw.MinDamage) * T;
	return FMath::RoundToInt(Raw);
}}

float EvalDrawSpeedCmPerSec(float DrawAlpha)
{{
	const float T = NormalizedAlphaT(DrawAlpha, GBow.Draw.MinTapDraw, TEXT("CalyxWeapons::EvalDrawSpeedCmPerSec"));
	return GBow.Draw.MinSpeedCmPerSec + (GBow.Draw.MaxSpeedCmPerSec - GBow.Draw.MinSpeedCmPerSec) * T;
}}

int32 EvalMaulSmashDamage(float ChargeAlpha)
{{
	const float T = NormalizedAlphaT(ChargeAlpha, GMaul.Charge.MinTapCharge, TEXT("CalyxWeapons::EvalMaulSmashDamage"));
	const float Raw = static_cast<float>(GMaul.Charge.MinDamage)
		+ static_cast<float>(GMaul.Charge.MaxDamage - GMaul.Charge.MinDamage) * T;
	return FMath::RoundToInt(Raw);
}}

int32 EvalPulseLobDamage(float ChargeAlpha)
{{
	const float T = NormalizedAlphaT(ChargeAlpha, GPulse.Charge.MinTapCharge, TEXT("CalyxWeapons::EvalPulseLobDamage"));
	const float Raw = static_cast<float>(GPulse.Charge.MinDamage)
		+ static_cast<float>(GPulse.Charge.MaxDamage - GPulse.Charge.MinDamage) * T;
	return FMath::RoundToInt(Raw);
}}

float EvalPulseLobSpeedCmPerSec(float ChargeAlpha)
{{
	const float T = NormalizedAlphaT(ChargeAlpha, GPulse.Charge.MinTapCharge, TEXT("CalyxWeapons::EvalPulseLobSpeedCmPerSec"));
	return GPulse.Charge.MinSpeedCmPerSec + (GPulse.Charge.MaxSpeedCmPerSec - GPulse.Charge.MinSpeedCmPerSec) * T;
}}

float EvalPulseLobRadiusCm(float ChargeAlpha)
{{
	const float T = NormalizedAlphaT(ChargeAlpha, GPulse.Charge.MinTapCharge, TEXT("CalyxWeapons::EvalPulseLobRadiusCm"));
	return GPulse.Charge.MinRadiusCm + (GPulse.Charge.MaxRadiusCm - GPulse.Charge.MinRadiusCm) * T;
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


def _extract_baseline_subset(local_data: dict[str, Any], base_data: dict[str, Any]) -> dict[str, Any]:
    subset: dict[str, Any] = {}
    for key in base_data:
        if key == "weapons":
            local_weapons = local_data.get("weapons", {})
            subset["weapons"] = {
                w: local_weapons.get(w) for w in base_data["weapons"]
            }
        else:
            subset[key] = local_data.get(key)
    return subset


def run_check_baseline(input_path: Path, baseline_path: Path) -> int:
    local_data = load_json(input_path)
    base_data = load_json(baseline_path)
    local_subset = _extract_baseline_subset(local_data, base_data)
    if local_subset == base_data:
        print(f"OK: {input_path} preserves baseline {baseline_path} exactly (shared root, spear, and bow values unchanged).")
        return 0
    local_txt = json.dumps(local_subset, indent=2, sort_keys=True).splitlines(keepends=True)
    base_txt = json.dumps(base_data, indent=2, sort_keys=True).splitlines(keepends=True)
    print(f"DRIFT: {input_path} differs from baseline {baseline_path} in shared root/spear/bow entries:", file=sys.stderr)
    sys.stderr.writelines(
        difflib.unified_diff(base_txt, local_txt, fromfile=str(baseline_path), tofile=str(input_path), n=2)
    )
    return 1


def run_self_test(input_path: Path) -> int:
    """Runs offline unit tests covering unit conversions, validation errors, determinism, and --check."""
    raw = load_json(input_path)
    model = parse_and_validate(raw)

    # 1. Verify exact action order, count, and weapon ownership.
    assert len(ACTION_ORDER) == 31
    assert len(model["Moves"]) == 31
    assert tuple(m["Action"] for m in model["Moves"]) == ACTION_ORDER
    expected_new_indices = {
        "MaulSwing": 13,
        "MaulSmash": 14,
        "Cleave": 15,
        "Whirlwind": 16,
        "Leap": 17,
        "Overdrive": 18,
        "PulseBolt": 19,
        "PulseLob": 20,
        "Blaze": 21,
        "Tether": 22,
        "Nova": 23,
        "Beam": 24,
        "MenderBolt": 25,
        "HealBeam": 26,
        "Circle": 27,
        "Purge": 28,
        "Mark": 29,
        "Beacon": 30,
    }
    for action_name, expected_idx in expected_new_indices.items():
        assert ACTION_ORDER.index(action_name) == expected_idx

    # 2. Verify key conversions from baseline design numbers (unchanged).
    assert math.isclose(model["Timing"]["TickSec"], 0.05)
    assert math.isclose(model["Timing"]["InputBufferSec"], 0.3)
    assert math.isclose(model["Timing"]["SwapDurationSec"], 0.5)
    assert math.isclose(model["Timing"]["AutoHolsterSec"], 5.0)
    assert model["Timing"]["RollIFrameTicks"] == 7
    assert math.isclose(model["Timing"]["RollIFrameSec"], 0.35)
    assert set(model["Pacing"]) == set(PACING_ORDER)
    assert math.isclose(model["Pacing"]["SharedCooldownSec"], 1.0)
    assert math.isclose(model["Pacing"]["KeptPressSec"], 0.3)
    assert math.isclose(model["Pacing"]["FullDrawSec"], 0.9)
    assert math.isclose(model["Pacing"]["SnapDrawAt"], 0.4)
    assert math.isclose(model["Pacing"]["MeleeStepCm"], 50.0)

    assert model["Fighter"]["MaxHp"] == 100
    assert math.isclose(model["Fighter"]["RegenPerSec"], 20.0)
    assert model["Target"]["MaxHp"] == 500
    assert math.isclose(model["Target"]["ExposedMultiplier"], 1.5)
    assert math.isclose(model["Target"]["DisengageHealPerSec"], 60.0)

    by_action = {m["Action"]: m for m in model["Moves"]}
    assert len(by_action) == 31
    assert math.isclose(by_action["Thrust1"]["ReachCm"], 270.0)
    assert math.isclose(by_action["Thrust1"]["HalfAngleDeg"], math.degrees(0.58))
    assert math.isclose(by_action["Thrust1"]["DurationSec"], 0.6)
    assert math.isclose(by_action["Thrust3"]["ChainSec"], 0.9)
    # The next thrust may not start before the last one has ended.
    for thrust in ("Thrust1", "Thrust2", "Thrust3"):
        assert math.isclose(by_action[thrust]["ChainSec"], by_action[thrust]["DurationSec"])
    assert by_action["Slam"]["EmpoweredChargeCost"] == 30
    assert by_action["Slam"]["EmpoweredBonusDamage"] == raw["weapons"]["spear"]["skills"][2]["empoweredBonusDamage"]
    assert math.isclose(by_action["Slam"]["ExposedSec"], 5.0)
    assert math.isclose(by_action["Slam"]["StaggerDelaySec"], 2.2)
    assert math.isclose(by_action["Taunt"]["RadiusCm"], 650.0)
    assert math.isclose(by_action["Taunt"]["ShieldSec"], 2.6)
    assert math.isclose(by_action["Dome"]["DurationSec"], 0.45)
    assert math.isclose(by_action["Dome"]["FieldDurationSec"], 3.5)
    assert math.isclose(by_action["Dome"]["RadiusCm"], 450.0)
    assert by_action["Arrow"]["Damage"] == model["Bow"]["Draw"]["MaxDamage"]
    assert math.isclose(by_action["Arrow"]["SpeedCmPerSec"], 4200.0)
    assert math.isclose(by_action["Arrow"]["RecoverySec"], 0.25)
    for skill_arrow, draw_sec in (("Fire", 0.5), ("Frost", 0.5), ("Tear", 0.5), ("Volley", 0.8)):
        assert math.isclose(by_action[skill_arrow]["WindupSec"], draw_sec)
        assert math.isclose(by_action[skill_arrow]["DurationSec"], draw_sec + by_action["Arrow"]["DurationSec"])
    assert by_action["Fire"]["BurnDamage"] == raw["weapons"]["bow"]["skills"][0]["burnDamage"]
    assert math.isclose(by_action["Fire"]["BurnIntervalSec"], 0.75)
    assert by_action["Fire"]["BurnTicks"] == 4
    assert math.isclose(by_action["Frost"]["ExposedSec"], 6.0)
    assert math.isclose(by_action["Frost"]["ChillDelaySec"], 0.25)
    assert by_action["Tear"]["BlastDamage"] == raw["weapons"]["bow"]["skills"][2]["blastDamage"]
    assert math.isclose(by_action["Tear"]["BlastDelaySec"], 0.35)
    assert by_action["Volley"]["ProjectileCount"] == 3
    assert [round(s["SpeedCmPerSec"]) for s in model["VolleyShots"]] == [3800, 3500, 3200]
    assert math.isclose(model["VolleyShots"][1]["YawOffsetDeg"], math.degrees(0.025))
    assert math.isclose(model["VolleyShots"][2]["YawOffsetDeg"], math.degrees(-0.025))
    assert math.isclose(model["VolleyShots"][1]["PitchOffsetDeg"], math.degrees(0.01))

    # 3. Verify bBow is true strictly for actual Hunter Bow actions.
    bow_actions = {"Arrow", "Fire", "Frost", "Tear", "Volley"}
    for name, move in by_action.items():
        assert move["bBow"] is (name in bow_actions), f"bBow mismatch on {name}"

    # 4. Verify new roles metadata, native conversions, and repeated-tick vs single-hit invariants.
    assert model["Maul"]["Name"] == "Shock-Maul"
    assert model["Maul"]["Role"] == "Bruiser"
    smash_raw = raw["weapons"]["maul"]["smash"]
    maul_skills_raw = raw["weapons"]["maul"]["skills"]
    pulse_skills_raw = raw["weapons"]["pulse"]["skills"]
    assert model["Maul"]["Charge"]["MinDamage"] == smash_raw["minDamage"]
    assert model["Maul"]["Charge"]["MaxDamage"] == smash_raw["maxDamage"]
    assert math.isclose(model["Maul"]["Charge"]["FullChargeSec"], 1.0)
    assert math.isclose(by_action["MaulSwing"]["ReachCm"], 310.0)
    assert math.isclose(by_action["MaulSwing"]["HalfAngleDeg"], math.degrees(0.95))
    assert math.isclose(by_action["MaulSmash"]["ReachCm"], 340.0)
    assert by_action["MaulSmash"]["Damage"] == smash_raw["maxDamage"]
    assert by_action["Cleave"]["SkillSlot"] == 0 and by_action["Cleave"]["Damage"] == maul_skills_raw[0]["damage"]
    assert by_action["Whirlwind"]["SkillSlot"] == 1 and by_action["Whirlwind"]["Damage"] == maul_skills_raw[1]["tickDamage"]
    assert model["Maul"]["Whirlwind"]["TickDamage"] == maul_skills_raw[1]["tickDamage"]
    assert model["Maul"]["Whirlwind"]["TickCount"] == 4
    assert math.isclose(model["Maul"]["Whirlwind"]["TickIntervalSec"], 0.25)
    assert by_action["Whirlwind"]["Damage"] < by_action["Cleave"]["Damage"]
    assert by_action["Whirlwind"]["Damage"] * model["Maul"]["Whirlwind"]["TickCount"] > by_action["Cleave"]["Damage"]
    assert by_action["Leap"]["SkillSlot"] == 2 and by_action["Leap"]["Damage"] == maul_skills_raw[2]["damage"]
    assert math.isclose(model["Maul"]["Leap"]["PartTearMultiplier"], 1.75)
    assert by_action["Overdrive"]["SkillSlot"] == 3 and by_action["Overdrive"]["Damage"] == 0
    assert math.isclose(by_action["Overdrive"]["FieldDurationSec"], 6.0)

    assert model["Pulse"]["Name"] == "Pulse Staff"
    assert model["Pulse"]["Role"] == "Control"
    assert by_action["PulseBolt"]["Damage"] == raw["weapons"]["pulse"]["primary"]["damage"] and math.isclose(by_action["PulseBolt"]["SpeedCmPerSec"], 3400.0)
    assert by_action["PulseLob"]["Damage"] == raw["weapons"]["pulse"]["lob"]["maxDamage"] and math.isclose(by_action["PulseLob"]["RadiusCm"], 400.0)
    assert by_action["Blaze"]["SkillSlot"] == 0 and by_action["Blaze"]["Damage"] == pulse_skills_raw[0]["damage"]
    assert by_action["Blaze"]["BurnDamage"] == pulse_skills_raw[0]["burnDamage"] and by_action["Blaze"]["BurnTicks"] == 5
    assert math.isclose(by_action["Blaze"]["BurnIntervalSec"], 0.8)
    assert by_action["Tether"]["SkillSlot"] == 1 and by_action["Tether"]["Damage"] == pulse_skills_raw[1]["damage"]
    assert math.isclose(model["Pulse"]["Tether"]["RootSec"], 2.0)
    assert math.isclose(model["Pulse"]["Tether"]["SlowMultiplier"], 0.45)
    assert by_action["Nova"]["SkillSlot"] == 2 and by_action["Nova"]["Damage"] == pulse_skills_raw[2]["damage"]
    assert math.isclose(by_action["Nova"]["ExposedSec"], 6.0)
    assert by_action["Beam"]["SkillSlot"] == 3 and by_action["Beam"]["Damage"] == pulse_skills_raw[3]["tickDamage"]
    assert model["Pulse"]["Beam"]["TickCount"] == 8 and math.isclose(model["Pulse"]["Beam"]["TickIntervalSec"], 0.2)
    assert by_action["Beam"]["Damage"] < by_action["PulseBolt"]["Damage"]
    assert by_action["Beam"]["Damage"] * model["Pulse"]["Beam"]["TickCount"] > by_action["PulseLob"]["Damage"]

    assert model["Mender"]["Name"] == "Mender's Staff"
    assert model["Mender"]["Role"] == "Support"
    assert by_action["MenderBolt"]["Damage"] == raw["weapons"]["mender"]["primary"]["damage"] and math.isclose(by_action["MenderBolt"]["SpeedCmPerSec"], 3200.0)
    assert by_action["HealBeam"]["Damage"] == 0 and model["Mender"]["HealBeam"]["HealPerTick"] == 8
    assert by_action["Circle"]["SkillSlot"] == 0 and by_action["Circle"]["Damage"] == 0
    assert model["Mender"]["Circle"]["HealPerTick"] == 10 and model["Mender"]["Circle"]["TickCount"] == 6
    assert by_action["Purge"]["SkillSlot"] == 1 and by_action["Purge"]["Damage"] == 0
    assert model["Mender"]["Purge"]["BurstHeal"] == 28
    assert model["Mender"]["Circle"]["HealPerTick"] < model["Mender"]["Purge"]["BurstHeal"]
    assert model["Mender"]["Circle"]["HealPerTick"] * model["Mender"]["Circle"]["TickCount"] == 60 > model["Mender"]["Purge"]["BurstHeal"]
    assert by_action["Mark"]["SkillSlot"] == 2 and by_action["Mark"]["Damage"] == 0
    assert math.isclose(model["Mender"]["Mark"]["PartyDamageMultiplier"], 1.2)
    assert by_action["Beacon"]["SkillSlot"] == 3 and by_action["Beacon"]["Damage"] == 0
    assert math.isclose(by_action["Beacon"]["ShieldSec"], 3.5)
    assert math.isclose(model["Mender"]["Beacon"]["ReviveSpeedMultiplier"], 2.0)

    # Single-hit new offensive moves must have zero burn/blast ticks.
    for single_hit in ("MaulSwing", "MaulSmash", "Cleave", "Leap", "PulseBolt", "PulseLob", "Tether", "Nova", "MenderBolt"):
        m = by_action[single_hit]
        assert m["Damage"] > 0
        assert m["BurnDamage"] == 0 and m["BurnTicks"] == 0 and m["BlastDamage"] == 0
        assert math.isclose(m["RecoveryStartSec"], m["WindupSec"] + m["ActiveSec"])
        assert math.isclose(m["DurationSec"], m["WindupSec"] + m["ActiveSec"] + m["RecoverySec"])

    # 5. Determinism check.
    cpp_a = render_cpp(model)
    cpp_b = render_cpp(parse_and_validate(copy.deepcopy(raw)))
    assert cpp_a == cpp_b, "Output is not deterministic"

    # 6. Round-trip generate + --check + stale detection in temp dir.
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
        # Mutate legacy input tuning value -> --check must catch stale C++.
        mutated = copy.deepcopy(raw)
        mutated["weapons"]["spear"]["combo"][0]["damage"] = 99
        tmp_in.write_text(json.dumps(mutated, indent=2), encoding="utf-8", newline="\n")
        assert run_generate(tmp_in, tmp_out, check_only=True) == 1
        # Mutate new role tuning value -> --check must catch stale C++.
        mutated_new = copy.deepcopy(raw)
        mutated_new["weapons"]["maul"]["skills"][1]["tickDamage"] += 1
        tmp_in.write_text(json.dumps(mutated_new, indent=2), encoding="utf-8", newline="\n")
        assert run_generate(tmp_in, tmp_out, check_only=True) == 1

    # 7. Invalid schema inputs must raise ValidationError.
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
    c5["weapons"]["bow"]["draw"]["minDamage"] = 500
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

    c10 = copy.deepcopy(raw)
    del c10["weapons"]["mender"]
    bad_cases.append(("missing new weapon key", c10))

    c11 = copy.deepcopy(raw)
    c11["weapons"]["maul"]["skills"] = c11["weapons"]["maul"]["skills"][:3]
    bad_cases.append(("maul skills wrong array len", c11))

    c12 = copy.deepcopy(raw)
    c12["weapons"]["maul"]["skills"][0], c12["weapons"]["maul"]["skills"][1] = (
        c12["weapons"]["maul"]["skills"][1],
        c12["weapons"]["maul"]["skills"][0],
    )
    bad_cases.append(("maul skills out of order", c12))

    c13 = copy.deepcopy(raw)
    c13["weapons"]["maul"]["skills"][1]["tickCount"] = 1
    bad_cases.append(("whirlwind tickCount < 2", c13))

    c14 = copy.deepcopy(raw)
    c14["weapons"]["maul"]["skills"][1]["tickCount"] = 5
    bad_cases.append(("whirlwind ticks exceed activeMs", c14))

    c15 = copy.deepcopy(raw)
    c15["weapons"]["maul"]["skills"][1]["tickDamage"] = 600
    bad_cases.append(("whirlwind per-tick damage >= single-hit cleave", c15))

    c16 = copy.deepcopy(raw)
    c16["weapons"]["pulse"]["lob"]["minRadius"] = 5.0
    bad_cases.append(("pulseLob minRadius > maxRadius", c16))

    c17 = copy.deepcopy(raw)
    c17["weapons"]["pulse"]["skills"][0]["burnTicks"] = 6
    bad_cases.append(("blaze burn ticks exceed fieldDurationMs", c17))

    c18 = copy.deepcopy(raw)
    c18["weapons"]["pulse"]["skills"][3]["tickDamage"] = 300
    bad_cases.append(("beam per-tick damage >= single-hit pulseBolt", c18))

    c19 = copy.deepcopy(raw)
    c19["weapons"]["pulse"]["skills"][1]["slowMultiplier"] = 1.0
    bad_cases.append(("tether slowMultiplier >= 1", c19))

    c20 = copy.deepcopy(raw)
    c20["weapons"]["mender"]["skills"][0]["healPerTick"] = 300
    bad_cases.append(("circle per-tick heal >= single burst purge heal", c20))

    c21 = copy.deepcopy(raw)
    c21["weapons"]["mender"]["skills"][2]["partyDamageMultiplier"] = 1.0
    bad_cases.append(("mark partyDamageMultiplier <= 1", c21))

    c22 = copy.deepcopy(raw)
    c22["weapons"]["mender"]["skills"][3]["reviveSpeedMultiplier"] = 1.0
    bad_cases.append(("beacon reviveSpeedMultiplier <= 1", c22))

    c23 = copy.deepcopy(raw)
    c23["pacing"]["fullDrawAt"] = 0.3
    bad_cases.append(("a full draw before the snap shot", c23))

    c24 = copy.deepcopy(raw)
    c24["pacing"]["moveShares"]["melee"] = 1.5
    bad_cases.append(("moving faster while attacking", c24))

    c25 = copy.deepcopy(raw)
    del c25["weapons"]["bow"]["skills"][3]["drawMs"]
    bad_cases.append(("volley without a draw time", c25))

    for label, case in bad_cases:
        try:
            parse_and_validate(case)
        except ValidationError:
            pass
        else:
            raise AssertionError(f"Expected ValidationError for case: {label}")

    print(f"SELF-TEST OK: verified 31 actions, conversions, determinism, --check staleness, and {len(bad_cases)} invalid-input cases.")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate or verify CalyxWeaponData.cpp from Weapons.json.")
    parser.add_argument("--input", type=Path, default=DEFAULT_INPUT, help="Path to Unreal Weapons.json")
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT, help="Path to CalyxWeaponData.cpp")
    parser.add_argument("--baseline", type=Path, default=BASELINE_JSON, help="Path to shared baseline weapons.json")
    parser.add_argument("--check", action="store_true", help="Verify output is up to date without writing")
    parser.add_argument("--check-baseline", action="store_true", help="Compare baseline root/spear/bow against shared baseline JSON")
    parser.add_argument("--self-test", action="store_true", help="Run offline validation and staleness self-tests")
    args = parser.parse_args(argv)

    try:
        if args.self_test:
            return run_self_test(args.input)
        if args.check_baseline:
            return run_check_baseline(args.input, args.baseline)
        return run_generate(args.input, args.output, check_only=args.check)
    except ValidationError as exc:
        print(f"VALIDATION ERROR: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
