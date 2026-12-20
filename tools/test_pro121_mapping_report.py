"""Replay and corrupt the cumulative VM logs without changing their lengths."""
from pathlib import Path
import os
import re
import unittest

from pro121_mapping_report import FILES, replay


class MappingReport(unittest.TestCase):
    directory = Path(os.getenv('PRO121_VM_DIRECTORY', 'build/pro121-map'))

    def setUp(self):
        self.session = (self.directory / 'first').read_text()
        self.logs = {name: (self.directory / name).read_bytes() for name in FILES}

    def check_logs(self, logs):
        return replay(self.session, logs, '0000000000000001', True)

    def test_replay(self):
        stages = self.check_logs(self.logs)
        self.assertEqual(list(stages), ['preload', 'prestart', 'kernel'])
        self.assertEqual(stages['preload'], stages['prestart'])
        if os.getenv('PRO121_VM_MODE_CHANGE') == '1':
            self.assertEqual(stages['kernel']['display'][1:3], ('1024', '768'))
            self.assertNotEqual(stages['kernel']['display'], stages['prestart']['display'])

    def test_refusals(self):
        for field in (b'frame=', b'ring=', b'loaded=', b'prepared=', b'observed='):
            with self.subTest(field=field):
                pattern = field + rb'[0-9a-f]+'
                logs = {name: re.sub(pattern, lambda m: field + b'0' * (len(m[0])-len(field)), data, count=1)
                        for name, data in self.logs.items()}
                with self.assertRaises(ValueError):
                    self.check_logs(logs)
        for field in (b'stage=prestart', b'stage=kernel', b'pro121-map:'):
            with self.subTest(field=field):
                with self.assertRaises(ValueError):
                    self.check_logs({k: v.replace(field, b'x'*len(field), 1) for k, v in self.logs.items()})
        with self.assertRaises(ValueError):
            replay(self.session, self.logs, '0000000000000002', True)
        with self.assertRaises(ValueError):
            replay(self.session, self.logs, '0000000000000001', False)


if __name__ == '__main__':
    unittest.main()
