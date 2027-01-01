"""Two-phase desktop UE 5.9 network integration check for Calyx local profiles (schema v7 / 5 tracks).

Runs on a real private loopback dedicated server via scripts/local_runtime.py using an isolated
test database under Saved/ProfileTests/<uniqueAlphanumericID>/Reach.sqlite (never touches any
user profile DB or external service):

- Phase 1: Two local players open distinct slots (1 & 2), verify slot-lock rejection and duplicate
  name case-variant collision, create distinct Seekers (supporting Ready or Playing create transition),
  verify public outfit vs owner-only private state, receive explicit non-combat server fixture awards
  (bellow_bull + idempotent duplicate GrantKey replay + hound + fanear for ForgeVisor), verify live
  authoritative combat damage resolution against ACalyxTrainingDummy increasing strictly across
  baseline -> equipped gear -> socketed FocusCoil, verify local-only preview & cancel rollback,
  confirm distinct gear on both players (Slot 1 ForgeVisor/BullGauntlets/HoundMantle/Secondary Bow+FocusCoil
  vs Slot 2 hidden ReedCrown/CopperGuards/ReedCharm/Primary Spear), verify authoritative server + owner
  sign-out (consistent with ACalyxCharacter::IsNetRelevantFor excluding non-playing peers) and fresh
  remote peer reacquisition on re-entry, settle at distinct grounded Reach checkpoints with distinct
  active weapon slots (1 vs 0), and leave for clean server shutdown.
- Between phases & Phase 2: Reads committed SQLite rows on an isolated read-only snapshot copy for
  BOTH Slot 1 and Slot 2 (strict schema v7 user_version=7, all 5 weapon_mastery tracks, exact shards,
  XP, mastery, salvage, revision, checkpoint positions, vitals accounting for natural out-of-combat
  stamina regeneration, active_weapon slot index 0/1, distinct equipped gear, zero unselected Part 8
  weapons, and exact stable item UUIDs/slots/coils), restarts a fresh dedicated server on the SAME
  -CalyxProfileTest=<id> (zero award fixtures), cross-verifies Phase 1 -> SQLite -> Phase 2
  restoration for both slots, then launches Late Observer (Slot 3, optionally rendered at 1280x720
  offscreen with --render) to verify persisted worn ForgeVisor vs hidden-via-flag transition backed
  by USeekerAppearanceComponent, distinct gear on both peers, owner-only privacy, and live
  wardrobe/style/weapon updates (and SQLite persistence of hidden-yet-equipped ForgeVisor).
- Grouped mode (--grouped): Runs ALL independent client worlds (Role 1 main, Role 2 guest 1, and
  true late-joining Role 3 guest 2 spawned only after ready_for_late_observer) inside ONE headless
  process via HuntClientGroup (2 UE processes total per phase instead of 3-4) for low Windows commit
  memory headroom, preserving every assertion, server restart, late join, and SQLite check.
"""
import argparse
import ipaddress
import json
import math
import os
from pathlib import Path
import re
import socket
import sqlite3
import sys
import time

try:
    from local_runtime import ROOT, LocalRuntime
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
    from local_runtime import ROOT, LocalRuntime

LATE_OBSERVER_TOKEN = "PROFILECHECK MILESTONE phase=2 ready_for_late_observer"
FIXTURE_BANNER = "PROFILECHECK SERVER FIXTURE [NON-COMBAT TEST ONLY]"
IDEMPOTENT_TOKEN = "PROFILECHECK SERVER MILESTONE phase=1 idempotent_replay_verified"
FANEAR_AWARD_TOKEN = "PROFILECHECK SERVER MILESTONE phase=1 fanear_award_committed"
COMBAT_SCALING_RE = re.compile(
    r"PROFILECHECK SERVER MILESTONE phase=1 combat_damage_scaling_verified baseline=(\d+) equipped=(\d+) coiled=(\d+)"
)
SERVER_SIGNOUT_TOKEN = "PROFILECHECK SERVER MILESTONE phase=1 slot1_signed_out slot=0 playing=0 step=Choose"
SERVER_RELOG_TOKEN = "PROFILECHECK SERVER MILESTONE phase=1 slot1_relogged"
GROUP_GUEST1_TOKEN = "HuntClientGroup: launched guest 1/1"
GROUP_GUEST2_LATE_TOKEN = "HuntClientGroup: launched guest 2/2"
WARDROBE_SHOT = "wardrobe_late_observer.png"
SNAPSHOT_RE = re.compile(r"PROFILECHECK SNAPSHOT phase=(\d+) slot=(\d+) (\{.*\})\s*$")

