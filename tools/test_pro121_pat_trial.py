"""Synthetic PAT access faults and strict replay without physical hardware."""
import os
import subprocess
import unittest

from pro121_pat_trial import VERSION, boot, observation

CMD = boot.limine_config('0123456789abcdef', VERSION).split('cmdline: ')[1].splitlines()[0]
DATA = dict(held_survey=dict(held_points_us=[1, 2, 110, 130, 211],
                             cache=dict(strict_uc_indices=[3], effective_uc_indices=[3])),
            blitter_sequence=dict(samples=[{}]*3+[dict(end_us=2)]),
            reset_controls=dict(end_us=45), engine_timeline=dict(quiet=[dict(start_us=65)]))
LOG = """pro121-route: samples=3 released=1 wake_begin=100 wake_end=200
pro121-controls: pass=1 count=6
pro121-pat: views=2 windows=2 reads=8 refused=0 complete=1 index=3 writes=0 grants=0
pro121-pat: n=0 begin=104 end=109 low=657671 high=992680715 high2=992680715 low2=657671
pro121-pat: n=1 begin=146 end=158 low=657671 high=992680715 high2=992680715 low2=657671
pro121-time: samples=6 complete=1"""


class Pat(unittest.TestCase):
    def test_adapter(self):
        for state in (16, 17):
            for cut in range(18):
                with self.subTest(state=state, cut=cut):
                    result = subprocess.run([str(boot.ROOT/'build/tests/pro121-pat-adapter'), str(100*cut+state)],
                                            input=CMD+'\n', text=True, check=True, env=dict(os.environ, PRO121_REPORT='1'),
                                            stdout=subprocess.PIPE, timeout=30)
                    if not cut:
                        self.assertIn('pro121-pat: views=2 windows=2 reads=8 refused=0 complete=1', result.stdout)
                    else:
                        self.assertNotIn('pro121-pat: views=2 windows=2 reads=8 refused=0 complete=1', result.stdout)

    def test_decode(self):
        report = observation(LOG, DATA)
        self.assertEqual([v['raw'] for v in report['entries']], [7, 9, 10, 0, 11, 27, 43, 59])
        self.assertEqual([v['type'] for v in report['entries'][:4]], ['WB', 'WC', 'WT', 'UC'])
        self.assertFalse(report['atomic'] or report['visibility_proven'] or report['ggtt_selection_verified'])
        self.assertEqual(report['grants'], 0)
        self.assertIn('srvros.pro121-held=readers srvros.pro121-pat=observe srvros.pro121-cycle=auto', CMD)
        self.assertNotIn('pro121-pat', boot.limine_config('0123456789abcdef', boot.PRO121_HELD_VERSION))

    def test_reject(self):
        for old, new in [('views=2', 'views=1'), ('index=3', 'index=2'), ('writes=0', 'writes=1'),
                         ('reads=8', 'reads=7'), ('low2=657671', 'low2=0'), ('high2=992680715', 'high2=0'),
                         ('begin=146', 'begin=144'), ('end=158', 'end=166'), ('end=109', 'end=111'),
                         ('begin=104', 'begin=101'), ('n=0', 'n=1'), ('grants=0', 'grants=1')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                observation(LOG.replace(old, new, 1), DATA)
        for bad in ['0', '64', '4294967296', '4294967295']:
            with self.assertRaises(ValueError):
                observation(LOG.replace('657671', bad).replace('992680715', bad), DATA)
        with self.assertRaises(ValueError):
            observation(LOG.replace('657671', '1', 2), DATA)
        for row in LOG.splitlines():
            with self.assertRaises(ValueError):
                observation(LOG.replace(row, ''), DATA)
        with self.assertRaises(ValueError):
            observation(LOG+'\n'+LOG.splitlines()[3], DATA)


if __name__ == '__main__':
    unittest.main()
