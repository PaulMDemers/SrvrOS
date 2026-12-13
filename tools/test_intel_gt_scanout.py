"""Run the post-EFI driver against the Air register model, including lost stores."""
import subprocess
import sys

from intel_gt_scanout import receipt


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
assert receipt(session.replace("scanout-v3", "scanout-v2"), release, "37d8c5d0", 2)["alternate"] == 0xbbcc
assert receipt(session.replace("scanout-v3", "scanout-v1"), release, "37d8c5d0")["alternate"] == 0xbbcc
for air in fixtures.values():
    assert receipt(air + capture, release, "37d8c5d0", 3)["alternate"] == 0xbbcc
assert receipt(session.replace("transport=acpi", "transport=uefi"), release, "37d8c5d0", 3)["alternate"] == 0xbbcc
for was, now in (("completed=yes", "completed=NO"), ("stores=2968", "stores=2967"),
                 ("0xbbcc", "0xaabb"), ("dma_restored=1", "dma_restored=0"),
                 ("measured=1", "measured=0"), ("stop=restored", "stop=crc-refused"),
                 ("step=90", "step=89"), ("updates=31", "updates=30"),
                 ("verified=3312", "verified=3311"), ("disables=1", "disables=0"),
                 ("epoch=2 surface=", "epoch=1 surface="), ("scanout-v3", "scanout-v1"),
                 ("scanout-v3", "scanout-v3 srvros.intel-ring=gt-bootstrap-scanout-v1"),
                 ("desktop-release=" + release, "desktop-release=0000000000000000")):
    try:
        receipt(session.replace(was, now), release, "37d8c5d0", 3)
    except ValueError:
        continue
    raise AssertionError(was)

for mode in ("unchanged", "return"):
    refused = run("device-scanout-" + mode, 1)
    assert "intel-present: stop=crc-refused" in refused and "flip=2 measured=0" in refused
    assert "intel-native-return:" in refused and "dma_restored=1 smi_fault=0" in refused
    try:
        receipt(refused + capture, release, "37d8c5d0", 3)
    except ValueError:
        continue
    raise AssertionError(mode)

for fault, step, commands, pulses in (("command-ram-alias", 27, 0, 0), ("device-me", 35, 0, 0),
                                      ("write-none", 45, 1, 0), ("device-dma-alloc", 51, 1, 0),
                                      ("device-memory", 72, 1, 2)):
    halted = run(fault, 1)
    assert f"progress-fixture step={step} " in halted, fault
    assert f"commands={commands} pulses={pulses} arms=0" in halted
    assert "intel-present:" not in halted and "intel-native-return:" not in halted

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

cases = {
    "map": [(0, 0)] * 6,
    "partial": [(0, 500), (2, 1984)],
    "timeout": [(1, 1484), (2, 1484)],
    "foreign": [(0, 0)],
    "invalidate": [(0, 1484), (2, 2968)],
    "stride": [(0, 0), (1, 1484)],
    "post": [(1, 1484), (2, 1484)],
    "latch": [(1, 1484), (2, 1484)],
    "mutate": [(2, 1484)],
}
for mode, stops in cases.items():
    for number, (arms, stores) in enumerate(stops, 1):
        log = run("device-scanout-" + mode, number)
        assert f"progress-fixture step={82 if mode == 'map' else 90} " in log, (mode, number)
        assert f"scanout retained arms={arms} stores={stores}" in log, (mode, number)
        assert "intel-native-scanout: stage=9" not in log and "released=1 bar_retired=" not in log
print("PASS Air scanout round trip, frame wrap and", sum(map(len, cases.values())), "faults")
