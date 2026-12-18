"""Run the Air pre-reset diagnostic, including both ends of each GGTT span."""
from pathlib import Path
import runpy
import subprocess
import sys


ring_check = sys.argv[2:] == ["--ring-check"]


def run(mode="pass", n=0, disabled=True, writes=0):
    command = [sys.argv[1], mode, str(n)] + ["disabled" if disabled else "air-enabled"]
    p = subprocess.run(command, capture_output=True, text=True, timeout=20)
    assert p.returncode == 0, (command, p.stderr[-500:])
    assert f"ring_writes={writes} reset=0 ggtt=0 flip=0" in p.stdout
    assert "intel-bootstrap-reset:" not in p.stdout and "intel-native-scanout:" not in p.stdout
    return p.stdout


log = run()
assert "stage=4 ring=2 reason=0 readers=2 post_reads=92 pci=1 display=2" in log
assert "maps=18 retired=18 reads=9936 passes=2 verified=3312 returned=1 complete=1" in log
assert "restored=1 complete=1" in log
if ring_check:
    subprocess.run([sys.argv[1], "panel71"], check=True, timeout=20)
    assert "attempts=0 writes=0 epochs=0,0 start=0 ctl=0 after_start=0 after_ctl=0 returned=1 complete=1" in log
    enabled = run(disabled=False, writes=1)
    assert "stage=4 ring=1 reason=0 readers=2 post_reads=92 pci=1 display=2" in enabled
    assert "maps=18 retired=18 reads=9936 passes=2 verified=3312 returned=1 complete=1" in enabled
    assert "attempts=1 writes=1 epochs=0,1 start=0x3eef000 ctl=0xf001 after_start=0x3eef000 after_ctl=0xf000 returned=1 complete=1" in enabled
    for text, start, control in ((log, 0, 0), (enabled, 65990656, 61441)):
        for prefix, ctl in (("intel-wake-census", control), ("intel-ring-census", control & ~1)):
            for sample in (0, 1):
                assert f"{prefix}-context: v=2 s={sample} d=512,24704,10240,512,0,0" in text
                for e in range(5):
                    pair = f"{start},{ctl}" if e == 4 else "0,0"
                    assert f"{prefix}-row: v=2 s={sample} e={e} d=0,0,{pair},1,0,0,0" in text
    trial = runpy.run_path(str(Path(__file__).with_name("trial")))
    for text, writes in ((log, 0), (enabled, 1)):
        reports = text.splitlines() * 2
        source = trial["air71_wake_result"](reports, reports, 2, full=True)
        validate = trial["air71_ring_result"]
        assert validate(reports, reports, 2, source)["writes"] == writes
        for old, new in (("verified=3312", "verified=3311"), ("reset=0", "reset=1"),
                         ("epochs=0,", "epochs=1,"), ("s=1 e=4", "s=1 e=3"),
                         ("after_ctl=", "after_ctl=0x1234")):
            altered = text.replace(old, new).splitlines() * 2
            for first in (reports, altered):
                try:
                    validate(first, altered, 2, source)
                except ValueError:
                    continue
                raise AssertionError("accepted altered ring report: " + old)
    for mode in ("ring-zero", "ring-busy:1", "ring-store-none", "ring-smi"):
        refused = run(mode, disabled=False)
        assert "stage=1" in refused and "restored=1 complete=1" in refused
    for mode in ("ring-store-uncertain", "ring-drift:4", "ring-census-read:93", "ring-census-drift:93"):
        refused = run(mode, disabled=False, writes=int(mode != "ring-store-uncertain"))
        assert "stage=1" in refused and "restored=0 complete=0" in refused
    assert "verified=3311 returned=1 complete=0" in run("range-drift", 9935, False, 1)
    assert "returned=0 complete=0" in run("range-unmap", 18, False, 1)
else:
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
print("PASS", "both Air ring states" if ring_check else "disabled entry and enabled refusal",
      "with both GGTT passes, clean and retained failures")
