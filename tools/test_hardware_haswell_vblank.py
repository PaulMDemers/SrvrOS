import unittest

from hardware_haswell_vblank import copy_result, vblank_result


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


class HaswellCopyTests(unittest.TestCase):
    header = ("hsw-copy: v=1 state=ready width=256 height=16 y=752 budget_us=500 "
              "display_stores=0 ggtt_reads=0 ggtt_stores=0")

    def receipt(self):
        rows = [self.header]
        for phase, base in [(1, 1000), (2, 700000)]:
            rows.append(f"hsw-copy-pass: phase={phase} reason=none begin={base} end={base+55000} "
                        "polls=11000 attempts=3 copies=3")
            for burst in range(3):
                edge = base + 1000 + 16667 * burst
                frame = 25 + burst + 42 * phase
                rows.append(f"hsw-copy-burst: phase={phase} index={burst} rows=16 edge={edge} "
                            f"start={edge+40} end={edge+260} frames={frame},{frame} lines=771,781")
            for i in range(5):
                start = base + 10000 * i
                rows.append(f"hsw-copy-load: frame={1 + (phase-1)*5+i} begin={start} end={start+4000} bytes=8192")
        return "\n".join([*rows, "deskd: exited frames=10 fb_bytes=81920", EXIT,
                          "laptop-capture: completed=yes"])

    def test_exact_copy_and_overlap(self):
        result = copy_result(self.receipt())
        self.assertEqual(result["status"], "QUALIFIED")
        self.assertEqual(result["copy_bytes"], 16384)
        self.assertEqual([row["desktop_frames"] for row in result["passes"]], [5, 5])

    def test_rejects_late_cross_frame_and_short_copy(self):
        for old, new in (("ggtt_stores=0", "ggtt_stores=1"), ("rows=16", "rows=15"),
                         ("end=2260", "end=2501"), ("frames=67,67", "frames=67,68"),
                         ("lines=771,781", "lines=771,799"), ("end=56000", "end=101001")):
            with self.subTest(old=old):
                self.assertIsNone(copy_result(self.receipt().replace(old, new, 1)))

    def test_refusal_and_missing_overlap(self):
        self.assertEqual(copy_result(self.header.replace("ready", "refused")), {"status": "REFUSED"})
        evidence = self.receipt().replace("begin=700000 end=755000", "begin=800000 end=855000")
        for amount in (701000, 717667, 734334):
            for value in (amount, amount + 40, amount + 260):
                evidence = evidence.replace(f"={value} ", f"={value+100000} ")
        self.assertEqual(copy_result(evidence)["status"], "INCOMPLETE")

    def test_retry_binds_each_kernel_blit_to_a_completed_desktop_frame(self):
        receipt = self.receipt().replace("v=1 state", "v=2 state")
        witness1 = "hsw-copy-overlap: phase=1 blit_us=3500"
        witness2 = "hsw-copy-overlap: phase=2 blit_us=702500"
        receipt += "\n" + witness1 + "\n" + witness2
        self.assertEqual(copy_result(receipt)["status"], "QUALIFIED")
        self.assertIsNone(copy_result(receipt.replace(witness2, "")))
        self.assertIsNone(copy_result(receipt.replace("blit_us=702500", "blit_us=3500")))
        self.assertIsNone(copy_result(receipt.replace("blit_us=3500", "blit_us=2000")))
        self.assertEqual(copy_result(receipt.replace("blit_us=702500", "blit_us=705000"))["status"],
                         "INCOMPLETE")
        self.assertIsNone(copy_result(receipt.replace("blit_us=702500", "blit_us=0")))
