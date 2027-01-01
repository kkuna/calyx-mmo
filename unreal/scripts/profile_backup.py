"""Offline SQLite backup, verification, and restore-rehearsal utility for Calyx profiles.

Desktop-only operational tool for a Calyx world owner to:
1. Create a consistent point-in-time backup from a live (WAL-mode) or closed Calyx SQLite
   profile database using Python's ``sqlite3.Connection.backup()`` API — never copying raw
   ``-wal``/``-shm`` files and never mutating the source database.
2. Verify any Calyx profile database or backup read-only (``PRAGMA integrity_check``,
   ``PRAGMA foreign_key_check``, expected Calyx schema tables/columns/indexes, row counts,
   and Calyx domain invariants across v1 two-track, v2 five-track and v3 journal saves).
3. Rehearse restoring a verified backup into ANOTHER brand-new SQLite database file using
   ``sqlite3.Connection.backup()``, then verify full count and content-digest parity.

Safety guarantees:
- Explicit input and output paths are always required (no implicit game save paths).
- Strict non-overwrite guard refuses occupied destination paths and any pre-existing
  ``-wal``, ``-shm``, or ``-journal`` sidecars, using atomic ``O_CREAT | O_EXCL`` creation.
- Source databases are opened strictly read-only (``mode=ro`` URI + ``PRAGMA query_only=ON``).
- Zero user-supplied SQL is accepted or executed.
- Backup and restored files are self-contained (switched to ``journal_mode=DELETE`` on the
  new destination only; ``FCalyxProfileStore`` re-enables WAL automatically on server boot).
- Privacy: session identifiers/digests, account names/Discord IDs/avatars, character names,
  grant keys, and audit summaries are excluded from all console output, JSON output, and
  error messages. Backup files themselves remain private because they include account and
  session records.
"""
from __future__ import annotations

import argparse
from contextlib import closing
from dataclasses import asdict, dataclass
import hashlib
import json
import re
import math
import os
from pathlib import Path
import sqlite3
import sys
import time
from typing import Any


SQLITE_MAGIC_HEADER = b"SQLite format 3\x00"
SQLITE_MIN_HEADER_BYTES = 100
SIDECAR_SUFFIXES: tuple[str, ...] = ("-wal", "-shm", "-journal")

DEFAULT_BACKUP_PAGES = 100
DEFAULT_BACKUP_SLEEP_MS = 25.0
DEFAULT_BUSY_TIMEOUT_MS = 5000
MAX_SUPPORTED_SCHEMA_VERSION = 7  # 7 moved experience to the longer level table and changed no table or column.
PART_SCHEMA_VERSION = 6
TOWN_SCHEMA_VERSION = 5
ROLL_SCHEMA_VERSION = 4
JOURNAL_SCHEMA_VERSION = 3
MAX_JOURNAL_JOBS = 64
MAX_JOB_GOALS = 8
MAX_UINT32 = 0xFFFFFFFF

PRIVACY_NOTICE = (
    "Database and backup files are private (including account and session records); "
    "store privately and never commit or share."
)

# Exact live Calyx profile schema defined in CalyxProfileStore.cpp::InitializeSchema.
REQUIRED_SCHEMA: dict[str, tuple[str, ...]] = {
    "accounts": (
        "id",
        "local_slot",
        "discord_id",
        "display_name",
        "avatar_url",
        "role",
        "allowlisted",
        "preferences_json",
        "created_utc",
        "updated_utc",
    ),
    "sessions": (
        "token_digest",
        "account_id",
        "issued_at",
        "expires_at",
        "revoked_at",
    ),
    "characters": (
        "id",
        "account_id",
        "name",
        "name_key",
        "appearance_version",
        "appearance_json",
        "level",
        "xp",
        "shards",
        "salvage",
        "revision",
        "hp",
        "stamina",
        "active_weapon",
        "zone_id",
        "pos_x",
        "pos_y",
        "pos_z",
        "safe_zone",
        "safe_pos_x",
        "safe_pos_y",
        "safe_pos_z",
        "checkpoint_revision",
        "primary_weapon_uid",
        "secondary_weapon_uid",
        "armor_slots_json",
        "created_utc",
        "updated_utc",
    ),
    "weapon_mastery": (
        "character_id",
        "weapon_type",
        "level",
        "xp",
    ),
    "professions": (
        "character_id",
        "profession_type",
        "level",
        "xp",
    ),
    "items": (
        "uid",
        "owner_type",
        "owner_id",
        "template_id",
        "rarity",
        "quantity",
        "coils_json",
        "equipped_slot",
        "slot_index",
    ),
    "grant_receipts": (
        "character_id",
        "grant_key",
        "action",
        "revision",
        "created_utc",
    ),
    "audit_log": (
        "id",
        "created_utc",
        "account_id",
        "character_id",
        "action",
        "grant_key",
        "revision",
        "xp",
        "shards",
        "salvage",
        "item_count",
        "summary",
    ),
}

# Added in version 3. Older saves and their automatic snapshots do not have these.
JOURNAL_SCHEMA: dict[str, tuple[str, ...]] = {
    "journals": ("character_id", "pinned", "discovered"),
    "journal_jobs": (
        "character_id",
        "job_id",
        "slot_index",
        "state",
        "run",
        "completions",
        "counts_json",
    ),
    "world_state": ("id", "relays", "updated_utc"),
}

# Added in version 5: what the settlement is building together, and who paid for it.
TOWN_SCHEMA: dict[str, tuple[str, ...]] = {
    "town_projects": ("project_id", "shards", "salvage", "sunleaf", "completed_utc", "updated_utc"),
    "town_gifts": ("project_id", "character_id", "name", "shards", "salvage", "sunleaf", "first_utc"),
}

REQUIRED_INDEXES: tuple[str, ...] = (
    "idx_sessions_active_account",
    "idx_items_owner",
    "idx_items_equipped_slot",
)

ARMOR_SLOT_KEYS: dict[int, str] = {
    3: "head",
    4: "chest",
    5: "gloves",
    6: "legs",
    7: "back",
}
EXPECTED_ARMOR_KEYS: frozenset[str] = frozenset(ARMOR_SLOT_KEYS.values())
VALID_ROLES: frozenset[str] = frozenset({"player", "gm"})
VALID_OWNER_TYPES: frozenset[str] = frozenset({"inventory", "equipped", "guild_vault"})
V1_WEAPON_TYPES: frozenset[str] = frozenset({"spear", "bow"})
V2_WEAPON_TYPES: frozenset[str] = frozenset({"spear", "bow", "maul", "pulse", "mender"})
REQUIRED_WEAPON_TYPES: frozenset[str] = V2_WEAPON_TYPES

# Stable ECalItem IDs on disk (CalyxProfileTypes.h).
MAX_ITEM_TEMPLATE_ID = 21
SUNLEAF_TEMPLATE_ID = 21
MAX_SUNLEAF = 30  # Total per character, across every stack.
WEAPON_TEMPLATE_IDS: frozenset[int] = frozenset({1, 2, 18, 19, 20})
ARMOR_TEMPLATE_SLOTS: dict[int, int] = {
    3: 3, 4: 3,    # Head: ReedCrown, ForgeVisor
    5: 4, 6: 4,    # Chest: WeaverCoat, FoundryCuirass
    7: 5, 8: 5,    # Gloves: CopperGuards, BullGauntlets
    9: 6, 10: 6,   # Legs: ReedGaiters, FurnaceGreaves
    11: 7, 12: 7,  # Back: ReedCharm, HoundMantle
}
COIL_TEMPLATE_IDS: frozenset[int] = frozenset({13, 14, 15, 16})

# A rolled item, "item level;stat:value,...". Limits match IsRollValid in CalyxGear.cpp.
GEAR_TEMPLATE_IDS: frozenset[int] = WEAPON_TEMPLATE_IDS | frozenset(ARMOR_TEMPLATE_SLOTS)
MAX_ITEM_LEVEL = 30
MAX_AFFIXES = 3
MAX_AFFIX_STAT = 8
MAX_AFFIX_VALUE = 1000
# Added in version 6: parts cut from machines, carried as a count. Items also gained "pending", a paid retune that waits for its choice.
PART_SCHEMA: dict[str, tuple[str, ...]] = {
    "machine_parts": ("character_id", "part_id", "quantity"),
}
MAX_MACHINE_PARTS = 9999

