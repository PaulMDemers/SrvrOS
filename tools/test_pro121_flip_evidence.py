"""Host-only checks for the private-pair hardware evidence review."""
from hashlib import sha256
import unittest
from unittest.mock import patch

import pro121_flip_evidence as report


class ArchiveTests(unittest.TestCase):
    def setUp(self):
        self.session = 'session-0000000000000001-00'
        self.logs = {}
        data = f'workspace-log: directory=/work/srvros-work/Logs/{self.session}\n'.encode()
        for i, name in enumerate(report.FILES):
            data += f'event {i}\n'.encode()
            data += (f'workspace-log: snapshot={name} monotonic_us={i+1} '
                     f'total_before={len(data)} tail_limit=4096\n').encode()
            self.logs[name] = data
        self.digest = sha256(data).hexdigest()

    def validate(self, bad_manifest=False):
        hashes = {f'srvros-work/Logs/{self.session}/{k}': sha256(v).hexdigest()
                  for k, v in self.logs.items()}
        if bad_manifest:
            hashes[f'srvros-work/Logs/{self.session}/session-a.log'] = '0'*64
        report.validate_logs(self.session, self.logs, hashes, '0123456789abcdef', self.digest)

    def test_complete_but_changed_manifest(self):
        self.validate()
        with self.assertRaisesRegex(ValueError, 'changed session-a'):
            self.validate(bad_manifest=True)

    def test_rehashed_changed_exit(self):
        self.logs['exit.log'] = self.logs['exit.log'].replace(b'event 2', b'event 9')
        with self.assertRaisesRegex(ValueError, 'unexpected archive'):
            self.validate()

    def test_session_swap(self):
        self.session = 'session-0000000000000002-00'
        with self.assertRaisesRegex(ValueError, 'unexpected archive'):
            self.validate()

    def test_truncated_intermediate_even_with_intact_exit(self):
        self.logs['session-a.log'] = self.logs['session-a.log'][:-2]
        with self.assertRaisesRegex(ValueError, 'incomplete snapshot'):
            self.validate()

    def test_mixed_prefix(self):
        self.logs['boot.log'] = self.logs['boot.log'].replace(b'event 0', b'event 9')
        with self.assertRaisesRegex(ValueError, 'inconsistent snapshot'):
            self.validate()

    def test_cache_checkpoints_cannot_grant_ownership(self):
        observed = dict(grants=0, gpu_visibility_verified=False, flip_allowed=False,
                        wb_pages=8320, strict_uc_indices=[3, 6, 7])
        with patch.object(report, 'cache_replay', return_value=observed):
            evidence = report.cache_evidence(self.session, self.logs, 'test', {'cache': observed})
            self.assertFalse(evidence['continuous_exclusion_proven'])
            with self.assertRaisesRegex(ValueError, 'receipt disagrees'):
                report.cache_evidence(self.session, self.logs, 'test', {'cache': {}})
        for key, value in [('grants', 1), ('gpu_visibility_verified', True), ('flip_allowed', True),
                           ('wb_pages', 4160), ('strict_uc_indices', [2, 3, 6, 7])]:
            changed = {**observed, key: value}
            with self.subTest(key=key), patch.object(report, 'cache_replay', return_value=changed), \
                    self.assertRaisesRegex(ValueError, 'unbound cache'):
                report.cache_evidence(self.session, self.logs, 'test', {'cache': changed})

    def test_duplicate_boot_or_session(self):
        first = (self.session, 'a', self.logs, {})
        for other in [(self.session, 'b', self.logs, {}), ('other', 'a', self.logs, {})]:
            with patch.object(report, 'archive', side_effect=[first, other]), \
                    patch.object(report, 'desktop_evidence', return_value={}), \
                    self.assertRaisesRegex(ValueError, 'repeated boot or session'):
                report.audit(None)


if __name__ == '__main__':
    unittest.main()
