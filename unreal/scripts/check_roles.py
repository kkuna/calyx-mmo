"""Controlled private-loopback Part 8 co-op role verification runner & offline verifier.

Runs a 4- or 5-world headless client group (1 client process via HuntClientGroup) against a
separate real loopback dedicated server (2 UE processes total) using isolated local save slots
under `Calyx/Saved/ProfileTests/<uniqueAlnum>/Reach.sqlite`.

Verifies Docs/04 Part 8 (all 5 weapon roles by default, or dependable 4-role core path via
`--players 4`):
- Role 1 (Slot 1, Bram Vanguard): Arc-Spear + Kinetic Shield (guard, taunt, aggro, cone turn-away)
- Role 2 (Slot 2, Korr Bruiser):  Shock-Maul via real camp armory RPC + all 4 Maul skills
- Role 3 (Slot 3, Vex Ranger):    Hunter Bow via genuine Q swap + weakpoint & Hunter's Mark hits
- Role 4 (Slot 4, Sera Mender):   Mender's Staff via real camp armory RPC (Circle, Purge Burn
                                  cleanse, Heal Beam, Beacon shield, Hunter's Mark, healing threat)
- Role 5 (Slot 5, Nyx Caster):    Pulse Staff via real camp armory RPC + all 4 Pulse skills
                                  (Blaze Bomb + pool ticks, Shock Tether, Cryo Nova, Overload Beam)

Also audits loopback-only sockets (`endpoints.json`), client-visible owner-only state,
authoritative server events (`server.jsonl`), reliable `ClientStrike` hit receipts (`client*.jsonl`),
and offline read-only SQLite Backup API persistence of characters, items, and weapon mastery.

Zero external dependencies beyond stdlib and `local_runtime.py`.
"""
from __future__ import annotations

import argparse
import ipaddress
import json
import os
from pathlib import Path
import re
import socket
import sqlite3
import sys
import time

from check_bull_save import expected_bull_rewards

try:
    from local_runtime import ROOT, LocalRuntime
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
    try:
        from local_runtime import ROOT, LocalRuntime
    except ImportError:
        rt.port = 17857
        ROOT = Path(__file__).resolve().parents[1]
        LocalRuntime = None

# Stable ECalAction IDs (CalyxWeaponData.h)
ACT_LUNGE = 4
ACT_TAUNT = 5
ACT_CLEAVE = 15
ACT_WHIRLWIND = 16
ACT_LEAP = 17
ACT_OVERDRIVE = 18
ACT_PULSE_BOLT = 19
ACT_PULSE_LOB = 20
ACT_BLAZE = 21
ACT_TETHER = 22
ACT_NOVA = 23
ACT_BEAM = 24
ACT_HEAL_BEAM = 26
ACT_CIRCLE = 27
ACT_PURGE = 28
ACT_MARK = 29
ACT_BEACON = 30

# Stable ECalyxWeapon IDs (CalyxWeaponKind.h)
WEP_SPEAR = 0
WEP_BOW = 1
WEP_MAUL = 2
WEP_PULSE = 3
WEP_MENDER = 4

# Stable ECalItem IDs (CalyxProfileTypes.h)
ITEM_ARC_SPEAR = 1
ITEM_HUNTER_BOW = 2
ITEM_BULL_GAUNTLETS = 8
ITEM_FOCUS_COIL = 13
ITEM_SHOCK_MAUL = 18
ITEM_PULSE_STAFF = 19
ITEM_MENDER_STAFF = 20

# Stable ECalSlot IDs (CalyxProfileTypes.h)
SLOT_NONE = 0
SLOT_PRIMARY = 1
SLOT_SECONDARY = 2

MASTERY_LV2_XP = 120