ROLL_RE = re.compile(r"([1-9][0-9]?);((?:[1-9]:[1-9][0-9]{0,3}(?:,[1-9]:[1-9][0-9]{0,3})*)?)")


class ProfileBackupError(Exception):
    """Base error for Calyx profile backup, verification, and restore failures."""


class PathGuardError(ProfileBackupError):
    """Raised when an input or output path violates safety or non-overwrite guards."""


class DatabaseValidationError(ProfileBackupError):
    """Raised when a SQLite file fails integrity, foreign-key, schema, or content checks."""


@dataclass(frozen=True)
class TableCounts:
    accounts: int
    sessions: int
    characters: int
    weapon_mastery: int
    professions: int
    items: int
    grant_receipts: int
    audit_log: int
    journals: int = 0
    journal_jobs: int = 0
    world_state: int = 0
    town_projects: int = 0
    town_gifts: int = 0
    machine_parts: int = 0


@dataclass(frozen=True)
class ContentSummary:
    equipped_items: int
    inventory_items: int
    guild_vault_items: int
    total_xp: int
    total_shards: int
    total_salvage: int
    max_character_revision: int
    content_sha256: str
    world_relays: int = 0


@dataclass(frozen=True)
class VerificationReport:
    database_path: str
    file_size_bytes: int
    journal_mode: str
    integrity_ok: bool
    foreign_keys_ok: bool
    schema_ok: bool
    contents_ok: bool
    tables_verified: tuple[str, ...]
    counts: TableCounts
    summary: ContentSummary
    elapsed_ms: float
    privacy_notice: str = PRIVACY_NOTICE


@dataclass(frozen=True)
class BackupReport:
    operation: str
    source_path: str
    output_path: str
    source_had_wal_sidecar: bool
    backup_elapsed_ms: float
    verification: VerificationReport


@dataclass(frozen=True)
class RestoreReport:
    operation: str
    backup_path: str
    output_path: str
    restore_elapsed_ms: float
    parity_verified: bool
    source_verification: VerificationReport
    restored_verification: VerificationReport


def _validate_tuning(pages: int, sleep_ms: float, busy_timeout_ms: int) -> None:
    if isinstance(pages, bool) or not isinstance(pages, int) or pages == 0 or pages < -1:
        raise ProfileBackupError("--pages must be -1 (full copy) or an integer >= 1")
    if isinstance(sleep_ms, bool) or not isinstance(sleep_ms, (int, float)) or not math.isfinite(sleep_ms) or sleep_ms < 0:
        raise ProfileBackupError("--sleep-ms must be a finite number >= 0")
    if isinstance(busy_timeout_ms, bool) or not isinstance(busy_timeout_ms, int) or busy_timeout_ms < 0:
        raise ProfileBackupError("--busy-timeout-ms must be an integer >= 0")


def _normalize_raw_path(raw_path: str | os.PathLike[str], label: str) -> Path:
    text = os.fspath(raw_path)
    if not isinstance(text, str) or not text.strip():
        raise PathGuardError(f"{label} path must be an explicit non-empty file path")
    stripped = text.strip()
    lower = stripped.lower()
    if stripped == ":memory:" or lower.startswith("file:") or "\x00" in stripped:
        raise PathGuardError(f"{label} path must be a local filesystem path, not a SQLite URI or :memory:")
    return Path(stripped)


def _is_valid_roll(roll: object, template_id: int) -> bool:
    """Empty for a plain piece. Otherwise exactly what CalyxProfileStore.cpp writes and CalyxGear.cpp accepts."""
    if roll == "":
        return True
    match = ROLL_RE.fullmatch(roll) if isinstance(roll, str) else None
    if not match or template_id not in GEAR_TEMPLATE_IDS or int(match[1]) > MAX_ITEM_LEVEL:
        return False
    pairs = [tuple(map(int, pair.split(":"))) for pair in match[2].split(",")] if match[2] else []
    return (
        len(pairs) <= MAX_AFFIXES
        and len({stat for stat, _ in pairs}) == len(pairs)
        and all(stat <= MAX_AFFIX_STAT and value <= MAX_AFFIX_VALUE for stat, value in pairs)
    )


def _is_valid_pending(pending: object, roll: str, template_id: int) -> bool:
    """The stats a retune offers, written like the ones in a roll. Only a rolled piece can have them."""
    return pending == "" or (isinstance(pending, str) and roll != "" and _is_valid_roll(f"1;{pending}", template_id))


def _sidecar_paths(db_path: Path) -> tuple[Path, ...]:
    base = str(db_path)
    return tuple(Path(base + suffix) for suffix in SIDECAR_SUFFIXES)


def _path_exists_or_symlink(path: Path) -> bool:
    return path.exists() or path.is_symlink()


def _canonical_key(path: Path) -> str:
    return os.path.normcase(os.path.realpath(str(path)))


def _sqlite_file_uri(path: Path, mode: str) -> str:
    return f"{path.resolve().as_uri()}?mode={mode}"


def _validate_input_db_path(raw_path: str | os.PathLike[str], label: str) -> Path:
    path = _normalize_raw_path(raw_path, label)
    lower_name = path.name.lower()
    for suffix in SIDECAR_SUFFIXES:
        if lower_name.endswith(suffix):
            raise PathGuardError(
                f"{label} path must point to the main SQLite database file, not a '{suffix}' sidecar"
            )
    if not path.exists():
        raise PathGuardError(f"{label} database file does not exist: {path}")
    if path.is_dir():
        raise PathGuardError(f"{label} path is a directory, expected a SQLite file: {path}")
    if not path.is_file():
        raise PathGuardError(f"{label} path is not a regular file: {path}")

    resolved = path.resolve()
    try:
        size = resolved.stat().st_size
    except OSError as exc:
        raise PathGuardError(f"Unable to stat {label} database file: {exc}") from exc

    if size < SQLITE_MIN_HEADER_BYTES:
        raise DatabaseValidationError(
            f"{label} file is too small ({size} bytes) to be a valid SQLite 3 database"
        )
    try:
        with resolved.open("rb") as fh:
            header = fh.read(len(SQLITE_MAGIC_HEADER))
    except OSError as exc:
        raise PathGuardError(f"Unable to read {label} database header: {exc}") from exc

    if header != SQLITE_MAGIC_HEADER:
        raise DatabaseValidationError(
            f"{label} file does not have a valid SQLite 3 header (wrong file format)"
        )
    return resolved


def _validate_new_output_path(
    raw_output: str | os.PathLike[str],
    source_resolved: Path,
    label: str = "output",
) -> Path:
    out = _normalize_raw_path(raw_output, label)
    lower_name = out.name.lower()
    for suffix in SIDECAR_SUFFIXES:
        if lower_name.endswith(suffix):
            raise PathGuardError(
                f"{label} path must not end with a SQLite sidecar suffix ('{suffix}')"
            )

    parent = out.parent
    if not parent.exists() or not parent.is_dir():
        raise PathGuardError(
            f"{label} parent directory does not exist or is not a directory: {parent}"
        )

    out_resolved = parent.resolve() / out.name

    # Reject any overlap between input (+ sidecars) and output (+ sidecars).
    source_family = {_canonical_key(source_resolved)} | {
        _canonical_key(p) for p in _sidecar_paths(source_resolved)
    }
    output_family = {_canonical_key(out_resolved)} | {
        _canonical_key(p) for p in _sidecar_paths(out_resolved)
    }
    if source_family & output_family:
        raise PathGuardError(
            f"{label} path must be distinct from the input database and its sidecar files"
        )

    if _path_exists_or_symlink(out_resolved):
        raise PathGuardError(
            f"Refusing to overwrite occupied {label} path: {out_resolved}"
        )
    for sidecar in _sidecar_paths(out_resolved):
        if _path_exists_or_symlink(sidecar):
            raise PathGuardError(
                f"Refusing to write to {label} path with occupied SQLite sidecar: {sidecar}"
            )
    return out_resolved


