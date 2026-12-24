from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import pro112_chipword
import pro112_pmuctl
import pro112_pmustat
from test_pro112_pmuctl import fixture as control
from test_pro112_reset_audit import record


def fixture(value):
    return control(value).replace("pro112-pmuctl:", "pro112-pmustat:").replace(
        "bar0=3600", "bar0=3608").replace("pmucap=10a22b11 ", "pmucap=10a22b11 ctl=01770381 ").replace(
        "loads=16", "loads=18")


class PmuStatus(unittest.TestCase):
    @patch.object(pro112_pmustat, "verify")
    def test_warm_status_replay(self, verify):
        port = dict(device="0x11000e")
        evidence = verify.return_value = dict(boundaries={"00:1c.2": dict(before=port, after=port)},
                                             pmustat=pro112_pmustat.receipt(fixture(0x2e), True))
        reply = pro112_pmustat.replay_value
        self.assertEqual(reply(None, 0x11000e, 0x01770381), 0x2e)
        for source, clock in (("0x11000e", 0x10000e), ("0x10000e", 0x11000e), ("0x10000e", 0x10000e)):
            port["device"] = source
            with self.subTest(source=source, clock=clock), self.assertRaisesRegex(ValueError, "RP03"):
                reply(None, clock, 0x01770381)
        port["device"] = "0x11000e"
        for bit in range(32):
            with self.subTest(control=bit), self.assertRaisesRegex(ValueError, "PMU control"):
                reply(None, 0x11000e, 0x01770381 ^ (1 << bit))
        for wrong in [0, 0x01770381, 0x10a22b11] + [0x2e ^ (1 << bit) for bit in range(32)]:
            evidence["pmustat"] = pro112_pmustat.receipt(fixture(wrong), True)
            with self.subTest(status=wrong), self.assertRaisesRegex(ValueError, "PMU status"):
                reply(None, 0x11000e, 0x01770381)

    def test_bit_fields(self):
        for word in (0, 0x1ff, 0xfffffffe, *(1 << i for i in range(32))):
            sample = pro112_pmustat.receipt(fixture(word), True)
            self.assertEqual(sample["external_lpo_available"], bool(word & 0x100))
            self.assertEqual(sample["watchdog_reset"], bool(word & 0x80))
            self.assertEqual(sample["interrupt_pending"], bool(word & 0x40))
            self.assertEqual(int(sample["other_bits"], 16), word & ~0x1c0)
            self.assertEqual((sample["passes"], sample["loads"], sample["width"]), (2, 18, 4))
            self.assertFalse(sample["mmio_writes"] or sample["selector_writes"] or sample["attach"])

    def test_strict_status_pair(self):
        text = fixture(0x100)
        for old, new in (("bar0=3608", "bar0=0608"), ("bar0=3608", "bar0=3604"), ("bar0=3608", "bar0=3600"),
                         ("pass=0", "pass=1"), ("ctl=01770381", "ctl=01770781"), ("width=4", "width=2"),
                         ("pmucap=10a22b11", "pmucap=10a22b10"), ("loads=18", "loads=16"),
                         ("frees=3", "frees=2"), ("writes=0", "writes=1"), ("18001000", "18000000"),
                         ("value=0x0000000000000100", "value=0x0000000000000000")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                pro112_pmustat.receipt(text.replace(old, new, 1), True)
        for bad in (control(0x100), fixture(0xffffffff), fixture(0xdeadbeef),
                    text + "\n" + control(0).splitlines()[8], text + "\n" + text.splitlines()[8]):
            with self.assertRaises(ValueError):
                pro112_pmustat.receipt(bad, True)
        for decoder in (pro112_chipword, pro112_pmuctl):
            with self.assertRaises(ValueError):
                decoder.receipt(text, True)

    def test_cross_snapshot_and_remapper(self):
        evidence = record("status")
        state = dict(device="0x11000e")
        evidence["boundaries"] = {"00:1c.2": dict(before=state, after=state)}
        with tempfile.TemporaryDirectory() as folder, patch.object(
                pro112_pmustat.pro112_fence, "verify", return_value=evidence):
            root = Path(folder)
            (root / "boot.log").write_text("\n".join(fixture(0).splitlines()[:11]))
            (root / "exit.log").write_text(fixture(0x100))
            with self.assertRaisesRegex(ValueError, "exit mismatch"):
                pro112_pmustat.verify(root)
            (root / "exit.log").write_text(fixture(0))
            self.assertFalse(pro112_pmustat.verify(root)["pmustat"]["external_lpo_available"])
            evidence["sample"]["raw_samples"][0][0][1] ^= 1
            with self.assertRaisesRegex(ValueError, "GSTS"):
                pro112_pmustat.verify(root)
