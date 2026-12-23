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

    def test_peer_interval_requires_exact_order(self):
        rows = list(report.PAIR_ORDER)
        for i, times in enumerate(['begin=10 end=20', 'begin=100 end=110']):
            pos = rows.index(f'pro121-cache: checkpoint={i} ')
            rows[pos] += 'bits=39 ' + times
        self.assertEqual(report.pair_interval('\n'.join(rows)), 80)
        for i in range(len(rows)):
            for change in ([], [rows[i], rows[i]]):
                with self.assertRaises(ValueError):
                    report.pair_interval('\n'.join(rows[:i] + change + rows[i+1:]))
        for i in range(len(rows)-1):
            changed = rows.copy()
            changed[i], changed[i+1] = rows[i+1], rows[i]
            with self.assertRaises(ValueError):
                report.pair_interval('\n'.join(changed))
        with self.assertRaisesRegex(ValueError, 'census times'):
            report.pair_interval('\n'.join(rows).replace('begin=100', 'begin=19'))

    def test_peer_samples_supply_no_exclusion(self):
        gpu = dict(bus_master=1, pending=0, asls_nonzero=1, swsci_nonzero=1,
                   hardware_owner=False, ggtt_writes=0)
        dma = dict(domain_verified=False, translation=False, live_allowed=False,
                   audit=dict(quiescence_verified=False))
        with patch.object(report, 'pair_interval', return_value=885467), \
                patch.object(report, 'pro121_page', return_value=gpu), \
                patch.object(report, 'inventory', return_value=dma), \
                patch.object(report, 'coverage', return_value={}):
            result = report.peer_evidence('sample', 'test')
            self.assertFalse(result['dma_exclusion_proven'] or result['firmware_exclusion_proven'])
            self.assertEqual(result['dma_samples_during_pair'], 0)
            for fields, key in [(gpu, k) for k in gpu] + [(dma, k) for k in dma if k != 'audit'] + [
                    (dma['audit'], 'quiescence_verified')]:
                with self.subTest(key=key), patch.dict(fields, {key: not fields[key]}), \
                        self.assertRaisesRegex(ValueError, 'peer profile'):
                    report.peer_evidence('sample', 'test')

    def test_duplicate_boot_or_session(self):
        first = (self.session, 'a', self.logs, {})
        for other in [(self.session, 'b', self.logs, {}), ('other', 'a', self.logs, {})]:
            with patch.object(report, 'archive', side_effect=[first, other]), \
                    patch.object(report, 'desktop_evidence', return_value={}), \
                    self.assertRaisesRegex(ValueError, 'repeated boot or session'):
                report.audit(None)


if __name__ == '__main__':
    unittest.main()
