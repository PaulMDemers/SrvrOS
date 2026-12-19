import subprocess
import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from bcm43602_inventory import inventory
from pro121_exclusion import FILES, coverage, hdau, observation_gaps, receipt
from test_bcm43602_inventory import RELEASE, sample


class ExclusionTests(unittest.TestCase):
    def test_observation_gaps(self):
        route = dict(wake_begin=100, wake_end=200,
                     samples=[dict(begin_us=a, end_us=b)
                              for a, b in [(-10, -5), (80, 90), (105, 110)]])
        config = dict(samples=[dict(begin=220, end=230), dict(begin=250, end=260)])
        self.assertEqual(observation_gaps(route, config),
                         dict(route_gaps_us=[85, 15], wake_before_held_sample_us=80,
                              final_route_to_first_pci_us=10, pci_gap_us=20,
                              continuous_exclusion_proven=False))
        config['samples'][1]['begin'] = 230
        self.assertFalse(observation_gaps(route, config)['continuous_exclusion_proven'])
        config['samples'][0]['begin'] = 209
        with self.assertRaises(ValueError):
            observation_gaps(route, config)

    def test_peer_coverage(self):
        fixture = Path(__file__).with_name('fixtures') / 'bcm43602-pro121-engines.txt'
        head = sample().splitlines()[0] + ' srvros.storage=ram srvros.bcm43602-dma=engines'
        dma = inventory(head + '\n' + fixture.read_text(), RELEASE, require_engines=True)
        result = coverage(dma)
        self.assertEqual(len(result['bridges']), 11)
        self.assertEqual(len(result['other_functions']), 12)
        self.assertEqual(len(result['no_engine_samples']), 9)
        self.assertIn('00:03.0', result['no_engine_samples'])
        self.assertIn('02:00.0', result['no_engine_samples'])
        self.assertEqual(result['pending_unavailable'], ['00:14.0', '00:1b.0'])
        self.assertEqual(result['sampled_activity']['04:00.0'], 'enabled_or_busy')
        self.assertEqual(result['command_changes']['00:1b.0'], [6, 1030])
        observed = coverage(dma, {'summary': {'run': 0, 'dma': 1}})
        self.assertNotIn('00:03.0', observed['no_engine_samples'])
        self.assertEqual(observed['sampled_activity']['00:03.0'], 'enabled_or_busy')
        dma['requesters']['late_enabled'].remove('00:03.0')
        self.assertIn('00:03.0', coverage(dma)['no_engine_samples'])

    def test_receipt(self):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp) / 'session-0123456789abcdef-00'
            folder.mkdir()
            manifest = folder.parent / 'collection.json'
            hashes = {}
            data = f'workspace-log: directory=/work/srvros-work/Logs/{folder.name}\n'.encode()
            for name in FILES:
                data += f'workspace-log: snapshot={name}\n'.encode()
                (folder / name).write_bytes(data)
                hashes[name] = hashlib.sha256(data).hexdigest()
            row = dict(session=folder.name, releases=[RELEASE], files=hashes)
            manifest.write_text(json.dumps(dict(sessions=[row])))
            self.assertEqual(receipt(folder, RELEASE), data.decode())
            with self.assertRaises(ValueError):
                receipt(folder, '4f863d030184a82a')
            mixed = b'unrelated\n' + data
            (folder / FILES[-1]).write_bytes(mixed)
            with self.assertRaises(ValueError):
                receipt(folder, RELEASE)
            hashes[FILES[-1]] = hashlib.sha256(mixed).hexdigest()
            manifest.write_text(json.dumps(dict(sessions=[row])))
            with self.assertRaises(ValueError):
                receipt(folder, RELEASE)

    def test_hdau(self):
        text = ("pro121-route: phase=2 begin=100 end=110 hdau=160c8086\n"
                "pro121-hdau: complete=1 reason=0 maps=1 retired=1 samples=2 reads=34 begin=111 end=120 "
                "stable=0 run=1 dma=7 writes=0 followed=0 grant=0\n")
        for i in range(2):
            text += (f"pro121-hdau: pass={i} gcap=4097 gctl=1 intctl=0 corb=4096 corbctl={2*i} "
                     f"rirb=8192 rirbctl={2*i} position={12288+i}\n"
                     f"pro121-hdau: pass={i} stream=0 ctl={2*i} cbl=512 lvi=1 bdl=4294967296\n")
        report = hdau(text)
        self.assertEqual(report['samples'][0]['configured']['bdl0'], 1 << 32)
        self.assertEqual(report['samples'][1]['configured']['position'], 12288)
        self.assertFalse(report['dma_retired'] or report['ownership_verified'])
        for field, bad in [('stable=0','stable=1'), ('run=1','run=0'), ('dma=7','dma=3'),
                           ('begin=111','begin=109'), ('stream=0','stream=1'), ('retired=1','retired=0'),
                           ('writes=0','writes=1'), ('followed=0','followed=1'), ('gcap=4097','gcap=0')]:
            with self.assertRaises(ValueError):
                hdau(text.replace(field,bad))

    def test_peer_config(self):
        from bcm43602_requesters import baseline
        from pro121_exclusion import PEER_IDS, peer_config
        with TemporaryDirectory() as tmp:
            binary = Path(tmp) / 'peers'
            root = Path(__file__).resolve().parents[1]
            subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Ikernel/include',
                            'tools/test_pro121_peers.c', '-o', binary], cwd=root, check=True)
            text = 'pro121-route: phase=2 begin=90 end=95 hdau=160c8086\n'
            functions = baseline()
            inventory_rows = []
            for name in PEER_IDS:
                bus, device, function = (int(x, 16) for x in name.replace('.', ':').split(':'))
                rid = bus << 8 | device << 3 | function
                ref = functions[name]
                inventory_rows.append(f"{rid:x} {ref['id']:x} {ref['class_rev']:x} {ref['header']:x}")
            text += subprocess.check_output([binary], input='\n'.join(inventory_rows), text=True)
        for row in functions.values():
            row.update(early=6, late=6)
        audio = {'summary': {'begin': 120, 'end': 180}}
        result = peer_config(text, functions, audio)
        self.assertEqual(result['changed'], ['02:00.0'])
        self.assertFalse(result['peer_exclusion'] or result['engine_activity_verified'])
        self.assertTrue(result['samples'][1]['functions']['02:00.0']['transactions_pending'])
        self.assertIsNone(result['samples'][0]['functions']['07:00.0']['transactions_pending'])
        for old, new in [('rid=512', 'rid=0'), ('valid=1', 'valid=0'), ('mmio=0', 'mmio=1'),
                         ('begin=201', 'begin=110'), ('masked=2', 'masked=0'), ('grant=0', 'grant=1'),
                         ('sub_or_buses=0 ', 'sub_or_buses=1 ')]:
            with self.assertRaises(ValueError):
                peer_config(text.replace(old, new), functions, audio)
