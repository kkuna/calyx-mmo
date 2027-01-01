"""The captured release direction must survive the actual client/server path."""
import unittest

from check_machines import _release_view_matches


class ReleaseViewTests(unittest.TestCase):
    lead = "MACHINECHECK LEAD pitch=-9.4300 yaw=179.9998"
    shot = "MACHINECHECK SERVER shot pitch=-9.4325 yaw=-179.9998 hit=SowerHit_7"

    def test_quantization_and_optional_followup(self):
        extra = "MACHINECHECK SERVER shot pitch=4.3210 yaw=12.0000"
        self.assertTrue(_release_view_matches(self.lead, self.shot + "\n" + extra))

    def test_reject_stale_pitch_or_yaw_on_any_attempt(self):
        sent = self.lead + "\n" + self.lead
        for stale in (self.shot.replace("-9.4325", "-8.55"), self.shot.replace("-179.9998", "178.75")):
            self.assertFalse(_release_view_matches(sent, self.shot + "\n" + stale))

    def test_missing_evidence(self):
        self.assertFalse(_release_view_matches("", self.shot))
        self.assertFalse(_release_view_matches(self.lead, ""))
        self.assertFalse(_release_view_matches(self.lead + "\n" + self.lead, self.shot))
