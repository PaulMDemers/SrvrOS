"""Run the post-EFI driver against the Air register model, including lost stores."""
import subprocess
import sys

from intel_gt_scanout import receipt
from intel_gt_flush import flush_summary


def run(name="pass", index=0, *args):
    result = subprocess.run([sys.argv[1], name, str(index), *args], timeout=30, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert result.returncode == 0, (name, index, result.stdout[-480:])
    return result.stdout


fixtures = {}
for fixture, geometry in (("disabled", "0,0"), ("air-enabled", "65990656,61441")):
    fixtures[fixture] = air = run("pass", 0, fixture)
    assert "intel-native-scanout: stage=9" in air and "forward=3 back=3 frames=24" in air
    for sample in (0, 1):
        assert f"intel-completion-context: v=2 s={sample} d=512,24704,10240,512,0,0" in air
        assert f"intel-completion-row: v=2 s={sample} e=4 d=0,0,{geometry},1,0,0,0" in air

log = run()
assert "digest=0xf71421456a483ba5 stores=2968 invalidations=2 forward=3 back=3 frames=24" in log
assert "intel-native-crc: original=0xaabb alternate=0xbbcc return=0xaabb" in log
assert "intel-native-scanout: stage=9" in log and "checks=12 writes=16 state=3 released=1" in log
assert "intel-bootstrap-summary: v=12 state=2 reason=0 complete=1" in log

release = "0123456789abcdef"
capture = (f"laptop-capture: boot options=srvros.desktop-release={release} "
           "srvros.workspace-volume=37d8c5d0 srvros.intel-ring=gt-bootstrap-scanout-v3\n"
           "laptop-capture: completed=yes\n")
session = log + capture
desktop = (session.replace("gt-bootstrap-scanout-v3", "gt-desktop-v1")
           + "intel-desktop-process: process_exited=1\n"
           + "intel-desktop: v=1 step=9 sessions=1 frames=5 retired=6 tiles=2800 stores=5936 "
           + "invalidations=2 front=2 bound=0 active=0 fault=0 released=1\n")
assert receipt(desktop, release, "37d8c5d0", 3, progress_updates=64, desktop=True)["alternate"] == 0xbbcc
moving = (desktop.replace("gt-desktop-v1", "gt-desktop-v2 srvros.trackpad=gestures")
          + "intel-desktop-input: ready=1 after=1 slot=7 motion_before=4 motion_after=91 errors=0 malformed=0\n"
          + "desktop-motion: cursor_frames=4 drag_frames=2\n")
assert receipt(moving, release, "37d8c5d0", 3, progress_updates=64, desktop=True, trackpad=True)["alternate"] == 0xbbcc
paced = (moving.replace("gt-desktop-v2", "gt-desktop-v3")
         + "intel-desktop-pace: fast=4 slow=2 acks=6 masks=2 polling=0 fallback=0 imr=0xffffffff ier=0x0 "
         + "gaps=4 gap_us=100000 one=3 two=0 wait_us=93000\n")
assert receipt(paced, release, "37d8c5d0", 3, progress_updates=64, desktop=True, trackpad=True, paced=True)
for old, new in (("fast=4", "fast=5"), ("acks=6", "acks=5"), ("masks=2", "masks=1"),
                 ("polling=0", "polling=1"), ("fallback=0", "fallback=2"), ("ier=0x0 ", "ier=0x10 "),
                 ("gaps=4", "gaps=2"), ("imr=0xffffffff", "imr=0"), ("gt-desktop-v3", "gt-desktop-v2")):
    try:
        receipt(paced.replace(old, new), release, "37d8c5d0", 3, progress_updates=64, desktop=True,
                trackpad=True, paced=True)
    except ValueError:
        continue
    raise AssertionError("Accepted inconsistent flip pacing evidence")
for old, new in (("srvros.trackpad=gestures", ""), ("gestures", "pointer"), ("ready=1 after=1", "ready=0 after=1"),
                 ("motion_after=91", "motion_after=4"), ("cursor_frames=4", "cursor_frames=0"),
                 ("drag_frames=2", "drag_frames=0"), ("drag_frames=2", "drag_frames=6")):
    try:
        receipt(moving.replace(old, new), release, "37d8c5d0", 3, progress_updates=64, desktop=True, trackpad=True)
    except ValueError:
        continue
    raise AssertionError("Accepted missing or inconsistent input evidence")
for bad in (session, desktop.replace("retired=6 tiles", "retired=5 tiles"),
            desktop.replace("stores=5936", "stores=2968"), desktop.replace("fault=0 released", "fault=1 released"),
            desktop.replace("frames=5 retired=6", "frames=2 retired=3"), desktop.replace("process_exited=1", "process_exited=0")):
    try:
        receipt(bad, release, "37d8c5d0", 3, progress_updates=64, desktop=True)
    except ValueError:
        continue
    raise AssertionError("Accepted invalid desktop session")
assert receipt(session.replace("updates=64", "updates=61"), release, "37d8c5d0", 3, progress_updates=61)["alternate"] == 0xbbcc
assert receipt(session.replace("updates=64", "updates=59"), release, "37d8c5d0", 3, progress_updates=59)["alternate"] == 0xbbcc
old = session.replace("step=99 updates=64", "step=90 updates=50")
assert receipt(old, release, "37d8c5d0", 3, progress_updates=50)["alternate"] == 0xbbcc
assert receipt(old.replace("updates=50", "updates=39"), release, "37d8c5d0", 3, peer_steps=True)["alternate"] == 0xbbcc
assert receipt(old.replace("updates=50", "updates=31"), release, "37d8c5d0", 3)["alternate"] == 0xbbcc
assert receipt(session.replace("scanout-v3", "scanout-v2"), release, "37d8c5d0", 2)["alternate"] == 0xbbcc
assert receipt(session.replace("scanout-v3", "scanout-v1"), release, "37d8c5d0")["alternate"] == 0xbbcc
for air in fixtures.values():
    assert receipt(air + capture, release, "37d8c5d0", 3, progress_updates=64)["alternate"] == 0xbbcc
assert receipt(session.replace("transport=acpi", "transport=uefi"), release, "37d8c5d0", 3, progress_updates=64)["alternate"] == 0xbbcc
bank_row = next(row for row in session.splitlines() if row.startswith("intel-present-banks:"))
for invalid in (0, 10001):
    try:
        receipt(session.replace(bank_row, bank_row.split(" us=")[0] + f" us={invalid}"),
                release, "37d8c5d0", 3, progress_updates=64)
    except ValueError:
        continue
    raise AssertionError(invalid)
for was, now in (("completed=yes", "completed=NO"), ("stores=2968", "stores=2967"),
                 ("0xbbcc", "0xaabb"), ("dma_restored=1", "dma_restored=0"),
                 ("measured=1", "measured=0"), ("stop=restored", "stop=crc-refused"),
                 ("step=99", "step=98"), ("updates=64", "updates=50"), ("updates=64", "updates=39"),
                 ("intel-present-banks:", "missing:"), ("pins=1 releases=1", "pins=2 releases=1"),
                 ("releases=1 rounds=2", "releases=0 rounds=2"), ("rounds=2 banks=8 us=", "rounds=1 banks=8 us="),
                 ("banks=8 us=", "banks=8 us=10001 extra="),
                 ("intel-present-writer:", "missing:"), ("pages=1484 banks=2", "pages=1483 banks=2"),
                 ("banks=2 traffic=2", "banks=1 traffic=2"), ("traffic=2 witness=1", "traffic=1 witness=1"),
                 ("witness=1 paired=0", "witness=7 paired=0"),
                 ("stable=1 blockers=0", "stable=0 blockers=0"), ("traffic=4", "traffic=3"),
                 ("traffic=4 pinned=4", "traffic=4 pinned=3"), ("traffic_maps=26", "traffic_maps=28"),
                 ("traffic_retired=26", "traffic_retired=25"), ("traffic_reads=100", "traffic_reads=99"),
                 ("verified=3312", "verified=3311"), ("disables=1", "disables=0"),
                 ("epoch=2 surface=", "epoch=1 surface="), ("scanout-v3", "scanout-v1"),
                 ("scanout-v3", "scanout-v3 srvros.intel-ring=gt-bootstrap-scanout-v1"),
                 ("desktop-release=" + release, "desktop-release=0000000000000000")):
    try:
        receipt(session.replace(was, now), release, "37d8c5d0", 3, progress_updates=64)
    except ValueError:
        continue
    raise AssertionError(was)

for mode in ("unchanged", "return"):
    refused = run("device-scanout-" + mode, 1)
    assert "intel-present: stop=crc-refused" in refused and "flip=2 measured=0" in refused
    assert "intel-native-return:" in refused and "dma_restored=1 smi_fault=0" in refused
    try:
        receipt(refused + capture, release, "37d8c5d0", 3, progress_updates=64)
    except ValueError:
        continue
    raise AssertionError(mode)

for fault, step, commands, pulses in (("command-ram-alias", 27, 0, 0), ("device-me", 35, 0, 0),
                                      ("write-none", 45, 1, 0), ("device-inventory", 51, 1, 0),
                                      ("device-map", 52, 1, 0), ("device-guard", 53, 1, 0),
                                      ("device-read", 53, 1, 0), ("device-write", 53, 1, 0),
                                      ("device-dma-alloc", 54, 1, 0), ("device-dma-high", 55, 1, 0),
                                      ("device-dma-tree", 56, 1, 0), ("device-dma-write", 57, 1, 0),
                                      ("device-down-pending", 58, 1, 0), ("device-down-lost", 59, 1, 0),
                                      ("device-memory", 72, 1, 2)):
    halted = run(fault, 1)
    assert f"progress-fixture step={step} " in halted, fault
    assert f"commands={commands} pulses={pulses} arms=0" in halted
    assert "intel-present:" not in halted and "intel-native-return:" not in halted

assert fixtures["air-enabled"].count("vga=0x80002900 fbc=0 fbc_status2=0 ddi=0x82200000 psr=0x100001 psr_status=0x4000000") == 2
for fault, index, step in (
        ("primary-drift", 1, 76), ("aux-read", 1, 77), ("primary-read", 5, 78),
        ("primary-read", 21, 79), ("primary-read", 57, 80), ("aux-read", 8, 81),
        ("primary-stereo", 1, 82), ("primary-backing", 1, 83), ("primary-efi", 1, 84),
        ("flush-window", 76, 85), ("flush-busy", 13, 85), ("aux-drift", 1, 86),
        ("aux-vga-active", 1, 86), ("aux-fbc-active", 1, 86), ("aux-fbc-segment", 1, 86),
        ("aux-psr-enable", 1, 86), ("aux-psr-state", 1, 86), ("aux-route", 1, 86)):
    halted = run(fault, index, "air-enabled")
    assert f"progress-fixture step={step} updates={step-40} commands=1 pulses=2 arms=0" in halted, (fault, index)
    assert "intel-present:" not in halted and "intel-native-return:" not in halted
    if fault == "aux-drift":
        assert "retired=8 live=0 stable=0 inactive=0" in halted

def traffic(log):
    row = next(line for line in log.splitlines() if line.startswith("intel-flush-summary:"))
    return flush_summary(row)


assert "traffic=4 pinned=4 traffic_reads=100 traffic_maps=26 traffic_retired=26" in log
assert traffic(log) == dict(v=10, samples=4, reads=100, pinned=4, maps=26, retired=26, live=0)
for old, new in (("pinned=4", "pinned=3"), ("reads=100", "reads=99"),
                 ("maps=26 retired=26", "maps=28 retired=28"), ("retired=26", "retired=25")):
    try:
        traffic(log.replace(old, new))
    except ValueError:
        continue
    raise AssertionError(old)

for mode, positions in (("flush-pin", range(1, 9)), ("flush-busy", range(13, 17)),
                        ("flush-read", range(85, 89)), ("flush-float", range(85, 89)),
                        ("flush-window", range(85, 89))):
    for pos in positions:
        halted = run(mode, pos, "air-enabled")
        assert "progress-fixture step=85 updates=45 commands=1 pulses=2 arms=0" in halted
        assert "intel-native-return:" not in halted and "intel-present:" not in halted
        counts = traffic(halted)
        assert counts["maps"] == counts["retired"] and not counts["live"]
        if mode == "flush-pin":
            assert counts["maps"] == 23 and counts["reads"] == 84 + (pos - 1) // 2

# Charge the actual framebuffer MMIO reads, separately from CPU audits.
# The former eight censuses exhausted the shared interval at 93C at 20 us/100 reads.
for cost in (20, 40):
    delayed = run("bank-census-cost", cost, "air-enabled")
    assert "bank-backing words=16272 fences=768 samples=8 inner=18" in delayed
    assert "step=99 updates=64" in delayed and "forward=3 back=3 frames=24" in delayed

for cost in (0, 2, 4, 8):
    delayed = run("bank-cost", cost, "air-enabled")
    assert "bank-fixture audits=2 " in delayed and "bank-part=3 writes=16" in delayed
    assert "step=99 updates=64" in delayed and "forward=3 back=3 frames=24" in delayed

for cost in (40, 60):
    delayed = run("peer-cost", cost, "air-enabled")
    assert "forward=3 back=3 frames=24" in delayed and "step=99 updates=64" in delayed
assert "peer-timeout step=53 peer=0 dma=0 state=0" in run("peer-expire", 1)

for mode in ("peer-late", "peer-smi"):
    for write in range(1, 8):
        assert f"peer-retained step=57 writes={write}" in run(mode, write)

for sample in (1, 3):
    torn = run("range-drift", sample)
    assert "intel-present: stop=mapping-refused" in torn and "passes=0 verified=0" in torn
    assert "progress-fixture step=10 updates=2 commands=0 pulses=0 arms=0" in torn

drift = run("range-drift", 9935)
assert "intel-progress: step=10 updates=2" in drift
assert "intel-present: stop=mapping-refused" in drift and "verified=3311 slot=67531" in drift
assert "expected=0x8c001001 actual=0x8c000001 reset=0 flip=0 measured=0" in drift
retained = run("range-unmap", 18)
assert "intel-present:" not in retained
for refused in (drift, retained):
    assert "intel-native-return:" not in refused and "intel-present: stop=restored" not in refused
    assert "intel-range-vector: v=1 sample=0 count=0 " in refused

# A failed writer preflight must leave the GPU requester disabled and
# retain both image reservations. Check the last painted code as well.
for fault, index, step in (
        ("queue-before", 1, 89), ("boot-page-read", 1, 90), ("boot-page-read", 19, 90),
        ("boot-surface-pte-tail", 2, 91), ("page-selector", 1, 92), ("page-peer-read", 1, 92),
        ("page-power", 1, 92), ("page-census-drift", 1, 92), ("page-census-fence", 384, 92),
        ("device-dma-tree", 9, 95), ("pipe-writer-admit", 1, 96),
        ("device-scanout-busy", 1, 97), ("device-scanout-busy", 2, 97),
        ("device-scanout-late", 1, 97), ("device-seed-desc", 2, 98),
        *(("device-scanout-lost", i, 97) for i in range(1, 7)),
        *(("device-scanout-reopen", i, 98) for i in range(1, 7))):
    halted = run(fault, index, "air-enabled")
    updates = step - 40 + (5 if step > 94 else 0)
    assert f"progress-fixture step={step} updates={updates} commands=1 pulses=2 arms=0" in halted, (fault, index, halted[-300:])
    assert "intel-native-return:" not in halted and "intel-present:" not in halted

# Inner sample 1 follows bank sweep one, 2-5 surround both packets,
# and 6 precedes the repeated PCI inventory. A bad wake must stop before
# the powered thread read. A failed closing check must block all stores.
for fault in ("page-power-ack", "page-power-request", "page-power-thread", "page-power-loss", "page-power-late"):
    for index, step, updates in ((1, 92, 52), (2, 93, 53), (3, 93, 53),
                                 (4, 93, 55), (5, 93, 55), (6, 94, 57)):
        halted = run(fault, index, "air-enabled")
        assert f"step={step} updates={updates} commands=1 pulses=2 arms=0" in halted, (fault, index, halted[-350:])
        words = index * 3 - (fault in ("page-power-request", "page-power-ack"))
        assert f"samples={index} inner={words}\n" in halted
        assert "scanout retained arms=0 stores=0" in halted and "intel-native-return:" not in halted

for fault, index, part in (
        ("page-message", 1, 1), ("page-message", 28, 3),
        ("page-engine-ack", 10, 3), ("page-reset-ack", 1, 1), ("page-pulse", 2, 3),
        ("device-pte", 1, 2), ("device-pte", 32, 2),
        *(("page-gap-loss", i, i) for i in range(1, 5)),
        *(("page-request-loss", i, 1 if i <= 14 else 3) for i in (1, 14, 15, 28)),
        *((fault, i, 2) for fault in ("page-vector-late", "page-vector-loss") for i in (1, 48, 96))):
    halted = run(fault, index, "air-enabled")
    assert f"progress-fixture step=93 updates={52+part} commands=1 pulses=2 arms=0" in halted, (fault, index, halted[-300:])
    assert f"traffic-part={part} " in halted and "bank-part=0 writes=8 " in halted
    if fault.startswith("page-vector-"):
        assert f"vector={index}\n" in halted
    assert "intel-native-return:" not in halted and "intel-present:" not in halted

for fault, index, part, writes in (
        ("page-peer-drift", 1, 1, 8), ("page-peer-read", 104, 1, 8),
        ("page-recheck-loss", 1, 1, 8), ("page-selector-drift", 1, 2, 8),
        ("page-power", 2, 2, 8), ("page-selector-release", 2, 3, 16),
        ("page-release-late", 1, 3, 16), ("page-census-drift", 16271, 3, 16),
        ("page-census-fence", 768, 3, 16)):
    halted = run(fault, index, "air-enabled")
    assert f"bank-part={part} writes={writes} " in halted, (fault, halted[-400:])
    assert f"progress-fixture step=94 updates={56+part} commands=1 pulses=2 arms=0" in halted
    assert "intel-native-return:" not in halted and "intel-present:" not in halted

cases = {
    "map": [(0, 0)] * 6,
    "partial": [(0, 500), (2, 1984)],
    "timeout": [(1, 1484), (2, 1484)],
    "foreign": [(0, 0)],
    "changed": [(0, 0)],
    "invalidate": [(0, 1484), (2, 2968)],
    "stride": [(0, 0), (1, 1484)],
    "post": [(1, 1484), (2, 1484)],
    "latch": [(1, 1484), (2, 1484)],
    "mutate": [(2, 1484)],
}
for mode, stops in cases.items():
    for number, (arms, stores) in enumerate(stops, 1):
        log = run("device-scanout-" + mode, number)
        step = {"map": 96, "foreign": 97}.get(mode, 99)
        assert f"progress-fixture step={step} " in log, (mode, number)
        if step < 99:
            assert "commands=1 pulses=2 arms=0" in log
        assert f"scanout retained arms={arms} stores={stores}" in log, (mode, number)
        assert "intel-native-scanout: stage=9" not in log and "released=1 bar_retired=" not in log
print("PASS Air peer isolation, scanout round trip, frame wrap and", sum(map(len, cases.values())), "display faults")
