"""Join two cooked clients to the loopback development server and verify simultaneous admissions."""
import argparse
import json
import re
import socket
import struct
import time

from check_package import CLIENT, PNG_HEAD, PNG_TAIL, is_loopback
from local_runtime import LocalRuntime, ROOT

RE_REMOTE_ADDR = re.compile(r"AddClientConnection:.*RemoteAddr:\s*(\[?[0-9A-Fa-f:.]+\]?(?::\d+)?)")
RE_GUEST_ADMIT = re.compile(r"LogCalyx:\s*Display:\s*Guest\s+(joined|resumed),")
RE_GUEST_AWAY = re.compile(r"LogCalyx:\s*Display:\s*Guest away, holding seat (\S+) for")
RE_NET_VERSION = re.compile(r"LogNetVersion:\s*(.+)")


def validate_png(path, expected_size):
    if not path.is_file():
        return f"missing capture {path}"
    data = path.read_bytes()
    if len(data) < 24 or not (data.startswith(PNG_HEAD) and data.endswith(PNG_TAIL)):
        return f"incomplete PNG capture {path}"
    size = struct.unpack(">II", data[16:24])
    if size != expected_size:
        return f"unexpected PNG size {size} (expected {expected_size}) in {path}"
    return None


def analyze_server_log(log_path):
    summary = {
        "exists": log_path.is_file(),
        "netVersionLines": [],
        "acceptedAddresses": [],
        "nonLoopbackRemote": [],
        "versionMismatches": [],
        "joinSucceeded": 0,
        "guestJoined": 0,
        "guestResumed": 0,
        "peakActiveGuests": 0,
        "heldSeats": [],
        "errors": [],
    }
    if not log_path.is_file():
        return summary

    active = 0
    seen_addrs = []
    held_seats = set()
    for line in log_path.read_text(encoding="utf-8", errors="replace").splitlines():
        m_ver = RE_NET_VERSION.search(line)
        if m_ver:
            summary["netVersionLines"].append(m_ver.group(1).strip())
        m_addr = RE_REMOTE_ADDR.search(line)
        if m_addr:
            raw = m_addr.group(1)
            seen_addrs.append(raw)
            if raw.startswith("[") and "]" in raw:
                host = raw[1:raw.index("]")]
            elif raw.count(":") == 1:
                host = raw.rsplit(":", 1)[0]
            else:
                host = raw
            try:
                if not is_loopback(host):
                    summary["nonLoopbackRemote"].append(raw)
            except ValueError:
                summary["nonLoopbackRemote"].append(raw)
        if "connecting with invalid version" in line:
            summary["versionMismatches"].append(line.strip())
        if "LogNet: Join succeeded:" in line:
            summary["joinSucceeded"] += 1
        m_admit = RE_GUEST_ADMIT.search(line)
        if m_admit:
            if m_admit.group(1) == "joined":
                summary["guestJoined"] += 1
            else:
                summary["guestResumed"] += 1
            active += 1
            summary["peakActiveGuests"] = max(summary["peakActiveGuests"], active)
        m_away = RE_GUEST_AWAY.search(line)
        if m_away:
            held_seats.add(m_away.group(1))
            active = max(0, active - 1)
        if any(bad in line for bad in ("LogCalyx: Error", "Ensure condition failed", "Fatal error:")):
            summary["errors"].append(line.strip())

    summary["acceptedAddresses"] = seen_addrs
    summary["heldSeats"] = sorted(held_seats)
    return summary


def build_parser():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--players", type=int, choices=(1, 2), default=2,
                        help="Check one client for diagnostics or two for simultaneous admission")
    parser.add_argument("--two-windows", action="store_true",
                        help="Opt into split-PC -CalyxTwoWindows low-memory limits on clients and the local server")
    parser.add_argument("--profiles", action="store_true",
                        help="Show the character chooser on an isolated server with no real saves")
    return parser


def profile_flags(test_id):
    """The editor host owns the disposable DB. Shipping clients only select the UI."""
    if test_id is None:
        return [], []
    if not re.fullmatch(r"pair[0-9]{14,26}", test_id):
        raise ValueError("Invalid staged-pair test ID")
    return ["-CalyxProfiles", f"-CalyxProfileTest={test_id}"], ["-CalyxProfiles"]


def run(players=2, *, two_windows=False, profiles=False):
    if not CLIENT.is_file():
        raise SystemExit("Build and stage the Windows client before checking the pair.")
    out = ROOT / "results" / time.strftime("pair-%Y%m%d-%H%M%S")
    out.mkdir(parents=True)
    print("Report:", out, flush=True)
    roles = [f"client{n+1}" for n in range(players)]
    size = 960, 540
    clients = []
    two_window_flag = ["-CalyxTwoWindows"] if two_windows else []
    test_id = f"pair{time.time_ns()}" if profiles else None
    host_profile_args, client_profile_args = profile_flags(test_id)
    with LocalRuntime(out, quiet=True, drawn=players, plain=1) as rt:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", rt.port))
        server = rt.start("server", ["/Game/Calyx/Clearing", "-server", "-nullrhi", "-CalyxLocalGuests",
                                      "-notracethreading", f"-port={rt.port}", *two_window_flag, *host_profile_args])
        rt.until(lambda: server.poll() is not None or ("server", "udp", "127.0.0.1", rt.port) in rt.observed,
                 90, "Local server did not start")
        if server.poll() is not None:
            raise RuntimeError(f"Server exited during startup. See {out / 'server.log'}")
        for name in roles:
            folder = out / name
            folder.mkdir()
            clients.append(rt.start(name, ["-CalyxLocalGuests", "-windowed", "-ForceRes", "-RenderOffscreen",
                                           f"-ResX={size[0]}", f"-ResY={size[1]}", "-CalyxOpeningOnly",
                                           f"-HuntPlayers={players}", f"-HuntShots={folder}", *two_window_flag, *client_profile_args],
                                    staged=True, render=True))

        def done():
            if server.poll() is not None:
                raise RuntimeError("Local server stopped while the clients were connected")
            if any(proc.poll() not in (None, 0) for proc in clients):
                raise RuntimeError("A staged client exited with an error")
            return all(proc.poll() is not None for proc in clients)

        rt.until(done, 120, "Timed out waiting for both staged clients")

    report = analyze_server_log(out / "server.log")
    report["twoWindows"] = bool(two_windows)
    report["profileTestId"] = test_id
    report["minCommitHeadroomMiB"] = rt.min_commit_mib
    report["peakPrivateMiB"] = rt.peak_private_mib
    report["captures"] = [validate_png(out / name / "opening.png", size) for name in roles]
    report["udpRoles"] = sorted({name for name, kind, ip, _ in rt.observed if kind == "udp" and is_loopback(ip)})
    (out / "summary.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print("Peak private memory in MiB", rt.peak_private_mib)
    print("Min commit headroom in MiB", rt.min_commit_mib)
    print("Active guests together", report["peakActiveGuests"], "UDP roles", report["udpRoles"])
    if (report["guestJoined"] != players or report["peakActiveGuests"] != players
            or report["udpRoles"] != [*roles, "server"]
            or report["versionMismatches"] or report["nonLoopbackRemote"] or report["errors"] or any(report["captures"])):
        raise SystemExit(f"Staged check failed. See {out / 'summary.json'}")
    print(f"{players} packaged client(s) joined one local server and exited cleanly.")


if __name__ == "__main__":
    opts = build_parser().parse_args()
    run(opts.players, two_windows=opts.two_windows, profiles=opts.profiles)