def _reserve_new_output_file(out_path: Path) -> None:
    """Atomically reserve the destination file with O_CREAT | O_EXCL so overwrites cannot race."""
    flags = os.O_CREAT | os.O_EXCL | os.O_WRONLY
    if hasattr(os, "O_BINARY"):
        flags |= os.O_BINARY
    try:
        fd = os.open(str(out_path), flags, 0o600)
    except FileExistsError as exc:
        raise PathGuardError(f"Refusing to overwrite occupied output path: {out_path}") from exc
    except OSError as exc:
        raise PathGuardError(f"Failed to create new output file {out_path}: {exc}") from exc
    else:
        os.close(fd)

    # Re-check sidecars right after reserving the main path.
    for sidecar in _sidecar_paths(out_path):
        if _path_exists_or_symlink(sidecar):
            try:
                out_path.unlink(missing_ok=True)
            except OSError:
                pass
            raise PathGuardError(
                f"Refusing to use output path with occupied SQLite sidecar: {sidecar}"
            )


def _cleanup_created_output(out_path: Path) -> None:
    """Remove a newly created partial output file and any transient sidecars on failure."""
    for candidate in (out_path, *_sidecar_paths(out_path)):
        try:
            if candidate.exists() or candidate.is_symlink():
                candidate.unlink()
        except OSError:
            pass


def _open_readonly(db_path: Path, busy_timeout_ms: int) -> sqlite3.Connection:
    conn = sqlite3.connect(
        _sqlite_file_uri(db_path, "ro"),
        uri=True,
        timeout=busy_timeout_ms / 1000.0,
        isolation_level=None,
    )
    try:
        conn.execute(f"PRAGMA busy_timeout = {int(busy_timeout_ms)};")
        conn.execute("PRAGMA query_only = ON;")
        conn.execute("PRAGMA foreign_keys = ON;")
    except Exception:
        conn.close()
        raise
    return conn


def _open_new_writable(out_path: Path, busy_timeout_ms: int) -> sqlite3.Connection:
    conn = sqlite3.connect(
        _sqlite_file_uri(out_path, "rw"),
        uri=True,
        timeout=busy_timeout_ms / 1000.0,
        isolation_level=None,
    )
    try:
        conn.execute(f"PRAGMA busy_timeout = {int(busy_timeout_ms)};")
    except Exception:
        conn.close()
        raise
    return conn


def _has_five_track_mastery_ddl(table_sql: str) -> bool:
    return all(f"'{w}'" in table_sql for w in V2_WEAPON_TYPES)


def _schema_version(conn: sqlite3.Connection) -> int:
    uv_row = conn.execute("PRAGMA user_version;").fetchone()
    user_version = int(uv_row[0]) if uv_row and uv_row[0] is not None else 0
    if user_version < 0 or user_version > MAX_SUPPORTED_SCHEMA_VERSION:
        raise DatabaseValidationError(
            f"Unsupported Calyx profile schema version: {user_version}"
        )
    return user_version


def _expected_weapon_types_for_schema(conn: sqlite3.Connection) -> frozenset[str]:
    user_version = _schema_version(conn)
    ddl_row = conn.execute(
        "SELECT sql FROM sqlite_master WHERE type = 'table' AND name = 'weapon_mastery';"
    ).fetchone()
    table_sql = str(ddl_row[0]) if ddl_row and ddl_row[0] is not None else ""
    has_five_tracks = _has_five_track_mastery_ddl(table_sql)

    if user_version >= 2 and not has_five_tracks:
        raise DatabaseValidationError(
            f"Schema version {user_version} is inconsistent with weapon_mastery constraint"
        )
    if user_version >= 2 or has_five_tracks:
        return V2_WEAPON_TYPES
    return V1_WEAPON_TYPES


def _validate_schema(conn: sqlite3.Connection) -> tuple[str, ...]:
    try:
        existing_tables = {
            row[0]
            for row in conn.execute(
                "SELECT name FROM sqlite_master WHERE type = 'table';"
            ).fetchall()
        }
        existing_indexes = {
            row[0]
            for row in conn.execute(
                "SELECT name FROM sqlite_master WHERE type = 'index';"
            ).fetchall()
        }
    except sqlite3.DatabaseError as exc:
        raise DatabaseValidationError(
            f"Failed to read SQLite schema catalog: {exc}"
        ) from exc

    schema = dict(REQUIRED_SCHEMA)
    if _schema_version(conn) >= JOURNAL_SCHEMA_VERSION:
        schema.update(JOURNAL_SCHEMA)
    if _schema_version(conn) >= ROLL_SCHEMA_VERSION:
        schema["items"] = (*schema["items"], "roll")
    if _schema_version(conn) >= TOWN_SCHEMA_VERSION:
        schema.update(TOWN_SCHEMA)
    if _schema_version(conn) >= PART_SCHEMA_VERSION:
        schema["items"] = (*schema["items"], "pending")
        schema.update(PART_SCHEMA)
    table_order = tuple(schema)

    missing_tables = [t for t in table_order if t not in existing_tables]
    if missing_tables:
        raise DatabaseValidationError(
            f"Database is not a valid Calyx profile store; missing required table(s): {', '.join(missing_tables)}"
        )

    for table_name in table_order:
        required_cols = schema[table_name]
        # Table names come strictly from the hardcoded schema constants.
        cols = {
            row[1]
            for row in conn.execute(f'PRAGMA table_info("{table_name}");').fetchall()
        }
        missing_cols = [c for c in required_cols if c not in cols]
        if missing_cols:
            raise DatabaseValidationError(
                f"Calyx table '{table_name}' is missing required column(s): {', '.join(missing_cols)}"
            )

    missing_indexes = [idx for idx in REQUIRED_INDEXES if idx not in existing_indexes]
    if missing_indexes:
        raise DatabaseValidationError(
            f"Calyx profile schema is missing required index(es): {', '.join(missing_indexes)}"
        )

    # Validate schema version consistency with weapon_mastery CHECK constraint.
    _expected_weapon_types_for_schema(conn)

    return table_order


def _validate_integrity_and_foreign_keys(conn: sqlite3.Connection) -> None:
    try:
        ic_rows = conn.execute("PRAGMA integrity_check;").fetchall()
    except sqlite3.DatabaseError as exc:
        raise DatabaseValidationError(f"SQLite integrity_check failed: {exc}") from exc

    if len(ic_rows) != 1 or ic_rows[0][0] != "ok":
        # Avoid echoing raw row payloads; report count and sanitized SQLite status.
        raise DatabaseValidationError(
            f"SQLite integrity_check failed ({len(ic_rows)} issue(s) detected)"
        )

    try:
        fk_rows = conn.execute("PRAGMA foreign_key_check;").fetchall()
    except sqlite3.DatabaseError as exc:
        raise DatabaseValidationError(f"SQLite foreign_key_check failed: {exc}") from exc

    if fk_rows:
        tables = sorted({str(row[0]) for row in fk_rows})
        raise DatabaseValidationError(
            f"SQLite foreign_key_check failed: {len(fk_rows)} violation(s) in table(s): {', '.join(tables)}"
        )


def _is_finite_number(val: Any) -> bool:
    return isinstance(val, (int, float)) and not isinstance(val, bool) and math.isfinite(float(val))


def _update_digest(hasher: "hashlib._Hash", tag: str, row: tuple[Any, ...]) -> None:
    payload = json.dumps([tag, list(row)], separators=(",", ":"), ensure_ascii=True)
    hasher.update(payload.encode("utf-8"))
    hasher.update(b"\n")


def _is_int_between(val: Any, low: int, high: int) -> bool:
    return isinstance(val, int) and not isinstance(val, bool) and low <= val <= high


