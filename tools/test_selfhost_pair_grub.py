"""No privileges or attached drives required. Never changes the host GRUB."""
import contextlib
import io
import json
from pathlib import Path
import subprocess
import unittest
from unittest.mock import patch

import selfhost_pair_grub as grub
import selfhost_pair_trial as trial

CONFIG = dict(base="ab"*32, esp_uuid="5352-5652", sectors=121145344,
              seed="seed", target="dest", cksum="123", recovery=dict(current="aa", previous="bb"))
GENERATED = """if [ "${next_entry}" ]; then
    set default="${next_entry}"
    set next_entry=
    save_env next_entry
else
    set default="0"
fi
menuentry 'Ubuntu' --id linux {
    echo Ubuntu
}
if [ -f ${config_directory}/custom.cfg ]; then
    source ${config_directory}/custom.cfg
fi
menuentry 'current' --id srvros-current {
    chainloader /EFI/srvros/aa/loader/BOOTX64.EFI
}
menuentry 'previous' --id srvros-previous {
    chainloader /EFI/srvros/bb/loader/BOOTX64.EFI
}
"""


class TestUsbGrub(unittest.TestCase):
    def test_entry(self):
        code = grub.menu(CONFIG)
        subprocess.run(["grub-script-check"], input=code, text=True, check=True)
        self.assertIn("--set=srvr_usb 5352-5652", code)
        self.assertLess(code.index("set root=$srvr_usb"), code.index("chainloader /EFI/BOOT/BOOTX64.EFI"))
        self.assertNotIn("srvros-current", code)
        self.assertNotIn("save_env", code)
        self.assertIn("SrvrOS USB trial", trial.card(CONFIG))
        self.assertIn("123 218103808", trial.card(CONFIG))
        self.assertIn("Hold Option", trial.card(CONFIG, True))
        for bad in (dict(base="x"), dict(esp_uuid="ABCD-1234\nboot")):
            with self.assertRaises(RuntimeError):
                grub.menu(CONFIG | bad)

    def test_return_checks(self):
        defaults = "GRUB_DEFAULT=0"
        grub.validate(CONFIG, defaults, GENERATED, {})
        for bad in ("source", "save_env", "srvros-previous", "/aa/", "Ubuntu"):
            with self.subTest(bad=bad), self.assertRaises(RuntimeError):
                grub.validate(CONFIG, defaults, GENERATED.replace(bad, "unavailable"), {})
        for pending in ("next_entry", "prev_saved_entry"):
            with self.assertRaises(RuntimeError):
                grub.validate(CONFIG, defaults, GENERATED, {pending: "another-test"})

    def test_duplicate_uuid(self):
        internal = dict(type="disk", tran="sata", children=[{"uuid": CONFIG["esp_uuid"]}])
        with patch.object(trial, "output", return_value=json.dumps({"blockdevices": [internal]*2})):
            with self.assertRaisesRegex(RuntimeError, "Duplicate"):
                trial.inventory(CONFIG)

    def test_pair_return_only(self):
        # The kernel may reverse Linux disk names across the reboot.
        def stick(name, serial):
            part = dict(name=name+"1", type="part", start=2048, size=206 << 20,
                        partuuid="esp", fstype="vfat", uuid=CONFIG["esp_uuid"])
            return dict(type="disk", tran="usb", serial=serial, name=name,
                        rm=True, ro=False, size=CONFIG["sectors"]*512, mountpoints=[],
                        children=[part], **{"log-sec": 512})

        config = dict(CONFIG, esp_partuuid="esp")
        seed, target = stick("sdc", "seed"), stick("sdb", "dest")

        def inventory(*disks):
            with (patch.object(trial, "output", return_value=json.dumps({"blockdevices": disks})),
                  patch.object(Path, "read_text", return_value="3")):
                return trial.inventory(config)

        self.assertEqual(trial.plan(config, inventory(target, seed)), "return")
        self.assertEqual(trial.plan(config, inventory(target)), "return")
        with self.assertRaisesRegex(RuntimeError, "Duplicate"):
            inventory(seed, target, dict(type="disk", tran="sata", uuid=config["esp_uuid"]))
        target.update(children=[], fstype=None, uuid=None)
        self.assertEqual(trial.plan(config, inventory(target, seed)), "start")
        with self.assertRaisesRegex(RuntimeError, "Duplicate"):
            inventory(seed, target, dict(type="disk", tran="sata", uuid=config["esp_uuid"]))

    def test_identification(self):
        path = Path("/sys/devices/usb2/2-2/2-2.3/2-2.3:1.0/host0/block/sdb")
        text = io.StringIO()
        with patch.object(Path, "resolve", return_value=path), contextlib.redirect_stdout(text):
            routes = trial.describe(CONFIG, {"dest": dict(name="sdb", layout="image")}, True)
        self.assertIn("Original stick is disconnected", text.getvalue())
        self.assertIn("Second stick on hub port 3", text.getvalue())
        self.assertIn("Keep dest on hub port 3", trial.card(CONFIG, routes=routes))

    def test_one_shot(self):
        for failure in ("none", "arm", "inventory", "reboot"):
            with self.subTest(failure=failure):
                self.exercise(failure)

    def exercise(self, failure):
        before = {"included": False}
        state = {"installed": False}
        actions = []

        def install(config):
            state["installed"] = True
            actions.append("installed")

        def sudo(command, *args):
            actions.append(command)
            if command == "grub-reboot":
                self.assertEqual(args, (grub.entry_id(CONFIG),))
                state["next_entry"] = args[0]
                if failure == "arm":
                    raise RuntimeError("arm")
            elif command == "grub-editenv":
                self.assertEqual(args, (grub.ENV, "unset", "next_entry"))
                del state["next_entry"]
            elif command == "unlink":
                self.assertEqual(args, (grub.CUSTOM,))
                state["installed"] = False
            else:
                self.fail(command)

        def ready():
            self.assertEqual(state["next_entry"], grub.entry_id(CONFIG))
            actions.append("record")
            if failure == "inventory":
                raise RuntimeError("inventory")

        def run(command, check):
            self.assertEqual(command, ["systemctl", "reboot"])
            self.assertTrue(check)
            actions.append("reboot")
            if failure == "reboot":
                raise RuntimeError("reboot")

        with (patch.object(grub, "check", return_value=before),
              patch.object(grub, "owned", side_effect=lambda c: state["installed"]),
              patch.object(grub, "read_env", return_value=state),
              patch.object(grub, "install", side_effect=install),
              patch.object(grub, "sudo", side_effect=sudo),
              patch.object(grub.subprocess, "run", side_effect=run)):
            if failure == "none":
                grub.reboot(CONFIG, before, ready)
                self.assertEqual(actions, ["installed", "grub-reboot", "record", "reboot"])
                state["next_entry"] = "other"
                grub.cleanup(CONFIG)
                self.assertEqual(state["next_entry"], "other")
            else:
                with self.assertRaisesRegex(RuntimeError, failure):
                    grub.reboot(CONFIG, before, ready)
                self.assertNotIn("next_entry", state)
                self.assertEqual(actions[-2:], ["grub-editenv", "unlink"])
            self.assertFalse(state["installed"])


if __name__ == "__main__":
    unittest.main()
