import unittest

import pro112_drain_check as drain

ROW = ("pro112-draincheck: pass={} root=0x000000007af7b000 irta=0x000000007af7a007 "
       "ccmd=0x0800000000000000 iotlb=0x0200000000000000 pmen=0x0000000000000000")
ROWS = "\n".join([ROW.format(0), ROW.format(1),
                  "pro112-draincheck: ok=1 reads=66 writes=0 retired=1 freed=2 invlpg=2 begin=200 end=600"])
LOG = "pro112-census: phase=2 begin=10\npro112-census: rid=1792 id=1\n"+ROWS+"\nxhci: firmware handoff=OS-owned"


class DrainCheck(unittest.TestCase):
    def setUp(self):
        self.obs = dict(census=dict(phases=[{}, {}, dict(end=195)]),
                        usb_owner=dict(samples=[dict(us=700)]),
                        sample=dict(include_all=dict(raw=dict(GSTS="0x41000000", RTADDR="0x000000007af7b000"))),
                        fence=dict(held_until_exit_check=True))

    def test_observation_only(self):
        for status, initial, stale, pending in (("02", True, False, False), ("00", True, False, False),
                                                 ("1203", False, True, False), ("90", False, False, True)):
            log = LOG.replace("iotlb=0x0200", "iotlb=0x"+status.ljust(4, "0"))
            r = drain.receipts(log, log, self.obs)
            self.assertEqual((initial, stale, pending),
                             (r["matches_test_initial_state"], r["preexisting_global_result"], r["pending"]))
            self.assertFalse(r["register_writes"] or r["drain_completion_observed"] or
                             r["firmware_exclusion_proven"] or r["register_write_authorized"] or
                             r["native_takeover_authorized"])

    def decode(self, context=0x2800000000000000, iotlb=0x1200000300000000, pmen=0):
        log = (LOG.replace("0800000000000000", f"{context:016x}")
               .replace("0200000000000000", f"{iotlb:016x}")
               .replace("pmen=0x0000000000000000", f"pmen=0x{pmen:016x}"))
        self.obs["drain_check"] = drain.receipts(log, log, self.obs)
        self.obs["fence"]["checked_us"] = [50, 75, 100, 800]
        return drain.describe(self.obs)

    def test_inherited_global(self):
        row = self.decode()
        self.assertTrue(row["matches_replay_fixture"])
        self.assertFalse(row["busy"] or row["read_drain"] or row["write_drain"])
        self.assertEqual([row[key] for key in ("context_requested", "context_actual",
                                               "iotlb_requested", "iotlb_actual", "domain_field")],
                         [1, 1, 1, 1, 3])
        self.assertEqual([row[key] for key in ("first_fence_to_begin_us", "duration_us",
                                               "end_to_usb_us", "end_to_exit_check_us")],
                         [150, 400, 100, 200])
        for key, bits, value in (("context", 64, 0x2800000000000000),
                                 ("iotlb", 64, 0x1200000300000000), ("pmen", 32, 0)):
            for bit in range(bits):
                changed = self.decode(**{key: value ^ (1 << bit)})
                self.assertFalse(changed["matches_replay_fixture"])
                self.assertEqual(changed["busy"], bit == 63)
                self.assertFalse(changed["drain_completion_observed"] or changed["register_write_authorized"])

    def test_stale_drain_bits(self):
        for bits in range(4):
            row = self.decode(iotlb=0x1200000000000000 | (bits << 48))
            self.assertEqual((row["read_drain"], row["write_drain"]), (bool(bits & 2), bool(bits & 1)))
            self.assertFalse(row["matches_replay_fixture"] or row["drain_completion_observed"])
        for index, bad in ((2, 201), (3, 700)):
            self.decode()
            self.obs["fence"]["checked_us"][index] = bad
            with self.assertRaises(ValueError):
                drain.describe(self.obs)

    def test_refuse(self):
        for bad in (LOG+LOG, "", LOG.replace(ROWS, ""), LOG.replace("pass=0", "pass=1"),
                    LOG.replace("0200", "1203", 1), LOG.replace("ok=1", "ok=0"),
                    LOG.replace("reads=66", "reads=65"), LOG.replace("writes=0", "writes=1"),
                    LOG.replace("retired=1", "retired=0"), LOG.replace("freed=2", "freed=1"),
                    LOG.replace("invlpg=2", "invlpg=1"), LOG.replace("begin=200", "begin=194"),
                    LOG.replace("end=600", "end=701"), LOG.replace("end=600", "end=200"),
                    LOG.replace("7af7b", "7af7a"), LOG.replace("02000000", "ffffffff"),
                    LOG.replace("rid=1792", "rid=1800"), LOG.replace("pass=1", "\npass=1")):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                drain.receipts(bad, bad, self.obs)
            with self.assertRaises(ValueError):
                drain.receipts(LOG, bad, self.obs)
        self.obs["fence"]["held_until_exit_check"] = False
        with self.assertRaises(ValueError):
            drain.receipts(LOG, LOG, self.obs)