# Stable ECalItem / ECalSlot IDs from CalyxProfileTypes.h
ITEM_ARC_SPEAR = 1
ITEM_HUNTER_BOW = 2
ITEM_REED_CROWN = 3
ITEM_FORGE_VISOR = 4
ITEM_COPPER_GUARDS = 7
ITEM_BULL_GAUNTLETS = 8
ITEM_REED_CHARM = 11
ITEM_HOUND_MANTLE = 12
ITEM_FOCUS_COIL = 13
ITEM_SHOCK_MAUL = 18
ITEM_PULSE_STAFF = 19
ITEM_MENDER_STAFF = 20
UNSELECTED_PART8_WEAPONS = frozenset({ITEM_SHOCK_MAUL, ITEM_PULSE_STAFF, ITEM_MENDER_STAFF})

SLOT_PRIMARY = 1
SLOT_SECONDARY = 2
SLOT_BOW = SLOT_SECONDARY
SLOT_HEAD = 3
SLOT_GLOVES = 5
SLOT_BACK = 7

EXPECTED_SCHEMA_VERSION = 7
V2_WEAPON_TRACKS = ("spear", "bow", "maul", "pulse", "mender")


def _read_text(path):
    return path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""


def _wait_port_free(port, timeout=15.0):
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


def _common_flags(test_id, lag):
    flags = [
        "-notracethreading",
        "-CalyxProfiles",
        "-CalyxLocalGuests",
        f"-CalyxProfileTest={test_id}",
    ]
    if lag:
        flags.append(f"-PktLag={lag}")
    return flags


def _verify_loopback_only_endpoints(out):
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


def _parse_server_snapshots(server_log_path, expected_phase):
    snaps = {}
    for line in _read_text(server_log_path).splitlines():
        m = SNAPSHOT_RE.search(line)
        if not m:
            continue
        phase, slot, raw_json = int(m.group(1)), int(m.group(2)), m.group(3)
        if phase == expected_phase:
            snaps[slot] = json.loads(raw_json)
    return snaps


def _normalize_items(items_list):
    return {
        item["uid"].lower(): (
            int(item["kind"]),
            int(item["slot"]),
            int(item["qty"]),
            tuple(int(c) for c in item["coils"]),
            int(item["quality"]),
            item["roll"],
        )
        for item in items_list
    }


def _equipped_by_slot(items_list):
    return {int(item["slot"]): item for item in items_list if int(item["slot"]) > 0}


def _read_sqlite_slots_readonly(db_file, snapshot_dir, slots=(1, 2)):
    """Read from a verified, consistent SQLite v3 snapshot including committed WAL records."""
    from profile_backup import backup_database
    snapshot_dir.mkdir(parents=True, exist_ok=True)
    snap_db = snapshot_dir / "Reach.sqlite"
    backup_database(db_file, snap_db)
    conn = sqlite3.connect(snap_db.resolve().as_uri() + "?mode=ro", uri=True)
    result = {}
    try:
        cur = conn.cursor()
        uv_row = cur.execute("PRAGMA user_version;").fetchone()
        user_version = int(uv_row[0]) if uv_row and uv_row[0] is not None else 0
        ddl_row = cur.execute(
            "SELECT sql FROM sqlite_master WHERE type = 'table' AND name = 'weapon_mastery';"
        ).fetchone()
        mastery_ddl = str(ddl_row[0]) if ddl_row and ddl_row[0] is not None else ""
        if user_version != EXPECTED_SCHEMA_VERSION or not all(f"'{w}'" in mastery_ddl for w in V2_WEAPON_TRACKS):
            raise SystemExit(
                f"SQLite snapshot is not migrated to v{EXPECTED_SCHEMA_VERSION} five-track schema "
                f"(user_version={user_version})"
            )

        for slot in slots:
            acct = cur.execute("SELECT id FROM accounts WHERE local_slot = ?;", (slot,)).fetchone()
            if not acct:
                raise SystemExit(f"SQLite snapshot missing account row for slot {slot}")
            account_id = acct[0]

            ch = cur.execute(
                "SELECT id, name, appearance_json, xp, shards, salvage, revision, "
                "hp, stamina, active_weapon, safe_pos_x, safe_pos_y, safe_pos_z, checkpoint_revision "
                "FROM characters WHERE account_id = ?;",
                (account_id,),
            ).fetchone()
            if not ch:
                raise SystemExit(f"SQLite snapshot missing character row for slot {slot}")

            (
                char_id, name, appearance_json, xp, shards, salvage, rev,
                hp, stamina, active_weapon, sx, sy, sz, cp_rev,
            ) = ch
            if active_weapon not in (0, 1):
                raise SystemExit(f"SQLite snapshot invalid active_weapon slot index on slot {slot}: {active_weapon}")

            mastery_rows = cur.execute(
                "SELECT weapon_type, level, xp FROM weapon_mastery WHERE character_id = ?;",
                (char_id,),
            ).fetchall()
            mastery = {}
            for wtype, mlvl, mxp in mastery_rows:
                if wtype not in V2_WEAPON_TRACKS or not (1 <= int(mlvl) <= 20) or int(mxp) < 0:
                    raise SystemExit(
                        f"SQLite snapshot invalid weapon_mastery row on slot {slot}: ({wtype!r}, {mlvl}, {mxp})"
                    )
                mastery[wtype] = int(mxp)
            if set(mastery.keys()) != set(V2_WEAPON_TRACKS):
                raise SystemExit(
                    f"SQLite snapshot missing v2 weapon_mastery tracks on slot {slot}: got={sorted(mastery.keys())}"
                )

            items = []
            for uid, owner_type, template_id, qty, coils_json, equipped_slot, rarity, roll in cur.execute(
                "SELECT uid, owner_type, template_id, quantity, coils_json, equipped_slot, rarity, roll "
                "FROM items WHERE owner_id = ?;",
                (char_id,),
            ).fetchall():
                expected_owner = "equipped" if equipped_slot > 0 else "inventory"
                if owner_type != expected_owner:
                    raise SystemExit(
                        f"SQLite item owner_type mismatch on slot {slot} uid={uid}: {owner_type} vs slot={equipped_slot}"
                    )
                items.append({
                    "uid": uid,
                    "kind": int(template_id),
                    "slot": int(equipped_slot),
                    "qty": int(qty),
                    "coils": json.loads(coils_json),
                    "quality": int(rarity),
                    "roll": roll,
                })

            result[slot] = {
                "schemaVersion": user_version,
                "name": name,
                "appearance": json.loads(appearance_json),
                "xp": int(xp),
                "spearXp": mastery["spear"],
                "bowXp": mastery["bow"],
                "maulXp": mastery["maul"],
                "pulseXp": mastery["pulse"],
                "menderXp": mastery["mender"],
                "shards": int(shards),
                "salvage": int(salvage),
                "rev": int(rev),
                "hp": int(hp),
                "stamina": float(stamina),
                "weapon": int(active_weapon),
                "pos": [float(sx), float(sy), float(sz)],
                "checkpointRev": int(cp_rev),
                "items": items,
            }
    finally:
        conn.close()
    return result


