"""Focused Part 8 camp armory roundtrip + v1->v3 migration persistence proof.

Desktop-only local loopback verification using existing scripts/local_runtime.py (untouched)
and an isolated -CalyxProfileTest=<id> database under Calyx/Saved/ProfileTests/:
1. Seeds an authentic Part 6 v1 SQLite profile (PRAGMA user_version=0, spear/bow CHECK
   constraint, Socketed Arc-Spear + Hunter Bow + bag Focus Coil + armor + lingering session).
2. Phase 1: Launches loopback dedicated server + single headless client (-CalyxArmoryCheck=1).
   - Automatic v1 -> v7 migration creates Reach.sqlite.pre-v2.bak.sqlite and upgrades to v7.
   - Proves standard away-from-camp denial of ServerSetWeaponSlot.
   - Stages the Seeker at WeaverLoomPosition(), visits all 10 unordered pairs across all 5
     weapons via normal ServerSetWeaponSlot RPCs, sockets Focus Coil onto Shock-Maul via
     normal ServerSocket, swaps Primary <-> Secondary while holding Primary and while holding
     Secondary, proves 1 bound copy each / zero duplication / retained GUIDs & coils, persists
     new active Secondary slot + Maul/Mender mastery, and signs out cleanly.
3. Inspects the migrated v7 SQLite DB + pre-v2 backup read-only, verifies schema v7 & domain
   invariants via profile_backup, and restores a verified backup into a separate isolated world
   (<test_id>p2) unless --in-place is passed.
4. Phase 2: Launches a fresh loopback dedicated server + client (-CalyxArmoryCheck=2) on the
   separate world, confirming exact persistence of pair, active Secondary slot (Maul), all 5
   weapon GUIDs + coils, all 5 mastery tracks, AllowsSkill/Stats, live Q-swap, and clean sign-out.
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
import uuid

try:
    from local_runtime import ROOT, LocalRuntime
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
    from local_runtime import ROOT, LocalRuntime

from profile_backup import backup_database, restore_database, verify_database


HERO_NAME = "Kestrel Vale"
HERO_NAME_KEY = "kestrel vale"
SEED_SPEAR_XP = 140
SEED_BOW_XP = 90
TARGET_MAUL_XP = 120
TARGET_MENDER_XP = 65

# Stable ECalItem IDs on disk (CalyxProfileTypes.h).
ITEM_SPEAR = 1
ITEM_BOW = 2
ITEM_WEAVER_COAT = 5
ITEM_REED_GAITERS = 9
ITEM_FOCUS_COIL = 13
ITEM_TEAR_COIL = 15
ITEM_SALVE = 17
ITEM_MAUL = 18
ITEM_PULSE = 19
ITEM_MENDER = 20

WEAPON_TEMPLATES = (ITEM_SPEAR, ITEM_BOW, ITEM_MAUL, ITEM_PULSE, ITEM_MENDER)

SNAPSHOT_RE = re.compile(
    r"ARMORYCHECK SNAPSHOT "
    r"phase=(\d+) rev=(\d+) xp=(\d+) spearXp=(\d+) bowXp=(\d+) maulXp=(\d+) pulseXp=(\d+) menderXp=(\d+) "
    r"primary=(\d+) secondary=(\d+) weapon=(\d+) bag=(\d+) "
    r"spearUid=([0-9a-f-]+) bowUid=([0-9a-f-]+) maulUid=([0-9a-f-]+) pulseUid=([0-9a-f-]+) menderUid=([0-9a-f-]+) "
    r"spearCoil=(\d+) bowCoil=(\d+) maulCoil=(\d+)"
)


def _read_text(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""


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


def _verify_loopback_endpoints(out: Path) -> None:
    ep_path = out / "endpoints.json"
    if not ep_path.is_file():
        raise SystemExit(f"Missing LocalRuntime endpoint audit: {ep_path}")
    data = json.loads(_read_text(ep_path))
    if data.get("samples", 0) <= 0:
        raise SystemExit(f"LocalRuntime recorded 0 endpoint samples in {ep_path}")
    bad = [
        rec for rec in data.get("bound", [])
        if len(rec) < 4 or not ipaddress.ip_address(rec[2]).is_loopback
    ]
    if bad:
        raise SystemExit(f"Non-loopback socket(s) observed in {ep_path}: {bad}")


def _seed_v1_database(db_path: Path) -> dict[str, str]:
    """Create an authentic Part 6 v1 SQLite database (user_version=0, spear/bow CHECK only)."""
    db_path.parent.mkdir(parents=True, exist_ok=False)
    uids = {
        "spear": str(uuid.uuid4()),
        "bow": str(uuid.uuid4()),
        "chest": str(uuid.uuid4()),
        "legs": str(uuid.uuid4()),
        "coil": str(uuid.uuid4()),
        "salve": str(uuid.uuid4()),
    }
    now_utc = "2027-01-01T06:00:00.000Z"
    exp_utc = "2027-01-08T06:00:00.000Z"
    look_json = (
        '{"build":1,"face":3,"tone":2,"style":4,"hair":3,"iris":1,'
        '"freckles":1,"mark":3,"pigment":0,"dye":2,"hideHelmet":false}'
    )
    armor_json = json.dumps(
        {"head": "", "chest": uids["chest"], "gloves": "", "legs": uids["legs"], "back": ""},
        separators=(",", ":"),
    )
    lingering_digest = "0123456789abcdef" * 4

    conn = sqlite3.connect(str(db_path))
    try:
        conn.execute("PRAGMA foreign_keys = ON;")
        conn.execute("PRAGMA journal_mode = DELETE;")
        conn.execute("PRAGMA user_version = 0;")
        conn.executescript(
            """
            CREATE TABLE accounts (
                id TEXT PRIMARY KEY CHECK (length(id) > 0),
                local_slot INTEGER NOT NULL UNIQUE CHECK (local_slot >= 1 AND local_slot <= 20),
                discord_id TEXT UNIQUE,
                display_name TEXT NOT NULL DEFAULT '',
                avatar_url TEXT NOT NULL DEFAULT '',
                role TEXT NOT NULL DEFAULT 'player' CHECK (role IN ('player', 'gm')),
                allowlisted INTEGER NOT NULL DEFAULT 1 CHECK (allowlisted IN (0, 1)),
                preferences_json TEXT NOT NULL DEFAULT '{}',
                created_utc TEXT NOT NULL CHECK (length(created_utc) > 0),
                updated_utc TEXT NOT NULL CHECK (length(updated_utc) > 0)
            );
            CREATE TABLE sessions (
                token_digest TEXT PRIMARY KEY CHECK (length(token_digest) = 64),
                account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
                issued_at TEXT NOT NULL CHECK (length(issued_at) > 0),
                expires_at TEXT NOT NULL CHECK (length(expires_at) > 0),
                revoked_at TEXT
            );
            CREATE UNIQUE INDEX idx_sessions_active_account
                ON sessions(account_id) WHERE revoked_at IS NULL;
            CREATE TABLE characters (
                id TEXT PRIMARY KEY CHECK (length(id) > 0),
                account_id TEXT NOT NULL UNIQUE REFERENCES accounts(id) ON DELETE CASCADE,
                name TEXT NOT NULL CHECK (length(name) > 0),
                name_key TEXT NOT NULL UNIQUE CHECK (length(name_key) > 0),
                appearance_version INTEGER NOT NULL DEFAULT 1 CHECK (appearance_version >= 1),
                appearance_json TEXT NOT NULL CHECK (length(appearance_json) > 0),
                level INTEGER NOT NULL DEFAULT 1 CHECK (level >= 1 AND level <= 20),
                xp INTEGER NOT NULL DEFAULT 0 CHECK (xp >= 0),
                shards INTEGER NOT NULL DEFAULT 0 CHECK (shards >= 0),
                salvage INTEGER NOT NULL DEFAULT 0 CHECK (salvage >= 0),
                revision INTEGER NOT NULL DEFAULT 1 CHECK (revision >= 1),
                hp INTEGER NOT NULL DEFAULT 100 CHECK (hp >= 0),
                stamina REAL NOT NULL DEFAULT 100.0 CHECK (stamina >= 0.0),
                active_weapon INTEGER NOT NULL DEFAULT 0 CHECK (active_weapon IN (0, 1)),
                zone_id TEXT NOT NULL DEFAULT 'emerald_reach' CHECK (length(zone_id) > 0),
                pos_x REAL NOT NULL DEFAULT -950.0,
                pos_y REAL NOT NULL DEFAULT 0.0,
                pos_z REAL NOT NULL DEFAULT 95.0,
                safe_zone TEXT NOT NULL DEFAULT 'emerald_reach' CHECK (length(safe_zone) > 0),
                safe_pos_x REAL NOT NULL DEFAULT -950.0,
                safe_pos_y REAL NOT NULL DEFAULT 0.0,
                safe_pos_z REAL NOT NULL DEFAULT 95.0,
                checkpoint_revision INTEGER NOT NULL DEFAULT 0 CHECK (checkpoint_revision >= 0),
                primary_weapon_uid TEXT NOT NULL DEFAULT '',
                secondary_weapon_uid TEXT NOT NULL DEFAULT '',
                armor_slots_json TEXT NOT NULL DEFAULT '{}',
                created_utc TEXT NOT NULL CHECK (length(created_utc) > 0),
                updated_utc TEXT NOT NULL CHECK (length(updated_utc) > 0)
            );
            CREATE TABLE weapon_mastery (
                character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
                weapon_type TEXT NOT NULL CHECK (weapon_type IN ('spear', 'bow')),
                level INTEGER NOT NULL DEFAULT 1 CHECK (level >= 1 AND level <= 20),
                xp INTEGER NOT NULL DEFAULT 0 CHECK (xp >= 0),
                PRIMARY KEY (character_id, weapon_type)
            );
            CREATE TABLE professions (
                character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
                profession_type TEXT NOT NULL CHECK (length(profession_type) > 0),
                level INTEGER NOT NULL DEFAULT 1 CHECK (level >= 1 AND level <= 20),
                xp INTEGER NOT NULL DEFAULT 0 CHECK (xp >= 0),
                PRIMARY KEY (character_id, profession_type)
            );
            CREATE TABLE items (
                uid TEXT PRIMARY KEY CHECK (length(uid) > 0),
                owner_type TEXT NOT NULL CHECK (owner_type IN ('inventory', 'equipped', 'guild_vault')),
                owner_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
                template_id INTEGER NOT NULL CHECK (template_id > 0),
                rarity INTEGER NOT NULL DEFAULT 0 CHECK (rarity >= 0 AND rarity <= 2),
                quantity INTEGER NOT NULL DEFAULT 1 CHECK (quantity >= 1),
                coils_json TEXT NOT NULL DEFAULT '[]',
                equipped_slot INTEGER NOT NULL DEFAULT 0 CHECK (equipped_slot >= 0 AND equipped_slot <= 7),
                slot_index INTEGER NOT NULL DEFAULT 0 CHECK (slot_index >= 0),
                CHECK ((owner_type = 'equipped' AND equipped_slot > 0) OR (owner_type != 'equipped' AND equipped_slot = 0))
            );
            CREATE INDEX idx_items_owner ON items(owner_id, slot_index);
            CREATE UNIQUE INDEX idx_items_equipped_slot
                ON items(owner_id, equipped_slot) WHERE owner_type = 'equipped' AND equipped_slot > 0;
            CREATE TABLE grant_receipts (
                character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
                grant_key TEXT NOT NULL CHECK (length(grant_key) > 0),
                action TEXT NOT NULL CHECK (length(action) > 0),
                revision INTEGER NOT NULL CHECK (revision >= 1),
                created_utc TEXT NOT NULL CHECK (length(created_utc) > 0),
                PRIMARY KEY (character_id, grant_key)
            );
            CREATE TABLE audit_log (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                created_utc TEXT NOT NULL CHECK (length(created_utc) > 0),
                account_id TEXT NOT NULL CHECK (length(account_id) > 0),
                character_id TEXT NOT NULL CHECK (length(character_id) > 0),
                action TEXT NOT NULL CHECK (length(action) > 0),
                grant_key TEXT NOT NULL DEFAULT '',
                revision INTEGER NOT NULL CHECK (revision >= 1),
                xp INTEGER NOT NULL CHECK (xp >= 0),
                shards INTEGER NOT NULL CHECK (shards >= 0),
                salvage INTEGER NOT NULL CHECK (salvage >= 0),
                item_count INTEGER NOT NULL CHECK (item_count >= 0),
                summary TEXT NOT NULL DEFAULT ''
            );
            """
        )
        conn.execute(
            "INSERT INTO accounts (id, local_slot, display_name, role, allowlisted, preferences_json, created_utc, updated_utc) "
            "VALUES ('local_slot_01', 1, 'Local Slot 1', 'player', 1, '{}', ?, ?);",
            (now_utc, now_utc),
        )
        conn.execute(
            "INSERT INTO sessions (token_digest, account_id, issued_at, expires_at, revoked_at) "
            "VALUES (?, 'local_slot_01', ?, ?, NULL);",
            (lingering_digest, now_utc, exp_utc),
        )
        conn.execute(
            "INSERT INTO characters (id, account_id, name, name_key, appearance_version, appearance_json, "
            "level, xp, shards, salvage, revision, hp, stamina, active_weapon, "
            "zone_id, pos_x, pos_y, pos_z, safe_zone, safe_pos_x, safe_pos_y, safe_pos_z, "
            "checkpoint_revision, primary_weapon_uid, secondary_weapon_uid, armor_slots_json, created_utc, updated_utc) "
            "VALUES ('local_char_01', 'local_slot_01', ?, ?, 1, ?, 2, 400, 50, 4, 2, 100, 100.0, 0, "
            "'emerald_reach', -950.0, 0.0, 95.0, 'emerald_reach', -950.0, 0.0, 95.0, 1, ?, ?, ?, ?, ?);",
            (HERO_NAME, HERO_NAME_KEY, look_json, uids["spear"], uids["bow"], armor_json, now_utc, now_utc),
        )
        conn.executemany(
            "INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES ('local_char_01', ?, ?, ?);",
            [("spear", 2, SEED_SPEAR_XP), ("bow", 1, SEED_BOW_XP)],
        )
        conn.executemany(
            "INSERT INTO professions (character_id, profession_type, level, xp) VALUES ('local_char_01', ?, 1, 0);",
            [("salvaging",), ("foraging",), ("relic_forging",), ("brewing",)],
        )
        conn.executemany(
            "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, coils_json, equipped_slot, slot_index) "
            "VALUES (?, ?, 'local_char_01', ?, ?, ?, ?, ?, ?);",
            [
                (uids["spear"], "equipped", ITEM_SPEAR, 0, 1, f"[{ITEM_FOCUS_COIL}]", 1, 0),
                (uids["bow"], "equipped", ITEM_BOW, 0, 1, f"[{ITEM_TEAR_COIL}]", 2, 1),
                (uids["chest"], "equipped", ITEM_WEAVER_COAT, 0, 1, "[]", 4, 2),
                (uids["legs"], "equipped", ITEM_REED_GAITERS, 0, 1, "[]", 6, 3),
                (uids["coil"], "inventory", ITEM_FOCUS_COIL, 1, 1, "[]", 0, 4),
                (uids["salve"], "inventory", ITEM_SALVE, 0, 3, "[]", 0, 5),
            ],
        )
        conn.execute(
            "INSERT INTO grant_receipts (character_id, grant_key, action, revision, created_utc) "
            "VALUES ('local_char_01', 'v1_seed:hound1', 'award', 2, ?);",
            (now_utc,),
        )
        conn.execute(
            "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count, summary) "
            "VALUES (?, 'local_slot_01', 'local_char_01', 'award', 'v1_seed:hound1', 2, 400, 50, 4, 6, 'v1_seed');",
            (now_utc,),
        )
        conn.commit()
    finally:
        conn.close()

    verify_database(db_path)
    return uids


def _parse_snapshot(log_text: str, phase: int) -> dict | None:
    match = SNAPSHOT_RE.search(log_text)
    if not match or int(match.group(1)) != phase:
        return None
    return {
        "phase": int(match.group(1)),
        "rev": int(match.group(2)),
        "xp": int(match.group(3)),
        "spearXp": int(match.group(4)),
        "bowXp": int(match.group(5)),
        "maulXp": int(match.group(6)),
        "pulseXp": int(match.group(7)),
        "menderXp": int(match.group(8)),
        "primary": int(match.group(9)),
        "secondary": int(match.group(10)),
        "weapon": int(match.group(11)),
        "bag": int(match.group(12)),
        "spearUid": match.group(13),
        "bowUid": match.group(14),
        "maulUid": match.group(15),
        "pulseUid": match.group(16),
        "menderUid": match.group(17),
        "spearCoil": int(match.group(18)),
        "bowCoil": int(match.group(19)),
        "maulCoil": int(match.group(20)),
    }


def _run_phase(out: Path, phase: int, test_id: str, lag: int) -> dict:
    out.mkdir(parents=True, exist_ok=False)
    print(f"[phase{phase}] Report: {out}", flush=True)
    common = [
        "-nullrhi",
        "-notracethreading",
        "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0",
        "-CalyxProfiles",
        "-CalyxLocalGuests",
        f"-CalyxProfileTest={test_id}",
        f"-CalyxArmoryCheck={phase}",
    ]
    if lag:
        common.append(f"-PktLag={lag}")

    with LocalRuntime(out, drawn=0, plain=2) as rt:
        _wait_port_free(rt.port)
        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", f"-port={rt.port}", *common])
        rt.until(
            lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
            60,
            f"No loopback server in phase {phase}",
        )
        if server.poll() is not None:
            raise RuntimeError(f"Phase {phase} server stopped early. Check {out / 'server.log'}")

        client = rt.start("seeker", [f"127.0.0.1:{rt.port}", "-game", *common])
        rt.until(
            lambda: server.poll() is not None or client.poll() is not None,
            115 if phase == 1 else 75,
            f"Phase {phase} timed out. Check {out}",
        )
        complete = server.poll() is None and client.poll() == 0

    _verify_loopback_endpoints(out)

    bad_tokens = ("Ensure condition failed", "LogCalyx: Error", "ARMORYCHECK FAIL", "Fatal error:")
    server_text = _read_text(out / "server.log")
    client_text = _read_text(out / "seeker.log")
    for stem, text in (("server", server_text), ("seeker", client_text)):
        for line in text.splitlines():
            if any(tok in line for tok in ("ARMORYCHECK ", "pre-migration backup", "LogCalyx: Error", "Ensure condition failed", "Fatal error:")):
                print(f"[phase{phase}]", stem, line.split("LogCalyx: ")[-1], flush=True)

    snap = _parse_snapshot(client_text, phase)
    has_pass = f"ARMORYCHECK PASS phase={phase} " in client_text
    required_milestones = (
        (
            "ARMORYCHECK MILESTONE phase=1 denied_away_from_camp",
            "ARMORYCHECK MILESTONE phase=1 at_camp_loom",
            "ARMORYCHECK MILESTONE phase=1 socketed_maul_coil",
            "ARMORYCHECK MILESTONE phase=1 all_10_pairs_verified",
            "ARMORYCHECK MILESTONE phase=1 swapped_slots_holding_primary",
            "ARMORYCHECK MILESTONE phase=1 q_swapped_to_secondary_mender",
            "ARMORYCHECK MILESTONE phase=1 swapped_slots_holding_secondary",
        )
        if phase == 1
        else ("ARMORYCHECK MILESTONE phase=2 restored_secondary_maul",)
    )
    missing_milestones = [m for m in required_milestones if m not in client_text]
    logs_ok = (
        snap is not None
        and has_pass
        and not missing_milestones
        and "Local launcher requested orderly world shutdown" in server_text
        and server.returncode == 0
        and "CalyxProfile: local save worker stopped after final flush" in server_text
        and not any(bad in server_text for bad in bad_tokens)
        and not any(bad in client_text for bad in bad_tokens)
    )
    if not complete or not logs_ok:
        raise SystemExit(
            f"Armory check Phase {phase} failed: complete={complete} has_pass={has_pass} "
            f"missing_milestones={missing_milestones} snap={snap}. See {out}"
        )
    print(f"[phase{phase}] Passed: rev={snap['rev']} pair=({snap['primary']},{snap['secondary']}) weapon={snap['weapon']}", flush=True)
    return snap


def _verify_v1_backup(backup_path: Path, seed_uids: dict[str, str]) -> None:
    if not backup_path.is_file() or backup_path.stat().st_size == 0:
        raise SystemExit(f"Missing pre-v2 migration backup: {backup_path}")
    verify_database(backup_path)
    conn = sqlite3.connect(backup_path.resolve().as_uri() + "?mode=ro", uri=True)
    try:
        uv = conn.execute("PRAGMA user_version;").fetchone()[0]
        if uv != 0:
            raise SystemExit(f"Pre-v2 backup has unexpected user_version={uv} (expected 0)")
        mastery = dict(conn.execute("SELECT weapon_type, xp FROM weapon_mastery;").fetchall())
        if set(mastery.keys()) != {"spear", "bow"} or mastery["spear"] != SEED_SPEAR_XP or mastery["bow"] != SEED_BOW_XP:
            raise SystemExit(f"Pre-v2 backup mastery mismatch: {mastery}")
        ch = conn.execute("SELECT primary_weapon_uid, secondary_weapon_uid FROM characters;").fetchone()
        if ch != (seed_uids["spear"], seed_uids["bow"]):
            raise SystemExit(f"Pre-v2 backup weapon UIDs mismatch: {ch}")
    finally:
        conn.close()
    print(f"Verified recoverable pre-v2 migration backup: {backup_path.name}", flush=True)


def _verify_v2_sqlite(db_file: Path, inspect_dir: Path, snap: dict, seed_uids: dict[str, str], label: str) -> None:
    inspect_dir.mkdir(parents=True, exist_ok=True)
    snap_db = inspect_dir / "Reach.sqlite"
    backup_database(db_file, snap_db)
    verify_database(snap_db)

    conn = sqlite3.connect(snap_db.resolve().as_uri() + "?mode=ro", uri=True)
    try:
        uv = conn.execute("PRAGMA user_version;").fetchone()[0]
        if uv != 7:
            raise SystemExit(f"SQLite ({label}) expected user_version=7, got {uv}")
        active_sessions = conn.execute("SELECT COUNT(*) FROM sessions WHERE revoked_at IS NULL;").fetchone()[0]
        if active_sessions != 0:
            raise SystemExit(f"SQLite ({label}) left {active_sessions} active session(s) after clean shutdown")

        ch = conn.execute(
            "SELECT id, name, revision, active_weapon, primary_weapon_uid, secondary_weapon_uid "
            "FROM characters WHERE account_id = 'local_slot_01';"
        ).fetchone()
        if not ch:
            raise SystemExit(f"SQLite ({label}) missing Slot 1 character row")
        char_id, name, rev, active_weapon, primary_uid, secondary_uid = ch
        if (
            name != HERO_NAME
            or int(rev) != snap["rev"]
            or int(active_weapon) != 1
            or primary_uid.lower() != snap["menderUid"]
            or secondary_uid.lower() != snap["maulUid"]
        ):
            raise SystemExit(
                f"SQLite ({label}) character mismatch: got={ch} expected rev={snap['rev']} "
                f"active_weapon=1 primary={snap['menderUid']} secondary={snap['maulUid']}"
            )

        mastery = dict(
            conn.execute("SELECT weapon_type, xp FROM weapon_mastery WHERE character_id = ?;", (char_id,)).fetchall()
        )
        expected_mastery = {
            "spear": SEED_SPEAR_XP,
            "bow": SEED_BOW_XP,
            "maul": TARGET_MAUL_XP,
            "pulse": 0,
            "mender": TARGET_MENDER_XP,
        }
        if mastery != expected_mastery:
            raise SystemExit(f"SQLite ({label}) 5-track weapon_mastery mismatch: got={mastery} expected={expected_mastery}")

        rows_by_tpl: dict[int, list[tuple[str, int, list[int]]]] = {}
        for uid, tpl, slot, coils_json in conn.execute(
            "SELECT uid, template_id, equipped_slot, coils_json FROM items WHERE owner_id = ?;",
            (char_id,),
        ).fetchall():
            rows_by_tpl.setdefault(int(tpl), []).append((uid.lower(), int(slot), [int(c) for c in json.loads(coils_json)]))

        expected_weapons = {
            ITEM_SPEAR:  (seed_uids["spear"],  0, [ITEM_FOCUS_COIL]),
            ITEM_BOW:    (seed_uids["bow"],    0, [ITEM_TEAR_COIL]),
            ITEM_MAUL:   (snap["maulUid"],     2, [ITEM_FOCUS_COIL]),
            ITEM_PULSE:  (snap["pulseUid"],    0, []),
            ITEM_MENDER: (snap["menderUid"],   1, []),
        }
        for tpl, (exp_uid, exp_slot, exp_coils) in expected_weapons.items():
            found = rows_by_tpl.get(tpl, [])
            if len(found) != 1 or found[0] != (exp_uid, exp_slot, exp_coils):
                raise SystemExit(
                    f"SQLite ({label}) weapon template {tpl} mismatch: got={found} expected={(exp_uid, exp_slot, exp_coils)}"
                )

        if rows_by_tpl.get(ITEM_WEAVER_COAT) != [(seed_uids["chest"], 4, [])]:
            raise SystemExit(f"SQLite ({label}) WeaverCoat mutated: {rows_by_tpl.get(ITEM_WEAVER_COAT)}")
        if rows_by_tpl.get(ITEM_REED_GAITERS) != [(seed_uids["legs"], 6, [])]:
            raise SystemExit(f"SQLite ({label}) ReedGaiters mutated: {rows_by_tpl.get(ITEM_REED_GAITERS)}")

        actions = {
            row[0]
            for row in conn.execute("SELECT action FROM audit_log WHERE character_id = ?;", (char_id,)).fetchall()
        }
        if not {"armory", "socket", "test_mastery"}.issubset(actions):
            raise SystemExit(f"SQLite ({label}) audit_log missing expected actions: {sorted(actions)}")
    finally:
        conn.close()
    print(f"SQLite v7 snapshot verified ({label}): user_version=7, 5 weapons (1 each), 5 mastery tracks, active_weapon=1", flush=True)


def run(lag: int = 50, test_id: str | None = None, in_place: bool = False) -> None:
    if lag < 0 or lag > 250:
        raise ValueError(f"--lag must be in 0..250 ms, got {lag}")
    if test_id is None:
        test_id = f"p8armory{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    if not re.fullmatch(r"[A-Za-z0-9]{4,36}", test_id):
        raise ValueError(f"--test-id must be 4..36 ASCII alphanumeric characters, got {test_id!r}")

    tests_root = ROOT / "Calyx" / "Saved" / "ProfileTests"
    db1_dir = tests_root / test_id
    db1_file = db1_dir / "Reach.sqlite"
    if db1_dir.exists():
        raise RuntimeError(f"Isolated profile test directory already exists: {db1_dir}. Choose a unique --test-id.")

    phase2_test_id = test_id if in_place else f"{test_id}p2"
    db2_dir = tests_root / phase2_test_id
    db2_file = db2_dir / "Reach.sqlite"
    if not in_place and db2_dir.exists():
        raise RuntimeError(f"Phase 2 isolated test directory already exists: {db2_dir}.")

    stamp = time.strftime("%Y%m%d-%H%M%S")
    out1 = ROOT / "results" / f"armory-{stamp}-phase1"
    out2 = ROOT / "results" / f"armory-{stamp}-phase2"

    print(f"Phase 1 TestId: {test_id} ({db1_file})", flush=True)
    seed_uids = _seed_v1_database(db1_file)
    print("Seeded authentic Part 6 v1 SQLite database (user_version=0, spear/bow only)", flush=True)

    snap1 = _run_phase(out1, phase=1, test_id=test_id, lag=lag)
    if snap1["spearUid"] != seed_uids["spear"] or snap1["bowUid"] != seed_uids["bow"]:
        raise SystemExit(f"Phase 1 lost original v1 Spear/Bow GUIDs: snap1={snap1} seed={seed_uids}")

    _verify_v1_backup(db1_dir / "Reach.sqlite.pre-v2.bak.sqlite", seed_uids)
    _verify_v2_sqlite(db1_file, out1 / "db_inspect_phase1", snap1, seed_uids, label="phase1")

    if not in_place:
        backup_file = out1 / "migrated_v2_backup.sqlite"
        backup_database(db1_file, backup_file)
        db2_dir.mkdir(parents=True, exist_ok=False)
        restore_report = restore_database(backup_file, db2_file)
        if not restore_report.parity_verified:
            raise SystemExit("Backup restore parity check failed before Phase 2")
        print(f"Restored migrated v7 save into separate world: {phase2_test_id}", flush=True)

    snap2 = _run_phase(out2, phase=2, test_id=phase2_test_id, lag=lag)

    compare_keys = (
        "rev", "xp", "spearXp", "bowXp", "maulXp", "pulseXp", "menderXp",
        "primary", "secondary", "weapon", "bag",
        "spearUid", "bowUid", "maulUid", "pulseUid", "menderUid",
        "spearCoil", "bowCoil", "maulCoil",
    )
    diffs = {k: (snap1[k], snap2[k]) for k in compare_keys if snap1[k] != snap2[k]}
    if diffs:
        raise SystemExit(f"Phase 1 vs Phase 2 persistence mismatch: {diffs}")

    _verify_v2_sqlite(db2_file, out2 / "db_inspect_phase2", snap2, seed_uids, label="phase2")

    report = {
        "passed": True,
        "phase1TestId": test_id,
        "phase2TestId": phase2_test_id,
        "separateWorldRestore": not in_place,
        "lagMs": lag,
        "snapshot": snap2,
    }
    (out2 / "armory_report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print("Part 8 armory roundtrip + v1->v3 migration persistence proof passed:", out1, out2, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lag", type=int, default=50, help="Simulated per-direction latency in ms (0..250)")
    parser.add_argument("--test-id", default=None, help="Optional unique alphanumeric ID for -CalyxProfileTest=<id>")
    parser.add_argument("--in-place", action="store_true", help="Reuse Phase 1 test directory instead of a separate restored world")
    opts = parser.parse_args()
    run(lag=opts.lag, test_id=opts.test_id, in_place=opts.in_place)
