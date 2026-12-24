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
