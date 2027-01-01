"""Compact QA capture is explicit and cannot change a normal game's graphics."""
import os
import unittest
from unittest.mock import patch

from local_runtime import preview_override


class PreviewTests(unittest.TestCase):
    def test_requires_explicit_editor_capture(self):
        args = ["-game", "-RenderOffscreen"]
        flags = dict(render=True, staged=False, visible=False)
        with patch.dict(os.environ, CALYX_PREVIEW_MEMORY=""):
            self.assertEqual([], preview_override(args, **flags))
        with patch.dict(os.environ, CALYX_PREVIEW_MEMORY="compact"):
            override = preview_override(args, **flags)
            self.assertEqual(1, len(override))
            self.assertTrue(override[0].startswith("-ini:Engine:[SystemSettings]:"))
            self.assertIn("r.ScreenPercentage=76", override[0])
            for flag in flags:
                with self.subTest(flag=flag):
                    self.assertEqual([], preview_override(args, **{**flags, flag: not flags[flag]}))
            for other in (["-game"], ["-RenderOffscreen", "-run=pythonscript"], []):
                with self.subTest(args=other):
                    self.assertEqual([], preview_override(other, **flags))
