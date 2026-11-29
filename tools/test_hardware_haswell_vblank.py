import unittest

from hardware_haswell_vblank import vblank_result


HEADER = ("hsw-vblank: v=1 state=ready total_word=0x00000000031f02ff "
          "blank_word=0x00000000031f02ff ddi=0x0000000082200000 stores=0 ggtt_reads=0")
PASS = ("hsw-vblank-pass: phase={phase} state=observed begin=2000 end=68000 polls=5000 discarded=5 "
        "gap_us=39 period=3,16609,16709 blank=3,615,720")
WAKE = "hsw-vblank-wake: phase={phase} samples=7 missed=1 min_us=10 max_us=90"
GAP = ("hsw-vblank-gap: phase={phase} begin=3000 end=6162 between_us=3154 last_read_us=4 "
       "max_read_us=6 skipped=0 frames=1,1 ticks=1 switches=2 preemptions=1 "
       "smi_valid=1 pass_smis=0 kept=2 dropped=0")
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

    def test_v2_binds_gap_trace_to_the_measured_pass(self):
        latest = "\n".join([HEADER.replace("v=1", "v=2")] +
                           [line.format(phase=phase) for phase in range(3)
                            for line in (PASS.replace("gap_us=39", "gap_us=3162"), GAP, WAKE)] +
                           ["deskd: exited frames=8 fb_bytes=5100000", EXIT, "laptop-capture: completed=yes"])
        trace = vblank_result(latest)["passes"][2]["gap_trace"]
        self.assertEqual(trace["between_us"], 3154)
        self.assertEqual(trace["switches"], 2)
        self.assertEqual(trace["preserved_frame_edges"], 2)
        for old, new in ((GAP.format(phase=0)+"\n", ""),
                         ("phase=1 begin=3000", "phase=0 begin=3000"),
                         ("end=6162", "end=6163"),
                         ("last_read_us=4", "last_read_us=4000"),
                         ("skipped=0", "skipped=6"),
                         ("smi_valid=1 pass_smis=0", "smi_valid=0 pass_smis=1")):
            with self.subTest(old=old):
                self.assertIsNone(vblank_result(latest.replace(old, new, 1)))
