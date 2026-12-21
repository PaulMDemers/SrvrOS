"""Offline same-boot admission and wake release tests."""
import unittest

import pro121_first
from test_pro121_efi_report import release, session, snapshots


def receipt(start=0, ctl=0):
    data = snapshots()['boot.log'].decode().split('workspace-log: snapshot=')[0]
    data = data.replace('=observe ', '=observe srvros.pro121-bcs=first ').replace('exit=2', 'exit=4')
    data += ('pro121-map: loaded=2 prepared=3 observed=5 registers=' + 'a'*64 + ' ggtt=' + 'b'*64 + '\n')
    for stage in ('preload', 'prestart', 'kernel'):
        data += (f'pro121-map: stage={stage} base=00000000b0000000 width=2560 height=1600 pitch=10240 '
                 'frame=' + 'c'*64 + ' ring=' + 'd'*64 + '\n')
    data += f"""pro121-first: start=1 imported=6
pro121-wake: phase=8 maps=16 retired=16 writes=3 reason=0 released=1 mapping_writes=0
pro121-wake: request=4294901760 ack=0 thread=1073938432 polls=3 elapsed_us=3000 reads=0 observed=0 stable=0 enabled=0 pending=0
pro121-first: awake_us=2050 samples=1 protected=1 backing=1 sealed=1 retire=0 grant=0
pro121-bcs: samples=1 complete=0 base=139264 writes=0
pro121-bcs: point=0 begin_us=2072 end_us=2080 tail=0 head=0 start={start} ctl={ctl} lo=1 hi=0
pro121-first: end=7 same_table=1 bound=1
"""
    logs = {}
    for name in pro121_first.FILES:
        if name == 'exit.log':
            data += 'pro121-efi-return: checkpoint=1 guards=1 workspace=8adf57e0\n'
        data += f'workspace-log: snapshot={name} monotonic_us=1 total_before={len(data)} tail_limit=131072\n'
        logs[name] = data.encode()
    return logs


class First(unittest.TestCase):
    def test_states(self):
        for start, ctl, state in [(0, 0, 'disabled'), (0x03eef000, 0xf001, 'enabled-empty'),
                                  (0, 0xf001, 'other')]:
            result = pro121_first.replay(session, receipt(start, ctl), release)
            self.assertEqual(result['first']['state'], state)

    def test_disposition(self):
        for start, ctl, expected in [(0, 0, 1), (0x03eef000, 0xf001, 2), (0, 0xf001, 0)]:
            text = receipt(start, ctl)['boot.log'].decode()
            for value in range(3):
                row = f'pro121-first: inherited={value} first=16111 pages=16 stable=0 writes=0 retire=0 grant=0'
                record = text.replace('pro121-first: end=', row+'\npro121-first: end=')
                if value == expected:
                    pro121_first.sample(record)
                    for field in ('stable', 'writes', 'retire', 'grant'):
                        with self.assertRaises(ValueError):
                            pro121_first.sample(record.replace(row, row.replace(field+'=0', field+'=1')))
                else:
                    with self.assertRaises(ValueError):
                        pro121_first.sample(record)

    def test_rejections(self):
        logs = receipt()
        for old, new in [('first: start=1', 'first: start=2'), ('imported=6', 'imported=5'),
                         ('point=0', 'point=1'), ('awake_us=2050', 'awake_us=2081'),
                         ('released=1', 'released=0'), ('retired=16', 'retired=15'),
                         ('backing=1', 'backing=0'), ('same_table=1', 'same_table=0'),
                         ('sealed=1', 'sealed=0'), ('bound=1', 'bound=0'), ('ack=0', 'ack=1'),
                         ('bcs=first', 'bcs=wrong'), ('end_us=2080', 'end_us=3001')]:
            changed = {k: v.replace(old.encode(), new.encode(), 1) for k, v in logs.items()}
            with self.assertRaises(ValueError, msg=old):
                pro121_first.replay(session, changed, release)


if __name__ == '__main__':
    unittest.main()
