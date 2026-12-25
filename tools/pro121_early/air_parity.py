"""Compare the Air boot guards with the Pro inventory using only host fixtures."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from bcm43602_inventory import require


def run(*args):
    return subprocess.check_output(args, cwd=ROOT, timeout=60, text=True)


def air_boot(binary, pages, queue):
    normal = run(binary, "pass", "0", queue)
    for row in ("intel-gt-downstream: writes=20 verified=20 sweeps=7 held=0 restored=1",
                "checks=12 writes=16 state=3 released=1", "firmware_excluded=0",
                "reset_attempts=2 reset_writes=2 reset_completed=2",
                "intel-native-scanout: stage=9 pa=0x424000",
                f"stores={pages*2} invalidations=2 forward=3 back=3",
                "live=0 writes=2 peers=20 dma_restored=1 smi_fault=0"):
        require(row in normal, f"{binary} {queue} missing {row}")

    # The adapter independently checks descending device indices and
    # the enabled translation state before each Command write.
    for mode, index, step in (("device-dma-write", 6, 57),
                              ("device-down-lost", 26-18, 59),
                              ("device-down-lost", 26-17, 59)):
        stopped = run(binary, mode, str(index), queue)
        require(f"progress-fixture step={step} " in stopped and "commands=1 pulses=0 arms=0" in stopped
                and "intel-native-return:" not in stopped and "intel-native-scanout: stage=9" not in stopped,
                f"{binary} {queue} unexpected admission {mode} {index}")
    print(f"PASS {binary.name} {queue} handback, activation/SSD/Wi-Fi failures stopped before reset")


def main():
    rows = run(sys.executable, "-IB", "tools/pro121_early/replay.py").splitlines()[1:]
    require(len(rows) == 26, "Unexpected Pro inventory")
    for index, name, command in ((17, "03:00.0", 2), (18, "04:00.0", 6)):
        fields = rows[index].split()
        require(fields[0] == name and [int(v, 0) for v in fields[-2:]] == [command]*2,
                f"Changed Pro command for {name}")
    print("PASS Pro archive Wi-Fi already fenced, AHCI master enabled")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "air-roots"
        flags = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-O2", "-Ikernel/include"]
        if os.getenv("SANITIZE") == "1":
            flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
        run(os.getenv("HOST_CC", "cc"), *flags, "tools/pro121_early/air_roots.c",
            "kernel/diagnostics/intel_peer_dma_tables.c", "-o", exe)
        print(run(exe), end="")
    for suffix, pages in (("air71-", 1184), ("", 1484)):
        binary = ROOT / f"build/tests/intel-gt-{suffix}scanout-adapter"
        for queue in ("disabled", "air-enabled"):
            air_boot(binary, pages, queue)


if __name__ == "__main__":
    main()
