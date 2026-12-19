"""Exercise the reversible timer adapter and strict native receipt parser."""
from pathlib import Path
import runpy
import subprocess
import sys

trial = runpy.run_path(str(Path(__file__).with_name("trial")))
combined = "--combined" in sys.argv
rtc = "--rtc" in sys.argv
bcs = "--bcs" in sys.argv


def parse(start, final, copies):
    return trial["air71_vcs1_result"](start, final, copies, combined=combined, rtc=rtc)


def run(mode):
    if bcs and mode == "timer-engine":
        return subprocess.check_output([sys.argv[1], "ring-busy:1", "0", "air-enabled"], text=True, timeout=20)
    return subprocess.check_output([sys.argv[1], mode, "0"], text=True, timeout=20)


def reject(start, final):
    try:
        parse(start, final, 2)
    except ValueError:
        return
    raise AssertionError("accepted invalid timer observation")


log = run("pass")
rows = log.splitlines() * 2
assert trial["air71_wake_result"](rows, rows, 2, vcs1=True)["reads"] == 92
assert [p["delta_ticks"] for p in parse(rows, rows, 2)["intervals"]] == [0, 1000, 0]
flat = log.replace("ticks=744 ", "ticks=4294967040 ").splitlines()
assert not any(p["delta_ticks"] for p in parse(flat, flat, 1)["intervals"])
for old, new in (("restored=64", "restored=10"), ("stores=2", "stores=3"), ("persisted=10", "persisted=64"),
                 ("n=3 begin=", "n=2 begin="), ("ticks=744 ", "ticks=999999 "), ("live=0", "live=1"),
                 ("n=0 begin=", "n=0 begin=0"), ("n=5 begin=", "missing=")):
    assert old in log
    damaged = log.replace(old, new).splitlines() * 2
    reject(rows, damaged)
    reject(damaged, damaged)
for mode in ("timer-original", "timer-engine", "traffic-fault", "timer-apply", "timer-sample", "timer-restore",
             "wake-cache", "wake-map", "wake-recipe", "wake-loader", "wake-efi", "wake-retire",
             "wake-uncertain", "wake-no-ack", "wake-fw-after"):
    report = run(mode)
    assert "complete=0 reset=0 ggtt=0 flip=0" in report
    if mode in ("timer-original", "timer-engine", "traffic-fault"):
        assert "stores=0 " in report
    if mode in ("timer-apply", "timer-sample"):
        assert "restored=64 stores=2" in report
    if mode == "timer-restore":
        assert "restored=10 stores=2" in report and "restored=0 complete=0" in report
print("PASS VCS1 baseline, temporary and restored intervals, counter wrap, flat counter, malformed logs and 15 fault paths")


if combined:
    assert parse(rows, rows, 2)["intervals"][1]["percent"]["c3"] == 50
    for old, new in (("rounds=32", "rounds=31"), ("retired=3", "retired=2"), ("irqs=33", "irqs=32"),
                     ("clean=1", "clean=0"), ("period=62500", "period=0"), ("c2=40000000", "c2=90000000"),
                     ("core2=152000000", "core2=170000000"), ("air71-package: n=1", "air71-package: n=0"),
                     ("peer_tsc=160000000", "peer_tsc=0"), ("air71-package: n=0 begin=", "air71-package: n=0 begin=1")):
        assert old in log
        damaged = log.replace(old, new).splitlines()
        reject(damaged, damaged)
    for mode in ("joint-start", "joint-wait", "joint-stop"):
        report = run(mode)
        assert "complete=0 reset=0 ggtt=0 flip=0" in report
        assert ("stores=0 " if mode == "joint-start" else "restored=64 stores=2") in report
    print("PASS matched CPU and GPU windows, counter bounds, early refusal, mid-test rollback and cleanup failure")

if rtc:
    for mode in ("rtc-missing", "rtc-wait"):
        report = run(mode)
        assert "complete=0 reset=0 ggtt=0 flip=0" in report
        assert ("stores=0 " if mode=="rtc-missing" else "restored=64 stores=2") in report
    print("PASS RTC prerequisite refusal and rollback after interrupted waits")

