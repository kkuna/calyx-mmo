"""The machines of the valley: how they grow, group, warn, sleep and wake, and what an empty server costs.

    python scripts/check_population.py             two Seekers of level 3 and 7, the second one arriving late
    python scripts/check_population.py --render    the same, with pictures of a pack, a herd, the pass guard and an Alpha
    python scripts/check_population.py --cost      an ordinary server with nobody in it, for a minute
"""
import argparse
import json
import re
import socket
import time

from local_runtime import LocalRuntime, PORT, ROOT

COST = re.compile(r"SERVERCOST at=(\d+) ticks=(\d+) rate=([\d.]+) mean=([\d.]+) p50=([\d.]+) p99=([\d.]+) max=([\d.]+) "
                  r"machines=(\d+) awake=(\d+) players=(\d+) usedMB=(\d+)")


def report(name):
    out = ROOT / "results" / time.strftime(f"{name}-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(("127.0.0.1", PORT))
    return out


def cost(extra=()):
    out = report("population-cost")
    log = out / "server.log"
    with LocalRuntime(out) as rt:
        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", f"-port={PORT}", "-nullrhi", "-notracethreading",
                                     "-CalyxServerCost", *extra])
        read = lambda: log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
        rt.until(lambda: server.poll() is not None or len(COST.findall(read())) >= 9, 200, f"See {log}")
    rows = COST.findall(read())
    errors = [line for line in read().splitlines() if "LogCalyx: Error:" in line or "Ensure condition failed" in line]
    print("\n".join(errors[:20]))
    # The first half minute is still starting up.
    for at, ticks, rate, mean, p50, p99, most, machines, awake, players, used in rows[3:]:
        print(f"{at:>4} s  {rate:>5} updates a second  work {mean} ms mean, {p50} middle, {p99} p99  {machines} machines, {awake} awake  {used} MB")
    print("Peak private MiB", json.loads((out / "memory.json").read_text())["peakPrivateMiB"])
    if errors or len(rows) < 9:
        raise SystemExit(f"Cost run failed. See {log}")


def rows(text, tag):
    """The 'kind=Sower level=1 ...' rows after a tag."""
    found = []
    for line in re.findall(rf"POPCHECK {tag} (kind=.+)", text):
        row = dict(re.findall(r"(\w+)=(\S+)", line))
        row["x"], row["y"] = float(row["x"]), float(row["y"])
        found.append(row)
    return found


def check(render=False):
    out = report("population")
    read = lambda name: (out / f"{name}.log").read_text(encoding="utf-8", errors="replace") if (out / f"{name}.log").exists() else ""
    levels = "-CalyxSeekerLevels=3,7"
    quiet = ["-nullrhi", "-notracethreading", "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0", "-CalyxLocalGuests", levels]
    shown = ["-RenderOffscreen", "-windowed", "-ForceRes", "-ResX=1920", "-ResY=1080", "-notracethreading",
             f"-CalyxPopulationView={out}", "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0", "-CalyxLocalGuests", levels]
    with LocalRuntime(out) as rt:
        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", f"-port={PORT}", "-CalyxPopulationCheck",
                                     *(["-CalyxPopulationShots"] if render else []), *quiet])
        rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", PORT) in rt.observed, 60, "No loopback server")
        over = lambda: server.poll() is not None or "POPCHECK SERVER " in read("server")
        first = rt.start("one", [f"127.0.0.1:{PORT}", "-game", "-CalyxPopulationRole=1", *(shown if render else quiet)], render=render)
        # The late one starts to load once the herd runs, and arrives while the first stands at the pass.
        rt.until(lambda: over() or first.poll() is not None or "POPCHECK HERD" in read("server"), 260 if render else 200, f"The first Seeker got stuck. See {out}")
        if not over() and first.poll() is None:
            second = rt.start("two", [f"127.0.0.1:{PORT}", "-game", "-CalyxPopulationRole=2", *quiet])
            rt.until(lambda: over() or first.poll() is not None or second.poll() is not None, 200, f"The late Seeker got stuck. See {out}")
        time.sleep(1)
    said, one, two = read("server"), read("one"), read("two")
    for line in re.findall(r"POPCHECK ((?!STAGE|SERVERSTATE).+)", said):
        print(line.strip())

    problems = []
    if "POPCHECK SERVER PASS" not in said:
        problems.append("the server did not finish")
    for name, text in (("server", said), ("one", one), ("two", two)):
        problems += [f"{name}: {line.strip()[:200]}" for line in text.splitlines()
                     if "LogCalyx: Error:" in line or "Ensure condition failed" in line or "POPCHECK CLIENT FAIL" in line]
    jumps = re.findall(r"POPCHECK CLIENT JUMP .+", two)
    problems += [f"the late Seeker saw a machine jump: {line}" for line in jumps if "dead=1" not in line][:3]

    # What the late one was told has to be what the server knew.
    truth, told = rows(said, "SERVERSTATE"), rows(two, "CLIENTSTATE")
    same = lambda a, b: all(a[k] == b[k] for k in ("kind", "level", "tier", "hp", "dead")) and abs(a["x"] - b["x"]) < 500 and abs(a["y"] - b["y"]) < 500
    wrong = [row for row in truth if not any(same(row, it) for it in told)]
    problems += [f"the late Seeker was told something else about {row}" for row in wrong]
    if not any(row["dead"] == "1" for row in truth) or not any(row["hp"] != "0/" and row["dead"] == "0" and len(set(row["hp"].split("/"))) == 2 for row in truth):
        problems.append("the late Seeker met no hurt machine and no fallen one")
    print(f"The late Seeker was told the same about {len(truth) - len(wrong)} of {len(truth)} machines in sight")
    sees = [int(n) for n in re.findall(r"CLIENT sees=(\d+)", one)]
    print("Machines sent to the first Seeker at once:", f"{min(sees)} to {max(sees)}" if sees else "none")
    if not sees or max(sees) >= 32:
        problems.append("the first Seeker was sent every machine")

    if render:  # The plate is only drawn with a picture.
        plates = set(re.findall(r"POPCHECK PLATE (role=.+)", one))
        print("Plates:", *sorted(plates), sep="\n  ")
        for want in ("role=1 level=7 gap=4 colour=red with a skull", "role=1 level=5 gap=2 colour=orange", "role=1 level=2 gap=0 colour=plain"):
            if want not in {p.strip() for p in plates}:
                problems.append(f"no plate said {want}")
        pictures = sorted(p.name for p in out.glob("*.png"))
        print("Pictures:", ", ".join(pictures))
        if not all(any(p.startswith(name) for p in pictures) for name in ("pack", "herd", "gate")):
            problems.append("a picture is missing")
    print("Peak private MiB", json.loads((out / "memory.json").read_text())["peakPrivateMiB"])
    if problems:
        print(*problems[:20], sep="\n")
        raise SystemExit(f"Population check failed. See {out}")
    print("Population check passed.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--cost", action="store_true")
    parser.add_argument("--render", action="store_true")
    args = parser.parse_args()
    if args.cost:
        cost()
    else:
        check(args.render)