def _validate_journals(
    conn: sqlite3.Connection,
    hasher: "hashlib._Hash",
    char_index_by_id: dict[str, int],
) -> tuple[int, int, int, int]:
    """Check journals, job runs and world state. Returns their row counts and the world relay mask."""
    max_int32 = 0x7FFFFFFF
    journal_rows = conn.execute(
        "SELECT character_id, pinned, discovered FROM journals ORDER BY character_id ASC;"
    ).fetchall()
    discovered_by_anyone = 0
    pins: dict[str, int] = {}
    for idx, row in enumerate(journal_rows, start=1):
        char_id, pinned, discovered = row
        if not _is_int_between(pinned, 0, max_int32) or not _is_int_between(discovered, 0, MAX_UINT32):
            raise DatabaseValidationError(f"Invalid values on journals row #{idx}")
        discovered_by_anyone |= discovered
        if pinned:
            pins[char_id] = pinned
        _update_digest(hasher, "journals", row)
    if {row[0] for row in journal_rows} != set(char_index_by_id):
        raise DatabaseValidationError("Every character must have exactly one journal")

    job_rows = conn.execute(
        "SELECT character_id, job_id, slot_index, state, run, completions, counts_json "
        "FROM journal_jobs ORDER BY character_id ASC, slot_index ASC, job_id ASC;"
    ).fetchall()
    for idx, row in enumerate(job_rows, start=1):
        char_id, job_id, slot_index, state, run, completions, counts_json = row
        if (
            not _is_int_between(job_id, 1, max_int32)
            or not _is_int_between(slot_index, 0, MAX_JOURNAL_JOBS - 1)
            or not _is_int_between(state, 0, 3)
            or not _is_int_between(run, 0, max_int32)
        ):
            raise DatabaseValidationError(f"Invalid values on journal_jobs row #{idx}")
        # Active (1) and ready (2) runs are still open. Every closed run pays out at most once.
        is_open = state in (1, 2)
        closed_runs = run - 1 if is_open else run
        if not _is_int_between(completions, 1 if state == 3 else 0, closed_runs):
            raise DatabaseValidationError(f"Run and completion mismatch on journal_jobs row #{idx}")
        try:
            goal_counts = json.loads(counts_json) if isinstance(counts_json, str) else None
        except json.JSONDecodeError as exc:
            raise DatabaseValidationError(f"Malformed counts_json on journal_jobs row #{idx}") from exc
        if (
            not isinstance(goal_counts, list)
            or len(goal_counts) > MAX_JOB_GOALS
            or (is_open and not goal_counts)
            or not all(_is_int_between(c, 0, max_int32) for c in goal_counts)
        ):
            raise DatabaseValidationError(f"Invalid counts_json on journal_jobs row #{idx}")
        if is_open and pins.get(char_id) == job_id:
            del pins[char_id]
        _update_digest(hasher, "journal_jobs", row)
    if pins:
        raise DatabaseValidationError("A pinned job is not in progress")

    world_rows = conn.execute("SELECT id, relays, updated_utc FROM world_state ORDER BY id ASC;").fetchall()
    if len(world_rows) != 1 or world_rows[0][0] != 1 or not _is_int_between(world_rows[0][1], 0, MAX_UINT32):
        raise DatabaseValidationError("world_state must hold exactly one valid row")
    relays = world_rows[0][1]
    if discovered_by_anyone & ~relays:
        raise DatabaseValidationError("A discovered relay is missing from world_state")
    _update_digest(hasher, "world_state", world_rows[0])
    return len(journal_rows), len(job_rows), len(world_rows), relays


def _validate_town(conn: sqlite3.Connection, hasher: Any) -> tuple[int, int]:
    """Every project's tally must be exactly the sum of its gifts, or something was lost or paid twice."""
    max_int32 = 2**31 - 1
    project_rows = conn.execute(
        "SELECT project_id, shards, salvage, sunleaf, completed_utc, updated_utc "
        "FROM town_projects ORDER BY project_id ASC;"
    ).fetchall()
    gift_rows = conn.execute(
        "SELECT project_id, character_id, name, shards, salvage, sunleaf, first_utc "
        "FROM town_gifts ORDER BY project_id ASC, character_id ASC;"
    ).fetchall()
    given: dict[int, list[int]] = {}
    for idx, row in enumerate(gift_rows, start=1):
        project_id, character_id, name, *sums, first_utc = row
        if (
            not _is_int_between(project_id, 1, max_int32)
            or not isinstance(character_id, str) or not character_id
            or not isinstance(name, str) or not name
            or not isinstance(first_utc, str) or not first_utc
            or not all(_is_int_between(value, 0, max_int32) for value in sums)
            or not any(sums)
        ):
            raise DatabaseValidationError(f"Invalid values on town_gifts row #{idx}")
        total = given.setdefault(project_id, [0, 0, 0])
        for part, value in enumerate(sums):
            total[part] += value
        _update_digest(hasher, "town_gifts", row)
    for idx, row in enumerate(project_rows, start=1):
        project_id, *sums, completed_utc, updated_utc = row
        if (
            not _is_int_between(project_id, 1, max_int32)
            or not all(_is_int_between(value, 0, max_int32) for value in sums)
            or not isinstance(completed_utc, str)
            or not isinstance(updated_utc, str) or not updated_utc
        ):
            raise DatabaseValidationError(f"Invalid values on town_projects row #{idx}")
        if sums != given.pop(project_id, [0, 0, 0]):
            raise DatabaseValidationError(f"Town project {project_id} does not match the gifts made to it")
        _update_digest(hasher, "town_projects", row)
    if given:
        raise DatabaseValidationError("A town gift has no project")
    return len(project_rows), len(gift_rows)


def _validate_parts(conn: sqlite3.Connection, hasher: Any) -> int:
    rows = conn.execute(
        "SELECT character_id, part_id, quantity FROM machine_parts ORDER BY character_id ASC, part_id ASC;"
    ).fetchall()
    for idx, row in enumerate(rows, start=1):
        if not _is_int_between(row[1], 1, 2**31 - 1) or not _is_int_between(row[2], 0, MAX_MACHINE_PARTS):
            raise DatabaseValidationError(f"Invalid values on machine_parts row #{idx}")
        _update_digest(hasher, "machine_parts", row)
    return len(rows)


