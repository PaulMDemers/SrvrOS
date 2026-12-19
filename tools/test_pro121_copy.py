import unittest

from pro121_copy import measure


def fixture():
    lines = ['pro121-cycle: Help rendered, waiting 15 seconds']
    for n in range(24):
        size = [3072, 3072, 6291456, 16384000][n % 4]
        lines.append(f'pro121-copy: n={n} kind={n%4} bytes={size} start={100000+n*400000} '
                     'copy=100 fence=2 clock=1 wait=500 blocked=475 ready=20 max=15 '
                     'dispatch=2 late=0 copy_ready=0 copy_dispatch=0')
    lines.extend(['pro121-cycle: requesting normal exit ready=1 dwell_us=15000001',
                  'deskd: exited frames=5 fb_bytes=123',
                  'pro121-cycle: desktop_returned=1 status=0 safe=1',
                  'pro121-power: quiesced=1',
                  'pro121-cycle: saving diagnostics desktop_ok=1 cleanup_ok=1'])
    return '\n'.join(lines)


class CopyTests(unittest.TestCase):
    def test_complete(self):
        result = measure(fixture())
        self.assertEqual(result['cases']['cursor']['ordered']['median'], 102)
        self.assertEqual(result['longest_ready_us'], 15)
        self.assertEqual(result['wait_samples_with_dispatch'], 24)
        for k in ('visible_completion_measured', 'hard_bound_established',
                  'native_retirement_allowed', 'native_vtd_allowed'):
            self.assertIs(result[k], False)

    def test_incomplete(self):
        for old, new in [('n=1 ', 'n=0 '), ('bytes=3072', 'bytes=4096'),
                         ('start=500000', 'start=100001'), ('ready=20', 'ready=26'),
                         ('dispatch=2', 'dispatch=0'), ('status=0', 'status=1'),
                         ('pro121-copy:', 'lost:')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                measure(fixture().replace(old, new, 1))

    def test_no_dispatch(self):
        result = measure(fixture().replace('ready=20 max=15 dispatch=2', 'ready=0 max=0 dispatch=0'))
        self.assertIsNone(result['longest_ready_us'])
