"""Can friends build something for Sunreach together? One real local server, two Seekers who pay for it, a restart, and a third who comes later.

python scripts/check_town.py

The server first writes three Seekers with materials into a new isolated save. The second reads the board and gives with real key presses, the first
gives most of the bill with every press sent twice, and the second pays the last of it and watches the lanterns go up. Then the server restarts. The
third Seeker must find the lane lit, both names on the board and the Kettle of Salve unlocked at the forge. CalyxTownCheck.cpp plays the parts. Last,
the save itself is checked: one finished bill that equals its gifts, one receipt and one audit row for each. About three minutes.
Pictures and logs go to results/town-<time>, the save to Calyx/Saved/ProfileTests. Nothing leaves this PC.
"""
from contextlib import closing
import os
import sqlite3
import struct
import time

from check_profiles import _read_text, _verify_loopback_only_endpoints, _wait_port_free
from local_runtime import ROOT, LocalRuntime
from profile_backup import verify_database

SIZE = (1280, 720)
SHOTS = {
    "two": ("lane_dark", "board_close", "board_prompt", "panel_new", "panel_shared", "lane_lighting", "lane_lit", "panel_done"),
    "three": ("late_lane", "late_lanterns", "kettle", "temper_first", "temper_last"),
}


def host(rt, common, *more):
    _wait_port_free(rt.port)
    server = rt.start("server", ["/Game/Calyx/Clearing", "-server", "-nullrhi", f"-port={rt.port}", "-CalyxTownCheck=server", *more, *common])
    rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed, 60, "No loopback server")
    if server.poll() is not None:
        raise SystemExit(f"The server stopped. See {rt.out}")
    return server


def play(rt, who, out, common, *, render):
    look = (["-RenderOffscreen", "-windowed", "-ForceRes", f"-ResX={SIZE[0]}", f"-ResY={SIZE[1]}", f"-CalyxTownShots={out}",
             "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0"] if render else ["-nullrhi"])
    return rt.start(who, [f"127.0.0.1:{rt.port}", "-game", f"-CalyxTownCheck={who}", *look, *common], render=render)


def check_save(path):
    verify_database(path)
    with closing(sqlite3.connect(f"file:{path.as_posix()}?mode=ro", uri=True)) as db:
        bill = db.execute("SELECT shards, salvage, sunleaf, completed_utc != '' FROM town_projects").fetchall()
        gifts = db.execute("SELECT name, shards, salvage, sunleaf FROM town_gifts ORDER BY first_utc").fetchall()
        receipts = db.execute("SELECT COUNT(*) FROM grant_receipts WHERE action='town_give'").fetchone()[0]
        audits = db.execute("SELECT COUNT(*) FROM audit_log WHERE action='town_give'").fetchone()[0]
    print("Board:", bill, "Gifts:", gifts, "Receipts:", receipts, "Audit rows:", audits)
    if len(bill) != 1 or not bill[0][3] or [g[0] for g in gifts] != ["Town Two", "Town One"]:
        raise SystemExit("The save does not hold one finished project with both names")
    # Town Two gives 25 shards, then the last of each material. Town One gives each material once, whatever was pressed twice.
    if (receipts, audits) != (7, 7):
        raise SystemExit("Each gift must have exactly one receipt and one audit row")


def run():
    out = ROOT / "results" / time.strftime("town-%Y%m%d-%H%M%S")
    again = out.with_name(out.name + "-restarted")  # the runtime stops the process called "server" and keeps one log for each name
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    test_id = f"town{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    common = ["-notracethreading", "-CalyxProfiles", "-CalyxLocalGuests", f"-CalyxProfileTest={test_id}"]

    def log(name):
        return _read_text(again / "server.log" if name == "restarted" else (again if name == "three" else out) / f"{name}.log")

    with LocalRuntime(out) as rt:
        server = host(rt, common, "-CalyxTownSeed")
        if "TOWNCHECK SEEDED" not in log("server"):
            raise SystemExit("The test Seekers were not made. See server.log")
        two = play(rt, "two", out, common, render=True)
        one = play(rt, "one", out, common, render=False)
        rt.until(lambda: (one.poll() is not None and two.poll() is not None) or server.poll() is not None
                 or any("TOWNCHECK FAIL" in log(n) for n in ("one", "two")), 170, "The project was not finished in time")
    if all("TOWNCHECK PASS" in log(n) for n in ("one", "two")):
        with LocalRuntime(again, drawn=1, plain=1) as rt:
            server = host(rt, common)
            three = play(rt, "three", out, common, render=True)
            rt.until(lambda: three.poll() is not None or server.poll() is not None, 170, "The late Seeker did not finish")

    faults = []
    for name in ("server", "one", "two", "restarted", "three"):
        lines = log(name).splitlines()
        print("\n".join(f"{name}: {s.split('TOWNCHECK ')[-1]}" for s in lines if "TOWNCHECK " in s))
        faults += [f"{name}: {s}" for s in lines if "TOWNCHECK FAIL" in s or "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:3]
        if name in ("one", "two", "three") and "TOWNCHECK PASS" not in "\n".join(lines):
            faults.append(f"{name} did not finish")
    for name, shots in SHOTS.items():
        for shot in shots:
            path = out / f"{shot}.png"
            head = path.read_bytes()[:24] if path.is_file() else b""
            if len(head) < 24 or struct.unpack(">II", head[16:24]) != SIZE:
                faults.append(f"{path.name} is missing or the wrong size")
    _verify_loopback_only_endpoints(out)
    if again.is_dir():
        _verify_loopback_only_endpoints(again)
    if faults:
        raise SystemExit("The town project failed:\n  " + "\n  ".join(faults) + f"\nSee {out}")
    check_save(ROOT / "Calyx" / "Saved" / "ProfileTests" / test_id / "Reach.sqlite")
    print("Sunreach was built together:", out)


if __name__ == "__main__":
    run()
