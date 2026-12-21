"""Synthetic table images only. No system firmware interfaces."""
import struct
import unittest

import pro112_hest as h


def sdt(name, body=b"", rev=1):
    buf = bytearray(36) + body
    struct.pack_into("<4sIB", buf, 0, name.encode(), len(buf), rev)
    return h.checksum(buf, 9)


def hest(*sources):
    return sdt("HEST", struct.pack("<I", len(sources)) + b"".join(sources))


def aer(kind=7, sid=1, flags=1, bus=2, dev=0, fn=0, enabled=1):
    data = struct.pack("<HHHBBIII4H4I", kind, sid, 0, flags, enabled, 1, 1, bus,
                       dev, fn, 14, 0, 1, 2, 3, 4)
    return data + {6: struct.pack("<I", 7), 7: b"", 8: struct.pack("<3I", 5, 6, 7)}[kind]


def generic(kind, sid, related=65535):
    d = bytearray(64 if kind == 9 else 92)
    struct.pack_into("<HHHBBIII", d, 0, kind, sid, related, 0, 1, 1, 1, 4096)
    struct.pack_into("<BBBBQ", d, 20, 0, 64, 0, 4, 0xdead0000)
    d[32:34] = bytes([3, 28])
    struct.pack_into("<I", d, 60, 4096)
    if kind == 10:
        struct.pack_into("<BBBBQ", d, 64, 0, 64, 0, 4, 0xbeef0000)
    return bytes(d)


def machine(kind, sid):
    head = bytearray(40 if kind == 0 else 48)
    struct.pack_into("<HH", head, 0, kind, sid)
    head[7] = 1
    if kind:
        head[16:18] = bytes([3, 28])
    head[32 if not kind else 44] = 2
    return bytes(head) + bytes(28) + bytes([1]) + bytes(27)


def pointer(rsdt=0, xsdt=0x2000, rev=2):
    raw = bytearray(20 if not rev else 36)
    struct.pack_into("<8s7xBI", raw, 0, b"RSD PTR ", rev, rsdt)
    raw[8] = -sum(raw[:20]) & 255
    if rev:
        struct.pack_into("<IQ", raw, 20, 36, xsdt)
        return h.checksum(raw, 32)
    return bytes(raw)


def image(*extra):
    fadt = bytearray(244-36)
    struct.pack_into("<II", fadt, 0, 0x4000, 0x5000)
    struct.pack_into("<QQ", fadt, 96, 0x4000, 0x5000)
    mem = {0x1000: pointer(), 0x3000: sdt("FACP", fadt, 5),
           0x4000: b"FACS" + struct.pack("<I", 64) + bytes(56), 0x5000: sdt("DSDT")}
    entries = [0x3000]
    for i, table in enumerate(extra):
        p = 0x100000000 + i * 4096
        entries.append(p)
        mem[p] = table
    mem[0x2000] = sdt("XSDT", b"".join(struct.pack("<Q", p) for p in entries))
    return mem


def edit(data, offset, val):
    return data[:offset] + bytes([val]) + data[offset+1:]


