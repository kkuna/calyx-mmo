"""Is experience paid at the kill, to the right people and in the right amount? One local server and two Seekers.

python scripts/check_experience.py

A level 1 Seeker fells a Scrap-Hound while a level 4 one stands beside them without helping. Then the two form a party and the level 1 Seeker fells
the next one. Last, the level 1 Seeker is defeated. CalyxExperienceCheck.cpp plays the parts. The amounts are worked out here once more, from the
rules in docs/11-levels-and-experience.md, and compared with what the server paid, what the players' screens were told and what the save holds.
About a minute and a half. Pictures and logs go to results/experience-<time>, the save to Calyx/Saved/ProfileTests. Nothing leaves this PC.
"""
from contextlib import closing
import os
import re
import sqlite3
import struct
import time

import experience_report
from check_bull_save import LEVEL_XP_TABLE
from check_profiles import _read_text, _verify_loopback_only_endpoints, _wait_port_free
from local_runtime import ROOT, LocalRuntime
from profile_backup import verify_database

SIZE = (1280, 720)
GAP = {2: 1.2, 1: 1.1, 0: 1.0, -1: 1.0, -2: .8, -3: .55, -4: .3}


def worth(level, parts, highest, share):
    gap = max(-5, min(2, level - highest))
    return int((40 + 10 * level) * (1 + .1 * min(3, parts)) * GAP.get(gap, .1) * share + .5)


def expect(what, got, want):
    print(f"{what}: {got}", flush=True)
    if got != want:
        raise SystemExit(f"{what}: expected {want}, got {got}")


def run():
    out = ROOT / "results" / time.strftime("experience-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    test_id = f"levels{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    common = ["-notracethreading", "-CalyxProfiles", "-CalyxLocalGuests", f"-CalyxProfileTest={test_id}"]
    save = ROOT / "Calyx" / "Saved" / "ProfileTests" / test_id / "Reach.sqlite"

    with LocalRuntime(out) as rt:
        _wait_port_free(rt.port)
        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", "-nullrhi", f"-port={rt.port}", "-CalyxExperienceCheck=server", *common])
        rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed, 60, "No loopback server")
        if server.poll() is not None or "EXPERIENCECHECK SEEDED" not in _read_text(out / "server.log"):
            raise SystemExit("The server stopped or the test Seekers were not made. See server.log")
        one = rt.start("one", [f"127.0.0.1:{rt.port}", "-game", "-CalyxExperienceCheck=one", "-RenderOffscreen", "-windowed", "-ForceRes",
                               f"-ResX={SIZE[0]}", f"-ResY={SIZE[1]}", f"-CalyxExperienceShots={out}",
                               "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0", *common], render=True)
        two = rt.start("two", [f"127.0.0.1:{rt.port}", "-game", "-CalyxExperienceCheck=two", "-nullrhi", *common])
        rt.until(lambda: (one.poll() is not None and two.poll() is not None) or server.poll() is not None
                 or any("EXPERIENCECHECK FAIL" in _read_text(out / f"{who}.log") for who in ("server", "one", "two")), 140, "The Seekers did not finish in time")

    logs, faults = {}, []
    for who in ("server", "one", "two"):
        lines = _read_text(out / f"{who}.log").splitlines()
        logs[who] = [s.split("EXPERIENCECHECK ")[-1] for s in lines if "EXPERIENCECHECK " in s]
        print("\n".join(f"{who}: {s}" for s in logs[who]), flush=True)
        faults += [f"{who}: {s}" for s in lines if "EXPERIENCECHECK FAIL" in s or "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:3]
        if not any(s.startswith("PASS") for s in logs[who]):
            faults.append(f"{who} did not finish")
    _verify_loopback_only_endpoints(out)
    if faults:
        raise SystemExit("The experience check failed:\n  " + "\n  ".join(faults) + f"\nSee {out}")

    paid = {m[1]: tuple(map(int, m.groups()[1:])) for s in logs["server"] if (m := re.match(r"PAID (\w+) level=(\d+) parts=(\d+) one=(\d+) two=(\d+)", s))}
    level, parts = paid["alone"][:2]
    alone = worth(level, parts, 1, 1)
    expect("Alone, and a bystander outside the party", paid["alone"], (level, parts, alone, 0))
    level, parts = paid["party"][:2]
    shared = worth(level, parts, 4, .85)
    expect("In a party of two, measured from the level 4 friend", paid["party"], (level, parts, shared, shared))
    expect("Lost by a defeat", [s for s in logs["server"] if s.startswith("DEFEATED")], ["DEFEATED lost=0"])
    faded = level if level <= 2 else 0
    last = f"LINE amount={shared} level={faded} share=85"
    expect("Lines on the first screen", [s for s in logs["one"] if s.startswith("LINE")], [f"LINE amount={alone} level=0 share=0", last])
    expect("Lines on the second screen", [s for s in logs["two"] if s.startswith("LINE")], [last])
    for shot in ("gain_alone", "gain_party"):
        path = out / f"{shot}.png"
        head = path.read_bytes()[:24] if path.is_file() else b""
        if len(head) < 24 or struct.unpack(">II", head[16:24]) != SIZE:
            raise SystemExit(f"{path} is missing or the wrong size")

    verify_database(save)
    with closing(sqlite3.connect(f"file:{save.as_posix()}?mode=ro", uri=True)) as db:
        expect("Totals in the save", db.execute("SELECT xp FROM characters ORDER BY id").fetchall(), [(alone + shared,), (LEVEL_XP_TABLE[3] + shared,)])
        expect("Receipts", db.execute("SELECT character_id, COUNT(*), COUNT(DISTINCT grant_key) FROM grant_receipts WHERE grant_key LIKE 'kill:%' "
                                      "GROUP BY character_id ORDER BY character_id").fetchall(), [("local_char_01", 2, 2), ("local_char_02", 1, 1)])
        log = [s for row in db.execute("SELECT summary FROM audit_log ORDER BY character_id, id") for s in re.findall(r"gain:\S+", row[0])]
    expect("Log", log, [f"gain:kill.hound:{paid['alone'][0]}:1:{alone}", f"gain:kill.hound:{level}:1:{shared}", f"gain:kill.hound:{level}:4:{shared}"])
    if experience_report.main([str(save)]):
        raise SystemExit("The experience report failed")
    print("Experience is paid as written:", out)


if __name__ == "__main__":
    run()
