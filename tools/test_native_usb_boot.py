"""Exercise the narrow firmware retry boundary without starting a guest."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import native_cc_smoke as smoke


MISS = (b'BdsDxe: failed to load Boot0002 "UEFI QEMU QEMU USB HARDDRIVE 1-0000:00:03.0-2" '
        b'from PciRoot(0x0)/Pci(0x3,0x0)/USB(0x1,0x0): Not Found\r\n'
        b'BdsDxe: No bootable option or device was found.\r\n')


class FirmwareTest(unittest.TestCase):
    def test_exact_failure_only(self):
        self.assertTrue(smoke.firmware_missed_usb(MISS))
        for other in (b'', MISS.splitlines()[0], MISS.replace(b'USB HARDDRIVE', b'DVD'),
                      MISS.replace(b'Not Found', b'Security Violation'), b'Limine' + MISS,
                      b'BdsDxe: starting Boot0002' + MISS, b'srv> ' + MISS):
            self.assertFalse(smoke.firmware_missed_usb(other))

    def invoke(self, logs, **options):
        smoke.run_guest("qemu", None, logs, logs, "test.img", None, usb_boot=True, **options)

    def test_first_failure_preserved_and_retry_bounded(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(smoke, "_run_guest_once") as attempt:
            logs = Path(tmp)
            for name in ("serial.log", "qemu.log", "failure.ppm"):
                (logs / name).write_bytes(MISS)
            attempt.side_effect = smoke.MissingFirmwareUSB
            with self.assertRaises(smoke.MissingFirmwareUSB):
                self.invoke(logs)
            self.assertEqual(attempt.call_count, 2)
            self.assertEqual(attempt.call_args_list[0], attempt.call_args_list[1])
            for name in ("serial.log", "qemu.log", "failure.ppm"):
                self.assertEqual((logs / "firmware-attempt-1" / name).read_bytes(), MISS)

    def test_no_replay_of_guest_or_private_test(self):
        for options in ({}, {"private_serial": True}, {"boot_menu": True}, {"usb_target": "out"}):
            with patch.object(smoke, "_run_guest_once") as attempt:
                attempt.side_effect = smoke.MissingFirmwareUSB if options else RuntimeError
                with self.assertRaises(RuntimeError):
                    self.invoke(None, **options)
                self.assertEqual(attempt.call_count, 1)


if __name__ == "__main__":
    unittest.main()
