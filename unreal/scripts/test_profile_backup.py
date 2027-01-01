"""Isolated unit tests for profile_backup.py (pure Python + tempfile, no UE or live saves)."""
from __future__ import annotations

from contextlib import closing, redirect_stderr, redirect_stdout
import hashlib
import io
import json
import os
from pathlib import Path
import sqlite3
import tempfile
import threading
import unittest

import profile_backup as pb


def _schema_statements(five_tracks: bool = True) -> tuple[str, ...]:
    weapon_check = (
        "weapon_type TEXT NOT NULL CHECK (weapon_type IN ('spear', 'bow', 'maul', 'pulse', 'mender')), "
        if five_tracks
        else "weapon_type TEXT NOT NULL CHECK (weapon_type IN ('spear', 'bow')), "
    )
    return (
        (
            "CREATE TABLE IF NOT EXISTS accounts ("
            "id TEXT PRIMARY KEY CHECK (length(id) > 0), "
            "local_slot INTEGER NOT NULL UNIQUE CHECK (local_slot >= 1 AND local_slot <= 20), "
            "discord_id TEXT UNIQUE, "
            "display_name TEXT NOT NULL DEFAULT '', "
            "avatar_url TEXT NOT NULL DEFAULT '', "
            "role TEXT NOT NULL DEFAULT 'player' CHECK (role IN ('player', 'gm')), "
            "allowlisted INTEGER NOT NULL DEFAULT 1 CHECK (allowlisted IN (0, 1)), "
            "preferences_json TEXT NOT NULL DEFAULT '{}', "
            "created_utc TEXT NOT NULL CHECK (length(created_utc) > 0), "
            "updated_utc TEXT NOT NULL CHECK (length(updated_utc) > 0)"
            ");"
        ),
        (
            "CREATE TABLE IF NOT EXISTS sessions ("
            "token_digest TEXT PRIMARY KEY CHECK (length(token_digest) = 64), "
            "account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE, "
            "issued_at TEXT NOT NULL CHECK (length(issued_at) > 0), "
            "expires_at TEXT NOT NULL CHECK (length(expires_at) > 0), "
            "revoked_at TEXT"
            ");"
        ),
        (
            "CREATE UNIQUE INDEX IF NOT EXISTS idx_sessions_active_account "
            "ON sessions(account_id) WHERE revoked_at IS NULL;"
        ),
        (
            "CREATE TABLE IF NOT EXISTS characters ("
            "id TEXT PRIMARY KEY CHECK (length(id) > 0), "
            "account_id TEXT NOT NULL UNIQUE REFERENCES accounts(id) ON DELETE CASCADE, "
            "name TEXT NOT NULL CHECK (length(name) > 0), "
            "name_key TEXT NOT NULL UNIQUE CHECK (length(name_key) > 0), "
            "appearance_version INTEGER NOT NULL DEFAULT 1 CHECK (appearance_version >= 1), "
            "appearance_json TEXT NOT NULL CHECK (length(appearance_json) > 0), "
            "level INTEGER NOT NULL DEFAULT 1 CHECK (level >= 1 AND level <= 20), "
            "xp INTEGER NOT NULL DEFAULT 0 CHECK (xp >= 0), "
            "shards INTEGER NOT NULL DEFAULT 0 CHECK (shards >= 0), "
            "salvage INTEGER NOT NULL DEFAULT 0 CHECK (salvage >= 0), "
            "revision INTEGER NOT NULL DEFAULT 1 CHECK (revision >= 1), "
            "hp INTEGER NOT NULL DEFAULT 100 CHECK (hp >= 0), "
            "stamina REAL NOT NULL DEFAULT 100.0 CHECK (stamina >= 0.0), "
            "active_weapon INTEGER NOT NULL DEFAULT 0 CHECK (active_weapon IN (0, 1)), "
            "zone_id TEXT NOT NULL DEFAULT 'emerald_reach' CHECK (length(zone_id) > 0), "
            "pos_x REAL NOT NULL DEFAULT -950.0, "
            "pos_y REAL NOT NULL DEFAULT 0.0, "
            "pos_z REAL NOT NULL DEFAULT 95.0, "
            "safe_zone TEXT NOT NULL DEFAULT 'emerald_reach' CHECK (length(safe_zone) > 0), "
            "safe_pos_x REAL NOT NULL DEFAULT -950.0, "
            "safe_pos_y REAL NOT NULL DEFAULT 0.0, "
            "safe_pos_z REAL NOT NULL DEFAULT 95.0, "
            "checkpoint_revision INTEGER NOT NULL DEFAULT 0 CHECK (checkpoint_revision >= 0), "
            "primary_weapon_uid TEXT NOT NULL DEFAULT '', "
            "secondary_weapon_uid TEXT NOT NULL DEFAULT '', "
            "armor_slots_json TEXT NOT NULL DEFAULT '{}', "
            "created_utc TEXT NOT NULL CHECK (length(created_utc) > 0), "
            "updated_utc TEXT NOT NULL CHECK (length(updated_utc) > 0)"
            ");"
        ),
        (
            "CREATE TABLE IF NOT EXISTS weapon_mastery ("
            "character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, "
            + weapon_check +
            "level INTEGER NOT NULL DEFAULT 1 CHECK (level >= 1 AND level <= 20), "
            "xp INTEGER NOT NULL DEFAULT 0 CHECK (xp >= 0), "
            "PRIMARY KEY (character_id, weapon_type)"
            ");"
        ),
        (
            "CREATE TABLE IF NOT EXISTS professions ("
            "character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, "
            "profession_type TEXT NOT NULL CHECK (length(profession_type) > 0), "
            "level INTEGER NOT NULL DEFAULT 1 CHECK (level >= 1 AND level <= 20), "
            "xp INTEGER NOT NULL DEFAULT 0 CHECK (xp >= 0), "
            "PRIMARY KEY (character_id, profession_type)"
            ");"
        ),
        (
            "CREATE TABLE IF NOT EXISTS items ("
            "uid TEXT PRIMARY KEY CHECK (length(uid) > 0), "
            "owner_type TEXT NOT NULL CHECK (owner_type IN ('inventory', 'equipped', 'guild_vault')), "
            "owner_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, "
            "template_id INTEGER NOT NULL CHECK (template_id > 0), "
            "rarity INTEGER NOT NULL DEFAULT 0 CHECK (rarity >= 0 AND rarity <= 2), "
            "quantity INTEGER NOT NULL DEFAULT 1 CHECK (quantity >= 1), "
            "coils_json TEXT NOT NULL DEFAULT '[]', "
            "equipped_slot INTEGER NOT NULL DEFAULT 0 CHECK (equipped_slot >= 0 AND equipped_slot <= 7), "
            "slot_index INTEGER NOT NULL DEFAULT 0 CHECK (slot_index >= 0), "
            "CHECK ((owner_type = 'equipped' AND equipped_slot > 0) OR (owner_type != 'equipped' AND equipped_slot = 0))"
            ");"
        ),
        "CREATE INDEX IF NOT EXISTS idx_items_owner ON items(owner_id, slot_index);",
        (
            "CREATE UNIQUE INDEX IF NOT EXISTS idx_items_equipped_slot "
            "ON items(owner_id, equipped_slot) WHERE owner_type = 'equipped' AND equipped_slot > 0;"
        ),
        (
            "CREATE TABLE IF NOT EXISTS grant_receipts ("
            "character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, "
            "grant_key TEXT NOT NULL CHECK (length(grant_key) > 0), "
            "action TEXT NOT NULL CHECK (length(action) > 0), "
            "revision INTEGER NOT NULL CHECK (revision >= 1), "
            "created_utc TEXT NOT NULL CHECK (length(created_utc) > 0), "
            "PRIMARY KEY (character_id, grant_key)"
            ");"
        ),
        (
            "CREATE TABLE IF NOT EXISTS audit_log ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "created_utc TEXT NOT NULL CHECK (length(created_utc) > 0), "
            "account_id TEXT NOT NULL CHECK (length(account_id) > 0), "
            "character_id TEXT NOT NULL CHECK (length(character_id) > 0), "
            "action TEXT NOT NULL CHECK (length(action) > 0), "
            "grant_key TEXT NOT NULL DEFAULT '', "
            "revision INTEGER NOT NULL CHECK (revision >= 1), "
            "xp INTEGER NOT NULL CHECK (xp >= 0), "
            "shards INTEGER NOT NULL CHECK (shards >= 0), "
            "salvage INTEGER NOT NULL CHECK (salvage >= 0), "
            "item_count INTEGER NOT NULL CHECK (item_count >= 0), "
            "summary TEXT NOT NULL DEFAULT ''"
            ");"
        ),
    )


