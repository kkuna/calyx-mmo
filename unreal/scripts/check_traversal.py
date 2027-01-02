"""The Seeker's own moves: do the slide and the vault keep their rules, and does everybody see the same one?

    python scripts/check_traversal.py            both parts at once, about a minute
    python scripts/check_traversal.py --alone    only the rules, without a server
    python scripts/check_traversal.py --film     strips of pictures instead, each move from the side and from in front
    python scripts/check_traversal.py --peers    only the server, the owner and a friend, with 100 ms ping

Nothing is drawn. CalyxTraversalCheck.cpp plays the parts and says what it saw. Alone, she slides on the flat, down and up hills, out of a jump,
a dodge and an attack, into a wall, under a beam and off an edge, and vaults a block in the Reach. With a friend, the server, the owner and the friend each write down where each
slide began and ended, and this script compares them. Logs go to results/traversal-<time>.
"""
import argparse
import re
import time

from local_runtime import LocalRuntime, ROOT

LAG = 50  # ms each way
SHAKEN = 0.1  # the share of moves the server corrects although nothing is wrong, to see that making them again changes nothing
TURNS = 6
JUMP_TURN = 3
CORRECTION_CM = 5
FRAME_CM = 13  # one frame at a sprint. A forced correction now and then costs that much, without a slide too. Once in a run is let through
APART_CM = 8


def text(path):
    return path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""


def compare(out):
    """What the three saw, as faults. Prints the numbers."""
    faults, began, rest, low, slips = [], {}, {}, {}, []
    logs = {who: text(out / f"{who}.log") for who in ("server", "owner", "friend")}
    for who, log in logs.items():
        began[who], rest[who], low[who] = {}, {}, {}
        for turn, move, x, y, z, half in re.findall(r"TRAVERSAL \w+ turn=(\d+) move=(\d+) at=([-.\d]+),([-.\d]+),([-.\d]+) low=(\d+)", log):
            if int(move):
                began[who][int(turn)] = (int(move), *map(float, (x, y, z)))
            else:
                low[who][int(turn)] = int(half)
        for turn, x, y, z, fell in re.findall(r"TRAVERSAL \w+ turn=(\d+) rest=([-.\d]+),([-.\d]+),([-.\d]+) jumped=(\d)", log):
            if (int(turn) == JUMP_TURN) != bool(int(fell)):
                faults.append(f"turn {turn}: {who} {'saw a jump' if int(fell) else 'saw no jump'}")
            rest[who][int(turn)] = tuple(map(float, (x, y, z)))
    corrected = {int(t): (int(n), float(cm), float(dodge)) for t, n, cm, dodge in re.findall(r"TRAVERSAL owner turn=(\d+) corrections=(\d+) shift=([.\d]+) dodge=([.\d]+)", logs["owner"])}

    def apart(a, b):
        return sum((p - q) ** 2 for p, q in zip(a, b)) ** .5
    for turn in range(1, TURNS + 1):
        if any(turn not in began[who] or turn not in rest[who] for who in logs) or turn not in corrected:
            faults.append(f"turn {turn} was not seen by all three")
            continue
        same = {who: apart(rest["server"][turn], rest[who][turn]) for who in ("owner", "friend")}
        count, cm, dodge = corrected[turn]
        print(f"turn {turn}: owner corrected {count} times, which moved her {cm:.1f} cm at most. Where she came to rest: owner {same['owner']:.1f} cm and friend "
              f"{same['friend']:.1f} cm from the server. The friend saw her capsule at {low['friend'].get(turn)}, from {apart(began['server'][turn][1:], began['friend'][turn][1:]):.0f} cm off"
              + (f". A correction in the dodge after it moved her {dodge:.0f} cm" if dodge > CORRECTION_CM else ""))
        if CORRECTION_CM < cm <= FRAME_CM:
            slips.append(turn)
        elif cm > CORRECTION_CM:
            faults.append(f"turn {turn}: the owner was moved {cm} cm")
        faults += [f"turn {turn}: {who} ends {d:.1f} cm from the server" for who, d in same.items() if d > APART_CM]
        if len({began[who][turn][0] for who in logs}) > 1:
            faults.append(f"turn {turn}: not the same move")
        if low["friend"].get(turn) != low["server"].get(turn):
            faults.append(f"turn {turn}: the friend did not see the low capsule")
    if len(slips) > 1:
        faults.append(f"turns {slips}: the owner was moved by a frame")
    if not sum(n for n, *_ in corrected.values()):
        faults.append("no correction arrived at all, so this said nothing about them")
    return faults


