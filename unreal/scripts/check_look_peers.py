"""Does a friend see the same looks? One real local server, a Seeker who changes between pieces of every quality, and a friend who joins late.

python scripts/check_look_peers.py                             the Arc-Spear and the Hunter Bow
python scripts/check_look_peers.py --pair ShockMaul,HunterBow  another two: one in her hand, one on her back
python scripts/check_look_peers.py --moving                     instead: does a friend see her run, turn about and stop with feet that hold?
python scripts/check_look_peers.py --fighting                   instead: every attack of the first weapon of the pair, as a friend sees it, in sheet.png

The server first writes a Seeker with both weapons, a visor and a cuirass of each quality into a new isolated save, then hosts it. The owner
enters in epic pieces. Only then does the friend join, which makes the first scene a late join. The owner then puts on the mantle and the rare,
uncommon and common pieces through the gear sheet's own requests. In each scene the friend compares mesh, finish, shoulders and cape on the other
Seeker with what CalyxGearLooks should give, and takes two pictures. CalyxLookPeerCheck.cpp plays the parts. About two minutes.
Pictures and logs go to results/lookpeers-<time>, the save to Calyx/Saved/ProfileTests. Nothing leaves this PC.
"""
import argparse
import os
import struct
import time

from check_profiles import _read_text, _verify_loopback_only_endpoints, _wait_port_free
from local_runtime import ROOT, LocalRuntime

SCENES = ("epic_late_join", "epic_mantle", "rare", "uncommon", "common")
SIZE = (1280, 720)


WEAPONS = ("ArcSpear", "HunterBow", "ShockMaul", "PulseStaff", "MenderStaff")


def run(pair, moving=False, fighting=False):
    out = ROOT / "results" / (time.strftime("lookpeers-%Y%m%d-%H%M%S") + ("-moving" if moving else "-fighting" if fighting else ""))
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    common = ["-notracethreading", "-CalyxProfiles", "-CalyxLocalGuests", "-CalyxLookPeerPair=" + "+".join(pair), f"-CalyxProfileTest=look{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}", *(["-CalyxLookPeerMove"] if moving else ["-CalyxLookPeerFight"] if fighting else [])]
    logs = {name: out / f"{name}.log" for name in ("server", "owner", "friend")}
    with LocalRuntime(out) as rt:
        _wait_port_free(rt.port)
        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", "-nullrhi", f"-port={rt.port}", "-CalyxLookPeer=server", *common])
        rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed, 60, "No loopback server")
        if server.poll() is not None or "LOOKPEER SEEDED" not in _read_text(logs["server"]):
            raise SystemExit(f"The test Seeker was not made. See {logs['server']}")
        owner = rt.start("owner", [f"127.0.0.1:{rt.port}", "-game", "-nullrhi", "-CalyxLookPeer=owner", *common])
        rt.until(lambda: owner.poll() is not None or "LOOKPEER DRESSED" in _read_text(logs["owner"]), 90, "The owner never entered")
        friend = None
        if owner.poll() is None:
            friend = rt.start("friend", [
                f"127.0.0.1:{rt.port}", "-game", "-RenderOffscreen", "-windowed", "-ForceRes", f"-ResX={SIZE[0]}", f"-ResY={SIZE[1]}",
                "-CalyxLookPeer=friend", f"-CalyxLookPeerShots={out}", "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0", *common], render=True)
            rt.until(lambda: friend.poll() is not None or server.poll() is not None, 240, f"Check {logs['friend']}")
    faults = []
    for name, path in logs.items():
        lines = _read_text(path).splitlines()
        print("\n".join(f"{name}: {s.split('LOOKPEER ')[-1]}" for s in lines if "LOOKPEER " in s))
        faults += [f"{name}: {s}" for s in lines if "LOOKPEER FAIL" in s or "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:3]
    if "LOOKPEER PASS" not in _read_text(logs["friend"]):
        faults.append("the friend did not see every scene")
    if moving and len(list(out.glob("moving_*.png"))) < 24:
        faults.append("pictures of the run are missing")
    if fighting:
        from PIL import Image
        files = sorted(out.glob("fight_*.png"))
        if len(files) < 72:
            faults.append("pictures of the fight are missing")
        sheet = Image.new("RGB", (240 * 12, 270 * ((len(files) + 11) // 12 or 1)))
        for i, f in enumerate(files):
            s = Image.open(f).convert("RGB")
            sheet.paste(s.crop((SIZE[0] // 2 - 320, 0, SIZE[0] // 2 + 320, 720)).resize((240, 270)), (i % 12 * 240, i // 12 * 270))
            f.unlink()
        sheet.save(out / "sheet.png")
    for scene in () if moving or fighting else SCENES:
        for side in ("back", "front"):
            path = out / f"friend_{scene}_{side}.png"
            head = path.read_bytes()[:24] if path.is_file() else b""
            if len(head) < 24 or struct.unpack(">II", head[16:24]) != SIZE:
                faults.append(f"{path.name} is missing or the wrong size")
    _verify_loopback_only_endpoints(out)
    if faults:
        raise SystemExit("Looks differ between players:\n  " + "\n  ".join(faults) + f"\nSee {out}")
    print("A friend sees her move:" if moving else "A friend sees her fight:" if fighting else "A friend sees every look:", out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--pair", default="ArcSpear,HunterBow", help="two different weapons, separated by a comma: " + ", ".join(WEAPONS))
    parser.add_argument("--moving", action="store_true", help="watch her run instead of her clothes")
    parser.add_argument("--fighting", action="store_true", help="watch every attack of the first weapon")
    o = parser.parse_args()
    chosen = o.pair.split(",")
    if len(set(chosen)) != 2 or any(w not in WEAPONS for w in chosen):
        raise SystemExit("Name two different weapons of " + ", ".join(WEAPONS))
    run(chosen, o.moving, o.fighting)
