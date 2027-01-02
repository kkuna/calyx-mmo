"""The last step of scripts/kit_import.py, in the game's own editor: write down which recorded clip plays for which action."""
import os
from pathlib import Path
import sys

os.environ["CALYX_KIT_STEP"] = "index"
sys.path.insert(0, str(Path(__file__).resolve().parent))
import kit_import  # noqa: E402,F401  runs that step
