"""Restore the exact local UE 5.9 template dependencies used by Calyx."""
from pathlib import Path
import hashlib
import json
import os
import shutil

ROOT = Path(__file__).resolve().parents[1]
UE = Path(os.environ.get("CALYX_UE", "C:/Program Files/Epic Games/UE_5.9"))
SOURCE = UE / "Templates/TemplateResources/High/Characters/Content/Mannequins"
DEST = ROOT / "Calyx/Content/Characters/Mannequins"


def matches(path, digest):
    return path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() == digest


def main():
    manifest = json.loads(Path(__file__).with_name("mannequins.json").read_text(encoding="utf-8"))
    pending = []
    for name, digest in manifest.items():
        src, dst = SOURCE / name, DEST / name
        if not src.resolve().is_relative_to(SOURCE.resolve()) or not dst.resolve().is_relative_to(DEST.resolve()):
            raise ValueError(f"Invalid template path {name}")
        if dst.exists():
            if not matches(dst, digest):
                raise SystemExit(f"Local template differs, preserving {dst}. Review before restoring.")
        elif matches(src, digest):
            pending.append((src, dst, digest))
        else:
            raise SystemExit(f"Missing or different UE 5.9 file {src}. Check CALYX_UE and the installed Templates and Feature Packs.")
    for src, dst, digest in pending:
        dst.parent.mkdir(parents=True, exist_ok=True)
        with src.open("rb") as f, dst.open("xb") as out:
            shutil.copyfileobj(f, out)
        if not matches(dst, digest):
            raise SystemExit(f"Template verification failed for {dst}.")
    print(f"Verified {len(manifest)} Unreal template files ({len(pending)} restored).")


if __name__ == "__main__":
    main()
