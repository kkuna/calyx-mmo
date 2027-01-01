"""Run this project's native automation suites in a local Unreal process."""
import re
import time

from local_runtime import LocalRuntime, ROOT


def run():
    expected = set()
    # A few tests are next to the private implementations they exercise.
    declarations = re.compile(r'IMPLEMENT_\w+_AUTOMATION_TEST\s*\(\s*\w+\s*,\s*"(Calyx\.[\w.]+)"')
    for src in (ROOT / "Calyx/Source/Calyx").rglob("*.cpp"):
        expected.update(declarations.findall(src.read_text(encoding="utf-8")))
    if not expected:
        raise RuntimeError("No native test cases were found")
    out = ROOT / "results" / time.strftime("rules-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print(f"Running {len(expected)} rules checks in {out}", flush=True)
    with LocalRuntime(out, drawn=0, plain=1) as runtime:
        runner = runtime.start("rules", [
            "/Game/Calyx/Clearing", "-game", "-nullrhi", "-notracethreading",
            "-ExecCmds=Automation RunTests Calyx.", "-TestExit=Automation Test Queue Empty",
        ])
        runtime.until(lambda: runner.poll() is not None, 95, "Automation timed out. Check " + str(out / "rules.log"))
    log = (out / "rules.log").read_text(encoding="utf-8", errors="replace")
    passed = set()
    for line in log.splitlines():
        if "Test Completed." in line and "Result={Success}" in line:
            match = re.search(r"Path=\{(Calyx\.[^}]+)\}", line)
            if match:
                passed.add(match.group(1))
    failures = [s for s in log.splitlines() if "Result={Fail" in s or "LogAutomationController: Error:" in s
                or "Ensure condition failed" in s or "Fatal error:" in s or "LogCalyx: Error:" in s]
    missing = sorted(expected - passed)
    print(f"Passed {len(passed)} of {len(expected)} cases.")
    if failures or missing or runner.returncode:
        print("\n".join(failures[:20]))
        if missing:
            print("Did not verify:", ", ".join(missing))
        raise SystemExit(f"Rules run failed. See {out / 'rules.log'}")


if __name__ == "__main__":
    run()
