import unittest

import pro112_d11state as state
from pro112_d11clock import HEADER, check_replay_profile, receipt
from test_pro112_d11state import sample


def clock(value=0):
    lines = sample(1, 0x1008).replace(state.HEADER, HEADER).replace("loads=20", "loads=22").splitlines()
    lines[13:13] = [f"pro112-d11clock: pass={i} offset=0x1408 ioctl=0x{value:016x} writes=0 attach=0"
                    for i in range(2)]
    return "\n".join(lines)


class Clock(unittest.TestCase):
    def test_replay_profile(self):
        observed = receipt(clock(), True)
        check_replay_profile(observed)
        for field, value in (("ioctl", "0x1"), ("iost", "0x1009"),
                             ("reset_asserted", False), ("reset_status", 1)):
            with self.subTest(field=field), self.assertRaises(ValueError):
                check_replay_profile({**observed, field: value})

    def test_flags(self):
        for i in range(4):
            for extra in (0, 0x408):
                text = clock(extra | i)
                r = receipt(text, True)
                self.assertEqual(r, receipt("\n".join(text.splitlines()[:16]), False))
                self.assertEqual((r["clock_enable"], r["force_gated_clocks"], r["other_bits"]),
                                 (bool(i & 1), bool(i & 2), hex(extra)))
                with self.assertRaises(ValueError):
                    state.receipt(text, True)

    def test_rejections(self):
        text = clock()
        for bad in (sample(1, 0x1008), clock(0xffff), clock(0xdead), clock(0x10000),
                    text.replace("0000 writes=0 attach=0", "0001 writes=0 attach=0", 1),
                    text.replace("0001 iost=", "0000 iost="), text.replace("1008 after", "1000 after"),
                    text.replace("offset=0x1408", "offset=0x1500"), text.replace("loads=22", "loads=20"),
                    text.replace("pass=1 offset", "pass=0 offset"), text+"\npro112-d11clock:"):
            with self.assertRaises(ValueError):
                receipt(bad, True)
