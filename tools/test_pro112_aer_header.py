import unittest

import pro112_aer_header as h


class Decode(unittest.TestCase):
    def test_config(self):
        for op, name in ((4, "CfgRd0"), (5, "CfgRd1"), (0x44, "CfgWr0"), (0x45, "CfgWr1")):
            x = h.decode([op << 24 | 1, 0x00e25a0f, 0x0200011c, 0xdeadbeef])
            self.assertEqual(x, dict(status="candidate", requester="00:1c.2", tag=90,
                                     first_be=15, last_be=0, length_dw=1, packet=name,
                                     target="02:00.0", register="0x11c"))

    def test_memory_io(self):
        for fmt in range(4):
            address = [1, 0xa0600000] if fmt & 1 else [0xa0600000, 0x1234]
            x = h.decode([fmt << 29 | 2, 0x020055ff, *address])
            self.assertEqual(x["address"], "0x1a0600000" if fmt & 1 else "0xa0600000")
            self.assertEqual(x["packet"], "MWr" if fmt & 2 else "MRd")
            self.assertEqual(x["requester"], "02:00.0")
        self.assertEqual(h.decode([0, 255, 4096, 0])["length_dw"], 1024)
        self.assertEqual(h.decode([0x02000001, 15, 0xcfc, 0])["packet"], "IORd")
        self.assertEqual(h.decode([0x42000001, 15, 0xcfc, 0])["packet"], "IOWr")

    def test_completion(self):
        x = h.decode([0x0a000000, 0x02008004, 0x00e22300, 0x11223344])
        self.assertEqual((x["packet"], x["completion_status"], x["completer"], x["requester"],
                          x["tag"]), ("Cpl", 4, "02:00.0", "00:1c.2", 0x23))
        self.assertNotIn("address", x)
        self.assertEqual(h.decode([0x4a000001, 0x02000004, 0, 0])["packet"], "CplD")

    def test_ambiguous(self):
        for words in ([], [1]*3, [1]*5, [True]*4, [-1]*4, [1 << 32]*4, [0xffffffff]*4):
            with self.assertRaises(ValueError):
                h.decode(words)
        self.assertEqual(h.decode([0]*4), {"status": "empty"})
        for dw0, b, c in ((0x80000000, 0, 0), (0x04000001, 15, 0x1000),
                          (0x04000002, 255, 0), (0x24000001, 15, 0),
                          (1, 255, 0), (2, 255, 0xffc), (1, 15, 1),
                          (0x0a000001, 0, 0), (0x4a000001, 0x8000, 0),
                          (0x00020001, 15, 0), (0x00800001, 15, 0)):
            self.assertNotEqual(h.decode([dw0, b, c, 0])["status"], "candidate")


class Access(unittest.TestCase):
    def setUp(self):
        self.trace = []
        self.rp = 0x10000e
        self.corrupt = self.fail = -1

    def read(self, device, off):
        index = len(self.trace)
        self.trace.append((device, off))
        if index == self.fail:
            raise OSError("simulated read failure")
        if device == h.PORT:
            value = {**h.PORT_FIELDS, 0x48: self.rp}[off]
        else:
            self.assertEqual(device, h.CARD)
            value = {**h.CARD_FIELDS, 0x11c: 0x04000001, 0x120: 15,
                     0x124: 0x02000080, 0x128: 0}[off]
        return value ^ (1 if index == self.corrupt else 0)

    def run_model(self):
        self.trace.clear()
        return h.rehearse(self.read, self.rp, fence_verified=True)

    def test_order_and_interruptions(self):
        guards = [(h.PORT, k) for k in (0, 8, 24, 64, 80, 72)]
        guards += [(h.CARD, k) for k in (0, 4, 8, 44, 172, 180, 188, *range(256, 284, 4))]
        log = [(h.CARD, k) for k in (284, 288, 292, 296)]
        expected = guards + log + guards + log + guards
        for self.rp in (0x10000e, 0x11000e):
            self.assertEqual(self.run_model()["register"], "0x80")
            self.assertEqual(self.trace, expected)
            for i in range(len(expected)):
                self.fail = i
                with self.assertRaises(OSError):
                    self.run_model()
                self.assertEqual(self.trace, expected[:i+1])
                self.fail, self.corrupt = -1, i
                with self.assertRaises(ValueError):
                    self.run_model()
                if expected[i] not in log:
                    self.assertEqual(self.trace, expected[:i+1])
                self.corrupt = -1

    def test_no_fence_or_unknown_port(self):
        for rp, fence in ((self.rp, False), (0, True), (0x0012000e, True)):
            with self.assertRaises(ValueError):
                h.rehearse(self.read, rp, fence_verified=fence)
            self.assertFalse(self.trace)

    def test_command_or_layout_change(self):
        for offset, value in ((4, 0x08100006), (4, 0x08100406), (0xb4, 0x00323c10),
                              (0x100, 0x13c20001), (0x118, 0xae), (0x118, 0x8af),
                              (0x104, 0x18000), (0x108, 0x8000), (0x110, 0xffffffff)):
            self.trace.clear()
            def changed(device, off):
                return value if (device, off) == (h.CARD, offset) else self.read(device, off)
            with self.assertRaises(ValueError):
                h.rehearse(changed, self.rp, fence_verified=True)
            self.assertTrue(all(k < 0x11c for _, k in self.trace))
