from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import pro112_ccclock as clock
import pro112_chipword
import pro112_pmuctl
import pro112_pmustat
from test_pro112_pmustat import fixture as status
from test_pro112_return_audit import native


def fixture(value):
    lines = status(value).replace("loads=18", "loads=20").replace("us=20004", "us=2530397").splitlines()
    for i, bounds in enumerate(("begin_us=330000 end_us=330100", "begin_us=330100 end_us=330200")):
        lines[8+i] = (lines[8+i].replace("pmustat:", "ccclock:").replace("bar0=3608", "bar0=31e0")
                      .replace(" value=", " status=0000002e value=").replace(" writes=", " " + bounds + " writes="))
    return "\n".join(lines)


class ChipCommonClock(unittest.TestCase):
    def test_clock_bits(self):
        times = native()["fence"]["checked_us"]
        fields = dict(force_ht=2, ht_request=16, have_alp=1 << 16, have_ht=1 << 17,
                      backplane_alp=1 << 18, backplane_ht=1 << 19)
        for word in (0, 0x01030000, 0xfffffffe, *(1 << bit for bit in range(32))):
            sample = clock.receipt(fixture(word), True, times)
            self.assertEqual(sample["value"], f"0x{word:08x}")
            for name, mask in fields.items():
                self.assertIs(sample[name], bool(word & mask))
            self.assertEqual(sample["external_resource_request"], (word & 0x700) >> 8)
            self.assertEqual(sample["external_resource_status"], (word & 0x7000000) >> 24)
            self.assertEqual(int(sample["other_bits"], 16), word & ~(sum(fields.values()) | 0x07000700))
            self.assertEqual((sample["passes"], sample["loads"], sample["width"]), (2, 20, 4))
            self.assertFalse(sample["mmio_writes"] or sample["selector_writes"] or sample["attach"])

    def test_guards_and_order(self):
        text = fixture(0x20000)
        times = native()["fence"]["checked_us"]
        for old, new in (("bar0=31e0", "bar0=01e0"), ("bar0=31e0", "bar0=3608"), ("pass=0", "pass=1"),
                         ("ctl=01770381", "ctl=01770781"), ("status=0000002e", "status=0000012e"),
                         ("width=4", "width=2"), ("loads=20", "loads=18"), ("frees=3", "frees=2"),
                         ("writes=0", "writes=1"), ("18001000", "18000000"), ("00020000 ", "00000000 "),
                         ("begin_us=330000", "begin_us=321852"), ("end_us=330100", "end_us=330000"),
                         ("begin_us=330100", "begin_us=330099"), ("end_us=330200", "end_us=2530397"),
                         ("end_us=330200", "end_us=330100"), ("begin_us=330000", "begin_us=0")):
            self.assertIn(old, text)
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                clock.receipt(text.replace(old, new, 1), True, times)
        for bad in (status(0x2e), fixture(0xffffffff), fixture(0xdeadbeef),
                    text + "\n" + status(0).splitlines()[8], text + "\n" + text.splitlines()[8]):
            with self.assertRaises(ValueError):
                clock.receipt(bad, True, times)
        for decoder in (pro112_chipword, pro112_pmuctl, pro112_pmustat):
            with self.assertRaises(ValueError):
                decoder.receipt(text, True)

    @patch.object(clock.pro112_fence, "verify")
    def test_remapper_and_return(self, verify):
        row = verify.return_value = native()
        state = dict(device="0x11000e")
        row["boundaries"] = {"00:1c.2": dict(before=state, after=state)}
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            text = fixture(0)
            (root / "boot.log").write_text("\n".join(text.splitlines()[:11]))
            for changed in (fixture(0x20000), text.replace("330200", "330201")):
                (root / "exit.log").write_text(changed)
                with self.assertRaisesRegex(ValueError, "exit mismatch"):
                    clock.verify(root)
            (root / "exit.log").write_text(text)
            sample = clock.verify(root)["ccclock"]
            self.assertEqual(sample["last_remapper_read_to_start_us"], 34167)
            self.assertEqual(sample["hold_to_start_us"], 8148)
            self.assertEqual(sample["end_to_exit_us"], 2200197)
            row["sample"]["passes"][-1]["end"] = 330001
            with self.assertRaisesRegex(ValueError, "pre-fence"):
                clock.verify(root)

    @patch.object(clock, "verify")
    def test_replay_requires_full_warm_word_and_pmu_pair(self, verify):
        port = dict(device="0x11000e")
        sample = clock.receipt(fixture(0x01030000), True, native()["fence"]["checked_us"])
        verify.return_value = dict(boundaries={"00:1c.2": dict(before=port, after=port)}, ccclock=sample)
        args = [0x11000e, 0x01770381, 0x2e]
        self.assertEqual(clock.replay_value(None, *args), 0x01030000)
        for i in range(len(args)):
            for bit in range(32):
                changed = args.copy()
                changed[i] ^= 1 << bit
                with self.subTest(input=i, bit=bit), self.assertRaises(ValueError):
                    clock.replay_value(None, *changed)
        port["device"] = "0x10000e"
        for profile in (0x11000e, 0x10000e):
            with self.assertRaisesRegex(ValueError, "RP03"):
                clock.replay_value(None, profile, *args[1:])
        port["device"] = "0x11000e"
        for word in [0, 0x20000, 0x01770381, 0x2e] + [0x01030000 ^ (1 << bit) for bit in range(32)]:
            sample["value"] = hex(word)
            with self.subTest(word=word), self.assertRaisesRegex(ValueError, "ChipCommon clock"):
                clock.replay_value(None, *args)
