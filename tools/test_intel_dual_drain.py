"""Exercise both native entry paths with the local Air DMAR fixture."""
import os
import re
import unittest
from pathlib import Path
from fixture_client import run

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / 'build/tests/intel-dual-drain'
DMAR = Path(os.environ.get('SRVROS_VTD_DMAR', ROOT / 'build/device-fixtures/macbookair7-2-dmar.bin'))


@unittest.skipUnless(DMAR.is_file(), 'Air7,2 DMAR capture required')
class DualDrain(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        os.environ['SRVROS_VTD_DMAR'] = str(DMAR.resolve())

    def case(self, mode):
        proc = run(BIN, mode)
        self.assertEqual(proc.returncode, 0, (mode, proc.stderr, proc.stdout[-400:]))
        line = next(s for s in proc.stdout.splitlines() if s.startswith('dual-fixture:'))
        return {k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', line)}

    def test_dual(self):
        for prefix in ('', 'entry-off-'):
            ok = self.case(prefix + 'report')
            self.assertEqual(ok, dict(reads=63, writes=1, graphics=1, checks=5, released=1))
            for mode in ('dual-root', 'dual-status', 'dual-fault', 'dual-irta',
                         'dual-granularity', 'dual-uncertain', 'dual-restart', 'dual-timeout',
                         'vtd-map:1', 'vtd-map:2', 'vtd-unmap:1', 'vtd-unmap:2',
                         'vtd-write-unknown:1', 'requester-none:2', 'late-peer'):
                with self.subTest(prefix=prefix, mode=mode):
                    bad = self.case(prefix + mode)
                    self.assertEqual(bad['released'], 0)
                    self.assertEqual(bad['graphics'], int(mode in (
                        'vtd-write-unknown:1', 'vtd-unmap:2', 'requester-none:2', 'late-peer')))
            for index in range(1, ok['reads'] + 1):
                with self.subTest(prefix=prefix, index=index):
                    bad = self.case(f'{prefix}dual-read:{index}')
                    self.assertEqual((bad['reads'], bad['graphics'], bad['released']), (index, 0, 0))
