"""Local Windows UE 5.9 combat verification for Part 5 Alpha Bellow-Bull (solo, 3-player group, and wipe recovery).

Mirrors check_machines.py using scripts/local_runtime.py only:
- No GM damage or gameplay shortcuts; real client inputs and server authoritative telemetry.
- Max 1 rendered view (1280x720 offscreen on Role 1 when --render is passed); all other clients
  and the dedicated loopback server run headless (-nullrhi, t.MaxFPS 30) to avoid overloading the PC.
"""
import argparse
import json
from pathlib import Path
import socket
import sys
import time

try:
    from local_runtime import ROOT, LocalRuntime
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
    from local_runtime import ROOT, LocalRuntime

LATE_JOIN_TOKEN = "BULLCHECK MILESTONE role=1 ready_for_late_join"

EXPECTED_SHOTS = {
    "solo": (
        "solo_sweep_telegraph",
        "solo_valve_broken",
        "solo_safe_flank",
        "solo_kill",
    ),
    "group": (
        "group_gold_soak",
        "group_revive",
        "group_kill",
    ),
    "wipe": (
        "wipe_recovered",
    ),
}


def _read_text(path):
    return path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""


def _parse_telemetry(path):
    events = []
    if not path.is_file():
        return events
    for raw in _read_text(path).splitlines():
        line = raw.strip()
        if not line:
            continue
        try:
            events.append(json.loads(line))
        except json.JSONDecodeError:
            continue
    return events


def _verify_telemetry(scenario, events):
    """Validate authoritative server.jsonl records (ev key from FCalyxTelemetry::Event)."""
    errors = []
    if not events:
        return ["missing or empty server.jsonl telemetry"]

    bull_hits = [e for e in events if e.get("ev") == "hit" and e.get("target") == "bellow_bull"]
    if not bull_hits:
        errors.append("no authoritative hit events on bellow_bull")

    rewards = [e for e in events if e.get("ev") == "salvage" and e.get("kind") == "bellow_bull"]
    expected = {"solo": 1, "group": 3, "wipe": 0}[scenario]
    if len(rewards) != expected or len({e["who"] for e in rewards}) != expected:
        errors.append(f"expected {expected} individual Bull rewards, got {rewards}")
    if any(e.get("gain") != 1 + (e["parts"] & 3).bit_count() for e in rewards):
        errors.append("wrong reward for broken valve count")

    if scenario == "solo":
        if not any(e.get("ev") == "break" and e.get("kind") == "bellow_bull" for e in events):
            errors.append("no authoritative bellow_bull valve break event")
        if not any(e.get("ev") == "kill" and e.get("kind") == "bellow_bull" and e.get("participants", 0) >= 1 for e in events):
            errors.append("no authoritative bellow_bull kill event")

    elif scenario == "group":
        if not any(e.get("ev") == "break" and e.get("kind") == "bellow_bull" for e in events):
            errors.append("no authoritative valve break event in group")
        if not any(e.get("ev") == "pressure_collapse" and e.get("contained") == 1 and e.get("soakers", 0) >= 2 for e in events):
            errors.append("no authoritative contained Gold Pressure Ring soak (soakers >= 2)")
        if not any(e.get("ev") == "player_downed" for e in events):
            errors.append("no authoritative player_downed event")
        if not any(e.get("ev") == "revive_start" for e in events):
            errors.append("no authoritative revive_start event")
        helpers = {(e["rescuer"], e["who"]) for e in events if e.get("ev") == "revive_complete"}
        support = {(e["who"], e["ally"]) for e in events
                   if e.get("ev") == "support" and e.get("kind") == "bellow_bull"}
        paid = {e["who"] for e in rewards}
        if not any(helper in paid and ally in paid for helper, ally in helpers & support):
            errors.append("missing matched revive, support credit and personal salvage for both players")
        if not any(e.get("ev") == "kill" and e.get("kind") == "bellow_bull" and e.get("participants", 0) >= 3 for e in events):
            errors.append("no authoritative 3-participant bellow_bull kill event")

    elif scenario == "wipe":
        if not any(e.get("ev") == "player_downed" and e.get("wipe") == 1 for e in events):
            errors.append("no authoritative wipe-accelerated player_downed event")
        if not any(e.get("ev") == "player_respawn" for e in events):
            errors.append("no authoritative player_respawn event")
        if not any(e.get("ev") == "phase" and e.get("kind") == "bellow_bull" and e.get("reset") == 1 and e.get("to") == "Idle" for e in events):
            errors.append("no authoritative bellow_bull wipe reset to Idle")

    return errors


