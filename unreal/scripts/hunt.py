"""Desktop play or measured multiplayer runs for the isolated Emerald Reach / Foundry hunts."""
import argparse
import json
import os
import re
import socket
import shutil
import statistics
import subprocess
import sys
import time

from local_runtime import ROOT, CACHE, LocalRuntime
from net_traffic import summarize_net_stats


def arguments(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("mode", choices=["play", "test", "movement"])
    p.add_argument("--name")
    p.add_argument("--profiles", action="store_true", help="Use local saved Seekers instead of transient guests")
    p.add_argument("--staged", action="store_true", help="Use two packaged Windows player windows on the local editor server")
    p.add_argument("--two-windows", action="store_true",
                   help="Opt into split-PC -CalyxTwoWindows low-memory limits for two local windows")
    p.add_argument("--target", choices=["hound", "bull"], default="hound",
                   help="Encounter target for scripted test runs (default: hound)")
    p.add_argument("--saved-hunt", action="store_true",
                   help="Isolated 1-process persistent-profile Bull hunt (-CalyxProfiles -CalyxLocalGuests -CalyxProfileTest=<id>)")
    p.add_argument("--profile-test-id", default=None,
                   help="Optional unique 4..40 ASCII alphanumeric ID for --saved-hunt (directory must not preexist)")
    p.add_argument("--plain-loot", action="store_true",
                   help="For --saved-hunt: no dice, so every total is known beforehand. The default rolls loot like the real game.")
    p.add_argument("--population", action="store_true",
                   help="With test --target hound: every machine of the valley lives there too, and the server logs its cost")
    p.add_argument("--no-plants", action="store_true",
                   help="Leave out the trunks and rocks past the first region on every process, to see what they cost the server")
    p.add_argument("--players", type=int, choices=range(1, 21), default=1)
    p.add_argument("--worlds-per-process", type=int, choices=range(1, 21), default=1,
                   help="Maximum independent headless clients per process, for local test runs only")
    p.add_argument("--render", type=int, default=1, help="Number of rendered views during a scripted test")
    p.add_argument("--width", type=int)
    p.add_argument("--height", type=int)
    p.add_argument("--seconds", type=int, default=75)
    p.add_argument("--fps", type=int, default=60)
    p.add_argument("--lag", type=int, default=0, help="One-way simulated delay, in ms")
    p.add_argument("--loss", type=int, default=0, help="Packet loss, in percent")
    p.add_argument("--shots", action="store_true")
    args = p.parse_args(argv)
    args.force_size = args.mode != "play" or args.players > 1 or args.width is not None or args.height is not None
    if args.width is None:
        args.width = 960 if args.players == 2 and args.mode == "play" else 1920
    if args.height is None:
        args.height = 540 if args.players == 2 and args.mode == "play" else 1080
    if args.mode == "movement":
        args.players = args.render = 2
    if args.mode == "play":
        if args.players > 2:
            p.error("The interactive launcher supports one or two desktop windows.")
        args.render = args.players
    if args.profiles and args.mode != "play":
        p.error("Use the isolated profile tests for automated runs.")
    if args.staged and (args.mode != "play" or args.players != 2):
        p.error("--staged requires play --players 2")
    if args.two_windows and (args.mode != "play" or args.players != 2):
        p.error("--two-windows requires play --players 2")
    if args.target != "hound" and args.mode != "test":
        p.error("--target bull is only supported for scripted test runs.")
    if args.saved_hunt:
        if args.mode != "test" or args.target != "bull":
            p.error("--saved-hunt requires `test --target bull`.")
        if args.render != 0:
            p.error("--saved-hunt requires `--render 0` (single headless client process containing all worlds).")
        if args.players > 1 and args.worlds_per_process < args.players:
            p.error("--saved-hunt requires `--worlds-per-process <players>` so all worlds share one headless client process.")
    if args.plain_loot and not args.saved_hunt:
        p.error("--plain-loot is only valid with --saved-hunt.")
    if args.profile_test_id is not None:
        if not args.saved_hunt:
            p.error("--profile-test-id is only valid with --saved-hunt.")
        if not re.fullmatch(r"[A-Za-z0-9]{4,40}", args.profile_test_id):
            p.error("--profile-test-id must be 4..40 ASCII alphanumeric characters.")
    if args.worlds_per_process > 1 and args.mode != "test":
        p.error("Only scripted local hunts can share headless client processes.")
    if args.render > 2 or args.render < 0 or args.render > args.players:
        p.error("Choose zero, one or two rendered views, up to the number of players.")
    if not (8 <= args.seconds <= 1200 and 0 <= args.lag <= 500 and 0 <= args.loss <= 25):
        p.error("Check duration, artificial latency and loss.")
    if not (640 <= args.width <= 3840 and 480 <= args.height <= 2160 and 15 <= args.fps <= 180):
        p.error("Check display size or FPS.")
    if not args.name:
        prefix = f"{args.mode}-{args.target}" if args.target != "hound" else args.mode
        args.name = time.strftime(prefix + "-%Y%m%d-%H%M%S")
    if not re.fullmatch("[A-Za-z0-9][A-Za-z0-9_-]{0,48}", args.name):
        p.error("Use a short alphanumeric run name.")
    return args


def measure(out, args, peak, min_commit):
    data = {"settings": vars(args), "peakPrivateMiB": peak, "minCommitHeadroomMiB": min_commit, "frames": {}}
    # Server cadence is the elapsed time between authority ticks, including frame limiting.
    # Recording all ticks during play avoids sampling just one out of each six frames.
    server_log = out / "server.jsonl"
    if server_log.is_file():
        server_lines = server_log.read_text(encoding="utf-8", errors="replace").splitlines()
        ticks = [json.loads(line) for line in server_lines if '"ev":"server_tick"' in line]
        active_ticks = [tick for tick in ticks if 1 <= tick["t"] < args.seconds]
        stamps = [tick["wall"] for tick in active_ticks]
        spans = sorted((b - a) * 1000 for a, b in zip(stamps, stamps[1:]) if b > a)
        if spans:
            cadence = {
                "intervals": len(spans), "meanHz": round(1000 / statistics.mean(spans), 2),
                "p50Ms": round(statistics.median(spans), 2), "p95Ms": round(spans[int(.95 * len(spans))], 2),
                "p99Ms": round(spans[int(.99 * len(spans))], 2), "maxMs": round(spans[-1], 2),
                "over33ms": sum(span > 1000 / 30 for span in spans), "over50ms": sum(span > 50 for span in spans),
            }
            data["serverCadence"] = cadence
            print("Server tick cadence:", cadence)
        work_vals = sorted(tick["workMs"] for tick in active_ticks if isinstance(tick.get("workMs"), (int, float)))
        if work_vals:
            work = {
                "samples": len(work_vals),
                "meanMs": round(statistics.mean(work_vals), 3),
                "p50Ms": round(statistics.median(work_vals), 3),
                "p95Ms": round(work_vals[int(.95 * len(work_vals))], 3),
                "p99Ms": round(work_vals[int(.99 * len(work_vals))], 3),
                "maxMs": round(work_vals[-1], 3),
                "over16ms": sum(v > 1000 / 60 for v in work_vals),
                "over33ms": sum(v > 1000 / 30 for v in work_vals),
            }
            data["serverWorkMs"] = work
            print("Server work time:", work)
        net_configs = [json.loads(line) for line in server_lines if '"ev":"net_config"' in line]
        if net_configs:
            data["serverNetConfig"] = net_configs[-1]
        net_stats = [json.loads(line) for line in server_lines if '"ev":"net_stats"' in line]
        traffic = summarize_net_stats(net_stats, players=args.players)
        if traffic:
            data["serverTraffic"] = traffic
            print("Server traffic:", traffic)
    for i in range(1, args.players + 1):
        log = out / f"client{i}.jsonl"
        if not log.exists():
            continue
        frames = [json.loads(s) for s in log.read_text(encoding="utf-8", errors="replace").splitlines() if '"ev":"frame"' in s]
        ms = sorted(row["dt"] * 1000 for row in frames if row["dt"] > 0 and row["t"] >= 1)
        if not ms:
            continue
        data["frames"][str(i)] = {
            "rendered": i <= args.render, "samples": len(ms), "meanFps": round(1000 / statistics.mean(ms), 1),
            "medianMs": round(statistics.median(ms), 2), "p95Ms": round(ms[int(.95 * len(ms))], 2),
            "p99Ms": round(ms[int(.99 * len(ms))], 2), "over50ms": sum(1 for f in ms if f > 50),
            "corrections": max(f["corrections"] for f in frames),
            "largestCorrectionCm": max(f["error"] for f in frames),
        }
        # A capped simulation delta can hide a stall. Check actual intervals
        # between client input ticks too, with the shared monotonic clock.
        stamps = [r["wall"] for r in frames if r["t"] >= 1]
        elapsed = sorted((b - a) * 1000 for a, b in zip(stamps, stamps[1:]) if b > a)
        if elapsed:
            data["frames"][str(i)]["wall"] = {
                "meanFps": round(1000 / statistics.mean(elapsed), 2),
                "p50Ms": round(statistics.median(elapsed), 2),
                "p95Ms": round(elapsed[int(.95 * len(elapsed))], 2),
                "p99Ms": round(elapsed[int(.99 * len(elapsed))], 2),
                "maxMs": round(max(elapsed), 2),
                "over33ms": sum(v > 1000 / 30 for v in elapsed),
                "over50ms": sum(v > 50 for v in elapsed),
            }
    (out / "performance.json").write_text(json.dumps(data, indent=2))


def run(args):
    play = args.mode == "play"
    movement = args.mode == "movement"
    bull = args.mode == "test" and args.target == "bull"
    saved_hunt = bull and bool(args.saved_hunt)
    if not play and not bull and shutil.which("node.exe") is None:
        raise SystemExit("Automated results need Node.js. Put node.exe on PATH before this run.")
    solo = play and args.players == 1
    profile_test_id = None
    profile_db_path = None
    if saved_hunt:
        profile_test_id = args.profile_test_id or f"bullsave{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
        if not re.fullmatch(r"[A-Za-z0-9]{4,40}", profile_test_id):
            raise SystemExit(f"Invalid --profile-test-id {profile_test_id!r}")
        profile_tests_root = (ROOT / "Calyx" / "Saved" / "ProfileTests").resolve()
        profile_db_dir = (profile_tests_root / profile_test_id).resolve()
        if not profile_db_dir.is_relative_to(profile_tests_root) or profile_db_dir == profile_tests_root:
            raise SystemExit(f"Refusing non-isolated profile test directory: {profile_db_dir}")
        if profile_db_dir.exists():
            raise SystemExit(f"Isolated profile test directory already exists: {profile_db_dir}. Use a unique --profile-test-id.")
        profile_db_path = profile_db_dir / "Reach.sqlite"
    out = (CACHE / "play" if play else ROOT / "results") / args.name
    out.mkdir(exist_ok=False, parents=True)
    print("Output:", out, flush=True)
    run_meta = dict(vars(args))
    if saved_hunt:
        run_meta["profileTestId"] = profile_test_id
        run_meta["profileDbPath"] = str(profile_db_path)
        print("Isolated profile DB:", profile_db_path, flush=True)
    (out / "run.json").write_text(json.dumps(run_meta, indent=2))
    common = ["-notracethreading", f"-HuntPlayers={args.players}", f"-HuntSeconds={args.seconds}"]
    if play:
        common.append("-CalyxDebug")  # F9 for whoever plays on this PC. Measured runs and checks never have it.
    if play and not solo:
        common.append("-CalyxLocalGuests")
    if args.two_windows:
        common.append("-CalyxTwoWindows")
    if args.profiles:
        common.append("-CalyxProfiles")
    if not play:
        common.append("-CalyxPilot" if movement else "-HuntTest")
        if args.population:
            common += ["-CalyxPopulation", "-CalyxServerCost"]
        if args.no_plants:
            common.append("-CalyxNoPlants")
    if bull:
        common.append("-HuntBull")
    if saved_hunt:
        common.extend([
            "-CalyxProfiles",
            "-CalyxLocalGuests",
            f"-CalyxProfileTest={profile_test_id}",
            "-CalyxBullSaveCheck",
            "-CalyxSeekerLevels=" + ",".join(["6"] * args.players),  # New characters, on the Bellow-Bull's own level.
        ])
        if args.plain_loot:
            common.append("-CalyxPlainLoot")
    if args.lag:
        common.append(f"-PktLag={args.lag}")
    if args.loss:
        common.append(f"-PktLoss={args.loss}")
    shots = out / "shots"
    if args.shots:
        shots.mkdir()
    server = None
    clients = []
    # Frame times and tick rates are only worth reading when nothing else runs, and a big group fills the PC anyway.
    quiet = not play and (movement or args.population or args.players > 4)
    grouped = args.players - args.render
    with LocalRuntime(out, quiet=quiet, drawn=args.render, plain=1 + -(-grouped // args.worlds_per_process)) as rt:
        if not solo:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
                probe.bind(("127.0.0.1", rt.port))
            server_args = ["/Game/Calyx/Clearing", "-server", "-nullrhi", f"-port={rt.port}"]
            if not play:
                server_args.append("-CalyxLog=" + str(out / "server.jsonl"))
            server = rt.start("server", server_args + common)
            rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
                     150, "Local game server did not start")
            if server.poll() is not None:
                raise RuntimeError("See server.log for startup details")
        # Rendered clients always have their own process. Grouped clients share
        # engine resources, with a distinct world, UDP connection and log per player.
        i = 1
        while i <= args.players:
            rendered = i <= args.render
            size = 1 if rendered else min(args.worlds_per_process, args.players - i + 1)
            params = ["/Game/Calyx/Clearing" if solo else f"127.0.0.1:{rt.port}", "-game"]
            if not play:
                params += ["-CalyxLog=" + str(out / f"client{i}.jsonl")]
            if rendered:
                if args.force_size:
                    params += ["-windowed", "-ForceRes", f"-ResX={args.width}", f"-ResY={args.height}"]
                if not play:
                    params += ["-RenderOffscreen"]
                    if args.shots:
                        params.append(("-CalyxShots=" if movement else "-HuntShots=") + str(shots))
                elif args.shots and solo:
                    params.append("-HuntShots=" + str(shots))
                elif args.players == 2:
                    params += [f"-WinX={20 + (i - 1) * (args.width + 12)}", "-WinY=65"]
            else:
                params += ["-nullrhi"]
                if size > 1:
                    params += [f"-HuntExtraClients={size - 1}", f"-HuntFirstExtra={i + 1}", f"-HuntPort={rt.port}"]
            cap = args.fps if rendered else 30
            params.append(f"-ExecCmds=t.MaxFPS {cap},t.IdleWhenNotForeground 0")
            child = rt.start(f"client{i}", params + common, render=rendered, visible=play, sound=(play and i == 1), staged=args.staged)
            clients.append(child)
            i += size
            if i <= args.players:
                until = time.monotonic() + (1.5 if args.players > 3 else .4)
                rt.until(lambda: time.monotonic() >= until, 10, "Staging clients")

        def finished():
            if server and server.poll() is not None and server.returncode != 0:
                raise RuntimeError(f"Server exited with {server.returncode}, see {out}")
            for name, c in rt.children.items():
                if c is server:
                    continue
                if c.poll() not in (0, None):
                    raise ChildProcessError(f"{name} exited with {c.returncode}, see {out}")
            return all(c.poll() is not None for c in clients)

        if play:
            while not finished():
                rt.check()
                time.sleep(.3)
        else:
            rt.until(finished, 200 + args.players * 8 + args.seconds, "Client timed out, see " + str(out))
            if server:
                rt.until(lambda: server.poll() is not None, 35 if saved_hunt else 20, "Server shutdown timed out")
    (out / "sockets.txt").write_text("".join(f"{kind} {ip}:{port} {role}\n" for role, kind, ip, port in sorted(rt.observed)))
    if not play:
        peak, min_commit = rt.peak_private_mib, rt.min_commit_mib
        measure(out, args, peak, min_commit)
        print("Minimum free Windows commit budget, MiB:", min_commit)
        print("Peak memory per process, MiB:", peak)
        if saved_hunt:
            return subprocess.call(
                [
                    sys.executable,
                    str(ROOT / "scripts" / "check_bull_save.py"),
                    str(out),
                    f"--players={args.players}",
                    f"--lag={args.lag}",
                    f"--loss={args.loss}",
                    f"--profile-test-id={profile_test_id}",
                    "--strict-sockets",
                    "--strict-logs",
                    *([] if args.plain_loot else ["--rolled-loot"]),
                ],
                cwd=ROOT / "scripts",
            )
        if bull:
            return subprocess.call(
                [
                    sys.executable,
                    str(ROOT / "scripts" / "check_twenty_bull.py"),
                    str(out),
                    f"--players={args.players}",
                    f"--lag={args.lag}",
                    f"--loss={args.loss}",
                    "--strict-sockets",
                    "--strict-logs",
                ],
                cwd=ROOT / "scripts",
            )
        checker = (["analyze.mjs", str(out)] if movement else
                   ["check-hunt.mjs", str(out), f"--players={args.players}", "--strict-sockets", "--all-claim"])
        return subprocess.call(["node.exe", *checker], cwd=ROOT / "scripts")
    return 0


if __name__ == "__main__":
    sys.exit(run(arguments()))
