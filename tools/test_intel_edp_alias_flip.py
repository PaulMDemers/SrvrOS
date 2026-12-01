import unittest

import hardware_boot
from intel_edp_alias_flip import (
    ADMISSION, ADMISSION_FIELDS, FIELDS, LOWER, PRIVATE, ROUND, ROUND_FIELDS,
    ROW, SERIES, checkpoint, recipe, result,
)


class AliasFlipTests(unittest.TestCase):
    def receipt(self, passes=True, **overrides):
        row = dict.fromkeys(FIELDS, 0)
        row.update(stage=1, pages=1484, base=0x10000000)
        if passes:
            row.update(stage=7, trial=5, complete=1, vectors=7, first_pte=0x8c001001,
                       forward=1, back=1, restored=1, start_frame=0xffffffff, next_frame=0,
                       back_start=4, back_frame=5, start_crc=1, next_crc=2, back_crc=1)
        row.update(overrides)
        marker = 'yes' if passes else 'NO'
        return ROW + '1 ' + ' '.join(f'{key}={row[key]:#x}' for key in FIELDS) + f'\nlaptop-capture: completed={marker}\n'

    def test_native_receipt_checks_latches_and_restored_image(self):
        self.assertTrue(result(self.receipt())['diagnostic_complete'])
        for change in (dict(pte_writes=1), dict(back=0), dict(next_crc=1), dict(back_crc=3),
                       dict(start_frame=0), dict(retained=1), dict(vectors=6)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                result(self.receipt(**change))

    def series_receipt(self):
        rows = [SERIES + '1 target=4 started=4 completed=4']
        for n in range(4):
            frame = (0xffffffe0 + n * 8) & 0xffffffff
            row = dict(n=n, begin=100 + 30*n, end=120 + 30*n, trial=5, vectors=6, passed=1,
                       forward=1, back=1, restored=1, start_frame=frame, next_frame=frame+1,
                       back_start=frame+4, back_frame=frame+5, start_crc=1, next_crc=2, back_crc=1)
            rows.append(ROUND + '1 ' + ' '.join(f'{key}={row[key]}' for key in ROUND_FIELDS))
        fields = {key: row[key] for key in ('start_frame', 'next_frame', 'back_start', 'back_frame')}
        return self.receipt(vectors=25, **fields).replace(ROW + '1 ', ROW + '2 ') + '\n'.join(rows) + '\n'

    def test_four_rounds_require_distinct_timelines_and_stable_crcs(self):
        transcript = self.series_receipt()
        self.assertTrue(result(transcript)['complete'])
        self.assertEqual(result(transcript)['alias_flip_series']['completed'], 4)
        for old, new in (('completed=4', 'completed=3'), ('n=1 begin=130', 'n=1 begin=111'),
                         ('next_crc=2 back_crc=1 restored=1', 'next_crc=3 back_crc=1 restored=1'),
                         ('n=2 begin=160', 'n=1 begin=160'), ('vectors=6', 'vectors=5'),
                         (ROW + '2 ', ROW + '1 ')):
            with self.subTest(new=new), self.assertRaises(ValueError):
                result(transcript.replace(old, new, 1))
        unsupported = self.receipt(passes=False).replace(ROW + '1 ', ROW + '2 ')
        unsupported += SERIES + '1 target=4 started=0 completed=0\n'
        self.assertFalse(result(unsupported, native=False)['complete'])

    def test_admission_receipt_localizes_a_guard_refusal(self):
        row = dict.fromkeys(ADMISSION_FIELDS, 0)
        row.update(check=9, guard_reason=12, conflict_va=0xffff800000001000,
                   conflict_pa=0xc0003000, conflict_bytes=4096)
        admission = ADMISSION + '1 ' + ' '.join(f'{key}={row[key]:#x}' for key in ADMISSION_FIELDS) + '\n'
        refusal = self.receipt(passes=False, stage=5)
        checks = result(admission + refusal)['admission']
        self.assertEqual(checks['check_name'], 'guard')
        self.assertEqual(checks['conflict_pa'], 0xc0003000)
        with self.assertRaises(ValueError):
            result(admission + self.receipt())
        with self.assertRaises(ValueError):
            result(admission + admission + refusal)

    def test_upper_ggtt_series_requires_its_exact_base_and_receipt(self):
        original = self.series_receipt()
        high = original.replace(ROW + '2 ', ROW + '3 ').replace('base=0x10000000', 'base=0xffa00000')
        self.assertEqual(result(high)['alias_flip']['base'], 0xffa00000)
        with self.assertRaises(ValueError):
            result(original.replace(ROW + '2 ', ROW + '3 '))
        with self.assertRaises(ValueError):
            result(high.replace(ROW + '3 ', ROW + '2 '))

    def test_native_private_backing_census_is_read_only_and_complete(self):
        high = self.series_receipt().replace(ROW + '2 ', ROW + '4 ').replace('base=0x10000000', 'base=0xffa00000')
        packet = (
            PRIVATE + '1 physical=0x2000000 pages=1484 clear=1 retained_to_reboot=1 pte_writes=0 pixel_writes=0 authority=0\n'
            + LOWER + '1 n=0 begin=10 end=40 entries=65536 maps=128 retired=128 hash=0xab complete=1\n'
            + LOWER + '1 n=1 begin=41 end=99 entries=65536 maps=128 retired=128 hash=0xab complete=1\n'
        )
        self.assertEqual(result(high + packet)['private_backing']['clear'], 1)
        for before, after in (
            ('entries=65536', 'entries=65535'), ('retired=128', 'retired=127'),
            ('hash=0xab', 'hash=0xcd'), ('begin=41', 'begin=39'),
            ('end=99', 'end=2000099'), ('physical=0x2000000', 'physical=0xfffff000'),
            ('end=99', 'end=101'), ('physical=0x2000000', 'physical=0x8c001000'),
            ('pte_writes=0', 'pte_writes=1'), ('retained_to_reboot=1', 'retained_to_reboot=0'),
        ):
            with self.subTest(after=after), self.assertRaises(ValueError):
                result(high + packet.replace(before, after, 1))
        for receipt in (high, high + packet + packet, high.replace(ROW + '4 ', ROW + '3 ') + packet):
            with self.assertRaises(ValueError):
                result(receipt)

    def test_virtual_private_backing_refusal_has_no_reads_or_reservation(self):
        high = self.receipt(passes=False, base=0xffa00000).replace(ROW + '1 ', ROW + '4 ')
        high += SERIES + '1 target=4 started=0 completed=0\n'
        high += PRIVATE + '1 physical=0x0 pages=0 clear=0 retained_to_reboot=0 pte_writes=0 pixel_writes=0 authority=0\n'
        high += ''.join(LOWER + f'1 n={n} begin=0 end=0 entries=0 maps=0 retired=0 hash=0x0 complete=0\n'
                        for n in range(2))
        self.assertFalse(result(high, native=False)['private_backing']['clear'])
        with self.assertRaises(ValueError):
            result(high.replace('maps=0 retired=0', 'maps=1 retired=1'), native=False)

    def test_staged_recipe_and_virtual_refusal(self):
        release = '1' * 16
        volume = '2' * 8
        config = hardware_boot.limine_config(release, f'ram-usb-v1-intel-edp-span-handoff-flip-laptop-probe-{volume}-auto-return')
        command = next(line.split('cmdline:', 1)[1].strip() for line in config.splitlines() if 'cmdline:' in line)
        self.assertEqual(recipe(command), dict(volume=volume, release=release))
        before = f'laptop-capture: boot options={command}\nintel-display-observe: identity-refused\n'
        self.assertTrue(checkpoint(before, before + self.receipt(passes=False)))
        with self.assertRaises(ValueError):
            checkpoint(before, before + self.receipt())
