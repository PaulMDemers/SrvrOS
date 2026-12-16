import unittest

from pro112_gt import observations
from pro112_ecam import check_return


class GT(unittest.TestCase):
    def test_unattended_exit(self):
        marker = 'pro112-gt-auto: desktop=0 saving=1\n'
        skipped = 'retina-trial: desktop returned=0\n'
        attended = 'retina-trial: desktop returned=1\n'
        check_return(attended)
        check_return(marker+skipped, automatic_gt=True)
        for log in (skipped, marker+skipped, marker+attended):
            with self.assertRaises(ValueError):
                check_return(log)
        for log in (skipped, attended, marker+attended, skipped+marker, marker*2+skipped):
            with self.assertRaises(ValueError):
                check_return(log, automatic_gt=True)

    def test_observations(self):
        sample = ('pro112-gt: phase={} status=1 maps=4 reads=4 request=0x0000000000000000 '
                  'ack=0x0000000000000000 asls=0x000000007fa00190 swsci=0x0000000000008000 '
                  'begin={} end={}\n')
        log = (sample.format(0, 1, 50)+'pro112-bind: v=1\npro112-pattern: phase=fill\n'+
               sample.format(1, 300, 400)+'pro112-gt-end: v=1 stable=1 retired=8 nvs=1 '
               'retained=0 engine_reads=0 writes=0 ownership=0\n')
        catalog = [(0x7fa00000, 12288, 3)]
        self.assertTrue(observations(log, log, catalog)['quiet_samples'])
        busy = log.replace('ack=0x0000000000000000', 'ack=0x0000000000000001')
        self.assertFalse(observations(busy, busy, catalog)['quiet_samples'])
        for old, new in [('retired=8', 'retired=7'), ('engine_reads=0', 'engine_reads=1'),
                         ('begin=300', 'begin=49'), ('8000 ', '8001 '), ('maps=4', 'maps=5'),
                         ('nvs=1', 'nvs=0'), ('writes=0', 'writes=1')]:
            bad = log.replace(old, new, 1)
            with self.assertRaises(ValueError):
                observations(bad, bad, catalog)
        with self.assertRaises(ValueError):
            observations(log, busy, catalog)
        with self.assertRaises(ValueError):
            observations(log, log, [(0x7fa00000, 8192, 3)])
