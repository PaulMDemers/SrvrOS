"""Exercise the opt-in native peer root inside the reset fixture."""
import re
import subprocess
import sys


def run(mode, n):
    p = subprocess.run([sys.argv[1], mode, str(n)], text=True, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, timeout=30)
    if p.returncode:
        raise AssertionError((mode, n, p.stdout[-800:]))
    if mode != "pass":
        assert "released=1 bar_retired=" not in p.stdout, (mode, n)
        assert "submitted=1" not in p.stdout, (mode, n)
    return p.stdout


log = run("pass", 0)
assert "checks=10 writes=16 state=3 released=1 bar_retired=0 l3_writeback=0 submitted=0" in log
assert "ggtt_stores=0 submitted=0 authority=none" in log
reads = int(re.search(r"seed-dma reads=(\d+) writes=16 checks=10", log)[1])
assert reads >= 390
cases = {"alloc": 1, "tree": 10, "image": 10, "write": 16, "read": reads, "irq": 17, "fault": 17}
for name, count in cases.items():
    for index in range(1, count + 1):
        run("device-dma-" + name, index)
print(f"PASS GT reset peer isolation and restoration, {sum(cases.values())} injected failures")
