import unittest

import test_hardware_cpu_load
from cpu_capture_format import compact_legacy
from pro121_hlt import audit


class DesktopAudit(unittest.TestCase):
    def setUp(self):
        fixture = test_hardware_cpu_load.LoadCaptureTests().prereq_fixture()
        rows = [line for line in fixture.splitlines() if line.startswith(
            ('cpu-idle-', 'cpu-load-power:', 'cpu-load-idle:'))]
        text = '\n'.join(rows) + '\n'
        text = text.replace('supported=1023 valid=1023', 'supported=127 valid=127')
        text = text.replace('nominal_mhz=2500', 'package_mw=1000 active_mhz=2500 nominal_mhz=2500 package_uj=1000000')
        self.text = compact_legacy(text)

    def test_desktop(self):
        result = audit(self.text, 10000000, 40000000)
        self.assertEqual(result['hlt']['enters'], 2000)
        self.assertEqual(result['hlt']['returns'], 2000)
        self.assertEqual(result['prerequisites']['topology']['logical_per_core'], 2)
        self.assertEqual(result['power']['average_package_mw'], 1000)
        self.assertEqual(result['power']['covered_us'], result['hlt']['covered_us'])
        self.assertFalse(result['hlt']['firmware_changed'])

    def test_refusal(self):
        for old, new in [('epoch=1 max=', 'epoch=2 max='), ('overflow=0', 'overflow=1'),
                         ('cpu-e2: i=1 ', 'cpu-e2: i=0 '), ('policy_writes=0', 'policy_writes=1'),
                         ('cpu-p2: i=1 v=2,3', 'cpu-p2: i=1 v=2,7'),
                         ('cpu-idle-prereq:', 'cpu-mwait:')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                audit(self.text.replace(old, new), 10000000, 40000000)
        with self.assertRaises(ValueError):
            audit(self.text, 10000000, 16000000)
