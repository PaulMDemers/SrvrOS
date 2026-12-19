"""Host-only cross-checks for the Pro v2 graphics decode bounds."""
import unittest

from pro121_efi_continuity import decode_coverage, slot_coverage


class DecodeCoverage(unittest.TestCase):
    def test_minimum_aperture(self):
        report = decode_coverage()
        self.assertEqual(report['candidates'], 51)
        self.assertEqual(report['candidates_inside_min_aperture'], 51)
        self.assertEqual(report['common_gpu_pages'], [11904, 12864])
        self.assertEqual(report['linear_primary_aliases_at_minimum'], 16385)
        self.assertEqual(report['ggtt_pages_requiring_integrity'], 2048)
        self.assertFalse(report['aperture_size_observed'])
        self.assertFalse(report['iobar_base_observed'])
        self.assertFalse(report['selective_protection_proven'])

    def test_all_slots_against_individual_entries(self):
        for first in range(8704, 11905, 64):
            with self.subTest(first=first):
                s = slot_coverage(first)
                self.assertEqual(s['stolen'], [first + 1, first + 4161])
                pages = {i * 8 // 4096 for i in range(first, first + 4160)}
                self.assertEqual(pages, set(range(*s['table_pages'])))
                self.assertEqual(len(pages), 9)
                self.assertEqual(s['extra_entries'], 448)
                self.assertEqual(s['ring_entries'], sum(i // 512 in pages for i in range(16111, 16127)))
                self.assertEqual(s['primary_alias_entries'], int(16383 // 512 in pages))
                for mib in (128, 256, 512, 1024, 2048, 4096):
                    self.assertLessEqual(s['gpu'][1] * 4096, mib << 20)

    def test_boundary_sharing(self):
        report = decode_coverage()
        self.assertEqual(report['selected']['table_pages'], [17, 26])
        self.assertEqual(report['table_cover_with_ring'], [11776, 11840, 11904])
        self.assertEqual(report['table_cover_with_primary_alias'], report['table_cover_with_ring'])
        for first in (8640, 8705, 11968, 16111):
            with self.assertRaises(ValueError):
                slot_coverage(first)
