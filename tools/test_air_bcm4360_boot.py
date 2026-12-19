"""The internal-radio boot token is valid only in the separate Air kernel."""
import subprocess
import sys

import hardware_boot as boot


def recipe(prefix):
    config = boot.limine_config("a"*16, prefix+"v22-desktop-37d8c5d0")
    return config.split("cmdline: ", 1)[1].splitlines()[0]


def check(program, args, accept):
    result = subprocess.run([program, "gt-bootstrap", args], timeout=5)
    assert result.returncode == (0 if accept else 1), (program, args, result)
    home_idle = accept and (args in (recipe(boot.AIR_HOME), recipe(boot.AIR_BCM4360_DESKTOP)) or
                            "srvros.bcm4360=discharge" in args.split())
    result = subprocess.run([program, "home-idle", args], timeout=5)
    assert result.returncode == (0 if home_idle else 1), (program, args, result)


trial, normal, park, idle, rc6 = sys.argv[1:]
park_recipe = boot.limine_config("a"*16, boot.AIR_BCM4360_PARK+"v22-desktop-0ef50236").split("cmdline: ", 1)[1].splitlines()[0]
idle_recipe = park_recipe.replace("=park", "=idle")
rc6_recipe = park_recipe.replace("=park", "=rc6")
discharge = park_recipe.replace("=park", "=discharge")
check(trial, discharge, True)
check(trial, discharge+" srvros.bcm4360=desktop", False)
for program in (normal, park, idle, rc6):
    check(program, discharge, False)
check(rc6, rc6_recipe, True)
for program in (normal, trial, park, idle):
    check(program, rc6_recipe, False)
for wrong in (idle_recipe, park_recipe, rc6_recipe+" srvros.bcm4360=rc6", rc6_recipe.replace("=rc6", "=desktop")):
    check(rc6, wrong, False)
check(idle, idle_recipe, True)
for program in (normal, trial, park):
    check(program, idle_recipe, False)
for wrong in (park_recipe, idle_recipe+" srvros.bcm4360=idle", idle_recipe.replace("=idle", "=desktop")):
    check(idle, wrong, False)
check(park, park_recipe, True)
check(park, park_recipe+" srvros.bcm4360=park", False)
check(park, park_recipe+" srvros.bcm4360=desktop", False)
check(park, park_recipe.replace("=park", "=power"), False)
check(trial, park_recipe, False)
check(normal, park_recipe, False)
attach = recipe(boot.AIR_BCM4360)
assert recipe(boot.AIR61_BCM4360) == attach
home = recipe(boot.AIR_HOME)
prepare = recipe(boot.AIR_BCM4360_PREPARE)
assert recipe(boot.AIR61_BCM4360_PREPARE) == prepare
receive = recipe(boot.AIR_BCM4360_RECEIVE)
assert recipe(boot.AIR61_BCM4360_RECEIVE) == receive
held = recipe(boot.AIR_BCM4360_HOLD)
assert recipe(boot.AIR61_BCM4360_HOLD) == held
probe = recipe(boot.AIR_BCM4360_PROBE)
assert recipe(boot.AIR61_BCM4360_PROBE) == probe
proof = recipe(boot.AIR_BCM4360_PROOF)
assert recipe(boot.AIR61_BCM4360_WPA) == proof
interactive = recipe(boot.AIR_BCM4360_HOME)
assert recipe(boot.AIR61_BCM4360_HOME) == interactive
assert interactive == proof.replace("srvros.bcm4360=wpa-proof", "srvros.bcm4360=home")
assert recipe(boot.AIR61_BCM4360_CHECK) == recipe(boot.AIR_BCM4360_CHECK)
for prefix in (boot.AIR_BCM4360_POWER, boot.AIR_BCM4360_DESKTOP, boot.AIR_BCM4360_CHECK):
    selected = recipe(prefix)
    check(normal, selected, False)
    check(trial, selected, True)
    check(trial, selected+" srvros.bcm4360=home", False)
    check(trial, selected+" srvros.usb-network=ecm", False)
check(normal, interactive, False)
check(trial, interactive, True)
check(trial, interactive+" srvros.bcm4360=wpa-proof", False)
check(trial, interactive+" srvros.usb-network=edimax5", False)
check(normal, proof, False)
check(trial, proof, True)
check(trial, proof+" srvros.bcm4360=associate", False)
check(trial, proof+" srvros.usb-network=ecm", False)
assoc = recipe(boot.AIR_BCM4360_ASSOC)
assert recipe(boot.AIR61_BCM4360_ASSOC) == assoc
check(normal, assoc, False)
check(trial, assoc, True)
check(trial, assoc+" srvros.bcm4360=probe-once", False)
check(trial, assoc+" srvros.usb-network=ecm", False)
check(normal, probe, False)
check(trial, probe, True)
check(trial, probe+" srvros.bcm4360=tx-hold", False)
check(trial, probe+" srvros.usb-network=ecm", False)
check(normal, held, False)
check(trial, held, True)
check(trial, held+" srvros.bcm4360=receive", False)
check(trial, held+" srvros.usb-network=ecm", False)
check(normal, receive, False)
check(trial, receive, True)
check(trial, receive+" srvros.bcm4360=prepare", False)
check(normal, prepare, False)
check(trial, prepare, True)
check(trial, prepare+" srvros.bcm4360=attach", False)
check(normal, home, True)
check(normal, attach, False)
check(trial, attach, True)
for invalid in (home, recipe(boot.AIR_EDIMAX), attach+" srvros.usb-network=ecm",
                attach+" srvros.battery=on", attach+" srvros.bcm4360=attach",
                attach.replace("bcm4360=attach", "bcm4360=start"),
                attach.replace("srvros.desktop=session", "")):
    check(trial, invalid, False)
print("PASS BCM4360 isolated recipe, ordinary Home and mixed-profile refusal")
