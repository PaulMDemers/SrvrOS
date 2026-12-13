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
