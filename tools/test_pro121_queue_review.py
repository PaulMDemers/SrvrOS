"""No native logs or hardware needed for cross-boot comparison checks."""
import unittest

from pro121_queue_review import compare


class QueueReview(unittest.TestCase):
    def setUp(self):
        self.a = dict(session='a', boot='one', mapping='same', state='preserve_disabled',
                      reservation=[16111, 16127], queue_samples=5, grants=0, open_obligations=255,
                      readers_retired=False, firmware_excluded=False, peers_excluded=False,
                      mapping_allowed=False, retirement_allowed=False, dma=dict(translation=False))
        self.b = dict(self.a, session='b', boot='two', state='preserve_firmware')

    def test_equality_is_not_a_grant(self):
        for mapping in ('same', 'different'):
            result = compare([self.a, dict(self.b, mapping=mapping)])
            self.assertEqual(result['same_mapping_records'], mapping == 'same')
            self.assertEqual(result['simultaneous_spares'], 1)
            self.assertEqual(result['two_slot_shortfall'], 913)
            self.assertEqual(result['grants'], 0)

    def test_single_state_or_reused_boot(self):
        for key in ('state', 'boot', 'session'):
            with self.subTest(key=key), self.assertRaises(ValueError):
                compare([self.a, dict(self.b, **{key: self.a[key]})])

    def test_no_inferred_assurances(self):
        for key, value in dict(reservation=[16112, 16128], queue_samples=4, grants=1,
                               open_obligations=254, readers_retired=True, firmware_excluded=True,
                               peers_excluded=True, mapping_allowed=True, retirement_allowed=True,
                               dma=dict(translation=True)).items():
            for i in range(2):
                rows = [self.a, self.b]
                rows[i] = dict(rows[i], **{key: value})
                with self.subTest(key=key, boot=i), self.assertRaises(ValueError):
                    compare(rows)
