"""Strict offline verifier for the 20-player persistent-profile Foundry Alpha Bellow-Bull run.

Executes all 14 live combat/network/salvage/replication checks from check_twenty_bull.py with zero
relaxation, then verifies:
1. Per-seat persistent profile onboarding (ServerOpen -> ServerCreate/ServerEnter -> Playing) and
   FoundryRingSpawnTransform staging before GoTime.
2. Owner-replicated FCalProgress (XP, level, BowXP/mastery, SpearXP, optional Maul/Pulse/Mender XP,
   Shards, Salvage, Revision, BullGauntlets, FocusCoil) and wire-level COND_OwnerOnly privacy
   (zero private leak to other 19).
3. Async award acceptance -> post-commit game-thread callback ordering, sequence, and monotonic
   server wall-clock latency (includes worker queue, SQLite commit, and game-thread scheduling;
   explicitly distinguishes post-completion claim from pre-commit acceptance).
4. Offline SQLite database validation using SQLite's Backup API from a read-only URI into an
   in-memory query_only connection with bounded queries, strictly confined to the isolated
   Calyx/Saved/ProfileTests/<uniqueAlnum>/Reach.sqlite path (never production saves), enforcing
   Part 8 schema v2 (user_version=2, five weapon_mastery tracks, required indexes, canonical
   primary/secondary weapon UID parity, and zero unselected Part 8 weapon items on fresh Seekers).

Zero external dependencies (Python stdlib only).
"""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import re
import sqlite3
import sys

import check_twenty_bull as bull_checker

# Authoritative CalyxGear constants (mirrored from CalyxGear.cpp / CalyxProfileTypes.h).
LEVEL_XP_TABLE = (
    0, 550, 1650, 3425, 6050,
    9650, 14375, 20375, 27350, 35850,
    45525, 56975, 69775, 84000, 100375,
    118350, 138725, 161625, 187225, 216500,
)
BULL_LEVEL = 6  # BellowBullRules::BossLevel
BULL_KILLS = 8  # CalyxExperience::BullKills
MASTERY_XP_TABLE = (
    0, 120, 325, 645, 1110,
    1750, 2595, 3675, 5020, 6660,
    8625, 10945, 13650, 16770, 20335,
    24375, 28920, 34000, 39645, 45885,
)

# ECalItem stable IDs (CalyxProfileTypes.h)
ITEM_ARC_SPEAR = 1
ITEM_HUNTER_BOW = 2
ITEM_REED_CROWN = 3
ITEM_WEAVER_COAT = 5
ITEM_COPPER_GUARDS = 7
ITEM_BULL_GAUNTLETS = 8
ITEM_REED_GAITERS = 9
ITEM_REED_CHARM = 11
ITEM_FOCUS_COIL = 13
ITEM_HEALING_SALVE = 17
ITEM_SHOCK_MAUL = 18
ITEM_PULSE_STAFF = 19
ITEM_MENDER_STAFF = 20
UNSELECTED_PART8_WEAPONS = frozenset({ITEM_SHOCK_MAUL, ITEM_PULSE_STAFF, ITEM_MENDER_STAFF})

# ECalSlot stable IDs (CalyxProfileTypes.h: Primary=1, Secondary=2, numeric disk values unchanged)
SLOT_NONE = 0
SLOT_PRIMARY = 1
SLOT_SECONDARY = 2
SLOT_SPEAR = SLOT_PRIMARY
SLOT_BOW = SLOT_SECONDARY
SLOT_CHEST = 4
SLOT_LEGS = 6

# Schema v2 / five-track mastery constants (CalyxProfileStore.cpp)
SCHEMA_VERSION_V2 = 2
SCHEMA_VERSION_V3 = 3
SCHEMA_VERSION_V4 = 4
SCHEMA_VERSION_V5 = 5
SCHEMA_VERSION_V6 = 6
SCHEMA_VERSION_V7 = 7
V1_WEAPON_TRACKS = ("spear", "bow")
V2_WEAPON_TRACKS = ("spear", "bow", "maul", "pulse", "mender")
REQUIRED_INDEXES = (
    "idx_sessions_active_account",
    "idx_items_owner",
    "idx_items_equipped_slot",
)

# Starter + first-kill Alpha Bellow-Bull expected inventory per fresh Lv 1 Seeker
EXPECTED_EQUIPPED_ITEMS = {
    (ITEM_ARC_SPEAR, SLOT_PRIMARY, 1),
    (ITEM_HUNTER_BOW, SLOT_SECONDARY, 1),
    (ITEM_WEAVER_COAT, SLOT_CHEST, 1),
    (ITEM_REED_GAITERS, SLOT_LEGS, 1),
}
EXPECTED_BAG_ITEMS = {
    (ITEM_REED_CROWN, 0, 1),       # Common
    (ITEM_COPPER_GUARDS, 0, 1),    # Common
    (ITEM_REED_CHARM, 0, 1),       # Common
    (ITEM_HEALING_SALVE, 0, 3),    # Common x3
    (ITEM_BULL_GAUNTLETS, 2, 1),   # Rare Bull armor reward
    (ITEM_FOCUS_COIL, 2, 1),       # Rare Bull coil reward
}

SEAT_HERO_NAMES = (
    "Alden Vale", "Bram Reed", "Cora Flint", "Dax Hollow", "Elin Crest",
    "Fenn Brook", "Gale Thorn", "Hana Ridge", "Ivor Ash", "Juno Lark",
    "Kael Moss", "Lira Stone", "Milo Glen", "Nora Drift", "Orin Cliff",
    "Pia Marsh", "Quin Heath", "Rhea Dell", "Soren Crag", "Tala Spire",
)

# Bounded offline SQLite safety limits
MAX_DB_FILE_BYTES = 64 * 1024 * 1024
MAX_BACKUP_PAGES = 16384
MAX_QUERY_ROWS = 1000
VALID_TEST_ID_RE = re.compile(r"^[A-Za-z0-9]{4,40}$")
HEX32_RE = re.compile(r"^[0-9a-fA-F]{32}$")
FOUNDRY_RING_RADIUS_CM = 1650.0


def gear_level(xp: int) -> int:
    lvl = 1
    for idx, req in enumerate(LEVEL_XP_TABLE, start=1):
        if xp >= req:
            lvl = idx
    return lvl


def gear_mastery(weapon_xp: int) -> int:
    lvl = 1
    for idx, req in enumerate(MASTERY_XP_TABLE, start=1):
        if weapon_xp >= req:
            lvl = idx
    return lvl


ROLLED_DROPS = 2  # RollDropKind and RollDropQuality run twice for a boss.
MAX_ITEM_LEVEL = 30
ROLL_RE = re.compile(r"^([1-9]\d?);((?:[1-8]:[1-9]\d*)(?:,[1-8]:[1-9]\d*)*)?$")


def roll_error(roll: str, rarity: int) -> str:
    """Why a rolled piece could not have come from CalyxGear::Roll, or an empty string."""
    match = ROLL_RE.fullmatch(roll or "")
    if not match:
        return f"bad_roll={roll!r}"
    if int(match.group(1)) > MAX_ITEM_LEVEL:
        return f"item_level={match.group(1)}"
    stats = [part.split(":")[0] for part in (match.group(2) or "").split(",") if part]
    if len(stats) != rarity or len(set(stats)) != len(stats):
        return f"rarity={rarity},bonus_stats={stats}"
    return ""


