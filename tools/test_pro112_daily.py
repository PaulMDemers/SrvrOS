import unittest
from pro112_daily import analyze

TRACE = """pro112-desktop: frames=1201 drops=2
pro112-ring: mode=0 probes=0 served=0
pro112-ring: mode=1 probes=2000 served=20 other=3 max_us=17
pro112-hubpair: mode=0
pro112-hubpair: mode=1 pairs=1 quiet=1 hub=2 ep0=3 transfers=3
pro112-gain: v=1 service=continuous speed=3 acceleration=0
pro112-daily: v=1 bins=11 span_us=600000000 errors=0 profile_changes=0
"""
TRACE += ''.join(f'pro112-minute: i={i} frames={120 if i<10 else 1} reports=2 inline=1 scans=2 large=0\n'
                 for i in range(11))
TRACE += 'pro112-daily: end\n'
TRACE += ''.join('desktop-bundle: launched id=srvros.' + app + '\n' for app in ('text','help','files'))


class Daily(unittest.TestCase):
    def test_goals(self):
        self.assertTrue(analyze(TRACE)['complete'])
        self.assertFalse(analyze(TRACE.replace('drops=2', 'drops=0'))['complete'])

    def test_reject(self):
        for key in ('i=3', 'frames=1201', 'probes=0', 'profile_changes=0', 'inline=1'):
            with self.subTest(key=key), self.assertRaises(ValueError):
                analyze(TRACE.replace(key, key + '9', 1))
        with self.assertRaises(ValueError):
            analyze(TRACE.split('pro112-daily: end')[0])

    def test_accelerated_and_mixed(self):
        accelerated = (TRACE.replace('v=1', 'v=2').replace('acceleration=0', 'acceleration=1')
                       .replace('profile_changes', 'off_profile_reports'))
        self.assertTrue(analyze(accelerated)['complete'])
        for trace, key in ((TRACE, 'profile_changes'), (accelerated, 'off_profile_reports')):
            changed = trace.replace(key + '=0', key + '=10')
            with self.assertRaises(ValueError):
                analyze(changed)
            result = analyze(changed, mixed=True)
            self.assertFalse(result['complete'])
            self.assertEqual(result['off_profile_reports'], 10)
            with self.assertRaises(ValueError):
                analyze(trace.replace(key + '=0', key + '=500'), mixed=True)
