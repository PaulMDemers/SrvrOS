"""Fault injection against actual unpublished Intel peer builder output."""
from dataclasses import replace
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ssd_context import (ARENA, CANDIDATES, END, FIS, Frame, LIMIT, LIST, PAGE,
                         PHASES, PRIVATE, image, inspect, retained)

DIR = Path(sys.argv.pop(1))
SSD, PEER, WIDE = (image(DIR / name) for name in ('ssd', 'peer', 'identity'))


def change(im, index, slot, word):
    addr = ARENA + PAGE * index
    frame = im.frames[addr]
    data = bytearray(frame.data)
    struct.pack_into('<Q', data, slot * 8, word)
    return replace(im, frames={**im.frames, addr: replace(frame, data=bytes(data))})


def history(first, second=None, phase='kernel'):
    return [(k, second if second and k == phase else first) for k in PHASES]


class Context(unittest.TestCase):
    def test_builder(self):
        self.assertEqual(len(CANDIDATES), 25)
        for im, pages, count in ((SSD, 7, 1), (PEER, 12, 2)):
            result = retained(history(im))
            self.assertEqual(result['table_pages'], pages)
            self.assertEqual(result['candidate_contexts'], count)
            self.assertEqual(result['requesters'], count)
            self.assertEqual(result['grants'], 0)
        audit = inspect(WIDE)
        self.assertEqual(audit['leaf_sizes'], [4096, 1 << 21, 1 << 30])
        self.assertEqual(audit['table_pages'], 10)
        self.assertEqual(audit['candidate_contexts'], 25)
        self.assertEqual(audit['candidates_with_buffer_access'], 24)
        self.assertTrue(audit['other_ssd_destinations'])
        with self.assertRaisesRegex(ValueError, 'unconfined'):
            retained(history(WIDE))

    def test_layout(self):
        for bad in (ARENA | 1, ARENA | 2048, LIMIT, 0xfed91000, LIST, END, 0):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                inspect(replace(SSD, root=bad))
        for n, i, value in (
                (0, 8, 0), (0, 9, 1), (0, 8, ARENA | 1), (0, 8, LIMIT | 1),
                (1, 0, ARENA + 8192 + 5), (1, 0, 9), (1, 1, 0x101),
                (1, 1, 2), (1, 1, 0x10002), (2, 0, 0x83), (2, 0, ARENA | 3),
                (2, 1, ARENA + 12288 + 3), (3, 1, 0x40001083), (4, 422, LIST | 131),
                (5, 259, LIST | 131), (5, 260, LIMIT | FIS | 3), (5, 259, LIST | 7)):
            with self.subTest(n=n, i=i, value=value), self.assertRaises(ValueError):
                inspect(change(SSD, n, i, value))
        with self.assertRaisesRegex(ValueError, 'conflicting domain'):
            inspect(change(PEER, 6, 321, 0x102))

    def test_permissions_and_identity(self):
        for level, slot in ((2, 0), (3, 1), (4, 422), (5, 259), (5, 260)):
            old = struct.unpack_from('<Q', SSD.frames[ARENA + PAGE*level].data, 8*slot)[0]
            for access in range(4):
                im = change(SSD, level, slot, old & ~3 | access)
                if access == 3 or (slot == 260 and access == 2):
                    inspect(im)
                else:
                    with self.subTest(level=level, slot=slot, access=access), self.assertRaises(ValueError):
                        inspect(im)
        for target in (FIS, LIST + 2*PAGE, LIST + (1 << 32)):
            with self.assertRaisesRegex(ValueError, 'SSD mapping'):
                inspect(change(SSD, 5, 259, target | 3))

    def test_alias_and_excess(self):
        for addr, reason in ((LIST, 'SSD alias'), (FIS, 'SSD alias'),
                             (PRIVATE[0], 'private RAM'), (ARENA + 5*PAGE, 'DMA to table'),
                             (END-PAGE, 'DMA to table')):
            with self.subTest(addr=addr), self.assertRaisesRegex(ValueError, reason):
                inspect(change(PEER, 10, 0, addr | 3))
        # The peer is visited first. Its leaf must not hit a later-discovered SSD table.
        with self.assertRaisesRegex(ValueError, 'DMA to table'):
            inspect(change(PEER, 9, 432, ARENA | 131))
        extra = change(SSD, 5, 261, FIS + PAGE | 3)
        shared = change(SSD, 0, 6, ARENA + PAGE | 1)
        self.assertEqual(inspect(shared)['candidates_with_buffer_access'], 1)
        for im in (extra, shared):
            with self.assertRaisesRegex(ValueError, 'unconfined'):
                retained(history(im))

    def test_irta(self):
        for value in (ARENA | 7, 0xfed91007, END-1, END-PAGE | 2048, LIMIT | 7):
            with self.assertRaises(ValueError):
                inspect(replace(PEER, irta=value))
        two = replace(PEER, irta=END-2*PAGE | 8)
        with self.assertRaisesRegex(ValueError, 'unreserved'):
            inspect(two)
        two = replace(two, frames={**two.frames, END-2*PAGE: Frame(bytes(PAGE))})
        self.assertEqual(retained(history(two))['irta_pages'], 2)
        with self.assertRaisesRegex(ValueError, 'lifetime changed'):
            retained(history(two, change(two, 255, 511, 1)))

    def test_bounded_fanout(self):
        im = SSD
        for i in range(2, 258):
            im = change(im, 3, i, ARENA + 4*PAGE | 3)
        # Empty the shared leaf table to isolate the traversal limit.
        im = change(change(im, 5, 259, 0), 5, 260, 0)
        with self.assertRaisesRegex(ValueError, 'walk budget'):
            inspect(im)

    def test_every_page_every_handoff(self):
        cases = 0
        for addr, frame in PEER.frames.items():
            for fault in (None, replace(frame, reserved=False), replace(frame, data=b''),
                          replace(frame, generation=frame.generation+1)):
                frames = dict(PEER.frames)
                if fault is None:
                    del frames[addr]
                else:
                    frames[addr] = fault
                bad = replace(PEER, frames=frames)
                for phase in PHASES:
                    with self.subTest(addr=addr, phase=phase, fault=fault is None), self.assertRaises(ValueError):
                        retained(history(PEER, bad, phase))
                    cases += 1
        self.assertEqual(cases, 240)

    def test_interrupted_handoff(self):
        for event in (dict(epoch=2), dict(protected=False), dict(caches_current=False),
                      dict(status=0x41000000), dict(status=0x43000000),
                      dict(buffer_pins=(0, 1)), dict(buffer_pins=(1, 2))):
            with self.subTest(event=event), self.assertRaises(ValueError):
                retained(history(PEER, replace(PEER, **event), 'exit'))
        # A peer permission changes and changes back. Pointers and both SSD leaves match.
        with self.assertRaisesRegex(ValueError, 'lifetime changed'):
            retained(history(PEER, change(PEER, 10, 0, 0x76000001), 'loader'))
        for incomplete in (history(PEER)[:-1], history(PEER)[::-1], history(PEER)*2):
            with self.assertRaisesRegex(ValueError, 'incomplete'):
                retained(incomplete)


if __name__ == '__main__':
    unittest.main()
