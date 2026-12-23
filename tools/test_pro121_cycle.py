import unittest
from unittest.mock import patch, call
import pro121_cycle as cycle

MENU = "menuentry 'SrvrOS' --id srvros-current { }"
CFG = 'set default="${next_entry}"\nset next_entry=\nsave_env next_entry\n' + MENU
ARM = "next_entry=srvros-current"


class Session(unittest.TestCase):
    def test_read_fresh_boot(self):
        first = "00000000-0000-4000-8000-000000000001"
        second = "00000000-0000-4000-8000-000000000002"
        with patch.object(cycle.Path, "read_text", side_effect=[first+"\n", second+"\n", ""]):
            self.assertEqual(cycle.boot_session(), first)
            self.assertEqual(cycle.boot_session(), second)
            with self.assertRaises(ValueError):
                cycle.boot_session()


@patch("pro121_cycle.os.sync")
@patch("pro121_cycle.subprocess")
class Launch(unittest.TestCase):
    def setUp(self):
        self.message = self.enterContext(patch("builtins.print"))

    def test_custom_trial(self, sp, sync):
        target = "srvros-pro-8dcfa4c11d481eaf"
        trial = f"menuentry 'SrvrOS Pro' --id {target} {{ }}"
        config = CFG + "\n" + trial
        with patch.object(cycle, "TARGET", target), patch.object(cycle, "boot_session", return_value="now"):
            sp.check_output.return_value = "next_entry="
            for cfg, menu in [(config, MENU), (CFG, MENU),
                              (config + "\n" + trial.replace("Pro", "duplicate"), trial),
                              (CFG + "\n# " + trial, trial)]:
                with self.assertRaises(RuntimeError):
                    cycle.arm_and_reboot(cfg, menu)
            with self.assertRaisesRegex(RuntimeError, "changed during preflight"):
                cycle.arm_and_reboot(config, trial, expected_boot="earlier")
            sp.run.assert_not_called()
            sp.check_output.side_effect = ["next_entry=", f"next_entry={target}"]
            cycle.arm_and_reboot(config, trial, expected_boot="now")
            self.message.assert_called_once_with(
                f"Verified GRUB next_entry={target}. Requesting reboot.", flush=True)
            self.assertEqual(sp.run.call_args_list, [
                call(["grub-reboot", target], check=True),
                call(["systemctl", "reboot"], check=True)])

    def test_foreign_readback(self, sp, sync):
        sp.check_output.side_effect = ["", "next_entry=other", "next_entry=other", "next_entry=other"]
        with self.assertRaisesRegex(RuntimeError, "Check GRUB next_entry"):
            cycle.arm_and_reboot(CFG, MENU)
        self.message.assert_not_called()
        sp.run.assert_called_once_with(["grub-reboot", cycle.TARGET], check=True)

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
