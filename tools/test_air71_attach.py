"""Only the selected private command is admitted by the private Air7,1 kernel."""
import subprocess
import sys

import hardware_boot as boot


def check(line, accepted):
    for mode in ("gt-bootstrap", "home-idle"):
        status = subprocess.run([sys.argv[1], mode, line], timeout=5).returncode
        assert status == (0 if accepted and mode == "gt-bootstrap" else 1), (mode, line, status)


expected = sys.argv[2] if len(sys.argv)>2 else "attach"
prefix = {"attach": boot.AIR71_ATTACH, "prepare": boot.AIR71_PREPARE, "receive": boot.AIR71_RECEIVE, "sustain": boot.AIR71_SUSTAIN, "discover": boot.AIR71_DISCOVER, "tx-hold": boot.AIR71_HOLD, "probe-once": boot.AIR71_PROBE, "associate": boot.AIR71_ASSOC, "wpa-proof": boot.AIR71_WPA, "dhcp": boot.AIR71_DHCP, "http": boot.AIR71_HTTP, "worker": boot.AIR71_WORKER, "endurance": boot.AIR71_ENDURANCE, "gateway": boot.AIR71_GATEWAY, "wifi": boot.AIR71_WIFI, "reconnect": boot.AIR71_RECONNECT, "connected": boot.AIR71_CONNECTED, "daily": boot.AIR71_DAILY, "saved":boot.AIR71_SAVED, "savedcheck":boot.AIR71_SAVEDCHECK}[expected]
command = boot.limine_config("a"*16, prefix+"v22-desktop-6ada85bb").split("cmdline: ")[1].splitlines()[0]
check(command, True)
for mode in (set(boot.AIR_BCM4360_MODES) | {"sustain", "discover", "dhcp", "http", "worker", "endurance", "gateway", "wifi", "reconnect", "connected", "daily", "saved", "savedcheck"}) - {expected}:
    check(command.replace("="+expected, "="+mode), False)
for extra in ("srvros.battery=on", "srvros.bcm4360="+expected, "srvros.usb-network=ecm", "srvros.smc=air71-range"):
    check(command+" "+extra, False)
if expected in ("wifi","reconnect","connected","daily","saved","savedcheck"):
    check(command.replace("6ada85bb", "37d8c5d0"), False)
    for smc in ("read-only", "air71-keys"):
        check(command.replace("air71-range", smc), False)
    for token in command.split():
        check(command.replace(token, ""), False)
    assert not subprocess.run([sys.argv[3], "air71-scanout", command], timeout=5).returncode
else:
    check(command.replace("srvros.smc=read-only", "srvros.smc=air71-range"), False)
check(command.replace("6ada85bb", "6ada85b"), False)
print("PASS Air7,1 isolated", expected, "recipe and later-mode refusals")
