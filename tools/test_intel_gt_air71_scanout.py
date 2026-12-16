"""Air7,1 early reset and single round trip, with a modeled display."""
import re
import subprocess
import sys

from intel_gt_scanout import receipt
from intel_scanout_faults import check_faults


def run(mode, index, *args):
    return subprocess.check_output([sys.argv[1], mode, str(index), *args], text=True, timeout=30)


release = "0123456789abcdef"
volume = "6ada85bb"
capture = (f"laptop-capture: boot options=srvros.desktop-release={release} "
           f"srvros.workspace-volume={volume} srvros.intel-ring=gt-bootstrap-scanout-v3\n"
           "laptop-capture: completed=yes\n")
for state in ("air-enabled", "disabled"):
    log = run("pass", 0, state)
    assert "intel-bootstrap-summary: v=12 state=2 reason=0 complete=1" in log
    assert "image_end=4325376 pte_end=4849664" in log
    assert "verified=2712 slot=0 expected=0 actual=0 reset=2 flip=2 measured=1" in log
    assert "digest=0x838140d40161c1a5 stores=2368 invalidations=2 forward=3 back=3 frames=24" in log
    paint = re.search(r"bank-paint frames=8 words=(\d+) cells=(\d+)", log)
    assert paint and 0 < int(paint[1]) * 2 < int(paint[2])
    assert "bank-backing words=12672 fences=768 samples=8 inner=18" in log
    assert "memory-progress part=12 " in log
    assert "progress-fixture step=99 updates=64 commands=2 pulses=2 arms=2" in log
    assert "flip-label=J  Checking command slots" in log
    session = log + capture
    assert receipt(session, release, volume, 3, progress_updates=64, air71=True)["alternate"] == 0xbbcc
    for old, new in (("verified=2712", "verified=3312"), ("stores=2368", "stores=2968"),
                     ("pages=1184", "pages=1484"), ("dma_restored=1", "dma_restored=0"),
                     ("reset=2", "reset=1"), ("return=0xaabb", "return=0xbbcc"), ("", "")):
        try:
            receipt(session.replace(old, new), release, volume, 3, progress_updates=64, air71=bool(old))
        except ValueError:
            continue
        raise AssertionError(old)

# Repeated rotation uses two 1056-tile images with separate 128-page tails.
desktop = (session.replace("gt-bootstrap-scanout-v3", "gt-desktop-v3 srvros.trackpad=gestures")
           + "intel-desktop-process: process_exited=1\n"
           + "intel-desktop: v=1 step=9 sessions=1 frames=5 retired=6 tiles=2112 stores=4736 "
           + "invalidations=2 front=2 bound=0 active=0 fault=0 released=1\n"
           + "intel-desktop-input: ready=1 after=1 slot=7 motion_before=4 motion_after=91 errors=0 malformed=0\n"
           + "desktop-motion: cursor_frames=4 drag_frames=2\n"
           + "intel-desktop-pace: fast=4 slow=2 acks=6 masks=2 polling=0 fallback=0 imr=0xffffffff ier=0x0 "
           + "gaps=4 gap_us=100000 one=3 two=0 wait_us=93000\n")
options = dict(progress_updates=64, air71=True, desktop=True, trackpad=True, paced=True)
assert receipt(desktop, release, volume, 3, **options)["alternate"] == 0xbbcc
for old, new in (("tiles=2112", "tiles=2111"), ("tiles=2112", "tiles=5281"),
                 ("stores=4736", "stores=5936"), ("drag_frames=2", "drag_frames=0"),
                 ("acks=6", "acks=5"), ("released=1", "released=0"), ("gt-desktop-v3", "gt-desktop-v2")):
    try:
        receipt(desktop.replace(old, new), release, volume, 3, **options)
    except ValueError:
        continue
    raise AssertionError(old)

for mode, label in (("stride", "C  Size 055502FF Off 00000000"),
                    ("underrun", "D  C0 M3 E0 I80000000")):
    halted = run("device-scanout-" + mode, 1)
    assert "flip-label=" + label in halted
    assert "scanout retained arms=0 stores=0" in halted

for sample in (1, 3, 8135):
    refused = run("range-drift", sample)
    assert "stop=mapping-refused" in refused and "commands=0 pulses=0 arms=0" in refused
    if sample == 8135:
        assert "verified=2711 slot=67231" in refused
for mode in ("unchanged", "return"):
    refused = run("device-scanout-" + mode, 1)
    assert re.search(r"flip-label=D  C0 M3 E0 I00000000 [0-9]{4}ms", refused)
    assert "stop=crc-refused" in refused and "dma_restored=1" in refused
for mode, label in (("pipe-writer-drift", "E  Closing display writer"),
                    ("queue-after", "F  Checking queues")):
    halted = run(mode, 1)
    assert "flip-label=" + label in halted and "arms=2" in halted
    assert "intel-native-return:" not in halted
for mode, index, phase in (("fresh-page", 161, "A"), ("down-lost", 11, "B"),
                           ("dma-write", 10, "C"), ("dma-write", 16, "C")):
    halted = run("device-" + mode, index)
    assert re.search(rf"flip-label=I  DMA {phase} [0-9]{{5}}us", halted)
    assert "intel-native-return:" not in halted
for index in (3, 13):
    halted = run("device-down-pending", index)
    assert "intel-native-return:" not in halted and "arms=0" in halted
# A different locked map, a changed low word or either unstable high
# sample must stop before PCI command changes, reset and display writes.
for mode, index in [("device-me-air72", 1)] + [("device-me", i) for i in range(1, 13)]:
    halted = run(mode, index)
    assert "progress-fixture step=35 " in halted and "commands=0 pulses=0 arms=0" in halted
    assert "intel-native-return:" not in halted
for mode, index, part in (("memory-map", 1, 1), ("device-memory", 1, 2), ("device-memory", 2, 2),
                          ("memory-read", 1, 3), ("memory-write-unknown", 1, 3),
                          ("memory-write-unknown", 2, 4), ("memory-unmap", 1, 7)):
    halted = run(mode, index)
    assert f"memory-progress part={part} suffix={chr(64+part)}" in halted, mode
    assert "progress-fixture step=72 " in halted and "commands=1 pulses=2 arms=0" in halted
# Last sampled register, attempted command, first poll and final readback.
for mode, index, label in (("memory-read", 1, "VT-d P"),
                           ("memory-read", 15, "R0014 02C 08000000"),
                           ("memory-read", 20, "R0019 50C 02000000"),
                           ("memory-write-unknown", 1, "W0025 50C 90030000"),
                           ("memory-read", 26, "W0025 50C 90030000"),
                           ("memory-read", 31, "R0030 50C 12030000"),
                           ("memory-float", 50, "R0050 50C FFFFFFFF")):
    halted = run(mode, index)
    assert "drain-label=" + label in halted, (mode, index, halted.split("drain-label=")[-1][:60])
    assert "commands=1 pulses=2 arms=0" in halted and "intel-native-return:" not in halted
for fault, index in (("page-selector-release", 2), ("page-release-late", 1),
                     ("page-census-drift", 12671), ("page-census-fence", 768)):
    halted = run(fault, index)
    if fault.startswith("page-census"):
        assert "bank-paint frames=8 " in halted and re.search(r"release-label=D  Audit first \d{5}us", halted)
    else:
        assert "bank-paint frames=7 " in halted and "release-label=C  GPU check - release" in halted
    assert "bank-part=3 writes=16" in halted
    assert "progress-fixture step=94 updates=59 commands=1 pulses=2 arms=0" in halted
    assert "intel-native-return:" not in halted
check_faults(run, 1184)
