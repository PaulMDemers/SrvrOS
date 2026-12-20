"""Only the attach-only command is admitted by the private Air7,1 kernel."""
import subprocess
import sys

import hardware_boot as boot


def check(line, accepted):
    for mode in ("gt-bootstrap", "home-idle"):
        status = subprocess.run([sys.argv[1], mode, line], timeout=5).returncode
        assert status == (0 if accepted and mode == "gt-bootstrap" else 1), (mode, line, status)


command = boot.limine_config("a"*16, boot.AIR71_ATTACH+"v22-desktop-6ada85bb").split("cmdline: ")[1].splitlines()[0]
check(command, True)
for mode in set(boot.AIR_BCM4360_MODES) - {"attach"}:
    check(command.replace("=attach", "="+mode), False)
for extra in ("srvros.battery=on", "srvros.bcm4360=attach", "srvros.usb-network=ecm", "srvros.smc=air71-range"):
    check(command+" "+extra, False)
check(command.replace("srvros.smc=read-only", "srvros.smc=air71-range"), False)
check(command.replace("6ada85bb", "6ada85b"), False)
print("PASS Air7,1 isolated attach recipe and later-mode refusals")