def _validate_contents_and_summarize(
    conn: sqlite3.Connection,
) -> tuple[TableCounts, ContentSummary]:
    """Validate Calyx domain invariants and compute privacy-safe counts, totals, and digest.

    IMPORTANT: Never include session digests, account/character names, Discord IDs, avatars,
    grant keys, or audit summaries in any exception message or returned report.
    """
    hasher = hashlib.sha256()
    expected_weapon_types = _expected_weapon_types_for_schema(conn)

    # 1. Accounts
    acct_rows = conn.execute(
        "SELECT id, local_slot, discord_id, display_name, avatar_url, role, "
        "allowlisted, preferences_json, created_utc, updated_utc "
        "FROM accounts ORDER BY id ASC;"
    ).fetchall()
    for idx, row in enumerate(acct_rows, start=1):
        (
            acct_id, local_slot, _discord_id, _display_name, _avatar_url,
            role, allowlisted, prefs_json, created_utc, updated_utc,
        ) = row
        if not isinstance(acct_id, str) or not acct_id:
            raise DatabaseValidationError(f"Invalid empty account id on accounts row #{idx}")
        if not isinstance(local_slot, int) or isinstance(local_slot, bool) or not (1 <= local_slot <= 20):
            raise DatabaseValidationError(f"Invalid local_slot on accounts row #{idx}")
        if role not in VALID_ROLES:
            raise DatabaseValidationError(f"Invalid role on accounts row #{idx}")
        if allowlisted not in (0, 1):
            raise DatabaseValidationError(f"Invalid allowlisted flag on accounts row #{idx}")
        if not isinstance(created_utc, str) or not created_utc or not isinstance(updated_utc, str) or not updated_utc:
            raise DatabaseValidationError(f"Missing timestamps on accounts row #{idx}")
        try:
            prefs = json.loads(prefs_json) if isinstance(prefs_json, str) else None
        except json.JSONDecodeError as exc:
            raise DatabaseValidationError(f"Malformed preferences_json on accounts row #{idx}") from exc
        if not isinstance(prefs, dict):
            raise DatabaseValidationError(f"preferences_json must be a JSON object on accounts row #{idx}")
        _update_digest(hasher, "accounts", row)

    # 2. Sessions (hashed in-memory only; never log or echo any column values)
    session_rows = conn.execute(
        "SELECT token_digest, account_id, issued_at, expires_at, revoked_at "
        "FROM sessions ORDER BY token_digest ASC;"
    ).fetchall()
    for idx, row in enumerate(session_rows, start=1):
        token_digest, account_id, issued_at, expires_at, _revoked_at = row
        if not isinstance(token_digest, str) or len(token_digest) != 64:
            raise DatabaseValidationError(f"Invalid session digest format on sessions row #{idx}")
        if not isinstance(account_id, str) or not account_id:
            raise DatabaseValidationError(f"Invalid account reference on sessions row #{idx}")
        if not isinstance(issued_at, str) or not issued_at or not isinstance(expires_at, str) or not expires_at:
            raise DatabaseValidationError(f"Missing session timestamps on sessions row #{idx}")
        _update_digest(hasher, "sessions", row)

    # 3. Characters
    char_rows = conn.execute(
        "SELECT id, account_id, name, name_key, appearance_version, appearance_json, "
        "level, xp, shards, salvage, revision, hp, stamina, active_weapon, "
        "zone_id, pos_x, pos_y, pos_z, safe_zone, safe_pos_x, safe_pos_y, safe_pos_z, "
        "checkpoint_revision, primary_weapon_uid, secondary_weapon_uid, armor_slots_json, "
        "created_utc, updated_utc "
        "FROM characters ORDER BY id ASC;"
    ).fetchall()

    char_index_by_id: dict[str, int] = {}
    char_equipment_expected: dict[str, tuple[str, str, dict[str, str]]] = {}
    total_xp = 0
    total_shards = 0
    total_salvage = 0
    max_revision = 0

    for idx, row in enumerate(char_rows, start=1):
        (
            char_id, acct_id, name, name_key, appearance_ver, appearance_json,
            level, xp, shards, salvage, revision, hp, stamina, active_weapon,
            zone_id, pos_x, pos_y, pos_z, safe_zone, safe_x, safe_y, safe_z,
            checkpoint_rev, primary_uid, secondary_uid, armor_slots_json,
            created_utc, updated_utc,
        ) = row
        if not isinstance(char_id, str) or not char_id or not isinstance(acct_id, str) or not acct_id:
            raise DatabaseValidationError(f"Invalid character identifier on characters row #{idx}")
        if not isinstance(name, str) or not name or not isinstance(name_key, str) or not name_key:
            raise DatabaseValidationError(f"Empty character name fields on characters row #{idx}")
        if not isinstance(appearance_ver, int) or appearance_ver < 1:
            raise DatabaseValidationError(f"Invalid appearance_version on characters row #{idx}")
        try:
            appearance_obj = json.loads(appearance_json) if isinstance(appearance_json, str) else None
        except json.JSONDecodeError as exc:
            raise DatabaseValidationError(f"Malformed appearance_json on characters row #{idx}") from exc
        if not isinstance(appearance_obj, dict):
            raise DatabaseValidationError(f"appearance_json must be a JSON object on characters row #{idx}")

        if not isinstance(level, int) or not (1 <= level <= 20):
            raise DatabaseValidationError(f"Invalid level on characters row #{idx}")
        if not isinstance(xp, int) or xp < 0:
            raise DatabaseValidationError(f"Invalid xp on characters row #{idx}")
        if not isinstance(shards, int) or shards < 0:
            raise DatabaseValidationError(f"Invalid shards on characters row #{idx}")
        if not isinstance(salvage, int) or salvage < 0:
            raise DatabaseValidationError(f"Invalid salvage on characters row #{idx}")
        if not isinstance(revision, int) or revision < 1:
            raise DatabaseValidationError(f"Invalid revision on characters row #{idx}")
        if not isinstance(hp, int) or hp < 0:
            raise DatabaseValidationError(f"Invalid hp on characters row #{idx}")
        if not _is_finite_number(stamina) or float(stamina) < 0.0:
            raise DatabaseValidationError(f"Invalid stamina on characters row #{idx}")
        if active_weapon not in (0, 1):
            raise DatabaseValidationError(f"Invalid active_weapon on characters row #{idx}")
        if not isinstance(zone_id, str) or not zone_id or not isinstance(safe_zone, str) or not safe_zone:
            raise DatabaseValidationError(f"Missing zone_id/safe_zone on characters row #{idx}")
        for coord in (pos_x, pos_y, pos_z, safe_x, safe_y, safe_z):
            if not _is_finite_number(coord):
                raise DatabaseValidationError(f"Non-finite position coordinate on characters row #{idx}")
        if not isinstance(checkpoint_rev, int) or checkpoint_rev < 0:
            raise DatabaseValidationError(f"Invalid checkpoint_revision on characters row #{idx}")
        if not isinstance(primary_uid, str) or not primary_uid or not isinstance(secondary_uid, str) or not secondary_uid:
            raise DatabaseValidationError(f"Invalid weapon UID fields on characters row #{idx}")
        if primary_uid == secondary_uid:
            raise DatabaseValidationError(f"Duplicate primary/secondary weapon UID on characters row #{idx}")
        if not isinstance(created_utc, str) or not created_utc or not isinstance(updated_utc, str) or not updated_utc:
            raise DatabaseValidationError(f"Missing timestamps on characters row #{idx}")

        try:
            armor_obj = json.loads(armor_slots_json) if isinstance(armor_slots_json, str) else None
        except json.JSONDecodeError as exc:
            raise DatabaseValidationError(f"Malformed armor_slots_json on characters row #{idx}") from exc
        if not isinstance(armor_obj, dict) or set(armor_obj.keys()) != EXPECTED_ARMOR_KEYS:
            raise DatabaseValidationError(
                f"armor_slots_json must contain exact armor slot keys on characters row #{idx}"
            )
        if not all(isinstance(v, str) for v in armor_obj.values()):
            raise DatabaseValidationError(f"armor_slots_json values must be strings on characters row #{idx}")

        char_index_by_id[char_id] = idx
        char_equipment_expected[char_id] = (primary_uid, secondary_uid, armor_obj)
        total_xp += xp
        total_shards += shards
        total_salvage += salvage
        if revision > max_revision:
            max_revision = revision
        _update_digest(hasher, "characters", row)

    # 4. Weapon mastery (supports both v1 spear/bow and v2 five-track schemas strictly)
    mastery_rows = conn.execute(
        "SELECT character_id, weapon_type, level, xp "
        "FROM weapon_mastery ORDER BY character_id ASC, weapon_type ASC;"
    ).fetchall()
    mastery_by_char: dict[str, set[str]] = {cid: set() for cid in char_index_by_id}
    for idx, row in enumerate(mastery_rows, start=1):
        char_id, weapon_type, level, xp = row
        if weapon_type not in expected_weapon_types:
            raise DatabaseValidationError(f"Invalid weapon_type on weapon_mastery row #{idx}")
        if not isinstance(level, int) or not (1 <= level <= 20):
            raise DatabaseValidationError(f"Invalid level on weapon_mastery row #{idx}")
        if not isinstance(xp, int) or xp < 0:
            raise DatabaseValidationError(f"Invalid xp on weapon_mastery row #{idx}")
        if char_id in mastery_by_char:
            mastery_by_char[char_id].add(weapon_type)
        _update_digest(hasher, "weapon_mastery", row)

    expected_label = "/".join(sorted(expected_weapon_types))
    for char_id, char_idx in char_index_by_id.items():
        if mastery_by_char[char_id] != expected_weapon_types:
            raise DatabaseValidationError(
                f"Missing required weapon_mastery rows ({expected_label}) for characters row #{char_idx}"
            )

    # 5. Professions
    prof_rows = conn.execute(
        "SELECT character_id, profession_type, level, xp "
        "FROM professions ORDER BY character_id ASC, profession_type ASC;"
    ).fetchall()
    for idx, row in enumerate(prof_rows, start=1):
        _char_id, prof_type, level, xp = row
        if not isinstance(prof_type, str) or not prof_type:
            raise DatabaseValidationError(f"Empty profession_type on professions row #{idx}")
        if not isinstance(level, int) or not (1 <= level <= 20):
            raise DatabaseValidationError(f"Invalid level on professions row #{idx}")
        if not isinstance(xp, int) or xp < 0:
            raise DatabaseValidationError(f"Invalid xp on professions row #{idx}")
        _update_digest(hasher, "professions", row)

    # 6. Items + equipment snapshot & weapon identity cross-check
    has_rolls = _schema_version(conn) >= ROLL_SCHEMA_VERSION
    has_pending = _schema_version(conn) >= PART_SCHEMA_VERSION
    item_rows = conn.execute(
        "SELECT uid, owner_type, owner_id, template_id, rarity, quantity, "
        "coils_json, equipped_slot, slot_index " + (", roll " if has_rolls else "") + (", pending " if has_pending else "") +
        "FROM items ORDER BY uid ASC;"
    ).fetchall()

    equipped_count = 0
    inventory_count = 0
    guild_vault_count = 0
    rebuilt_by_char: dict[str, dict[int, str]] = {cid: {} for cid in char_index_by_id}
    equipped_weapons_by_char: dict[str, dict[int, int]] = {cid: {} for cid in char_index_by_id}
    sunleaf_by_char: dict[str, int] = {cid: 0 for cid in char_index_by_id}

    for idx, row in enumerate(item_rows, start=1):
        (
            uid, owner_type, owner_id, template_id, rarity, quantity,
            coils_json, equipped_slot, slot_index, *roll,
        ) = row
        if not isinstance(uid, str) or not uid:
            raise DatabaseValidationError(f"Empty item uid on items row #{idx}")
        if owner_type not in VALID_OWNER_TYPES:
            raise DatabaseValidationError(f"Invalid owner_type on items row #{idx}")
        if not isinstance(template_id, int) or isinstance(template_id, bool) or not (1 <= template_id <= MAX_ITEM_TEMPLATE_ID):
            raise DatabaseValidationError(f"Invalid template_id on items row #{idx}")
        if not isinstance(rarity, int) or not (0 <= rarity <= (3 if has_rolls else 2)):
            raise DatabaseValidationError(f"Invalid rarity on items row #{idx}")
        if roll and not _is_valid_roll(roll[0], template_id):
            raise DatabaseValidationError(f"Invalid roll on items row #{idx}")
        if len(roll) > 1 and not _is_valid_pending(roll[1], roll[0], template_id):
            raise DatabaseValidationError(f"Invalid pending on items row #{idx}")
        if not isinstance(quantity, int) or quantity < 1:
            raise DatabaseValidationError(f"Invalid quantity on items row #{idx}")
        if template_id == SUNLEAF_TEMPLATE_ID and owner_id in sunleaf_by_char:
            sunleaf_by_char[owner_id] += quantity
            if sunleaf_by_char[owner_id] > MAX_SUNLEAF:
                raise DatabaseValidationError(f"Too much Sunleaf for characters row #{char_index_by_id[owner_id]}")
        if not isinstance(equipped_slot, int) or not (0 <= equipped_slot <= 7):
            raise DatabaseValidationError(f"Invalid equipped_slot on items row #{idx}")
        if not isinstance(slot_index, int) or slot_index < 0:
            raise DatabaseValidationError(f"Invalid slot_index on items row #{idx}")

        if owner_type == "equipped":
            if equipped_slot <= 0:
                raise DatabaseValidationError(
                    f"Equipped item has equipped_slot=0 on items row #{idx}"
                )
            if equipped_slot in (1, 2):
                if template_id not in WEAPON_TEMPLATE_IDS:
                    raise DatabaseValidationError(
                        f"Non-weapon template_id equipped in weapon slot on items row #{idx}"
                    )
            else:
                if ARMOR_TEMPLATE_SLOTS.get(template_id) != equipped_slot:
                    raise DatabaseValidationError(
                        f"Item template_id does not match armor equipped_slot on items row #{idx}"
                    )
            equipped_count += 1
            if owner_id in rebuilt_by_char:
                if equipped_slot in rebuilt_by_char[owner_id]:
                    raise DatabaseValidationError(
                        f"Duplicate equipped_slot={equipped_slot} for characters row #{char_index_by_id[owner_id]}"
                    )
                rebuilt_by_char[owner_id][equipped_slot] = uid
                if equipped_slot in (1, 2):
                    equipped_weapons_by_char[owner_id][equipped_slot] = template_id
        else:
            if equipped_slot != 0:
                raise DatabaseValidationError(
                    f"Non-equipped item has non-zero equipped_slot on items row #{idx}"
                )
            if owner_type == "inventory":
                inventory_count += 1
            else:
                guild_vault_count += 1

        try:
            coils = json.loads(coils_json) if isinstance(coils_json, str) else None
        except json.JSONDecodeError as exc:
            raise DatabaseValidationError(f"Malformed coils_json on items row #{idx}") from exc
        if not isinstance(coils, list) or not all(
            isinstance(c, int) and not isinstance(c, bool) and c in COIL_TEMPLATE_IDS for c in coils
        ):
            raise DatabaseValidationError(
                f"coils_json must be a JSON list of valid coil template IDs on items row #{idx}"
            )
        _update_digest(hasher, "items", row)

    # Cross-check characters equipment snapshot against normalized items rows (matches CalyxProfileStore.cpp).
    for char_id, char_idx in char_index_by_id.items():
        primary_uid, secondary_uid, armor_obj = char_equipment_expected[char_id]
        equipped_slots = rebuilt_by_char[char_id]
        if equipped_slots.get(1, "") != primary_uid:
            raise DatabaseValidationError(
                f"Equipment consistency mismatch (primary_weapon) on characters row #{char_idx}"
            )
        if equipped_slots.get(2, "") != secondary_uid:
            raise DatabaseValidationError(
                f"Equipment consistency mismatch (secondary_weapon) on characters row #{char_idx}"
            )
        weapon_pair = equipped_weapons_by_char[char_id]
        if 1 not in weapon_pair or 2 not in weapon_pair or weapon_pair[1] == weapon_pair[2]:
            raise DatabaseValidationError(
                f"Equipped primary and secondary weapons must be two distinct weapons on characters row #{char_idx}"
            )
        for slot_num, slot_key in ARMOR_SLOT_KEYS.items():
            if equipped_slots.get(slot_num, "") != armor_obj[slot_key]:
                raise DatabaseValidationError(
                    f"Equipment consistency mismatch (armor:{slot_key}) on characters row #{char_idx}"
                )

    # 7. Grant receipts
    receipt_rows = conn.execute(
        "SELECT character_id, grant_key, action, revision, created_utc "
        "FROM grant_receipts ORDER BY character_id ASC, grant_key ASC;"
    ).fetchall()
    for idx, row in enumerate(receipt_rows, start=1):
        _char_id, grant_key, action, revision, created_utc = row
        if not isinstance(grant_key, str) or not grant_key:
            raise DatabaseValidationError(f"Empty grant_key on grant_receipts row #{idx}")
        if not isinstance(action, str) or not action:
            raise DatabaseValidationError(f"Empty action on grant_receipts row #{idx}")
        if not isinstance(revision, int) or revision < 1:
            raise DatabaseValidationError(f"Invalid revision on grant_receipts row #{idx}")
        if not isinstance(created_utc, str) or not created_utc:
            raise DatabaseValidationError(f"Missing created_utc on grant_receipts row #{idx}")
        _update_digest(hasher, "grant_receipts", row)

    # 8. Audit log
    audit_rows = conn.execute(
        "SELECT id, created_utc, account_id, character_id, action, grant_key, "
        "revision, xp, shards, salvage, item_count, summary "
        "FROM audit_log ORDER BY id ASC;"
    ).fetchall()
    for idx, row in enumerate(audit_rows, start=1):
        (
            row_id, created_utc, account_id, character_id, action, _grant_key,
            revision, xp, shards, salvage, item_count, _summary,
        ) = row
        if not isinstance(row_id, int) or row_id < 1:
            raise DatabaseValidationError(f"Invalid id on audit_log row #{idx}")
        if not isinstance(created_utc, str) or not created_utc:
            raise DatabaseValidationError(f"Missing created_utc on audit_log row #{idx}")
        if not isinstance(account_id, str) or not account_id:
            raise DatabaseValidationError(f"Empty account_id on audit_log row #{idx}")
        if not isinstance(character_id, str) or not character_id:
            raise DatabaseValidationError(f"Empty character_id on audit_log row #{idx}")
        if not isinstance(action, str) or not action:
            raise DatabaseValidationError(f"Empty action on audit_log row #{idx}")
        if not isinstance(revision, int) or revision < 1:
            raise DatabaseValidationError(f"Invalid revision on audit_log row #{idx}")
        if not isinstance(xp, int) or xp < 0:
            raise DatabaseValidationError(f"Invalid xp on audit_log row #{idx}")
        if not isinstance(shards, int) or shards < 0:
            raise DatabaseValidationError(f"Invalid shards on audit_log row #{idx}")
        if not isinstance(salvage, int) or salvage < 0:
            raise DatabaseValidationError(f"Invalid salvage on audit_log row #{idx}")
        if not isinstance(item_count, int) or item_count < 0:
            raise DatabaseValidationError(f"Invalid item_count on audit_log row #{idx}")
        _update_digest(hasher, "audit_log", row)

    # 9. Journals and world state (version 3 and later). Digests of older saves stay unchanged.
    journal_count = job_count = world_count = world_relays = 0
    if _schema_version(conn) >= JOURNAL_SCHEMA_VERSION:
        journal_count, job_count, world_count, world_relays = _validate_journals(
            conn, hasher, char_index_by_id
        )
    town_count = gift_count = 0
    if _schema_version(conn) >= TOWN_SCHEMA_VERSION:
        town_count, gift_count = _validate_town(conn, hasher)
    part_count = _validate_parts(conn, hasher) if has_pending else 0

    counts = TableCounts(
        accounts=len(acct_rows),
        sessions=len(session_rows),
        characters=len(char_rows),
        weapon_mastery=len(mastery_rows),
        professions=len(prof_rows),
        items=len(item_rows),
        grant_receipts=len(receipt_rows),
        audit_log=len(audit_rows),
        journals=journal_count,
        journal_jobs=job_count,
        world_state=world_count,
        town_projects=town_count,
        town_gifts=gift_count,
        machine_parts=part_count,
    )
    summary = ContentSummary(
        equipped_items=equipped_count,
        inventory_items=inventory_count,
        guild_vault_items=guild_vault_count,
        total_xp=total_xp,
        total_shards=total_shards,
        total_salvage=total_salvage,
        max_character_revision=max_revision,
        content_sha256=hasher.hexdigest(),
        world_relays=world_relays,
    )
    return counts, summary