def _dist2d(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


def _verify_persistence_triad(p1_snaps, sql_p1, p2_snaps, plain_loot=False):
    """Compare Phase 1 server snapshot -> committed SQLite rows -> Phase 2 restored server snapshot for Slots 1 & 2."""
    for slot in (1, 2):
        if slot not in p1_snaps or slot not in sql_p1 or slot not in p2_snaps:
            raise SystemExit(f"Missing persistence snapshot for slot {slot} (p1={list(p1_snaps)} sql={list(sql_p1)} p2={list(p2_snaps)})")
        s1, sq, s2 = p1_snaps[slot], sql_p1[slot], p2_snaps[slot]

        for field in ("name", "xp", "spearXp", "bowXp", "shards", "salvage", "rev", "hp", "weapon"):
            if not (s1[field] == sq[field] == s2[field]):
                raise SystemExit(
                    f"Slot {slot} field '{field}' drifted across restart: phase1={s1[field]!r} sql={sq[field]!r} phase2={s2[field]!r}"
                )
        for track_field in ("maulXp", "pulseXp", "menderXp"):
            v1 = int(s1.get(track_field, 0))
            v2 = int(s2.get(track_field, 0))
            if not (v1 == sq[track_field] == v2):
                raise SystemExit(
                    f"Slot {slot} mastery field '{track_field}' drifted across restart: phase1={v1!r} sql={sq[track_field]!r} phase2={v2!r}"
                )

        if sq["checkpointRev"] < 1:
            raise SystemExit(f"Slot {slot} SQLite checkpoint_revision was not saved ({sq['checkpointRev']})")
        if not (1 <= sq["hp"] <= 100):
            raise SystemExit(f"Slot {slot} invalid persisted HP {sq['hp']}")

        # Account for natural out-of-combat stamina regeneration toward 100.0 across save/load.
        for label, val in (("phase1", s1["stamina"]), ("sql", sq["stamina"]), ("phase2", s2["stamina"])):
            if not (0.0 <= val <= 100.05):
                raise SystemExit(f"Slot {slot} out-of-range {label} stamina={val}")
        if sq["stamina"] < s1["stamina"] - 1.0 or s2["stamina"] < sq["stamina"] - 1.0:
            raise SystemExit(
                f"Slot {slot} stamina regressed across restart: p1={s1['stamina']} sql={sq['stamina']} p2={s2['stamina']}"
            )

        # Checkpoint positions (allowing minor ground-snap Z tolerance from ResolveSafeGround).
        if _dist2d(s1["pos"], sq["pos"]) > 25.0 or abs(s1["pos"][2] - sq["pos"][2]) > 40.0:
            raise SystemExit(f"Slot {slot} SQLite safe_pos {sq['pos']} != Phase 1 pos {s1['pos']}")
        if _dist2d(sq["pos"], s2["pos"]) > 25.0 or abs(sq["pos"][2] - s2["pos"][2]) > 40.0:
            raise SystemExit(f"Slot {slot} Phase 2 restored pos {s2['pos']} != SQLite safe_pos {sq['pos']}")

        # Exact stable item UUIDs, template kinds, equipped slots, quantities, and coils.
        i1, iq, i2 = _normalize_items(s1["items"]), _normalize_items(sq["items"]), _normalize_items(s2["items"])
        if not (i1 == iq == i2):
            raise SystemExit(f"Slot {slot} stable item set drifted across restart:\np1={i1}\nsql={iq}\np2={i2}")

        # The dice may hand out any weapon, so only plain loot can promise that there are no others.
        rolled = [it for it in sq["items"] if it["roll"]]
        if bool(rolled) != (slot == 1 and not plain_loot):
            raise SystemExit(f"Slot {slot} has {len(rolled)} rolled pieces with {'plain' if plain_loot else 'rolled'} loot")
        unselected = [it for it in sq["items"] if it["kind"] in UNSELECTED_PART8_WEAPONS and not it["roll"]]
        if unselected:
            raise SystemExit(f"Slot {slot} has unexpected unselected Part 8 weapon items: {unselected}")

    # Distinct active weapon slots & distinct non-default checkpoints for Slot 1 vs Slot 2.
    if sql_p1[1]["weapon"] != 1 or sql_p1[2]["weapon"] != 0:
        raise SystemExit(f"Expected distinct persisted active weapon slots (slot1=Secondary(1), slot2=Primary(0)), got {sql_p1[1]['weapon']}, {sql_p1[2]['weapon']}")
    if sql_p1[1]["shards"] <= 0 or sql_p1[2]["shards"] != 0:
        raise SystemExit(f"Unexpected persisted shards: slot1={sql_p1[1]['shards']} slot2={sql_p1[2]['shards']}")
    if _dist2d(sql_p1[1]["pos"], sql_p1[2]["pos"]) < 200.0:
        raise SystemExit(f"Expected distinct checkpoints for Slot 1 and Slot 2, got {sql_p1[1]['pos']} vs {sql_p1[2]['pos']}")
    if _dist2d(sql_p1[1]["pos"], (-950.0, 0.0, 95.0)) < 100.0:
        raise SystemExit(f"Slot 1 checkpoint stayed at default spawn: {sql_p1[1]['pos']}")

    # Distinct persisted armor & headgear across Slot 1 vs Slot 2 (ForgeVisor visible vs ReedCrown hidden).
    eq1 = _equipped_by_slot(sql_p1[1]["items"])
    eq2 = _equipped_by_slot(sql_p1[2]["items"])
    if (
        sql_p1[1]["appearance"].get("hideHelmet", False)
        or eq1.get(SLOT_PRIMARY, {}).get("kind") != ITEM_ARC_SPEAR
        or eq1.get(SLOT_SECONDARY, {}).get("kind") != ITEM_HUNTER_BOW
        or eq1.get(SLOT_HEAD, {}).get("kind") != ITEM_FORGE_VISOR
        or eq1.get(SLOT_GLOVES, {}).get("kind") != ITEM_BULL_GAUNTLETS
        or eq1.get(SLOT_BACK, {}).get("kind") != ITEM_HOUND_MANTLE
        or ITEM_FOCUS_COIL not in eq1.get(SLOT_SECONDARY, {}).get("coils", [])
    ):
        raise SystemExit(
            f"Slot 1 persisted gear/visor/coil mismatch in Phase 1 SQLite: eq={eq1} look={sql_p1[1]['appearance']}"
        )
    if (
        not sql_p1[2]["appearance"].get("hideHelmet", False)
        or eq2.get(SLOT_PRIMARY, {}).get("kind") != ITEM_ARC_SPEAR
        or eq2.get(SLOT_SECONDARY, {}).get("kind") != ITEM_HUNTER_BOW
        or eq2.get(SLOT_HEAD, {}).get("kind") != ITEM_REED_CROWN
        or eq2.get(SLOT_GLOVES, {}).get("kind") != ITEM_COPPER_GUARDS
        or eq2.get(SLOT_BACK, {}).get("kind") != ITEM_REED_CHARM
    ):
        raise SystemExit(
            f"Slot 2 persisted distinct gear/hidden-headgear mismatch in Phase 1 SQLite: eq={eq2} look={sql_p1[2]['appearance']}"
        )
    for slot_id in (SLOT_HEAD, SLOT_GLOVES, SLOT_BACK):
        if eq1[slot_id]["kind"] == eq2[slot_id]["kind"]:
            raise SystemExit(f"Expected distinct persisted gear in slot {slot_id}: slot1={eq1[slot_id]} slot2={eq2[slot_id]}")

    print(
        f"Verified exact Phase 1 -> SQLite v3 (5 mastery tracks) -> Phase 2 persistence & distinct gear for both slots: "
        f"slot1(shards={sql_p1[1]['shards']}, activeSlot=1[Secondary:Bow+FocusCoil], head=ForgeVisor[shown], gloves=BullGauntlets, back=HoundMantle, items={len(sql_p1[1]['items'])}, pos={sql_p1[1]['pos']}), "
        f"slot2(shards={sql_p1[2]['shards']}, activeSlot=0[Primary:Spear], head=ReedCrown[hidden], gloves=CopperGuards, back=ReedCharm, items={len(sql_p1[2]['items'])}, pos={sql_p1[2]['pos']})",
        flush=True,
    )


def _has_bad_log_line(text):
    return any(
        bad in text
        for bad in (
            "Ensure condition failed",
            "LogCalyx: Error",
            "PROFILECHECK FAIL",
            "PROFILECHECK SERVER FAIL",
            "Fatal error:",
        )
    )


def _collect_logs(out, phase, expected_roles, expect_fixture, grouped=False):
    checks = {}
    for path in sorted(out.glob("*.log")):
        text = _read_text(path)
        for line in text.splitlines():
            if any(
                key in line
                for key in (
                    "PROFILECHECK ",
                    "HuntClientGroup: ",
                    "LogCalyx: Error",
                    "Ensure condition failed",
                    "Fatal error:",
                )
            ):
                if "PROFILECHECK SNAPSHOT " not in line:
                    print(f"[phase{phase}]", path.stem, line.split("LogCalyx: ")[-1], flush=True)

        bad = _has_bad_log_line(text)
        if path.stem == "server":
            passed = (f"PROFILECHECK SERVER PASS phase={phase}" in text) and not bad
            if expect_fixture:
                combat_match = COMBAT_SCALING_RE.search(text)
                combat_ok = False
                if combat_match:
                    base_dmg, eq_dmg, coil_dmg = (int(combat_match.group(i)) for i in (1, 2, 3))
                    combat_ok = 0 < base_dmg < eq_dmg < coil_dmg
                if (
                    FIXTURE_BANNER not in text
                    or IDEMPOTENT_TOKEN not in text
                    or FANEAR_AWARD_TOKEN not in text
                    or not combat_ok
                    or SERVER_SIGNOUT_TOKEN not in text
                    or SERVER_RELOG_TOKEN not in text
                ):
                    passed = False
            else:
                if FIXTURE_BANNER in text:
                    passed = False
            checks["server"] = passed
        elif grouped and path.stem == "profiles":
            # In grouped mode all client worlds share profiles.log: verify EVERY role pass,
            # group completion, zero failures anywhere in the shared log, and true late-join ordering.
            for role in expected_roles:
                checks[f"role{role}"] = (f"PROFILECHECK PASS phase={phase} role={role}" in text) and not bad
            checks["group_pass"] = (f"PROFILECHECK GROUP PASS phase={phase} roles={len(expected_roles)}" in text) and not bad
            checks["guest1_launched"] = (GROUP_GUEST1_TOKEN in text) and not bad
            if phase == 2:
                idx_ready = text.find(LATE_OBSERVER_TOKEN)
                idx_guest2 = text.find(GROUP_GUEST2_LATE_TOKEN)
                checks["late_join_order"] = (idx_ready >= 0 and idx_guest2 > idx_ready) and not bad
        else:
            role_num = path.stem.replace("profile", "")
            checks[path.stem] = (f"PROFILECHECK PASS phase={phase} role={role_num}" in text) and not bad

    if grouped:
        required_keys = {"server", "group_pass", "guest1_launched"} | {f"role{r}" for r in expected_roles}
        if phase == 2:
            required_keys.add("late_join_order")
        return checks, required_keys.issubset(checks.keys()) and all(checks.values())

    expected_count = 1 + len(expected_roles)
    return checks, len(checks) == expected_count and all(checks.values())


def run_phase1(out, test_id, lag, grouped=False, plain_loot=False):
    out.mkdir(parents=True, exist_ok=False)
    print(f"[phase1] Report: {out} (grouped={grouped})", flush=True)

    headless = [
        "-nullrhi",
        "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0",
        *_common_flags(test_id, lag),
    ]

    with LocalRuntime(out, drawn=0, plain=2 if grouped else 4) as rt:
        _wait_port_free(rt.port)
        server = rt.start(
            "server",
            [
                "/Game/Calyx/Clearing",
                "-server",
                *(["-CalyxPlainLoot"] if plain_loot else []),
                f"-port={rt.port}",
                "-CalyxProfileCheck=1",
                *headless,
            ],
        )
        rt.until(
            lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
            60,
            "No loopback server in phase 1",
        )
        if server.poll() is not None:
            raise RuntimeError(f"Phase 1 server stopped early. Check {out / 'server.log'}")

        server_log = out / "server.log"

        if grouped:
            group_proc = rt.start(
                "profiles",
                [
                    f"127.0.0.1:{rt.port}",
                    "-game",
                    "-CalyxProfileGroup",
                    "-CalyxProfilePhase=1",
                    *headless,
                ],
            )
            group_log = out / "profiles.log"

            def done():
                if "PROFILECHECK SERVER FAIL" in _read_text(server_log):
                    return True
                if "PROFILECHECK FAIL" in _read_text(group_log):
                    return True
                if group_proc.poll() is not None and group_proc.returncode != 0:
                    return True
                if server.poll() is not None:
                    return group_proc.poll() is not None or server.returncode != 0
                return False

            rt.until(done, 150, f"Phase 1 (grouped) did not finish in time, check {out}")
            complete = server.poll() == 0 and group_proc.poll() == 0
        else:
            players = [
                (
                    role,
                    rt.start(
                        f"profile{role}",
                        [
                            f"127.0.0.1:{rt.port}",
                            "-game",
                            f"-CalyxProfileCheckRole={role}",
                            "-CalyxProfilePhase=1",
                            *headless,
                        ],
                    ),
                )
                for role in (1, 2)
            ]

            def done():
                if "PROFILECHECK SERVER FAIL" in _read_text(server_log):
                    return True
                for role, proc in players:
                    if proc.poll() is not None:
                        text = _read_text(out / f"profile{role}.log")
                        if proc.returncode != 0 or not text or "PROFILECHECK FAIL" in text:
                            return True
                if server.poll() is not None:
                    return all(proc.poll() is not None for _, proc in players) or server.returncode != 0
                return False

            rt.until(done, 145, f"Phase 1 did not finish in time, check {out}")
            complete = server.poll() == 0 and all(proc.poll() == 0 for _, proc in players)

    _verify_loopback_only_endpoints(out)
    checks, logs_ok = _collect_logs(out, phase=1, expected_roles=(1, 2), expect_fixture=True, grouped=grouped)
    if not complete or not logs_ok:
        raise SystemExit(
            f"Profile check Phase 1 failed. Complete={complete} Results={checks}. See {out}"
        )
    snaps = _parse_server_snapshots(out / "server.log", expected_phase=1)
    if 1 not in snaps or 2 not in snaps:
        raise SystemExit(f"Phase 1 server log missing slot snapshots (got {list(snaps)}). See {out}")
    print(f"[phase1] Passed: {out}", flush=True)
    return snaps


def run_phase2(out, test_id, lag, render, grouped=False, plain_loot=False):
    out.mkdir(parents=True, exist_ok=False)
    run_started = time.time()
    print(f"[phase2] Report: {out} (grouped={grouped})", flush=True)

    headless = [
        "-nullrhi",
        "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0",
        *_common_flags(test_id, lag),
    ]
    rendered = [
        "-RenderOffscreen",
        "-windowed",
        "-ForceRes",
        "-ResX=1280",
        "-ResY=720",
        f"-CalyxProfileShots={out}",
        "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
        *_common_flags(test_id, lag),
    ]
    if render:
        print("[phase2] Render capture enabled on late observer profile3 (1280x720 offscreen)", flush=True)

    with LocalRuntime(out, drawn=int(render), plain=(2 if grouped else 4) - int(render)) as rt:
        _wait_port_free(rt.port)
        server = rt.start(
            "server",
            [
                "/Game/Calyx/Clearing",
                "-server",
                *(["-CalyxPlainLoot"] if plain_loot else []),
                f"-port={rt.port}",
                "-CalyxProfileCheck=2",
                *headless,
            ],
        )
        rt.until(
            lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
            60,
            "No loopback server in phase 2",
        )
        if server.poll() is not None:
            raise RuntimeError(f"Phase 2 server stopped early. Check {out / 'server.log'}")

        server_log = out / "server.log"

        if grouped:
            group_proc = rt.start(
                "profiles",
                [
                    f"127.0.0.1:{rt.port}",
                    "-game",
                    "-CalyxProfileGroup",
                    "-CalyxProfilePhase=2",
                    *headless,
                ],
            )
            group_log = out / "profiles.log"

            def done():
                if "PROFILECHECK SERVER FAIL" in _read_text(server_log):
                    return True
                if "PROFILECHECK FAIL" in _read_text(group_log):
                    return True
                if group_proc.poll() is not None and group_proc.returncode != 0:
                    return True
                if server.poll() is not None:
                    return group_proc.poll() is not None or server.returncode != 0
                return False

            rt.until(done, 145, f"Phase 2 (grouped) did not finish in time, check {out}")
            complete = server.poll() == 0 and group_proc.poll() == 0
        else:
            p1 = rt.start(
                "profile1",
                [
                    f"127.0.0.1:{rt.port}",
                    "-game",
                    "-CalyxProfileCheckRole=1",
                    "-CalyxProfilePhase=2",
                    *headless,
                ],
            )
            p2 = rt.start(
                "profile2",
                [
                    f"127.0.0.1:{rt.port}",
                    "-game",
                    "-CalyxProfileCheckRole=2",
                    "-CalyxProfilePhase=2",
                    *headless,
                ],
            )

            c1_log = out / "profile1.log"
            c2_log = out / "profile2.log"

            def ready_for_late_observer():
                if server.poll() is not None or p1.poll() is not None or p2.poll() is not None:
                    return True
                if "PROFILECHECK SERVER FAIL" in _read_text(server_log):
                    return True
                if "PROFILECHECK FAIL" in _read_text(c1_log) or "PROFILECHECK FAIL" in _read_text(c2_log):
                    return True
                return LATE_OBSERVER_TOKEN in _read_text(c1_log)

            rt.until(
                ready_for_late_observer,
                80,
                f"Phase 2 persisted clients did not reach late-observer milestone in time, check {out}",
            )

            players = [(1, p1), (2, p2)]
            p3 = None
            if (
                server.poll() is None
                and p1.poll() is None
                and p2.poll() is None
                and LATE_OBSERVER_TOKEN in _read_text(c1_log)
                and "PROFILECHECK SERVER FAIL" not in _read_text(server_log)
            ):
                print("[phase2] Launching late observer profile3 (Slot 3)...", flush=True)
                p3 = rt.start(
                    "profile3",
                    [
                        f"127.0.0.1:{rt.port}",
                        "-game",
                        "-CalyxProfileCheckRole=3",
                        "-CalyxProfilePhase=2",
                        *(rendered if render else headless),
                    ],
                    render=render,
                )
                players.append((3, p3))

            def done():
                if "PROFILECHECK SERVER FAIL" in _read_text(server_log):
                    return True
                for role, proc in players:
                    if proc.poll() is not None:
                        text = _read_text(out / f"profile{role}.log")
                        if proc.returncode != 0 or not text or "PROFILECHECK FAIL" in text:
                            return True
                if server.poll() is not None:
                    return all(proc.poll() is not None for _, proc in players) or server.returncode != 0
                return False

            if p3 is not None:
                rt.until(done, 150 if render else 115, f"Phase 2 did not finish in time, check {out}")

            complete = server.poll() == 0 and p3 is not None and all(proc.poll() == 0 for _, proc in players)

    _verify_loopback_only_endpoints(out)
    checks, logs_ok = _collect_logs(out, phase=2, expected_roles=(1, 2, 3), expect_fixture=False, grouped=grouped)

    bad_shot = None
    if render:
        shot = out / WARDROBE_SHOT
        if (
            not shot.is_file()
            or shot.stat().st_size == 0
            or shot.stat().st_mtime < run_started - 1.0
            or not shot.read_bytes().endswith(b"IEND\xaeB`\x82")
        ):
            bad_shot = WARDROBE_SHOT

    if not complete or not logs_ok or bad_shot:
        raise SystemExit(
            f"Profile check Phase 2 failed. Complete={complete} Results={checks} BadShot={bad_shot}. See {out}"
        )
    snaps = _parse_server_snapshots(out / "server.log", expected_phase=2)
    if 1 not in snaps or 2 not in snaps:
        raise SystemExit(f"Phase 2 server log missing restored slot snapshots (got {list(snaps)}). See {out}")
    print(f"[phase2] Passed: {out}", flush=True)
    return snaps


def run(lag=50, render=False, test_id=None, grouped=False, plain_loot=False):
    if grouped and render:
        raise ValueError("--grouped runs headless (-nullrhi) and cannot be combined with --render")
    if test_id is None:
        test_id = f"p6{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    if not re.fullmatch(r"[A-Za-z0-9]{4,40}", test_id):
        raise ValueError(f"--test-id must be 4..40 ASCII alphanumeric characters, got {test_id!r}")

    db_dir = ROOT / "Calyx" / "Saved" / "ProfileTests" / test_id
    db_file = db_dir / "Reach.sqlite"
    if db_dir.exists():
        raise RuntimeError(f"Isolated profile test directory already exists: {db_dir}. Use a unique --test-id.")

    stamp = time.strftime("%Y%m%d-%H%M%S")
    out1 = ROOT / "results" / f"profiles-{stamp}-phase1"
    out2 = ROOT / "results" / f"profiles-{stamp}-phase2"

    print(f"ProfileTestId: {test_id}", flush=True)
    print(f"Isolated DB:   {db_file}", flush=True)
    print(f"Client mode:   {'grouped (1 headless process via HuntClientGroup)' if grouped else 'separate processes'}", flush=True)
    if lag:
        print(f"Simulated lag: {lag} ms outgoing on each side", flush=True)

    p1_snaps = run_phase1(out1, test_id, lag, grouped=grouped, plain_loot=plain_loot)

    if not db_file.is_file() or db_file.stat().st_size == 0:
        raise SystemExit(f"Expected isolated SQLite DB was not created after Phase 1: {db_file}")
    sql_p1 = _read_sqlite_slots_readonly(db_file, out1 / "db_inspect_phase1", slots=(1, 2))
    print(f"Verified isolated DB after Phase 1: {db_file} ({db_file.stat().st_size} bytes)", flush=True)

    p2_snaps = run_phase2(out2, test_id, lag, render, grouped=grouped, plain_loot=plain_loot)

    if not db_file.is_file() or db_file.stat().st_size == 0:
        raise SystemExit(f"Isolated SQLite DB missing after Phase 2: {db_file}")
    _verify_persistence_triad(p1_snaps, sql_p1, p2_snaps, plain_loot)

    sql_p2 = _read_sqlite_slots_readonly(db_file, out2 / "db_inspect_phase2", slots=(1, 2, 3))
    if sql_p2[1]["weapon"] != 0 or not sql_p2[1]["appearance"].get("hideHelmet", False):
        raise SystemExit(f"Phase 2 Slot 1 mutations did not persist to SQLite: weapon={sql_p2[1]['weapon']} look={sql_p2[1]['appearance']}")
    eq1_p2 = _equipped_by_slot(sql_p2[1]["items"])
    if eq1_p2.get(SLOT_HEAD, {}).get("kind") != ITEM_FORGE_VISOR:
        raise SystemExit(
            f"Phase 2 Slot 1 ForgeVisor did not remain equipped in SQLite after hideHelmet=true: eq={eq1_p2}"
        )
    if sql_p2[3]["name"] != "Lyra Reed":
        raise SystemExit(f"Phase 2 Slot 3 late observer did not persist to SQLite: {sql_p2[3]['name']!r}")
    if any(sql_p2[3][k] != 0 for k in ("maulXp", "pulseXp", "menderXp")):
        raise SystemExit(f"Phase 2 Slot 3 late observer had unexpected new-track mastery XP: {sql_p2[3]}")
    if any(it["kind"] in UNSELECTED_PART8_WEAPONS for it in sql_p2[3]["items"]):
        raise SystemExit(f"Phase 2 Slot 3 late observer had unexpected unselected Part 8 weapon items: {sql_p2[3]['items']}")
    print(f"Verified isolated DB after Phase 2 (v3 5-track + Slot 1 hidden-yet-equipped ForgeVisor/weapon + Slot 3): {db_file} ({db_file.stat().st_size} bytes)", flush=True)

    print("Part 6 local profile network integration check passed:", out1, out2, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lag", type=int, default=50, help="Milliseconds of simulated delay each way")
    parser.add_argument(
        "--render",
        action="store_true",
        help="Render Late Observer (profile3 in Phase 2) at 1280x720 offscreen and capture wardrobe PNG",
    )
    parser.add_argument(
        "--grouped",
        action="store_true",
        help="Run all client worlds in one headless process via HuntClientGroup (2 UE processes total per phase)",
    )
    parser.add_argument(
        "--test-id",
        default=None,
        help="Optional unique alphanumeric ID for -CalyxProfileTest=<id> (default: auto-generated)",
    )
    parser.add_argument("--plain-loot", action="store_true", help="No dice: every award gives its catalogue piece. The default rolls loot like the real game.")
    opts = parser.parse_args()
    if opts.grouped and opts.render:
        parser.error("--grouped runs headless (-nullrhi) and cannot be combined with --render")
    run(lag=opts.lag, render=opts.render, test_id=opts.test_id, grouped=opts.grouped, plain_loot=opts.plain_loot)
