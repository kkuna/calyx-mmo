"""Live Reach Scrap-Hound fight + F loot + Hound Mantle equip + SQLite persistence proof.

Runs an unmodified loopback dedicated server (-CalyxProfiles -CalyxLocalGuests -CalyxProfileTest=<id>)
with zero server-side fixtures or cheats via scripts/local_runtime.py:
- Verifies real hunt/mantle/Seeker asset declarations in required_assets.txt and Content/.
- Phase 1: Single connected Seeker creates Slot 1, swaps to Bow, fights and kills the real Reach
  Scrap-Hound using real player inputs only, loots via F, verifies salvage/XP/BowXP/Shards/HoundMantle,
  verifies duplicate F leaves totals unchanged, equips HoundMantle out of combat, verifies live
  relogin persistence, and signs out cleanly.
- Phase 2: Restarts a fresh dedicated server on the same isolated -CalyxProfileTest=<id>, re-opens
  Slot 1 into Ready -> Playing, verifies identical persisted progression/equipment/weapon/appearance,
  and optionally captures a 1280x720 offscreen PNG (--render).
- Verifies zero remote sockets (endpoints.json loopback-only) and reads committed SQLite rows on a
  read-only snapshot copy of Reach.sqlite (characters, weapon_mastery, items, grant_receipts, audit_log).
"""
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

try:
    from local_runtime import PORT, ROOT, LocalRuntime
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
    from local_runtime import PORT, ROOT, LocalRuntime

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
HOUND_MANTLE_TEMPLATE_ID = 12  # ECalItem::HoundMantle
BACK_SLOT_ID = 7               # ECalSlot::Back
MANTLE_SHOT = "hunt_save_mantle.png"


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


def _run_phase(out, phase, test_id, lag, render=False):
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

    with LocalRuntime(out) as rt:
        _wait_port_free(PORT)
        server = rt.start(
            "server",
            [
                "/Game/Calyx/Clearing",
                "-server",
                f"-port={PORT}",
                *headless,
            ],
        )
        rt.until(
            lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", PORT) in rt.observed,
            60,
            f"No loopback server in phase {phase}",
        )
        if server.poll() is not None:
            raise RuntimeError(f"Phase {phase} server stopped early. Check {out / 'server.log'}")

        client = rt.start(
            "seeker",
            [
                f"127.0.0.1:{PORT}",
                "-game",
                f"-CalyxHuntSaveCheck={phase}",
                *(rendered if render else headless),
            ],
            render=render,
        )

        def done():
            return server.poll() is not None or client.poll() is not None

        limit = (145 if phase == 1 else (110 if render else 85))
        rt.until(done, limit, f"Phase {phase} did not finish in time, check {out}")
        complete = server.poll() is None and client.poll() == 0
        if complete:
            # Brief settle so the server's FIFO SQLite worker finishes the final SignOut checkpoint/close.
            settle_until = time.monotonic() + 0.35
            while time.monotonic() < settle_until and server.poll() is None:
                rt.check()
                time.sleep(0.05)
            complete = server.poll() is None

    _verify_loopback_only_endpoints(out)

    bad_tokens = ("Ensure condition failed", "LogCalyx: Error", "HUNTSAVECHECK FAIL", "Fatal error:")
    server_text = _read_text(out / "server.log")
    client_text = _read_text(out / "seeker.log")
    for stem, text in (("server", server_text), ("seeker", client_text)):
        for line in text.splitlines():
            if any(k in line for k in ("HUNTSAVECHECK ", "LogCalyx: Error", "Ensure condition failed", "Fatal error:")):
                print(f"[phase{phase}]", stem, line.split("LogCalyx: ")[-1], flush=True)

    metrics = _parse_pass_metrics(client_text, phase)
    logs_ok = (
        metrics is not None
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
            f"Hunt save check Phase {phase} failed. Complete={complete} Metrics={metrics} BadShot={bad_shot}. See {out}"
        )
    print(f"[phase{phase}] Passed: {metrics}", flush=True)
    return metrics


