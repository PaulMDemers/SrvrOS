"""Malformed or ambiguous observations cannot be counted as a clean survey."""
import unittest
from pro121_efi_agents import decode, IDS


def sample():
    rows = ['pro121-agents: version=1 checked=26 released=26 gops=2 grants=0']
    for i, rid in enumerate((16, 24, 216)):
        rows.append(f'pro121-agent: rid={rid} present=1 id={IDS[i]} command={7 if not i else 6} '
                    'entries=1 opens=1 modes=16 drivers=1 children=0 exclusive=0 shared=0')
        rows.append(f'pro121-interface: rid={rid} protocols=3 entries=0 managing=0 '
                    f'gops={int(not i)} gop_entries=0 gop_managing=0')
    return '\n'.join(rows)


class Agents(unittest.TestCase):
    def test_replay(self):
        self.assertFalse(decode(sample())['ownership_granted'])
        self.assertEqual(len(decode(sample())['functions']), 3)

    def test_drift(self):
        for old, new in [('released=26', 'released=25'), ('grants=0', 'grants=1'),
                         ('rid=16', 'rid=24'), ('shared=0', 'shared=2'), ('modes=16', 'modes=32'),
                         ('opens=1', 'opens=0'), ('gop_managing=0', 'gop_managing=1'),
                         ('present=1', 'present=0'), (str(IDS[1]), '0')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                decode(sample().replace(old, new, 1))
        for log in [sample()+'\n'+sample(), sample().rsplit('\n', 1)[0]]:
            with self.assertRaises(ValueError):
                decode(log)


if __name__ == '__main__':
    unittest.main()