ROLE_EXPECTATIONS = {
    1: {
        "name": "Bram Vanguard",
        "primary": WEP_SPEAR,
        "secondary": WEP_BOW,
        "combat_weapon": WEP_SPEAR,
        "mastery_key": "spear",
        "primary_item": ITEM_ARC_SPEAR,
        "secondary_item": ITEM_HUNTER_BOW,
        "armory_call": False,
        "items_after_armory": 8,
        "final_items": 10,
        "final_rev": 4,  # 1 create + 1 mastery + 1 bull kill + 1 bull award
    },
    2: {
        "name": "Korr Bruiser",
        "primary": WEP_MAUL,
        "secondary": WEP_BOW,
        "combat_weapon": WEP_MAUL,
        "mastery_key": "maul",
        "primary_item": ITEM_SHOCK_MAUL,
        "secondary_item": ITEM_HUNTER_BOW,
        "armory_call": True,
        "items_after_armory": 9,
        "final_items": 11,
        "final_rev": 5,  # 1 create + 1 armory + 1 mastery + 1 bull kill + 1 bull award
    },
    3: {
        "name": "Vex Ranger",
        "primary": WEP_SPEAR,
        "secondary": WEP_BOW,
        "combat_weapon": WEP_BOW,
        "mastery_key": "bow",
        "primary_item": ITEM_ARC_SPEAR,
        "secondary_item": ITEM_HUNTER_BOW,
        "armory_call": False,
        "items_after_armory": 8,
        "final_items": 10,
        "final_rev": 4,  # 1 create + 1 mastery + 1 bull kill + 1 bull award
    },
    4: {
        "name": "Sera Mender",
        "primary": WEP_MENDER,
        "secondary": WEP_BOW,
        "combat_weapon": WEP_MENDER,
        "mastery_key": "mender",
        "primary_item": ITEM_MENDER_STAFF,
        "secondary_item": ITEM_HUNTER_BOW,
        "armory_call": True,
        "items_after_armory": 9,
        "final_items": 11,
        "final_rev": 5,  # 1 create + 1 armory + 1 mastery + 1 bull kill + 1 bull award
    },
    5: {
        "name": "Nyx Caster",
        "primary": WEP_PULSE,
        "secondary": WEP_BOW,
        "combat_weapon": WEP_PULSE,
        "mastery_key": "pulse",
        "primary_item": ITEM_PULSE_STAFF,
        "secondary_item": ITEM_HUNTER_BOW,
        "armory_call": True,
        "items_after_armory": 9,
        "final_items": 11,
        "final_rev": 5,  # 1 create + 1 armory + 1 mastery + 1 bull kill + 1 bull award
    },
}

MAX_DB_FILE_BYTES = 64 * 1024 * 1024
MAX_BACKUP_PAGES = 16384
MAX_QUERY_ROWS = 1000
VALID_TEST_ID_RE = re.compile(r"^[A-Za-z0-9]{4,40}$")


