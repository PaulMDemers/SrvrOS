import unittest

from pro121_coherent import Drag, aimed, limits, picture, read, replay


class Motion(unittest.TestCase):
    def test_coalesce_then_replace_inflight(self):
        d = Drag()
        for x in (272, 270, 288):
            d.move(x)
            self.assertFalse(d.begin(600, 3000000))
            self.assertEqual(d.front, picture(256))
        self.assertTrue(d.begin(1088+2, 3000000))
        d.move(259)
        with self.assertRaises(ValueError):
            d.begin(1090, 3000000)
        self.assertEqual(d.finish(3000000), 'fit')
        self.assertEqual(d.front, picture(288))
        self.assertTrue(d.begin(1090, 3000000))
        self.assertEqual(d.finish(3000000), 'fit')
        self.assertEqual(d.front, picture(259))
        self.assertFalse(d.begin(1090, 3000000))

    def test_interrupt_every_prefix(self):
        for n in range(8):
            d = Drag()
            d.move(288)
            self.assertTrue(d.begin(1090, 2000000))
            self.assertEqual(d.finish(1000000, n), 'interrupted')
            self.assertEqual(d.repair, bool(n))
            self.assertEqual(d.presented, (0, 256))
            d.move(256)
            self.assertFalse(d.begin(1089, 2000000))
            self.assertTrue(d.begin(1090, 2000000))
            self.assertEqual(d.finish(2000000), 'fit')
            self.assertFalse(d.repair)
            self.assertEqual(d.front, picture(256))

    def test_wrap_and_overrun(self):
        d = Drag()
        with self.assertRaises(ValueError):
            d.move(289)
        d.move(270)
        self.assertFalse(d.begin(1090, 10000000))
        self.assertFalse(d.begin(limits(1000000)[1], 1000000))
        self.assertTrue(d.begin(0, 1000000))
        self.assertEqual(d.finish(5000000), 'at_risk')
        self.assertEqual(d.front, picture(270))

    def test_phase_lock(self):
        data = [7590905]
        self.assertEqual(replay(data, data[0])['skipped'], 320)
        self.assertEqual(aimed(data, data[0]), dict(completed=192, at_risk=0, pending=False))

    def test_witness(self):
        rows = [f'{l} {i} {k} 1234 {l}' for l in range(2) for i in range(64) for k in range(3)]
        self.assertEqual(len(read(rows)[1, 1]), 64)
        for bad in (rows[:-1], rows[::-1], rows+rows, rows[:-1]+['1 63 2 1234 0']):
            with self.assertRaises(ValueError):
                read(bad)
