"""Unit tests for check_bull_save.py (offline SQLite Backup API + async award timing/ordering verifier).

No UE editor, server, or running gameplay required. Uses real SQLite WAL databases in temporary
isolated ProfileTests/<id>/Reach.sqlite directories, covering Part 8 schema v2 (five weapon
mastery tracks) and fail-closed v1 migration checks.
"""
from __future__ import annotations

import json
import math
from pathlib import Path
import sqlite3
import tempfile
import unittest
from unittest import mock
import uuid

import check_bull_save as save_checker
import check_twenty_bull as bull_checker
import test_check_twenty_bull as bull_fixtures


def _build_schema_sql(five_tracks: bool = True) -> str:
    weapon_check = (
        "weapon_type TEXT NOT NULL CHECK (weapon_type IN ('spear', 'bow', 'maul', 'pulse', 'mender')),"
        if five_tracks
        else "weapon_type TEXT NOT NULL CHECK (weapon_type IN ('spear', 'bow')),"
    )
    return f"""
PRAGMA foreign_keys = ON;
CREATE TABLE accounts (
    id TEXT PRIMARY KEY,
    local_slot INTEGER NOT NULL UNIQUE,
    discord_id TEXT UNIQUE,
    display_name TEXT NOT NULL DEFAULT '',
    avatar_url TEXT NOT NULL DEFAULT '',
    role TEXT NOT NULL DEFAULT 'player',
    allowlisted INTEGER NOT NULL DEFAULT 1,
    preferences_json TEXT NOT NULL DEFAULT '{{}}',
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
CREATE UNIQUE INDEX idx_sessions_active_account
    ON sessions(account_id) WHERE revoked_at IS NULL;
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
    armor_slots_json TEXT NOT NULL DEFAULT '{{}}',
    created_utc TEXT NOT NULL,
    updated_utc TEXT NOT NULL
);
CREATE TABLE weapon_mastery (
    character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    {weapon_check}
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
CREATE INDEX idx_items_owner ON items(owner_id, slot_index);
CREATE UNIQUE INDEX idx_items_equipped_slot
    ON items(owner_id, equipped_slot) WHERE owner_type = 'equipped' AND equipped_slot > 0;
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


SCHEMA_SQL = _build_schema_sql(five_tracks=True)
V1_SCHEMA_SQL = _build_schema_sql(five_tracks=False)
# Version 4 as CalyxProfileStore.cpp writes it: journals from version 3, then four qualities and a roll per item.
V4_SCHEMA_SQL = SCHEMA_SQL.replace(
    "rarity INTEGER NOT NULL DEFAULT 0,",
    "rarity INTEGER NOT NULL DEFAULT 0 CHECK (rarity >= 0 AND rarity <= 3),",
).replace(
    "    slot_index INTEGER NOT NULL DEFAULT 0\n);",
    "    slot_index INTEGER NOT NULL DEFAULT 0,\n    roll TEXT NOT NULL DEFAULT ''\n);",
) + """
CREATE TABLE journals (character_id TEXT PRIMARY KEY REFERENCES characters(id) ON DELETE CASCADE,
    pinned INTEGER NOT NULL DEFAULT 0, discovered INTEGER NOT NULL DEFAULT 0);
CREATE TABLE journal_jobs (character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    job_id INTEGER NOT NULL, slot_index INTEGER NOT NULL, state INTEGER NOT NULL, run INTEGER NOT NULL,
    completions INTEGER NOT NULL, counts_json TEXT NOT NULL, PRIMARY KEY (character_id, job_id));