if "air71-bcs:" in log and not bcs:
    origin = trial["air71_bcs_result"]

    def reject_bcs(start, end):
        try:
            origin(start, end, 2)
        except ValueError:
            return
        raise AssertionError("accepted inconsistent BCS history")

    clean = origin(rows, rows, 2)
    assert clean["stable"] and not clean["enabled_mask"]
    for mode in ("timer-engine", "origin-first", "origin-last", "origin-fail", "origin-float"):
        report = run(mode)
        assert "stores=0 leases=1 wake_writes=3 complete=0" in report
        history = report.splitlines() * 2
        if mode in ("origin-fail", "origin-float"):
            reject_bcs(history, history)
            continue
        result = origin(history, history, 2)
        assert result["stable"] == (mode == "timer-engine")
        assert result["enabled_mask"] == (16 if mode == "timer-engine" else 0)
        assert [p["enabled"] for p in result["points"]] == [mode != "origin-last", mode != "origin-first"]
        reject_bcs(rows, history)
        damaged = report.replace("stores=0 leases=1", "stores=1 leases=1").splitlines() * 2
        reject_bcs(damaged, damaged)
    for old, new in (("air71-bcs: n=0", "air71-bcs: n=1"), ("smi_delta=0", "smi_delta=1"),
                     ("d=0,0,0,0,1,0,0,0", "d=0,0,0,4294967295,1,0,0,0"),
                     ("air71-bcs: n=1 us=", "air71-bcs: n=1 us=0 smi_delta=0 bad=")):
        assert old in log
        damaged = log.replace(old, new, 1).splitlines() * 2
        reject_bcs(damaged, damaged)
    print("PASS guarded BCS entry, stable enabled refusal, drift at either edge, missing reads and corrupt logs")

if bcs:
    def handback(start, end):
        return trial["air71_bcs_result"](start, end, 2, handoff=True)["transition"]

    def refuse(start, end):
        try:
            handback(start, end)
        except ValueError:
            return
        raise AssertionError("accepted inconsistent blitter transition")

    assert handback(rows, rows)["writes"] == 0
    for mode in ("pass", "ring-busy:1", "ring-float:2", "ring-read:1", "ring-reader-read:1",
                 "ring-smi", "ring-store-none", "ring-store-uncertain", "ring-census-drift:109",
                 "ring-reader-drift:28", "rtc-missing", "origin-first", "origin-last", "origin-fail",
                 "origin-float", "traffic-fault"):
        report = subprocess.check_output([sys.argv[1], mode, "0", "air-enabled"], text=True, timeout=20)
        history = report.splitlines() * 2
        if mode != "pass":
            assert "stores=0 " in report and "complete=0 reset=0 ggtt=0 flip=0" in report
            refuse(history, history)
            if mode in ("ring-census-drift:109", "ring-reader-drift:28", "ring-store-uncertain"):
                assert "returned=0 complete=0" in report and "restored=0 complete=0" in report
            else:
                assert "writes=0 epoch=" in report
            continue
        result = handback(history, history)
        assert result["writes"] == 1 and result["post"]["enabled"] == 0
        refuse(history, rows)
        for old, new in (("epoch=0,1", "epoch=0,0"), ("returned=1 complete=1", "returned=0 complete=1"),
                         ("61440,1,0,0,0", "61441,1,0,0,0"), ("air71-post-row:", "missing:"),
                         ("readers=2 samples=4", "readers=1 samples=4"), ("attempts=1 writes=1", "attempts=2 writes=1"),
                         ("smi_delta=0", "smi_delta=1"), ("air71-post-summary:", "intel-wake-census-summary:")):
            assert old in report
            bad = report.replace(old, new).splitlines() * 2
            refuse(bad, bad)
    print("PASS zero or one disable, fresh 92-word census, ownership, SMI, reader faults and containment")
