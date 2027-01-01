"""Cook loose Win64 client content through the isolated loopback-only local runtime."""
import argparse
import sys
import time

from local_runtime import CACHE, LocalRuntime, PROJECT, ROOT

COOKED = ROOT / "Calyx/Saved/Cooked/Windows"


def cook(timeout):
    if not PROJECT.is_file():
        raise SystemExit(f"Missing project file: {PROJECT}")
    editor_dll = ROOT / "Calyx/Binaries/Win64/UnrealEditor-Calyx.dll"
    if not editor_dll.is_file():
        raise SystemExit("Build CalyxEditor first with scripts/build.ps1.")

    out = CACHE / "cook" / time.strftime("cook-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)

    args = [
        "-run=Cook",
        "-TargetPlatform=Windows",
        "-Map=/Game/Calyx/Clearing",
        "-SkipZenStore",
        "-Unversioned",
        "-fileopenlog",
        "-cookprocesscount=1",
        "-nullrhi",
        "-notracethreading",
        "-LiveCoding=0",
        "-UDPMESSAGING_TRANSPORT_ENABLE=0",
    ]

    with LocalRuntime(out, writes=True, drawn=0, plain=2) as rt:
        proc = rt.start("cook", args, render=False, visible=False, sound=False)
        rt.until(lambda: proc.poll() is not None, timeout, f"Cook timed out. See {out / 'cook.log'}")

    log = out / "cook.log"
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines() if log.exists() else []
    if proc.returncode != 0:
        errors = [s for s in lines if "Error:" in s or "Fatal error:" in s]
        if errors:
            print("\n".join(errors[-20:]), file=sys.stderr)
        raise SystemExit(f"Cook failed with exit code {proc.returncode}. See {log}")

    required = [
        COOKED / "Calyx/AssetRegistry.bin",
        COOKED / "Calyx/Content/Calyx/Clearing.umap",
    ]
    missing = [str(p) for p in required if not p.is_file()]
    if missing:
        raise SystemExit(f"Cook finished without expected outputs: {', '.join(missing)}. See {log}")
    if (COOKED / "ue.projectstore").exists():
        raise SystemExit(f"Unexpected ZenStore marker under {COOKED}; loose cook required.")

    print("Cooked Win64 client content:", COOKED)
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--timeout", type=int, default=1800, help="Cook timeout in seconds")
    args = parser.parse_args()
    if args.timeout < 60:
        parser.error("Timeout must be at least 60 seconds.")
    return cook(args.timeout)


if __name__ == "__main__":
    sys.exit(main())
