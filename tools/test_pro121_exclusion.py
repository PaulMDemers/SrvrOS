import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from bcm43602_inventory import inventory
from pro121_exclusion import FILES, coverage, hdau, receipt
from test_bcm43602_inventory import RELEASE, sample


class ExclusionTests(unittest.TestCase):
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
