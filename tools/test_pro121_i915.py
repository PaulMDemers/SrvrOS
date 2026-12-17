import unittest
from pathlib import Path
from unittest.mock import patch, mock_open
import pro121_i915 as probe


def dump():
    rows = ['GT awake? yes']
    for name, base in probe.BASES.items():
        rows += [name, '\tReset count: 0 (global 0)', f'\tMMIO base:  0x{base:08x}']
        rows += [f'\t{key}: 0x00000000' for key in probe.FIELDS]
    return '\n'.join(rows)


class I915(unittest.TestCase):
    def test_pending(self):
        for key, value in [('RING_HEAD', 4), ('RING_TAIL', 8), ('EL_STAT_LO', 0x4000)]:
            result = probe.queues(dump().replace(f'{key}: 0x00000000', f'{key}: 0x{value:08x}', 1))
            self.assertEqual([e for e in result if result[e]['pending_hint']], ['rcs0'])

    def test_bad_dump(self):
        for old, new in [('rcs0', 'vcs0'), ('0x00002000', '0x00003000'),
                         ('RING_CTL', 'RING_START'), ('GT awake?', '*** WEDGED ***'),
                         ('0x00000000', '0xffffffff'), ('EL_STAT_LO', '')]:
            with self.assertRaises(ValueError):
                probe.queues(dump().replace(old, new, 1))

    def test_reference(self):
        info = 'Multi-threaded Forcewake Request: 0x10001\nCurrent RC state: on'
        for fail in [None, 'entry', 'held', 'snapshot', 'release']:
            def read(path):
                if path.name == 'drpc':
                    return info.replace('on', 'RC6') if fail == 'held' else info
                if fail == 'snapshot':
                    raise OSError
                return dump()
            opened = mock_open()
            counts = [int(fail == 'entry'), 1, 1, 1, int(fail == 'release')]
            with patch.object(Path, 'open', opened), patch.object(probe, 'read', read), \
                    patch.object(probe, 'users', side_effect=counts), \
                    patch.object(probe, 'firmware', return_value={'swsci': 32768}):
                if fail:
                    with self.assertRaises((ValueError, OSError)):
                        probe.collect(Path('.'), None)
                else:
                    r = probe.collect(Path('.'), None)
                    self.assertFalse(r['native_grant'] or r['firmware_excluded'])
                    self.assertEqual(len(r['samples']), 2)
                if fail == 'entry':
                    opened.assert_not_called()
                else:
                    opened.return_value.__exit__.assert_called_once()


class DesktopClients(unittest.TestCase):
    def test_client(self):
        import pro121_clients as clients
        text = ('drm-driver: i915\ndrm-pdev: 0000:00:02.0\ndrm-client-id: 23\n'
                'drm-engine-copy: 0 ns\ndrm-engine-render: 900 ns\n')
        self.assertEqual(clients.parse_client(text), (23, (0, 900)))
        self.assertIsNone(clients.parse_client(text.replace('00:02', '00:03')))
        self.assertIsNone(clients.parse_client(text.replace('i915', 'other')))
        for bad in (text + text, text.replace('900 ns', '9 ms'), text.replace('copy', 'video')):
            with self.assertRaises(ValueError):
                clients.parse_client(bad)

    def test_compare_clients(self):
        import pro121_clients as clients
        a = dict(start_ns=5, clients={1: (10, 100), 2: (2, 3), 3: (1, 1)})
        b = dict(start_ns=25, clients={1: (12, 107), 2: (1, 4), 4: (9, 8)})
        self.assertEqual(clients.compare(a, b), dict(
            elapsed_ns=20, appeared=1, disappeared=1, regressed=1, matched=1,
            copy_ns=2, render_ns=7))
        b['clients'].clear()
        self.assertIsNone(clients.compare(a, b)['copy_ns'])
