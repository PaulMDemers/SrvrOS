import unittest
from unittest.mock import patch, call
import pro121_cycle as cycle

MENU = "menuentry 'SrvrOS' --id srvros-current { }"
CFG = 'set default="${next_entry}"\nset next_entry=\nsave_env next_entry\n' + MENU
ARM = "next_entry=srvros-current"


@patch("pro121_cycle.os.sync")
@patch("pro121_cycle.subprocess")
class Launch(unittest.TestCase):
    def test_success(self, sp, sync):
        sp.check_output.side_effect = ["next_entry=", ARM]
        cycle.arm_and_reboot(CFG, MENU)
        self.assertEqual(sp.run.call_args_list, [
            call(["grub-reboot", cycle.TARGET], check=True),
            call(["systemctl", "reboot"], check=True)])

    def test_refuse(self, sp, sync):
        sp.check_output.return_value = "next_entry=other"
        for config in [CFG, CFG + MENU, CFG.replace("save_env", "echo")]:
            with self.assertRaises(RuntimeError):
                cycle.arm_and_reboot(config, MENU)
        sp.run.assert_not_called()

    def test_reboot_failure(self, sp, sync):
        sp.check_output.side_effect = ["", ARM, ARM, ""]
        sp.run.side_effect = [None, OSError(), None]
        with self.assertRaises(OSError):
            cycle.arm_and_reboot(CFG, MENU)
        sp.run.assert_called_with(cycle.ENV + ["unset", "next_entry"], check=True)

    def test_readback_failure(self, sp, sync):
        sp.check_output.return_value = ""
        with self.assertRaises(RuntimeError):
            cycle.arm_and_reboot(CFG, MENU)
        sp.run.assert_called_once_with(["grub-reboot", cycle.TARGET], check=True)

    def test_poweroff(self, sp, sync):
        sp.check_output.side_effect = ["next_entry=", ARM]
        cycle.arm_and_poweroff(CFG, MENU)
        self.assertEqual(sp.run.call_args_list, [
            call(["grub-reboot", cycle.TARGET], check=True),
            call(["systemctl", "poweroff"], check=True)])
        sync.assert_called_once_with()

    def test_poweroff_failure(self, sp, sync):
        sp.check_output.side_effect = ["", ARM, ARM, ""]
        sp.run.side_effect = [None, OSError(), None]
        with self.assertRaises(OSError):
            cycle.arm_and_poweroff(CFG, MENU)
        sp.run.assert_called_with(cycle.ENV + ["unset", "next_entry"], check=True)

    def test_poweroff_pending(self, sp, sync):
        sp.check_output.return_value = "next_entry=other"
        with self.assertRaises(RuntimeError):
            cycle.arm_and_poweroff(CFG, MENU)
        sp.run.assert_not_called()