CREATE TABLE world_state (id INTEGER PRIMARY KEY, relays INTEGER NOT NULL DEFAULT 0, updated_utc TEXT NOT NULL DEFAULT '');
INSERT INTO world_state (id) VALUES (1);
"""


def find_repo_saved_run() -> Path | None:
    for parent in Path(__file__).resolve().parents:
        cand = parent / "results" / "redrock-saved20-a"
        if (cand / "server.jsonl").is_file() and (cand / "run.json").is_file():
            return cand
    return None


def write_saved_bull_fixture(
    root_tmp: Path,
    *,
    players: int = 20,
    broken_mask: int = 3,
    test_id: str = "bullsave20270101test",
    schema_mode: str = "v2",
    omit_mastery_track: tuple[int, str] | None = None,
    nonzero_new_mastery_slot: tuple[int, str, int] | None = None,
    add_unselected_weapon_slot: int | None = None,
    drop_index_name: str | None = None,
    mismatch_primary_uid_slot: int | None = None,
    late_payment_after_reset_seat: int | None = None,
    accepted_after_reset_seat: int | None = None,
    omit_award_accepted_seat: int | None = None,
    omit_award_committed_seat: int | None = None,
    zero_latency_seat: int | None = None,
    swap_accept_commit_order_seat: int | None = None,
    mismatch_award_id_seat: int | None = None,
    duplicate_award_id_seat: int | None = None,
    omit_post_commit_stage_seat: int | None = None,
    wrong_same_life_seat: int | None = None,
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
    signature_slots: int | None = None,
    signature_key: str = "signature:8",
) -> tuple[Path, Path, Path]:
    run_dir = root_tmp / "run"
    tests_root = root_tmp / "ProfileTests"
    db_dir = tests_root / test_id
    db_dir.mkdir(parents=True, exist_ok=True)
    db_path = db_dir / "Reach.sqlite"

    bull_fixtures.write_valid_run(run_dir, players=players, lag=60, loss=1, broken_mask=broken_mask)
    rewards = save_checker.expected_bull_rewards(broken_mask, before_v7=schema_mode == "v1")
    seats = [chr(ord("A") + i) for i in range(players)]
    now_utc = "2027-01-01T08:00:00.000Z"
    shared_grant_key = "a1b2c3d4e5f60718293a4b5c6d7e8f90"

    # Rewrite server.jsonl to emit the exact live async profile sequence:
    #   kill -> award_accepted(seq=1) -> [worker SQLite commit + GT scheduling]
    #        -> award_committed(seq=2) -> salvage(seq=3, stage=post_commit) -> claim(seq=4, stage=post_commit)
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

    # Strip the synchronous guest-style claim/salvage emitted by bull_fixtures and replace with
    # genuine async accept/commit/salvage/post_commit-claim sequences ordered by monotonic wall.
    base_non_claim_srv = []
    orig_claim_wall_by_seat: dict[str, float] = {}
    for ev in srv_lines:
        if ev.get("kind") == "bellow_bull" and ev.get("ev") in ("salvage", "claim"):
            seat = bull_checker.bull_tag_to_seat(ev.get("who"))
            if seat and seat not in orig_claim_wall_by_seat:
                orig_claim_wall_by_seat[seat] = ev["wall"]
            continue
        base_non_claim_srv.append(ev)

    reset_wall = base_wall + 2.75
    has_reset = late_payment_after_reset_seat is not None or accepted_after_reset_seat is not None
    if has_reset:
        base_non_claim_srv.append({
            "ev": "phase", "t": round(reset_wall - base_wall, 3), "wall": reset_wall,
            "kind": "bellow_bull", "from": "Dead", "to": "Idle",
            "hp": bull_checker.scale_max_hp(players), "maxHp": bull_checker.scale_max_hp(players),
            "broken": 0, "players": players, "reset": 1, "epoch": 2,
        })

    async_events: list[tuple[float, int, dict]] = []
    salvage_wall_override: dict[str, float] = {}

    for i, s in enumerate(seats):
        tag = bull_fixtures.seat_to_bull_tag(i)
        award_id = 1 if (duplicate_award_id_seat == i and i > 0) else (i + 1)
        commit_award_id = award_id + 999 if mismatch_award_id_seat == i else award_id

        # Realistic varied server accept->callback latency (18..48 ms: worker queue + FULL-sync SQLite + GT schedule).
        latency_sec = 0.0 if zero_latency_seat == i else (0.018 + (i % 7) * 0.005)
        if late_payment_after_reset_seat == i:
            acc_mono = reset_wall - 0.025
            cb_mono = reset_wall + 0.045
            same_life = 0
        elif accepted_after_reset_seat == i:
            acc_mono = reset_wall + 0.015
            cb_mono = acc_mono + latency_sec
            same_life = 0
        else:
            acc_mono = orig_claim_wall_by_seat[s]
            cb_mono = acc_mono + latency_sec
            same_life = 1

        if wrong_same_life_seat == i:
            same_life = 1 - same_life

        acc_wall_ev = round(acc_mono, 4)
        cb_wall_ev = round(cb_mono, 4)
        salvage_wall_override[s] = cb_wall_ev
        latency_ms = round((cb_mono - acc_mono) * 1000.0, 3)

        acc_ev = {
            "ev": "award_accepted", "t": round(acc_mono - base_wall, 3), "wall": acc_wall_ev,
            "who": tag, "kind": "bellow_bull", "parts": rewards["parts"], "broken": rewards["parts"],
            "epoch": 1, "awardId": award_id, "seq": 1, "acceptWall": round(acc_mono, 6),
        }
        com_ev = {
            "ev": "award_committed", "t": round(cb_mono - base_wall, 3), "wall": cb_wall_ev,
            "who": tag, "kind": "bellow_bull", "parts": rewards["parts"], "broken": rewards["parts"],
            "epoch": 1, "awardId": commit_award_id, "seq": 2, "committed": 1, "sameLife": same_life,
            "acceptWall": round(acc_mono, 6), "callbackWall": round(cb_mono, 6),
            "acceptToCallbackMs": latency_ms,
        }
        sal_ev = {
            "ev": "salvage", "t": round(cb_mono - base_wall, 3), "wall": cb_wall_ev,
            "who": tag, "kind": "bellow_bull", "parts": rewards["parts"],
            "gain": rewards["salvage"], "total": rewards["salvage"],
            "stage": "post_commit", "seq": 3,
        }
        clm_ev = {
            "ev": "claim", "t": round(cb_mono - base_wall, 3), "wall": cb_wall_ev,
            "kind": "bellow_bull", "who": tag, "broken": rewards["parts"], "epoch": 1,
            "stage": "post_commit", "seq": 4,
        }
        if omit_post_commit_stage_seat == i:
            del clm_ev["stage"]

        if swap_accept_commit_order_seat == i:
            # Emit committed BEFORE accepted (impossible causal order).
            async_events.append((cb_mono, 1, com_ev))
            async_events.append((cb_mono, 2, acc_ev))
        else:
            if omit_award_accepted_seat != i:
                async_events.append((acc_mono, 1, acc_ev))
            if omit_award_committed_seat != i:
                async_events.append((cb_mono, 2, com_ev))
        async_events.append((cb_mono, 3, sal_ev))
        async_events.append((cb_mono, 4, clm_ev))

    # Merge all post-staging events in strict wall order (preserving sub-ordering at identical timestamps).
    merged: list[tuple[float, int, int, dict]] = []
    for k, ev in enumerate(base_non_claim_srv):
        merged.append((ev["wall"], 0, k, ev))
    for k, (w, sub, ev) in enumerate(async_events):
        merged.append((w, sub, k, ev))
    merged.sort(key=lambda item: (item[0], item[1], item[2]))
    all_srv = staged_lines + [item[3] for item in merged]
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
                "rev": 1, "xp": 0, "bowXp": 0, "spearXp": 0, "maulXp": 0, "pulseXp": 0,
                "menderXp": 0, "shards": 0, "salvage": 0,
                "items": rewards["starter_items"],
            })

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
            "maulXp": rewards["maul_xp"], "maulMastery": rewards["maul_mastery"],
            "pulseXp": rewards["pulse_xp"], "pulseMastery": rewards["pulse_mastery"],
            "menderXp": rewards["mender_xp"], "menderMastery": rewards["mender_mastery"],
            "shards": rewards["shards"], "salvage": rewards["salvage"],
            "itemCount": rewards["final_items"], "bagCount": rewards["final_bag_count"],
            "hasBullGauntlets": 1, "hasFocusCoil": 1, "activeOutfit": 1,
            "remotePawns": players - 1, "remoteOutfitsSeen": players - 1,
            "remotePrivateLeak": 1 if remote_private_leak_seat == i else 0,
        }]
        c_path.write_text("\n".join(json.dumps(e) for e in (extra_pre + c_lines + extra_post)) + "\n", encoding="utf-8")

    (run_dir / "run.json").write_text(json.dumps({
        "mode": "test", "target": "bull", "saved_hunt": True,
        "players": players, "profileTestId": test_id, "profileDbPath": str(db_path),
    }, indent=2), encoding="utf-8")

    rolled = schema_mode in ("v4", "v5")
    use_five_track_ddl = schema_mode in ("v2", "v4", "v5", "v1_with_v2_ddl", "future_v99")
    seed_five_tracks = schema_mode in ("v2", "v4", "v5", "v1_with_v2_ddl", "future_v99")
    if schema_mode == "v2":
        target_user_version = 2
    elif schema_mode == "v4":
        target_user_version = 4
    elif schema_mode == "v5":
        target_user_version = 5
    elif schema_mode == "v1":
        target_user_version = 0
    elif schema_mode == "v2_with_v1_ddl":
        target_user_version = 2
    elif schema_mode == "v1_with_v2_ddl":
        target_user_version = 0
    elif schema_mode == "future_v99":
        target_user_version = 99
    else:
        raise ValueError(f"Unknown schema_mode: {schema_mode}")

    conn = sqlite3.connect(str(db_path))
    try:
        conn.execute("PRAGMA journal_mode = WAL;")
        conn.executescript(V4_SCHEMA_SQL if rolled else SCHEMA_SQL if use_five_track_ddl else V1_SCHEMA_SQL)
        if schema_mode == "v5":
            conn.executescript("CREATE TABLE town_projects (project_id INTEGER PRIMARY KEY); CREATE TABLE town_gifts (project_id INTEGER);")
        conn.execute(f"PRAGMA user_version = {target_user_version};")
        for slot in range(1, players + 1):
            aid = f"local_slot_{slot:02d}"
            cid = f"local_char_{slot:02d}"
            name = save_checker.SEAT_HERO_NAMES[slot - 1]
            xp_val = rewards["xp"] + 50 if wrong_xp_slot == slot else rewards["xp"]
            bow_xp_val = rewards["bow_xp"] - 10 if wrong_mastery_slot == slot else rewards["bow_xp"]
            safe_x = 180500.0 if foundry_checkpoint_slot == slot else -950.0
            zone = "foundry" if foundry_checkpoint_slot == slot else "emerald_reach"

            eq_rows = []
            primary_uid = ""
            secondary_uid = ""
            armor_map = {"head": "", "chest": "", "gloves": "", "legs": "", "back": ""}
            for idx_eq, (tmpl, eq_slot, qty) in enumerate(sorted(save_checker.EXPECTED_EQUIPPED_ITEMS)):
                uid = str(uuid.uuid4())
                eq_rows.append((uid, tmpl, qty, eq_slot, idx_eq))
                if eq_slot == save_checker.SLOT_PRIMARY:
                    primary_uid = uid
                elif eq_slot == save_checker.SLOT_SECONDARY:
                    secondary_uid = uid
                elif eq_slot == save_checker.SLOT_CHEST:
                    armor_map["chest"] = uid
                elif eq_slot == save_checker.SLOT_LEGS:
                    armor_map["legs"] = uid

            stored_primary_uid = str(uuid.uuid4()) if mismatch_primary_uid_slot == slot else primary_uid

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
                "revision, hp, active_weapon, zone_id, safe_zone, safe_pos_x, safe_pos_y, checkpoint_revision, "
                "primary_weapon_uid, secondary_weapon_uid, armor_slots_json, created_utc, updated_utc) "
                "VALUES (?, ?, ?, ?, '{}', ?, ?, ?, ?, ?, 100, 1, ?, ?, ?, 0.0, 1, ?, ?, ?, ?, ?);",
                (
                    cid, aid, name, name.lower(), rewards["level"], xp_val,
                    rewards["shards"], rewards["salvage"], rewards["revision"],
                    zone, zone, safe_x, stored_primary_uid, secondary_uid,
                    json.dumps(armor_map, separators=(",", ":")), now_utc, now_utc,
                ),
            )

            tracks_to_seed = save_checker.V2_WEAPON_TRACKS if seed_five_tracks else save_checker.V1_WEAPON_TRACKS
            for wtype in tracks_to_seed:
                if omit_mastery_track == (slot, wtype):
                    continue
                if wtype == "bow":
                    m_lvl, m_xp = rewards["bow_mastery"], bow_xp_val
                elif wtype == "spear":
                    m_lvl, m_xp = 1, 0
                elif nonzero_new_mastery_slot is not None and nonzero_new_mastery_slot[0] == slot and nonzero_new_mastery_slot[1] == wtype:
                    m_xp = nonzero_new_mastery_slot[2]
                    m_lvl = save_checker.gear_mastery(m_xp)
                else:
                    m_lvl, m_xp = 1, 0
                conn.execute(
                    "INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES (?, ?, ?, ?);",
                    (cid, wtype, m_lvl, m_xp),
                )

            for uid, tmpl, qty, eq_slot, idx_eq in eq_rows:
                conn.execute(
                    "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, equipped_slot, slot_index) "
                    "VALUES (?, 'equipped', ?, ?, 0, ?, ?, ?);",
                    (uid, cid, tmpl, qty, eq_slot, idx_eq),
                )
            next_slot_index = len(eq_rows)
            for tmpl, rarity, qty in sorted(save_checker.EXPECTED_BAG_ITEMS):
                if not rolled:
                    rarity = max(0, rarity - 1)  # Uncommon arrived with schema 4.
                if omit_gauntlets_slot == slot and tmpl == save_checker.ITEM_BULL_GAUNTLETS:
                    continue
                if omit_coil_slot == slot and tmpl == save_checker.ITEM_FOCUS_COIL:
                    continue
                conn.execute(
                    "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, equipped_slot, slot_index) "
                    "VALUES (?, 'inventory', ?, ?, ?, ?, 0, ?);",
                    (str(uuid.uuid4()), cid, tmpl, rarity, qty, next_slot_index),
                )
                next_slot_index += 1
            if add_unselected_weapon_slot == slot:
                conn.execute(
                    "INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, equipped_slot, slot_index) "
                    "VALUES (?, 'inventory', ?, ?, 0, 1, 0, ?);",
                    (str(uuid.uuid4()), cid, save_checker.ITEM_SHOCK_MAUL, next_slot_index),
                )

            gkey = "ffffffffffffffffffffffffffffffff" if mismatched_grant_key_slot == slot else shared_grant_key
            if omit_receipt_slot != slot:
                conn.execute(
                    "INSERT INTO grant_receipts (character_id, grant_key, action, revision, created_utc) "
                    "VALUES (?, ?, 'award', ?, ?);",
                    (cid, gkey, rewards["revision"], now_utc),
                )

            if rolled:
                conn.execute("INSERT INTO journals (character_id) VALUES (?);", (cid,))
            if slot <= (signature_slots if signature_slots is not None else players if rolled else 0):
                conn.execute("INSERT INTO grant_receipts VALUES (?, ?, 'signature', ?, ?);",
                             (cid, signature_key, rewards["revision"], now_utc))

            conn.execute(
                "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count) "
                "VALUES (?, ?, ?, 'create', '', 1, 0, 0, 0, ?);",
                (now_utc, aid, cid, rewards["starter_items"]),
            )
            if schema_mode != "v1":
                conn.execute("INSERT INTO grant_receipts VALUES (?, ?, 'gain', ?, ?);",
                             (cid, f"kill:{shared_grant_key}", 2, now_utc))
                conn.execute(
                    "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count) "
                    "VALUES (?, ?, ?, 'experience', '', ?, ?, 0, 0, ?);",
                    (now_utc, aid, cid, 2, rewards["xp"], rewards["starter_items"]),
                )
            conn.execute(
                "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count) "
                "VALUES (?, ?, ?, 'award', ?, ?, ?, ?, ?, ?);",
                (now_utc, aid, cid, gkey, rewards["revision"], rewards["xp"], rewards["shards"], rewards["salvage"], rewards["final_items"]),
            )
            if duplicate_audit_slot == slot:
                conn.execute(
                    "INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count) "
                    "VALUES (?, ?, ?, 'award', ?, 4, ?, ?, ?, ?);",
                    (now_utc, aid, cid, gkey, rewards["xp"] * 2, rewards["shards"] * 2, rewards["salvage"] * 2, rewards["final_items"]),
                )

        if drop_index_name:
            conn.execute(f"DROP INDEX {drop_index_name};")
        conn.commit()
        if not leave_unflushed_wal:
            conn.execute("PRAGMA wal_checkpoint(TRUNCATE);")
    finally:
        conn.close()

    if leave_unflushed_wal:
        Path(str(db_path) + "-wal").write_bytes(b"\x00" * 4096)

    return run_dir, tests_root, db_path


class TestCheckBullSave(unittest.TestCase):
    def test_valid_20_profile_run_passes_all_21_checks_with_real_async_latency(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), players=20, broken_mask=3)
            res = save_checker.verify_saved_bull_run(
                run_dir, players=20, expected_lag=60, expected_loss=1,
                profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
            )
            self.assertTrue(res["ok"], [c for c in res["checks"] if not c["ok"]])
            self.assertEqual(res["passed"], 21)
            self.assertEqual(res["total"], 21)

            alp = res["metrics"]["async_late_payment"]
            self.assertEqual(alp["paired_seats"], 20)
            self.assertEqual(alp["distinct_award_ids"], 20)
            self.assertEqual(alp["accept_to_callback_ms_min"], 18.0)
            self.assertEqual(alp["accept_to_callback_ms_max"], 48.0)
            self.assertIn("not pure SQL time", alp["latency_scope"])
            self.assertEqual(alp["late_after_reset_seats"], [])

            sq = res["metrics"]["sqlite"]
            self.assertEqual(sq["schemaVersion"], 2)
            self.assertEqual(sq["expectedMasteryTracks"], 5)
            self.assertEqual(sq["weaponMasteryRows"], 100)
            self.assertEqual(sq["accounts"], 20)
            self.assertEqual(sq["characters"], 20)
            self.assertEqual(sq["sessionsActive"], 0)
            self.assertEqual(sq["totalSalvage"], 60)
            self.assertEqual(sq["totalXp"], 20 * 960)
            self.assertEqual(sq["totalBowXp"], 20 * 220)
            self.assertEqual(sq["totalShards"], 20 * 85)
            self.assertEqual(sq["totalItems"], 200)
            self.assertEqual(sq["bullGauntlets"], 20)
            self.assertEqual(sq["focusCoils"], 20)
            self.assertEqual(sq["grantReceipts"], 20)
            self.assertEqual(sq["auditRows"], 60)

    def test_valid_broken_masks_and_group_sizes(self):
        cases = [
            (1, 0, 960, 180, 65, 1),
            (4, 1, 960, 200, 75, 2),
            (20, 2, 960, 200, 75, 2),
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
                    self.assertEqual(sq["schemaVersion"], 2)
                    self.assertEqual(sq["weaponMasteryRows"], players * 5)
                    self.assertEqual(sq["totalXp"], players * want_xp)
                    self.assertEqual(sq["totalBowXp"], players * want_bow)
                    self.assertEqual(sq["totalShards"], players * want_shards)
                    self.assertEqual(sq["totalSalvage"], players * want_salv)

    def test_schema_4_save_with_signature_receipts(self):
        def check(**kw):
            with tempfile.TemporaryDirectory() as td:
                run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), players=4, **kw)
                res = save_checker.verify_saved_bull_run(
                    run_dir, players=4, expected_lag=60, expected_loss=1,
                    profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
                )
                return res, {c["name"] for c in res["checks"] if not c["ok"]}

        res, failed = check(schema_mode="v4")
        self.assertTrue(res["ok"], [c for c in res["checks"] if not c["ok"]])
        self.assertEqual(res["metrics"]["sqlite"]["schemaVersion"], 4)
        self.assertEqual(res["metrics"]["sqlite"]["grantReceipts"], 4)
        res, failed = check(schema_mode="v5")
        self.assertTrue(res["ok"], [c for c in res["checks"] if not c["ok"]])
        self.assertEqual(res["metrics"]["sqlite"]["schemaVersion"], 5)
        # A schema 4 save from before signature receipts is still a good one.
        self.assertEqual(check(schema_mode="v4", signature_slots=0)[1], set())
        for kw in (
            {"schema_mode": "v4", "signature_slots": 3},
            {"schema_mode": "v4", "signature_key": "signature:12"},
            {"schema_mode": "v2", "signature_slots": 4},
        ):
            with self.subTest(kw=kw):
                self.assertIn("sqlite_receipts_revisions_audit", check(**kw)[1])
        self.assertIn("sqlite_items_and_reward_gear", check(schema_mode="v4", omit_gauntlets_slot=2)[1])

    def test_v2_five_track_and_fail_closed_v1_migration_checks(self):
        # 1. Unmigrated v1 DB (user_version=0, spear+bow only) MUST fail closed under default strict v2 mode.
        with tempfile.TemporaryDirectory() as td:
            run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), players=4, schema_mode="v1")
            res = save_checker.verify_saved_bull_run(
                run_dir, players=4, expected_lag=60, expected_loss=1,
                profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
            )
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("sqlite_backup_and_integrity", failed)
            self.assertIn("sqlite_profiles_and_mastery", failed)

            # With explicit allow_legacy_v1=True, a clean archived v1 fixture is accepted.
            legacy_res = save_checker.verify_saved_bull_run(
                run_dir, players=4, expected_lag=60, expected_loss=1,
                profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
                allow_legacy_v1=True,
            )
            self.assertTrue(legacy_res["ok"], [c for c in legacy_res["checks"] if not c["ok"]])
            self.assertEqual(legacy_res["metrics"]["sqlite"]["weaponMasteryRows"], 8)

        # 2. Half-migrated / inconsistent schema versions MUST fail closed even if allow_legacy_v1=True.
        for bad_mode in ("v2_with_v1_ddl", "v1_with_v2_ddl", "future_v99"):
            with self.subTest(bad_mode=bad_mode):
                with tempfile.TemporaryDirectory() as td:
                    run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), players=4, schema_mode=bad_mode)
                    for legacy_flag in (False, True):
                        res = save_checker.verify_saved_bull_run(
                            run_dir, players=4, expected_lag=60, expected_loss=1,
                            profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
                            allow_legacy_v1=legacy_flag,
                        )
                        self.assertFalse(res["ok"])
                        failed = {c["name"] for c in res["checks"] if not c["ok"]}
                        self.assertIn("sqlite_backup_and_integrity", failed)

        # 3. Missing new tracks, unexpected XP on untouched tracks, unselected Part 8 weapon, missing index, UID mismatch.
        v2_fault_cases = [
            ({"omit_mastery_track": (2, "maul")}, "sqlite_profiles_and_mastery"),
            ({"omit_mastery_track": (3, "pulse")}, "sqlite_profiles_and_mastery"),
            ({"omit_mastery_track": (4, "mender")}, "sqlite_profiles_and_mastery"),
            ({"nonzero_new_mastery_slot": (2, "mender", 40)}, "sqlite_profiles_and_mastery"),
            ({"add_unselected_weapon_slot": 1}, "sqlite_items_and_reward_gear"),
            ({"drop_index_name": "idx_items_equipped_slot"}, "sqlite_backup_and_integrity"),
            ({"mismatch_primary_uid_slot": 3}, "sqlite_items_and_reward_gear"),
        ]
        for kw, expect_fail in v2_fault_cases:
            with self.subTest(kw=kw):
                with tempfile.TemporaryDirectory() as td:
                    run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), players=4, **kw)
                    res = save_checker.verify_saved_bull_run(
                        run_dir, players=4, expected_lag=60, expected_loss=1,
                        profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
                    )
                    self.assertFalse(res["ok"])
                    failed = {c["name"] for c in res["checks"] if not c["ok"]}
                    self.assertIn(expect_fail, failed)

    def test_true_late_payment_after_reset_passes_while_post_reset_accept_fails(self):
        # Legitimate late payment: accepted before reset, committed+published after reset with sameLife=0.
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
            self.assertGreaterEqual(res["metrics"]["async_late_payment"]["accept_to_callback_ms_max"], 70.0)

        # Illegitimate acceptance AFTER wreck reset must fail both server_salvage_claims and async_late_payment_correctness.
        with tempfile.TemporaryDirectory() as td:
            run_dir, tests_root, _db = write_saved_bull_fixture(
                Path(td), players=20, broken_mask=3, accepted_after_reset_seat=19
            )
            res = save_checker.verify_saved_bull_run(
                run_dir, players=20, expected_lag=60, expected_loss=1,
                profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
            )
            self.assertFalse(res["ok"])
            failed = {c["name"] for c in res["checks"] if not c["ok"]}
            self.assertIn("server_salvage_claims", failed)
            self.assertIn("async_late_payment_correctness", failed)

    def test_fails_on_missing_async_events_zero_latency_bad_order_ids_stage_or_same_life(self):
        fault_cases = [
            {"omit_award_accepted_seat": 4},
            {"omit_award_committed_seat": 5},
            {"zero_latency_seat": 6},
            {"swap_accept_commit_order_seat": 7},
            {"mismatch_award_id_seat": 8},
            {"duplicate_award_id_seat": 9},
            {"omit_post_commit_stage_seat": 10},
            {"wrong_same_life_seat": 11},
        ]
        for kw in fault_cases:
            with self.subTest(kw=kw):
                with tempfile.TemporaryDirectory() as td:
                    run_dir, tests_root, _db = write_saved_bull_fixture(Path(td), **kw)
                    res = save_checker.verify_saved_bull_run(
                        run_dir, players=20, expected_lag=60, expected_loss=1,
                        profile_tests_root=tests_root, strict_sockets=True, strict_logs=True,
                    )
                    self.assertFalse(res["ok"])
                    failed = {c["name"] for c in res["checks"] if not c["ok"]}
                    self.assertIn("async_late_payment_correctness", failed)

    def test_no_default_for_unreported_owner_tracks(self):
        with tempfile.TemporaryDirectory() as td:
            run_dir, tests_root, _db = write_saved_bull_fixture(Path(td))
            client = run_dir / "client3.jsonl"
            rows = [json.loads(line) for line in client.read_text(encoding="utf-8").splitlines()]
            post = next(e for e in rows if e.get("ev") == "profile_progress" and e.get("stage") == "post_claim")
            for field in ("maulXp", "maulMastery", "pulseXp", "pulseMastery", "menderXp", "menderMastery"):
                with self.subTest(field=field):
                    saved = post.pop(field)
                    client.write_text("\n".join(json.dumps(e) for e in rows) + "\n", encoding="utf-8")
                    result = save_checker.verify_saved_bull_run(
                        run_dir, players=20, expected_lag=60, expected_loss=1, profile_tests_root=tests_root,
                        strict_sockets=True, strict_logs=True,
                    )
                    self.assertEqual({e["name"] for e in result["checks"] if not e["ok"]}, {"owner_progress_and_privacy"})
                    post[field] = saved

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

            res2 = save_checker.verify_saved_bull_run(
                run_dir, players=20, expected_lag=60, expected_loss=1,
                profile_test_id="../Local", profile_tests_root=tests_root,
                strict_sockets=True, strict_logs=True,
            )
            self.assertFalse(res2["ok"])
            failed2 = {c["name"] for c in res2["checks"] if not c["ok"]}
            self.assertIn("sqlite_backup_and_integrity", failed2)

    @mock.patch.multiple(bull_checker, **bull_fixtures.RECORDED_HEALTH)
    def test_pre_fix_redrock_saved20_a_exposes_missing_async_and_track_telemetry(self):
        run_dir = find_repo_saved_run()
        if run_dir is None:
            self.skipTest("results/redrock-saved20-a not present")

        # This old capture predates both per-write timing and explicit owner fields for the new tracks.
        missing_events = {"async_late_payment_correctness", "profile_onboarding_and_staging", "owner_progress_and_privacy"}
        strict_res = save_checker.verify_saved_bull_run(
            run_dir, players=20, expected_lag=60, expected_loss=1,
            strict_sockets=True, strict_logs=True,
        )
        self.assertFalse(strict_res["ok"])
        strict_failed = {c["name"] for c in strict_res["checks"] if not c["ok"]}
        self.assertEqual(
            strict_failed,
            missing_events | {"sqlite_backup_and_integrity", "sqlite_profiles_and_mastery", "sqlite_receipts_revisions_audit"},
        )

        # Legacy mode relaxes the database format only. It cannot supply missing client observations.
        legacy_res = save_checker.verify_saved_bull_run(
            run_dir, players=20, expected_lag=60, expected_loss=1,
            strict_sockets=True, strict_logs=True, allow_legacy_v1=True,
        )
        self.assertFalse(legacy_res["ok"])
        self.assertEqual(legacy_res["passed"], 21 - len(missing_events))
        self.assertEqual(legacy_res["total"], 21)
        legacy_failed = {c["name"] for c in legacy_res["checks"] if not c["ok"]}
        self.assertEqual(legacy_failed, missing_events)


if __name__ == "__main__":
    unittest.main()
