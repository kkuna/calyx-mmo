"""Do Nell's commissions and retuning hold up in a real game? One local server, two Seekers and a restart.

python scripts/check_forge.py

The server first writes two Seekers into a new isolated save. One of them claims a Bellow-Bull with both valves broken, twice, and then orders a piece
at the forge with real key presses. The other sends false orders and sends the real one twice. Both then pay for a retune and leave before choosing.
After a server restart both come back to the same choice: one takes the new stats, the other keeps the old. CalyxForgeCheck.cpp plays the parts.
Last, the save itself is checked: one receipt and one audit row for each piece of work, and no stat that was not on offer.
About two minutes. Pictures and logs go to results/forge-<time>, the save to Calyx/Saved/ProfileTests. Nothing leaves this PC.
"""
from contextlib import closing
import os
import sqlite3
import struct
import time

from check_profiles import _read_text, _verify_loopback_only_endpoints, _wait_port_free
from local_runtime import ROOT, LocalRuntime
from profile_backup import verify_database
import shard_report

SIZE = (1280, 720)
SHOTS = ("valves_arrive", "order_first", "order_ready", "order_made", "retune_ask", "retune_hold", "retune_choice", "choice_after_restart", "new_stats_taken")
WORK = [("commission", 2), ("retune", 3), ("retune_choice", 3)]
PURSES = "SELECT id, shards, salvage FROM characters ORDER BY id"


def host(rt, common, *more):
    _wait_port_free(rt.port)
    server = rt.start("server", ["/Game/Calyx/Clearing", "-server", "-nullrhi", f"-port={rt.port}", "-CalyxForgeCheck=server", *more, *common])
    rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed, 60, "No loopback server")
    if server.poll() is not None:
        raise SystemExit(f"The server stopped. See {rt.out}")
    return server


def play(rt, who, out, common, *more):
    look = (["-RenderOffscreen", "-windowed", "-ForceRes", f"-ResX={SIZE[0]}", f"-ResY={SIZE[1]}", f"-CalyxForgeShots={out}",
             "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0"] if who == "two" else ["-nullrhi"])
    return rt.start(who, [f"127.0.0.1:{rt.port}", "-game", f"-CalyxForgeCheck={who}", *look, *more, *common], render=who == "two")


def rows(path, sql):
    with closing(sqlite3.connect(f"file:{path.as_posix()}?mode=ro", uri=True)) as db:
        return db.execute(sql).fetchall()


def expect(what, got, want):
    print(f"{what}: {got}")
    if got != want:
        raise SystemExit(f"{what}: expected {want}, got {got}")


def waiting(path):
    """Seeker, piece, old roll, new roll: every retune that waits for a choice."""
    found = rows(path, "SELECT c.name, i.uid, i.roll, i.pending FROM items i JOIN characters c ON c.id = i.owner_id WHERE i.pending <> '' ORDER BY c.name")
    return [(name, uid, roll, f"{roll.split(';')[0]};{new}") for name, uid, roll, new in found]


def check_save(path, offered, paid):
    verify_database(path)
    for table in ("grant_receipts", "audit_log"):
        expect(table, rows(path, f"SELECT action, COUNT(*) FROM {table} WHERE action IN ('commission', 'retune', 'retune_choice') GROUP BY action ORDER BY action"), WORK)
    expect("Choices still open", waiting(path), [])
    expect("Shards and salvage since the restart", rows(path, PURSES), paid)
    for name, uid, old, new in offered:
        expect(f"{name} kept", rows(path, f"SELECT roll FROM items WHERE uid = '{uid}'"), [(old if name == "Forge One" else new,)])
    expect("Valves left", rows(path, "SELECT quantity FROM machine_parts ORDER BY character_id"), [(0,), (0,)])
    expect("Valves in the audit log", rows(path, "SELECT COUNT(*) FROM audit_log WHERE summary LIKE '%part_1:30:0%'"), [(2,)])
    if shard_report.main([str(path)]):
        raise SystemExit("The shard report failed")


def run():
    out = ROOT / "results" / time.strftime("forge-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    test_id = f"forge{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    common = ["-notracethreading", "-CalyxProfiles", "-CalyxLocalGuests", f"-CalyxProfileTest={test_id}"]
    save = ROOT / "Calyx" / "Saved" / "ProfileTests" / test_id / "Reach.sqlite"

    def act(folder, *more, seed=False):
        folder.mkdir(exist_ok=True)
        with LocalRuntime(folder) as rt:
            server = host(rt, common, *more, *(["-CalyxForgeSeed"] if seed else []))
            if seed and "FORGECHECK SEEDED" not in _read_text(folder / "server.log"):
                raise SystemExit("The test Seekers were not made. See server.log")
            both = [play(rt, who, out, common, *more) for who in ("two", "one")]
            rt.until(lambda: all(p.poll() is not None for p in both) or server.poll() is not None
                     or any("FORGECHECK FAIL" in _read_text(folder / f"{who}.log") for who in ("one", "two")), 130, "The Seekers did not finish in time")
        faults = []
        for who in ("server", "one", "two"):
            lines = _read_text(folder / f"{who}.log").splitlines()
            print("\n".join(f"{who}: {s.split('FORGECHECK ')[-1]}" for s in lines if "FORGECHECK " in s), flush=True)
            faults += [f"{who}: {s}" for s in lines if "FORGECHECK FAIL" in s or "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:3]
            if who != "server" and not any("FORGECHECK PASS" in s for s in lines):
                faults.append(f"{who} did not finish")
        _verify_loopback_only_endpoints(folder)
        if faults:
            raise SystemExit("The forge failed:\n  " + "\n  ".join(faults) + f"\nSee {folder}")

    act(out, seed=True)
    offered, paid = waiting(save), rows(save, PURSES)
    if len(offered) != 2:
        raise SystemExit(f"Both Seekers should have left with a choice open: {offered}")
    act(out / "after-restart", "-CalyxForgeBack")
    for shot in SHOTS:
        path = out / f"{shot}.png"
        head = path.read_bytes()[:24] if path.is_file() else b""
        if len(head) < 24 or struct.unpack(">II", head[16:24]) != SIZE:
            raise SystemExit(f"{path} is missing or the wrong size")
    check_save(save, offered, paid)
    print("Nell's forge works:", out)


if __name__ == "__main__":
    run()
