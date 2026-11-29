import unittest

from hardware_haswell_vblank import copy_result, present_result, vblank_result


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

    def size_series(self, stop_phase=None, retry=False, row_timing=False, large_copy=False):
        if large_copy:
            header = ("hsw-copy: v=7 state=ready width=256 first_rows=112 max_rows=128 step_rows=16 bottom=768 "
                      "engine=rep-movsl clock=pm-shared-brackets")
        elif row_timing:
            header = ("hsw-copy: v=5 state=ready width=256 first_rows=96 max_rows=96 step_rows=16 bottom=768 "
                      "engine=rep-movsl clock=pm-three-samples")
        elif retry:
            header = ("hsw-copy: v=4 state=ready width=256 first_rows=80 max_rows=96 step_rows=16 bottom=768 "
                      "engine=rep-movsl")
        else:
            header = "hsw-copy: v=3 state=ready width=256 max_rows=96 step_rows=16 bottom=768"
        rows = [header + " budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0"]
        phases = stop_phase or (2 if row_timing else 4 if retry or large_copy else 12)
        loads_per_pass = 5 if row_timing else 3
        first_height = 112 if large_copy else 96 if row_timing else 80 if retry else 16
        for phase in range(1, phases + 1):
            base = phase * 120000
            height = first_height + 16 * ((phase - 1) // 2)
            stopped = phase == stop_phase
            rows.append(f"hsw-copy-pass: phase={phase} reason={'row-budget' if stopped else 'none'} "
                        f"begin={base} end={base+55000} polls=11000 attempts={1 if stopped else 3} "
                        f"copies={0 if stopped else 3}")
            rows.append(f"hsw-copy-overlap: phase={phase} blit_us={base+1000}")
            for index in range(1 if stopped else 3):
                count = height - int(stopped)
                edge = base + 5000 + 16667 * index
                frame = phase * 6 + index
                rows.append(f"hsw-copy-burst: phase={phase} index={index} rows={count} edge={edge} "
                            f"start={edge+40} end={edge+250} frames={frame},{frame} lines=771,781")
                if stopped:
                    rows.append(f"hsw-copy-limit: phase={phase} burst={index} rows={count} at={edge+420} "
                                f"frame={frame} line=789")
            for index in range(loads_per_pass):
                start = base + 500 + index * 20000
                rows.append(f"hsw-copy-load: frame={(phase-1)*loads_per_pass+index+1} begin={start} end={start+4000} bytes=8192")
        frames = phases * loads_per_pass
        rows += [f"deskd: exited frames={frames} fb_bytes={frames*8192}",
                 EXIT.replace("active=2", f"active={phases}"), "laptop-capture: completed=yes"]
        return "\n".join(rows)

    def test_size_series_qualifies_full_pairs_up_to_96_kib(self):
        result = copy_result(self.size_series())
        self.assertEqual(result["status"], "QUALIFIED")
        self.assertEqual(result["qualified_bytes"], [n * 1024 for n in range(16, 97, 16)])
        self.assertIsNone(result["guard_stop"])

    def test_size_series_stops_at_a_real_guard_before_the_next_row(self):
        receipt = self.size_series(stop_phase=6)
        result = copy_result(receipt)
        self.assertEqual(result["status"], "BOUNDED")
        self.assertEqual(result["qualified_bytes"], [16384, 32768])
        self.assertEqual(result["guard_stop"]["bytes"], 49152)
        self.assertEqual(result["guard_stop"]["written_bytes"], 48128)
        self.assertIsNone(copy_result(receipt.replace("at=725420", "at=725400")))
        self.assertIsNone(copy_result(receipt.replace("at=725420", "at=7254200")))
        self.assertIsNone(copy_result(receipt.replace("phase=6 burst=0", "phase=5 burst=0")))
        self.assertIsNone(copy_result(receipt.replace("blit_us=721000", "blit_us=726000")))
        self.assertEqual(copy_result(receipt.replace("blit_us=721000", "blit_us=724800"))["status"],
                         "INCOMPLETE")

    def test_optimized_retry_requires_80_and_96_kib_pass_pairs(self):
        receipt = self.size_series(retry=True)
        result = copy_result(receipt)
        self.assertEqual(result["status"], "QUALIFIED")
        self.assertEqual(result["qualified_bytes"], [81920, 98304])
        self.assertIsNone(copy_result(receipt.replace("engine=rep-movsl", "engine=scalar")))
        self.assertIsNone(copy_result(receipt.replace("rows=80 edge=", "rows=16 edge=", 1)))
        limited = copy_result(self.size_series(stop_phase=4, retry=True))
        self.assertEqual(limited["status"], "BOUNDED")
        self.assertEqual(limited["qualified_bytes"], [81920])
        self.assertEqual(limited["guard_stop"]["bytes"], 98304)
        self.assertEqual(limited["guard_stop"]["written_bytes"], 97280)

    def test_large_copy_qualifies_only_complete_loaded_size_pairs(self):
        receipt = self.size_series(large_copy=True)
        result = copy_result(receipt)
        self.assertEqual(result["status"], "QUALIFIED")
        self.assertEqual(result["qualified_bytes"], [112 * 1024, 128 * 1024])
        self.assertIsNone(copy_result(receipt.replace("rows=128 edge=", "rows=112 edge=", 1)))
        self.assertIsNone(copy_result(receipt.replace("end=125250", "end=125501", 1)))
        self.assertIsNone(copy_result(receipt.replace("ggtt_reads=0", "ggtt_reads=1")))
        limited = copy_result(self.size_series(stop_phase=4, large_copy=True))
        self.assertEqual(limited["status"], "BOUNDED")
        self.assertEqual(limited["qualified_bytes"], [112 * 1024])
        self.assertEqual(limited["guard_stop"]["bytes"], 128 * 1024)
        self.assertEqual(limited["guard_stop"]["written_bytes"], 127 * 1024)


    def test_row_timing_requires_two_loaded_96_kib_passes_and_the_pm_clock(self):
        receipt = self.size_series(row_timing=True)
        result = copy_result(receipt)
        self.assertEqual(result["status"], "QUALIFIED")
        self.assertEqual(result["qualified_bytes"], [98304])
        self.assertEqual(len(result["passes"]), 2)
        self.assertIsNone(copy_result(receipt.replace("clock=pm-three-samples", "clock=tsc")))
        self.assertIsNone(copy_result(receipt.replace("rows=96 edge=", "rows=80 edge=", 1)))
        limited = copy_result(self.size_series(stop_phase=2, row_timing=True))
        self.assertEqual(limited["status"], "BOUNDED")
        self.assertEqual(limited["qualified_bytes"], [])
        self.assertEqual(limited["guard_stop"]["bytes"], 98304)

    def test_shared_clock_profile_retains_copy_and_guard_evidence(self):
        def shared_clock(receipt):
            return receipt.replace("v=5 state=", "v=6 state=").replace("pm-three-samples", "pm-shared-brackets")

        receipt = shared_clock(self.size_series(row_timing=True))
        result = copy_result(receipt)
        self.assertEqual(result["status"], "QUALIFIED")
        self.assertEqual(result["qualified_bytes"], [98304])
        self.assertIsNone(copy_result(receipt.replace("pm-shared-brackets", "pm-three-samples")))
        self.assertIsNone(copy_result(receipt.replace("end=125250", "end=125501", 1)))
        limited = copy_result(shared_clock(self.size_series(stop_phase=2, row_timing=True)))
        self.assertEqual(limited["status"], "BOUNDED")
        self.assertEqual(limited["guard_stop"]["written_bytes"], 97280)


class HaswellPresentTests(unittest.TestCase):
    header = ("hsw-present: v=1 state=ready limit_bytes=98304 "
              "display_stores=0 ggtt_reads=0 ggtt_stores=0")
    receipt = "\n".join([header,
        "hsw-present-ui: scripted=4 single=1 multiple=3 max_us=802124 pending=0 bytes=8827784",
        "hsw-present-kernel: calls=107 refreshes=104 deferred=3 misses=3 spans=9704 bytes=8827784 "
        "peak_bytes=98304 peak_us=381 late=0 lost=0 route=1 retired=1",
        "deskclient: scroll=120",
        "hsw-present-desktop: exited=1 status=0 retired=1",
        "laptop-capture: completed=yes"])

    def test_attended_present_requires_acknowledgement_before_workload(self):
        card = "hsw-present-card: ready_us=2040000"
        confirm = "hsw-present-visibility: state=confirmed ready_us=2040000 ack_us=3000000 workload_us=4010000"
        receipt = "\n".join([self.receipt, card, confirm])
        self.assertEqual(present_result(receipt, attended=True)["status"], "OBSERVED")
        for case in (self.receipt, receipt.replace(card, ""),
                     receipt.replace("ack_us=3000000", "ack_us=2040000"),
                     receipt.replace("workload_us=4010000", "workload_us=3000000"),
                     receipt.replace(confirm,
                         "hsw-present-visibility: state=timeout ready_us=2040000 ack_us=0 workload_us=0"),
                     receipt.replace("state=confirmed", "state=cancelled")):
            self.assertEqual(present_result(case, attended=True)["status"], "INCOMPLETE")
        self.assertEqual(present_result(self.header.replace("ready", "refused"), attended=True), {"status": "REFUSED"})

    def test_attended_pointer_needs_hardware_and_manual_compositor_events(self):
        receipt = "\n".join([
            self.receipt,
            "hsw-present-card: ready_us=2040000",
            "hsw-present-visibility: state=confirmed ready_us=2040000 ack_us=3000000 workload_us=4010000",
            "hsw-present-move: spans=1239 refreshes=13 drain_us=240000",
            "hsw-present-pointer: active=1 motion=90 wheel=5 drag_moves=20",
            "hsw-present-trackpad: found=1 ready=1 pointer=1 gestures=1 contacts=99 motion=90 scroll=7 buttons=2 errors=0 overflow=0",
        ])
        result = present_result(receipt, attended=True)
        self.assertEqual(result["status"], "OBSERVED")
        self.assertEqual(result["pointer_status"], "OBSERVED")
        self.assertEqual(result["move"]["spans"], 1239)
        self.assertIsNone(present_result(receipt.replace("refreshes=13 drain", "refreshes=12 drain"), attended=True))
        legacy = present_result(receipt.replace("buttons=2", "drag=0"), attended=True)
        self.assertEqual(legacy["status"], "OBSERVED")
        self.assertEqual(legacy["pointer_status"], "INCOMPLETE")
        self.assertEqual(legacy["trackpad"]["two_finger_drag"], 0)
        for old, new in (("wheel=5", "wheel=0"), ("drag_moves=20", "drag_moves=0"),
                         ("gestures=1", "gestures=0"), ("scroll=7", "scroll=0"), ("buttons=2", "buttons=1"),
                         ("overflow=0", "overflow=1")):
            with self.subTest(old=old):
                result = present_result(receipt.replace(old, new), attended=True)
                self.assertEqual(result["status"], "OBSERVED")
                self.assertEqual(result["pointer_status"], "INCOMPLETE")

    def test_present_receipt_requires_both_producers_and_unchanged_guards(self):
        self.assertEqual(present_result(self.receipt)["status"], "OBSERVED")
        self.assertEqual(present_result(self.header.replace("ready", "refused")), {"status": "REFUSED"})
        self.assertIsNone(present_result(self.receipt.replace("ggtt_stores=0", "ggtt_stores=1")))
        for old, new in (("peak_bytes=98304", "peak_bytes=98305"), ("peak_us=381", "peak_us=501"),
                         ("pending=0", "pending=1"), ("late=0", "late=1"), ("lost=0", "lost=1"),
                         ("scripted=4", "scripted=3"), ("retired=1", "retired=0"),
                         ("8827784", "8827780"), ("completed=yes", "completed=NO")):
            with self.subTest(old=old):
                self.assertEqual(present_result(self.receipt.replace(old, new, 1))["status"], "INCOMPLETE")

    def test_drag_preview_and_release_are_scored_separately(self):
        drag = ("hsw-present-drag: updates=20 feedback_drains=11 feedback_us=28701 feedback_refreshes=2 "
                "priority_peak=173 releases=2 redraws=2 redraw_us=230000 redraw_refreshes=13 cancels=1")
        receipt = self.receipt+"\n"+drag
        result = present_result(receipt)
        self.assertEqual(result["drag_status"], "OBSERVED")
        self.assertTrue(result["feedback_within_two_refreshes"])
        self.assertEqual(result["drag"]["redraw_refreshes"], 13)
        self.assertFalse(present_result(receipt.replace("feedback_refreshes=2", "feedback_refreshes=3"))[
            "feedback_within_two_refreshes"])
        self.assertIsNone(present_result(receipt.replace("redraws=2", "redraws=3")))
