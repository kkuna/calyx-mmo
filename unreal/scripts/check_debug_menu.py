"""Does the debug menu work in a real game, and does it stay shut everywhere else?

python scripts/check_debug_menu.py

Three short sessions on one isolated save, each a local server and one player. The first opens the menu with F9 and uses the keyboard to set a level,
give an Epic weapon, turn on no damage, travel and spawn a machine. It is drawn at 2560x1440. The second, at 1280x720, comes back after a restart,
finds nothing switched on and visits every place on the list. The third runs without -CalyxDebug: F9 does nothing and the server refuses every row.
CalyxDebugCheck.cpp plays the parts. Last, the save is checked for one receipt and one audit row for each change.
--only play, again or off repeats a single session. "again" needs a save, so it always runs "play" first.
Three to four minutes. Pictures and logs go to results/debug-<time>, the save to Calyx/Saved/ProfileTests. Nothing leaves this PC.
"""
import argparse
import ast
from contextlib import closing
import os
import re
import sqlite3
import struct
import time

from check_profiles import _read_text, _verify_loopback_only_endpoints, _wait_port_free
from local_runtime import ROOT, LocalRuntime
from profile_backup import verify_database
import shard_report

BIG, SMALL = (2560, 1440), (1280, 720)
SHOTS = {"play": (BIG, ("character", "character_on", "world", "world_west_depot", "machines", "combat", "town", "mark_and_labels")),
         "again": (SMALL, ("small_character", "small_world", "small_machines", "small_combat", "small_town"))}
GRANTS = {"play": ("finish-step", "give-gear", "level", "shards"), "again": ("reset-job", "salvage", "sunleaf", "weapons"), "off": ()}


def check_places():
    """The menu's places have to be the ones on the map."""
    tree = ast.parse((ROOT / "scripts" / "world_plan_map.py").read_text(encoding="utf-8"))
    plan = next(ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign) and getattr(n.targets[0], "id", "") == "PLACES")
    plan = {name: (east, north) for east, north, name, *_ in plan}
    source = (ROOT / "Calyx" / "Source" / "Calyx" / "CalyxDebugPlaces.cpp").read_text(encoding="utf-8")
    menu = {name: (float(east), float(north)) for name, east, north in re.findall(r'TEXT\("world\.[\w-]+"\), \w+, TEXT\("([^"]+)"\), (-?[\d.]+), (-?[\d.]+)', source)}
    extra = {"The hunting ground", "The Foundry arena"}  # not on the map of the valley
    wrong = [f"{name}: map {plan.get(name)}, menu {menu.get(name)}" for name in sorted(set(plan) | set(menu) - extra) if plan.get(name) != menu.get(name)]
    if wrong:
        raise SystemExit("CalyxDebugPlaces.cpp and world_plan_map.py disagree:\n  " + "\n  ".join(wrong))
    print(f"Places: all {len(plan)} on the map are in the menu", flush=True)


def session(out, part, common):
    folder = out / part
    folder.mkdir()
    on = part != "off"
    size = SHOTS[part][0] if on else None
    with LocalRuntime(folder, drawn=int(on), plain=2 - int(on)) as rt:
        _wait_port_free(rt.port)
        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", "-nullrhi", f"-port={rt.port}", f"-CalyxDebugCheck={'server' if on else 'refuse'}",
                                     *(["-CalyxDebug"] if on else []), *(["-CalyxDebugSeed"] if part == "play" else []), *common])
        rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed, 60, "No loopback server")
        look = ["-RenderOffscreen", "-windowed", "-ForceRes", f"-ResX={size[0]}", f"-ResY={size[1]}", f"-CalyxDebugShots={out}",
                "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0"] if on else ["-nullrhi"]
        # The player is never told that debug is on. It has to follow from the server alone.
        player = rt.start("player", [f"127.0.0.1:{rt.port}", "-game", f"-CalyxDebugCheck={part}", *look, *common], render=on)
        rt.until(lambda: player.poll() is not None or server.poll() is not None or "DEBUGCHECK FAIL" in _read_text(folder / "player.log"), 170, "The player did not finish in time")
    faults = []
    for who in ("server", "player"):
        lines = _read_text(folder / f"{who}.log").splitlines()
        print("\n".join(f"{part}, {who}: {s.split('DEBUGCHECK ')[-1]}" for s in lines if "DEBUGCHECK " in s), flush=True)
        faults += [f"{who}: {s}" for s in lines if "DEBUGCHECK FAIL" in s or "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:3]
        if who == "player" and not any("DEBUGCHECK PASS" in s for s in lines):
            faults.append("the player did not finish")
    served = _read_text(folder / "server.log")
    for need in {"play": ("a blow took health", "five blows with no damage taken"), "off": ("the server refused all",)}.get(part, ()):
        if need not in served:
            faults.append(f"server: never got to \"{need}\"")
    _verify_loopback_only_endpoints(folder)
    if faults:
        raise SystemExit("The debug menu failed:\n  " + "\n  ".join(faults) + f"\nSee {folder}")
    for shot in SHOTS[part][1] if on else ():
        path = out / f"{shot}.png"
        head = path.read_bytes()[:24] if path.is_file() else b""
        if len(head) < 24 or struct.unpack(">II", head[16:24]) != size:
            raise SystemExit(f"{path} is missing or the wrong size")


def check_save(path, parts):
    grants = sorted(f"debug_menu.{row}" for part in parts for row in GRANTS[part])
    verify_database(path)
    with closing(sqlite3.connect(f"file:{path.as_posix()}?mode=ro", uri=True)) as db:
        audit = sorted(re.search(r"from:(\S+)", row[0])[1] for row in db.execute("SELECT summary FROM audit_log WHERE action = 'debug_menu'"))
        receipts = db.execute("SELECT COUNT(*) FROM grant_receipts WHERE action = 'debug_menu'").fetchone()[0]
        level = db.execute("SELECT level FROM characters").fetchone()[0]
        paid = db.execute("SELECT COUNT(*) FROM audit_log WHERE summary LIKE '%gain:debug_menu.xp:%:500%'").fetchone()[0]
        town = db.execute("SELECT COUNT(*) FROM audit_log WHERE action = 'debug_town_reset'").fetchone()[0]
    if town != ("again" in parts):
        raise SystemExit(f"Expected one audit row for the town reset, got {town}")
    print("Audit rows:", ", ".join(audit))
    if paid != 1:
        raise SystemExit(f"Expected one audit row for 500 experience, got {paid}")
    if audit != grants or receipts != len(grants) or level != 11:
        raise SystemExit(f"Expected {grants} once each, {len(grants)} receipts and level 11. Got {receipts} receipts and level {level}")
    if shard_report.main([str(path)]):
        raise SystemExit("The shard report failed")


def run():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--only", choices=("play", "again", "off"))
    only = parser.parse_args().only
    check_places()
    out = ROOT / "results" / time.strftime("debug-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    test_id = f"debug{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    common = ["-notracethreading", "-CalyxProfiles", "-CalyxLocalGuests", f"-CalyxProfileTest={test_id}"]
    parts = {"play": ("play",), "again": ("play", "again"), "off": ("play", "off"), None: ("play", "again", "off")}[only]
    for part in parts:
        session(out, part, common)
    check_save(ROOT / "Calyx" / "Saved" / "ProfileTests" / test_id / "Reach.sqlite", parts)
    print("The debug menu works:", out)


if __name__ == "__main__":
    run()
