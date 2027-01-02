"""Hold a local game open and take pictures of its screens on command. Development only.

python scripts/ui_tour.py start <name> [--players 1|2] [--seed] [--size 1920x1080] [--minutes 12]
    a local server with the debug menu and one or two drawn players, on an isolated save. Runs until "stop", or for that long
python scripts/ui_tour.py do <name> <who> "line" "line" ...
    hands lines to one, two or server, waits until they are done and prints what they answered. "-" reads the lines from standard input
python scripts/ui_tour.py stop <name>

CalyxScreenTour.cpp does what the lines say and lists them: key, down, up, mash, track, rest, text, hover, press, release, look, shot,
open, enter, debug, invite, accept, where. For the server: at, place, beside, hurt, award.
Pictures and logs go to results/uitour-<name>, the save to Calyx/Saved/ProfileTests. Nothing leaves this PC.
"""
import argparse
import os
from pathlib import Path
import sys
import time

from local_runtime import ROOT, LocalRuntime

RESULTS = ROOT / "results"


def folder(name):
    return RESULTS / f"uitour-{name}"


def start(args):
    from check_profiles import _wait_port_free
    out = folder(args.name)
    out.mkdir(parents=True, exist_ok=False)
    test_id = f"uitour{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    width, height = args.size.split("x")
    common = ["-notracethreading", "-CalyxProfiles", "-CalyxLocalGuests", f"-CalyxProfileTest={test_id}", f"-CalyxTour={out}"]
    whos = ["one", "two"][:args.players]
    for who in ["server", *whos]:
        (out / f"{who}.txt").write_text("", encoding="utf-8")
    with LocalRuntime(out, drawn=1, plain=args.players) as rt:
        _wait_port_free(rt.port)
        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", "-nullrhi", f"-port={rt.port}", "-CalyxDebug", "-CalyxTourWho=server",
                                     *(["-CalyxTourSeed"] if args.seed else []), *common])
        rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed, 90, "No loopback server")
        for who in whos:
            # Only the first is drawn. The second is there to be seen by the first.
            look = ["-RenderOffscreen", "-windowed", "-ForceRes", f"-ResX={width}", f"-ResY={height}",
                    "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0"] if who == "one" else ["-nullrhi", "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0"]
            rt.start(who, [f"127.0.0.1:{rt.port}", "-game", f"-CalyxTourWho={who}", f"-CalyxDesktopTest={test_id}{who}", *look, *common], render=who == "one")
        end = time.monotonic() + args.minutes * 60
        rt.until(lambda: (out / "stop").exists() or time.monotonic() > end or any(c.poll() is not None for c in rt.children.values()), args.minutes * 60 + 30, "")
        for name, child in rt.children.items():
            if child.poll() is not None:
                raise SystemExit(f"{name} ended by itself with {child.returncode}. See {out / (name + '.log')}")


def read(path):
    for _ in range(50):
        try:
            return path.read_text(encoding="utf-8", errors="replace")
        except FileNotFoundError:
            return ""
        except PermissionError:  # the game is writing it this moment
            time.sleep(.02)
    raise SystemExit(f"{path} stayed locked")


def do(args):
    out = folder(args.name)
    lines = sys.stdin.read().splitlines() if args.lines == ["-"] else args.lines
    lines = [line.strip() for line in lines if line.strip() and not line.startswith("#")]
    script, done, said = out / f"{args.who}.txt", out / f"{args.who}.done", out / f"{args.who}.say"
    had = len(read(said).splitlines())
    with script.open("a", encoding="utf-8", newline="\n") as file:
        file.write("\n".join([*lines, "end"]) + "\n")
    total = len(read(script).splitlines())
    deadline = time.monotonic() + args.timeout
    while int(read(done) or 0) < total:
        if time.monotonic() > deadline:
            at = int(read(done) or 0)
            raise SystemExit(f"{args.who} is still at line {at}: {read(script).splitlines()[at]}")
        time.sleep(.1)
    time.sleep(.2)
    for line in read(said).splitlines()[had:]:
        print(f"{args.who}: {line}")


def run():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    jobs = parser.add_subparsers(dest="job", required=True)
    begin = jobs.add_parser("start")
    begin.add_argument("name")
    begin.add_argument("--players", type=int, choices=(1, 2), default=1)
    begin.add_argument("--seed", action="store_true")
    begin.add_argument("--size", default="1920x1080")
    begin.add_argument("--minutes", type=float, default=12)
    line = jobs.add_parser("do")
    line.add_argument("name")
    line.add_argument("who", choices=("one", "two", "server"))
    line.add_argument("lines", nargs="+")
    line.add_argument("--timeout", type=float, default=90)
    jobs.add_parser("stop").add_argument("name")
    args = parser.parse_args()
    if args.job == "start":
        start(args)
    elif args.job == "do":
        do(args)
    else:
        (folder(args.name) / "stop").touch()


if __name__ == "__main__":
    run()
