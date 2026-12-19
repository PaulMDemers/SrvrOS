import struct
import unittest

import pro121_vtd as v


class IsolationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image = v.build_fixture()
        cls.policies = v.classify(v.baseline())
        cls.proofs = v.obligations(cls.policies)
        cls.good = {phase: (7, i, 'ok') for i, phase in enumerate(v.PHASES, 1)}

    def test_control_domain(self):
        image = v.build_images('wifi-control')['wifi-control']
        with self.assertRaises(ValueError):
            v.walk(image)  # Ordinary fenced replay must reject this image.
        with self.assertRaises(ValueError):
            v.decode(self.image, wifi_control=True)
        with self.assertRaises(ValueError):
            v.decode(image, ssd_pages={0x3100000: 3}, wifi_control=True)
        leaves, _ = v.decode(image, wifi_control=True)
        peers, _ = v.decode(self.image)
        self.assertEqual({k: a for k, a in leaves.items() if k[0] != 0x300}, peers)
        self.assertEqual(len(leaves), len(peers)+4)
        for i, access in enumerate((1, 2, 1, 2)):
            address = 0x3200000+i*v.PAGE
            self.assertEqual(leaves[0x300, address], access)
            # Missing, wrong direction, bidirectional and adjacent page.
            encoded = struct.pack('<Q', address | access)
            self.assertEqual(image.count(encoded), 1)
            for wrong in (0, address | (access^3), address | 3, (address+v.PAGE) | access):
                bad = image.replace(encoded, struct.pack('<Q', wrong))
                with self.assertRaises(ValueError):
                    v.decode(bad, wifi_control=True)
            for index in range(len(v.PageLease.sequence)):
                lease = v.PageLease(leaves, 0x300, address, 7)
                for event in lease.sequence[:index]:
                    self.assertTrue(lease.advance(event, 0x300, address, 7, access))
                event = lease.sequence[index]
                self.assertFalse(lease.advance(event, 0x300, address, 8, access))
                self.assertFalse(lease.advance(event, 0x300, address, 7, access))
                self.assertTrue(lease.pinned)

    def test_inventory(self):
        p = self.policies
        self.assertEqual(len(p), 25)
        self.assertNotIn(v.GPU, p)
        self.assertEqual(len({row['boundary'] for row in p.values()}), 21)
        self.assertEqual(p['07:00.0']['boundary'], ('06:00.0', '07:00.0'))
        self.assertEqual(p['00:15.0']['boundary'], ('00:15.0', '00:15.4'))
        self.assertEqual(p['00:1f.3']['boundary'], ('00:1f.0', '00:1f.3', '00:1f.6'))
        self.assertEqual(sum('forwarding' in row['obligation'] for row in p.values()), 11)
        for key in ('id', 'buses', 'header', 'class_rev', 'linux_group'):
            data = v.baseline()
            data['06:00.0'][key] = -1
            with self.assertRaises(ValueError):
                v.classify(data)
        for added in (True, False):
            data = v.baseline()
            if added:
                data['08:00.0'] = data['07:00.0']
            else:
                del data['02:00.0']
            with self.assertRaises(ValueError):
                v.classify(data)

    def test_table_walk(self):
        report = v.walk(self.image)
        self.assertEqual(report['contexts'], [v.USB, v.AUDIO])
        self.assertEqual(report['absent_contexts'], 65534)
        self.assertEqual(report['leaves'], 246)
        self.assertEqual(report['table_pages'], 12)

    def test_corrupt_tables(self):
        def word(offset):
            return struct.unpack_from('<Q', self.image, offset)[0]

        def child(offset):
            return (word(offset) & ~4095) - v.ARENA

        context = child(0)
        usb, audio = context + 16*0xa0, context + 16*0xd8
        address = 0x29e0000
        table = child(audio)
        for shift in (39, 30, 21):
            table = child(table + 8*((address >> shift) & 511))
        leaf = table + 8*((address >> 12) & 511)
        self.assertEqual(word(leaf), address | 1)
        changes = [(3*16, word(0)), (4*16, word(0)), (context + 16*0x10, word(usb)),
                   (audio, word(usb)), (audio+8, word(usb+8)), (usb, v.ARENA | 1),
                   (child(usb), word(child(usb)) | 128), (leaf, 0), (leaf, address | 3),
                   (leaf+8, (address + 4096) | 1)]
        # Synthetic table storage, display, SSD reservations, MMIO, interrupt window.
        for target in (v.ARENA, 0x4000000, 0x70001000, 0x70002000, 0xc1700000, 0xfee00000):
            changes.append((leaf, target | 3))
        for offset, value in changes:
            corrupt = bytearray(self.image)
            struct.pack_into('<Q', corrupt, offset, value)
            with self.subTest(offset=offset, value=value), self.assertRaises(ValueError):
                v.walk(corrupt)
        for image in (self.image[:-1], self.image[:-4096], self.image + bytes(4096)):
            with self.assertRaises(ValueError):
                v.walk(image)

    def test_failure_boundaries(self):
        tests = v.scenarios(self.image, self.policies)
        self.assertEqual(tests['omitted_proofs'], 56)
        self.assertEqual(tests['injected_failures'],
                         {'discard_unpublished': 15, 'retain_both_roots': 45})
        self.assertEqual(tests['ssd_alone']['completed'], [])
        self.assertEqual(tests['counterfactual']['completed'], list(v.PHASES))
        for phase in v.PHASES:
            bad = dict(self.good)
            del bad[phase]
            result = v.rehearse(self.image, self.proofs, bad, 7)
            self.assertEqual(result['completed'], list(v.PHASES[:v.PHASES.index(phase)]))
            expected = ('discard_unpublished' if phase in ('freeze', 'drain', 'table_visibility')
                        else 'retain_both_roots')
            self.assertEqual(result['outcome'], expected)

    def test_stale_or_missing_authority(self):
        self.assertEqual(v.rehearse(self.image, set(), self.good)['outcome'], 'preserve_inherited')
        self.assertEqual(v.rehearse(self.image, self.proofs, self.good, 8)['failed'], 'freeze')
        with self.assertRaises(ValueError):
            v.rehearse(self.image, self.proofs, self.good, 0)

    def test_page_owner_and_lifetime(self):
        tables, _ = v.decode(self.image)
        rid, _, address, _ = v.POOLS[v.AUDIO]
        token = (rid, address, 7, 1)
        self.assertEqual(v.exercise_pages(self.image), {'leases': 246, 'rejected_early_reuse': 1968})
        for forbidden in (0x300, 0x400, 0xa0, 0x10, 0x700):
            with self.assertRaises(ValueError):
                v.PageLease(tables, forbidden, address, 7)
        for bad in [(0xa0, address, 7, 1), (rid, address + 8192, 7, 1),
                    (rid, address, 6, 1), (rid, address, 7, 3)]:
            lease = v.PageLease(tables, rid, address, 7)
            for event in lease.sequence[:3]:
                self.assertTrue(lease.advance(event, *token))
            self.assertFalse(lease.advance('completed', *bad))
            self.assertFalse(lease.advance('completed', *token))
            self.assertTrue(lease.pinned)
