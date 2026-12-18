"""Exercise the reversible timer adapter and strict native receipt parser."""
from pathlib import Path
import runpy
import subprocess
import sys

trial = runpy.run_path(str(Path(__file__).with_name("trial")))
combined = "--combined" in sys.argv
rtc = "--rtc" in sys.argv


def parse(start, final, copies):
    return trial["air71_vcs1_result"](start, final, copies, combined=combined, rtc=rtc)


def run(mode):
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
