from dataclasses import replace
import struct
import unittest

import pro121_ssd as s
import pro121_vtd as v


class ContinuityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.images = v.build_images('', 'frozen', 'commands')

    def test_isolated_contexts(self):
        original, _ = v.decode(self.images[''])
        for mode, commands, count in [('frozen', (), 2), ('commands', s.COMMANDS, 7)]:
            pages = s.footprint(commands)
            tables, used = v.decode(self.images[mode], ssd_pages=pages)
            self.assertEqual(used, 17)
            self.assertEqual(len(pages), count)
            self.assertEqual({key: val for key, val in tables.items() if key[0] != s.RID}, original)
            self.assertEqual(tables[s.RID, s.CL], s.READ | s.WRITE)
            self.assertEqual(tables[s.RID, s.FIS], s.WRITE)
            self.assertFalse(any(rid in (0x300, 0x10) for rid, _ in tables))
            with self.assertRaises(ValueError):
                v.decode(self.images[mode])
        self.assertEqual(pages[0x3108000], s.WRITE)
        self.assertEqual(pages[0x3109000], s.WRITE)
        self.assertEqual(pages[0x310c000], s.READ)
        self.assertNotIn(0x310a000, pages)

    def test_context_absence_extra_or_missing_buffer(self):
        for mode, commands in [('', ()), ('frozen', s.COMMANDS), ('commands', ())]:
            with self.assertRaises(ValueError):
                s.trial(self.images[mode], commands, s.trace(commands))

    def test_corrupt_walk(self):
        image = self.images['commands']
        def word(i):
            return struct.unpack_from('<Q', image, i)[0]
        def child(i):
            return (word(i) & -v.PAGE) - v.ARENA
        bus = 4 * 16
        context = child(bus)
        leaf = child(context)
        for shift in (39, 30, 21):
            leaf = child(leaf + ((s.FIS >> shift) & 511)*8)
        fis = leaf + ((s.FIS >> 12) & 511)*8
        for pos, bad in [(bus, word(0)), (3*16, word(bus)), (context+8, 0x102),
                         (context+16, word(context)), (fis, s.FIS | 3), (fis, s.CL | 2),
                         (fis, 0), (fis+8, (s.FIS+v.PAGE) | 2)]:
            altered = bytearray(image)
            struct.pack_into('<Q', altered, pos, bad)
            with self.subTest(pos=pos, bad=bad), self.assertRaises(ValueError):
                s.trial(altered, s.COMMANDS, s.trace(s.COMMANDS))

    def test_reject_descriptor_hazards(self):
        a, b = s.COMMANDS
        for other in [replace(b, slot=a.slot), replace(b, slot=32), replace(b, table=a.table),
                      replace(b, table=s.FIS+128), replace(b, table=b.table+1),
                      replace(b, regions=()), replace(b, regions=((s.CL+2048, 256),)),
                      replace(b, regions=((0x3109000, 512),)), replace(b, regions=((0x310cff0, 32),)),
                      replace(b, regions=((v.ARENA, 512),)), replace(b, regions=((0x310c000, 0),))]:
            with self.subTest(other=other), self.assertRaises(ValueError):
                s.footprint((a, other))

    def test_late_receive_and_faults(self):
        for mode, commands in [('frozen', ()), ('commands', s.COMMANDS)]:
            report = s.fault_matrix(self.images[mode], commands)
            self.assertEqual(report['failures'], dict(preserve_inherited=51, retain_both_roots=153))
            good = report['reference']
            self.assertFalse(good['safe_to_reclaim'])
            self.assertEqual(good['pins_released'], 0)
            self.assertEqual(good['possible_late_writes'], 18)
            self.assertEqual(good['receive_completion_cases'], 117)

    def test_fail_closed_at_selection(self):
        frames = s.trace(())
        for i in range(len(frames)):
            result = s.trial(self.images['frozen'], (), frames[:i])
            self.assertEqual(result['outcome'], 'preserve_inherited' if i < 3 else 'retain_both_roots')
            self.assertEqual(result['pins_released'], 0)
        for path in ['inherited', 'candidate']:
            changed = frames.copy()
            changed[3] = replace(frames[3], paths=(path,))
            self.assertEqual(s.trial(self.images['frozen'], (), changed)['failed'], 'root_selection')

    def test_same_page_descriptor_change(self):
        frames = s.trace(s.COMMANDS)
        a, b = s.COMMANDS
        shifted = (a, replace(b, regions=((0x310c200, 512),)))
        self.assertEqual(s.footprint(shifted), s.footprint(s.COMMANDS))
        frames[-1] = replace(frames[-1], commands=shifted)
        result = s.trial(self.images['commands'], s.COMMANDS, frames)
        self.assertEqual(result['reason'], 'address or descriptor drift')
        self.assertEqual(result['outcome'], 'retain_both_roots')

    def test_pins_alone_do_not_authorize_padding_or_gap(self):
        for field in ('exclusive_whole_pages', 'no_translation_gap', 'firmware_excluded'):
            frames = s.trace(())
            frames[0] = replace(frames[0], **{field: False})
            result = s.trial(self.images['frozen'], (), frames)
            self.assertEqual(result['outcome'], 'preserve_inherited')
            self.assertEqual(result['completed'], [])
