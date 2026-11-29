import unittest

from hardware_haswell_vblank import vblank_result


HEADER = ("hsw-vblank: v=1 state=ready total_word=0x00000000031f02ff "
          "blank_word=0x00000000031f02ff ddi=0x0000000082200000 stores=0 ggtt_reads=0")
PASS = ("hsw-vblank-pass: phase={phase} state=observed begin=2000 end=68000 polls=5000 discarded=5 "
        "gap_us=39 period=3,16609,16709 blank=3,615,720")
WAKE = "hsw-vblank-wake: phase={phase} samples=7 missed=1 min_us=10 max_us=90"
EXIT = "hsw-vblank-desktop: state=exited active=2 status=0"
RECEIPT = "\n".join([HEADER] +
                    [line.format(phase=phase) for phase in range(3) for line in (PASS, WAKE)] +
                    ["deskd: exited frames=8 fb_bytes=5100000", EXIT, "laptop-capture: completed=yes"])


class HaswellVblankTests(unittest.TestCase):
    def test_observed(self):
        result = vblank_result(RECEIPT)
        self.assertEqual(result["status"], "OBSERVED")
        self.assertEqual(result["blank_lines"], [768, 800])
        self.assertEqual(result["passes"][2]["blank_us"], [615, 720])
        self.assertEqual(result["wakes"][2]["missed"], 1)

    def test_missing_work_and_invalid_evidence(self):
        for old, new in (("phase=2 state=observed", "phase=1 state=observed"),
                         ("state=observed", "state=incomplete"),
                         ("frames=8", "frames=0"),
                         ("active=2", "active=1"),
                         ("status=0", "status=1"),
                         ("missed=1", "missed=2"),
                         ("ggtt_reads=0", "ggtt_reads=1"),
                         ("16609", "610"),
                         ("68000", "180000")):
            with self.subTest(old=old, new=new):
                self.assertIsNone(vblank_result(RECEIPT.replace(old, new, 1)))
        self.assertEqual(vblank_result(RECEIPT.replace("completed=yes", "completed=NO"))["status"],
                         "INCOMPLETE")

    def test_refused_has_no_measurements(self):
        refused = HEADER.replace("state=ready", "state=refused")
        self.assertEqual(vblank_result(refused), {"status": "REFUSED"})
        self.assertIsNone(vblank_result(refused + "\n" + PASS.format(phase=0)))
