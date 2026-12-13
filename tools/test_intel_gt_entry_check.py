"""Run the Air pre-reset diagnostic, including both ends of each GGTT span."""
import subprocess
import sys


def run(mode="pass", n=0, disabled=True):
    command = [sys.argv[1], mode, str(n)] + (["disabled"] if disabled else [])
    p = subprocess.run(command, capture_output=True, text=True, timeout=20)
    assert p.returncode == 0, (command, p.stderr[-500:])
    assert "ring_writes=0 reset=0 ggtt=0 flip=0" in p.stdout
    assert "intel-bootstrap-reset:" not in p.stdout and "intel-native-scanout:" not in p.stdout
    return p.stdout


log = run()
assert "stage=4 ring=2 reason=0 readers=2 post_reads=92 pci=1 display=2" in log
assert "maps=18 retired=18 reads=9936 passes=2 verified=3312 returned=1 complete=1" in log
assert "restored=1 complete=1" in log
assert "stage=1 ring=0" in run(disabled=False)
slots = [*range(1356, 1484), 8704, 12290, 12291, 12292, *range(11744, 11751),
         16385, *range(65536, 65568), *range(66048, 67532)]
for phase in (0, 1):
    for i in (0, 127, 128, 129, 130, 131, 132, 138, 139, 140, 171, 172, 683, 684, 1195, 1196, 1655):
        log = run("range-drift", 3 * (phase * len(slots) + i) + 2)
        assert f"intel-entry-mismatch: slot={slots[i]} " in log
        assert f"passes={phase} verified={phase * len(slots) + i} returned=1 complete=0" in log
for fault, index in (("display-change", 1), ("display-change", 78),
                     ("range-map", 18), ("range-read", 9936), ("range-high", 1), ("range-alias", 5)):
    assert "returned=1 complete=0" in run(fault, index)
for fault, index in (("range-map-retained", 2), ("range-unmap", 18), ("range-clock", 1), ("walk", 1)):
    assert "returned=0 complete=0" in run(fault, index)
print("PASS disabled entry, enabled refusal, both GGTT passes, clean and retained failures")
