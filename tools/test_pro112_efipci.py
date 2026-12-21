import unittest
import hardware_boot as boot
from pro112_efipci import parse, vm, FIELDS


class Observer(unittest.TestCase):
    release = "1234567890abcdef"

    def test_record(self):
        def record(values):
            return ("pro112-efipci: release=0x" + self.release + " valid=" + str(int(any(values))) +
                    "".join(f" {k}=0x{v:016x}" for k, v in zip(FIELDS, values)) + " extended=0")
        empty = record([0]*9)
        vm(empty, self.release)
        data = [0x11000e, 0x70110043, 0x08100006, 0x123c10, 0x10110143, 0x11000e, 0, 0, 0]
        def log():
            return "pro112-handoff: phase=0\n" + record(data) + "\npro112-handoff: phase=1"
        self.assertNotIn("ue", parse(log(), self.release))
        data[6:] = [0x13c10001, 0x8000, 0x2000]
        good = log().replace("extended=0", "extended=1")
        self.assertEqual(parse(good, self.release)["ue"], "0x8000")
        for bad in (log(), empty, good+"\n"+good, good.replace(self.release,"0"*16),
                    good.replace("13c10001","00000001"), good.replace("70110043","ffffffff")):
            with self.assertRaises(ValueError):
                parse(bad, self.release)

    def test_only_selected_release(self):
        plain = boot.grub_config("1234-1234", self.release, "1"*16)
        menu = boot.grub_config("1234-1234", self.release, "1"*16, pro112_releases=[self.release])
        self.assertNotIn(boot.PRO112_EFI, plain)
        self.assertEqual(menu.count(boot.PRO112_EFI), 1)
        self.assertLess(menu.index(boot.PRO112_EFI), menu.index("BOOTX64.EFI"))
        self.assertEqual(plain.split("previous,")[1], menu.split("previous,")[1])
