"""Single-page reset owner using the native driver with modeled ports."""
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ADAPTER = ROOT / 'build/tests/intel-gt-page-adapter'


class PageOwner(unittest.TestCase):
    def exercise(self, mode, index=0):
        p = subprocess.run([ADAPTER, mode, str(index)], cwd=ROOT, text=True,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
        self.assertEqual(p.returncode, 0, p.stdout[-500:])
        return p.stdout

    def test_reset_preserves_alias_and_panel(self):
        log = self.exercise('pass')
        self.assertIn('slot=16385 epoch=2 guard=1 checks=6 samples=2 paired=0 returned=1 '
                      'mapped=0 retired=7 stores=0 invalidations=0 authority=none', log)
        self.assertEqual(log.count("intel-gt-page-traffic: "),2)
        self.assertIn('rounds=2 banks=8 writes=16 pinned=0 masters=0x3fffffc/0x3fffffc',log)
        self.assertIn('commands=2 pci=', log)
        self.assertIn('pulses=2 hit=0 complete=1', log)

    def test_single_device_owner(self):
        log = self.exercise('pass')
        line = next(line for line in log.splitlines() if line.startswith('intel-gt-device:'))
        fields = dict(item.split('=') for item in line.split()[1:])
        self.assertEqual(fields['stage'], '6')
        self.assertIn('queues=6 checks=121 peer_writes=1', line)
        begin, peer, graphics, end = (int(fields[k]) for k in
                                     ('begin', 'peer_end', 'graphics_begin', 'end'))
        self.assertTrue(0 < begin < peer <= graphics < end)
        self.assertIn('ggtt_stores=0 submitted=0 authority=none', line)
        self.assertIn('firmware_checks=9 smi_status=0x100 inventories=3 masters=0x3fffffc '
                      'render_mapped=0 render_samples=3 firmware_excluded=0 bar_retired=0 '
                      'l3_writeback=0 authority=none', log)
        self.assertIn('intel-gt-seed: v=1 first=12352 serial=9 descriptor=0x20304612d '
                      'checks=3 returned=1 installed=0 submitted=0 authority=none', log)
        self.assertIn('device-fixture reads=59 guards=122', log)
        ranges = [line for line in log.splitlines() if line.startswith('intel-boot-command-range:')]
        self.assertEqual(len(ranges), 2)
        for line in ranges:
            self.assertIn('first=65536', line)
            self.assertIn('maps=0 retired=0 reads=96 live=0 complete=1', line)

    def test_device_ownership_loss(self):
        for mode, count in [('map', 2), ('pin', 1), ('unpin', 1), ('write', 1),
                            ('read', 59), ('guard', 122), ('pte', 96), ('engine', 30),
                            ('context', 6), ('pair', 2), ('memory', 2),
                            ('seed-loan', 3), ('seed-pdp', 3), ('seed-desc', 3), ('seed-page', 78),
                            ('leaf-loss', 6), ('table-loss', 6),
                            ('serial', 6), ('epoch', 6), ('inventory', 156), ('requester', 52),
                            ('decode', 108), ('firmware-smi', 9),
                            ('route', 9), ('asls', 9), ('swsci', 9), ('enable', 9),
                            ('pmcon', 9), ('status', 9)]:
            for position in range(1, count+1):
                with self.subTest(mode=mode, position=position):
                    log = self.exercise('device-'+mode, position)
                    self.assertIn('hit=1 complete=0', log)
                    self.assertIn('ggtt_stores=0 submitted=0 authority=none', log)

    def test_lost_window_never_releases_owner(self):
        for mode, count in [('map', 3), ('retire', 3), ('ro', 1), ('pin', 1), ('unpin', 1),
                            ('witness', 2), ('witness-drift', 1), ('read', 2), ('drift', 2),
                            ('busy', 2), ('lost', 6), ('message', 28),
                            ('pulse', 2), ('reopen', 2), ('peer-read', 104), ('peer-drift', 26),
                            ('selector', 2), ('selector-release', 2), ('steer', 16),
                            ('pm-before', 8), ('pipe-before', 8), ('engine-ack', 10), ('reset-ack', 2),
                            ('render-map', 2), ('render-table', 1), ('pipe-config', 8),
                            ('narrow', 16), ('policy', 8), ('power', 2)]:
            for position in range(1, count+1):
                with self.subTest(mode=mode, position=position):
                    log = self.exercise('page-'+mode, position)
                    self.assertIn('hit=1 complete=0', log)
                    self.assertIn('stores=0 invalidations=0 authority=none', log)
                    if mode in ('pm-before', 'pipe-before'):
                        self.assertIn('pulses=0 hit=1 complete=0', log)
