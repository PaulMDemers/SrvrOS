"""Exercise the opt-in native peer root inside the reset fixture."""
import re
import subprocess
import sys


def run(mode, n):
    p = subprocess.run([sys.argv[1], mode, str(n)], text=True, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, timeout=30)
    if p.returncode:
        raise AssertionError((mode, n, p.stdout[-320:]))
    if mode != "pass":
        assert "released=1 bar_retired=" not in p.stdout, (mode, n)
        assert "submitted=1" not in p.stdout, (mode, n)
    return p.stdout


log = run("pass", 0)
assert "checks=12 writes=16 state=3 released=1 bar_retired=0 l3_writeback=0 submitted=0" in log
assert "ggtt_stores=0 submitted=0 authority=none" in log
reads = int(re.search(r"seed-dma reads=(\d+) writes=16 checks=12", log)[1])
assert reads >= 431
assert "inherited=0xaa first=0 second=0 writeback=0" in log
assert "firmware_checks=11" in log and "inventories=4" in log
first, last = map(int, re.search(r"peer_checks=3 vc_m_checks=14 before=(\d+) after=(\d+)", log).groups())
peer, graphics = map(int, re.search(r"peer_end=(\d+) graphics_begin=(\d+)", log).groups())
assert peer < first < last < graphics
reset_cases = {"me": 168, "fill-invalid": 24, "fill-new": 16, "reset-root": 3,
                    "reset-irq": 3, "reset-fault": 3, "reset-tes": 3,
                    "inventory": 208, "requester": 78, "firmware-smi": 11}
if "early-adapter" in sys.argv[1]:
    for mode in ("smi-cpu", "smi-count"):
        refused = run(mode, 1)
        assert "reset_attempts=0 reset_writes=0" in refused and "hit=1 complete=0" in refused
    assert "downstream reads=1140 writes=20 statuses=110" in log
    assert "verified=20 sweeps=7 held=0 restored=1 bar_retired=0" in log
    assert "intel-gt-fresh: pages=32 planned=24 checks=4 scrubbed=1 ggtt_stores=0 submitted=0" in log
    reset_cases.update({"fresh-page": 192, "fresh-plan": 72, "down-read": 1140, "down-write": 20, "down-lost": 20,
                        "down-pending": 110, "down-cycle": 110, "down-ido": 110,
                        "engine": 30})
for name, count in reset_cases.items():
    for index in range(1, count + 1):
        output = run("device-" + name, index)
        if name.startswith("reset-"):
            assert f"reset_attempts={min(index, 2)} reset_writes={index - 1}" in output
        assert "hit=1 complete=0" in output
cases = {"alloc": 1, "tree": 12, "image": 12, "write": 16, "read": reads, "irq": 17, "fault": 17}
for name, count in cases.items():
    for index in range(1, count + 1):
        run("device-dma-" + name, index)
print(f"PASS GT reset peer isolation and restoration, {sum(cases.values()) + sum(reset_cases.values())} injected failures")