def _read_text(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace") if path.is_file() else ""


def _load_jsonl(path: Path) -> list[dict]:
    rows: list[dict] = []
    if not path.is_file():
        return rows
    for raw in _read_text(path).splitlines():
        line = raw.strip()
        if not line:
            continue
        try:
            obj = json.loads(line)
            if isinstance(obj, dict):
                rows.append(obj)
        except json.JSONDecodeError:
            continue
    return rows


def _wait_port_free(port: int, timeout: float = 15.0) -> None:
    deadline = time.monotonic() + timeout
    while True:
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
                probe.bind(("127.0.0.1", port))
            return
        except OSError:
            if time.monotonic() >= deadline:
                raise RuntimeError(f"Loopback UDP port {port} stayed busy after {timeout:.0f}s")
            time.sleep(0.15)


def _default_profile_tests_root() -> Path:
    for parent in Path(__file__).resolve().parents:
        if (parent / "Calyx" / "Calyx.uproject").is_file():
            return parent / "Calyx" / "Saved" / "ProfileTests"
    return ROOT / "Calyx" / "Saved" / "ProfileTests"


def _resolve_isolated_db_path(
    run_dir: Path,
    profile_test_id: str | None = None,
    profile_tests_root: Path | None = None,
) -> tuple[Path | None, str | None, str | None]:
    run_meta = {}
    run_json = run_dir / "run.json"
    if run_json.is_file():
        try:
            run_meta = json.loads(_read_text(run_json))
        except json.JSONDecodeError:
            run_meta = {}

    tid = profile_test_id or run_meta.get("profileTestId")
    if not isinstance(tid, str) or not VALID_TEST_ID_RE.fullmatch(tid):
        return None, tid, f"invalid or missing profileTestId {tid!r}"

    tests_root = (profile_tests_root or _default_profile_tests_root()).resolve()
    expected_dir = (tests_root / tid).resolve()
    expected_file = (expected_dir / "Reach.sqlite").resolve()
    if not expected_dir.is_relative_to(tests_root) or expected_dir == tests_root:
        return None, tid, f"DB dir escapes ProfileTests root: {expected_dir}"
    return expected_file, tid, None


def _backup_sqlite_readonly(db_path: Path) -> tuple[sqlite3.Connection | None, dict, str | None]:
    meta = {
        "dbPath": str(db_path),
        "dbBytes": 0,
        "walBytes": 0,
        "backupPagesCopied": 0,
        "backupTotalPages": 0,
    }
    if not db_path.is_file():
        return None, meta, f"missing SQLite database: {db_path}"
    size = db_path.stat().st_size
    meta["dbBytes"] = size
    if size <= 0 or size > MAX_DB_FILE_BYTES:
        return None, meta, f"SQLite size out of bounds ({size}B)"

    wal_path = Path(str(db_path) + "-wal")
    meta["walBytes"] = wal_path.stat().st_size if wal_path.is_file() else 0

    src_uri = f"{db_path.resolve().as_uri()}?mode=ro"
    src_conn: sqlite3.Connection | None = None
    mem_conn: sqlite3.Connection | None = None
    try:
        src_conn = sqlite3.connect(src_uri, uri=True, timeout=2.0)
        mem_conn = sqlite3.connect(":memory:")
        steps = {"total": 0, "copied": 0}

        def on_progress(_status: int, remaining: int, total: int) -> None:
            steps["total"] = total
            steps["copied"] = max(0, total - remaining)
            if total > MAX_BACKUP_PAGES:
                raise RuntimeError(f"SQLite page count {total} exceeds limit {MAX_BACKUP_PAGES}")

        src_conn.backup(mem_conn, pages=128, progress=on_progress)
        meta["backupTotalPages"] = steps["total"]
        meta["backupPagesCopied"] = steps["copied"]
        mem_conn.execute("PRAGMA query_only = ON;")
        return mem_conn, meta, None
    except Exception as exc:
        if mem_conn is not None:
            mem_conn.close()
        return None, meta, f"SQLite read-only backup failed: {exc}"
    finally:
        if src_conn is not None:
            src_conn.close()


def _has_bad_log_line(text: str) -> list[str]:
    bad_tokens = (
        "Ensure condition failed",
        "LogCalyx: Error",
        "ROLECHECK FAIL",
        "ROLECHECK SERVER FAIL",
        "Fatal error:",
    )
    hits = []
    for line in text.splitlines():
        if any(tok in line for tok in bad_tokens):
            hits.append(line.strip())
    return hits


def verify_run(
    run_dir: Path,
    players: int = 5,
    profile_test_id: str | None = None,
    profile_tests_root: Path | None = None,
) -> dict:
    checks: list[dict] = []
    metrics: dict = {"players": players}

    def record(name: str, ok: bool, detail: str) -> None:
        checks.append({"name": name, "ok": bool(ok), "detail": detail})

    # 1. Loopback-only endpoint audit
    ep_path = run_dir / "endpoints.json"
    if not ep_path.is_file():
        record("loopback_endpoints", False, f"missing {ep_path}")
    else:
        ep_data = json.loads(_read_text(ep_path))
        samples = ep_data.get("samples", 0)
        bad_ep = [
            rec for rec in ep_data.get("bound", [])
            if len(rec) < 4 or not ipaddress.ip_address(rec[2]).is_loopback
        ]
        record(
            "loopback_endpoints",
            samples > 0 and not bad_ep,
            f"samples={samples}, non_loopback={bad_ep}" if (samples <= 0 or bad_ep)
            else f"samples={samples}, all {len(ep_data.get('bound', []))} bound sockets strictly loopback",
        )

    # 2. Clean logs & explicit server/client group pass banners
    server_log_text = _read_text(run_dir / "server.log")
    roles_log_text = _read_text(run_dir / "roles.log")
    bad_server = _has_bad_log_line(server_log_text)
    bad_client = _has_bad_log_line(roles_log_text)
    missing_banners = []
    if f"ROLECHECK SERVER PASS roles={players}" not in server_log_text:
        missing_banners.append(f"server:missing ROLECHECK SERVER PASS roles={players}")
    if f"ROLECHECK GROUP PASS roles={players}" not in roles_log_text:
        missing_banners.append(f"roles:missing ROLECHECK GROUP PASS roles={players}")
    for r in range(1, players + 1):
        if f"ROLECHECK PASS role={r}" not in roles_log_text:
            missing_banners.append(f"roles:missing ROLECHECK PASS role={r}")
    record(
        "logs_and_pass_banners",
        not bad_server and not bad_client and not missing_banners,
        "; ".join((missing_banners + bad_server[:2] + bad_client[:2])[:4])
        if (bad_server or bad_client or missing_banners)
        else f"server + {players}-world group clean (0 errors/ensures, all pass banners present)",
    )

    # Load JSONL streams
    server_events = _load_jsonl(run_dir / "server.jsonl")
    client_events: dict[int, list[dict]] = {}
    for idx in range(1, players + 1):
        client_events[idx] = _load_jsonl(run_dir / f"client{idx}.jsonl")

    # 3. Server summary, armory pairing, Foundry staging
    summaries = [e for e in server_events if e.get("ev") == "role_server_summary"]
    summary = summaries[-1] if summaries else {}
    metrics["server_summary"] = summary

    armory_by_role = {
        e.get("role"): e for e in server_events if e.get("ev") == "role_armory_ok"
    }
    staged_by_role = {
        e.get("role"): e for e in server_events if e.get("ev") == "role_foundry_staged"
    }
    armory_errs = []
    for r in range(1, players + 1):
        exp = ROLE_EXPECTATIONS[r]
        ev = armory_by_role.get(r)
        if not ev:
            armory_errs.append(f"r{r}:missing_armory_ok")
        elif (
            ev.get("primary") != exp["primary"]
            or ev.get("secondary") != exp["secondary"]
            or ev.get("items") != exp["items_after_armory"]
        ):
            armory_errs.append(f"r{r}:armory_mismatch({ev})")
        if r not in staged_by_role:
            armory_errs.append(f"r{r}:missing_foundry_staged")
    record(
        "armory_pairing_and_staging",
        not armory_errs,
        "; ".join(armory_errs[:4]) if armory_errs
        else f"all {players} roles paired via camp armory & staged in Foundry with exact item counts",
    )

    # 4. Tank Vanguard: Spear Guard, Pulse Taunt, Aggro hold, Cone turn-away
    cone_events = [e for e in server_events if e.get("ev") == "role_cone"]
    turned_cones = [e for e in cone_events if e.get("turnedAway") == 1 and e.get("tankAggro") == 1]
    tank_aggro_frac = summary.get("tankAggroFrac", 0.0)
    tank_ok = (
        summary.get("guard") == 1
        and summary.get("taunt") == 1
        and summary.get("engagedSamples", 0) >= 10
        and tank_aggro_frac >= 0.55
        and len(turned_cones) >= 1
    )
    record(
        "vanguard_tank_aggro_and_cone_turnaway",
        tank_ok,
        (
            f"guard={summary.get('guard')}, taunt={summary.get('taunt')}, "
            f"aggroFrac={tank_aggro_frac:.3f} ({summary.get('tankAggroSamples')}/{summary.get('engagedSamples')}), "
            f"conesTurnedAway={len(turned_cones)}/{len(cone_events)}"
        ),
    )

    # Helper: gather authoritative server actions + reliable ClientStrike receipts per role
    server_actions_by_role: dict[int, set[int]] = {r: set() for r in range(1, players + 1)}
    for e in server_events:
        if e.get("ev") == "role_server_action" and e.get("role") in server_actions_by_role:
            server_actions_by_role[e["role"]].add(int(e.get("action", 0)))
    server_accepted_actions = {
        int(e.get("action", 0)) for e in server_events if e.get("ev") == "attack_accepted"
    }

    hits_by_role: dict[int, list[dict]] = {r: [] for r in range(1, players + 1)}
    progress_by_role: dict[int, dict] = {}
    for idx in range(1, players + 1):
        for e in client_events[idx]:
            ev_name = e.get("ev")
            if ev_name == "role_hit" and e.get("role") in hits_by_role:
                hits_by_role[e["role"]].append(e)
            elif ev_name == "role_progress" and e.get("role") in range(1, players + 1):
                progress_by_role[e["role"]] = e

    # 5. Bruiser Maul: all 4 skills (Cleave, Whirlwind multi-tick, Leap, Overdrive)
    r2_hits = hits_by_role[2]
    cleave_hits = sum(1 for h in r2_hits if h.get("action") == ACT_CLEAVE and h.get("dmg", 0) > 0)
    ww_hits = sum(1 for h in r2_hits if h.get("action") == ACT_WHIRLWIND and h.get("dmg", 0) > 0)
    leap_hits = sum(1 for h in r2_hits if h.get("action") == ACT_LEAP and h.get("dmg", 0) > 0)
    maul_ok = (
        summary.get("maulOverdrive") == 1
        and summary.get("maulCleave") == 1
        and summary.get("maulWhirlwind") == 1
        and summary.get("maulLeap") == 1
        and summary.get("exposed") == 1
        and cleave_hits >= 1
        and ww_hits >= 2
        and leap_hits >= 1
    )
    record(
        "bruiser_maul_all_four_skills",
        maul_ok,
        (
            f"overdrive={summary.get('maulOverdrive')}, exposed={summary.get('exposed')}, "
            f"cleaveHits={cleave_hits}, whirlwindHits={ww_hits}, leapHits={leap_hits}"
        ),
    )

    # 6. Ranger Bow: genuine Q swap + Bow hits + Hunter's Mark-boosted weakpoint hit
    r3_hits = hits_by_role[3]
    bow_hits = len(r3_hits)
    bow_weak = sum(1 for h in r3_hits if h.get("weak") == 1)
    bow_marked_weak = sum(1 for h in r3_hits if h.get("weak") == 1 and h.get("marked") == 1)
    r3_swaps = [e for e in server_events if e.get("ev") == "role_weapon_swap" and e.get("role") == 3]
    bow_ok = (len(r3_swaps) >= 1 and bow_hits >= 1 and bow_marked_weak >= 1
              and summary.get("rangerMarkedWeakHits", 0) >= 1)
    record(
        "ranger_bow_swap_and_marked_weakpoints",
        bow_ok,
        f"qSwaps={len(r3_swaps)}, bowHits={bow_hits}, weakHits={bow_weak}, markedWeakHits={bow_marked_weak}",
    )

    # 7. Mender Support: Verdant Circle, Burn Cleanse via Purge, Heal Beam, Beacon Shield, Mark, Healing Threat
    circle_evs = [e for e in server_events if e.get("ev") == "support_circle"]
    purge_evs = [e for e in server_events if e.get("ev") == "support_purge"]
    heal_evs = [e for e in server_events if e.get("ev") == "support_heal"]
    beacon_evs = [e for e in server_events if e.get("ev") == "support_beacon"]
    # One Mender in this party. Require actual restoration on another player from
    # each spell, not just a ground marker or a beam pointing at someone on full HP.
    caster = circle_evs[0].get("who") if circle_evs else None
    allied = [e for e in heal_evs if caster and e.get("by") == caster
              and e.get("to") and e["to"] != caster and int(e.get("restored", 0)) > 0]
    allied_heal_total = sum(int(e["restored"]) for e in allied)
    circle_heals = sum(int(e["restored"]) for e in allied if e.get("action") == ACT_CIRCLE)
    beam_heals = sum(int(e["restored"]) for e in allied if e.get("action") == ACT_HEAL_BEAM)
    purge_heals = sum(int(e["restored"]) for e in allied if e.get("action") == ACT_PURGE)
    purge_cleansed = sum(int(e.get("cleansed", 0)) for e in purge_evs if e.get("who") == caster)
    metrics["alliedHealing"] = {"circle": circle_heals, "beam": beam_heals, "purge": purge_heals, "total": allied_heal_total}
    mender_threat = summary.get("menderMaxThreat", 0.0)
    mender_ok = (
        summary.get("markCast") == 1
        and summary.get("markZeroDmg") == 1
        and summary.get("markAllAllies") == 1
        and summary.get("circle") == 1
        and len(circle_evs) >= 1
        and summary.get("burn") == 1
        and summary.get("burnCleansed") == 1
        and summary.get("burnSource") == "natural_bull_sweep"
        and summary.get("injurySource") == "natural_bull_damage"
        and not any(e.get("ev") == "role_fallback" for e in server_events)
        and purge_cleansed >= 1
        and summary.get("healBeam") == 1
        and summary.get("beacon") == 1
        and summary.get("beaconShield") == 1
        and any(e.get("kind") == "shield" and e.get("by") == caster
                and e.get("to") and e["to"] != caster and e.get("amt", 0) > 0 for e in beacon_evs)
        and circle_heals > 0 and beam_heals > 0 and purge_heals > 0
        and allied_heal_total >= 20
        and summary.get("menderThreatSeen") == 1
        and 0.0 < mender_threat < 0.90
        and summary.get("menderContribAtKill") == 0
        and len(hits_by_role[4]) == 0
    )
    record(
        "mender_circle_cleanse_mark_beam_beacon_threat",
        mender_ok,
        (
            f"mark(all={summary.get('markAllAllies')},zeroDmg={summary.get('markZeroDmg')}), "
            f"circles={len(circle_evs)}(hp={circle_heals}), beamHp={beam_heals}, purgeHp={purge_heals}, "
            f"burnCleanse={summary.get('burn')}/{summary.get('burnCleansed')}(src={summary.get('burnSource')},purged={purge_cleansed}), "
            f"beaconShield={summary.get('beaconShield')}, alliedHeal={allied_heal_total}, "
            f"menderThreat={mender_threat:.3f}, menderDmg={summary.get('menderContribAtKill')}"
        ),
    )

    # 8. Pulse Caster (Role 5 when players == 5): ALL 4 skills via authoritative server events + ClientStrike receipts
    if players >= 5:
        r5_hits = hits_by_role[5]
        blaze_hits = sum(1 for h in r5_hits if h.get("action") == ACT_BLAZE and h.get("dmg", 0) > 0)
        tether_hits = sum(1 for h in r5_hits if h.get("action") == ACT_TETHER and h.get("dmg", 0) > 0)
        nova_hits = sum(1 for h in r5_hits if h.get("action") == ACT_NOVA and h.get("dmg", 0) > 0)
        beam_hits = sum(1 for h in r5_hits if h.get("action") == ACT_BEAM and h.get("dmg", 0) > 0)
        r5_srv_acts = server_actions_by_role[5] | server_accepted_actions
        srv_all4 = all(a in r5_srv_acts for a in (ACT_BLAZE, ACT_TETHER, ACT_NOVA, ACT_BEAM))
        pulse_ok = (
            summary.get("pulseBlaze") == 1
            and summary.get("pulseTether") == 1
            and summary.get("pulseNova") == 1
            and summary.get("pulseBeam") == 1
            and srv_all4
            and summary.get("casterContribAtKill", 0) > 0
            and blaze_hits >= 2
            and tether_hits >= 1
            and nova_hits >= 1
            and beam_hits >= 2
        )
        record(
            "pulse_caster_all_four_skills_authoritative",
            pulse_ok,
            (
                f"srvActs(blaze={summary.get('pulseBlaze')},tether={summary.get('pulseTether')},"
                f"nova={summary.get('pulseNova')},beam={summary.get('pulseBeam')},acceptedAll4={srv_all4}), "
                f"confirmedHits(blaze={blaze_hits},tether={tether_hits},nova={nova_hits},beam={beam_hits}), "
                f"casterContrib={summary.get('casterContribAtKill')}, brittle={summary.get('bullBrittle')}, shocked={summary.get('bullShocked')}"
            ),
        )

    # 9. Boss defeat, personal salvage claims, and COND_OwnerOnly privacy across all clients
    priv_errs = []
    total_leaks = 0
    for r in range(1, players + 1):
        prog = progress_by_role.get(r)
        if not prog:
            priv_errs.append(f"r{r}:missing_role_progress")
            continue
        leaks = int(prog.get("privateLeaks", -1))
        total_leaks += max(0, leaks)
        exp_primaries = 4 if players >= 5 else 3
        if (
            prog.get("claimed") != 1
            or leaks != 0
            or prog.get("remoteOutfits", 0) < players - 1
            or prog.get("distinctPrimaries", 0) < exp_primaries
        ):
            priv_errs.append(
                f"r{r}(claimed={prog.get('claimed')},leaks={leaks},"
                f"outfits={prog.get('remoteOutfits')}/{players - 1},"
                f"primaries={prog.get('distinctPrimaries')}/{exp_primaries})"
            )
    kill_claim_ok = (
        summary.get("kill") == 1
        and summary.get("claimedRoles") == players
        and not priv_errs
        and total_leaks == 0
    )
    record(
        "bull_defeat_claims_and_owner_privacy",
        kill_claim_ok,
        "; ".join(priv_errs[:4]) if priv_errs
        else f"Bull defeated (brokenMask={summary.get('brokenMask')}), {players}/{players} claimed, 0 COND_OwnerOnly leaks",
    )

    # 10. Isolated SQLite read-only Backup API audit (characters, items, mastery, integrity)
    broken_mask = int(summary.get("brokenMask", 0)) & 0x03
    broken_parts = (1 if (broken_mask & 1) else 0) + (1 if (broken_mask & 2) else 0)
    exp_xp = expected_bull_rewards(broken_mask)["xp"]  # the same for every role: nobody is in a party
    exp_wep_gain = 180 + broken_parts * 20
    exp_shards = 65 + broken_parts * 10
    exp_salvage = 1 + broken_parts

    db_path, resolved_tid, path_err = _resolve_isolated_db_path(
        run_dir, profile_test_id=profile_test_id, profile_tests_root=profile_tests_root
    )
    if path_err or db_path is None:
        record("sqlite_isolated_persistence", False, path_err or "missing SQLite path")
    else:
        mem_conn, db_meta, backup_err = _backup_sqlite_readonly(db_path)
        metrics["sqlite"] = db_meta
        if backup_err or mem_conn is None:
            record("sqlite_isolated_persistence", False, backup_err or "SQLite backup failed")
        else:
            try:
                cur = mem_conn.cursor()
                sql_errs: list[str] = []
                if cur.execute("PRAGMA integrity_check(10);").fetchall() != [("ok",)]:
                    sql_errs.append("integrity_check_failed")
                if cur.execute("PRAGMA foreign_key_check;").fetchmany(10):
                    sql_errs.append("fk_violations")
                if db_meta["walBytes"] != 0:
                    sql_errs.append(f"unflushed_wal={db_meta['walBytes']}B")
                active_sessions = cur.execute(
                    "SELECT COUNT(*) FROM sessions WHERE revoked_at IS NULL;"
                ).fetchone()[0]
                if active_sessions != 0:
                    sql_errs.append(f"active_sessions={active_sessions}")

                acct_rows = cur.execute(
                    f"SELECT id, local_slot FROM accounts ORDER BY local_slot ASC LIMIT {MAX_QUERY_ROWS};"
                ).fetchall()
                want_accts = [(f"local_slot_{s:02d}", s) for s in range(1, players + 1)]
                if acct_rows != want_accts:
                    sql_errs.append(f"accounts={len(acct_rows)}/{players}")

                mastery_rows = cur.execute(
                    f"SELECT character_id, weapon_type, xp FROM weapon_mastery LIMIT {MAX_QUERY_ROWS};"
                ).fetchall()
                mastery_map = {(cid, w): int(wxp) for cid, w, wxp in mastery_rows}

                for r in range(1, players + 1):
                    exp = ROLE_EXPECTATIONS[r]
                    cid = f"local_char_{r:02d}"
                    ch = cur.execute(
                        "SELECT name, xp, shards, salvage, revision FROM characters WHERE id = ?;",
                        (cid,),
                    ).fetchone()
                    if not ch:
                        sql_errs.append(f"slot{r}:missing_character")
                        continue
                    name, xp, shards, salvage, rev = ch
                    if (
                        name != exp["name"]
                        or xp != exp_xp
                        or shards != exp_shards
                        or salvage != exp_salvage
                        or rev != exp["final_rev"]
                    ):
                        sql_errs.append(
                            f"slot{r}(name={name!r},xp={xp}/{exp_xp},shards={shards}/{exp_shards},"
                            f"salv={salvage}/{exp_salvage},rev={rev}/{exp['final_rev']})"
                        )

                    want_wep_xp = MASTERY_LV2_XP + exp_wep_gain
                    got_wep_xp = mastery_map.get((cid, exp["mastery_key"]))
                    if got_wep_xp != want_wep_xp:
                        sql_errs.append(
                            f"slot{r}:mastery[{exp['mastery_key']}]={got_wep_xp}!={want_wep_xp}"
                        )

                    item_rows = cur.execute(
                        "SELECT template_id, equipped_slot, quantity FROM items WHERE owner_id = ?;",
                        (cid,),
                    ).fetchall()
                    if len(item_rows) != exp["final_items"]:
                        sql_errs.append(f"slot{r}:items={len(item_rows)}/{exp['final_items']}")
                    eq_map = {int(slot): int(kind) for kind, slot, _q in item_rows if int(slot) > 0}
                    if eq_map.get(SLOT_PRIMARY) != exp["primary_item"] or eq_map.get(SLOT_SECONDARY) != exp["secondary_item"]:
                        sql_errs.append(f"slot{r}:equipped={eq_map}")
                    kinds = [int(k) for k, _s, _q in item_rows]
                    if ITEM_BULL_GAUNTLETS not in kinds or ITEM_FOCUS_COIL not in kinds:
                        sql_errs.append(f"slot{r}:missing_bull_rewards")
                    if exp["armory_call"]:
                        bag_spears = sum(1 for k, s, _q in item_rows if int(k) == ITEM_ARC_SPEAR and int(s) == SLOT_NONE)
                        if bag_spears != 1:
                            sql_errs.append(f"slot{r}:bag_spears={bag_spears}")

                record(
                    "sqlite_isolated_persistence",
                    not sql_errs,
                    "; ".join(sql_errs[:5]) if sql_errs
                    else (
                        f"isolated={resolved_tid}/Reach.sqlite ({db_meta['dbBytes']}B, wal=0B, 0 active sessions): "
                        f"all {players} roles persisted exact weapons, bags, mastery, and Bull rewards"
                    ),
                )
            finally:
                mem_conn.close()

    passed = sum(1 for c in checks if c["ok"])
    report = {
        "ok": passed == len(checks),
        "passed": passed,
        "total": len(checks),
        "players": players,
        "runDir": str(run_dir.resolve()),
        "profileTestId": profile_test_id,
        "checks": checks,
        "metrics": metrics,
    }
    return report


def run_live(players: int = 5, lag: int = 0, test_id: str | None = None) -> int:
    if LocalRuntime is None:
        raise SystemExit("Could not import local_runtime.py; place check_roles.py under unreal/scripts/.")
    if players not in (4, 5):
        raise ValueError(f"--players must be 4 or 5, got {players}")
    if test_id is None:
        test_id = f"p8roles{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    if not VALID_TEST_ID_RE.fullmatch(test_id):
        raise ValueError(f"--test-id must match 4..40 ASCII alphanumeric, got {test_id!r}")

    tests_root = _default_profile_tests_root().resolve()
    db_dir = (tests_root / test_id).resolve()
    if not db_dir.is_relative_to(tests_root) or db_dir == tests_root:
        raise RuntimeError(f"Refusing non-isolated DB directory: {db_dir}")
    if db_dir.exists():
        raise RuntimeError(f"Isolated profile test directory already exists: {db_dir}. Use a unique --test-id.")

    out = ROOT / "results" / f"roles-{players}p-{time.strftime('%Y%m%d-%H%M%S')}"
    out.mkdir(parents=True, exist_ok=False)
    run_meta = {
        "players": players,
        "lag": lag,
        "profileTestId": test_id,
        "profileDbPath": str(db_dir / "Reach.sqlite"),
    }
    (out / "run.json").write_text(json.dumps(run_meta, indent=2), encoding="utf-8")

    print(f"Report:      {out}", flush=True)
    print(f"Roles:       {players} ({'5-archetype full roster' if players == 5 else '4-role core victory path'})", flush=True)
    print(f"Isolated DB: {db_dir / 'Reach.sqlite'}", flush=True)
    if lag:
        print(f"Lag:         {lag} ms each way", flush=True)

    common = [
        "-notracethreading",
        "-nullrhi",
        "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0",
        "-CalyxProfiles",
        "-CalyxPlainLoot",  # Exact bags and shards are compared below.
        "-CalyxLocalGuests",
        f"-CalyxProfileTest={test_id}",
        f"-CalyxRolePlayers={players}",
        "-CalyxSeekerLevels=" + ",".join(["6"] * players),  # New characters, on the Bellow-Bull's own level.
    ]
    if lag:
        common.append(f"-PktLag={lag}")

    with LocalRuntime(out, drawn=0, plain=2) as rt:
        _wait_port_free(rt.port)
        server = rt.start(
            "server",
            [
                "/Game/Calyx/Clearing",
                "-server",
                f"-port={rt.port}",
                "-CalyxRoleCheck",
                f"-CalyxLog={out / 'server.jsonl'}",
                *common,
            ],
        )
        rt.until(
            lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
            90,
            f"Loopback server did not start; see {out / 'server.log'}",
        )
        if server.poll() is not None:
            raise RuntimeError(f"Server stopped early ({server.returncode}); see {out / 'server.log'}")

        group = rt.start(
            "roles",
            [
                f"127.0.0.1:{rt.port}",
                "-game",
                "-CalyxRoleGroup",
                f"-CalyxRoleExtra={players - 1}",
                f"-HuntPort={rt.port}",
                f"-CalyxLog={out / 'client1.jsonl'}",
                *common,
            ],
        )

        server_log = out / "server.log"
        roles_log = out / "roles.log"

        def done() -> bool:
            if "ROLECHECK SERVER FAIL" in _read_text(server_log):
                return True
            if "ROLECHECK FAIL" in _read_text(roles_log):
                return True
            if group.poll() is not None and group.returncode != 0:
                return True
            if server.poll() is not None:
                return group.poll() is not None or server.returncode != 0
            return group.poll() is not None

        rt.until(done, 440, f"Part 8 role check timed out; see {out}")
        if server.poll() is None:
            rt.until(lambda: server.poll() is not None, 35, f"Server shutdown timed out; see {out}")

    report = verify_run(out, players=players, profile_test_id=test_id)
    (out / "role_report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")

    for chk in report["checks"]:
        mark = "PASS" if chk["ok"] else "FAIL"
        print(f"  [{mark}] {chk['name']}: {chk['detail']}", flush=True)
    print(
        f"Part 8 role check ({players}p): {report['passed']}/{report['total']} checks passed -> "
        f"{'PASS' if report['ok'] else 'FAIL'} ({out})",
        flush=True,
    )
    return 0 if report["ok"] else 1


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--players", type=int, choices=(4, 5), default=5,
                        help="5 = full 5-weapon roster including Pulse Caster (default); 4 = 4-role core victory path")
    parser.add_argument("--lag", type=int, default=0, help="One-way simulated lag in ms (0..500)")
    parser.add_argument("--test-id", default=None, help="Optional unique 4..40 ASCII alphanumeric profile test ID")
    parser.add_argument("--verify-only", type=Path, default=None,
                        help="Offline-verify an existing run directory without launching UE")
    args = parser.parse_args(argv)
    if not (0 <= args.lag <= 500):
        parser.error("--lag must be in 0..500")

    if args.verify_only is not None:
        report = verify_run(args.verify_only, players=args.players, profile_test_id=args.test_id)
        for chk in report["checks"]:
            mark = "PASS" if chk["ok"] else "FAIL"
            print(f"  [{mark}] {chk['name']}: {chk['detail']}", flush=True)
        print(f"Offline verify ({args.players}p): {report['passed']}/{report['total']} -> {'PASS' if report['ok'] else 'FAIL'}")
        return 0 if report["ok"] else 1

    return run_live(players=args.players, lag=args.lag, test_id=args.test_id)


if __name__ == "__main__":
    sys.exit(main())
