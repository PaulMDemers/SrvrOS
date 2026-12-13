"""Exercise the actual Air adapter with no ring, reset or GGTT operations."""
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
for mode in ("cache", "map", "recipe", "loader", "efi", "retire", "uncertain", "no-ack", "fw-after"):
    log = run("wake-" + mode)
    assert "complete=0 reset=0 ggtt=0 flip=0" in log
print("PASS wake, engine samples, restored audio and nine refusal paths")
