"""Real two-pass Pro producers, simulated target loads and fail-closed replay."""
import subprocess
import tempfile
from pathlib import Path
import pro112_sample as pro
import unittest
from unittest.mock import patch

from test_hardware_haswell_ecam import PIN, SESSION
from pro112_sample import sampler, qualification_envelope, decode_sample


def fixture(mode, sampled):
    binary = 'pro112-sample' if sampled else 'pro112-series'
    return subprocess.check_output(['build/tests/'+binary, mode], text=True)


class ProSampleTests(unittest.TestCase):
    def test_isolated_producers(self):
        for sampled in (False, True):
            decode = sampler.envelope if sampled else qualification_envelope
            other = qualification_envelope if sampled else sampler.envelope
            for mode in ('normal', 'max', 'native-hhdm', 'ad-transition'):
                with self.subTest(sampled=sampled, mode=mode):
                    text = fixture(mode, sampled)
                    with self.assertRaises(ValueError):
                        decode(text, text, SESSION, pro112=True)
                    with patch('pro112_binding.PIN', PIN):
                        p = decode(text, text, SESSION, pro112=True)
                        self.assertEqual(p['target_reads'], 24 if sampled else 0)
                        self.assertEqual(p['target_writes'], 0)
                        self.assertEqual(len(p['passes']), 2)
                        for v in p['passes']:
                            self.assertTrue(v['claim_released'] and v['retirement_verified'])
                            self.assertEqual(v['_policy'][-2], 8)
                            self.assertFalse(v['hardware_authority'])
                            if sampled:
                                self.assertEqual(len(v['cache_admissions']), 13)
                                self.assertFalse(decode_sample(v['raw_sample'])['sampled_status']['translation_enabled'])
                        with self.assertRaises(ValueError):
                            other(text, text, SESSION, pro112=True)
                        for key in ('claimed=0', 'target_writes=0', 'saved=1', 'chunk=1 ', SESSION):
                            with self.assertRaises(ValueError):
                                bad = text.replace(key, key[:-1]+'9')
                                decode(bad, bad, SESSION, pro112=True)

    def test_joint_replay(self):
        # Model the preceding post-PCI snapshots using the same synthetic hardware.
        for qualification in (False, True):
            with tempfile.TemporaryDirectory() as root, patch('pro112_binding.PIN', PIN):
                folder = Path(root)/SESSION
                folder.mkdir()
                text = fixture('normal', not qualification)
                envelope = qualification_envelope if qualification else sampler.envelope
                first = envelope(text, text, SESSION, pro112=True)['passes'][0]
                (folder/'window.log').write_text(text)
                (folder/'exit.log').write_text(text)
                (folder/'boot.log').write_text(pro.pro112_alias.DONE+'\n'+(pro.DRY if qualification else pro.DONE))
                efer, cpuid, nx = first['_controls']
                alias = dict(status='OBSERVED_MANAGED_ROOT_CONTEXT', end_us=first['begin']-1,
                             root=first['root'], efer=efer, cpuid_max=cpuid, nx_edx=nx,
                             raw_pages=[dict(v, physical=k) for k, v in first['_graph'].items()])
                with patch.object(pro.pro112_alias, 'verify', return_value={'drhd_aliases': {'0xfed90000': []}}), \
                     patch.object(pro.pro112_alias, 'census', return_value=alias), \
                     patch.object(pro, 'cache_proof', return_value={'cpu_samples': first['_cpus']}), \
                     patch.object(pro, 'firmware', return_value=first['_firmware'][0]):
                    result = pro.verify(folder, qualification=qualification)
                    self.assertTrue(result['source_completed'])
                    self.assertEqual('graphics_drhd' in result, not qualification)
                    alias['root'] += 4096
                    with self.assertRaises(ValueError):
                        pro.verify(folder, qualification=qualification)

    def test_qualification_rejects_dirty_text_before_mapping(self):
        self.assertIn('dirty code page refused', fixture('dirty-text', False))

    def test_terminal_failures(self):
        for mode in ('partial', 'unavailable', 'zero-ver', 'torn', 'changed', 'deadline', 'root', 'dirty'):
            with self.subTest(mode=mode):
                self.assertIn('expected terminal poison', fixture(mode, True))
