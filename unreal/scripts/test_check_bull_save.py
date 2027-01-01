"""Unit tests for check_bull_save.py (offline SQLite Backup API + 20-profile persistence verifier).

No UE editor, server, or running gameplay required. Uses real SQLite WAL databases in temporary
isolated ProfileTests/<id>/Reach.sqlite directories.
"""
from __future__ import annotations

import json
import math
from pathlib import Path
import sqlite3
import tempfile
import unittest
import uuid

import check_bull_save as save_checker
import check_twenty_bull as bull_checker
import test_check_twenty_bull as bull_fixtures


SCHEMA_SQL = """
PRAGMA foreign_keys = ON;
CREATE TABLE accounts (
    id TEXT PRIMARY KEY,
    local_slot INTEGER NOT NULL UNIQUE,
    discord_id TEXT UNIQUE,
    display_name TEXT NOT NULL DEFAULT '',
    avatar_url TEXT NOT NULL DEFAULT '',
    role TEXT NOT NULL DEFAULT 'player',
    allowlisted INTEGER NOT NULL DEFAULT 1,
    preferences_json TEXT NOT NULL DEFAULT '{}',
    created_utc TEXT NOT NULL,
    updated_utc TEXT NOT NULL
);
CREATE TABLE sessions (
    token_digest TEXT PRIMARY KEY,
    account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
    issued_at TEXT NOT NULL,
    expires_at TEXT NOT NULL,
    revoked_at TEXT
);
CREATE TABLE characters (
    id TEXT PRIMARY KEY,
    account_id TEXT NOT NULL UNIQUE REFERENCES accounts(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    name_key TEXT NOT NULL UNIQUE,
    appearance_version INTEGER NOT NULL DEFAULT 1,
    appearance_json TEXT NOT NULL,
    level INTEGER NOT NULL DEFAULT 1,
    xp INTEGER NOT NULL DEFAULT 0,
    shards INTEGER NOT NULL DEFAULT 0,
    salvage INTEGER NOT NULL DEFAULT 0,
    revision INTEGER NOT NULL DEFAULT 1,
    hp INTEGER NOT NULL DEFAULT 100,
    stamina REAL NOT NULL DEFAULT 100.0,
    active_weapon INTEGER NOT NULL DEFAULT 0,
    zone_id TEXT NOT NULL DEFAULT 'emerald_reach',
    pos_x REAL NOT NULL DEFAULT -950.0,
    pos_y REAL NOT NULL DEFAULT 0.0,
    pos_z REAL NOT NULL DEFAULT 95.0,
    safe_zone TEXT NOT NULL DEFAULT 'emerald_reach',
    safe_pos_x REAL NOT NULL DEFAULT -950.0,
    safe_pos_y REAL NOT NULL DEFAULT 0.0,
    safe_pos_z REAL NOT NULL DEFAULT 95.0,
    checkpoint_revision INTEGER NOT NULL DEFAULT 0,
    primary_weapon_uid TEXT NOT NULL DEFAULT '',
    secondary_weapon_uid TEXT NOT NULL DEFAULT '',
    armor_slots_json TEXT NOT NULL DEFAULT '{}',
    created_utc TEXT NOT NULL,
    updated_utc TEXT NOT NULL
);
CREATE TABLE weapon_mastery (
    character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    weapon_type TEXT NOT NULL,
    level INTEGER NOT NULL DEFAULT 1,
    xp INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (character_id, weapon_type)
);
CREATE TABLE professions (
    character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    profession_type TEXT NOT NULL,
    level INTEGER NOT NULL DEFAULT 1,
    xp INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (character_id, profession_type)
);
CREATE TABLE items (
    uid TEXT PRIMARY KEY,
    owner_type TEXT NOT NULL,
    owner_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    template_id INTEGER NOT NULL,
    rarity INTEGER NOT NULL DEFAULT 0,
    quantity INTEGER NOT NULL DEFAULT 1,
    coils_json TEXT NOT NULL DEFAULT '[]',
    equipped_slot INTEGER NOT NULL DEFAULT 0,
    slot_index INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE grant_receipts (
    character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    grant_key TEXT NOT NULL,
    action TEXT NOT NULL,
    revision INTEGER NOT NULL,
    created_utc TEXT NOT NULL,
    PRIMARY KEY (character_id, grant_key)
);
CREATE TABLE audit_log (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    created_utc TEXT NOT NULL,
    account_id TEXT NOT NULL,
    character_id TEXT NOT NULL,
    action TEXT NOT NULL,
    grant_key TEXT NOT NULL DEFAULT '',
    revision INTEGER NOT NULL,
    xp INTEGER NOT NULL,
    shards INTEGER NOT NULL,
    salvage INTEGER NOT NULL,
    item_count INTEGER NOT NULL,
    summary TEXT NOT NULL DEFAULT ''
);
"""


