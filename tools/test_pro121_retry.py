from pathlib import Path
import os
import subprocess
import tempfile
import unittest

from pro121_retry import retry_report


class Retry(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as temp:
            exe = Path(temp)/'pairs'
            subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
                            '-Ishared/include','-Iuserspace/widgets/include','-idirafter','userspace/lib/include',
                            'tools/test_pro121_retry.c','-o',exe],check=True,cwd=Path(__file__).resolve().parents[1])
            log = subprocess.check_output([exe],text=True)
        cls.receipt = ('pro121-cycle: interactive Help x=32 y=64 width=762\n' +
            ''.join(f'pro121-motion-phase: {i+1} elapsed={4000000+i*10000000}\n' for i in range(5)) +
            'pro121-cycle: requesting normal exit ready=1 dwell_us=47000000\n' + log +
            'deskd: exited frames=10 ok\npro121-scan-check: active=1 valid=1 clean=1\n'
            'pro121-cycle: desktop_returned=1 status=0 safe=1\npro121-power: quiesced=1\n'
            'pro121-cycle: saving diagnostics desktop_ok=1 cleanup_ok=1\n')

    def test_paired(self):
        r = retry_report(self.receipt)
        self.assertEqual([p['outcome'] for p in r['pairs']],
                         ['recovered','damage_decisive','original_also_missed'])
        self.assertEqual(r['pairs'][0]['gap'],10000)
        self.assertEqual(r['pairs'][2]['spans']['work']['elapsed'],1650)
        self.assertEqual(r['pairs'][1]['spans']['compose']['residual'],1500)
        self.assertEqual(r['pairs'][0]['spans']['sleep']['ready'],125)

    def test_rejections(self):
        for a,b in [('dropped=0','dropped=1'),('pending=0','pending=1'),(' 3321 ',' 3322 '),
                    ('7800 125','8000 125'),(' 1327 ',' 1450 '),('count=3','count=2'),
                    ('pro121-retry: 1 ','pro121-retry: 0 '),('gap_sum=31250','gap_sum=31251')]:
            with self.subTest(a=a):
                bad = self.receipt.replace(a,b)
                self.assertNotEqual(bad,self.receipt)
                with self.assertRaises(ValueError):
                    retry_report(bad)