CALYX_SCHEMA_STATEMENTS: tuple[str, ...] = _schema_statements(five_tracks=True)
CALYX_V1_SCHEMA_STATEMENTS: tuple[str, ...] = _schema_statements(five_tracks=False)

# Synthetic non-real canary strings to prove privacy redaction across all outputs and errors.
CANARY_SESSION_DIGEST_1 = "a1b2c3d4" * 8
CANARY_SESSION_DIGEST_2 = "f0e1d2c3" * 8
CANARY_DISCORD_ID = "synth-discord-canary-998877"
CANARY_DISPLAY_NAME = "PrivateOwnerAliasCanary"
CANARY_AVATAR_URL = "https://example.invalid/canary-avatar-secret.png"
CANARY_CHAR_NAME_1 = "KestrelCanaryOne"
CANARY_CHAR_NAME_2 = "WrenCanaryTwo"
CANARY_GRANT_KEY = "canary:grant:bellow_bull:001"
CANARY_AUDIT_SUMMARY = "CanaryPrivateAuditNote-DoNotLeak"


def _file_sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _armor_json(
    head: str = "",
    chest: str = "",
    gloves: str = "",
    legs: str = "",
    back: str = "",
) -> str:
    return json.dumps(
        {"head": head, "chest": chest, "gloves": gloves, "legs": legs, "back": back},
        separators=(",", ":"),
    )


def _init_calyx_schema(conn: sqlite3.Connection, *, wal: bool = True, five_tracks: bool = True) -> None:
    conn.execute("PRAGMA foreign_keys = ON;")
    if wal:
        jm = conn.execute("PRAGMA journal_mode = WAL;").fetchone()
        assert jm and jm[0].lower() == "wal"
        conn.execute("PRAGMA wal_autocheckpoint = 0;")
    conn.execute("BEGIN IMMEDIATE;")
    for stmt in (CALYX_SCHEMA_STATEMENTS if five_tracks else CALYX_V1_SCHEMA_STATEMENTS):
        conn.execute(stmt)
    if five_tracks:
        conn.execute("PRAGMA user_version = 2;")
    conn.execute("COMMIT;")


def _seed_slot(
    conn: sqlite3.Connection,
    *,
    slot: int,
    char_name: str,
    session_digest: str,
    discord_id: str | None = None,
    display_name: str = "",
    avatar_url: str = "",
    xp: int = 120,
    shards: int = 75,
    salvage: int = 4,
    revision: int = 3,
    grant_key: str | None = None,
    audit_summary: str = "seeded",
    in_transaction: bool = False,
    five_tracks: bool = True,
    primary_template_id: int = 1,
    secondary_template_id: int = 2,
    active_weapon: int = 0,
) -> dict[str, str]:
    acct_id = f"local_slot_{slot:02d}"
    char_id = f"local_char_{slot:02d}"
    primary_uid = f"00000000-0000-4000-8000-{slot:012d}"
    secondary_uid = f"00000000-0000-4000-8001-{slot:012d}"
    head_uid = f"00000000-0000-4000-8002-{slot:012d}"
    bag_uid = f"00000000-0000-4000-8003-{slot:012d}"
    now = "2027-01-01T07:00:00Z"
    exp = "2027-01-02T07:00:00Z"

    if not in_transaction:
        conn.execute("BEGIN IMMEDIATE;")

    conn.execute(
        "INSERT INTO accounts (id, local_slot, discord_id, display_name, avatar_url, role, "
        "allowlisted, preferences_json, created_utc, updated_utc) "
        "VALUES (?, ?, ?, ?, ?, 'player', 1, '{\"theme\":\"ember\"}', ?, ?);",
        (acct_id, slot, discord_id, display_name, avatar_url, now, now),
    )
    conn.execute(
        "INSERT INTO sessions (token_digest, account_id, issued_at, expires_at, revoked_at) "
        "VALUES (?, ?, ?, ?, NULL);",
        (session_digest, acct_id, now, exp),
    )
    conn.execute(
        "INSERT INTO characters (id, account_id, name, name_key, appearance_version, appearance_json, "
        "level, xp, shards, salvage, revision, hp, stamina, active_weapon, zone_id, "
        "pos_x, pos_y, pos_z, safe_zone, safe_pos_x, safe_pos_y, safe_pos_z, checkpoint_revision, "
        "primary_weapon_uid, secondary_weapon_uid, armor_slots_json, created_utc, updated_utc) "
        "VALUES (?, ?, ?, ?, 1, '{\"build\":1,\"face\":3}', 3, ?, ?, ?, ?, 100, 95.5, ?, "
        "'emerald_reach', -950.0, 12.0, 95.0, 'emerald_reach', -950.0, 12.0, 95.0, 2, ?, ?, ?, ?, ?);",
        (
            char_id,
            acct_id,
            char_name,
            char_name.lower(),
            xp,
            shards,
            salvage,
            revision,
            active_weapon,
            primary_uid,
            secondary_uid,
            _armor_json(head=head_uid),
            now,
            now,
        ),
    )
    conn.execute(
        "INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES (?, 'spear', 2, 60);",
        (char_id,),
    )
    conn.execute(
        "INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES (?, 'bow', 1, 25);",
        (char_id,),
    )
    if five_tracks:
        conn.execute(
            "INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES (?, 'maul', 1, 45);",
            (char_id,),
        )
        conn.execute(
            "INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES (?, 'pulse', 1, 15);",
            (char_id,),
        )
        conn.execute(
            "INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES (?, 'mender', 2, 130);",
            (char_id,),
        )
    conn.execute(
        "INSERT INTO professions (character_id, profession_type, level, xp) VALUES (?, 'weaver', 1, 15);",
        (char_id,),
    )
    conn.execute(
        "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, coils_json, equipped_slot, slot_index) "
        "VALUES (?, 'equipped', ?, ?, 1, 1, '[13]', 1, 0);",
        (primary_uid, char_id, primary_template_id),
    )
    conn.execute(
        "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, coils_json, equipped_slot, slot_index) "
        "VALUES (?, 'equipped', ?, ?, 0, 1, '[]', 2, 1);",
        (secondary_uid, char_id, secondary_template_id),
    )
    conn.execute(
        "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, coils_json, equipped_slot, slot_index) "
        "VALUES (?, 'equipped', ?, 3, 1, 1, '[]', 3, 2);",
        (head_uid, char_id),
    )
    conn.execute(
        "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, coils_json, equipped_slot, slot_index) "
        "VALUES (?, 'inventory', ?, 17, 0, 3, '[]', 0, 3);",
        (bag_uid, char_id),
    )
    if grant_key:
        conn.execute(
            "INSERT INTO grant_receipts (character_id, grant_key, action, revision, created_utc) "
            "VALUES (?, ?, 'hunt_award', ?, ?);",
            (char_id, grant_key, revision, now),
        )
    conn.execute(
        "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, "
        "revision, xp, shards, salvage, item_count, summary) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, 4, ?);",
        (
            now,
            acct_id,
            char_id,
            "hunt_award" if grant_key else "create",
            grant_key or "",
            revision,
            xp,
            shards,
            salvage,
            audit_summary,
        ),
    )
    if not in_transaction:
        conn.execute("COMMIT;")

    return {
        "account_id": acct_id,
        "character_id": char_id,
        "spear_uid": primary_uid,
        "bow_uid": secondary_uid,
        "head_uid": head_uid,
        "bag_uid": bag_uid,
    }