def verify_database(
    database_path: str | os.PathLike[str],
    *,
    busy_timeout_ms: int = DEFAULT_BUSY_TIMEOUT_MS,
) -> VerificationReport:
    """Strictly read-only verification of a Calyx SQLite database or backup."""
    _validate_tuning(DEFAULT_BACKUP_PAGES, DEFAULT_BACKUP_SLEEP_MS, busy_timeout_ms)
    resolved = _validate_input_db_path(database_path, "database")
    t0 = time.perf_counter()

    try:
        with closing(_open_readonly(resolved, busy_timeout_ms)) as conn:
            journal_row = conn.execute("PRAGMA journal_mode;").fetchone()
            journal_mode = str(journal_row[0]).lower() if journal_row else "unknown"
            _validate_integrity_and_foreign_keys(conn)
            tables_verified = _validate_schema(conn)
            counts, summary = _validate_contents_and_summarize(conn)
    except ProfileBackupError:
        raise
    except sqlite3.DatabaseError as exc:
        raise DatabaseValidationError(f"SQLite verification error: {exc}") from exc

    elapsed_ms = round((time.perf_counter() - t0) * 1000.0, 2)
    return VerificationReport(
        database_path=str(resolved),
        file_size_bytes=resolved.stat().st_size,
        journal_mode=journal_mode,
        integrity_ok=True,
        foreign_keys_ok=True,
        schema_ok=True,
        contents_ok=True,
        tables_verified=tables_verified,
        counts=counts,
        summary=summary,
        elapsed_ms=elapsed_ms,
    )


