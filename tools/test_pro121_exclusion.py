import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from bcm43602_inventory import inventory
from pro121_exclusion import FILES, coverage, receipt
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
