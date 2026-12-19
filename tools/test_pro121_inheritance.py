import unittest
from pro121_inheritance import compare, ring_range


class Inheritance(unittest.TestCase):
    psr = dict(run_gpu_pages=[8704, 16127], span_gpu_pages=[8704, 12864])

    def test_inherited_bcs(self):
        q = dict(start=0x03eef000, ctl=0xf001)
        self.assertEqual(ring_range(q, self.psr),
                         dict(ggtt_pages=[16111, 16127], run_overlap=16, span_overlap=0))
        self.assertIsNone(ring_range(dict(q, ctl=0xf000), self.psr))
        for start in (0x03eef001, 0x1ffff000, 0x20000000):
            with self.assertRaises(ValueError):
                ring_range(dict(q, start=start), self.psr)

    def test_half_open_and_partial(self):
        q = dict(start=12863 << 12, ctl=0x1001)
        self.assertEqual(ring_range(q, self.psr)['span_overlap'], 1)
        self.assertEqual(ring_range(dict(q, start=12864 << 12), self.psr)['span_overlap'], 0)

    def test_comparison(self):
        a = dict(session='one', pre_wake=dict(gt=1), queues=dict(bcs0=0), ring=None)
        with self.assertRaises(ValueError):
            compare([a, a])
        b = dict(a, session='two', queues=dict(bcs0=1), ring=dict(run_overlap=16))
        r = compare([a, b])
        self.assertEqual(r['queue_differences'], ['bcs0'])
        self.assertEqual(r['pre_wake_differences'], [])
        self.assertEqual(r['enabled_censuses'], 1)
        self.assertFalse(r['mapping_allowed'] or r['firmware_excluded'])
        self.assertEqual(compare([a, dict(b, pre_wake=dict(gt=2))])['pre_wake_differences'], ['gt'])