class Tables(unittest.TestCase):
    def test_roots(self):
        mem = image()
        mem[0x6000] = sdt("RSDT", struct.pack("<I", 0x3000))
        mem[0x1000] = pointer(rsdt=0x6000)
        self.assertEqual(h.inventory(mem, 0x1000)["roots"], ["XSDT", "RSDT"])
        mem[0x6000] = sdt("RSDT", struct.pack("<I", 0x4000))
        with self.assertRaises(ValueError):
            h.inventory(mem, 0x1000)
        mem[0x6000] = sdt("RSDT", struct.pack("<I", 0x3000))
        mem[0x2000] = edit(mem[0x2000], 9, 0)
        with self.assertRaises(ValueError):
            h.inventory(mem, 0x1000)
        del mem[0x2000]
        for rev in (0, 2):
            mem[0x1000] = pointer(0x6000, 0, rev)
            result = h.inventory(mem, 0x1000)
            self.assertEqual(result["roots"], ["RSDT"])
            self.assertFalse(result["hest_present"] or result["firmware_first_excluded"])

    def test_complete_walk(self):
        mem = image(*([sdt("SSDT")]*126), hest(aer()))
        report = h.inventory(mem, 0x1000)
        self.assertEqual(len(report["entries"]), 128)
        self.assertEqual(report["route_firmware_first"], [1])
        self.assertEqual(report["tables_visited"], len(mem))
        for key in list(mem):
            broken = mem.copy()
            del broken[key]
            with self.assertRaises(ValueError):
                h.inventory(broken, 0x1000)
        with self.assertRaises(ValueError):
            h.inventory(image(*([sdt("SSDT")]*128)), 0x1000)

    def test_corrupt_addresses(self):
        mem = image()
        for slots in ([], [0], [0x2000], [0x3000, 0x3000], [0x3000, 0x5000], [0x9000]):
            bad = sdt("XSDT", b"".join(struct.pack("<Q", p) for p in slots))
            with self.assertRaises(ValueError):
                h.inventory({**mem, 0x2000: bad}, 0x1000)
        for change in ({0x1000: pointer(0, 0)}, {0x1000: pointer(rev=3)},
                       {0x2000: sdt("XSDT", b"abc")}, {0x3004: sdt("SSDT")},
                       {2**64-8: sdt("SSDT")}, {0x6000: hest()}, {0x4000: bytes(64)},
                       {0x3000: h.checksum(bytearray(edit(mem[0x3000], 132, 1)), 9)}):
            with self.assertRaises(ValueError):
                h.inventory({**mem, **change}, 0x1000)
        for key, raw in mem.items():
            if key == 0x4000:
                continue
            for pos in range(len(raw)):
                with self.assertRaises(ValueError):
                    h.inventory({**mem, key: edit(raw, pos, raw[pos] ^ 1)}, 0x1000)
        with self.assertRaises(ValueError):
            h.inventory(image(hest(), hest()), 0x1000)

    def test_rechecksummed_root_mutations(self):
        mem = image(sdt("SSDT"), hest(aer(), generic(10, 2, 1)))
        for address, start, check in ((0x1000, 16, 32), (0x2000, 36, 9)):
            for index in range(start, len(mem[address])):
                if index == check:
                    continue  # Recomputing this byte undoes the mutation.
                for bit in range(8):
                    alt = bytearray(mem[address])
                    alt[index] ^= 1 << bit
                    if address == 0x1000:
                        alt[8] = (alt[8] - sum(alt[:20])) & 255
                    changed = h.checksum(alt, check)
                    self.assertNotEqual(changed, mem[address])
                    with self.assertRaises(ValueError):
                        h.inventory({**mem, address: changed}, 0x1000)

    def test_route(self):
        rows = [aer(), aer(6, 2, bus=0, dev=28, fn=2), aer(7, 3, flags=3),
                aer(6, 4, flags=3), aer(8, 5, flags=3), aer(7, 6, bus=0x102),
                aer(7, 7, flags=4), generic(9, 8, 7), generic(10, 9), aer(7, 10, enabled=0)]
        result = h.inventory(image(hest(*rows)), 0x1000)
        self.assertEqual(result["route_firmware_first"], [1, 2, 3, 4, 10])
        self.assertEqual(result["route_disabled"], [10])
        self.assertEqual(result["route_assist"], [7])
        self.assertEqual(result["overlapping_sources"], {"RP03": [2, 4], "BCM4360": [1, 3, 7, 10]})
        self.assertEqual(result["generic_sources"], [8, 9])
        sources = result["sources"]
        self.assertEqual(sources[1]["root_command"], 7)
        self.assertEqual(sources[4]["secondary"], [5, 6, 7])
        self.assertEqual(sources[5]["target"], "0001:02:00.0")
        self.assertTrue(sources[6]["ghes_assist"])
        self.assertEqual(sources[7]["related_scope"], "BCM4360")
        self.assertIsNone(sources[8]["related"])
        self.assertEqual(sources[8]["status_register"]["address"], "0xdead0000")
        self.assertEqual(sources[8]["ack_register"]["address"], "0xbeef0000")
        self.assertFalse(sources[9]["enabled"])
        for key in ("native_clear_qualified", "firmware_first_excluded", "attachment", "dma_grant"):
            self.assertFalse(result[key])

    def test_cpu_sources_and_forward_reference(self):
        rows = h.decode(hest(machine(0, 1), machine(1, 2), struct.pack("<HH16x", 2, 3),
                             machine(11, 4), generic(10, 5, 6), aer(sid=6)))
        self.assertEqual(rows[3]["banks"], [0, 1])
        self.assertEqual(rows[4]["related_scope"], "BCM4360")

    def test_malformed_sources(self):
        for raw in (hest(aer(), aer()), hest(aer(flags=8)), hest(aer(fn=8)), hest(aer(dev=32)),
                    hest(aer(bus=1<<24)), hest(aer(enabled=2)), hest(aer(kind=6)), hest(aer(sid=65535)),
                    hest(edit(generic(10, 4), 67, 5)), hest(generic(9, 4, 4)), hest(generic(10, 4, 1)), hest(edit(generic(9, 5), 33, 0)),
                    hest(edit(machine(1, 1), 44, 3)), hest(edit(machine(0, 1), 68, 0)),
                    hest(struct.pack("<HH", 12, 1)), sdt("HEST", struct.pack("<I", 257)),
                    sdt("HEST", bytes(5)), sdt("HEST", bytes(4), 2)):
            with self.assertRaises(ValueError):
                h.decode(raw)
        for source in (aer(), aer(6, bus=0, dev=28, fn=2), aer(8, bus=3), generic(9, 1),
                       generic(10, 1), machine(0, 1), machine(1, 1), machine(11, 1), struct.pack("<HH16x", 2, 1)):
            for length in range(len(source)):
                with self.assertRaises(ValueError):
                    h.decode(hest(source[:length]))
