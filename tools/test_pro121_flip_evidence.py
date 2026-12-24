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

    def test_retired_shadow_does_not_retire_readers(self):
        header = 'pro121-private: begin unbound RAM'
        scans = ['pro121-scan-end: checkpoint=0 views=1 completed=1 phase=3 ok=1',
                 'pro121-scan-end: checkpoint=1 views=1 completed=2 phase=6 ok=1']
        release = ['pro121-pair: ram_model=1 first=65536 second=69760 pages=4160 mapped=8320 '
                   'checked=8320 restored=8320 retired=1 gpu_writes=0 hardware_owner=0 flips=0',
                   'pro121-private: phase=6 reason=0 created=6 scans=2 verified=6 released=6 '
                   'fenced=1 bound=0 gpu_writes=0 ownership=ram-only']
        gt = ['pro121-gt: enter quiet=1',
              'pro121-retire: samples=2 reads=92 reason=0 complete=1 drift=0 open=255 '
              'retired=0 tlb_writes=0 sa_writes=0 grant=0']
        rows = [header, *scans, *release, *gt]
        fourth = report.slot_evidence('\n'.join(rows), 'fourth')
        runs = [f'pro121-cache: run={i} pages={n} leaves=1 sizes=4 nx=0 index=0 checks=1 wb=1 unique=1'
                for i, n in enumerate([1400, 1400, 1360] * 2)]
        cache = [header, *runs, scans[0], *runs, scans[1], *release,
                 'pro121-cache: result=1 ring=1 sealed=1 wake=0 writes=0 grants=0']
        both = report.slot_evidence('\n'.join(cache), 'cache')
        for profile in ('publish', 'select', 'balance', 'paths', 'hybrid', 'damage', 'shapes'):
            self.assertEqual(report.slot_evidence('\n'.join(cache), profile), both)
        self.assertEqual([s['cpu_wb_runs'] for s in both], [[0, 1, 2], [3, 4, 5]])
        self.assertEqual([s['retirement_samples_after_release'] for s in fourth], [2, 2])
        for slot in fourth+both:
            self.assertFalse(slot['device_visibility_proven'] or slot['reader_completion_proven'])
            self.assertEqual(slot['retirement_samples_while_held'], 0)
        start = 'pro121-held: begin holds=6 loans=2 pages=8320 bound=0'
        post = 'pro121-held: post=1 passes=2 maps=4136 retained=0 drift=0 hits=0'
        done = 'pro121-held: result=1 points=5 returned=6 ring=1 sealed=1 bound=0 retire=0 grants=0'
        pre = [header, *runs, scans[0], *runs, scans[1].replace('phase=6', 'phase=3'), start]
        held = [*pre, *gt, post, *runs, *release, done]
        slots = report.slot_evidence('\n'.join(held), 'held')
        self.assertEqual(len(slots), 2)
        for slot in slots:
            self.assertEqual(slot['cpu_wb_checkpoints'], 3)
            self.assertEqual(slot['retirement_samples_while_held'], 2)
            self.assertEqual(slot['retirement_samples_after_release'], 0)
            self.assertFalse(slot['device_visibility_proven'] or slot['reader_completion_proven'])
        for bad in [pre + release + gt + [post] + runs + [done], pre + [post] + gt + runs + release + [done],
                    pre + gt + [post] + runs[:-1] + release + [done], held[:-1], held + [done]]:
            with self.assertRaises(ValueError):
                report.slot_evidence('\n'.join(bad), 'held')
        for profile, bad in [('fourth', [header, *scans, *gt, *release]),
                             ('fourth', rows[:-1] + [gt[-1].replace('retired=0', 'retired=1')]),
                             ('cache', cache+gt), ('cache', cache[0:1]+cache[2:]),
                             ('cache', cache[:4]+[runs[0]]+cache[5:]),
                             ('cache', cache[:-1]+[cache[-1].replace('wake=0', 'wake=1')])]:
            with self.subTest(profile=profile), self.assertRaises(ValueError):
                report.slot_evidence('\n'.join(bad), profile)

    def held_sample(self):
        return dict(cache=dict(wb_pages=8320, elapsed_us=[1, 2, 3], strict_uc_indices=[3, 6, 7],
                               grants=0, gpu_visibility_verified=False, flip_allowed=False),
                    queue_policy=dict(state='preserve_disabled', mapping_allowed=False,
                                      retirement_allowed=False, firmware_excluded=False, peers_excluded=False),
                    private_walks=6, open_obligations=255, readers_retired=False,
                    continuous_exclusion_proven=False, gpu_visibility_verified=False, flip_allowed=False)

    def test_held_observation_never_grants_ownership(self):
        data = self.held_sample()
        with patch.object(report, 'held_replay', return_value=data):
            result = report.held_evidence(self.session, self.logs, 'test', {'held': data})
            self.assertTrue(result['same_allocation_generation'])
            with self.assertRaisesRegex(ValueError, 'receipt'):
                report.held_evidence(self.session, self.logs, 'test', {'held': {}})
            for target, key, value in [(data, 'open_obligations', 0), (data, 'readers_retired', True),
                                       (data, 'private_walks', 4), (data, 'continuous_exclusion_proven', True),
                                       (data['cache'], 'gpu_visibility_verified', True),
                                       (data['queue_policy'], 'mapping_allowed', True)]:
                with patch.dict(target, {key: value}), self.assertRaisesRegex(ValueError, 'contract'):
                    report.held_evidence(self.session, self.logs, 'test', {'held': data})

    def test_default_table_cannot_prove_scanout_policy(self):
        windows = [dict(begin=t, end=t+5, low=0x03030303, high=0x03030303) for t in (10, 100)]
        entries = [dict(index=i, raw=3, type='WB', target_bits=0, age_bits=0) for i in range(8)]
        table = dict(entries=entries, windows=windows, cpu_index=3, reads=8, writes=0, grants=0,
                     atomic=False, ggtt_selection_verified=False, visibility_proven=False)
        data = dict(self.held_sample(), pat=table)
        args = (self.session, self.logs, 'test', {'pat': data})
        with patch.object(report, 'held_replay', return_value=data) as replay:
            evidence = report.held_evidence(*args, pat=True)
            replay.assert_called_once_with(*args[:3], pat=True)
            self.assertEqual(evidence['burst_us'], [5, 5])
            self.assertEqual(evidence['unobserved_us'], 85)
            self.assertFalse(evidence['flip_allowed'])
            with self.assertRaisesRegex(ValueError, 'receipt'):
                report.held_evidence(*args)
            for key, value in [('entries', entries[:-1]), ('windows', windows[:1]), ('cpu_index', 2),
                               ('reads', 4), ('writes', 1), ('grants', 1), ('atomic', True),
                               ('visibility_proven', True), ('ggtt_selection_verified', True)]:
                with self.subTest(key=key), patch.dict(table, {key: value}), self.assertRaisesRegex(
                        ValueError, 'graphics PAT'):
                    report.held_evidence(*args, pat=True)
            for w in windows:
                for half in ('low', 'high'):
                    with patch.dict(w, {half: 0}), self.assertRaisesRegex(ValueError, 'graphics PAT'):
                        report.held_evidence(*args, pat=True)

    def test_duplicate_boot_or_session(self):
        first = (self.session, 'a', self.logs, {})
        for other in [(self.session, 'b', self.logs, {}), ('other', 'a', self.logs, {})]:
            with patch.object(report, 'archive', side_effect=[first, other]), \
                    patch.object(report, 'desktop_evidence', return_value={}), \
                    patch.object(report, 'slot_evidence', return_value=[]), \
                    self.assertRaisesRegex(ValueError, 'repeated boot or session'):
                report.audit(None)


if __name__ == '__main__':
    unittest.main()