def _verify_sqlite_snapshot(db_file, snapshot_dir, expected):
    """Read from a verified, consistent SQLite snapshot including committed WAL records."""
    from profile_backup import backup_database
    snapshot_dir.mkdir(parents=True, exist_ok=True)
    snap_db = snapshot_dir / "Reach.sqlite"
    backup_database(db_file, snap_db)
    conn = sqlite3.connect(snap_db.resolve().as_uri() + "?mode=ro", uri=True)
    try:
        cur = conn.cursor()
        acct = cur.execute("SELECT id, local_slot FROM accounts WHERE local_slot = 1;").fetchone()
        if not acct:
            raise SystemExit("SQLite check failed: missing Slot 1 account row")
        account_id = acct[0]

        ch = cur.execute(
            "SELECT id, name, xp, shards, salvage, revision, active_weapon FROM characters WHERE account_id = ?;",
            (account_id,),
        ).fetchone()
        if not ch:
            raise SystemExit("SQLite check failed: missing Slot 1 character row")
        char_id, name, xp, shards, salvage, rev, active_weapon = ch
        if (
            name != HERO_NAME
            or xp != expected["xp"]
            or salvage != expected["salvage"]
            or rev != expected["rev"]
            or shards < 28
            or active_weapon != 1
        ):
            raise SystemExit(
                f"SQLite character row mismatch: got=({name!r}, xp={xp}, shards={shards}, "
                f"salvage={salvage}, rev={rev}, weapon={active_weapon}) expected={expected}"
            )

        mastery = dict(
            cur.execute("SELECT weapon_type, xp FROM weapon_mastery WHERE character_id = ?;", (char_id,)).fetchall()
        )
        if mastery.get("bow") != expected["bowXp"] or mastery.get("spear", 0) != 0:
            raise SystemExit(f"SQLite weapon_mastery mismatch: got={mastery} expected bowXp={expected['bowXp']}, spear=0")

        mantles = cur.execute(
            "SELECT owner_type, equipped_slot, quantity FROM items WHERE owner_id = ? AND template_id = ?;",
            (char_id, HOUND_MANTLE_TEMPLATE_ID),
        ).fetchall()
        if len(mantles) != 1 or mantles[0] != ("equipped", BACK_SLOT_ID, 1):
            raise SystemExit(f"SQLite HoundMantle row mismatch: {mantles}")

        grants = cur.execute(
            "SELECT grant_key, action FROM grant_receipts WHERE character_id = ?;",
            (char_id,),
        ).fetchall()
        if len(grants) != 1 or grants[0][1] != "award":
            raise SystemExit(f"SQLite grant_receipts expected exactly 1 real hunt award, got {grants}")

        actions = [
            row[0]
            for row in cur.execute(
                "SELECT action FROM audit_log WHERE character_id = ? ORDER BY id ASC;",
                (char_id,),
            ).fetchall()
        ]
        if actions.count("award") != 1 or "equip" not in actions:
            raise SystemExit(f"SQLite audit_log mismatch (expected 1 award + equip): {actions}")

        print(
            f"SQLite snapshot verified: char='{name}' xp={xp} bowXp={mastery.get('bow')} "
            f"salvage={salvage} shards={shards} rev={rev} mantle=equipped(Back) grants=1 actions={actions}",
            flush=True,
        )
    finally:
        conn.close()


def run(lag=50, render=False, test_id=None, recover=False):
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

    print(f"ProfileTestId: {test_id}", flush=True)
    print(f"Isolated DB:   {db_file}", flush=True)
    if lag:
        print(f"Simulated lag: {lag} ms outgoing on each side", flush=True)

    m1 = _run_phase(out1, phase=1, test_id=test_id, lag=lag, render=False)
    if not db_file.is_file() or db_file.stat().st_size == 0:
        raise SystemExit(f"Expected isolated SQLite DB missing after Phase 1: {db_file}")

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
        print(f"Recovered inventory into a new isolated world: {test_id}", flush=True)

    m2 = _run_phase(out2, phase=2, test_id=test_id, lag=lag, render=render)
    if m1 != m2:
        raise SystemExit(f"Persisted metrics changed across server restart: phase1={m1} phase2={m2}")

    _verify_sqlite_snapshot(db_file, out2 / "db_inspect", m1)

    print("Part 6 live Scrap-Hound fight + profile persistence check passed:", out1, out2, flush=True)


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
    opts = parser.parse_args()
    run(lag=opts.lag, render=opts.render, test_id=opts.test_id, recover=opts.recover)
