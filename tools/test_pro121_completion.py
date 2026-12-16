"""Run each synthetic boot separately and parse the real adapter's output."""
import os
from pathlib import Path
import subprocess
import unittest

from hardware_boot import limine_config
from intel_display_capture import pro121_wake, pro121_retirement, pro121_traffic


class ProCompletion(unittest.TestCase):
    def test_adapter(self):
        exe = 'pro121-wake-adapter' + ('.exe' if os.name == 'nt' else '')
        path = Path(__file__).resolve().parents[1] / 'build' / 'tests' / exe
        cfg = limine_config('a'*16, 'ram-usb-v1-pro121-wake-desktop-8adf57e0')
        cmd = cfg.split('cmdline: ')[1].splitlines()[0]
        for case in range(15):
            with self.subTest(case=case):
                text = subprocess.check_output([str(path), str(case)], input=cmd+'\n',
                                               text=True, env=dict(os.environ, PRO121_REPORT='1'))
                if case not in (0, 13):
                    with self.assertRaises(ValueError):
                        pro121_retirement(text, pro121_wake(text))
                    continue
                result = pro121_retirement(text, pro121_wake(text))
                self.assertEqual(result['transactions_pending'], [case == 13]*2)
                self.assertEqual(result['tlb_pending'], 4 if case else 0)
                self.assertEqual(result['flip_wait'], 16 if case else 0)
                self.assertEqual(result['mismatch'], 1 if case else 0)
                self.assertFalse(result['mapping_allowed'] or result['invalidation_issued'])

                traffic=pro121_traffic(text)
                self.assertTrue(traffic['stable'])
                self.assertFalse(traffic['traffic_held'] or traffic['mapping_allowed'])
                for row in traffic['samples']:
                    for key in ('arbiter_open','engines_open','widi_open','gam_idle'):
                        self.assertEqual(row[key],case==13)
                    self.assertEqual(row['slice_mask'],3 if case else 0)
                    self.assertFalse(row['reset_overlap'])
                for old,new in [('words=23','words=22'),('requests=0','requests=1'),
                                ('first=5','first=0'),('first=20 data=','first=20 data=4294967295,')]:
                    with self.assertRaises(ValueError):
                        pro121_traffic(text.replace(old,new,1))
                if case==13:
                    changed=pro121_traffic(text.replace('first=0 data=95,95,0,','first=0 data=95,95,4,',1))
                    self.assertFalse(changed['stable'])
                    self.assertTrue(changed['samples'][0]['reset_overlap'])
