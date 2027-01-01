"""Single-process standalone desktop visual & interactive UI check for Part 6 character/wardrobe panel.

Launches ONE private NM_Standalone Unreal 5.9 offscreen desktop client (1600x900 or paired 960x540) through
scripts/local_runtime.py using an isolated test SQLite database under
Calyx/Saved/ProfileTests/<uniqueAlnum>/Reach.sqlite (never touches the user's real profile DB
and never starts guest networking).

Verifies real local UI keyboard controls + Slate text entry across:
  1. Choose slot panel (keyboard navigation -> Slot 2, capture 01_choose.png)
  2. Create Seeker panel (blur auto-focused name, step Kin presets & individual traits,
     turn preview camera, zoom portrait, focus & type Seeker name via Slate, capture 02_create.png,
     commit with Enter -> verify Playing state & exact committed look/name)
  3. Character & Inventory sheet (C open/close, I bag focus, live Copper Guards draft preview +
     R revert + re-preview capture 03_sheet_draft.png, Enter commit Copper Guards & Reed Crown,
     H hide-helmet round-trip, verify Armor/Power/Bag/Revision changes, capture 04_sheet_equipped.png)
  4. Close sheet with Escape, verify ordinary gameplay movement stays active, capture 05_play.png
  5. With --kits, change both slots at the loom and check Whirlwind, Blaze and Circle in the clearing.

With --gear, wear and take off by right-click and double-click, try the refusals, temper and retune at the forge,
then launch a second time on the same save and read it all back.
--size and --ui-scale repeat any of these at another window size or interface scale.

With --road, visit the smith, cart, relay and Lodge after creation instead of checking the wardrobe.
With --workshop, continue the road trip through gathering, brewing and forging.
With --west, follow The Last Shift from the Lodge and cross the meadow on foot.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import struct
import sys
import time

try:
    from local_runtime import ROOT, LocalRuntime
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
    from local_runtime import ROOT, LocalRuntime

DEFAULT_SIZE = (1600, 900)
PAIRED_SIZE = (960, 540)
MIN_PNG_BYTES = 25_000
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
PNG_IEND_TRAILER = b"IEND\xaeB`\x82"

GEAR_SHOTS = tuple(f"gear_{name}.png" for name in
                   "weapon_armory refused_combat refused_level refused_full tempered retune_ask retune_choice retuned".split())
GEAR_MILESTONES = tuple(f"WARDROBECHECK MILESTONE {name}" for name in ("gear_tempered", "gear_retuned", "gear_run_complete"))

EXPECTED_SHOTS = (
    "01_choose.png",
    "02_create.png",
    "03_sheet_draft.png",
    "04_sheet_equipped.png",
    "05_play.png",
)

KIT_SHOTS = (
    "06_maul_draft.png", "07_pulse_draft.png", "08_carry.png", "09_whirlwind.png",
    "10_blaze.png", "11_mender_draft.png", "12_circle.png",
)
KIT_MILESTONES = ("WARDROBECHECK MILESTONE armory_reverted",) + tuple(
    f"WARDROBECHECK MILESTONE armory_commit kit={kit} " for kit in range(3)
)

REQUIRED_MILESTONES = (
    "WARDROBECHECK MILESTONE choose_captured",
    "WARDROBECHECK MILESTONE create_opened",
    "WARDROBECHECK MILESTONE create_turned",
    "WARDROBECHECK MILESTONE create_named",
    "WARDROBECHECK MILESTONE create_captured",
    "WARDROBECHECK MILESTONE playing_verified",
    "WARDROBECHECK MILESTONE sheet_c_toggle_ok",
    "WARDROBECHECK MILESTONE draft_preview_revert_ok",
    "WARDROBECHECK MILESTONE sheet_draft_captured",
    "WARDROBECHECK MILESTONE gloves_committed",
    "WARDROBECHECK MILESTONE crown_committed",
    "WARDROBECHECK MILESTONE hide_helmet_roundtrip_ok",
    "WARDROBECHECK MILESTONE sheet_equipped_captured",
    "WARDROBECHECK MILESTONE sheet_closed_escape",
    "WARDROBECHECK MILESTONE gameplay_controls_ok",
    "WARDROBECHECK MILESTONE play_captured",
    "WARDROBECHECK PASS ",
)


def _validate_png(path, run_started, expected_size=DEFAULT_SIZE):
    if not path.is_file():
        return None, f"{path.name}: missing"
    stat = path.stat()
    if stat.st_mtime < run_started - 1.0:
        return None, f"{path.name}: stale timestamp"
    if stat.st_size < MIN_PNG_BYTES:
        return None, f"{path.name}: suspiciously small ({stat.st_size} bytes)"
    data = path.read_bytes()
    if not data.startswith(PNG_SIGNATURE) or len(data) < 33:
        return None, f"{path.name}: invalid PNG signature"
    if data[12:16] != b"IHDR":
        return None, f"{path.name}: missing IHDR chunk"
    width, height = struct.unpack(">II", data[16:24])
    if (width, height) != expected_size:
        return None, f"{path.name}: expected {expected_size[0]}x{expected_size[1]}, got {width}x{height}"
    if not data.endswith(PNG_IEND_TRAILER):
        return None, f"{path.name}: truncated PNG (missing IEND)"
    digest = hashlib.sha256(data).hexdigest()
    return (width, height, stat.st_size, digest), None


def _check_west_save(db_file):
    """Verify the two field interactions and the single payout in the closed test save."""
    from contextlib import closing
    import json
    import sqlite3

    with closing(sqlite3.connect(db_file.resolve().as_uri() + "?mode=ro", uri=True)) as db:
        jobs = db.execute("SELECT run, completions, counts_json FROM journal_jobs WHERE job_id=6").fetchall()
        if len(jobs) != 1 or jobs[0][:2] != (1, 1) or json.loads(jobs[0][2]) != [1, 1]:
            return "the saved journal is missing a clue or its completion"
        payments = db.execute(
            "SELECT a.grant_key, a.summary LIKE '%gain:job.6:2:_:420%', a.shards FROM audit_log a JOIN grant_receipts g "
            "ON a.character_id=g.character_id AND a.revision=g.revision AND a.grant_key=g.grant_key "
            "AND a.action=g.action WHERE a.action='job_turnin'"
        ).fetchall()
        if payments != [("job:6:1", 1, 20)]:
            return "expected a single Last Shift reward of 420 experience and 20 shards"
    print("West save OK. Both clues and one Lodge payment verified.", flush=True)
    return None


def _check_workshop_save(db_file):
    """Read the isolated, closed save once, independently of the client's HUD."""
    from contextlib import closing
    import sqlite3

    with closing(sqlite3.connect(db_file.resolve().as_uri() + "?mode=ro", uri=True)) as db:
        receipts = db.execute(
            "SELECT a.summary, a.grant_key, a.shards, a.salvage "
            "FROM audit_log a JOIN grant_receipts g ON a.character_id=g.character_id "
            "AND a.revision=g.revision AND a.grant_key=g.grant_key AND a.action=g.action "
            "WHERE a.action IN ('job_turnin','gather','craft') ORDER BY a.revision"
        ).fetchall()
        if [r[1].rsplit(':', 1)[0] for r in receipts] != [
            "job:1", "gather:1", "gather:2", "gather:6", "craft:1", "craft:2"
        ]:
            return "expected one receipted hand-in, three gathers and two crafts"
        if receipts[0][2] != 20 or receipts[-1][2:] != (0, 0):
            return "workshop final balance does not match the first job and recipe costs"
        # Level 1 or 2 by now. The places on the way pay too, so only the sources are compared and not the total.
        paid = [re.findall(r"gain:([^: ]+):\d+:\d+:(\d+)", r[0]) for r in receipts]
        if [gains[0][0] for gains in paid if gains] != [
            "job.1", "gather.sunleaf", "gather.scrap", "gather.scrap", "recipe.1", "recipe.2"
        ] or paid[0][0][1] != "300":
            return f"experience does not match the job, the gathering and the two first recipes: {paid}"
        xp = dict(db.execute("SELECT profession_type, xp FROM professions"))
        if any(xp.get(k) != v for k, v in (("foraging", 50), ("salvaging", 100), ("brewing", 50), ("relic_forging", 75))):
            return "skill XP in the save differs from gathering, brewing or forging"
        # Stable ECalItem IDs for Tear Coil, Healing Salve and Sunleaf.
        items = dict(db.execute("SELECT template_id, SUM(quantity) FROM items GROUP BY template_id"))
        if (items.get(15), items.get(17), items.get(21, 0)) != (1, 4, 0):
            return "unexpected coil, salve or Sunleaf count in the saved bag"
    print("Workshop save OK. Six receipts, four skill tracks, salves and Tear Coil verified.", flush=True)
    return None


