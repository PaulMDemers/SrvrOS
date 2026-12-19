"""Exercise the Pro gate, mapper, serializer and independent retained proof."""
import subprocess
import unittest
from unittest.mock import patch

import hardware_air61_window as window
from test_hardware_air61_window import raw_blob
from test_hardware_haswell_ecam import PIN, SESSION


def run_fixture(mode):
    return subprocess.check_output(['build/tests/pro112-window', mode], text=True)


class WindowTests(unittest.TestCase):
    def test_shared_parent_refused_before_allocation(self):
        run_fixture('shared-parent')

    def test_retirement(self):
        for mode in ('normal', 'max', 'native-hhdm', 'root-accessed', 'ad-transition'):
            with self.subTest(mode=mode), patch('pro112_binding.PIN', PIN):
                text = run_fixture(mode)
                proof = window.envelope(text, text, SESSION, pro112=True)
                self.assertTrue(proof['retirement_verified'])
                self.assertEqual(proof['target_reads'], 0)
                self.assertFalse(proof['register_read_authorized'])
                self.assertFalse(proof['hardware_authority'])

    def test_identity_and_corruption(self):
        text = run_fixture('normal')
        raw = raw_blob(text)
        with self.assertRaises(ValueError):
            window.decode(raw)
        with self.assertRaises(ValueError):
            window.decode(raw, pro112=True)
        with patch('pro112_binding.PIN', PIN):
            for field in ('frees=2', 'parent=1', 'target_reads=0', 'saved=1', SESSION):
                with self.subTest(field=field), self.assertRaises(ValueError):
                    bad = text.replace(field, field[:-1]+'9')
                    window.envelope(bad, bad, SESSION, pro112=True)
            with self.assertRaises(ValueError):
                window.decode(raw[:-1], pro112=True)
