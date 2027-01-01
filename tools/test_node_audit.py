import socket
import unittest
from unittest.mock import Mock

import node_audit as audit


class NodeAudit(unittest.TestCase):
    def test_receipt_matches_launched_pid_and_ignores_command_echo(self):
        serial = Mock()
        serial.recv.side_effect = [
            b'srv> run /fat/bin/node script\r\nrun: entering pid=3 /fat/bin/node\r\n',
            b'AUDIT ready\r\nrun: pid=4 exited status=0\r\n',
            socket.timeout(), b'run: pid=3 exited status=', b'1\r\nsrv> ']
        result, log = audit.execute(serial, 'script', 3)
        self.assertEqual(result['exit'], 1)
        self.assertLessEqual(result['ready_ms'], result['wall_ms'])
        self.assertTrue(log.startswith('run: entering'))
        self.assertEqual(audit.outcome(result['exit'], log), 'fail')

    def test_exit_skip_and_timeout_are_distinct(self):
        self.assertEqual(audit.outcome(0, '1..0 # Skipped: missing ICU'), 'skip')
        self.assertEqual(audit.outcome(1, '1..0 # Skipped: missing ICU'), 'fail')
        self.assertEqual(audit.outcome(0, 'not ok 1 - sample'), 'fail')
        self.assertEqual(audit.outcome(None, 'ok 1'), 'timeout')
        self.assertEqual(audit.outcome(0, 'ok 1'), 'pass')

    def test_partial_skip_requires_success_and_is_regression_checked(self):
        line = '1..0 # Skipped: udp6 part of test, because no IPv6 support'
        self.assertEqual(audit.outcome(0, line), 'partial')
        self.assertEqual(audit.outcome(1, line), 'fail')
        before = {'udp': {'status': 'partial'}}
        self.assertEqual(audit.regressions(before, {'udp': {'status': 'fail'}}), ['udp'])
        self.assertFalse(audit.regressions(before, {'udp': {'status': 'pass'}}))

    def test_combined_manifest_preserves_all_groups(self):
        original = audit.selected_cases('parallel')
        extra = audit.selected_cases('platform')
        self.assertTrue(original and extra)
        self.assertFalse(set(original) & set(extra))
        ipv6 = audit.selected_cases('ipv6')
        self.assertTrue(ipv6)
        self.assertEqual(audit.selected_cases('all'), original + extra + ipv6 +
                         audit.selected_cases('network') + audit.selected_cases('process') +
                         audit.selected_cases('files'))

    def test_regressions_include_missing_skipped_and_timed_out_files(self):
        previous = {name: {'status': 'pass'} for name in 'abcd'}
        current = {'a': {'status': 'pass'}, 'b': {'status': 'skip'}, 'c': {'status': 'timeout'}}
        self.assertEqual(audit.regressions(previous, current), ['b', 'c', 'd'])

    def test_performance_requires_every_sample(self):
        results = {f'bench-{n}': dict(ready_ms=n, sample=dict(metrics=dict(json_ms=n * 10)))
                   for n in [5, 2, 1, 4, 3]}
        self.assertEqual(audit.summarize(results)['json_ms'], dict(min=10, median=30, max=50))
        results.pop('bench-2')
        with self.assertRaises(RuntimeError):
            audit.summarize(results)
