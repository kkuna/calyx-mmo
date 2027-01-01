"""Single-process standalone desktop offscreen check for Part 7 UX, focus, settings, and keybinds.

Launches ONE private NM_Standalone Unreal 5.9 offscreen desktop client (1600x900) through
scripts/local_runtime.py in a standard guest session with -nosound and an isolated preferences
folder under Calyx/Saved/DesktopTests/<uniqueAlnum>/Preferences.ini (never touches the user's
real Preferences.ini, never switches any real display, and never starts guest networking).

Verifies:
  1. Real held sprint/move and aim inputs cleared on Desktop->ActivationChanged(false),
     Click-to-Resume overlay blocks movement until left click, then resumes gameplay
     (01_click_to_resume.png)
  2. Combined focus regression: simulated Alt+Enter produces a pending display change that
     expires after the real 15s wall-clock deadline while unfocused; asserts deadline reversion,
     cursor remains free, zero movement, input swallowed (including Enter/Swap/WASD/Shift/RMB),
     audio stays muted (CalyxPrefs::Suspended) until left-click resume after reactivation, and
     movement + action keys work cleanly afterwards
  3. Escape menu opens and closes cleanly without exiting (02_escape_menu.png)
  4. Chat opens with Enter, accepts Slate typing including movement letters without moving/acting,
     and delivers message on Enter
  5. Isolated preferences save/load round-trip in Saved/DesktopTests/<id>/Preferences.ini
     (real user Preferences.ini and GameUserSettings.ini untouched)
  6. Live action rebind (Swap: Q -> G) verified in actual ACalyxController::PostProcessInput
     (old Q ignored, new G swaps weapon)
  7. Simulated quality presets (all four: Low/Medium/High/Epic) and Windowed/Borderless/Exclusive
     transitions with rollback under FCalScreen::Simulated() == true
  8. Quiet lit gameplay view with minimap/HUD after resuming and rebinding (03_gameplay_minimap.png)
  9. The frame limit row, reached by keys and changed by key and mouse; F11 keeps it (04_frame_limit.png)
     and VSync switches it off (05_frame_limit_vsync.png)
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import struct
import sys
import time

try:
    from local_runtime import ROOT, LocalRuntime
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
    from local_runtime import ROOT, LocalRuntime

EXPECTED_WIDTH = 1600
EXPECTED_HEIGHT = 900
MIN_PNG_BYTES = 25_000
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
PNG_IEND_TRAILER = b"IEND\xaeB`\x82"

EXPECTED_SHOTS = (
    "01_click_to_resume.png",
    "02_escape_menu.png",
    "03_gameplay_minimap.png",
    "04_frame_limit.png",
    "05_frame_limit_vsync.png",
)

REQUIRED_MILESTONES = (
    "DESKTOPCHECK MILESTONE startup_ready",
    "DESKTOPCHECK MILESTONE sprint_active",
    "DESKTOPCHECK MILESTONE click_to_resume_captured",
    "DESKTOPCHECK MILESTONE focus_loss_resume_ok",
    "DESKTOPCHECK MILESTONE aim_focus_loss_cleared_ok",
    "DESKTOPCHECK MILESTONE post_resume_move_ok",
    "DESKTOPCHECK MILESTONE display_expiry_unfocused_reverted_ok",
    "DESKTOPCHECK MILESTONE display_expiry_resumed_ok",
    "DESKTOPCHECK MILESTONE display_expiry_keys_after_ok",
    "DESKTOPCHECK MILESTONE escape_menu_captured",
    "DESKTOPCHECK MILESTONE escape_menu_toggle_ok",
    "DESKTOPCHECK MILESTONE chat_no_movement_ok",
    "DESKTOPCHECK MILESTONE prefs_save_load_ok",
    "DESKTOPCHECK MILESTONE simulated_screen_ok",
    "DESKTOPCHECK MILESTONE old_bind_blocked_ok",
    "DESKTOPCHECK MILESTONE new_bind_active_ok",
    "DESKTOPCHECK MILESTONE gameplay_minimap_captured",
    "DESKTOPCHECK MILESTONE frame_limit_ok",
    "DESKTOPCHECK PASS ",
)

REQUIRED_PREFS_LINES = (
    "[Calyx.Preferences]",
    "Sensitivity=1.3500",
    "Compass=true",
    "Log=true",
    "Master=0.6500",
    "[Calyx.Bindings]",
    "Swap=G",
)


def _protected_real_paths():
    paths = []
    local_app = os.environ.get("LOCALAPPDATA")
    if local_app:
        paths.append(Path(local_app) / "Calyx" / "Preferences.ini")
    cfg = ROOT / "Calyx" / "Saved" / "Config"
    paths.append(cfg / "WindowsEditor" / "GameUserSettings.ini")
    paths.append(cfg / "Windows" / "GameUserSettings.ini")
    return paths


def _file_fingerprint(path):
    if path is None or not path.exists():
        return None
    stat = path.stat()
    return (stat.st_size, stat.st_mtime_ns)


def _validate_png(path, run_started):
    if not path.is_file():
        return None, f"{path.name}: missing"
    stat = path.stat()
    if stat.st_mtime < run_started - 1.0:
        return None, f"{path.name}: stale timestamp"
    if stat.st_size < MIN_PNG_BYTES:
        return None, f"{path.name}: suspiciously small ({stat.st_size} bytes)"
    data = path.read_bytes()
    if not data.startswith(PNG_SIGNATURE) or len(data) < 33:
        return None, f"{path.name}: invalid PNG signature"
    if data[12:16] != b"IHDR":
        return None, f"{path.name}: missing IHDR chunk"
    width, height = struct.unpack(">II", data[16:24])
    if width != EXPECTED_WIDTH or height != EXPECTED_HEIGHT:
        return None, f"{path.name}: expected {EXPECTED_WIDTH}x{EXPECTED_HEIGHT}, got {width}x{height}"
    if not data.endswith(PNG_IEND_TRAILER):
        return None, f"{path.name}: truncated PNG (missing IEND)"
    digest = hashlib.sha256(data).hexdigest()
    return (width, height, stat.st_size, digest), None


def run(test_id=None, clean_prefs=False, timeout=180):
    if test_id is None:
        test_id = f"dsk{time.strftime('%Y%m%d%H%M%S')}{os.getpid()}"
    if not re.fullmatch(r"[A-Za-z0-9]{4,40}", test_id):
        raise ValueError(f"--test-id must be 4..40 ASCII alphanumeric characters, got {test_id!r}")

    prefs_dir = ROOT / "Calyx" / "Saved" / "DesktopTests" / test_id
    prefs_file = prefs_dir / "Preferences.ini"
    if prefs_file.exists():
        raise RuntimeError(f"Isolated desktop test prefs already exist: {prefs_file}. Use a unique --test-id.")

    protected_paths = _protected_real_paths()
    real_before = {p: _file_fingerprint(p) for p in protected_paths}

    out = ROOT / "results" / time.strftime("desktop-%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=False)
    run_started = time.time()

    print(f"Report:         {out}", flush=True)
    print(f"TestId:         {test_id}", flush=True)
    print(f"Isolated Prefs: {prefs_file}", flush=True)

    args = [
        "/Game/Calyx/Clearing",
        "-game",
        "-RenderOffscreen",
        "-windowed",
        "-ForceRes",
        f"-ResX={EXPECTED_WIDTH}",
        f"-ResY={EXPECTED_HEIGHT}",
        "-notracethreading",
        f"-CalyxDesktopTest={test_id}",
        f"-CalyxDesktopShots={out}",
        "-ExecCmds=t.MaxFPS 60,t.IdleWhenNotForeground 0",
    ]

    with LocalRuntime(out, drawn=1, plain=0) as rt:
        game = rt.start("desktop", args, render=True, sound=False)
        rt.until(
            lambda: game.poll() is not None,
            timeout,
            f"Desktop settings check timed out after {timeout}s, see {out / 'desktop.log'}",
        )

    log_path = out / "desktop.log"
    text = log_path.read_text(encoding="utf-8", errors="replace") if log_path.is_file() else ""
    lines = text.splitlines()

    for line in lines:
        if any(tok in line for tok in ("DESKTOPCHECK ", "LogCalyx: Error:", "Ensure condition failed", "Fatal error:")):
            print(line.split("LogCalyx: ")[-1], flush=True)

    faults = []
    if game.returncode != 0:
        faults.append(f"process exited with code {game.returncode}")

    for bad in ("DESKTOPCHECK FAIL", "LogCalyx: Error:", "Ensure condition failed", "Fatal error:"):
        for line in lines:
            if bad in line:
                faults.append(f"log error: {line.strip()}")
                break

    for token in REQUIRED_MILESTONES:
        if token not in text:
            faults.append(f"missing milestone: {token.strip()}")

    if not prefs_file.is_file() or prefs_file.stat().st_size == 0:
        faults.append(f"isolated prefs file missing or empty: {prefs_file}")
    else:
        prefs_text = prefs_file.read_text(encoding="utf-8", errors="replace")
        for expected_line in REQUIRED_PREFS_LINES:
            if expected_line not in prefs_text:
                faults.append(f"isolated prefs missing '{expected_line}'")

    for p, before_fp in real_before.items():
        if _file_fingerprint(p) != before_fp:
            faults.append(f"real user/display config modified during test: {p}")

    digests = {}
    for name in EXPECTED_SHOTS:
        info, err = _validate_png(out / name, run_started)
        if err:
            faults.append(err)
        else:
            w, h, size, digest = info
            print(f"PNG OK: {name} ({w}x{h}, {size} bytes)", flush=True)
            if digest in digests:
                faults.append(f"{name}: identical pixel digest to {digests[digest]} (frozen capture)")
            digests[digest] = name

    if faults:
        raise SystemExit(
            "Desktop settings check failed:\n  - " + "\n  - ".join(faults) + f"\nLogs & captures in: {out}"
        )

    if clean_prefs and prefs_dir.is_dir():
        shutil.rmtree(prefs_dir)
        print(f"Cleaned isolated prefs dir: {prefs_dir}", flush=True)

    print(f"Desktop settings check passed ({len(EXPECTED_SHOTS)} PNGs verified): {out}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument(
        "--test-id",
        default=None,
        help="Optional unique alphanumeric ID for -CalyxDesktopTest=<id> (default: auto-generated)",
    )
    parser.add_argument(
        "--clean-prefs",
        action="store_true",
        help="Delete Calyx/Saved/DesktopTests/<id> after a passing run",
    )
    parser.add_argument(
        "--timeout",
        type=int,
        default=180,
        help="Bounded process timeout in seconds (default: 180)",
    )
    opts = parser.parse_args()
    run(test_id=opts.test_id, clean_prefs=opts.clean_prefs, timeout=opts.timeout)
