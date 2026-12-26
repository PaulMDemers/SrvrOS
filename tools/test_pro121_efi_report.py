"""Offline Pro boot configuration and USB receipt checks."""
import subprocess
import unittest

import pro121_efi_report as report
import pro121_efi_trial as trial

release = '0123456789abcdef'
session = 'session-0000000000000001-00'
recovery = '1' * 16
menu, limine = trial.configuration('0123-ABCD', release, recovery)


def snapshots():
    hashes = 'registers=' + 'a'*64 + ' ggtt=' + 'b'*64
    data = ('cmdline: ' + limine.split('cmdline: ')[1] +
            f'pro121-efi: v=2 release={release} synthetic=0 status=10 matched=1 surveyed=1 '
            'maps=4123 unmaps=4123 uncertain=0 grants=0\n'
            'pro121-efi-boot: start=1 exit=2 cpu=0 smi=3\n'
            f'pro121-efi-before: {hashes}\npro121-efi-after: {hashes} aliases=1032194\n'
            f'workspace-log: directory=/work/srvros-work/Logs/{session} periodic_seconds=10\n')
    logs = {}
    for name in report.FILES:
        if name == 'exit.log':
            data += 'pro121-efi-return: checkpoint=1 guards=1 workspace=8adf57e0\n'
        data += f'workspace-log: snapshot={name} monotonic_us=1 total_before={len(data)} tail_limit=131072\n'
        logs[name] = data.encode()
    return logs


class Observation(unittest.TestCase):
    def test_return(self):
        config = "set default=0\nmenuentry 'Ubuntu' {\n true\n}\n" + menu
        subprocess.run(['grub-script-check'], input=config, text=True, check=True)
        trial.verify_return('GRUB_DEFAULT=0', config, menu)
        self.assertIn(f'/{release}/loader/PROBOOT.EFI', menu)
        self.assertIn(f'/{recovery}/loader/BOOTX64.EFI', menu)
        with self.assertRaises(RuntimeError):
            trial.verify_return('GRUB_DEFAULT=saved', config, menu)
        with self.assertRaises(ValueError):
            trial.verify_return('GRUB_DEFAULT=0', config + menu, menu)
        with self.assertRaises(ValueError):
            trial.configuration('0123-ABCD', release, release)

    def test_pair(self):
        first = [
            'bcm43602-dma: sample=0 gsts=0x0000000041000000 translation=0 root_present=1',
            'bcm43602-dma: sample=1 gsts=0x0000000041000000 translation=0 root_present=1',
            'bcm43602-dma: unmapped=1',
            'bcm43602-dma: observed=1 fenced=1 domain_verified=0 live_allowed=0',
            'pro121-vtd: v=1 synthetic=0 efi=0x00000000c3000000 kernel=0x0000000041000000 '
            'stable=1 pointers_equal=1 expected=1 grants=0',
            'pro121-vtd-time: start=1 measured=2 exit=3 sampled=4',
        ]
        report.check_vtd(first, first, True, False, 1, 3)
        for old, new in [('unmapped=1', 'unmapped=0'), ('fenced=1', 'fenced=0'),
                         ('pointers_equal=1', 'pointers_equal=0'), ('start=1', 'start=0'),
                         ('measured=2', 'measured=3'), ('exit=3', 'exit=2'),
                         ('sampled=4', 'sampled=3'), ('sampled=4', 'sampled=274877906946'),
                         ('c3000000', 'c1000000'), ('synthetic=0', 'synthetic=1'),
                         ('sample=0', 'sample=1'), ('grants=0', 'grants=1')]:
            changed = [s.replace(old, new) for s in first]
            with self.assertRaises(ValueError, msg=old):
                report.check_vtd(changed, changed, True, False, 1, 3)
        for changed in (first[:-1], first + [first[-1]]):
            with self.assertRaises(ValueError):
                report.check_vtd(changed, first, True, False, 1, 3)
            with self.assertRaises(ValueError):
                report.check_vtd(changed, changed, True, False, 1, 3)
        with self.assertRaises(ValueError):
            report.verify(session, snapshots(), release, vtd=True)

    def test_session(self):
        logs = snapshots()
        self.assertEqual(report.verify(session, logs, release), 'consistent')
        for old, new in [('grants=0', 'grants=1'), ('synthetic=0', 'synthetic=1'),
                         ('guards=1', 'guards=0'), ('unmaps=4123', 'unmaps=4122'),
                         ('ggtt=b', 'ggtt=c'), ('matched=1', 'matched=0')]:
            edited = {k: v.replace(old.encode(), new.encode(), 1) for k, v in logs.items()}
            with self.assertRaises(ValueError, msg=old):
                report.verify(session, edited, release)
        with self.assertRaises(ValueError):
            report.verify(session, logs, recovery)
        for key in logs:
            with self.assertRaises(ValueError):
                report.verify(session, dict(logs, **{key: logs[key][:-1]}), release)


if __name__ == '__main__':
    unittest.main()
