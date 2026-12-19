import unittest

from pro121_defer import check


class DeferredBlitTest(unittest.TestCase):
    def setUp(self):
        events = [('entry','desktop',6), ('release','initial_owner',0),
                  ('select','desktop',0), ('acquire','desktop',1),
                  ('release','desktop',0), ('return','desktop',0)]
        edges = [dict(event=kind, actor=actor, depth=depth, tsc=10*i)
                 for i, (kind, actor, depth) in enumerate(events, 1)]
        self.gate = dict(initial_owner='initial_owner', edges=edges)
        self.wake = dict(desktop_registered=True, desktop_ready=True, tsc=25)
        self.record = [1, 1, 1, 35, 0]
        self.frame = [0, 41, 48, 1, 1, 0, 0, 267]

    def verify(self):
        return check(self.gate, self.wake, [self.record], self.frame, 1)

    def test_registered_wait(self):
        report = self.verify()
        self.assertEqual(report['entry_to_admission_us'], 25)
        self.assertEqual(report['release_to_selection_us'], 10)

    def test_free(self):
        self.gate['initial_owner'] = 'free'
        del self.gate['edges'][1:3]
        self.gate['edges'][0]['depth'] = 0
        self.record = [1, 1, 0, 0, 0]
        self.assertFalse(self.verify()['deferred'])
        self.record[3] = 35
        with self.assertRaises(ValueError):
            self.verify()

    def test_reject_inconsistent_wait(self):
        for row, field, value in [
            (self.wake, 'desktop_registered', False), (self.wake, 'desktop_ready', False),
            (self.record, 1, 2), (self.record, 2, 0), (self.record, 3, 29),
            (self.record, 3, 42), (self.record, 4, 1), (self.frame, 3, 0),
            (self.frame, 4, 2), (self.frame, 7, 0), (self.frame, 2, 51)
        ]:
            original = row[field]
            row[field] = value
            with self.subTest(field=field, value=value), self.assertRaises(ValueError):
                self.verify()
            row[field] = original
