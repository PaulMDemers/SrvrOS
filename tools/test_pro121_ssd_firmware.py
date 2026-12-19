import unittest

import pro121_ssd_firmware as f


class SubmissionTests(unittest.TestCase):
    def setUp(self):
        self.cached = dict(boot='1'*32, bdf='0000:04:00.0', pci_id='144d:a801', driver='ahci', cap2=0)
        self.rows = [dict(_BOOT_ID='1'*32, MESSAGE=f.PREFIX + msg) for msg in
                     ('AHCI vers 0001.0300, 32 command slots, 6 Gbps, SATA mode',
                      'flags: 64bit ncq led clo only pio ccc ')]

    def test_capability_never_proves_ownership(self):
        report = f.linux_history(self.rows, self.cached)
        self.assertFalse(report['handoff_supported'] or report['handoff_verified'])
        self.rows[1]['MESSAGE'] += 'boh '
        with self.assertRaises(ValueError):
            f.linux_history(self.rows, self.cached)
        report = f.linux_history(self.rows, dict(self.cached, cap2=1))
        self.assertTrue(report['handoff_supported'])
        self.assertFalse(report['handoff_verified'])

    def test_wrong_host_or_incomplete_export(self):
        for key, value in [('boot', '2'*32), ('bdf', '0000:03:00.0'), ('pci_id', 'ffff:ffff'),
                           ('driver', 'nvme'), ('cap2', 0xffffffff), ('cap2', -1)]:
            with self.assertRaises(ValueError):
                f.linux_history(self.rows, {**self.cached, key: value})
        for bad in ([], self.rows[:1], self.rows*2, self.rows + [dict(self.rows[0], _BOOT_ID='2'*32)]):
            with self.assertRaises(ValueError):
                f.linux_history(bad, self.cached)

    def test_ram_recipe(self):
        release = '1'*16
        cmd = f.limine_config(release, f.PROFILE).split('cmdline: ')[1].splitlines()[0]
        text = f'cmdline: {cmd}\nstorage: RAM-only mode; AHCI disabled\n'
        f.recipe(text, release)
        for bad in (text*2, text.replace('=ram', '=ram srvros.startup-journal=1'),
                    text.replace('RAM-only', 'other'), text.replace('=ram', '=disk')):
            with self.assertRaises(ValueError):
                f.recipe(bad, release)

    def test_hidden_issue_and_completion(self):
        sample = dict(enabled=1, ports=1, start=1, fis=1, list_running=1,
                      receive_running=1, issued_or_active=0)
        ahci = dict(rid=1024, command=6, power=0, pending=0, samples=[sample, sample.copy()])
        r = f.witnesses(ahci, 32)
        self.assertEqual(r['indistinguishable_slot_traces'], 32)
        self.assertEqual(r['detectable_controls'], 32)
        self.assertFalse(r['continuous_exclusion_verified'])
        for key in sample:
            changed = {**sample, key: 1-sample[key]}
            with self.assertRaises(ValueError):
                f.witnesses(dict(ahci, samples=[sample, changed]), 32)
