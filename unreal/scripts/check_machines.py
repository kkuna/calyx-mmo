"""Two desktop clients on one local server verifying Part 4 Fanear, Sower, late join, fuel blast, and salvage."""
import argparse
import re
import socket
import time

from local_runtime import ROOT, LocalRuntime

EXPECTED_SHOTS = (
    "fanear_focus_windup",
    "fanear_broken_lunge",
    "fanear_wreck_claim",
    "sower_charge_windup",
    "sower_fuel_fuse",
    "sower_wreck_claim",
)

LATE_JOIN_TOKEN = "MACHINECHECK MILESTONE role=1 ready_for_late_join"


def _read_text(path):
    return path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""


def _release_view_matches(client, server):
    """Each Fire Arrow of role 1 leaves along the aim it had as the draw ended, not the aim from when the key went down.

    Role 1 fires at fuel first. Role 2 may fire again once the fuse lights.
    """
    pattern = r" pitch=(-?\d+\.\d+) yaw=(-?\d+\.\d+)"
    aims = {}
    for attempt, *aim in re.findall(r"MACHINECHECK LEAD attempt=(\d+)" + pattern, client):
        aims.setdefault(int(attempt), []).append(aim)
    fired = re.findall("MACHINECHECK SERVER shot" + pattern, server)
    if not aims or len(fired) < len(aims):
        return False

    # Each axis is quantized to 16 bits. Include rounding to four log decimals.
    def same(aim, shot):
        return all(abs((float(a) - float(b) + 180) % 360 - 180) <= 0.004 for a, b in zip(aim, shot))

    return all(any(same(aim, shot) for aim in aims[attempt]) for attempt, shot in zip(sorted(aims), fired))


def run(lag=50, render=False):
    out = ROOT / "results" / time.strftime("machines-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    run_started = time.time()
    telemetry_path = out / "server.jsonl"
    print("Report:", out, flush=True)

    headless = [
        "-nullrhi",
        "-notracethreading",
        "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0",
        "-CalyxLocalGuests",
    ]
    rendered = [
        "-RenderOffscreen",
        "-windowed",
        "-ForceRes",
        "-ResX=1920",
        "-ResY=1080",
        "-notracethreading",
        f"-CalyxMachineShots={out}",
        "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
        "-CalyxLocalGuests",
    ]
    if lag:
        headless.append(f"-PktLag={lag}")
        rendered.append(f"-PktLag={lag}")
        print(f"Simulated lag: {lag} ms outgoing on each side", flush=True)
    if render:
        print("Render capture enabled on machine1 (1920x1080 offscreen)", flush=True)

    with LocalRuntime(out, drawn=int(render), plain=3 - int(render)) as rt:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", rt.port))

        server = rt.start(
            "server",
            [
                "/Game/Calyx/Clearing",
                "-server",
                f"-port={rt.port}",
                "-CalyxMachineCheck",
                f"-CalyxLog={telemetry_path}",
                *headless,
            ],
        )
        rt.until(
            lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
            60,
            "No loopback server",
        )
        if server.poll() is not None:
            raise RuntimeError(f"Server stopped early. Check {out / 'server.log'}")

        c1_args = [
            f"127.0.0.1:{rt.port}",
            "-game",
            "-CalyxMachineCheckRole=1",
            *(rendered if render else headless),
        ]
        c2_args = [
            f"127.0.0.1:{rt.port}",
            "-game",
            "-CalyxMachineCheckRole=2",
            *headless,
        ]

        # Launch Client 1 first; wait for real Fanear fan break + lunge-only milestone before late join.
        p1 = rt.start("machine1", c1_args, render=render)
        c1_log = out / "machine1.log"
        server_log = out / "server.log"

        def ready_for_late_join():
            if server.poll() is not None or p1.poll() is not None:
                return True
            if "MACHINECHECK SERVER FAIL" in _read_text(server_log):
                return True
            text = _read_text(c1_log)
            return LATE_JOIN_TOKEN in text or "MACHINECHECK FAIL" in text

        rt.until(
            ready_for_late_join,
            125 if render else 75,
            f"Client 1 did not reach late-join milestone in time, check {out}",
        )

        p2 = None
        if (
            server.poll() is None
            and p1.poll() is None
            and LATE_JOIN_TOKEN in _read_text(c1_log)
            and "MACHINECHECK SERVER FAIL" not in _read_text(server_log)
        ):
            print("Launching late-joining client machine2 after Fanear fan break...", flush=True)
            p2 = rt.start("machine2", c2_args, render=False)

        players = [(1, p1)] + ([(2, p2)] if p2 is not None else [])

        def done():
            if server.poll() is not None:
                return True
            if "MACHINECHECK SERVER FAIL" in _read_text(server_log):
                return True
            if all(proc.poll() is not None for _, proc in players):
                return True
            for role, proc in players:
                if proc.poll() is not None:
                    text = _read_text(out / f"machine{role}.log")
                    if proc.returncode != 0 or not text or "MACHINECHECK FAIL" in text:
                        return True
            return False

        if p2 is not None:
            rt.until(done, 380 if render else 340, f"Machine check did not finish in time, check {out}")

        complete = server.poll() is None and p2 is not None and all(proc.poll() == 0 for _, proc in players)

    checks = {}
    for path in sorted(out.glob("*.log")):
        text = _read_text(path)
        for line in text.splitlines():
            if any(
                key in line
                for key in (
                    "MACHINECHECK ",
                    "LogCalyx: Error",
                    "Ensure condition failed",
                    "Fatal error:",
                )
            ):
                print(path.stem, line.split("LogCalyx: ")[-1], flush=True)

        if path.stem == "server":
            passed = "MACHINECHECK SERVER PASS" in text
        else:
            passed = f"MACHINECHECK PASS role={path.stem[-1]}" in text

        if any(
            bad in text
            for bad in (
                "Ensure condition failed",
                "LogCalyx: Error",
                "MACHINECHECK FAIL",
                "MACHINECHECK SERVER FAIL",
                "Fatal error:",
            )
        ):
            passed = False
        checks[path.stem] = passed

    aim_ok = _release_view_matches(_read_text(out / "machine1.log"), _read_text(server_log))
    telemetry_ok = telemetry_path.is_file() and telemetry_path.stat().st_size > 0
    if not telemetry_ok:
        print(f"Missing or empty hit telemetry: {telemetry_path}", flush=True)

    bad_shots = []
    if render:
        for name in EXPECTED_SHOTS:
            png = out / f"{name}.png"
            if not png.is_file() or png.stat().st_size == 0 or png.stat().st_mtime < run_started - 1.0:
                bad_shots.append(f"{name}.png")

    if not complete or len(checks) != 3 or not all(checks.values()) or not aim_ok or not telemetry_ok or bad_shots:
        raise SystemExit(
            f"Machine check failed. Complete={complete} Results={checks} ReleaseView={aim_ok} Telemetry={telemetry_ok} BadShots={bad_shots}. See {out}"
        )
    print("Shared two-client Part 4 machine check passed:", out, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lag", type=int, default=50, help="Milliseconds of simulated delay each way")
    parser.add_argument("--render", action="store_true", help="Capture 1920x1080 offscreen PNGs on client 1")
    opts = parser.parse_args()
    run(lag=opts.lag, render=opts.render)
