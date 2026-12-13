"""Run the post-EFI driver against the Air register model, including lost stores."""
import subprocess
import sys

from intel_gt_scanout import receipt


def run(name="pass", index=0, *args):
    result = subprocess.run([sys.argv[1], name, str(index), *args], timeout=30, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert result.returncode == 0, (name, index, result.stdout[-480:])
    return result.stdout


for fixture, geometry in (("disabled", "0,0"), ("air-enabled", "65990656,61441")):
    air = run("pass", 0, fixture)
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
session = log + (f"laptop-capture: boot options=srvros.desktop-release={release} "
                 "srvros.workspace-volume=37d8c5d0 srvros.intel-ring=gt-bootstrap-scanout-v1\n"
                 "laptop-capture: completed=yes\n")
assert receipt(session, release, "37d8c5d0")["alternate"] == 0xbbcc
for was, now in (("completed=yes", "completed=NO"), ("stores=2968", "stores=2967"),
                 ("0xbbcc", "0xaabb"), ("dma_restored=1", "dma_restored=0"),
                 ("desktop-release=" + release, "desktop-release=0000000000000000")):
    try:
        receipt(session.replace(was, now), release, "37d8c5d0")
    except ValueError:
        continue
    raise AssertionError(was)

cases = {
    "map": [(0, 0)] * 6,
    "partial": [(0, 500), (2, 1984)],
    "timeout": [(1, 1484), (2, 1484)],
    "foreign": [(0, 0)],
    "invalidate": [(0, 1484), (2, 2968)],
    "stride": [(0, 0), (1, 1484)],
    "post": [(1, 1484), (2, 1484)],
    "latch": [(1, 1484), (2, 1484)],
    "unchanged": [(2, 2968)],
    "return": [(2, 2968)],
    "mutate": [(2, 1484)],
}
for mode, stops in cases.items():
    for number, (arms, stores) in enumerate(stops, 1):
        log = run("device-scanout-" + mode, number)
        assert f"scanout retained arms={arms} stores={stores}" in log, (mode, number)
        assert "intel-native-scanout: stage=9" not in log and "released=1 bar_retired=" not in log
print("PASS Air scanout round trip, frame wrap and", sum(map(len, cases.values())), "faults")
