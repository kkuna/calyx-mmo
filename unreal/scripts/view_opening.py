"""Capture a single 1080p frame of normal solo play. No input, sound, or server."""
import time
from local_runtime import LocalRuntime, ROOT


def opening():
    out = ROOT / "results" / time.strftime("opening-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    print("Report:", out, flush=True)
    frame = out / "opening.png"
    with LocalRuntime(out, drawn=1, plain=0) as rt:
        game = rt.start("view", [
            "/Game/Calyx/Clearing", "-game", "-RenderOffscreen", "-windowed",
            "-ForceRes", "-ResX=1920", "-ResY=1080", "-notracethreading",
            "-HuntPlayers=1", "-HuntShots=" + str(out), "-CalyxOpeningOnly",
            "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
        ], render=True)
        rt.until(lambda: game.poll() is not None, 420, f"Opening capture timed out. Check {out / 'view.log'}")
    if game.returncode or not frame.exists() or not frame.read_bytes().endswith(b"IEND\xaeB\x60\x82"):
        raise SystemExit(f"Missing or incomplete capture. See {out / 'view.log'}")
    print(frame)


if __name__ == "__main__":
    opening()