def _perform_sqlite_backup(
    src_path: Path,
    dst_path: Path,
    *,
    pages: int,
    sleep_ms: float,
    busy_timeout_ms: int,
    precheck_schema: bool,
) -> float:
    """Copy src_path into a brand-new dst_path using sqlite3.Connection.backup()."""
    if precheck_schema:
        try:
            with closing(_open_readonly(src_path, busy_timeout_ms)) as probe:
                _validate_schema(probe)
        except ProfileBackupError:
            raise
        except sqlite3.DatabaseError as exc:
            raise DatabaseValidationError(
                f"Source database failed schema pre-check: {exc}"
            ) from exc

    _reserve_new_output_file(dst_path)
    t0 = time.perf_counter()
    try:
        with closing(_open_readonly(src_path, busy_timeout_ms)) as src_conn, \
             closing(_open_new_writable(dst_path, busy_timeout_ms)) as dst_conn:
            src_conn.backup(dst_conn, pages=pages, sleep=sleep_ms / 1000.0)
            # Make the new standalone output file self-contained (DELETE journal mode)
            # so later read-only verification/restore leaves zero -wal/-shm sidecars.
            jm_row = dst_conn.execute("PRAGMA journal_mode = DELETE;").fetchone()
            if not jm_row or str(jm_row[0]).lower() != "delete":
                raise DatabaseValidationError(
                    "Failed to finalize standalone journal_mode=DELETE on destination database"
                )
    except Exception as exc:
        _cleanup_created_output(dst_path)
        if isinstance(exc, ProfileBackupError):
            raise
        if isinstance(exc, sqlite3.DatabaseError):
            raise DatabaseValidationError(f"SQLite backup API failed: {exc}") from exc
        raise ProfileBackupError(f"Backup failed: {exc}") from exc

    # Ensure no sidecars lingered next to the brand-new standalone output file.
    for sidecar in _sidecar_paths(dst_path):
        if _path_exists_or_symlink(sidecar):
            _cleanup_created_output(dst_path)
            raise DatabaseValidationError(
                f"Unexpected SQLite sidecar remained on destination database: {sidecar.name}"
            )

    return round((time.perf_counter() - t0) * 1000.0, 2)


def backup_database(
    source_path: str | os.PathLike[str],
    output_path: str | os.PathLike[str],
    *,
    pages: int = DEFAULT_BACKUP_PAGES,
    sleep_ms: float = DEFAULT_BACKUP_SLEEP_MS,
    busy_timeout_ms: int = DEFAULT_BUSY_TIMEOUT_MS,
) -> BackupReport:
    """Create and verify a consistent point-in-time backup of a live or closed Calyx WAL DB."""
    _validate_tuning(pages, sleep_ms, busy_timeout_ms)
    src_resolved = _validate_input_db_path(source_path, "source")
    out_resolved = _validate_new_output_path(output_path, src_resolved, "output")
    source_had_wal = Path(str(src_resolved) + "-wal").is_file()

    backup_elapsed_ms = _perform_sqlite_backup(
        src_resolved,
        out_resolved,
        pages=pages,
        sleep_ms=sleep_ms,
        busy_timeout_ms=busy_timeout_ms,
        precheck_schema=True,
    )

    try:
        verification = verify_database(out_resolved, busy_timeout_ms=busy_timeout_ms)
    except Exception:
        _cleanup_created_output(out_resolved)
        raise

    return BackupReport(
        operation="backup",
        source_path=str(src_resolved),
        output_path=str(out_resolved),
        source_had_wal_sidecar=source_had_wal,
        backup_elapsed_ms=backup_elapsed_ms,
        verification=verification,
    )


def restore_database(
    backup_path: str | os.PathLike[str],
    output_path: str | os.PathLike[str],
    *,
    pages: int = DEFAULT_BACKUP_PAGES,
    sleep_ms: float = DEFAULT_BACKUP_SLEEP_MS,
    busy_timeout_ms: int = DEFAULT_BUSY_TIMEOUT_MS,
) -> RestoreReport:
    """Rehearse restoring a verified Calyx backup into ANOTHER brand-new SQLite database."""
    _validate_tuning(pages, sleep_ms, busy_timeout_ms)
    bak_resolved = _validate_input_db_path(backup_path, "backup")
    out_resolved = _validate_new_output_path(output_path, bak_resolved, "output")

    # Verify the backup completely BEFORE creating any destination file.
    source_verification = verify_database(bak_resolved, busy_timeout_ms=busy_timeout_ms)

    restore_elapsed_ms = _perform_sqlite_backup(
        bak_resolved,
        out_resolved,
        pages=pages,
        sleep_ms=sleep_ms,
        busy_timeout_ms=busy_timeout_ms,
        precheck_schema=False,  # Already fully verified above.
    )

    try:
        restored_verification = verify_database(
            out_resolved, busy_timeout_ms=busy_timeout_ms
        )
        if (
            restored_verification.counts != source_verification.counts
            or restored_verification.summary != source_verification.summary
            or restored_verification.tables_verified != source_verification.tables_verified
        ):
            raise DatabaseValidationError(
                "Restore parity check failed: restored database counts or content digest differ from backup"
            )
    except Exception:
        _cleanup_created_output(out_resolved)
        raise

    return RestoreReport(
        operation="restore",
        backup_path=str(bak_resolved),
        output_path=str(out_resolved),
        restore_elapsed_ms=restore_elapsed_ms,
        parity_verified=True,
        source_verification=source_verification,
        restored_verification=restored_verification,
    )


