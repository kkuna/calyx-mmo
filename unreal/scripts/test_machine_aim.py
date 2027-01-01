"""The captured release direction must survive the actual client/server path."""
import unittest

from check_machines import _release_view_matches


class ReleaseViewTests(unittest.TestCase):
    # The client logs the aim of every frame while the draw ends. The server logs the one shot that left.
    lead = "MACHINECHECK LEAD attempt=1 pitch=-9.3100 yaw=179.9000\nMACHINECHECK LEAD attempt=1 pitch=-9.4300 yaw=179.9998"
    again = lead.replace("attempt=1", "attempt=2")
    shot = "MACHINECHECK SERVER shot pitch=-9.4325 yaw=-179.9998 hit=SowerHit_7"

    def test_quantization_and_optional_followup(self):
        extra = "MACHINECHECK SERVER shot pitch=4.3210 yaw=12.0000"
        self.assertTrue(_release_view_matches(self.lead, self.shot + "\n" + extra))

    def test_reject_stale_pitch_or_yaw_on_any_attempt(self):
        sent = self.lead + "\n" + self.again
        self.assertTrue(_release_view_matches(sent, self.shot + "\n" + self.shot))
        for stale in (self.shot.replace("-9.4325", "-8.55"), self.shot.replace("-179.9998", "178.75")):
            self.assertFalse(_release_view_matches(sent, self.shot + "\n" + stale))

    def test_missing_evidence(self):
        self.assertFalse(_release_view_matches("", self.shot))
        self.assertFalse(_release_view_matches(self.lead, ""))
        self.assertFalse(_release_view_matches(self.lead + "\n" + self.again, self.shot))