def expected_bull_rewards(broken_mask: int, rolled: bool = False, before_v7: bool = False) -> dict[str, int]:
    """Mirrors CalyxGear::Award for kind='bellow_bull' on a fresh Lv 1 bow Seeker, and what CalyxExperience pays for the kill.

    The kill is saved first and the wreck after it. Nobody here is in a party, and the Bull is two or more levels above them.
    Before version 7 the wreck paid the experience too, in one save.

    With rolled loot the dice add up to a third more shards and two random pieces. Everything else is the same.
    """
    parts = int(broken_mask) & 0x03
    broken = (1 if (parts & 0x01) else 0) + (1 if (parts & 0x02) else 0)
    salvage = 1 + broken
    xp = 260 + broken * 30 if before_v7 else round((40 + 10 * BULL_LEVEL) * BULL_KILLS * 1.2)
    bow_xp = 180 + broken * 20
    shards = 65 + broken * 10
    return {
        "parts": parts,
        "broken_parts": broken,
        "salvage": salvage,
        "xp": xp,
        "level": gear_level(xp),
        "bow_xp": bow_xp,
        "bow_mastery": gear_mastery(bow_xp),
        "spear_xp": 0,
        "spear_mastery": 1,
        "maul_xp": 0,
        "maul_mastery": 1,
        "pulse_xp": 0,
        "pulse_mastery": 1,
        "mender_xp": 0,
        "mender_mastery": 1,
        "shards": shards,
        "shards_max": shards + (shards // 3 if rolled else 0),
        "revision": 2 if before_v7 else 3,
        "saves": 2 if before_v7 else 3,  # create, the kill, the wreck
        "starter_items": 8,
        "final_items": 10 + (ROLLED_DROPS if rolled else 0),
        "final_bag_count": 6 + (ROLLED_DROPS if rolled else 0),
    }


def _has_five_track_mastery_ddl(table_sql: str) -> bool:
    return all(f"'{w}'" in table_sql for w in V2_WEAPON_TRACKS)


def default_profile_tests_root() -> Path:
    for parent in Path(__file__).resolve().parents:
        cand = parent / "Calyx" / "Saved" / "ProfileTests"
        if (parent / "Calyx" / "Calyx.uproject").is_file():
            return cand
    return Path(__file__).resolve().parents[1] / "Calyx" / "Saved" / "ProfileTests"


def resolve_isolated_db_path(
    run_dir: Path,
    profile_test_id: str | None = None,
    db_path: Path | None = None,
    profile_tests_root: Path | None = None,
) -> tuple[Path | None, str | None, str | None]:
    """Resolves and validates that the DB lives strictly inside ProfileTests/<alnum>/Reach.sqlite."""
    run_meta = {}
    run_json = run_dir / "run.json"
    if run_json.is_file():
        try:
            run_meta = json.loads(run_json.read_text(encoding="utf-8", errors="replace"))
        except json.JSONDecodeError:
            run_meta = {}

    tid = profile_test_id or run_meta.get("profileTestId")
    tests_root = (profile_tests_root or default_profile_tests_root()).resolve()

    if db_path is not None:
        resolved = db_path.resolve()
        if tid is None and resolved.name == "Reach.sqlite":
            tid = resolved.parent.name
    elif tid:
        resolved = (tests_root / tid / "Reach.sqlite").resolve()
    elif isinstance(run_meta.get("profileDbPath"), str):
        resolved = Path(run_meta["profileDbPath"]).resolve()
        if tid is None and resolved.name == "Reach.sqlite":
            tid = resolved.parent.name
    else:
        return None, None, "missing profileTestId / profileDbPath"

    if not isinstance(tid, str) or not VALID_TEST_ID_RE.fullmatch(tid):
        return None, tid, f"invalid profileTestId {tid!r} (must match 4..40 ASCII alphanumeric)"

    expected_dir = (tests_root / tid).resolve()
    expected_file = (expected_dir / "Reach.sqlite").resolve()
    if not expected_dir.is_relative_to(tests_root) or expected_dir == tests_root:
        return None, tid, f"DB dir escapes ProfileTests root: {expected_dir}"
    if resolved != expected_file:
        return None, tid, f"refusing DB outside isolated ProfileTests/<id>/Reach.sqlite: {resolved} != {expected_file}"

    return resolved, tid, None


def backup_sqlite_readonly(db_path: Path) -> tuple[sqlite3.Connection | None, dict, str | None]:
    """Copies db_path via SQLite's Backup API from a read-only URI into an in-memory query_only DB."""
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
        return None, meta, f"SQLite size out of bounds ({size} bytes, limit {MAX_DB_FILE_BYTES})"

    wal_path = Path(str(db_path) + "-wal")
    meta["walBytes"] = wal_path.stat().st_size if wal_path.is_file() else 0

    src_uri = f"{db_path.resolve().as_uri()}?mode=ro"
    src_conn: sqlite3.Connection | None = None
    mem_conn: sqlite3.Connection | None = None
    try:
        src_conn = sqlite3.connect(src_uri, uri=True, timeout=2.0)
        mem_conn = sqlite3.connect(":memory:")
        page_steps = {"total": 0, "copied": 0, "over_limit": False}

        def on_progress(_status: int, remaining: int, total: int) -> None:
            page_steps["total"] = total
            page_steps["copied"] = max(0, total - remaining)
            if total > MAX_BACKUP_PAGES:
                page_steps["over_limit"] = True
                raise RuntimeError(f"SQLite page count {total} exceeds bounded limit {MAX_BACKUP_PAGES}")

        src_conn.backup(mem_conn, pages=128, progress=on_progress)
        meta["backupTotalPages"] = page_steps["total"]
        meta["backupPagesCopied"] = page_steps["copied"]
        mem_conn.execute("PRAGMA query_only = ON;")
        return mem_conn, meta, None
    except Exception as exc:
        if mem_conn is not None:
            mem_conn.close()
        return None, meta, f"SQLite read-only backup failed: {exc}"
    finally:
        if src_conn is not None:
            src_conn.close()


def verify_saved_bull_run(
    run_dir: Path,
    players: int = 20,
    expected_lag: int | None = None,
    expected_loss: int | None = None,
    profile_test_id: str | None = None,
    db_path: Path | None = None,
    profile_tests_root: Path | None = None,
    strict_sockets: bool = True,
    strict_logs: bool = False,
    allow_legacy_v1: bool = False,
    rolled_loot: bool = False,
) -> dict:
    # 1. Run all 14 existing combat/network/salvage/replication checks with zero relaxation.
    base = bull_checker.verify_run(
        run_dir,
        players=players,
        expected_lag=expected_lag,
        expected_loss=expected_loss,
        strict_sockets=strict_sockets,
        strict_logs=strict_logs,
    )
    checks: list[dict] = list(base["checks"])
    metrics: dict = dict(base["metrics"])

    def record(name: str, ok: bool, detail: str) -> None:
        checks.append({"name": name, "ok": bool(ok), "detail": detail})

    want_seats = bull_checker.expected_seats(players)
    want_names_by_seat = {want_seats[i]: SEAT_HERO_NAMES[i] for i in range(players)}

    server_raw = bull_checker.load_jsonl(run_dir / "server.jsonl")
    kill_events = [
        e for e in server_raw["lines"]
        if e.get("ev") == "kill" and e.get("kind") == "bellow_bull"
    ]
    first_kill = kill_events[0] if kill_events else None
    kill_broken = first_kill.get("broken", 0) if first_kill else 0
    rewards = expected_bull_rewards(kill_broken, rolled_loot, before_v7=allow_legacy_v1)
    metrics["expected_profile_rewards"] = rewards

    client_logs = {}
    for idx in range(1, players + 1):
        client_logs[idx] = bull_checker.load_jsonl(run_dir / f"client{idx}.jsonl")

    # 2. Per-seat profile onboarding (ServerOpen -> ServerCreate/Enter -> Playing) + Foundry staging before GoTime
    ready_by_seat: dict[str, dict] = {}
    ready_errors: list[str] = []
    for idx in range(1, players + 1):
        evs = [e for e in client_logs[idx]["lines"] if e.get("ev") == "profile_ready"]
        if not evs:
            ready_errors.append(f"client{idx}:missing_profile_ready")
            continue
        ev = evs[-1]
        seat = ev.get("me")
        if seat not in want_names_by_seat:
            ready_errors.append(f"client{idx}:bad_seat={seat}")
            continue
        want_slot = ord(seat) - ord("A") + 1
        want_name = want_names_by_seat[seat]
        if (
            ev.get("slot") != want_slot
            or ev.get("name") != want_name
            or ev.get("rev") != 1
            or ev.get("xp") != 0
            or ev.get("bowXp") != 0
            or ev.get("spearXp") != 0
            or ev.get("maulXp") != 0
            or ev.get("pulseXp") != 0
            or ev.get("menderXp") != 0
            or ev.get("shards") != 0
            or ev.get("salvage") != 0
            or ev.get("items") != rewards["starter_items"]
            or (isinstance(ev.get("t"), (int, float)) and ev["t"] > 0.05)
        ):
            ready_errors.append(
                f"{seat}(slot={ev.get('slot')}/{want_slot},name={ev.get('name')!r},rev={ev.get('rev')},"
                f"xp={ev.get('xp')},salvage={ev.get('salvage')},items={ev.get('items')},t={ev.get('t')})"
            )
        ready_by_seat[seat] = ev

    staged_events = [e for e in server_raw["lines"] if e.get("ev") == "profile_staged"]
    staged_by_seat: dict[str, dict] = {}
    staging_errors: list[str] = []
    for ev in staged_events:
        seat = ev.get("who")
        if seat not in want_names_by_seat:
            staging_errors.append(f"unknown_staged={seat}")
            continue
        staged_by_seat[seat] = ev
        pos = ev.get("p")
        if not isinstance(pos, list) or len(pos) < 2:
            staging_errors.append(f"{seat}:bad_pos")
            continue
        ring_r = bull_checker.dist2d(pos, bull_checker.ARENA_CENTER)
        if abs(ring_r - FOUNDRY_RING_RADIUS_CM) > 30.0 or bull_checker.is_in_arrival_alcove(pos):
            staging_errors.append(f"{seat}:ringR={bull_checker.rnd(ring_r, 1)}")
        if isinstance(ev.get("t"), (int, float)) and ev["t"] > 0.05:
            staging_errors.append(f"{seat}:staged_after_go(t={ev.get('t')})")
    missing_ready = [s for s in want_seats if s not in ready_by_seat]
    missing_staged = [s for s in want_seats if s not in staged_by_seat]
    if missing_ready:
        ready_errors.append(f"missing_ready={missing_ready[:5]}")
    if missing_staged:
        staging_errors.append(f"missing_staged={missing_staged[:5]}")

    metrics["profile_onboarding"] = {
        "ready_seats": len(ready_by_seat),
        "staged_seats": len(staged_by_seat),
        "ready_errors": ready_errors,
        "staging_errors": staging_errors,
    }
    record(
        "profile_onboarding_and_staging",
        not ready_errors and not staging_errors and len(ready_by_seat) == players and len(staged_by_seat) == players,
        "; ".join((ready_errors + staging_errors)[:5])
        if (ready_errors or staging_errors)
        else f"all {players} profiles created (rev=1, 0 loot/xp fixtures) -> Playing -> staged in Foundry ring before GoTime",
    )

    # 3. Owner-replicated progress & COND_OwnerOnly wire privacy across all N clients
    prog_by_seat: dict[str, dict] = {}
    prog_errors: list[str] = []
    total_private_leaks = 0
    for idx in range(1, players + 1):
        evs = [e for e in client_logs[idx]["lines"] if e.get("ev") == "profile_progress"]
        if not evs:
            prog_errors.append(f"client{idx}:missing_profile_progress")
            continue
        ev = evs[-1]
        seat = ev.get("me")
        if seat not in want_names_by_seat:
            prog_errors.append(f"client{idx}:bad_seat={seat}")
            continue
        prog_by_seat[seat] = ev
        want_slot = ord(seat) - ord("A") + 1
        want_name = want_names_by_seat[seat]
        leaks = ev.get("remotePrivateLeak")
        if isinstance(leaks, int):
            total_private_leaks += leaks
        ok_row = (
            ev.get("step") == "Playing"
            and ev.get("busy") == 0
            and ev.get("slot") == want_slot
            and ev.get("name") == want_name
            and ev.get("rev") == rewards["revision"]
            and ev.get("xp") == rewards["xp"]
            and ev.get("level") == rewards["level"]
            and ev.get("bowXp") == rewards["bow_xp"]
            and ev.get("bowMastery") == rewards["bow_mastery"]
            and ev.get("spearXp") == rewards["spear_xp"]
            and ev.get("spearMastery") == rewards["spear_mastery"]
            and ev.get("maulXp") == rewards["maul_xp"]
            and ev.get("maulMastery") == rewards["maul_mastery"]
            and ev.get("pulseXp") == rewards["pulse_xp"]
            and ev.get("pulseMastery") == rewards["pulse_mastery"]
            and ev.get("menderXp") == rewards["mender_xp"]
            and ev.get("menderMastery") == rewards["mender_mastery"]
            and rewards["shards"] <= (ev.get("shards") or 0) <= rewards["shards_max"]
            and ev.get("salvage") == rewards["salvage"]
            and ev.get("itemCount") == rewards["final_items"]
            and ev.get("bagCount") == rewards["final_bag_count"]
            and ev.get("hasBullGauntlets") == 1
            and ev.get("hasFocusCoil") == 1
            and ev.get("activeOutfit") == 1
            and ev.get("remotePrivateLeak") == 0
            and (ev.get("remoteOutfitsSeen") or 0) >= players - 1
        )
        if not ok_row:
            prog_errors.append(
                f"{seat}(rev={ev.get('rev')}/{rewards['revision']},xp={ev.get('xp')}/{rewards['xp']},"
                f"bowXp={ev.get('bowXp')}/{rewards['bow_xp']},shards={ev.get('shards')}/{rewards['shards']},"
                f"salvage={ev.get('salvage')}/{rewards['salvage']},items={ev.get('itemCount')}/{rewards['final_items']},"
                f"gaunt={ev.get('hasBullGauntlets')},coil={ev.get('hasFocusCoil')},"
                f"leaks={ev.get('remotePrivateLeak')},outfits={ev.get('remoteOutfitsSeen')}/{players - 1})"
            )
    missing_prog = [s for s in want_seats if s not in prog_by_seat]
    if missing_prog:
        prog_errors.append(f"missing_progress={missing_prog[:5]}")

    metrics["owner_progress_and_privacy"] = {
        "reported_seats": len(prog_by_seat),
        "total_remote_private_leaks": total_private_leaks,
        "errors": prog_errors,
    }
    record(
        "owner_progress_and_privacy",
        not prog_errors and len(prog_by_seat) == players and total_private_leaks == 0,
        "; ".join(prog_errors[:4])
        if prog_errors
        else (
            f"all {players} owners replicated rev={rewards['revision']}, xp={rewards['xp']}, "
            f"bowXp={rewards['bow_xp']}(M{rewards['bow_mastery']}), shards={rewards['shards']}, "
            f"salvage={rewards['salvage']}, BullGauntlets+FocusCoil, 0 private leaks across {players * (players - 1)} remote pairs"
        ),
    )

    # 4. Async DB award acceptance -> post-commit callback sequence & monotonic server latency
    # Measures server monotonic wall delta from validated award_accepted (seq=1) to the game-thread
    # post-commit award_committed callback (seq=2), followed by salvage (seq=3, stage=post_commit)
    # and claim (seq=4, stage=post_commit). Latency includes worker queuing, SQLite commit, and
    # game-thread callback scheduling (not pure SQL time).
    kill_line = next(
        (
            idx for idx, e in enumerate(server_raw["lines"])
            if e.get("ev") == "kill" and e.get("kind") == "bellow_bull"
        ),
        None,
    )
    kill_epoch = first_kill.get("epoch") if first_kill else None
    reset_entry = next(
        (
            (idx, e) for idx, e in enumerate(server_raw["lines"])
            if e.get("ev") == "phase"
            and e.get("kind") == "bellow_bull"
            and e.get("reset") == 1
            and e.get("from") == "Dead"
        ),
        None,
    )
    reset_line = reset_entry[0] if reset_entry else None
    reset_after_kill = reset_entry[1] if reset_entry else None

    accepted_by_seat: dict[str, list[tuple[int, dict]]] = {s: [] for s in want_seats}
    committed_by_seat: dict[str, list[tuple[int, dict]]] = {s: [] for s in want_seats}
    salvage_by_seat: dict[str, list[tuple[int, dict]]] = {s: [] for s in want_seats}
    claim_by_seat: dict[str, list[tuple[int, dict]]] = {s: [] for s in want_seats}
    unknown_async_tags: list[str] = []

    for idx, e in enumerate(server_raw["lines"]):
        if e.get("kind") != "bellow_bull":
            continue
        ev_name = e.get("ev")
        if ev_name not in ("award_accepted", "award_committed", "salvage", "claim"):
            continue
        seat = bull_checker.bull_tag_to_seat(e.get("who"))
        if seat not in accepted_by_seat:
            unknown_async_tags.append(f"{ev_name}:{e.get('who')}")
            continue
        if ev_name == "award_accepted":
            accepted_by_seat[seat].append((idx, e))
        elif ev_name == "award_committed":
            committed_by_seat[seat].append((idx, e))
        elif ev_name == "salvage":
            salvage_by_seat[seat].append((idx, e))
        elif ev_name == "claim":
            claim_by_seat[seat].append((idx, e))

    late_errors: list[str] = []
    if unknown_async_tags:
        late_errors.append(f"unknown_tags={unknown_async_tags[:4]}")

    accept_to_callback_ms: list[float] = []
    event_wall_delta_ms_list: list[float] = []
    seen_award_ids: set[int] = set()
    late_after_reset_seats: list[str] = []

    for s in want_seats:
        ae_list = accepted_by_seat[s]
        ce_list = committed_by_seat[s]
        se_list = salvage_by_seat[s]
        cl_list = claim_by_seat[s]
        if len(ae_list) != 1 or len(ce_list) != 1 or len(se_list) != 1 or len(cl_list) != 1:
            late_errors.append(
                f"{s}(acc={len(ae_list)},com={len(ce_list)},sal={len(se_list)},clm={len(cl_list)})"
            )
            continue

        acc_line, acc = ae_list[0]
        com_line, com = ce_list[0]
        sal_line, sal = se_list[0]
        clm_line, clm = cl_list[0]

        # 1) Strict server telemetry sequence and post-commit stage discrimination.
        if (
            acc.get("seq") != 1
            or com.get("seq") != 2
            or sal.get("seq") != 3
            or clm.get("seq") != 4
            or sal.get("stage") != "post_commit"
            or clm.get("stage") != "post_commit"
        ):
            late_errors.append(
                f"{s}(seq={acc.get('seq')}/{com.get('seq')}/{sal.get('seq')}/{clm.get('seq')},"
                f"stages={sal.get('stage')}/{clm.get('stage')})"
            )
            continue

        # 2) Unique positive awardId paired 1:1 between accepted and committed callbacks.
        award_id = acc.get("awardId")
        if not isinstance(award_id, int) or isinstance(award_id, bool) or award_id <= 0 or com.get("awardId") != award_id:
            late_errors.append(f"{s}(awardId={award_id}/{com.get('awardId')})")
            continue
        if award_id in seen_award_ids:
            late_errors.append(f"{s}(dup_awardId={award_id})")
            continue
        seen_award_ids.add(award_id)

        # 3) Encounter metadata & commit status.
        if (
            com.get("committed") != 1
            or (kill_epoch is not None and (acc.get("epoch") != kill_epoch or com.get("epoch") != kill_epoch or clm.get("epoch") != kill_epoch))
            or acc.get("parts") != rewards["parts"]
            or com.get("parts") != rewards["parts"]
            or acc.get("broken") != rewards["parts"]
            or com.get("broken") != rewards["parts"]
        ):
            late_errors.append(
                f"{s}(committed={com.get('committed')},epoch={acc.get('epoch')}/{com.get('epoch')}/{clm.get('epoch')},"
                f"parts={acc.get('parts')}/{com.get('parts')})"
            )
            continue

        # 4) Strict causal line order in server.jsonl: kill < accepted < committed < salvage < claim(post_commit).
        if kill_line is None or not (kill_line < acc_line < com_line < sal_line < clm_line):
            late_errors.append(f"{s}(line_order={kill_line}/{acc_line}/{com_line}/{sal_line}/{clm_line})")
            continue

        # 5) Same-process monotonic wall-clock verification (high-res acceptWall -> callbackWall + JSONL wall).
        acc_wall_ev = acc.get("wall")
        com_wall_ev = com.get("wall")
        sal_wall_ev = sal.get("wall")
        clm_wall_ev = clm.get("wall")
        acc_mono = acc.get("acceptWall")
        com_acc_mono = com.get("acceptWall")
        com_cb_mono = com.get("callbackWall")
        reported_ms = com.get("acceptToCallbackMs")

        vals_numeric = all(
            isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v)
            for v in (acc_wall_ev, com_wall_ev, sal_wall_ev, clm_wall_ev, acc_mono, com_acc_mono, com_cb_mono, reported_ms)
        )
        if not vals_numeric:
            late_errors.append(f"{s}(missing_or_nonfinite_timestamps)")
            continue

        if abs(acc_mono - com_acc_mono) > 1e-5:
            late_errors.append(f"{s}(acceptWall_mismatch={acc_mono}/{com_acc_mono})")
            continue

        if first_kill is not None and acc_wall_ev < first_kill["wall"] - 0.0005:
            late_errors.append(f"{s}(accepted_before_kill)")
            continue

        if not (acc_wall_ev <= com_wall_ev + 0.0002 and com_wall_ev <= sal_wall_ev + 0.0002 and sal_wall_ev <= clm_wall_ev + 0.0002):
            late_errors.append(f"{s}(non_monotonic_event_wall)")
            continue

        # Acceptance MUST precede wreck reset; post-commit callback may arrive after reset (true late payment).
        if reset_after_kill is not None:
            if (reset_line is not None and acc_line >= reset_line) or acc_wall_ev >= reset_after_kill["wall"]:
                late_errors.append(f"{s}(accepted_after_reset)")
                continue
            is_late_after_reset = (
                (reset_line is not None and com_line > reset_line)
                or com_wall_ev >= reset_after_kill["wall"]
            )
            if is_late_after_reset:
                if com.get("sameLife") != 0:
                    late_errors.append(f"{s}(late_after_reset_sameLife={com.get('sameLife')}!=0)")
                    continue
                late_after_reset_seats.append(s)
            else:
                if com.get("sameLife") != 1:
                    late_errors.append(f"{s}(in_epoch_sameLife={com.get('sameLife')}!=1)")
                    continue
        else:
            if com.get("sameLife") != 1:
                late_errors.append(f"{s}(sameLife={com.get('sameLife')}!=1)")
                continue

        # Real positive monotonic end-to-end latency (worker queue + SQLite commit + game-thread scheduling).
        measured_ms = (com_cb_mono - acc_mono) * 1000.0
        event_wall_ms = (com_wall_ev - acc_wall_ev) * 1000.0
        if measured_ms <= 0.0 or measured_ms > 15000.0:
            late_errors.append(f"{s}(acceptToCallbackMs={bull_checker.rnd(measured_ms, 3)})")
            continue
        if abs(measured_ms - reported_ms) > 0.15:
            late_errors.append(
                f"{s}(reportedMs={reported_ms}!=measuredMs={bull_checker.rnd(measured_ms, 3)})"
            )
            continue
        if event_wall_ms < -0.2 or abs(event_wall_ms - measured_ms) > 5.0:
            late_errors.append(
                f"{s}(eventWallMs={bull_checker.rnd(event_wall_ms, 2)}!=measuredMs={bull_checker.rnd(measured_ms, 2)})"
            )
            continue

        accept_to_callback_ms.append(measured_ms)
        event_wall_delta_ms_list.append(event_wall_ms)

    metrics["async_late_payment"] = {
        "latency_scope": (
            "Server monotonic wall delta from validated award_accepted to post-commit "
            "game-thread award_committed callback (includes worker queue, SQLite commit, "
            "and game-thread scheduling; not pure SQL time)."
        ),
        "paired_seats": len(accept_to_callback_ms),
        "distinct_award_ids": len(seen_award_ids),
        "accept_to_callback_ms_min": bull_checker.rnd(min(accept_to_callback_ms), 2) if accept_to_callback_ms else None,
        "accept_to_callback_ms_median": bull_checker.rnd(bull_checker.pct(accept_to_callback_ms, 0.5), 2) if accept_to_callback_ms else None,
        "accept_to_callback_ms_p95": bull_checker.rnd(bull_checker.pct(accept_to_callback_ms, 0.95), 2) if accept_to_callback_ms else None,
        "accept_to_callback_ms_max": bull_checker.rnd(max(accept_to_callback_ms), 2) if accept_to_callback_ms else None,
        "event_wall_delta_ms_median": bull_checker.rnd(bull_checker.pct(event_wall_delta_ms_list, 0.5), 2) if event_wall_delta_ms_list else None,
        "late_after_reset_seats": late_after_reset_seats,
        "errors": late_errors,
    }
    record(
        "async_late_payment_correctness",
        first_kill is not None
        and not late_errors
        and len(accept_to_callback_ms) == players
        and len(seen_award_ids) == players,
        "; ".join(late_errors[:5])
        if late_errors
        else (
            f"all {players} async award_accepted->award_committed->salvage->claim(post_commit) sequences verified "
            f"(acceptToCallbackMs incl. queue+SQLite+GT scheduling: "
            f"min={bull_checker.rnd(min(accept_to_callback_ms), 2)}, "
            f"med={bull_checker.rnd(bull_checker.pct(accept_to_callback_ms, 0.5), 2)}, "
            f"p95={bull_checker.rnd(bull_checker.pct(accept_to_callback_ms, 0.95), 2)}, "
            f"max={bull_checker.rnd(max(accept_to_callback_ms), 2)}, "
            f"lateAfterReset={len(late_after_reset_seats)})"
        ),
    )

    # 5. Offline SQLite Backup API + bounded read-only verification
    resolved_db, resolved_tid, path_err = resolve_isolated_db_path(
        run_dir,
        profile_test_id=profile_test_id,
        db_path=db_path,
        profile_tests_root=profile_tests_root,
    )
    if path_err or resolved_db is None:
        record("sqlite_backup_and_integrity", False, path_err or "could not resolve isolated SQLite path")
        record("sqlite_profiles_and_mastery", False, "skipped: SQLite backup unavailable")
        record("sqlite_items_and_reward_gear", False, "skipped: SQLite backup unavailable")
        record("sqlite_receipts_revisions_audit", False, "skipped: SQLite backup unavailable")
        passed = sum(1 for c in checks if c["ok"])
        return {
            "passed": passed,
            "total": len(checks),
            "ok": passed == len(checks),
            "runDir": str(run_dir.resolve()),
            "profileTestId": resolved_tid,
            "checks": checks,
            "metrics": metrics,
        }

    mem_conn, db_meta, backup_err = backup_sqlite_readonly(resolved_db)
    if backup_err or mem_conn is None:
        metrics["sqlite"] = db_meta
        record("sqlite_backup_and_integrity", False, backup_err or "SQLite backup failed")
        record("sqlite_profiles_and_mastery", False, "skipped: SQLite backup unavailable")
        record("sqlite_items_and_reward_gear", False, "skipped: SQLite backup unavailable")
        record("sqlite_receipts_revisions_audit", False, "skipped: SQLite backup unavailable")
        passed = sum(1 for c in checks if c["ok"])
        return {
            "passed": passed,
            "total": len(checks),
            "ok": passed == len(checks),
            "runDir": str(run_dir.resolve()),
            "profileTestId": resolved_tid,
            "checks": checks,
            "metrics": metrics,
        }

    try:
        cur = mem_conn.cursor()

        # 5a. SQLite integrity, foreign keys, schema version/DDL/indexes, WAL clean flush, and revoked sessions
        integrity_rows = cur.execute("PRAGMA integrity_check(10);").fetchall()
        fk_rows = cur.execute("PRAGMA foreign_key_check;").fetchmany(20)
        uv_row = cur.execute("PRAGMA user_version;").fetchone()
        user_version = int(uv_row[0]) if uv_row and uv_row[0] is not None else 0
        mastery_ddl_row = cur.execute(
            "SELECT sql FROM sqlite_master WHERE type = 'table' AND name = 'weapon_mastery';"
        ).fetchone()
        mastery_ddl = str(mastery_ddl_row[0]) if mastery_ddl_row and mastery_ddl_row[0] is not None else ""
        has_five_track_ddl = _has_five_track_mastery_ddl(mastery_ddl)
        existing_indexes = {
            row[0] for row in cur.execute("SELECT name FROM sqlite_master WHERE type = 'index';").fetchall()
        }
        missing_indexes = [idx for idx in REQUIRED_INDEXES if idx not in existing_indexes]

        session_total = cur.execute("SELECT COUNT(*) FROM sessions;").fetchone()[0]
        session_active = cur.execute("SELECT COUNT(*) FROM sessions WHERE revoked_at IS NULL;").fetchone()[0]
        integ_errors = []
        if integrity_rows != [("ok",)]:
            integ_errors.append(f"integrity_check={integrity_rows[:3]}")
        if fk_rows:
            integ_errors.append(f"fk_violations={len(fk_rows)}")
        if user_version < 0 or user_version > SCHEMA_VERSION_V7:
            integ_errors.append(f"unsupported_user_version={user_version}")
        elif user_version >= SCHEMA_VERSION_V2 and not has_five_track_ddl:
            integ_errors.append("schema_v2_ddl_mismatch")
        elif user_version < SCHEMA_VERSION_V2 and has_five_track_ddl:
            integ_errors.append(f"incomplete_v2_migration:user_version={user_version}")
        elif not allow_legacy_v1 and (user_version < SCHEMA_VERSION_V2 or not has_five_track_ddl):
            integ_errors.append(f"unmigrated_v1_schema:user_version={user_version}")
        if missing_indexes:
            integ_errors.append(f"missing_indexes={','.join(missing_indexes)}")
        if db_meta["walBytes"] != 0:
            integ_errors.append(f"unflushed_wal={db_meta['walBytes']}B")
        if session_total < players:
            integ_errors.append(f"sessions={session_total}<{players}")
        if session_active != 0:
            integ_errors.append(f"unrevoked_sessions={session_active}")

        if user_version >= SCHEMA_VERSION_V3:
            # The twenty-player fight can be checked against historical v2 reports as well.
            tables = {row[0] for row in cur.execute("SELECT name FROM sqlite_master WHERE type='table'")}
            required = {"journals", "journal_jobs", "world_state"}
            if not required <= tables:
                integ_errors.append(f"schema_v3_missing={sorted(required - tables)}")
            town = {"town_projects", "town_gifts"}
            if user_version >= SCHEMA_VERSION_V5 and not town <= tables:
                integ_errors.append(f"schema_v5_missing={sorted(town - tables)}")
            if user_version >= SCHEMA_VERSION_V6 and "machine_parts" not in tables:
                integ_errors.append("schema_v6_missing=['machine_parts']")
            elif user_version >= SCHEMA_VERSION_V6:
                # Everyone who helped gets one valve for each that was broken, and a second claim adds none.
                valves = sorted(row[0] for row in cur.execute("SELECT quantity FROM machine_parts WHERE part_id = 1 AND quantity > 0"))
                if valves != [rewards["broken_parts"]] * (players if rewards["broken_parts"] else 0):
                    integ_errors.append(f"bull_valves={valves}!={rewards['broken_parts']}_each")
        is_valid_legacy_v1 = allow_legacy_v1 and user_version == 0 and not has_five_track_ddl
        expected_tracks = V1_WEAPON_TRACKS if is_valid_legacy_v1 else V2_WEAPON_TRACKS
        expected_track_set = set(expected_tracks)

        record(
            "sqlite_backup_and_integrity",
            not integ_errors,
            "; ".join(integ_errors)
            if integ_errors
            else (
                f"isolated={resolved_tid}/Reach.sqlite ({db_meta['dbBytes']}B, wal=0B, v{user_version}), "
                f"backup={db_meta['backupPagesCopied']}/{db_meta['backupTotalPages']}p, "
                f"integrity=ok, fk=0, indexes={len(REQUIRED_INDEXES)}/{len(REQUIRED_INDEXES)}, "
                f"sessions={session_total} (0 active)"
            ),
        )

        # 5b. Accounts, characters, safe Reach checkpoints, XP/level/shards/salvage, and weapon_mastery
        acct_rows = cur.execute(
            f"SELECT id, local_slot FROM accounts ORDER BY local_slot ASC LIMIT {MAX_QUERY_ROWS};"
        ).fetchall()
        char_rows = cur.execute(
            f"SELECT id, account_id, name, level, xp, shards, salvage, revision, hp, active_weapon, "
            f"zone_id, safe_zone, safe_pos_x, safe_pos_y, checkpoint_revision, "
            f"primary_weapon_uid, secondary_weapon_uid "
            f"FROM characters ORDER BY id ASC LIMIT {MAX_QUERY_ROWS};"
        ).fetchall()
        mastery_rows = cur.execute(
            f"SELECT character_id, weapon_type, level, xp FROM weapon_mastery LIMIT {MAX_QUERY_ROWS};"
        ).fetchall()

        prof_errors: list[str] = []
        expected_accounts = [(f"local_slot_{s:02d}", s) for s in range(1, players + 1)]
        if acct_rows != expected_accounts:
            prof_errors.append(f"accounts={len(acct_rows)}/{players}")

        mastery_map: dict[tuple[str, str], tuple[int, int]] = {}
        unknown_mastery_types: set[str] = set()
        for cid, wtype, lvl, wxp in mastery_rows:
            if wtype not in expected_track_set:
                unknown_mastery_types.add(str(wtype))
            mastery_map[(cid, wtype)] = (lvl, wxp)
        if unknown_mastery_types:
            prof_errors.append(f"unknown_weapon_types={sorted(unknown_mastery_types)}")

        char_by_slot: dict[int, dict] = {}
        char_weapon_uids: dict[str, tuple[str, str]] = {}
        if len(char_rows) != players:
            prof_errors.append(f"characters={len(char_rows)}/{players}")
        if len(mastery_rows) != players * len(expected_tracks):
            prof_errors.append(f"weapon_mastery={len(mastery_rows)}/{players * len(expected_tracks)}")

        db_total_xp = 0
        db_total_bow_xp = 0
        db_total_shards = 0
        db_total_salvage = 0
        for row in char_rows:
            (
                cid, aid, name, lvl, xp, shards, salvage, rev, hp, active_weapon,
                zone_id, safe_zone, safe_x, safe_y, cp_rev, primary_uid, secondary_uid,
            ) = row
            db_total_xp += xp
            db_total_shards += shards
            db_total_salvage += salvage
            m = re.fullmatch(r"local_char_(\d{2})", cid)
            if not m:
                prof_errors.append(f"bad_char_id={cid}")
                continue
            slot = int(m.group(1))
            seat = chr(ord("A") + slot - 1) if 1 <= slot <= players else "?"
            want_name = want_names_by_seat.get(seat)
            bow_m = mastery_map.get((cid, "bow"))
            spear_m = mastery_map.get((cid, "spear"))
            maul_m = mastery_map.get((cid, "maul"))
            pulse_m = mastery_map.get((cid, "pulse"))
            mender_m = mastery_map.get((cid, "mender"))
            if bow_m:
                db_total_bow_xp += bow_m[1]
            char_weapon_uids[cid] = (primary_uid or "", secondary_uid or "")
            char_by_slot[slot] = {
                "id": cid, "name": name, "level": lvl, "xp": xp,
                "bowMastery": bow_m[0] if bow_m else None,
                "bowXp": bow_m[1] if bow_m else None,
                "spearXp": spear_m[1] if spear_m else None,
                "maulXp": maul_m[1] if maul_m else None,
                "pulseXp": pulse_m[1] if pulse_m else None,
                "menderXp": mender_m[1] if mender_m else None,
                "shards": shards, "salvage": salvage, "revision": rev,
            }
            new_tracks_ok = True
            if expected_tracks == V2_WEAPON_TRACKS:
                new_tracks_ok = (
                    maul_m == (rewards["maul_mastery"], rewards["maul_xp"])
                    and pulse_m == (rewards["pulse_mastery"], rewards["pulse_xp"])
                    and mender_m == (rewards["mender_mastery"], rewards["mender_xp"])
                )
            if (
                aid != f"local_slot_{slot:02d}"
                or name != want_name
                or lvl != rewards["level"]
                or xp != rewards["xp"]
                or not rewards["shards"] <= shards <= rewards["shards_max"]
                or (rolled_loot and shards != prog_by_seat.get(seat, {}).get("shards"))
                or salvage != rewards["salvage"]
                or rev != rewards["revision"]
                or hp <= 0
                or active_weapon not in (0, 1)
                or not primary_uid
                or not secondary_uid
                or primary_uid == secondary_uid
                or zone_id != "emerald_reach"
                or safe_zone != "emerald_reach"
                or abs(safe_x) > 10000.0
                or abs(safe_y) > 10000.0
                or bow_m != (rewards["bow_mastery"], rewards["bow_xp"])
                or spear_m != (rewards["spear_mastery"], rewards["spear_xp"])
                or not new_tracks_ok
            ):
                prof_errors.append(
                    f"slot{slot}({name!r},lv={lvl},xp={xp},bow={bow_m},spear={spear_m},"
                    f"maul={maul_m},pulse={pulse_m},mender={mender_m},"
                    f"shards={shards},salv={salvage},rev={rev},wslot={active_weapon},zone={zone_id}/{safe_zone},safeX={safe_x})"
                )

        record(
            "sqlite_profiles_and_mastery",
            not prof_errors and len(char_by_slot) == players,
            "; ".join(prof_errors[:4])
            if prof_errors
            else (
                f"{players}/{players} characters verified on disk ({len(expected_tracks)} mastery tracks each): "
                f"xp={db_total_xp} ({rewards['xp']} each), bowXp={db_total_bow_xp} "
                f"({rewards['bow_xp']} each, M{rewards['bow_mastery']}), otherTracks=0, "
                f"shards={db_total_shards}, salvage={db_total_salvage}, all safe Reach checkpoints intact"
            ),
        )

        # 5c. Items & Alpha Bellow-Bull reward gear (BullGauntlets + FocusCoil + starter 2-weapon kit, no unselected Part 8 weapons)
        roll_column = "roll" if user_version >= SCHEMA_VERSION_V4 and any(
            row[1] == "roll" for row in cur.execute("PRAGMA table_info(items);")) else "''"
        item_rows = cur.execute(
            f"SELECT uid, owner_type, owner_id, template_id, rarity, quantity, equipped_slot, {roll_column} "
            f"FROM items ORDER BY owner_id, slot_index LIMIT {MAX_QUERY_ROWS};"
        ).fetchall()
        item_errors: list[str] = []
        want_total_items = players * rewards["final_items"]
        if len(item_rows) != want_total_items:
            item_errors.append(f"total_items={len(item_rows)}!={want_total_items}")

        seen_uids: set[str] = set()
        items_by_char: dict[str, list[tuple]] = {f"local_char_{s:02d}": [] for s in range(1, players + 1)}
        rolled_rows: dict[str, list[tuple]] = {}
        for uid, owner_type, owner_id, tmpl, rarity, qty, eq_slot, roll in item_rows:
            if user_version < SCHEMA_VERSION_V4 and rarity > 0:
                rarity += 1  # Uncommon was added between Common and Rare.
            if not uid or uid in seen_uids:
                item_errors.append(f"dup_or_empty_uid={uid}")
            seen_uids.add(uid)
            if owner_id not in items_by_char:
                item_errors.append(f"unknown_item_owner={owner_id}")
                continue
            if roll:
                # Only the signature piece and the two drops are rolled, all of them in the bag.
                problem = "plain_run_has_rolls" if not rolled_loot else roll_error(roll, rarity)
                if owner_type != "inventory" or qty != 1 or problem:
                    item_errors.append(f"{owner_id}:rolled_item(tmpl={tmpl},owner={owner_type},qty={qty},{problem})")
                rolled_rows.setdefault(owner_id, []).append((tmpl, rarity, roll))
                if tmpl != ITEM_BULL_GAUNTLETS or any(r[2] == ITEM_BULL_GAUNTLETS for r in items_by_char[owner_id]):
                    continue  # a drop, checked below
            if tmpl in UNSELECTED_PART8_WEAPONS:
                item_errors.append(f"{owner_id}:unexpected_unselected_weapon_tmpl={tmpl}")
            items_by_char[owner_id].append((uid, owner_type, tmpl, rarity, qty, eq_slot))

        gauntlets_count = 0
        focus_coil_count = 0
        for cid, rows in items_by_char.items():
            eq_set = {(tmpl, eq_slot, qty) for _uid, otype, tmpl, _r, qty, eq_slot in rows if otype == "equipped"}
            bag_set = {(tmpl, rarity, qty) for _uid, otype, tmpl, rarity, qty, eq_slot in rows if otype == "inventory" and eq_slot == 0}
            eq_uid_by_slot = {eq_slot: uid for uid, otype, _tmpl, _r, _qty, eq_slot in rows if otype == "equipped"}
            want_primary_uid, want_secondary_uid = char_weapon_uids.get(cid, ("", ""))
            rolls = rolled_rows.get(cid, [])
            drops = len(rolls) - 1 if rolled_loot else 0
            if rolled_loot and (drops != ROLLED_DROPS or min((r[1] for r in rolls), default=0) < 1 or max((r[1] for r in rolls), default=0) < 2):
                item_errors.append(f"{cid}:rolled={rolls}")
            if len(rows) + drops != rewards["final_items"] or eq_set != EXPECTED_EQUIPPED_ITEMS or bag_set != EXPECTED_BAG_ITEMS:
                item_errors.append(f"{cid}(rows={len(rows)},eq={len(eq_set)},bag={len(bag_set)})")
            if eq_uid_by_slot.get(SLOT_PRIMARY) != want_primary_uid or eq_uid_by_slot.get(SLOT_SECONDARY) != want_secondary_uid:
                item_errors.append(f"{cid}:weapon_uid_snapshot_mismatch")
            if (ITEM_BULL_GAUNTLETS, 2, 1) in bag_set:
                gauntlets_count += 1
            if (ITEM_FOCUS_COIL, 2, 1) in bag_set:
                focus_coil_count += 1

        record(
            "sqlite_items_and_reward_gear",
            not item_errors and gauntlets_count == players and focus_coil_count == players,
            "; ".join(item_errors[:4])
            if item_errors
            else (
                f"{len(item_rows)} items ({len(seen_uids)} unique UIDs), "
                f"BullGauntlets={gauntlets_count}/{players}, FocusCoil={focus_coil_count}/{players}, "
                f"starter 2-weapon kits intact (0 unselected Part 8 weapons)"
            ),
        )

        # 5d. Grant receipts (1 per participant, shared encounter LifeKey) + revisions + audit_log
        receipt_rows = cur.execute(
            f"SELECT character_id, grant_key, action, revision FROM grant_receipts "
            f"WHERE action NOT IN ('signature', 'gain') LIMIT {MAX_QUERY_ROWS};"
        ).fetchall()
        gain_rows = cur.execute(
            f"SELECT character_id, grant_key, revision FROM grant_receipts WHERE action = 'gain' LIMIT {MAX_QUERY_ROWS};"
        ).fetchall()
        # Saves from schema 4 on may also note that the Bull's signature piece was given. Nothing else belongs there.
        signature_rows = cur.execute(
            f"SELECT character_id, grant_key, revision FROM grant_receipts "
            f"WHERE action = 'signature' LIMIT {MAX_QUERY_ROWS};"
        ).fetchall()
        audit_rows = cur.execute(
            f"SELECT id, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count "
            f"FROM audit_log ORDER BY id ASC LIMIT {MAX_QUERY_ROWS};"
        ).fetchall()

        receipt_errors: list[str] = []
        if len(receipt_rows) != players:
            receipt_errors.append(f"grant_receipts={len(receipt_rows)}!={players}")
        want_signatures = {
            (f"local_char_{s:02d}", f"signature:{ITEM_BULL_GAUNTLETS}", rewards["revision"]) for s in range(1, players + 1)
        }
        if signature_rows and (user_version < SCHEMA_VERSION_V4 or len(signature_rows) != players
                               or set(signature_rows) != want_signatures):
            receipt_errors.append(f"signature_receipts={len(signature_rows)}!={players}")
        receipts_by_char: dict[str, list[tuple]] = {f"local_char_{s:02d}": [] for s in range(1, players + 1)}
        shared_keys: set[str] = set()
        for cid, gkey, action, rev in receipt_rows:
            if cid not in receipts_by_char:
                receipt_errors.append(f"unknown_receipt_char={cid}")
                continue
            receipts_by_char[cid].append((gkey, action, rev))
            if not isinstance(gkey, str) or not HEX32_RE.fullmatch(gkey):
                receipt_errors.append(f"{cid}:bad_grant_key={gkey!r}")
            else:
                shared_keys.add(gkey)
            if action != "award" or rev != rewards["revision"]:
                receipt_errors.append(f"{cid}:receipt(action={action},rev={rev})")

        for cid, rows in receipts_by_char.items():
            if len(rows) != 1:
                receipt_errors.append(f"{cid}:receipt_count={len(rows)}")
        if len(shared_keys) != 1:
            receipt_errors.append(f"distinct_grant_keys={len(shared_keys)}!=1")
        shared_grant_key = next(iter(shared_keys)) if len(shared_keys) == 1 else ""
        want_gains = [] if allow_legacy_v1 else [(f"local_char_{s:02d}", f"kill:{shared_grant_key}", 2) for s in range(1, players + 1)]
        if sorted(gain_rows) != want_gains:
            receipt_errors.append(f"kill_experience_receipts={len(gain_rows)}!={players}_for_this_kill")

        audit_by_char: dict[str, list[tuple]] = {f"local_char_{s:02d}": [] for s in range(1, players + 1)}
        if len(audit_rows) != players * rewards["saves"]:
            receipt_errors.append(f"audit_log={len(audit_rows)}!={players * rewards['saves']}")
        for _aid_row, aid, cid, action, gkey, rev, xp, shards, salvage, item_count in audit_rows:
            if cid not in audit_by_char:
                receipt_errors.append(f"unknown_audit_char={cid}")
                continue
            audit_by_char[cid].append((aid, action, gkey, rev, xp, shards, salvage, item_count))

        for slot in range(1, players + 1):
            cid = f"local_char_{slot:02d}"
            want_aid = f"local_slot_{slot:02d}"
            rows = audit_by_char[cid]
            if len(rows) != rewards["saves"]:
                receipt_errors.append(f"{cid}:audit_rows={len(rows)}!={rewards['saves']}")
                continue
            r_create, *r_kill, r_award = rows
            if r_create != (want_aid, "create", "", 1, 0, 0, 0, rewards["starter_items"]):
                receipt_errors.append(f"{cid}:bad_create_audit={r_create}")
            if r_kill and r_kill != [(want_aid, "experience", "", 2, rewards["xp"], 0, 0, rewards["starter_items"])]:
                receipt_errors.append(f"{cid}:bad_kill_audit={r_kill}")
            saved_shards = char_by_slot.get(slot, {}).get("shards") if rolled_loot else rewards["shards"]
            if r_award != (
                want_aid, "award", shared_grant_key, rewards["revision"],
                rewards["xp"], saved_shards, rewards["salvage"], rewards["final_items"],
            ):
                receipt_errors.append(f"{cid}:bad_award_audit={r_award}")

        metrics["sqlite"] = {
            **db_meta,
            "profileTestId": resolved_tid,
            "schemaVersion": user_version,
            "weaponMasteryRows": len(mastery_rows),
            "expectedMasteryTracks": len(expected_tracks),
            "accounts": len(acct_rows),
            "characters": len(char_rows),
            "sessionsTotal": session_total,
            "sessionsActive": session_active,
            "totalXp": db_total_xp,
            "totalBowXp": db_total_bow_xp,
            "totalShards": db_total_shards,
            "totalSalvage": db_total_salvage,
            "totalItems": len(item_rows),
            "bullGauntlets": gauntlets_count,
            "focusCoils": focus_coil_count,
            "grantReceipts": len(receipt_rows),
            "sharedGrantKey": shared_grant_key,
            "auditRows": len(audit_rows),
        }

        record(
            "sqlite_receipts_revisions_audit",
            not receipt_errors and len(receipt_rows) == players and len(audit_rows) == players * rewards["saves"],
            "; ".join(receipt_errors[:4])
            if receipt_errors
            else (
                f"{len(receipt_rows)}/{players} unique grant_receipts (shared encounter key={shared_grant_key[:8]}..., "
                f"rev={rewards['revision']}), {len(audit_rows)} audit_log rows ({'create->award' if allow_legacy_v1 else 'create->kill->award'} per character)"
            ),
        )
    finally:
        mem_conn.close()

    passed = sum(1 for c in checks if c["ok"])
    return {
        "passed": passed,
        "total": len(checks),
        "ok": passed == len(checks),
        "runDir": str(run_dir.resolve()),
        "profileTestId": resolved_tid,
        "checks": checks,
        "metrics": metrics,
    }


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("run_dir", type=Path)
    p.add_argument("--players", type=int, default=20)
    p.add_argument("--lag", type=int, default=None, help="Expected one-way simulated PktLag in ms")
    p.add_argument("--loss", type=int, default=None, help="Expected simulated PktLoss in percent")
    p.add_argument("--profile-test-id", default=None, help="Isolated -CalyxProfileTest alphanumeric ID")
    p.add_argument("--db", type=Path, default=None, help="Optional explicit path inside ProfileTests/<id>/Reach.sqlite")
    p.add_argument("--out", type=Path, default=None, help="Summary JSON output path")
    p.add_argument("--strict-sockets", action="store_true")
    p.add_argument("--strict-logs", action="store_true")
    p.add_argument("--allow-legacy-v1", action="store_true", help="Allow a v1 spear/bow database. Missing client observations are still reported.")
    p.add_argument("--rolled-loot", action="store_true", help="The server rolled real loot instead of running with -CalyxPlainLoot")
    p.add_argument("--json", action="store_true")
    args = p.parse_args(argv)

    summary = verify_saved_bull_run(
        args.run_dir,
        players=args.players,
        expected_lag=args.lag,
        expected_loss=args.loss,
        profile_test_id=args.profile_test_id,
        db_path=args.db,
        strict_sockets=args.strict_sockets,
        strict_logs=args.strict_logs,
        allow_legacy_v1=args.allow_legacy_v1,
        rolled_loot=args.rolled_loot,
    )
    out_file = args.out if args.out else (args.run_dir / "summary.json")
    out_file.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")

    if args.json:
        print(json.dumps(summary, indent=2))
    else:
        for c in summary["checks"]:
            status = "PASS" if c["ok"] else "FAIL"
            print(f"{status}  {c['name']}  [{c['detail']}]")
        print(f"{summary['passed']}/{summary['total']} checks passed (summary: {out_file})")
    return 0 if summary["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