def _format_counts_line(counts: TableCounts) -> str:
    return (
        f"accounts={counts.accounts}, characters={counts.characters}, "
        f"weapon_mastery={counts.weapon_mastery}, professions={counts.professions}, "
        f"items={counts.items}, grant_receipts={counts.grant_receipts}, "
        f"audit_log={counts.audit_log}, sessions={counts.sessions}, "
        f"journals={counts.journals}, journal_jobs={counts.journal_jobs}, "
        f"town_projects={counts.town_projects}, town_gifts={counts.town_gifts}, "
        f"machine_parts={counts.machine_parts}"
    )


def _format_totals_line(summary: ContentSummary) -> str:
    return (
        f"equipped_items={summary.equipped_items}, inventory_items={summary.inventory_items}, "
        f"guild_vault_items={summary.guild_vault_items}, xp={summary.total_xp}, "
        f"shards={summary.total_shards}, salvage={summary.total_salvage}, "
        f"max_revision={summary.max_character_revision}"
    )


def format_report_text(report: VerificationReport | BackupReport | RestoreReport) -> str:
    if isinstance(report, VerificationReport):
        lines = [
            "Calyx Profile Verify: OK",
            f"  Database:     {report.database_path} ({report.file_size_bytes} bytes, journal_mode={report.journal_mode})",
            f"  Timing:       verify={report.elapsed_ms:.2f} ms",
            f"  Checks:       integrity=ok, foreign_keys=ok, schema=ok ({len(report.tables_verified)} tables), contents=ok",
            f"  Counts:       {_format_counts_line(report.counts)}",
            f"  Totals:       {_format_totals_line(report.summary)}",
            f"  Digest:       sha256={report.summary.content_sha256}",
            f"  Privacy:      {report.privacy_notice}",
        ]
        return "\n".join(lines)

    if isinstance(report, BackupReport):
        v = report.verification
        wal_label = "yes" if report.source_had_wal_sidecar else "no"
        lines = [
            "Calyx Profile Backup: OK",
            f"  Source:       {report.source_path} (WAL sidecar present: {wal_label})",
            f"  Output:       {report.output_path} ({v.file_size_bytes} bytes, journal_mode={v.journal_mode})",
            f"  Timing:       backup={report.backup_elapsed_ms:.2f} ms, verify={v.elapsed_ms:.2f} ms",
            f"  Checks:       integrity=ok, foreign_keys=ok, schema=ok ({len(v.tables_verified)} tables), contents=ok",
            f"  Counts:       {_format_counts_line(v.counts)}",
            f"  Totals:       {_format_totals_line(v.summary)}",
            f"  Digest:       sha256={v.summary.content_sha256}",
            f"  Privacy:      {v.privacy_notice}",
        ]
        return "\n".join(lines)

    v = report.restored_verification
    sv = report.source_verification
    lines = [
        "Calyx Profile Restore Rehearsal: OK",
        f"  Backup:       {report.backup_path}",
        f"  Restored To:  {report.output_path} ({v.file_size_bytes} bytes, journal_mode={v.journal_mode})",
        f"  Timing:       restore={report.restore_elapsed_ms:.2f} ms, verify_source={sv.elapsed_ms:.2f} ms, verify_restored={v.elapsed_ms:.2f} ms",
        f"  Checks:       integrity=ok, foreign_keys=ok, schema=ok ({len(v.tables_verified)} tables), contents=ok, parity=ok",
        f"  Counts:       {_format_counts_line(v.counts)}",
        f"  Totals:       {_format_totals_line(v.summary)}",
        f"  Digest:       sha256={v.summary.content_sha256}",
        f"  Privacy:      {v.privacy_notice}",
    ]
    return "\n".join(lines)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="profile_backup.py",
        description=(
            "Offline SQLite backup, verification, and restore-rehearsal utility for "
            "Calyx profile databases (desktop only). Uses sqlite3.Connection.backup() "
            "with strict non-overwrite guards and privacy-safe reporting."
        ),
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_backup = sub.add_parser(
        "backup",
        help="Make a consistent point-in-time backup from a live (WAL) or closed Calyx SQLite database.",
    )
    p_backup.add_argument(
        "--source",
        required=True,
        help="Explicit path to existing source Calyx SQLite database file (main .sqlite file).",
    )
    p_backup.add_argument(
        "--output",
        required=True,
        help="Explicit path to brand-new backup SQLite file (must not exist; no -wal/-shm/-journal).",
    )
    p_backup.add_argument(
        "--pages",
        type=int,
        default=DEFAULT_BACKUP_PAGES,
        help=f"Pages copied per SQLite backup step (-1 for all at once; default {DEFAULT_BACKUP_PAGES}).",
    )
    p_backup.add_argument(
        "--sleep-ms",
        type=float,
        default=DEFAULT_BACKUP_SLEEP_MS,
        help=f"Milliseconds to pause between stepped backup chunks (default {DEFAULT_BACKUP_SLEEP_MS}).",
    )
    p_backup.add_argument(
        "--busy-timeout-ms",
        type=int,
        default=DEFAULT_BUSY_TIMEOUT_MS,
        help=f"SQLite busy timeout in milliseconds (default {DEFAULT_BUSY_TIMEOUT_MS}).",
    )
    p_backup.add_argument(
        "--json",
        action="store_true",
        help="Emit structured JSON report (excludes session identifiers and names).",
    )

    p_restore = sub.add_parser(
        "restore",
        help="Rehearse restoring a verified backup into ANOTHER brand-new SQLite database.",
    )
    p_restore.add_argument(
        "--backup",
        required=True,
        help="Explicit path to existing Calyx SQLite backup file.",
    )
    p_restore.add_argument(
        "--output",
        required=True,
        help="Explicit path to brand-new destination SQLite file (must not exist; no -wal/-shm/-journal).",
    )
    p_restore.add_argument(
        "--pages",
        type=int,
        default=DEFAULT_BACKUP_PAGES,
        help=f"Pages copied per SQLite backup step (-1 for all at once; default {DEFAULT_BACKUP_PAGES}).",
    )
    p_restore.add_argument(
        "--sleep-ms",
        type=float,
        default=DEFAULT_BACKUP_SLEEP_MS,
        help=f"Milliseconds to pause between stepped backup chunks (default {DEFAULT_BACKUP_SLEEP_MS}).",
    )
    p_restore.add_argument(
        "--busy-timeout-ms",
        type=int,
        default=DEFAULT_BUSY_TIMEOUT_MS,
        help=f"SQLite busy timeout in milliseconds (default {DEFAULT_BUSY_TIMEOUT_MS}).",
    )
    p_restore.add_argument(
        "--json",
        action="store_true",
        help="Emit structured JSON report (excludes session identifiers and names).",
    )

    p_verify = sub.add_parser(
        "verify",
        help="Verify a Calyx SQLite database or backup read-only.",
    )
    p_verify.add_argument(
        "--database",
        required=True,
        help="Explicit path to existing Calyx SQLite database or backup file.",
    )
    p_verify.add_argument(
        "--busy-timeout-ms",
        type=int,
        default=DEFAULT_BUSY_TIMEOUT_MS,
        help=f"SQLite busy timeout in milliseconds (default {DEFAULT_BUSY_TIMEOUT_MS}).",
    )
    p_verify.add_argument(
        "--json",
        action="store_true",
        help="Emit structured JSON report (excludes session identifiers and names).",
    )

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        if args.command == "backup":
            report: VerificationReport | BackupReport | RestoreReport = backup_database(
                args.source,
                args.output,
                pages=args.pages,
                sleep_ms=args.sleep_ms,
                busy_timeout_ms=args.busy_timeout_ms,
            )
        elif args.command == "restore":
            report = restore_database(
                args.backup,
                args.output,
                pages=args.pages,
                sleep_ms=args.sleep_ms,
                busy_timeout_ms=args.busy_timeout_ms,
            )
        elif args.command == "verify":
            report = verify_database(
                args.database,
                busy_timeout_ms=args.busy_timeout_ms,
            )
        else:
            raise ProfileBackupError(f"Unknown command: {args.command}")
    except ProfileBackupError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1

    if args.json:
        print(json.dumps(asdict(report), indent=2, sort_keys=True))
    else:
        print(format_report_text(report))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
