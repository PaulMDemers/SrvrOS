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