def write_saved_bull_fixture(
    root_tmp: Path,
    *,
    players: int = 20,
    broken_mask: int = 3,
    test_id: str = "bullsave20270101test",
    late_payment_after_reset_seat: int | None = None,
    claim_after_reset_seat: int | None = None,
    remote_private_leak_seat: int | None = None,
    missing_ready_seat: int | None = None,
    missing_staged_seat: int | None = None,
    omit_receipt_slot: int | None = None,
    mismatched_grant_key_slot: int | None = None,
    duplicate_audit_slot: int | None = None,
    wrong_xp_slot: int | None = None,
    wrong_mastery_slot: int | None = None,
    omit_gauntlets_slot: int | None = None,
    omit_coil_slot: int | None = None,
    leave_session_active_slot: int | None = None,
    foundry_checkpoint_slot: int | None = None,
    leave_unflushed_wal: bool = False,
) -> tuple[Path, Path, Path]:
    run_dir = root_tmp / "run"
    tests_root = root_tmp / "ProfileTests"
    db_dir = tests_root / test_id
    db_dir.mkdir(parents=True, exist_ok=True)
    db_path = db_dir / "Reach.sqlite"

    bull_fixtures.write_valid_run(run_dir, players=players, lag=60, loss=1, broken_mask=broken_mask)
    rewards = save_checker.expected_bull_rewards(broken_mask)
    seats = [chr(ord("A") + i) for i in range(players)]
    now_utc = "2027-01-01T08:00:00.000Z"
    shared_grant_key = "a1b2c3d4e5f60718293a4b5c6d7e8f90"

    # Rewrite server.jsonl so claim precedes async salvage (+40ms SQLite commit latency)
    # and add profile_staged events before GoTime.
    srv_path = run_dir / "server.jsonl"
    srv_lines = [json.loads(line) for line in srv_path.read_text(encoding="utf-8").splitlines() if line.strip()]
    base_wall = 1000.0
    staged_lines = []
    for i, s in enumerate(seats):
        if missing_staged_seat == i:
            continue
        slot_pos = (i + 1) // 2 if (i % 2 == 1) else -(i // 2)
        ang = math.radians(180.0 + slot_pos * 18.0)
        staged_lines.append({
            "ev": "profile_staged", "t": -1.5, "wall": base_wall - 1.5,
            "who": s, "seat": i, "slot": i + 1,
            "p": [round(180000.0 + math.cos(ang) * 1650.0, 1), round(math.sin(ang) * 1650.0, 1), 95.0],
            "yaw": 0.0,
        })

    # Convert synchronous claim/salvage order into real async profile order: claim first, salvage +0.04s later.
    adjusted_srv = []
    salvage_wall_override: dict[str, float] = {}
    reset_wall = base_wall + 2.75
    for ev in srv_lines:
        if ev.get("ev") == "salvage" and ev.get("kind") == "bellow_bull":
            seat = bull_checker.bull_tag_to_seat(ev.get("who"))
            idx = ord(seat) - ord("A")
            ev = dict(ev)
            if late_payment_after_reset_seat == idx:
                ev["wall"] = round(reset_wall + 0.08, 4)
                ev["t"] = round(ev["wall"] - base_wall, 3)
            else:
                ev["wall"] = round(ev["wall"] + 0.04, 4)
                ev["t"] = round(ev["t"] + 0.04, 3)
            salvage_wall_override[seat] = ev["wall"]
        elif ev.get("ev") == "claim" and ev.get("kind") == "bellow_bull":
            seat = bull_checker.bull_tag_to_seat(ev.get("who"))
            idx = ord(seat) - ord("A")
            if claim_after_reset_seat == idx:
                ev = dict(ev)
                ev["wall"] = round(reset_wall + 0.02, 4)
                ev["t"] = round(ev["wall"] - base_wall, 3)
        adjusted_srv.append(ev)

    if late_payment_after_reset_seat is not None or claim_after_reset_seat is not None:
        adjusted_srv.append({
            "ev": "phase", "t": round(reset_wall - base_wall, 3), "wall": reset_wall,
            "kind": "bellow_bull", "from": "Dead", "to": "Idle",
            "hp": bull_checker.scale_max_hp(players), "maxHp": bull_checker.scale_max_hp(players),
            "broken": 0, "players": players, "reset": 1, "epoch": 2,
        })

    all_srv = staged_lines + adjusted_srv
    srv_path.write_text("\n".join(json.dumps(e) for e in all_srv) + "\n", encoding="utf-8")

    # Augment client1..clientN with profile_ready (t < 0) and profile_progress (post-claim).
    for i, s in enumerate(seats):
        c_path = run_dir / f"client{i + 1}.jsonl"
        c_lines = [json.loads(line) for line in c_path.read_text(encoding="utf-8").splitlines() if line.strip()]
        extra_pre = []
        if missing_ready_seat != i:
            extra_pre.append({
                "ev": "profile_ready", "t": -1.7, "wall": base_wall - 1.7,
                "me": s, "seat": i, "slot": i + 1, "name": save_checker.SEAT_HERO_NAMES[i],
                "rev": 1, "xp": 0, "bowXp": 0, "spearXp": 0, "shards": 0, "salvage": 0,
                "items": rewards["starter_items"],
            })

        # For late_payment_after_reset_seat, adjust client mySalvage timeline so owner replication arrives
        # ~90ms after the post-reset async salvage commit.
        if late_payment_after_reset_seat == i:
            s_wall = salvage_wall_override[s]
            patched = []
            for e in c_lines:
                if e.get("ev") == "hunt":
                    e = dict(e)
                    if e["wall"] < s_wall + 0.08:
                        e["mySalvage"] = 0
                        e["myRight"] = 1 if (e.get("bull") or {}).get("dead") else 0
                patched.append(e)
            patched.append({
                "ev": "saw_phase", "t": round(reset_wall - base_wall + 0.06, 3),
                "wall": round(reset_wall + 0.06, 4),
                "kind": "bellow_bull", "from": "Dead", "to": "Idle", "hp": bull_checker.scale_max_hp(players),
                "broken": 0, "epoch": 2,
            })
            last_hunt = next(e for e in reversed(patched) if e.get("ev") == "hunt")
            late_hunt = dict(last_hunt)
            late_hunt["wall"] = round(s_wall + 0.09, 4)
            late_hunt["t"] = round(late_hunt["wall"] - base_wall, 3)
            late_hunt["mySalvage"] = rewards["salvage"]
            late_hunt["myRight"] = 0
            late_hunt["phase"] = "claimed_hold"
            patched.append(late_hunt)
            c_lines = patched

        extra_post = [{
            "ev": "profile_progress", "t": 2.95, "wall": base_wall + 2.95,
            "me": s, "seat": i, "stage": "post_claim", "step": "Playing", "busy": 0,
            "slot": i + 1, "name": save_checker.SEAT_HERO_NAMES[i],
            "rev": rewards["revision"], "xp": rewards["xp"], "level": rewards["level"],
            "bowXp": rewards["bow_xp"], "bowMastery": rewards["bow_mastery"],
            "spearXp": rewards["spear_xp"], "spearMastery": rewards["spear_mastery"],
            "shards": rewards["shards"], "salvage": rewards["salvage"],
            "itemCount": rewards["final_items"], "bagCount": rewards["final_bag_count"],
            "hasBullGauntlets": 1, "hasFocusCoil": 1, "activeOutfit": 1,
            "remotePawns": players - 1, "remoteOutfitsSeen": players - 1,
            "remotePrivateLeak": 1 if remote_private_leak_seat == i else 0,
        }]
        c_path.write_text("\n".join(json.dumps(e) for e in (extra_pre + c_lines + extra_post)) + "\n", encoding="utf-8")

    # Write run.json linking the isolated DB.
    (run_dir / "run.json").write_text(json.dumps({
        "mode": "test", "target": "bull", "saved_hunt": True,
        "players": players, "profileTestId": test_id, "profileDbPath": str(db_path),
    }, indent=2), encoding="utf-8")

    # Populate real SQLite WAL database mirroring FCalyxProfileStore schema & clean shutdown.
    conn = sqlite3.connect(str(db_path))
    try:
        conn.execute("PRAGMA journal_mode = WAL;")
        conn.executescript(SCHEMA_SQL)
        for slot in range(1, players + 1):
            aid = f"local_slot_{slot:02d}"
            cid = f"local_char_{slot:02d}"
            name = save_checker.SEAT_HERO_NAMES[slot - 1]
            xp_val = rewards["xp"] + 50 if wrong_xp_slot == slot else rewards["xp"]
            bow_xp_val = rewards["bow_xp"] - 10 if wrong_mastery_slot == slot else rewards["bow_xp"]
            safe_x = 180500.0 if foundry_checkpoint_slot == slot else -950.0
            zone = "foundry" if foundry_checkpoint_slot == slot else "emerald_reach"

            conn.execute(
                "INSERT INTO accounts (id, local_slot, display_name, created_utc, updated_utc) VALUES (?, ?, ?, ?, ?);",
                (aid, slot, f"Local Slot {slot}", now_utc, now_utc),
            )
            revoked_at = None if leave_session_active_slot == slot else now_utc
            conn.execute(
                "INSERT INTO sessions (token_digest, account_id, issued_at, expires_at, revoked_at) VALUES (?, ?, ?, ?, ?);",
                (f"{slot:064x}", aid, now_utc, "2027-01-08T08:00:00.000Z", revoked_at),
            )
            conn.execute(
                "INSERT INTO characters (id, account_id, name, name_key, appearance_json, level, xp, shards, salvage, "
                "revision, hp, zone_id, safe_zone, safe_pos_x, safe_pos_y, checkpoint_revision, created_utc, updated_utc) "
                "VALUES (?, ?, ?, ?, '{}', ?, ?, ?, ?, ?, 100, ?, ?, ?, 0.0, 1, ?, ?);",
                (
                    cid, aid, name, name.lower(), rewards["level"], xp_val,
                    rewards["shards"], rewards["salvage"], rewards["revision"],
                    zone, zone, safe_x, now_utc, now_utc,
                ),
            )
            conn.execute(
                "INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES (?, 'spear', 1, 0);",
                (cid,),
            )
            conn.execute(
                "INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES (?, 'bow', ?, ?);",
                (cid, rewards["bow_mastery"], bow_xp_val),
            )

            # Equipped starter items
            for idx_eq, (tmpl, eq_slot, qty) in enumerate(sorted(save_checker.EXPECTED_EQUIPPED_ITEMS)):
                conn.execute(
                    "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, equipped_slot, slot_index) "
                    "VALUES (?, 'equipped', ?, ?, 0, ?, ?, ?);",
                    (uuid.uuid4().hex, cid, tmpl, qty, eq_slot, idx_eq),
                )
            # Bag starter + Bull reward items
            for idx_bag, (tmpl, rarity, qty) in enumerate(sorted(save_checker.EXPECTED_BAG_ITEMS)):
                if omit_gauntlets_slot == slot and tmpl == save_checker.ITEM_BULL_GAUNTLETS:
                    continue
                if omit_coil_slot == slot and tmpl == save_checker.ITEM_FOCUS_COIL:
                    continue
                conn.execute(
                    "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, equipped_slot, slot_index) "
                    "VALUES (?, 'inventory', ?, ?, ?, ?, 0, ?);",
                    (uuid.uuid4().hex, cid, tmpl, rarity, qty, idx_bag),
                )

            gkey = "ffffffffffffffffffffffffffffffff" if mismatched_grant_key_slot == slot else shared_grant_key
            if omit_receipt_slot != slot:
                conn.execute(
                    "INSERT INTO grant_receipts (character_id, grant_key, action, revision, created_utc) "
                    "VALUES (?, ?, 'award', ?, ?);",
                    (cid, gkey, rewards["revision"], now_utc),
                )

            conn.execute(
                "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count) "
                "VALUES (?, ?, ?, 'create', '', 1, 0, 0, 0, ?);",
                (now_utc, aid, cid, rewards["starter_items"]),
            )
            conn.execute(
                "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count) "
                "VALUES (?, ?, ?, 'award', ?, ?, ?, ?, ?, ?);",
                (now_utc, aid, cid, gkey, rewards["revision"], rewards["xp"], rewards["shards"], rewards["salvage"], rewards["final_items"]),
            )
            if duplicate_audit_slot == slot:
                conn.execute(
                    "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count) "
                    "VALUES (?, ?, ?, 'award', ?, 3, ?, ?, ?, ?);",
                    (now_utc, aid, cid, gkey, rewards["xp"] * 2, rewards["shards"] * 2, rewards["salvage"] * 2, rewards["final_items"]),
                )
        conn.commit()
        if not leave_unflushed_wal:
            conn.execute("PRAGMA wal_checkpoint(TRUNCATE);")
    finally:
        conn.close()

    if leave_unflushed_wal:
        Path(str(db_path) + "-wal").write_bytes(b"\x00" * 4096)

    return run_dir, tests_root, db_path


