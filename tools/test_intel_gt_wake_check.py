"""Exercise the actual Air adapter with no ring, reset or GGTT operations."""
from pathlib import Path
import runpy
import subprocess
import sys


def run(mode):
    p = subprocess.run([sys.argv[1], mode, "0"], capture_output=True, text=True, timeout=20)
    assert p.returncode == 0, (mode, p.stderr[-500:])
    assert "intel-bootstrap-reset:" not in p.stdout and "intel-native-scanout:" not in p.stdout
    return p.stdout


log = run("pass")
assert "writes=3 state=3 reason=0 restored=1 complete=1 reset=0 ggtt=0 flip=0" in log
assert log.count("intel-wake-census-row:") == 10
assert "groups=10 samples=2 contexts=2 reads=92 reason=0 stable=1" in log
validate = runpy.run_path(str(Path(__file__).with_name("trial")))["air71_wake_result"]
reports = log.splitlines() * 2
assert validate(reports, reports, 2)["reads"] == 92
idle = runpy.run_path(str(Path(__file__).with_name("trial")))["air71_idle_result"]
traffic = runpy.run_path(str(Path(__file__).with_name("trial")))["air71_traffic_result"]
result = traffic(reports, reports, 2)
a, b = result["samples"]
assert result["policy_stable"] and not result["global_drain_proven"]
assert a["dual_slice"] and a["max_idle"]["vcs1"] == 64 and a["max_idle"]["vecs"] == 10
assert a["outstanding_reads"]["vcs0_reference"] == 3 and not any(b["outstanding_reads"].values())
assert a["allowed"] == 0x5f and a["gam_idle"] and not a["gam_clear"] and not a["gamt_clear"]
busy = log.replace("4294967270,4294967295", "0,15").replace("eco=1", "eco=0").splitlines()
sample = traffic(busy, busy, 1)["samples"][0]
assert sample["gam_clear"] == 0xffffffe6 and sample["gamt_clear"] == 0xfffffff0 and not sample["gam_idle"]
fault = run("traffic-fault")
assert "phase=1 valid=0 count=17" in fault and "restored=1" in fault
for bad in (fault, log.replace("phase=1", "phase=0"), log.replace("count=18", "count=15"),
            log.replace("boot=67108864", "boot=4294967295"), log.replace("4294967295", "4294967296"),
            log.replace("air71-traffic:", "missing:"), log.replace("timers=0,", "timers=,")):
    altered = bad.splitlines() * 2
    for initial in (reports, altered):
        try:
            traffic(initial, altered, 2)
        except ValueError:
            continue
        raise AssertionError("accepted damaged GT traffic report")
policy = idle(reports, reports, 2)
assert policy["requester_bits"] == [0, 0, 1, 0] and policy["threshold_ns"] == 800000
assert all(policy[k] for k in ("hardware_control", "timeout_mode", "rc6_enabled", "target_rc6"))
disabled = log.replace("ctl=2416181248", "ctl=0").splitlines()
assert not idle(disabled, disabled, 1)["rc6_enabled"]
for before, after in (("held=1", "held=0"), ("post=65536", "post=65538"), ("thread=0", "thread=1"),
                      ("ack1=0", "ack1=1"), ("threshold=625", "threshold=4294967295"),
                      ("active=1", "active=x"), ("air71-idle:", "missing:")):
    altered = log.replace(before, after).splitlines() * 2
    for initial in (reports, altered):
        try:
            idle(initial, altered, 2)
        except ValueError:
            continue
        raise AssertionError("accepted damaged idle report")
for bad in (log.replace("restored=1", "restored=0"), log.replace("writes=3 ", "writes=2 "),
            log.replace("s=1 e=0", "s=1 e=1"), log.replace("reads=92", "reads=91")):
    altered = bad.splitlines() * 2
    for initial in (reports, altered):
        try:
            validate(initial, altered, 2)
        except ValueError:
            continue
        raise AssertionError("accepted damaged wake report")
for mode in ("cache", "map", "recipe", "loader", "efi", "retire", "uncertain", "no-ack", "fw-after"):
    log = run("wake-" + mode)
    assert "complete=0 reset=0 ggtt=0 flip=0" in log
print("PASS wake, engine samples, restored audio and nine refusal paths")