def run_scenario(scenario, lag=50, render=False):
    out = ROOT / "results" / time.strftime(f"bull-{scenario}-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    run_started = time.time()
    telemetry_path = out / "server.jsonl"
    print(f"[{scenario}] Report:", out, flush=True)

    headless = [
        "-nullrhi",
        "-notracethreading",
        "-ExecCmds=t.MaxFPS 30,t.IdleWhenNotForeground 0",
        "-CalyxLocalGuests",
    ]
    # Max 1 rendered view at 1280x720 offscreen (Role 1 only when --render is requested).
    rendered = [
        "-RenderOffscreen",
        "-windowed",
        "-ForceRes",
        "-ResX=1280",
        "-ResY=720",
        "-notracethreading",
        f"-CalyxBullShots={out}",
        "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
        "-CalyxLocalGuests",
    ]
    if lag:
        headless.append(f"-PktLag={lag}")
        rendered.append(f"-PktLag={lag}")
        print(f"[{scenario}] Simulated lag: {lag} ms outgoing on each side", flush=True)
    if render:
        print(f"[{scenario}] Render capture enabled on bull1 (1280x720 offscreen; all others headless)", flush=True)

    expected_roles = (1, 2, 3) if scenario == "group" else (1,)

    with LocalRuntime(out, drawn=int(render), plain=(4 if scenario == "group" else 2) - int(render)) as rt:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", rt.port))

        server = rt.start(
            "server",
            [
                "/Game/Calyx/Clearing",
                "-server",
                f"-port={rt.port}",
                "-CalyxBullCheck",
                f"-CalyxBullScenario={scenario}",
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

        server_log = out / "server.log"

        def client_args(role):
            return [
                f"127.0.0.1:{rt.port}",
                "-game",
                f"-CalyxBullCheckRole={role}",
                f"-CalyxBullScenario={scenario}",
                *(rendered if (render and role == 1) else headless),
            ]

        players = []
        p1 = rt.start("bull1", client_args(1), render=render)
        players.append((1, p1))

        if scenario == "group":
            p2 = rt.start("bull2", client_args(2), render=False)
            players.append((2, p2))

            c1_log = out / "bull1.log"
            c2_log = out / "bull2.log"

            def ready_for_late_join():
                if server.poll() is not None or p1.poll() is not None or p2.poll() is not None:
                    return True
                if "BULLCHECK SERVER FAIL" in _read_text(server_log):
                    return True
                if "BULLCHECK FAIL" in _read_text(c1_log) or "BULLCHECK FAIL" in _read_text(c2_log):
                    return True
                return LATE_JOIN_TOKEN in _read_text(c1_log)

            rt.until(
                ready_for_late_join,
                220 if render else 180,
                f"Group roles 1-2 did not reach late-join valve-break milestone in time, check {out}",
            )

            if (
                server.poll() is None
                and p1.poll() is None
                and p2.poll() is None
                and LATE_JOIN_TOKEN in _read_text(c1_log)
                and "BULLCHECK SERVER FAIL" not in _read_text(server_log)
            ):
                print("[group] Launching late-joining headless client bull3 after valve break...", flush=True)
                p3 = rt.start("bull3", client_args(3), render=False)
                players.append((3, p3))

        def done():
            if server.poll() is not None:
                return True
            if "BULLCHECK SERVER FAIL" in _read_text(server_log):
                return True
            if all(proc.poll() is not None for _, proc in players):
                return True
            for role, proc in players:
                if proc.poll() is not None:
                    text = _read_text(out / f"bull{role}.log")
                    if proc.returncode != 0 or not text or "BULLCHECK FAIL" in text:
                        return True
            return False

        limit_sec = {
            "solo": 380 if render else 340,
            "group": 460 if render else 430,
            "wipe": 115 if render else 95,
        }[scenario]
        rt.until(done, limit_sec, f"Bull check ({scenario}) did not finish in time, check {out}")

        complete = (
            server.poll() is None
            and len(players) == len(expected_roles)
            and all(proc.poll() == 0 for _, proc in players)
        )

    checks = {}
    for path in sorted(out.glob("*.log")):
        text = _read_text(path)
        for line in text.splitlines():
            if any(
                key in line
                for key in (
                    "BULLCHECK ",
                    "LogCalyx: Error",
                    "Ensure condition failed",
                    "Fatal error:",
                )
            ):
                print(path.stem, line.split("LogCalyx: ")[-1], flush=True)

        if path.stem == "server":
            passed = f"BULLCHECK SERVER PASS scenario={scenario}" in text
        else:
            role_num = path.stem.replace("bull", "")
            passed = f"BULLCHECK PASS scenario={scenario} role={role_num}" in text

        if any(
            bad in text
            for bad in (
                "Ensure condition failed",
                "LogCalyx: Error",
                "BULLCHECK FAIL",
                "BULLCHECK SERVER FAIL",
                "Fatal error:",
            )
        ):
            passed = False
        checks[path.stem] = passed

    telemetry_errors = _verify_telemetry(scenario, _parse_telemetry(telemetry_path))

    bad_shots = []
    if render:
        for name in EXPECTED_SHOTS[scenario]:
            png = out / f"{name}.png"
            if not png.is_file() or png.stat().st_size == 0 or png.stat().st_mtime < run_started - 1.0:
                bad_shots.append(f"{name}.png")

    expected_log_count = 1 + len(expected_roles)
    if (
        not complete
        or len(checks) != expected_log_count
        or not all(checks.values())
        or telemetry_errors
        or bad_shots
    ):
        raise SystemExit(
            f"Bull check ({scenario}) failed. Complete={complete} Results={checks} "
            f"TelemetryErrors={telemetry_errors} BadShots={bad_shots}. See {out}"
        )
    print(f"Part 5 Alpha Bellow-Bull check ({scenario}) passed:", out, flush=True)
    return out


def capture_solo():
    """Render the same input pilot on an offline player, with no second engine process."""
    out = ROOT / "results" / time.strftime("bull-view-%Y%m%d-%H%M%S")
    out.mkdir(parents=True)
    telemetry = out / "solo.jsonl"
    print("Solo capture:", out, flush=True)
    with LocalRuntime(out, drawn=1, plain=0) as rt:
        game = rt.start("solo", [
            "/Game/Calyx/Clearing", "-game", "-CalyxBullCheck", "-CalyxBullCheckRole=1",
            "-CalyxBullScenario=solo", f"-CalyxLog={telemetry}", f"-CalyxBullShots={out}",
            "-RenderOffscreen", "-windowed", "-ForceRes", "-ResX=1600", "-ResY=900",
            "-notracethreading", "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0,DisableAllScreenMessages",
        ], render=True)
        rt.until(lambda: game.poll() is not None, 400, f"Solo capture timed out. See {out}")
    log = _read_text(out / "solo.log")
    failures = _verify_telemetry("solo", _parse_telemetry(telemetry))
    for marker in ("BULLCHECK PASS scenario=solo role=1", "BULLCHECK SERVER PASS scenario=solo"):
        if marker not in log:
            failures.append(f"missing {marker}")
    for err in ("LogCalyx: Error", "Fatal error:", "Ensure condition failed", "BULLCHECK FAIL", "SERVER FAIL"):
        if err in log:
            failures.append(err)
    for name in EXPECTED_SHOTS["solo"]:
        shot = out / f"{name}.png"
        if not shot.is_file() or not shot.read_bytes().endswith(b"IEND\xaeB`\x82"):
            failures.append(f"missing or incomplete {shot.name}")
    if game.returncode != 0 or failures:
        raise SystemExit(f"Solo capture failed (exit={game.returncode}): {failures}. See {out}")
    print("Offline solo combat capture passed:", out)


def run(scenario="all", lag=50, render=False):
    plan = ("solo", "group", "wipe") if scenario == "all" else (scenario,)
    reports = []
    for step in plan:
        reports.append(run_scenario(step, lag=lag, render=render))
    print("All requested Bellow-Bull scenarios passed:", [str(p) for p in reports], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--scenario",
        choices=("solo", "group", "wipe", "all"),
        default="all",
        help="Scenario to run (default: all sequentially)",
    )
    parser.add_argument("--lag", type=int, default=50, help="Milliseconds of simulated delay each way")
    parser.add_argument(
        "--render",
        action="store_true",
        help="Capture 1280x720 offscreen PNGs on Role 1 only (all other clients stay headless)",
    )
    parser.add_argument("--capture-solo", action="store_true",
                        help="Capture one offline solo fight, independent of the networked checks")
    opts = parser.parse_args()
    if opts.capture_solo:
        if opts.render or opts.scenario != "all":
            parser.error("--capture-solo is separate from --scenario and --render")
        capture_solo()
    else:
        run(scenario=opts.scenario, lag=opts.lag, render=opts.render)