class TestCheckBullSave(unittest.TestCase):
    def test_valid_20_profile_run_passes_all_21_checks(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), players=20, broken_mask=3)
            res = save_checker.verify_saved_bull_run(
                run_dir, players=20, expected_lag=60, expected_loss=1,
                profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
            )
            self.assertTrue(res["ok"], [c for c in res["checks"] if not c["ok"]])
            self.assertEqual(res["passed"], 21)
            self.assertEqual(res["total"], 21)
            sq = res["metrics"]["sqlite"]
            self.assertEqual(sq["accounts"], 20)
            self.assertEqual(sq["characters"], 20)
            self.assertEqual(sq["sessionsActive"], 0)
            self.assertEqual(sq["totalSalvage"], 60)
            self.assertEqual(sq["totalXp"], 20 * 320)
            self.assertEqual(sq["totalBowXp"], 20 * 220)
            self.assertEqual(sq["totalShards"], 20 * 85)
            self.assertEqual(sq["totalItems"], 200)
            self.assertEqual(sq["bullGauntlets"], 20)
            self.assertEqual(sq["focusCoils"], 20)
            self.assertEqual(sq["grantReceipts"], 20)
            self.assertEqual(sq["auditRows"], 40)

    def test_valid_broken_masks_and_group_sizes(self):
        cases = [
            (1, 0, 260, 180, 65, 1),
            (4, 1, 290, 200, 75, 2),
            (20, 2, 290, 200, 75, 2),
        ]
        for players, mask, want_xp, want_bow, want_shards, want_salv in cases:
            with self.subTest(players=players, mask=mask):
                with tempfile.TemporaryDirectory() as td:
                    run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), players=players, broken_mask=mask)
                    res = save_checker.verify_saved_bull_run(
                        run_dir, players=players, expected_lag=60, expected_loss=1,
                        profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
                    )
                    self.assertTrue(res["ok"], [c for c in res["checks"] if not c["ok"]])
                    sq = res["metrics"]["sqlite"]
                    self.assertEqual(sq["totalXp"], players * want_xp)
                    self.assertEqual(sq["totalBowXp"], players * want_bow)
                    self.assertEqual(sq["totalShards"], players * want_shards)
                    self.assertEqual(sq["totalSalvage"], players * want_salv)

    def test_late_payment_after_reset_passes_while_claim_after_reset_fails(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir, tests_root, _db = write_saved_bull_fixture(
                Path(td), players=20, broken_mask=3, late_payment_after_reset_seat=19
            )
            res = save_checker.verify_saved_bull_run(
                run_dir, players=20, expected_lag=60, expected_loss=1,
                profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
            )
            self.assertTrue(res["ok"], [c for c in res["checks"] if not c["ok"]])
            self.assertEqual(res["metrics"]["salvage_claims"]["late_payment_after_reset"], 1)
            self.assertEqual(res["metrics"]["async_late_payment"]["late_after_reset_seats"], ["T"])

        with tempfile.TemporaryDirectory() as td:
            run_dir, tests_root, _db = write_saved_bull_fixture(
                Path(td), players=20, broken_mask=3, claim_after_reset_seat=19
            )
            res = save_checker.verify_saved_bull_run(
                run_dir, players=20, expected_lag=60, expected_loss=1,
                profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
            )
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("server_salvage_claims", failed)
            self.assertIn("async_late_payment_correctness", failed)

    def test_fails_on_owner_only_privacy_leak_or_missing_onboarding(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), remote_private_leak_seat=3)
            res = save_checker.verify_saved_bull_run(
                run_dir, players=20, expected_lag=60, expected_loss=1,
                profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
            )
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertEqual(failed, {"owner_progress_and_privacy"})

        with tempfile.TemporaryDirectory() as td:
            run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), missing_ready_seat=0, missing_staged_seat=1)
            res = save_checker.verify_saved_bull_run(
                run_dir, players=20, expected_lag=60, expected_loss=1,
                profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
            )
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertEqual(failed, {"profile_onboarding_and_staging"})

    def test_fails_on_sqlite_corruption_receipts_items_mastery_sessions_checkpoint(self):
        fault_cases = [
            ({"omit_receipt_slot": 12}, "sqlite_receipts_revisions_audit"),
            ({"mismatched_grant_key_slot": 5}, "sqlite_receipts_revisions_audit"),
            ({"duplicate_audit_slot": 7}, "sqlite_receipts_revisions_audit"),
            ({"wrong_xp_slot": 2}, "sqlite_profiles_and_mastery"),
            ({"wrong_mastery_slot": 4}, "sqlite_profiles_and_mastery"),
            ({"foundry_checkpoint_slot": 6}, "sqlite_profiles_and_mastery"),
            ({"omit_gauntlets_slot": 8}, "sqlite_items_and_reward_gear"),
            ({"omit_coil_slot": 9}, "sqlite_items_and_reward_gear"),
            ({"leave_session_active_slot": 1}, "sqlite_backup_and_integrity"),
            ({"leave_unflushed_wal": True}, "sqlite_backup_and_integrity"),
        ]
        for kw, expect_fail in fault_cases:
            with self.subTest(kw=kw):
                with tempfile.TemporaryDirectory() as td:
                    run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), **kw)
                    res = save_checker.verify_saved_bull_run(
                        run_dir, players=20, expected_lag=60, expected_loss=1,
                        profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
                    )
                    self.assertFalse(res["ok"])
                    failed = {c["name"] for c in res["checks"] if not c["ok"]}
                    self.assertIn(expect_fail, failed)

    def test_refuses_non_isolated_or_production_db_path(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            run_dir, tests_root, valid_db = write_saved_bull_fixture(root)
            outside_db = root / "Local" / "Reach.sqlite"
            outside_db.parent.mkdir(parents=True, exist_ok=True)
            outside_db.write_bytes(valid_db.read_bytes())

            res = save_checker.verify_saved_bull_run(
                run_dir, players=20, expected_lag=60, expected_loss=1,
                db_path=outside_db, profile_tests_root=tests_root,
                strict_sockets=True, strict_logs=True,
            )
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("sqlite_backup_and_integrity", failed)

            # Also verify non-alnum test ID is rejected.
            res2 = save_checker.verify_saved_bull_run(
                run_dir, players=20, expected_lag=60, expected_loss=1,
                profile_test_id="../Local", profile_tests_root=tests_root,
                strict_sockets=True, strict_logs=True,
            )
            self.assertFalse(res2["ok"])
            failed2 = {c["name"] for c in res2["checks"] if not c["ok"]}
            self.assertIn("sqlite_backup_and_integrity", failed2)


if __name__ == "__main__":
    unittest.main()