class TestProfileBackup(unittest.TestCase):
    def test_live_wal_backup_captures_uncheckpointed_commits_excludes_uncommitted_tx_and_leaves_source_untouched(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            src = root / "Reach.sqlite"
            bak = root / "Reach.backup.sqlite"

            with closing(sqlite3.connect(str(src), isolation_level=None)) as writer:
                _init_calyx_schema(writer, wal=True)
                _seed_slot(
                    writer,
                    slot=1,
                    char_name=CANARY_CHAR_NAME_1,
                    session_digest=CANARY_SESSION_DIGEST_1,
                    discord_id=CANARY_DISCORD_ID,
                    display_name=CANARY_DISPLAY_NAME,
                    avatar_url=CANARY_AVATAR_URL,
                    xp=100,
                    shards=50,
                    salvage=2,
                    revision=2,
                    grant_key=CANARY_GRANT_KEY,
                    audit_summary=CANARY_AUDIT_SUMMARY,
                )
                # Checkpoint slot 1 into main DB so main DB alone has only slot 1.
                writer.execute("PRAGMA wal_checkpoint(TRUNCATE);")

                # Commit slot 2 ONLY into the active WAL (wal_autocheckpoint=0 keeps it uncheckpointed),
                # using two Part 8 weapons (ShockMaul=18, MenderStaff=20) with active_weapon=1.
                _seed_slot(
                    writer,
                    slot=2,
                    char_name=CANARY_CHAR_NAME_2,
                    session_digest=CANARY_SESSION_DIGEST_2,
                    xp=240,
                    shards=90,
                    salvage=6,
                    revision=4,
                    grant_key="canary:grant:slot2:wal_only",
                    audit_summary="wal_only_commit",
                    primary_template_id=18,
                    secondary_template_id=20,
                    active_weapon=1,
                )

                # Open an outstanding UNCOMMITTED transaction (slot 3) that must NOT appear in backup.
                writer.execute("BEGIN IMMEDIATE;")
                _seed_slot(
                    writer,
                    slot=3,
                    char_name="UncommittedPhantomSeeker",
                    session_digest="99887766" * 8,
                    xp=999,
                    shards=888,
                    salvage=77,
                    revision=9,
                    grant_key="uncommitted:grant:003",
                    audit_summary="must_not_leak_or_persist",
                    in_transaction=True,
                )

                wal_file = Path(str(src) + "-wal")
                shm_file = Path(str(src) + "-shm")
                self.assertTrue(wal_file.is_file() and wal_file.stat().st_size > 0)
                self.assertTrue(shm_file.is_file())

                src_hash_before = _file_sha256(src)
                wal_hash_before = _file_sha256(wal_file)

                # Run stepped backup while writer holds active WAL + uncommitted transaction.
                report = pb.backup_database(src, bak, pages=2, sleep_ms=1.0)

                # Source DB and active WAL must be completely untouched (byte-identical).
                self.assertEqual(_file_sha256(src), src_hash_before)
                self.assertEqual(_file_sha256(wal_file), wal_hash_before)

                # Roll back the uncommitted transaction cleanly before closing writer.
                writer.execute("ROLLBACK;")

            # Verify backup report and standalone properties.
            self.assertTrue(report.source_had_wal_sidecar)
            self.assertTrue(report.verification.integrity_ok)
            self.assertTrue(report.verification.foreign_keys_ok)
            self.assertTrue(report.verification.schema_ok)
            self.assertTrue(report.verification.contents_ok)
            self.assertEqual(report.verification.journal_mode, "delete")
            self.assertEqual(report.verification.counts.accounts, 2)
            self.assertEqual(report.verification.counts.sessions, 2)
            self.assertEqual(report.verification.counts.characters, 2)
            self.assertEqual(report.verification.counts.weapon_mastery, 10)
            self.assertEqual(report.verification.counts.professions, 2)
            self.assertEqual(report.verification.counts.items, 8)
            self.assertEqual(report.verification.counts.grant_receipts, 2)
            self.assertEqual(report.verification.counts.audit_log, 2)
            self.assertEqual(report.verification.summary.total_xp, 340)
            self.assertEqual(report.verification.summary.total_shards, 140)
            self.assertEqual(report.verification.summary.total_salvage, 8)
            self.assertEqual(report.verification.summary.max_character_revision, 4)

            # Backup must leave zero sidecars on disk.
            for suffix in pb.SIDECAR_SUFFIXES:
                self.assertFalse(Path(str(bak) + suffix).exists())

            # Directly inspect backup to confirm slot 2 WAL record is present and slot 3 uncommitted is absent.
            with closing(sqlite3.connect(bak.resolve().as_uri() + "?mode=ro", uri=True)) as check_conn:
                char_ids = [r[0] for r in check_conn.execute("SELECT id FROM characters ORDER BY id;").fetchall()]
                self.assertEqual(char_ids, ["local_char_01", "local_char_02"])

    def test_v1_pre_migration_backup_and_restore_still_verify_cleanly(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            v1_src = root / "legacy_v1.sqlite"
            v1_bak = root / "legacy_v1.bak.sqlite"
            v1_rest = root / "legacy_v1.restored.sqlite"

            with closing(sqlite3.connect(str(v1_src), isolation_level=None)) as writer:
                _init_calyx_schema(writer, wal=True, five_tracks=False)
                _seed_slot(
                    writer,
                    slot=1,
                    char_name=CANARY_CHAR_NAME_1,
                    session_digest=CANARY_SESSION_DIGEST_1,
                    five_tracks=False,
                )

            b_rep = pb.backup_database(v1_src, v1_bak)
            self.assertEqual(b_rep.verification.counts.weapon_mastery, 2)
            r_rep = pb.restore_database(v1_bak, v1_rest)
            self.assertTrue(r_rep.parity_verified)

    def test_restore_rehearsal_to_new_db_verifies_parity_and_preserves_backup(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            src = root / "live_world.sqlite"
            bak = root / "snapshot_01.sqlite"
            restored = root / "rehearsal_restored.sqlite"

            with closing(sqlite3.connect(str(src), isolation_level=None)) as writer:
                _init_calyx_schema(writer, wal=True)
                _seed_slot(
                    writer,
                    slot=1,
                    char_name=CANARY_CHAR_NAME_1,
                    session_digest=CANARY_SESSION_DIGEST_1,
                    xp=400,
                    shards=180,
                    salvage=9,
                    revision=5,
                    grant_key=CANARY_GRANT_KEY,
                    primary_template_id=19,
                    secondary_template_id=20,
                    active_weapon=1,
                )
                pb.backup_database(src, bak)

            bak_hash_before = _file_sha256(bak)
            restore_report = pb.restore_database(bak, restored, pages=4, sleep_ms=1.0)

            self.assertTrue(restore_report.parity_verified)
            self.assertEqual(
                restore_report.source_verification.counts,
                restore_report.restored_verification.counts,
            )
            self.assertEqual(
                restore_report.source_verification.summary,
                restore_report.restored_verification.summary,
            )
            self.assertEqual(restore_report.restored_verification.journal_mode, "delete")
            self.assertEqual(_file_sha256(bak), bak_hash_before)

            for path in (bak, restored):
                for suffix in pb.SIDECAR_SUFFIXES:
                    self.assertFalse(Path(str(path) + suffix).exists())

            # Confirm restored database opens cleanly and has expected committed state.
            with closing(sqlite3.connect(restored.resolve().as_uri() + "?mode=ro", uri=True)) as conn:
                row = conn.execute(
                    "SELECT xp, shards, salvage, revision, active_weapon FROM characters WHERE id = 'local_char_01';"
                ).fetchone()
                self.assertEqual(row, (400, 180, 9, 5, 1))
                receipt_count = conn.execute("SELECT COUNT(*) FROM grant_receipts;").fetchone()[0]
                self.assertEqual(receipt_count, 1)

    def test_non_overwrite_guards_reject_existing_file_sidecars_dir_same_path_and_uris(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            src = root / "source.sqlite"
            with closing(sqlite3.connect(str(src), isolation_level=None)) as writer:
                _init_calyx_schema(writer, wal=True)
                _seed_slot(writer, slot=1, char_name=CANARY_CHAR_NAME_1, session_digest=CANARY_SESSION_DIGEST_1)

            # 1. Existing output file must not be overwritten.
            occupied = root / "occupied.sqlite"
            occupied.write_bytes(b"KEEP-EXISTING-BYTES")
            with self.assertRaises(pb.PathGuardError):
                pb.backup_database(src, occupied)
            self.assertEqual(occupied.read_bytes(), b"KEEP-EXISTING-BYTES")

            # 2. Existing -wal, -shm, or -journal sidecar at target path must reject even if main file absent.
            for suffix in pb.SIDECAR_SUFFIXES:
                target = root / f"with_sidecar_{suffix.strip('-')}.sqlite"
                sidecar = Path(str(target) + suffix)
                sidecar.write_bytes(b"EXISTING-SIDECAR")
                with self.assertRaises(pb.PathGuardError):
                    pb.backup_database(src, target)
                self.assertFalse(target.exists())
                self.assertEqual(sidecar.read_bytes(), b"EXISTING-SIDECAR")

            # 3. Same path (including case-variant on Windows) rejected.
            with self.assertRaises(pb.PathGuardError):
                pb.backup_database(src, src)
            if os.name == "nt":
                with self.assertRaises(pb.PathGuardError):
                    pb.backup_database(src, root / "SOURCE.SQLITE")

            # 4. Existing directory as output rejected.
            out_dir = root / "adir.sqlite"
            out_dir.mkdir()
            with self.assertRaises(pb.PathGuardError):
                pb.backup_database(src, out_dir)

            # 5. Missing parent directory rejected.
            with self.assertRaises(pb.PathGuardError):
                pb.backup_database(src, root / "does_not_exist" / "bak.sqlite")

            # 6. :memory: and file: URIs rejected.
            for bad in (":memory:", "file:test.sqlite?mode=ro", "   ", ""):
                with self.assertRaises(pb.PathGuardError):
                    pb.backup_database(bad, root / "ok.sqlite")
                with self.assertRaises(pb.PathGuardError):
                    pb.backup_database(src, bad)

            # 7. Restore also enforces identical non-overwrite + sidecar guards.
            valid_bak = root / "valid_bak.sqlite"
            pb.backup_database(src, valid_bak)
            for suffix in ("", *pb.SIDECAR_SUFFIXES):
                r_target = root / f"restore_guard_{suffix.strip('-') or 'main'}.sqlite"
                guard_file = Path(str(r_target) + suffix)
                guard_file.write_bytes(b"DO-NOT-TOUCH")
                with self.assertRaises(pb.PathGuardError):
                    pb.restore_database(valid_bak, r_target)
                self.assertEqual(guard_file.read_bytes(), b"DO-NOT-TOUCH")

    def test_reject_wrong_db_non_sqlite_empty_and_sidecar_input(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)

            # Non-SQLite text file
            txt = root / "notes.sqlite"
            txt.write_text("definitely not sqlite" * 20, encoding="utf-8")
            out1 = root / "out1.sqlite"
            with self.assertRaises(pb.DatabaseValidationError):
                pb.backup_database(txt, out1)
            self.assertFalse(out1.exists())

            # Empty 0-byte file
            empty = root / "empty.sqlite"
            empty.write_bytes(b"")
            out2 = root / "out2.sqlite"
            with self.assertRaises(pb.DatabaseValidationError):
                pb.backup_database(empty, out2)
            self.assertFalse(out2.exists())

            # Passing a -wal sidecar as input
            wal_input = root / "live.sqlite-wal"
            wal_input.write_bytes(b"walbytes" * 30)
            out3 = root / "out3.sqlite"
            with self.assertRaises(pb.PathGuardError):
                pb.backup_database(wal_input, out3)
            self.assertFalse(out3.exists())

            # Valid SQLite DB with completely unrelated schema
            wrong_db = root / "wrong.sqlite"
            with closing(sqlite3.connect(str(wrong_db))) as conn:
                conn.execute("CREATE TABLE something_else (id INTEGER PRIMARY KEY, label TEXT);")
                conn.execute("INSERT INTO something_else VALUES (1, 'nope');")
                conn.commit()
            out4 = root / "out4.sqlite"
            with self.assertRaises(pb.DatabaseValidationError):
                pb.backup_database(wrong_db, out4)
            self.assertFalse(out4.exists())
            with self.assertRaises(pb.DatabaseValidationError):
                pb.verify_database(wrong_db)

            # Partial Calyx schema missing audit_log table
            missing_table_db = root / "missing_audit.sqlite"
            with closing(sqlite3.connect(str(missing_table_db), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False)
                conn.execute("DROP TABLE audit_log;")
            out5 = root / "out5.sqlite"
            with self.assertRaises(pb.DatabaseValidationError):
                pb.backup_database(missing_table_db, out5)
            self.assertFalse(out5.exists())

            # Missing required index
            missing_idx_db = root / "missing_idx.sqlite"
            with closing(sqlite3.connect(str(missing_idx_db), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False)
                conn.execute("DROP INDEX idx_items_equipped_slot;")
            out6 = root / "out6.sqlite"
            with self.assertRaises(pb.DatabaseValidationError):
                pb.backup_database(missing_idx_db, out6)
            self.assertFalse(out6.exists())

    def test_reject_corrupt_integrity_and_cleanup_partial_output(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            corrupt = root / "corrupt.sqlite"

            # Populate enough audit rows to force multiple B-tree pages.
            with closing(sqlite3.connect(str(corrupt), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False)
                _seed_slot(conn, slot=1, char_name=CANARY_CHAR_NAME_1, session_digest=CANARY_SESSION_DIGEST_1)
                conn.execute("BEGIN IMMEDIATE;")
                for i in range(80):
                    conn.execute(
                        "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, "
                        "revision, xp, shards, salvage, item_count, summary) "
                        "VALUES ('2027-01-01T07:00:00Z', 'local_slot_01', 'local_char_01', 'pad', '', 1, 1, 1, 1, 4, ?);",
                        ("P" * 220 + str(i),),
                    )
                conn.execute("COMMIT;")

            # Corrupt a late data page's B-tree header (keep page 1 magic header intact).
            raw = bytearray(corrupt.read_bytes())
            self.assertGreaterEqual(len(raw), 4096 * 3)
            last_page_offset = len(raw) - 4096
            for i in range(last_page_offset, last_page_offset + 64):
                raw[i] = 0xFF
            corrupt.write_bytes(bytes(raw))

            with self.assertRaises(pb.DatabaseValidationError):
                pb.verify_database(corrupt)

            bak_out = root / "should_not_exist_bak.sqlite"
            with self.assertRaises(pb.DatabaseValidationError):
                pb.backup_database(corrupt, bak_out)
            self.assertFalse(bak_out.exists())
            for suffix in pb.SIDECAR_SUFFIXES:
                self.assertFalse(Path(str(bak_out) + suffix).exists())

            restore_out = root / "should_not_exist_restore.sqlite"
            with self.assertRaises(pb.DatabaseValidationError):
                pb.restore_database(corrupt, restore_out)
            self.assertFalse(restore_out.exists())

    def test_reject_foreign_key_violation_and_cleanup_output(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            bad_fk = root / "bad_fk.sqlite"
            with closing(sqlite3.connect(str(bad_fk), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False)
                _seed_slot(conn, slot=1, char_name=CANARY_CHAR_NAME_1, session_digest=CANARY_SESSION_DIGEST_1)
                conn.execute("PRAGMA foreign_keys = OFF;")
                conn.execute(
                    "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, coils_json, equipped_slot, slot_index) "
                    "VALUES ('orphan-item-uid', 'inventory', 'nonexistent_character', 17, 0, 1, '[]', 0, 9);"
                )

            with self.assertRaises(pb.DatabaseValidationError) as ctx:
                pb.verify_database(bad_fk)
            self.assertIn("foreign_key_check", str(ctx.exception))
            self.assertNotIn("orphan-item-uid", str(ctx.exception))
            self.assertNotIn("nonexistent_character", str(ctx.exception))

            out = root / "fk_fail_bak.sqlite"
            with self.assertRaises(pb.DatabaseValidationError):
                pb.backup_database(bad_fk, out)
            self.assertFalse(out.exists())

    def test_sunleaf_limit_counts_all_stacks_per_seeker(self):
        with tempfile.TemporaryDirectory() as td:
            src = Path(td) / "gathered.sqlite"
            with closing(sqlite3.connect(str(src), isolation_level=None)) as writer:
                _init_calyx_schema(writer, wal=False)
                _seed_slot(writer, slot=1, char_name=CANARY_CHAR_NAME_1, session_digest=CANARY_SESSION_DIGEST_1)
                _seed_slot(writer, slot=2, char_name=CANARY_CHAR_NAME_2, session_digest=CANARY_SESSION_DIGEST_2)
                writer.execute("UPDATE items SET template_id=21, quantity=29 WHERE owner_type='inventory'")
                writer.execute(
                    "INSERT INTO items (uid,owner_type,owner_id,template_id,rarity,quantity,coils_json,equipped_slot,slot_index) "
                    "VALUES ('00000000-0000-4000-8004-000000000001','inventory','local_char_01',21,0,1,'[]',0,4)"
                )
                self.assertTrue(pb.verify_database(src).schema_ok)
                writer.execute("UPDATE items SET quantity=2 WHERE owner_id='local_char_01' AND slot_index=4")
                with self.assertRaisesRegex(pb.DatabaseValidationError, "Too much Sunleaf"):
                    pb.verify_database(src)

    def test_v4_rolled_gear_backs_up_and_bad_rolls_are_refused(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            src = root / "rolled.sqlite"
            with closing(sqlite3.connect(str(src), isolation_level=None)) as writer:
                _init_calyx_schema(writer, wal=False)
                _seed_slot(writer, slot=1, char_name=CANARY_CHAR_NAME_1, session_digest=CANARY_SESSION_DIGEST_1)
                # v4 rebuilds items with four qualities and a roll; journals arrived in v3.
                ddl = writer.execute("SELECT sql FROM sqlite_master WHERE name='items'").fetchone()[0]
                writer.execute("ALTER TABLE items RENAME TO items_old")
                writer.execute(ddl.replace("rarity <= 2", "rarity <= 3").replace(
                    "slot_index >= 0),", "slot_index >= 0), roll TEXT NOT NULL DEFAULT '',", 1))
                writer.execute("INSERT INTO items SELECT *, '' FROM items_old")
                writer.execute("DROP TABLE items_old")
                writer.execute("CREATE INDEX idx_items_owner ON items(owner_id, slot_index)")
                writer.execute("CREATE UNIQUE INDEX idx_items_equipped_slot ON items(owner_id, equipped_slot) "
                               "WHERE owner_type = 'equipped' AND equipped_slot > 0")
                for table, columns in pb.JOURNAL_SCHEMA.items():
                    writer.execute(f"CREATE TABLE {table} ({', '.join(columns)})")
                writer.execute("INSERT INTO world_state VALUES (1, 0, '2027-01-01T07:00:00Z')")
                writer.execute("INSERT INTO journals VALUES ('local_char_01', 0, 0)")
                writer.execute("PRAGMA user_version = 4")
                writer.execute("UPDATE items SET rarity=3, roll='7;1:12,3:40' WHERE equipped_slot=1")
                self.assertTrue(pb.verify_database(src).schema_ok)
                pb.backup_database(src, root / "rolled.bak.sqlite")
                self.assertTrue(pb.restore_database(root / "rolled.bak.sqlite", root / "rolled.new.sqlite").parity_verified)
                with closing(sqlite3.connect(str(root / "rolled.new.sqlite"))) as restored:
                    self.assertEqual(restored.execute("SELECT rarity, roll FROM items WHERE equipped_slot=1").fetchone(),
                                     (3, "7;1:12,3:40"))
                for good in ("", "1;", "30;1:1000", "10;8:1,1:1000,4:77"):
                    with self.subTest(roll=good):
                        writer.execute("UPDATE items SET roll=? WHERE equipped_slot=1", (good,))
                        self.assertTrue(pb.verify_database(src).contents_ok)
                for bad in ("31;1:12", "0;", "07;", "7", "7;9:12", "7;1:0", "7;1:01", "7;1:1,2:1,3:1,4:1",
                            "7;1:5,1:6", "7;1:1001", "7;1:9999", "7;1:5,", "7;1:5\n", "\u0667;1:5", "7;1:\u0665", " "):
                    with self.subTest(roll=bad):
                        writer.execute("UPDATE items SET roll=? WHERE equipped_slot=1", (bad,))
                        with self.assertRaisesRegex(pb.DatabaseValidationError, "Invalid roll"):
                            pb.verify_database(src)
                writer.execute("UPDATE items SET roll='' WHERE equipped_slot=1")
                for template in (*sorted(pb.COIL_TEMPLATE_IDS), 17, pb.SUNLEAF_TEMPLATE_ID):
                    with self.subTest(rolled_template=template):
                        writer.execute("DELETE FROM items WHERE uid='not-gear'")
                        writer.execute(
                            "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, coils_json, "
                            "equipped_slot, slot_index, roll) "
                            "VALUES ('not-gear', 'inventory', 'local_char_01', ?, 0, 1, '[]', 0, 50, '7;1:5')", (template,))
                        with self.assertRaisesRegex(pb.DatabaseValidationError, "Invalid roll"):
                            pb.verify_database(src)
                writer.execute("DELETE FROM items WHERE uid='not-gear'")

                # v5 adds the town's shared bill. A save that claims v5 without it is refused.
                writer.execute("PRAGMA user_version = 5")
                with self.assertRaisesRegex(pb.DatabaseValidationError, "town_projects"):
                    pb.verify_database(src)
                for table, columns in pb.TOWN_SCHEMA.items():
                    writer.execute(f"CREATE TABLE {table} ({', '.join(columns)})")
                self.assertEqual(pb.verify_database(src).counts.town_projects, 0)
                writer.execute("INSERT INTO town_projects VALUES (1, 300, 4, 0, '', '2027-01-01T08:00:00Z')")
                writer.execute("INSERT INTO town_gifts VALUES (1, 'local_char_01', 'Ada', 250, 4, 0, '2027-01-01T07:30:00Z')")
                writer.execute("INSERT INTO town_gifts VALUES (1, 'gone', 'Bram', 50, 0, 0, '2027-01-01T08:00:00Z')")
                good = pb.verify_database(src)
                self.assertEqual((good.counts.town_projects, good.counts.town_gifts), (1, 2))
                pb.backup_database(src, root / "town.bak.sqlite")
                self.assertTrue(pb.restore_database(root / "town.bak.sqlite", root / "town.new.sqlite").parity_verified)
                for broken, mended, message in (
                    ("UPDATE town_projects SET shards=299", "UPDATE town_projects SET shards=300", "does not match"),
                    ("UPDATE town_gifts SET salvage=5 WHERE name='Ada'", "UPDATE town_gifts SET salvage=4 WHERE name='Ada'", "does not match"),
                    ("UPDATE town_gifts SET project_id=2 WHERE name='Bram'",
                     "UPDATE town_gifts SET project_id=1 WHERE name='Bram'", "does not match"),
                    ("UPDATE town_gifts SET shards=0 WHERE name='Bram'",
                     "UPDATE town_gifts SET shards=50 WHERE name='Bram'", "Invalid values on town_gifts"),
                    ("UPDATE town_projects SET updated_utc=''", "UPDATE town_projects SET updated_utc='x'",
                     "Invalid values on town_projects"),
                ):
                    with self.subTest(broken=broken):
                        writer.execute(broken)
                        with self.assertRaisesRegex(pb.DatabaseValidationError, message):
                            pb.verify_database(src)
                        writer.execute(mended)
                writer.execute("UPDATE town_gifts SET name='Bea' WHERE name='Bram'")
                self.assertNotEqual(pb.verify_database(src).summary.content_sha256, good.summary.content_sha256)

                # v6 adds machine parts and a retune that waits for its choice.
                writer.execute("PRAGMA user_version = 6")
                with self.assertRaisesRegex(pb.DatabaseValidationError, "machine_parts"):
                    pb.verify_database(src)
                writer.execute("CREATE TABLE machine_parts (character_id, part_id, quantity)")
                with self.assertRaisesRegex(pb.DatabaseValidationError, "pending"):
                    pb.verify_database(src)
                writer.execute("ALTER TABLE items ADD COLUMN pending TEXT NOT NULL DEFAULT ''")
                self.assertEqual(pb.verify_database(src).counts.machine_parts, 0)
                writer.execute("INSERT INTO machine_parts VALUES ('local_char_01', 1, 14)")
                writer.execute("UPDATE items SET roll='7;1:12,3:40', pending='4:31,2:9' WHERE equipped_slot=1")
                good = pb.verify_database(src)
                self.assertEqual(good.counts.machine_parts, 1)
                pb.backup_database(src, root / "parts.bak.sqlite")
                self.assertTrue(pb.restore_database(root / "parts.bak.sqlite", root / "parts.new.sqlite").parity_verified)
                with closing(sqlite3.connect(str(root / "parts.new.sqlite"))) as restored:
                    self.assertEqual(restored.execute("SELECT quantity FROM machine_parts").fetchall(), [(14,)])
                    self.assertEqual(restored.execute("SELECT pending FROM items WHERE equipped_slot=1").fetchone(), ("4:31,2:9",))
                for change in ("UPDATE machine_parts SET quantity=13", "UPDATE items SET pending='4:31,2:8' WHERE equipped_slot=1"):
                    writer.execute(change)
                    self.assertNotEqual(pb.verify_database(src).summary.content_sha256, good.summary.content_sha256)
                for quantity, part in ((-1, 1), (10000, 1), ("'x'", 1), (1, 0)):
                    with self.subTest(quantity=quantity, part=part):
                        writer.execute(f"UPDATE machine_parts SET quantity={quantity}, part_id={part}")
                        with self.assertRaisesRegex(pb.DatabaseValidationError, "Invalid values on machine_parts"):
                            pb.verify_database(src)
                writer.execute("UPDATE machine_parts SET quantity=0, part_id=1")
                self.assertTrue(pb.verify_database(src).contents_ok)
                # v7 only recounts experience, so nothing else about the file changes.
                writer.execute("PRAGMA user_version = 7")
                pb.backup_database(src, root / "levels.bak.sqlite")
                self.assertTrue(pb.restore_database(root / "levels.bak.sqlite", root / "levels.new.sqlite").parity_verified)
                for bad in ("7;4:31", "9:1", "4:0", "4:31,", "4:31,4:30", "1:1,2:1,3:1,4:1", "4:1001", " "):
                    with self.subTest(pending=bad):
                        writer.execute("UPDATE items SET pending=? WHERE equipped_slot=1", (bad,))
                        with self.assertRaisesRegex(pb.DatabaseValidationError, "Invalid pending"):
                            pb.verify_database(src)
                writer.execute("UPDATE items SET roll='', rarity=0, pending='4:31' WHERE equipped_slot=1")
                with self.assertRaisesRegex(pb.DatabaseValidationError, "Invalid pending"):
                    pb.verify_database(src)

    def test_reject_calyx_domain_content_violations(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)

            # 1. Equipment mismatch between characters.armor_slots_json and equipped items
            equip_bad = root / "equip_bad.sqlite"
            with closing(sqlite3.connect(str(equip_bad), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False)
                _seed_slot(conn, slot=1, char_name=CANARY_CHAR_NAME_1, session_digest=CANARY_SESSION_DIGEST_1)
                conn.execute(
                    "UPDATE characters SET armor_slots_json = ? WHERE id = 'local_char_01';",
                    (_armor_json(head="wrong-uid"),),
                )
            out_eq = root / "out_eq.sqlite"
            with self.assertRaises(pb.DatabaseValidationError) as ctx:
                pb.backup_database(equip_bad, out_eq)
            self.assertIn("Equipment consistency mismatch", str(ctx.exception))
            self.assertNotIn(CANARY_CHAR_NAME_1, str(ctx.exception))
            self.assertFalse(out_eq.exists())

            # 2. Missing required weapon_mastery ('mender') on a v2 database
            mastery_bad = root / "mastery_bad.sqlite"
            with closing(sqlite3.connect(str(mastery_bad), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False)
                _seed_slot(conn, slot=1, char_name=CANARY_CHAR_NAME_1, session_digest=CANARY_SESSION_DIGEST_1)
                conn.execute("DELETE FROM weapon_mastery WHERE weapon_type = 'mender';")
            with self.assertRaises(pb.DatabaseValidationError):
                pb.verify_database(mastery_bad)

            # 3. Half-migrated mismatch: user_version=2 on a v1 spear+bow CHECK table
            version_mismatch = root / "version_mismatch.sqlite"
            with closing(sqlite3.connect(str(version_mismatch), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False, five_tracks=False)
                _seed_slot(conn, slot=1, char_name=CANARY_CHAR_NAME_1, session_digest=CANARY_SESSION_DIGEST_1, five_tracks=False)
                conn.execute("PRAGMA user_version = 2;")
            with self.assertRaises(pb.DatabaseValidationError):
                pb.verify_database(version_mismatch)

            # 4. Duplicate weapon template equipped in both Primary and Secondary slots
            dup_weapon = root / "dup_weapon.sqlite"
            with closing(sqlite3.connect(str(dup_weapon), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False)
                _seed_slot(
                    conn,
                    slot=1,
                    char_name=CANARY_CHAR_NAME_1,
                    session_digest=CANARY_SESSION_DIGEST_1,
                    primary_template_id=18,
                    secondary_template_id=18,
                )
            with self.assertRaises(pb.DatabaseValidationError):
                pb.verify_database(dup_weapon)

            # 5. Malformed coils_json
            coils_bad = root / "coils_bad.sqlite"
            with closing(sqlite3.connect(str(coils_bad), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False)
                _seed_slot(conn, slot=1, char_name=CANARY_CHAR_NAME_1, session_digest=CANARY_SESSION_DIGEST_1)
                conn.execute("UPDATE items SET coils_json = '{not-a-list}' WHERE slot_index = 0;")
            with self.assertRaises(pb.DatabaseValidationError):
                pb.verify_database(coils_bad)

    def test_privacy_excludes_session_identifiers_and_names_from_all_cli_outputs(self):
        canaries = (
            CANARY_SESSION_DIGEST_1,
            CANARY_SESSION_DIGEST_1[:16],
            CANARY_DISCORD_ID,
            CANARY_DISPLAY_NAME,
            CANARY_AVATAR_URL,
            CANARY_CHAR_NAME_1,
            CANARY_CHAR_NAME_1.lower(),
            CANARY_GRANT_KEY,
            CANARY_AUDIT_SUMMARY,
            "local_slot_01",
            "local_char_01",
        )
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            src = root / "privacy_src.sqlite"
            bak = root / "privacy_bak.sqlite"
            rest = root / "privacy_rest.sqlite"

            with closing(sqlite3.connect(str(src), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=True)
                _seed_slot(
                    conn,
                    slot=1,
                    char_name=CANARY_CHAR_NAME_1,
                    session_digest=CANARY_SESSION_DIGEST_1,
                    discord_id=CANARY_DISCORD_ID,
                    display_name=CANARY_DISPLAY_NAME,
                    avatar_url=CANARY_AVATAR_URL,
                    grant_key=CANARY_GRANT_KEY,
                    audit_summary=CANARY_AUDIT_SUMMARY,
                )

            commands = [
                ["backup", "--source", str(src), "--output", str(bak)],
                ["verify", "--database", str(bak)],
                ["verify", "--database", str(bak), "--json"],
                ["restore", "--backup", str(bak), "--output", str(rest)],
                ["restore", "--backup", str(bak), "--output", str(root / "privacy_rest2.sqlite"), "--json"],
            ]
            for argv in commands:
                out_buf = io.StringIO()
                err_buf = io.StringIO()
                with redirect_stdout(out_buf), redirect_stderr(err_buf):
                    rc = pb.main(argv)
                self.assertEqual(rc, 0, msg=f"CLI failed for {argv}: {err_buf.getvalue()}")
                combined = out_buf.getvalue() + "\n" + err_buf.getvalue()
                for canary in canaries:
                    self.assertNotIn(
                        canary,
                        combined,
                        msg=f"Sensitive canary {canary!r} leaked in CLI output for {argv}",
                    )
                if "--json" in argv:
                    parsed = json.loads(out_buf.getvalue())
                    self.assertIsInstance(parsed, dict)

            # Also verify CLI error paths on stderr never leak canaries.
            eq_bad = root / "privacy_eq_bad.sqlite"
            with closing(sqlite3.connect(str(eq_bad), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False)
                _seed_slot(
                    conn,
                    slot=1,
                    char_name=CANARY_CHAR_NAME_1,
                    session_digest=CANARY_SESSION_DIGEST_1,
                    discord_id=CANARY_DISCORD_ID,
                    display_name=CANARY_DISPLAY_NAME,
                    avatar_url=CANARY_AVATAR_URL,
                    grant_key=CANARY_GRANT_KEY,
                    audit_summary=CANARY_AUDIT_SUMMARY,
                )
                conn.execute(
                    "UPDATE characters SET primary_weapon_uid = 'mismatch-uid' WHERE id = 'local_char_01';"
                )
            out_err_buf = io.StringIO()
            err_err_buf = io.StringIO()
            with redirect_stdout(out_err_buf), redirect_stderr(err_err_buf):
                rc_err = pb.main(["verify", "--database", str(eq_bad)])
            self.assertEqual(rc_err, 1)
            combined_err = out_err_buf.getvalue() + "\n" + err_err_buf.getvalue()
            for canary in canaries:
                self.assertNotIn(canary, combined_err)

    def test_paths_with_spaces_and_hash_characters_round_trip_cleanly(self):
        with tempfile.TemporaryDirectory() as td:
            sub = Path(td) / "world #1 saves"
            sub.mkdir()
            src = sub / "Reach #1.sqlite"
            bak = sub / "Reach #1 backup.sqlite"
            rest = sub / "Reach #1 restored.sqlite"

            with closing(sqlite3.connect(str(src), isolation_level=None)) as writer:
                _init_calyx_schema(writer, wal=True)
                _seed_slot(writer, slot=1, char_name=CANARY_CHAR_NAME_1, session_digest=CANARY_SESSION_DIGEST_1)
                b_rep = pb.backup_database(src, bak)
                self.assertEqual(b_rep.verification.counts.characters, 1)

            r_rep = pb.restore_database(bak, rest)
            self.assertTrue(r_rep.parity_verified)

    def test_empty_initialized_calyx_db_succeeds_backup_verify_restore(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            src = root / "empty_world.sqlite"
            bak = root / "empty_bak.sqlite"
            rest = root / "empty_rest.sqlite"

            with closing(sqlite3.connect(str(src), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=True)

            b_rep = pb.backup_database(src, bak)
            self.assertEqual(b_rep.verification.counts.characters, 0)
            self.assertEqual(b_rep.verification.counts.items, 0)
            self.assertEqual(b_rep.verification.counts.grant_receipts, 0)
            self.assertEqual(b_rep.verification.counts.audit_log, 0)

            r_rep = pb.restore_database(bak, rest)
            self.assertTrue(r_rep.parity_verified)

    def test_concurrent_wal_writer_during_stepped_backup_produces_consistent_snapshot(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            src = root / "concurrent.sqlite"
            bak = root / "concurrent_bak.sqlite"

            with closing(sqlite3.connect(str(src), isolation_level=None)) as setup:
                _init_calyx_schema(setup, wal=True)
                _seed_slot(
                    setup,
                    slot=1,
                    char_name=CANARY_CHAR_NAME_1,
                    session_digest=CANARY_SESSION_DIGEST_1,
                    xp=10,
                    shards=10,
                    salvage=1,
                    revision=1,
                )

            stop_event = threading.Event()
            writer_errors: list[Exception] = []

            def writer_loop() -> None:
                try:
                    with closing(sqlite3.connect(str(src), isolation_level=None, timeout=5.0)) as w:
                        w.execute("PRAGMA foreign_keys = ON;")
                        w.execute("PRAGMA wal_autocheckpoint = 0;")
                        rev = 1
                        while not stop_event.is_set() and rev < 40:
                            rev += 1
                            gkey = f"concurrent:grant:{rev}"
                            w.execute("BEGIN IMMEDIATE;")
                            w.execute(
                                "UPDATE characters SET revision = ?, xp = xp + 10, shards = shards + 5 "
                                "WHERE id = 'local_char_01';",
                                (rev,),
                            )
                            w.execute(
                                "INSERT INTO grant_receipts (character_id, grant_key, action, revision, created_utc) "
                                "VALUES ('local_char_01', ?, 'hunt_award', ?, '2027-01-01T07:01:00Z');",
                                (gkey, rev),
                            )
                            w.execute(
                                "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, "
                                "revision, xp, shards, salvage, item_count, summary) "
                                "VALUES ('2027-01-01T07:01:00Z', 'local_slot_01', 'local_char_01', 'hunt_award', ?, ?, ?, ?, 1, 4, 'tick');",
                                (gkey, rev, 10 * rev, 10 + 5 * (rev - 1)),
                            )
                            w.execute("COMMIT;")
                except Exception as exc:  # pragma: no cover - asserted empty below
                    writer_errors.append(exc)

            t = threading.Thread(target=writer_loop, daemon=True)
            t.start()
            try:
                report = pb.backup_database(src, bak, pages=1, sleep_ms=1.0, busy_timeout_ms=5000)
            finally:
                stop_event.set()
                t.join(timeout=5.0)

            self.assertEqual(writer_errors, [])
            self.assertTrue(report.verification.integrity_ok)
            self.assertTrue(report.verification.foreign_keys_ok)
            # Point-in-time atomic invariant: every grant_receipt added after initial create has matching audit_log + revision.
            # Initial state: revision=1, grant_receipts=0, audit_log=1. Each tx increments all three together.
            v = report.verification
            self.assertEqual(v.summary.max_character_revision, v.counts.grant_receipts + 1)
            self.assertEqual(v.counts.audit_log, v.counts.grant_receipts + 1)

    def test_cli_requires_explicit_paths_and_validates_tuning(self):
        with redirect_stderr(io.StringIO()):
            for bad_argv in (
                [],
                ["backup"],
                ["backup", "--source", "a.sqlite"],
                ["restore", "--backup", "a.sqlite"],
                ["verify"],
            ):
                with self.assertRaises(SystemExit) as cm:
                    pb.main(bad_argv)
                self.assertNotEqual(cm.exception.code, 0)

        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            src = root / "tuning.sqlite"
            with closing(sqlite3.connect(str(src), isolation_level=None)) as conn:
                _init_calyx_schema(conn, wal=False)

            for bad_tuning in (
                ["backup", "--source", str(src), "--output", str(root / "o1.sqlite"), "--pages", "0"],
                ["backup", "--source", str(src), "--output", str(root / "o2.sqlite"), "--sleep-ms", "-1"],
                ["backup", "--source", str(src), "--output", str(root / "o3.sqlite"), "--busy-timeout-ms", "-5"],
            ):
                err = io.StringIO()
                with redirect_stderr(err):
                    rc = pb.main(bad_tuning)
                self.assertEqual(rc, 1)
                self.assertIn("ERROR:", err.getvalue())


if __name__ == "__main__":
    unittest.main()
