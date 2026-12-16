"""Exercise both parsers with the same Air7,1 command and modeled panel."""
from pathlib import Path
import subprocess
import sys

import hardware_boot as boot


def check(binary, mode, command, accepted):
    result = subprocess.run([binary, mode, command], timeout=10)
    assert result.returncode == (0 if accepted else 1), (binary, command, result.returncode)


desktop, shared, parser = sys.argv[1:4]
release = sys.argv[4] if len(sys.argv) == 5 else "0123456789abcdef"
suffix = "laptop-probe-6ada85bb-auto-return"
config = boot.limine_config(release, boot.AIR_DESKTOP_PACED + suffix)
if len(sys.argv) == 5:
    stage = boot.STAGE / release
    boot.verify(stage, release)
    for name in ("limine.conf", "loader/limine.conf"):
        assert (stage / name).read_text() == config
    image = (stage / "srvros.elf").read_bytes()
    assert b"gt-desktop-v3 srvros.trackpad=gestures" in image
    assert b"gt-bootstrap-scanout-v3" not in image
line = config.split("cmdline: ")[1].splitlines()[0]
single = boot.limine_config(release, boot.AIR_PROGRESS + suffix).split("cmdline: ")[1].splitlines()[0]
check(shared, "air71-scanout", single, True)
check(shared, "air71-scanout", line, False)
check(desktop, "air71-scanout", line, True)
check(parser, "gt-bootstrap", line, True)
for bad in (single, line.replace("gt-desktop-v3", "gt-desktop-v2"),
            line.replace(" srvros.trackpad=gestures", ""), line.replace("gestures", "pointer"),
            line + " srvros.trackpad=gestures", line + " srvros.intel-park=rc6-drain-v1"):
    check(desktop, "air71-scanout", bad, False)
    check(parser, "gt-bootstrap", bad, False)
print("PASS Air7,1 desktop command, display identity, profile isolation and malformed options")
