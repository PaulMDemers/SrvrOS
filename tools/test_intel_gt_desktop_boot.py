"""Check the generated Air desktop command line against the actual kernel parser."""
import subprocess
import sys

import hardware_boot as boot

recipe = boot.limine_config("0123456789abcdef", boot.AIR_DESKTOP_PACED + "laptop-probe-37d8c5d0-auto-return")
args = recipe.split("cmdline: ", 1)[1].splitlines()[0]
token = "srvros.trackpad=gestures"
assert args.split().count(token) == 1
for replacement in (token, "", "srvros.trackpad=pointer", "srvros.trackpad=capture",
                    token + " " + token, token + " srvros.trackpad=pointer"):
    result = subprocess.run([sys.argv[1], "gt-bootstrap", args.replace(token, replacement)])
    assert result.returncode == (0 if replacement == token else 1), replacement
assert "gt-desktop-v3" in args
for old in ("gt-desktop-v1", "gt-desktop-v2"):
    assert subprocess.run([sys.argv[1], "gt-bootstrap", args.replace("gt-desktop-v3", old)]).returncode == 1
print("PASS desktop boot requires exactly one Apple gesture option")

for version in (22, 53, 54, 55):
    cfg = boot.limine_config("0123456789abcdef", boot.AIR_HOME + f"v{version}-desktop-37d8c5d0")
    home = cfg.split("cmdline: ", 1)[1].splitlines()[0]
    assert subprocess.run([sys.argv[1], "gt-bootstrap", home]).returncode == 1
    for line in (home, args, home.replace("session", "trial"), home.replace("37d8c5d0", "37d8c5"),
                 home.replace(token, ""), home+" "+token, home+" srvros.capture=intel-display",
                 home+" srvros.audio=hda", home.replace("desktop-release=", "desktop-release=X")):
        assert subprocess.run([sys.argv[2], "gt-bootstrap", line]).returncode == (0 if line == home else 1)
        assert subprocess.run([sys.argv[2], "ordinary-home", line]).returncode == (0 if line == home else 1)
print("PASS ordinary Home and diagnostic boot options are mutually exclusive")

cfg = boot.limine_config("0123456789abcdef", boot.AIR_EDIMAX + "v22-desktop-37d8c5d0")
home = cfg.split("cmdline: ", 1)[1].splitlines()[0]
network = "srvros.usb-network=edimax5"
assert network in home and "ecm" not in home
for adapter in ("edimax5", "edimax5-auto", "edimax5-replug", "edimax5-surprise"):
    line = home.replace("edimax5", adapter)
    assert subprocess.run([sys.argv[2], "gt-bootstrap", line]).returncode == 0
    assert subprocess.run([sys.argv[2], "ordinary-home", line]).returncode == 1
for line in (home, home.replace(token, ""), home + " " + network, home + " srvros.battery=on",
             home + " srvros.usb-network=ecm", home.replace("session", "trial"),
             home + " srvros.capture=wifi-firmware", home.replace("srvros.audio=hda", "")):
    assert subprocess.run([sys.argv[2], "gt-bootstrap", line]).returncode == (0 if line == home else 1)
    assert subprocess.run([sys.argv[1], "gt-bootstrap", line]).returncode == 1
print("PASS Edimax Home requires the full desktop and one network owner")

auto_cfg = boot.limine_config("0123456789abcdef", boot.AIR_EDIMAX_AUTO + "v22-desktop-37d8c5d0")
auto = auto_cfg.split("cmdline: ", 1)[1].splitlines()[0]
assert auto == home.replace(network, network + "-auto")
for line in (auto, auto+" "+network, auto+" "+network+"-auto", auto+"x", auto+" srvros.battery=on"):
    assert subprocess.run([sys.argv[2], "gt-bootstrap", line]).returncode == (0 if line == auto else 1)
    assert subprocess.run([sys.argv[1], "gt-bootstrap", line]).returncode == 1

replug_cfg = boot.limine_config("0123456789abcdef", boot.AIR_EDIMAX_REPLUG + "v22-desktop-37d8c5d0")
replug = replug_cfg.split("cmdline: ", 1)[1].splitlines()[0]
assert replug == home.replace(network, network + "-replug")
for line in (replug, replug+" "+network, replug+" "+network+"-auto", replug+"x", replug+" srvros.battery=on"):
    assert subprocess.run([sys.argv[2], "gt-bootstrap", line]).returncode == (0 if line == replug else 1)
    assert subprocess.run([sys.argv[1], "gt-bootstrap", line]).returncode == 1
print("PASS Edimax HTTP replug restricted to a single Air network owner")

surprise_cfg = boot.limine_config("0123456789abcdef", boot.AIR_EDIMAX_SURPRISE + "v22-desktop-37d8c5d0")
surprise = surprise_cfg.split("cmdline: ", 1)[1].splitlines()[0]
assert surprise == home.replace(network, network + "-surprise")
for line in (surprise, surprise+" "+network, surprise+" "+network+"-auto", surprise+"x", surprise+" srvros.battery=on"):
    assert subprocess.run([sys.argv[2], "gt-bootstrap", line]).returncode == (0 if line == surprise else 1)
    assert subprocess.run([sys.argv[1], "gt-bootstrap", line]).returncode == 1
print("PASS Edimax live removal restricted to a single Air network owner")
