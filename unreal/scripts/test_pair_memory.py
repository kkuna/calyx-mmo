"""Unit tests for opt-in -CalyxTwoWindows launcher helpers and CLI flags (no UE launches)."""
import os
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
SCRIPTS = HERE if HERE.name == "scripts" else HERE.parents[1] / "scripts"
if str(SCRIPTS) not in sys.path:
    sys.path.append(str(SCRIPTS))
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import hunt
import local_runtime
import staged_pair


class TwoWindowsOverrideTests(unittest.TestCase):
    def test_server_override_requires_explicit_two_windows_opt_in(self):
        base = ["/Game/Calyx/Clearing", "-server", "-nullrhi", "-CalyxLocalGuests"]
        self.assertEqual(([], {}), local_runtime.two_windows_server_override(base, render=False, staged=False))

        opted = [*base, "-CalyxTwoWindows"]
        extra_args, extra_env = local_runtime.two_windows_server_override(opted, render=False, staged=False)
        self.assertIn("-NoShaderCompile", extra_args)
        self.assertIn("-NoDependsGathering", extra_args)
        self.assertIn("-NoAssetRegistryCacheWrite", extra_args)
        self.assertTrue(any(a.startswith("-ini:Engine:") and "Engine.Python.IsEnabledByDefault=0" in a for a in extra_args))
        self.assertTrue(any("r.GenerateMeshDistanceFields=False" in a for a in extra_args))
        self.assertEqual({"UE_SKIP_UBT_SDK_SETUP": "1"}, extra_env)

        # Never applies to rendered, staged, or non-server processes.
        self.assertEqual(([], {}), local_runtime.two_windows_server_override(opted, render=True, staged=False))
        self.assertEqual(([], {}), local_runtime.two_windows_server_override(opted, render=False, staged=True))
        self.assertEqual(([], {}), local_runtime.two_windows_server_override(["-game", "-nullrhi", "-CalyxTwoWindows"], render=False, staged=False))

    def test_editor_client_override_never_injects_ini_into_shipping(self):
        args = ["127.0.0.1:17857", "-game", "-windowed", "-CalyxTwoWindows"]
        self.assertEqual([], local_runtime.two_windows_editor_client_override(args, render=True, staged=True))
        self.assertEqual([], local_runtime.two_windows_editor_client_override(args, render=False, staged=False))
        self.assertEqual([], local_runtime.two_windows_editor_client_override(["-game", "-windowed"], render=True, staged=False))

        override = local_runtime.two_windows_editor_client_override(args, render=True, staged=False)
        self.assertEqual(1, len(override))
        self.assertTrue(override[0].startswith("-ini:Engine:[SystemSettings]:"))
        self.assertIn("r.PSOPrecaching=0", override[0])
        self.assertIn("r.Lumen.DiffuseIndirect.Allow=0", override[0])
        self.assertIn("r.Shadow.Virtual.Enable=0", override[0])
        self.assertIn("r.Nanite.Streaming.StreamingPoolSize=64", override[0])
        self.assertIn("r.Streaming.PoolSize=256", override[0])

    def test_profile_preview_uses_an_isolated_host(self):
        self.assertEqual(([], []), staged_pair.profile_flags(None))
        sid = "pair1798760173000000001"
        host_args, client_args = staged_pair.profile_flags(sid)
        self.assertIn("-CalyxProfileTest=" + sid, host_args)
        self.assertIn("-CalyxProfiles", host_args)
        self.assertEqual(["-CalyxProfiles"], client_args)
        for invalid in ("", "guest", "pair123", "pair../reach"):
            with self.assertRaises(ValueError):
                staged_pair.profile_flags(invalid)

    def test_existing_preview_override_unchanged(self):
        args = ["-game", "-RenderOffscreen"]
        flags = dict(render=True, staged=False, visible=False)
        with patch.dict(os.environ, CALYX_PREVIEW_MEMORY=""):
            self.assertEqual([], local_runtime.preview_override(args, **flags))
        with patch.dict(os.environ, CALYX_PREVIEW_MEMORY="compact"):
            override = local_runtime.preview_override(args, **flags)
            self.assertEqual(1, len(override))
            self.assertIn("r.ScreenPercentage=76", override[0])

    def test_staged_pair_cli_flags(self):
        parser = staged_pair.build_parser()
        default_opts = parser.parse_args([])
        self.assertEqual(2, default_opts.players)
        self.assertFalse(default_opts.two_windows)

        tw_opts = parser.parse_args(["--players", "2", "--two-windows"])
        self.assertEqual(2, tw_opts.players)
        self.assertTrue(tw_opts.two_windows)

    def test_single_player_uses_saved_display_mode_unless_size_is_explicit(self):
        for mode in ([], ["--profiles"]):
            self.assertFalse(hunt.arguments(["play", *mode]).force_size)
        for size in (["--width", "1440"], ["--height", "900"]):
            self.assertTrue(hunt.arguments(["play", *size]).force_size)
        self.assertTrue(hunt.arguments(["play", "--players", "2"]).force_size)

    def test_hunt_cli_two_windows_validation(self):
        ok = hunt.arguments(["play", "--players", "2", "--staged", "--two-windows"])
        self.assertTrue(ok.two_windows)
        self.assertTrue(ok.staged)

        ok_editor = hunt.arguments(["play", "--players", "2", "--two-windows"])
        self.assertTrue(ok_editor.two_windows)
        self.assertFalse(ok_editor.staged)

        normal = hunt.arguments(["play", "--players", "1"])
        self.assertFalse(normal.two_windows)

        with self.assertRaises(SystemExit):
            hunt.arguments(["play", "--players", "1", "--two-windows"])
        with self.assertRaises(SystemExit):
            hunt.arguments(["test", "--players", "2", "--two-windows"])


if __name__ == "__main__":
    unittest.main()
