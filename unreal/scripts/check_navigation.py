"""Build and exercise the Reach's navigation mesh in a headless authority world."""
import socket
import time

from local_runtime import LocalRuntime, PORT, ROOT


def run():
    out = ROOT / "results" / time.strftime("navigation-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    with LocalRuntime(out) as rt:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", PORT))
        server = rt.start("server", [
            "/Game/Calyx/Clearing", "-server", f"-port={PORT}", "-nullrhi",
            "-notracethreading", "-CalyxNavCheck", "-CalyxNavCheckExit",
        ])
        rt.until(lambda: server.poll() is not None, 60, f"No navigation result, see {out / 'server.log'}")

    log = (out / "server.log").read_text(encoding="utf-8", errors="replace")
    errors = ("Ensure condition failed", "Fatal error:", "LogCalyx: Error:", "NAVCHECK FAIL",
              "LogNavigation: Error:", "LogNavigationSystem: Error:")
    lines = [line for line in log.splitlines() if "NAVCHECK" in line or "ReachNavigation:" in line
             or any(term in line for term in errors)]
    print("\n".join(lines))
    if server.returncode or "NAVCHECK PASS tiles=" not in log or any(term in log for term in errors):
        raise SystemExit(f"Navigation check failed. See {out / 'server.log'}")


if __name__ == "__main__":
    run()