def run(test_id=None, timeout=150, kits=False, paired_size=False, portraits=False, road=False, workshop=False, west=False,
        gear=False, size=None, ui_scale=None):
    if west and workshop:
        raise ValueError("Use --west separately from --workshop.")
    road = road or workshop or west
    if road and (kits or portraits):
        raise ValueError("Use --road separately from --kits and --portraits.")
    if gear and (road or kits or portraits):
        raise ValueError("Use --gear on its own.")
    size = size or (PAIRED_SIZE if paired_size else DEFAULT_SIZE)
    if test_id is None:
        test_id = f"wui{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    if not re.fullmatch(r"[A-Za-z0-9]{4,40}", test_id):
        raise ValueError(f"--test-id must be 4..40 ASCII alphanumeric characters, got {test_id!r}")

    db_dir = ROOT / "Calyx" / "Saved" / "ProfileTests" / test_id
    db_file = db_dir / "Reach.sqlite"
    if db_dir.exists():
        raise RuntimeError(f"Isolated profile test directory already exists: {db_dir}. Use a unique --test-id.")

    out = ROOT / "results" / time.strftime("wardrobe-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    run_started = time.time()

    print(f"Report:      {out}", flush=True)
    print(f"TestId:      {test_id}", flush=True)
    print(f"Isolated DB: {db_file}", flush=True)

    args = [
        "/Game/Calyx/Clearing",
        "-game",
        "-RenderOffscreen",
        "-windowed",
        "-ForceRes",
        f"-ResX={size[0]}",
        f"-ResY={size[1]}",
        "-notracethreading",
        "-CalyxProfiles",
        f"-CalyxProfileTest={test_id}",
        f"-CalyxWardrobeShots={out}",
        "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
    ]

    if ui_scale:
        # The interface scale is a player preference, so it goes into a private preference file under Saved/DesktopTests.
        prefs = ROOT / "Calyx" / "Saved" / "DesktopTests" / test_id
        prefs.mkdir(parents=True, exist_ok=False)
        (prefs / "Preferences.ini").write_text(f"[Calyx.Preferences]\nVersion=1\nScale={ui_scale}\n", encoding="ascii")
        args.append(f"-CalyxDesktopTest={test_id}")

    if kits:
        args.append("-CalyxWardrobeKits")
    if gear:
        args.append("-CalyxGearRun")
    expected_shots = EXPECTED_SHOTS + (KIT_SHOTS if kits else ())
    milestones = REQUIRED_MILESTONES + (KIT_MILESTONES if kits else ())
    if gear:
        expected_shots = EXPECTED_SHOTS[:2] + GEAR_SHOTS
        milestones = REQUIRED_MILESTONES[:6] + GEAR_MILESTONES + ("WARDROBECHECK PASS ",)
    if road:
        args.append("-CalyxRoadJobs")
        expected_shots = EXPECTED_SHOTS[:2] + tuple(
            f"road_{name}.png" for name in "start offer journal lamp ford repair map reward followup lodge".split()
        )
        milestones = REQUIRED_MILESTONES[:6] + ("WARDROBECHECK MILESTONE road_complete", "WARDROBECHECK PASS ")
        if west:
            args.append("-CalyxWestVisit")
            expected_shots = EXPECTED_SHOTS[:2] + tuple(
                f"west_{name}.png" for name in "offer map meadow cart journal road depot board span ridge return reward lodge".split()
            )
            milestones = REQUIRED_MILESTONES[:6] + (
                "WARDROBECHECK MILESTONE meadow_crossing", "WARDROBECHECK MILESTONE climbed_span",
                "WARDROBECHECK MILESTONE west_complete", "WARDROBECHECK PASS ",
            )
        if workshop:
            args.append("-CalyxWorkshopVisit")
            expected_shots += tuple(f"workshop_{name}.png" for name in ("leaf", "scrap", "menu", "made"))
            milestones += ("WARDROBECHECK MILESTONE workshop_complete",)
    if portraits:
        args.append("-CalyxWardrobePortraits")
        expected_shots += ("portrait_torso.png", "portrait_face.png")
        milestones += ("WARDROBECHECK MILESTONE portrait_torso", "WARDROBECHECK MILESTONE portrait_face")

    with LocalRuntime(out, drawn=1, plain=0) as rt:
        game = rt.start("wardrobe", args, render=True)
        rt.until(lambda: game.poll() is not None, timeout, f"Wardrobe UI check timed out after {timeout}s, see {out / 'wardrobe.log'}")
        if gear and game.returncode == 0:
            # A fresh process on the same save.
            again = [a for a in args if a != "-CalyxGearRun"] + ["-CalyxGearReload"]
            reload = rt.start("reload", again, render=True)
            rt.until(lambda: reload.poll() is not None, timeout, f"Wardrobe reload timed out after {timeout}s, see {out / 'reload.log'}")

    names = ["wardrobe.log"] + (["reload.log"] if gear else [])
    text = "\n".join((out / n).read_text(encoding="utf-8", errors="replace") for n in names if (out / n).is_file())
    lines = text.splitlines()

    for line in lines:
        if any(tok in line for tok in ("WARDROBECHECK ", "LogCalyx: Error:", "Ensure condition failed", "Fatal error:")):
            print(line.split("LogCalyx: ")[-1], flush=True)

    faults = []
    if game.returncode != 0:
        faults.append(f"process exited with code {game.returncode}")

    for bad in ("WARDROBECHECK FAIL", "LogCalyx: Error:", "Ensure condition failed", "Fatal error:"):
        for line in lines:
            if bad in line:
                faults.append(f"log error: {line.strip()}")
                break

    if gear:
        expected_shots += ("gear_reloaded.png",)
        milestones += ("WARDROBECHECK MILESTONE gear_reload_complete",)
        if game.returncode == 0 and reload.returncode != 0:
            faults.append(f"reload process exited with code {reload.returncode}")

    for token in milestones:
        if token not in text:
            faults.append(f"missing milestone: {token.strip()}")

    if not db_file.is_file() or db_file.stat().st_size == 0:
        faults.append(f"isolated test DB missing or empty: {db_file}")

    if (workshop or west) and not faults:
        fault = _check_west_save(db_file) if west else _check_workshop_save(db_file)
        if fault:
            faults.append(fault)

    digests = {}
    for name in expected_shots:
        info, err = _validate_png(out / name, run_started, size)
        if err:
            faults.append(err)
        else:
            w, h, file_bytes, digest = info
            print(f"PNG OK: {name} ({w}x{h}, {file_bytes} bytes)", flush=True)
            if digest in digests:
                faults.append(f"{name}: identical pixel digest to {digests[digest]} (frozen capture)")
            digests[digest] = name

    if faults:
        raise SystemExit(
            "Wardrobe UI check failed:\n  - " + "\n  - ".join(faults) + f"\nLogs & captures in: {out}"
        )

    print(f"Wardrobe UI check passed ({len(expected_shots)} PNGs verified): {out}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument(
        "--test-id",
        default=None,
        help="Optional unique alphanumeric ID for -CalyxProfileTest=<id> (default: auto-generated)",
    )
    parser.add_argument(
        "--timeout",
        type=int,
        default=150,
        help="Bounded process timeout in seconds (default: 150)",
    )
    parser.add_argument("--kits", action="store_true", help="Also preview, equip and use the three new weapons.")
    parser.add_argument("--paired-size", action="store_true", help="Check the 960x540 window used by Play Together.")
    parser.add_argument("--gear", action="store_true", help="Equip, refuse, temper and retune through the sheet, then restart and read the save.")
    parser.add_argument("--size", type=lambda s: tuple(int(v) for v in s.lower().split("x")), help="Window size, such as 2560x1440.")
    parser.add_argument("--ui-scale", type=float, choices=(0.75, 1.0, 1.25, 1.5), help="Interface scale from the settings screen.")
    parser.add_argument("--portraits", action="store_true", help="Compare two looks, verify the portrait light leaves with the close view.")
    parser.add_argument("--road", action="store_true", help="Take The Empty Cart through to hand-in and check the Lodge board.")
    parser.add_argument("--west", action="store_true", help="Follow The Last Shift west, cross the meadow on foot and return to the Lodge.")
    parser.add_argument("--workshop", action="store_true", help="Continue --road to gather supplies, brew a salve and forge a Tear Coil.")
    opts = parser.parse_args()
    run(test_id=opts.test_id, timeout=opts.timeout, kits=opts.kits, paired_size=opts.paired_size, portraits=opts.portraits, road=opts.road, workshop=opts.workshop, west=opts.west,
        gear=opts.gear, size=opts.size, ui_scale=opts.ui_scale)