def film():
    from PIL import Image
    out = ROOT / "results" / time.strftime("traversal-%Y%m%d-%H%M%S-film")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    with LocalRuntime(out, drawn=1, plain=0) as rt:
        game = rt.start("film", ["/Game/Calyx/Clearing", "-game", "-RenderOffscreen", "-windowed", "-ForceRes", "-ResX=1280", "-ResY=720", "-notracethreading",
                                 "-CalyxTraversalCheck", "-CalyxTraversalFilm=" + str(out), "-UseFixedTimeStep", "-FPS=30",
                                 "-ExecCmds=t.MaxFPS 0,t.IdleWhenNotForeground 0"], render=True)
        rt.until(lambda: game.poll() is not None, 240, f"Check {out}")
    items = sorted({p.name[:2] for p in out.glob("??_??.png")})
    for item in items:
        shots = [Image.open(p).convert("RGB").crop((340, 120, 940, 600)).resize((300, 240)) for p in sorted(out.glob(f"{item}_??.png"))]
        sheet = Image.new("RGB", (300 * 7, 240 * ((len(shots) + 6) // 7)))
        for i, s in enumerate(shots):
            sheet.paste(s, (i % 7 * 300, i // 7 * 240))
        sheet.save(out / f"strip_{item}.png")
    if not items:
        raise SystemExit(f"No pictures. See {out}")
    print(len(items), "strips")


def run(alone, peers):
    out = ROOT / "results" / time.strftime("traversal-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    with LocalRuntime(out, drawn=0, plain=int(alone) + 3 * int(peers)) as rt:
        started = []
        if alone:
            # Every step is a sixtieth of a second of game time, as fast as the processor manages.
            started.append(rt.start("alone", ["/Game/Calyx/Clearing", "-game", "-nullrhi", "-notracethreading", "-CalyxTraversalCheck",
                                              "-UseFixedTimeStep", "-FPS=60", "-ExecCmds=t.MaxFPS 0,t.IdleWhenNotForeground 0"]))
        if peers:
            plain = "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0"
            base = ["-nullrhi", "-notracethreading", "-CalyxLocalGuests", f"-PktLag={LAG}"]
            server = rt.start("server", ["/Game/Calyx/Clearing", "-server", f"-port={rt.port}", "-CalyxTraversalPeer=server", *base,
                                         f"{plain},p.NetForceClientAdjustmentPercent {SHAKEN}"])
            rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed, 60, "No loopback server")
            owner = rt.start("owner", [f"127.0.0.1:{rt.port}", "-game", "-CalyxTraversalPeer=owner", plain, *base])
            rt.until(lambda: owner.poll() is not None or server.poll() is not None or "Join succeeded" in text(out / "server.log"), 60, "The owner never joined")
            rt.start("friend", [f"127.0.0.1:{rt.port}", "-game", "-CalyxTraversalPeer=friend", plain, *base])
            started.append(owner)
        rt.until(lambda: all(p.poll() is not None for p in started) or (peers and server.poll() is not None), 120, f"Check {out}")
        if peers:
            time.sleep(1)  # the last words of the others
    faults = compare(out) if peers else []
    for path in sorted(out.glob("*.log")):
        log = text(path)
        if path.stem == "alone":
            print("\n".join(s.split("TRAVERSAL ", 1)[1] for s in log.splitlines() if "TRAVERSAL " in s))
        faults += [f"{path.stem}: {s.split(': ', 1)[-1]}" for s in log.splitlines() if "LogCalyx: Error:" in s or "Ensure condition failed" in s or "Fatal error" in s][:5]
        if path.stem in ("alone", "owner") and "TRAVERSAL PASS" not in log:
            faults.append(f"{path.stem} did not pass")
    if faults:
        raise SystemExit("Traversal check failed:\n  " + "\n  ".join(faults) + f"\nSee {out}")
    print("Traversal check passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--alone", action="store_true")
    parser.add_argument("--peers", action="store_true")
    parser.add_argument("--film", action="store_true")
    o = parser.parse_args()
    film() if o.film else run(o.alone or not o.peers, o.peers or not o.alone)
