"""Print what each weapon does in damage a second, worked out from Config/Weapons.json by the game's own combat rules.

    python unreal/scripts/weapon_report.py

Needs a built editor target. Generate and build first after changing the file. See design/pacing.md.
"""
import time

from local_runtime import LocalRuntime, ROOT


def run():
    out = ROOT / "results" / time.strftime("weapon-report-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    with LocalRuntime(out, drawn=0, plain=1) as runtime:
        runner = runtime.start("report", [
            "/Game/Calyx/Clearing", "-game", "-nullrhi", "-notracethreading",
            "-ExecCmds=Automation RunTests Calyx.Weapons.DamageReport", "-TestExit=Automation Test Queue Empty",
        ])
        runtime.until(lambda: runner.poll() is not None, 95, "The report timed out. Check " + str(out / "report.log"))
    log = (out / "report.log").read_text(encoding="utf-8", errors="replace").splitlines()
    table = [line.split("DAMAGE| ", 1)[1] for line in log if "DAMAGE| " in line]
    if not table:
        raise SystemExit(f"No report was printed. See {out / 'report.log'}")
    print("Damage a second on one machine that stands still, in starting gear. Share: of the Shock-Maul's basic attack.")
    print("With skills: every damaging skill used as soon as the shared and its own cooldown allow.")
    print("With openings: the same, when those skills leave the machine open to three tenths more damage.\n")
    print("\n".join(table))
    if not any("Calyx.Weapons.DamageReport" in line and "Result={Success}" in line for line in log):
        print("\nSome figures are outside the tolerances held by the test:")
        print("\n".join(line.split("Error: ", 1)[-1] for line in log if "LogAutomationController: Error:" in line))
        raise SystemExit(1)


if __name__ == "__main__":
    run()
