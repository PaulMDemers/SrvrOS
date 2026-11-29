import unittest

import hardware_boot
from intel_edp_alias_flip import ADMISSION, ADMISSION_FIELDS, FIELDS, ROW, checkpoint, recipe, result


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
