"""Live Reach Scrap-Hound fight + F loot + Hound Mantle equip + quit-while-playing checkpoint persistence proof.

Runs an unmodified loopback dedicated server (-CalyxProfiles -CalyxLocalGuests -CalyxProfileTest=<id>)
with zero server-side fixtures or cheats via scripts/local_runtime.py:
- Verifies real hunt/mantle/Seeker asset declarations in required_assets.txt and Content/.
- Phase 1: Single connected Seeker creates Slot 1, swaps to Secondary slot (Bow), fights and kills
  the real Reach Scrap-Hound using real player inputs only, loots via F, verifies
  salvage/XP/BowXP/Shards/HoundMantle, verifies duplicate F leaves totals unchanged, equips
  HoundMantle out of combat, verifies live relogin persistence, and signs out cleanly. Captures a
  read-only SQLite v7 baseline snapshot (user_version=7, all 5 weapon_mastery tracks, checkpoint
  revision, safe position, 2 starter weapons + mantle, zero active sessions).
- Phase 2: Restarts a fresh dedicated server on the same isolated -CalyxProfileTest=<id> (or on a
  verified backup restore when --recover is passed), re-opens Slot 1 into Ready -> Playing, verifies
  identical persisted progression/equipment/weapon/appearance, optionally captures a 1280x720 offscreen
  PNG (--render), moves via ordinary movement to a distinct unobstructed nearby spot (>= 100 cm away),
  settles grounded, and closes the window while still playing well under the 30s periodic checkpoint
  interval. Verifies orderly server shutdown + worker final-flush marker, zero active sessions,
  incremented checkpoint_revision, changed safe_pos matching the grounded quit pose, and unchanged gear.
- Phase 3: Starts a fresh server/client process on the same DB with no redundant fight, enters Playing,
  and confirms the fresh world actually restores the Seeker at the changed Phase 2 quit position with
  identical gear, metrics, and clean session teardown.
- Verifies zero remote sockets (endpoints.json loopback-only) on every phase.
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

REQUIRED_HUNT_ASSETS = (
    "/Game/Calyx/Meshes/SM_Spear",
    "/Game/Calyx/Meshes/SM_Bow",
    "/Game/Hunt/Seeker/SKM_Seeker",
    "/Game/Hunt/Seeker/SKM_SeekerMantle",
    "/Game/Hunt/Outfit/SKM_SeekerDrape",
    "/Game/Hunt/Hound/Meshes/SM_Hound_Body",
    "/Game/Hunt/Hound/Cell/SM_Hound_Cell",
    "/Game/Hunt/Sound/SW_MantleEquip",
)
HERO_NAME = "Sora Briar"
ITEM_ARC_SPEAR = 1             # ECalItem::ArcSpear
ITEM_HUNTER_BOW = 2            # ECalItem::HunterBow
HOUND_MANTLE_TEMPLATE_ID = 12  # ECalItem::HoundMantle
UNSELECTED_PART8_WEAPONS = frozenset({18, 19, 20})  # ShockMaul, PulseStaff, MenderStaff
PRIMARY_SLOT_ID = 1            # ECalSlot::Primary
SECONDARY_SLOT_ID = 2          # ECalSlot::Secondary
BACK_SLOT_ID = 7               # ECalSlot::Back
EXPECTED_SCHEMA_VERSION = 7
V2_WEAPON_TRACKS = ("spear", "bow", "maul", "pulse", "mender")
MANTLE_SHOT = "hunt_save_mantle.png"

MIN_QUIT_MOVE_CM = 100.0
MAX_QUIT_ELAPSED_SEC = 25.0
GROUNDED_POS_TOL_2D_CM = 25.0
GROUNDED_POS_TOL_Z_CM = 40.0
RESTORED_POS_TOL_2D_CM = 35.0
RESTORED_POS_TOL_Z_CM = 45.0

QUIT_POSE_RE = re.compile(
    r"HUNTSAVECHECK MILESTONE phase=2 closing_while_playing "
    r"elapsed=([0-9.]+) "
    r"from=\[([-0-9.]+),([-0-9.]+),([-0-9.]+)\] "
    r"to=\[([-0-9.]+),([-0-9.]+),([-0-9.]+)\] "
    r"moved2d=([0-9.]+)"
)
RESTORED_POSE_RE = re.compile(
    r"HUNTSAVECHECK MILESTONE phase=3 restored_after_quit "
    r"pos=\[([-0-9.]+),([-0-9.]+),([-0-9.]+)\] "
    r"back=(\d+) weapon=(\d+)"
)


def _read_text(path):
    return path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""


def _dist2d(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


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


def _verify_real_asset_declarations():
    manifest = ROOT / "scripts" / "required_assets.txt"
    if not manifest.is_file():
        raise SystemExit(f"Missing required asset manifest: {manifest}")
    declared = {line.strip() for line in _read_text(manifest).splitlines() if line.strip()}
    missing_declared = [a for a in REQUIRED_HUNT_ASSETS if a not in declared]
    if missing_declared:
        raise SystemExit(f"Missing real asset declarations in {manifest}: {missing_declared}")

    content_root = ROOT / "Calyx" / "Content"
    clearing_map = content_root / "Calyx" / "Clearing.umap"
    if not clearing_map.is_file():
        raise SystemExit(f"Missing Clearing map asset on disk: {clearing_map}")

    missing_files = []
    for asset in REQUIRED_HUNT_ASSETS:
        rel = asset.removeprefix("/Game/")
        uasset = content_root / (rel + ".uasset")
        if not uasset.is_file():
            missing_files.append(str(uasset))
    if missing_files:
        raise SystemExit(f"Declared hunt/profile assets missing on disk: {missing_files}")
    print(f"Verified {len(REQUIRED_HUNT_ASSETS)} real asset declarations + Clearing.umap", flush=True)


def _verify_loopback_only_endpoints(out):
    ep_path = out / "endpoints.json"
    if not ep_path.is_file():
        raise SystemExit(f"Missing LocalRuntime endpoint audit: {ep_path}")
    data = json.loads(_read_text(ep_path))
    if data.get("samples", 0) <= 0:
        raise SystemExit(f"LocalRuntime recorded 0 endpoint samples in {ep_path}")
    bad = []
    for rec in data.get("bound", []):
        if len(rec) < 4 or not ipaddress.ip_address(rec[2]).is_loopback:
            bad.append(rec)
    if bad:
        raise SystemExit(f"Non-loopback socket(s) observed in {ep_path}: {bad}")


def _parse_pass_metrics(log_text, phase):
    pattern = re.compile(
        rf"HUNTSAVECHECK PASS phase={phase} stage=\d+ salvage=(\d+) xp=(\d+) bowXp=(\d+) rev=(\d+)"
    )
    match = pattern.search(log_text)
    if not match:
        return None
    return {
        "salvage": int(match.group(1)),
        "xp": int(match.group(2)),
        "bowXp": int(match.group(3)),
        "rev": int(match.group(4)),
    }


def _parse_quit_pose(log_text):
    match = QUIT_POSE_RE.search(log_text)
    if not match:
        return None
    return {
        "elapsed": float(match.group(1)),
        "from": [float(match.group(2)), float(match.group(3)), float(match.group(4))],
        "to": [float(match.group(5)), float(match.group(6)), float(match.group(7))],
        "moved2d": float(match.group(8)),
    }


def _parse_restored_pose(log_text):
    match = RESTORED_POSE_RE.search(log_text)
    if not match:
        return None
    return {
        "pos": [float(match.group(1)), float(match.group(2)), float(match.group(3))],
        "back": int(match.group(4)),
        "weapon": int(match.group(5)),
    }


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


def _run_phase(out, phase, test_id, lag, render=False, plain_loot=False):
    out.mkdir(parents=True, exist_ok=False)
    run_started = time.time()
    print(f"[phase{phase}] Report: {out}", flush=True)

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
        f"-CalyxHuntSaveShots={out}",
        "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
        *_common_flags(test_id, lag),
    ]
    if render:
        print(f"[phase{phase}] Render capture enabled (1280x720 offscreen)", flush=True)

    with LocalRuntime(out, drawn=int(render), plain=2 - int(render)) as rt:
        _wait_port_free(rt.port)
        server = rt.start(
            "server",
            [
                "/Game/Calyx/Clearing",
                "-server",
                *(["-CalyxPlainLoot"] if plain_loot else []),
                f"-port={rt.port}",
                *headless,
            ],
        )
        rt.until(
            lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
            60,
            f"No loopback server in phase {phase}",
        )
        if server.poll() is not None:
            raise RuntimeError(f"Phase {phase} server stopped early. Check {out / 'server.log'}")

        client = rt.start(
            "seeker",
            [
                f"127.0.0.1:{rt.port}",
                "-game",
                f"-CalyxHuntSaveCheck={phase}",
                *(rendered if render else headless),
            ],
            render=render,
        )

        def done():
            return server.poll() is not None or client.poll() is not None

        if phase == 1:
            limit = 250
        elif phase == 2:
            limit = 110 if render else 85
        else:
            limit = 65
        rt.until(done, limit, f"Phase {phase} did not finish in time, check {out}")
        complete = server.poll() is None and client.poll() == 0

    _verify_loopback_only_endpoints(out)

    bad_tokens = ("Ensure condition failed", "LogCalyx: Error", "HUNTSAVECHECK FAIL", "Fatal error:")
    server_text = _read_text(out / "server.log")
    client_text = _read_text(out / "seeker.log")
    for stem, text in (("server", server_text), ("seeker", client_text)):
        for line in text.splitlines():
            if any(k in line for k in ("HUNTSAVECHECK ", "LogCalyx: Error", "Ensure condition failed", "Fatal error:")):
                print(f"[phase{phase}]", stem, line.split("LogCalyx: ")[-1], flush=True)

    metrics = _parse_pass_metrics(client_text, phase)
    quit_pose = _parse_quit_pose(client_text) if phase == 2 else None
    restored_pose = _parse_restored_pose(client_text) if phase == 3 else None

    phase_markers_ok = True
    if phase == 2:
        phase_markers_ok = (
            quit_pose is not None
            and quit_pose["moved2d"] >= MIN_QUIT_MOVE_CM
            and quit_pose["elapsed"] < MAX_QUIT_ELAPSED_SEC
        )
    elif phase == 3:
        phase_markers_ok = (
            restored_pose is not None
            and restored_pose["back"] == 2
            and restored_pose["weapon"] == 1
        )

    logs_ok = (
        metrics is not None
        and phase_markers_ok
        and "Local launcher requested orderly world shutdown" in server_text
        and server.returncode == 0
        and "CalyxProfile: local save worker stopped after final flush" in server_text
        and not any(bad in server_text for bad in bad_tokens)
        and not any(bad in client_text for bad in bad_tokens)
    )

    bad_shot = None
    if render:
        shot = out / MANTLE_SHOT
        if (
            not shot.is_file()
            or shot.stat().st_size == 0
            or shot.stat().st_mtime < run_started - 1.0
            or not shot.read_bytes().endswith(b"IEND\xaeB`\x82")
        ):
            bad_shot = MANTLE_SHOT

    if not complete or not logs_ok or bad_shot:
        raise SystemExit(
            f"Hunt save check Phase {phase} failed. Complete={complete} Metrics={metrics} "
            f"QuitPose={quit_pose} RestoredPose={restored_pose} BadShot={bad_shot}. See {out}"
        )
    print(f"[phase{phase}] Passed: {metrics}", flush=True)
    return metrics, quit_pose, restored_pose


def _verify_sqlite_snapshot(db_file, snapshot_dir, expected, label="snapshot", plain_loot=False):
    """Read from a verified, consistent SQLite v7 snapshot including committed WAL records."""
    from profile_backup import backup_database
    snapshot_dir.mkdir(parents=True, exist_ok=True)
    snap_db = snapshot_dir / "Reach.sqlite"
    backup_database(db_file, snap_db)
    conn = sqlite3.connect(snap_db.resolve().as_uri() + "?mode=ro", uri=True)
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
                f"SQLite check failed ({label}): expected schema v{EXPECTED_SCHEMA_VERSION} five-track DDL, "
                f"got user_version={user_version}"
            )

        if cur.execute("SELECT COUNT(*) FROM sessions WHERE revoked_at IS NULL").fetchone()[0] != 0:
            raise AssertionError(f"Active slot left behind after local shutdown ({label})")
        acct = cur.execute("SELECT id, local_slot FROM accounts WHERE local_slot = 1;").fetchone()
        if not acct:
            raise SystemExit(f"SQLite check failed ({label}): missing Slot 1 account row")
        account_id = acct[0]

        ch = cur.execute(
            "SELECT id, name, xp, shards, salvage, revision, active_weapon, "
            "hp, stamina, safe_pos_x, safe_pos_y, safe_pos_z, checkpoint_revision "
            "FROM characters WHERE account_id = ?;",
            (account_id,),
        ).fetchone()
        if not ch:
            raise SystemExit(f"SQLite check failed ({label}): missing Slot 1 character row")
        (
            char_id, name, xp, shards, salvage, rev, active_weapon,
            hp, stamina, sx, sy, sz, cp_rev,
        ) = ch
        if (
            name != HERO_NAME
            or xp != expected["xp"]
            or salvage != expected["salvage"]
            or rev != expected["rev"]
            or shards < 28
            or active_weapon != 1
            or not (1 <= int(hp) <= 100)
            or not (0.0 <= float(stamina) <= 100.05)
            or int(cp_rev) < 1
        ):
            raise SystemExit(
                f"SQLite character row mismatch ({label}): got=({name!r}, xp={xp}, shards={shards}, "
                f"salvage={salvage}, rev={rev}, weaponSlot={active_weapon}, hp={hp}, stam={stamina}, cpRev={cp_rev}) "
                f"expected={expected}"
            )

        mastery_rows = cur.execute(
            "SELECT weapon_type, level, xp FROM weapon_mastery WHERE character_id = ?;",
            (char_id,),
        ).fetchall()
        mastery = {wtype: (int(mlvl), int(mxp)) for wtype, mlvl, mxp in mastery_rows}
        if (
            set(mastery.keys()) != set(V2_WEAPON_TRACKS)
            or mastery["bow"][1] != expected["bowXp"]
            or not (1 <= mastery["bow"][0] <= 20)
            or mastery["spear"] != (1, 0)
            or mastery["maul"] != (1, 0)
            or mastery["pulse"] != (1, 0)
            or mastery["mender"] != (1, 0)
        ):
            raise SystemExit(
                f"SQLite weapon_mastery mismatch ({label}): got={mastery} "
                f"expected bowXp={expected['bowXp']} and spear/maul/pulse/mender=(1, 0)"
            )

        items = {}
        for uid, owner_type, template_id, qty, coils_json, equipped_slot, rarity, roll in cur.execute(
            "SELECT uid, owner_type, template_id, quantity, coils_json, equipped_slot, rarity, roll "
            "FROM items WHERE owner_id = ?;",
            (char_id,),
        ).fetchall():
            expected_owner = "equipped" if int(equipped_slot) > 0 else "inventory"
            if owner_type != expected_owner:
                raise SystemExit(
                    f"SQLite item owner_type mismatch ({label}) uid={uid}: {owner_type} vs slot={equipped_slot}"
                )
            if roll and plain_loot:
                raise SystemExit(f"SQLite rolled piece in a plain run ({label}): template_id={template_id} roll={roll!r}")
            # The dice may hand out any weapon.
            if int(template_id) in UNSELECTED_PART8_WEAPONS and not roll:
                raise SystemExit(
                    f"SQLite unexpected unselected Part 8 weapon ({label}): template_id={template_id}"
                )
            items[uid.lower()] = (
                int(template_id),
                int(equipped_slot),
                int(qty),
                tuple(int(c) for c in json.loads(coils_json)),
                int(rarity),
                roll,
            )

        equipped_by_slot = {row[1]: row[0] for row in items.values() if row[1] > 0}
        if equipped_by_slot.get(PRIMARY_SLOT_ID) != ITEM_ARC_SPEAR or equipped_by_slot.get(SECONDARY_SLOT_ID) != ITEM_HUNTER_BOW:
            raise SystemExit(
                f"SQLite starter weapon pairing mismatch ({label}): equipped={equipped_by_slot}"
            )

        mantles = [row for row in items.values() if row[0] == HOUND_MANTLE_TEMPLATE_ID]
        worn_mantles = [row for row in mantles if row[:3] == (HOUND_MANTLE_TEMPLATE_ID, BACK_SLOT_ID, 1)]
        # The Hound can also drop a second one. The first is its signature piece, and is rolled as well.
        if len(worn_mantles) != 1 or len(mantles) > (1 if plain_loot else 2) or bool(worn_mantles[0][5]) == plain_loot:
            raise SystemExit(f"SQLite HoundMantle row mismatch ({label}): {mantles}")

        grants = cur.execute(
            "SELECT grant_key, action FROM grant_receipts WHERE character_id = ? AND action != 'signature';",
            (char_id,),
        ).fetchall()
        # The kill pays experience and the wreck pays the rest, each with a receipt of its own.
        keys = sorted((action, key.removeprefix("kill:")) for key, action in grants if not key.startswith("landmark:"))
        if [action for action, _ in keys] != ["award", "gain"] or keys[0][1] != keys[1][1]:
            raise SystemExit(f"SQLite grant_receipts expected 1 real hunt award and the experience of the same kill ({label}), got {grants}")

        actions = [
            row[0]
            for row in cur.execute(
                "SELECT action FROM audit_log WHERE character_id = ? ORDER BY id ASC;",
                (char_id,),
            ).fetchall()
        ]
        if actions.count("award") != 1 or "equip" not in actions:
            raise SystemExit(f"SQLite audit_log mismatch ({label}, expected 1 award + equip): {actions}")

        snap = {
            "schemaVersion": user_version,
            "name": name,
            "xp": int(xp),
            "spearXp": mastery["spear"][1],
            "bowXp": mastery["bow"][1],
            "maulXp": mastery["maul"][1],
            "pulseXp": mastery["pulse"][1],
            "menderXp": mastery["mender"][1],
            "shards": int(shards),
            "salvage": int(salvage),
            "rev": int(rev),
            "weapon": int(active_weapon),
            "hp": int(hp),
            "stamina": float(stamina),
            "pos": [float(sx), float(sy), float(sz)],
            "checkpointRev": int(cp_rev),
            "items": items,
            "actions": actions,
        }
        print(
            f"SQLite v{user_version} snapshot verified ({label}): char='{name}' xp={xp} bowXp={snap['bowXp']} "
            f"(5 mastery tracks, other=0) salvage={salvage} shards={shards} rev={rev} cpRev={cp_rev} "
            f"pos=[{sx:.1f},{sy:.1f},{sz:.1f}] mantle=equipped(Back) grants=1",
            flush=True,
        )
        return snap
    finally:
        conn.close()


def _verify_quit_checkpoint_change(sql1, sql2, quit_pose):
    if sql2["checkpointRev"] <= sql1["checkpointRev"]:
        raise SystemExit(
            f"Phase 2 close-while-playing did not advance SQLite checkpoint_revision: "
            f"phase1={sql1['checkpointRev']} phase2={sql2['checkpointRev']}"
        )
    moved_sql = _dist2d(sql2["pos"], sql1["pos"])
    if moved_sql < MIN_QUIT_MOVE_CM:
        raise SystemExit(
            f"Phase 2 SQLite safe_pos did not move by >= {MIN_QUIT_MOVE_CM:.0f} cm across quit-while-playing: "
            f"phase1={sql1['pos']} phase2={sql2['pos']} dist2d={moved_sql:.1f}"
        )
    err_2d = _dist2d(sql2["pos"], quit_pose["to"])
    err_z = abs(sql2["pos"][2] - quit_pose["to"][2])
    if err_2d > GROUNDED_POS_TOL_2D_CM or err_z > GROUNDED_POS_TOL_Z_CM:
        raise SystemExit(
            f"Phase 2 SQLite safe_pos {sql2['pos']} does not match grounded quit pose {quit_pose['to']} "
            f"(err2d={err_2d:.1f} cm, errZ={err_z:.1f} cm)"
        )
    mastery_fields = ("spearXp", "bowXp", "maulXp", "pulseXp", "menderXp")
    if (
        sql2["items"] != sql1["items"]
        or sql2["rev"] != sql1["rev"]
        or sql2["shards"] != sql1["shards"]
        or any(sql2[k] != sql1[k] for k in mastery_fields)
    ):
        raise SystemExit(
            f"Phase 2 shutdown checkpoint mutated Lane B gear/progress: "
            f"rev {sql1['rev']}->{sql2['rev']} shards {sql1['shards']}->{sql2['shards']}"
        )
    print(
        f"Verified quit-while-playing checkpoint flush: cpRev {sql1['checkpointRev']}->{sql2['checkpointRev']}, "
        f"moved2d={moved_sql:.1f}cm (elapsed={quit_pose['elapsed']:.2f}s < 30s periodic save), "
        f"sqlPos={sql2['pos']} matches quitPose={quit_pose['to']} (err2d={err_2d:.1f}cm, errZ={err_z:.1f}cm)",
        flush=True,
    )


def _verify_fresh_world_restore(sql1, sql2, sql3, quit_pose, restored_pose):
    p3_pos = restored_pose["pos"]
    dist_from_p1 = _dist2d(p3_pos, sql1["pos"])
    if dist_from_p1 < MIN_QUIT_MOVE_CM:
        raise SystemExit(
            f"Phase 3 fresh world restored near Phase 1 spot instead of Phase 2 quit spot: "
            f"p1={sql1['pos']} p3={p3_pos} dist2d={dist_from_p1:.1f}"
        )
    err_sql2_2d = _dist2d(p3_pos, sql2["pos"])
    err_sql2_z = abs(p3_pos[2] - sql2["pos"][2])
    if err_sql2_2d > RESTORED_POS_TOL_2D_CM or err_sql2_z > RESTORED_POS_TOL_Z_CM:
        raise SystemExit(
            f"Phase 3 fresh world restored pos {p3_pos} diverged from Phase 2 SQLite checkpoint {sql2['pos']} "
            f"(err2d={err_sql2_2d:.1f} cm, errZ={err_sql2_z:.1f} cm)"
        )
    err_quit_2d = _dist2d(p3_pos, quit_pose["to"])
    if err_quit_2d > RESTORED_POS_TOL_2D_CM:
        raise SystemExit(
            f"Phase 3 fresh world restored pos {p3_pos} diverged from Phase 2 quit pose {quit_pose['to']} "
            f"(err2d={err_quit_2d:.1f} cm)"
        )
    mastery_fields = ("spearXp", "bowXp", "maulXp", "pulseXp", "menderXp")
    if (
        sql3["items"] != sql1["items"]
        or sql3["rev"] != sql1["rev"]
        or sql3["shards"] != sql1["shards"]
        or any(sql3[k] != sql1[k] for k in mastery_fields)
    ):
        raise SystemExit(
            f"Phase 3 fresh read altered persisted gear/progress: rev {sql1['rev']}->{sql3['rev']}"
        )
    print(
        f"Verified Phase 3 fresh process/world restore at changed checkpoint: "
        f"restoredPos={p3_pos} (distFromPhase1={dist_from_p1:.1f}cm, errFromSql2={err_sql2_2d:.1f}cm), "
        f"same gear, 5 mastery tracks & zero active sessions",
        flush=True,
    )


def run(lag=50, render=False, test_id=None, recover=False, plain_loot=False):
    _verify_real_asset_declarations()

    if test_id is None:
        test_id = f"p6hunt{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    if not re.fullmatch(r"[A-Za-z0-9]{4,40}", test_id):
        raise ValueError(f"--test-id must be 4..40 ASCII alphanumeric characters, got {test_id!r}")

    db_dir = ROOT / "Calyx" / "Saved" / "ProfileTests" / test_id
    db_file = db_dir / "Reach.sqlite"
    if db_dir.exists():
        raise RuntimeError(f"Isolated profile test directory already exists: {db_dir}. Use a unique --test-id.")

    stamp = time.strftime("%Y%m%d-%H%M%S")
    out1 = ROOT / "results" / f"huntsave-{stamp}-phase1"
    out2 = ROOT / "results" / f"huntsave-{stamp}-phase2"
    out3 = ROOT / "results" / f"huntsave-{stamp}-phase3"

    print(f"ProfileTestId: {test_id}", flush=True)
    print(f"Isolated DB:   {db_file}", flush=True)
    if lag:
        print(f"Simulated lag: {lag} ms outgoing on each side", flush=True)

    m1, _, _ = _run_phase(out1, phase=1, test_id=test_id, lag=lag, render=False, plain_loot=plain_loot)
    if not db_file.is_file() or db_file.stat().st_size == 0:
        raise SystemExit(f"Expected isolated SQLite DB missing after Phase 1: {db_file}")

    sql1 = _verify_sqlite_snapshot(db_file, out1 / "db_inspect_phase1", m1, label="phase1", plain_loot=plain_loot)

    if recover:
        # Exercise the game reader on a freshly restored world. The original remains intact.
        from profile_backup import backup_database, restore_database
        snapshot = out1 / "before_restart.sqlite"
        backup_database(db_file, snapshot)
        test_id = f"p6restored{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
        restored = db_dir.parent / test_id
        restored.mkdir(exist_ok=False)
        db_file = restored / "Reach.sqlite"
        restore_database(snapshot, db_file)
        sql_restored = _verify_sqlite_snapshot(db_file, out1 / "db_inspect_restored", m1, label="restored", plain_loot=plain_loot)
        if (
            sql_restored["checkpointRev"] != sql1["checkpointRev"]
            or _dist2d(sql_restored["pos"], sql1["pos"]) > 1.0
            or sql_restored["items"] != sql1["items"]
        ):
            raise SystemExit(f"Restored DB diverged from Phase 1 baseline: orig={sql1} restored={sql_restored}")
        print(f"Recovered inventory into a new isolated world: {test_id}", flush=True)

    m2, quit_pose, _ = _run_phase(out2, phase=2, test_id=test_id, lag=lag, render=render, plain_loot=plain_loot)
    if m1 != m2:
        raise SystemExit(f"Persisted metrics changed across server restart: phase1={m1} phase2={m2}")

    sql2 = _verify_sqlite_snapshot(db_file, out2 / "db_inspect_phase2", m2, label="phase2", plain_loot=plain_loot)
    _verify_quit_checkpoint_change(sql1, sql2, quit_pose)

    # Fresh process/world read after Phase 2 shutdown (no redundant fight) confirming changed restored position.
    m3, _, restored_pose = _run_phase(out3, phase=3, test_id=test_id, lag=lag, render=False, plain_loot=plain_loot)
    if m3 != m1:
        raise SystemExit(f"Persisted metrics changed on Phase 3 fresh read: phase1={m1} phase3={m3}")

    sql3 = _verify_sqlite_snapshot(db_file, out3 / "db_inspect_phase3", m3, label="phase3", plain_loot=plain_loot)
    _verify_fresh_world_restore(sql1, sql2, sql3, quit_pose, restored_pose)

    print("Part 6 live Scrap-Hound fight + quit-while-playing checkpoint persistence check passed:", out1, out2, out3, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lag", type=int, default=50, help="Milliseconds of simulated delay each way")
    parser.add_argument(
        "--render",
        action="store_true",
        help="Render Phase 2 verification client at 1280x720 offscreen and capture mantle PNG",
    )
    parser.add_argument(
        "--test-id",
        default=None,
        help="Optional unique alphanumeric ID for -CalyxProfileTest=<id> (default: auto-generated)",
    )
    parser.add_argument("--recover", action="store_true", help="Start the second server on a separate verified restore")
    parser.add_argument("--plain-loot", action="store_true", help="No dice: every wreck gives its catalogue piece. The default rolls loot like the real game.")
    opts = parser.parse_args()
    run(lag=opts.lag, render=opts.render, test_id=opts.test_id, recover=opts.recover, plain_loot=opts.plain_loot)
