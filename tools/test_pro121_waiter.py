import unittest

from pro121_waiter import simulate


class WaiterTest(unittest.TestCase):
    def setUp(self):
        self.gate = dict(initial_owner='initial_owner', entry_to_release_us=100,
                         release_to_desktop_selection_us=1009,
                         reacquisitions_before_selection=18,
                         edges=[dict(event='entry', depth=6, owner_syscall=33),
                                dict(event='release', depth=0, tsc=100, offset_us=100),
                                dict(event='acquire', tsc=114, offset_us=114)])
        self.read = dict(first_workspace=True, incoming=True, spans_copy=True,
                         actor='initial_owner', depth=6, syscall=33, end_us=95, bytes=512)
        self.wake = dict(tsc=101, desktop_registered=False)
        self.first = dict(tsc=102, after_release_us=2, scan_us=.2, depth=0,
                          desktop_registered=False, actor='original_owner', syscall=33,
                          eligible=True, peers_ahead=1, target='other')
        self.second = dict(self.first, tsc=106, after_release_us=6, actor='other',
                           syscall=171, peers_ahead=0, target='none')

    def run_trace(self, *calls):
        return simulate(self.gate, dict(wake=self.wake, calls=calls),
                        dict(transfers=[self.read]))

    def test_preserve_peer_and_stop_at_divergence(self):
        report = self.run_trace(self.first, self.second, dict(tsc=110))
        self.assertEqual([d['simulated'] for d in report['decisions']], ['other', 'desktop'])
        self.assertEqual(report['changed_at_us'], 6)

    def test_no_grant_at_wake_or_after_reacquisition(self):
        self.assertIsNone(self.run_trace()['changed_at_us'])
        self.second.update(tsc=115, after_release_us=15)
        self.assertIsNone(self.run_trace(self.first, self.second)['changed_at_us'])

    def test_ineligible_caller(self):
        self.second.update(eligible=False)
        self.assertIsNone(self.run_trace(self.second)['changed_at_us'])

    def test_reject_wrong_baseline(self):
        for record, key in [(self.read, 'spans_copy'), (self.wake, 'desktop_registered'),
                            (self.second, 'desktop_registered')]:
            record[key] = not record[key]
            with self.assertRaises(ValueError):
                self.run_trace(self.second)
            record[key] = not record[key]
