import unittest

from pro112_wake import HEADER, OFFSETS, observation


def fixture():
    values = [0]*12+[32, 32, 0x1ef0000, 0xf001, 0, 512, 32, 0, 0, 0]
    state = 'pro112-wake-state: start=100 end=500 acquire=1 release=2'
    for name, v in zip(('first_req', 'first_ack', 'on_req', 'on_ack', 'thread', 'final_req', 'final_ack'),
                       (1, 1, 1, 1, 0, 0, 0), strict=True):
        state += f' {name}={v:#018x}'
    rows = ['pro112-fw-word: phase=1 index=12 value=0', HEADER, state]
    for p in range(2):
        for j, offset in enumerate(OFFSETS):
            rows.append(f'pro112-engine: phase={p} index={j} offset={offset:#018x} value={values[j]:#018x}')
    return '\n'.join(rows+['pro112-gt-auto: desktop=0 saving=1'])


class Wake(unittest.TestCase):
    def test_motion_timing(self):
        from pro112_wake import motion_result
        header = ('pro112-motion: v=1 arms=301 latches=301 spans=302 pages=5303 '
                  'count0=3 count1=304 first=100 last=404')
        rows = [header] + [f'pro112-motion-frames: index={i} data=0x0001000100010001'
                           for i in range(0,300,4)] + ['pro112-motion-frames: index=300 data=0x0000000000000001']
        self.assertEqual(motion_result(rows)['missed_refreshes'], 0)
        gap = rows.copy()
        gap[0] = header.replace('last=404','last=406')
        gap[2] = gap[2].replace('0001000100010001','0001000201010001')
        timing = motion_result(gap)
        self.assertEqual(timing['missed_refreshes'], 2)
        self.assertEqual(timing['intervals'][4:8], [1,2,2,1])
        self.assertEqual(timing['latch_frames'][4:8], [1,1,2,1])
        for index, a, b in [(0,'arms=301','arms=200'), (0,'count1=304','count1=303'),
                            (0,'last=404','last=403'), (0,'spans=302','spans=301'),
                            (3,'index=8','index=4'), (1,'0001','0005'), (1,'0001','0000'),
                            (-1,'00000000','00000100')]:
            bad = rows.copy()
            bad[index] = bad[index].replace(a,b)
            with self.assertRaises(ValueError):
                motion_result(bad)
        with self.assertRaises(ValueError):
            motion_result(rows[:-1])

    def test_dual_session(self):
        from pathlib import Path
        from tempfile import TemporaryDirectory
        from unittest.mock import patch
        from pro112_wake import verify
        cmd = ('srvros.storage=ram srvros.workspace-volume=0e535900 srvros.trackpad=gestures '
               'srvros.desktop=retina-trial srvros.desktop-release=1234567890abcdef '
               'srvros.vtd-window=pro112-read-only srvros.pro112-dual=once')
        with TemporaryDirectory() as folder:
            root = Path(folder)
            (root/'boot.log').write_text('cmdline: '+cmd)
            (root/'exit.log').write_text('retina-trial: boot options='+cmd)
            with patch('pro112_route.verify', return_value={'session': 'native'}), patch(
                    'pro112_wake.observation', return_value={}) as observe:
                self.assertEqual(verify(root)['session'], 'native')
                self.assertEqual(observe.call_args.kwargs, dict(park=True, rehearse=True, flip=False, dual=True))
                (root/'boot.log').write_text('cmdline: '+cmd.replace('dual','pair'))
                with self.assertRaises(ValueError):
                    verify(root)

    def test_verified(self):
        log = fixture()
        result = observation(log, log)
        self.assertEqual([k for k, v in result['rings'].items() if v['enabled']], ['BCS'])
        self.assertTrue(result['blitter']['idle_bit'])
        self.assertFalse(result['hardware_ownership'])

    def test_incomplete(self):
        log = fixture()
        for a, b in [('writes=2', 'writes=3'), ('released=1', 'released=0'), ('retired=8', 'retired=7'),
                     ('end=500', 'end=15200'), ('release=2', 'release=4097'), ('index=21', 'index=20'),
                     ('0x000000000000f001', '0x000000000000f000'), ('before=1', 'before=0'),
                     ('thread=0x0', 'thread=0x1'), ('first_ack=0x0000000000000001', 'first_ack=0x0000000000000000'),
                     ('final_ack=0x0000000000000000', 'final_ack=0x0000000000000001')]:
            bad = log.replace(a, b, 1)
            with self.assertRaises(ValueError):
                observation(bad, bad)
            with self.assertRaises(ValueError):
                observation(log, bad)

    def test_blitter(self):
        import struct
        from unittest.mock import patch
        from pro112_wake import BCS_HEADER, BCS_OFFSETS, BCS_STATUS, backing, blitter_profile
        words = [0]*12+[32, 32, 0x3ef0000, 0xf001, 0, 512, 32, 0, 0, 0, 0, 21, 0, 0, 0, 0]
        self.assertEqual(blitter_profile(words)['fifo_free'], 21)
        for i in range(len(words)):
            bad = words[:]
            bad[i] ^= 1
            with self.assertRaises(ValueError):
                blitter_profile(bad)
        table = bytearray(2097152)
        for i in range(0x3ef0, 0x3f00):
            struct.pack_into('<I', table, i*4, 0x7ba00001+i*4096)
        rows = fixture().splitlines()[:3]
        rows[1:2] = [BCS_HEADER, BCS_STATUS]
        for p in range(2):
            for j, offset in enumerate(BCS_OFFSETS):
                rows.append(f'pro112-engine: phase={p} index={j} offset={offset:#018x} value={words[j]:#018x}')
        log = '\n'.join(rows+['pro112-gt-auto: desktop=0 saving=1'])
        with patch('pro112_wake.reconstruct', return_value=(table, 0)):
            self.assertEqual(observation(log, log)['blitter']['position'], '0x20')
            for a, b in [('profile=1', 'profile=0'), ('backing=1', 'backing=0'),
                         ('index=27', 'index=26'), ('0x0000000000000015', '0x0000000000000014')]:
                bad = log.replace(a, b)
                with self.assertRaises(ValueError):
                    observation(bad, bad)
            from pro112_wake import PARK_HEADER, PARK_STATUS
            receipt = ('pro112-park: v=1 gate=verified backing=3 pre=1 attempts=1 control=0x000000000000f000 '
                       'verified=2 fifo0=0x000000000000003f fifo1=0x000000000000003e '
                       'fifo2=0x000000000000003f restores=0 ownership=0')
            parked = log.replace(BCS_HEADER, PARK_HEADER).replace(BCS_STATUS, PARK_STATUS+'\n'+receipt)
            self.assertEqual(observation(parked, parked, park=True)['park']['fifo_free'], [63, 62, 63])
            with self.assertRaises(ValueError):
                observation(parked, parked)
            for a, b in [('attempts=1', 'attempts=2'), ('verified=2', 'verified=1'), ('backing=3', 'backing=2'),
                         ('f000', 'f001'), ('003e', '0014'), ('restores=0', 'restores=1'),
                         ('engine_writes=1', 'engine_writes=0'), (receipt, ''), (receipt, receipt+'\n'+receipt)]:
                bad = parked.replace(a, b)
                with self.assertRaises(ValueError):
                    observation(bad, bad, park=True)
            stamp = ('pro112-rehearse: v=1 base=0x0000000000000000 ticket=1 first=81920 bound=5175 '
                     'restored=5175 invalidations=2 checks=3 tables=2 done=1 plane_writes=0 ownership=0')
            trial = ('pro112-bind: ticket=1\n' + parked.replace(receipt, receipt+'\n'+stamp)
                     .replace('mapped=10 retired=10', 'mapped=19 retired=19'))
            self.assertEqual(observation(trial, trial, park=True, rehearse=True)['rehearsal']['restored'], 5175)
            for a, b in [('restored=5175', 'restored=5174'), ('tables=2', 'tables=1'),
                         ('invalidations=2', 'invalidations=1'), ('plane_writes=0', 'plane_writes=1'),
                         ('retired=19', 'retired=18'), ('done=1', 'done=0'), (stamp, '')]:
                bad = trial.replace(a, b)
                with self.assertRaises(ValueError):
                    observation(bad, bad, park=True, rehearse=True)
            dual_stamp = ('pro112-dual: v=1 slots=2 first=81920 second=88064 pages=5175 tail=969 journal=12290')
            dual = trial.replace(stamp, dual_stamp+'\n'+stamp.replace('5175', '10350')).replace(
                'mapped=19 retired=19', 'mapped=25 retired=25')
            flags = dict(park=True, rehearse=True, dual=True)
            self.assertEqual(observation(dual, dual, **flags)['rehearsal']['restored'], 10350)
            for a, b in [('restored=10350','restored=5175'), ('second=88064','second=87095'),
                         ('tail=969','tail=0'), ('journal=12290','journal=6146'), ('retired=25','retired=24'),
                         ('plane_writes=0','plane_writes=1'), (dual_stamp, '')]:
                bad = dual.replace(a,b)
                with self.assertRaises(ValueError):
                    observation(bad, bad, **flags)
            with self.assertRaises(ValueError):
                observation(dual, dual, park=True, rehearse=True)
            visible = ('pro112-flip: v=1 arms=2 latches=2 spans=3 pages=5303 count0=5 count1=6 count2=7 '
                       'first0=100 latch0=101 last0=161 first1=162 latch1=163 last1=166')
            flip = (trial.replace(stamp, stamp+'\n'+visible).replace('plane_writes=0', 'plane_writes=2')
                    .replace('mapped=19 retired=19', 'mapped=25 retired=25').replace('end=500', 'end=1090000'))
            flags = dict(park=True, rehearse=True, flip=True)
            self.assertEqual(observation(flip, flip, **flags)['flip']['held_frames'], [60, 3])
            solid = flip.replace(visible, visible.replace('v=1','v=2').replace(
                'last0=161 first1=162 latch1=163 last1=166', 'last0=401 first1=402 latch1=403 last1=406')
                ).replace('end=1090000', 'end=5100000')
            self.assertEqual(observation(solid, solid, **flags)['flip']['held_frames'], [300, 3])
            for bad in (solid.replace('last0=401','last0=400'), solid.replace('end=5100000','end=6100000'),
                        flip.replace('pro112-flip: v=1','pro112-flip: v=2'), flip.replace('end=1090000','end=5100000')):
                with self.assertRaises(ValueError):
                    observation(bad, bad, **flags)
            for a, b in [('arms=2', 'arms=3'), ('latches=2', 'latches=1'), ('pages=5303', 'pages=5302'),
                         ('count2=7', 'count2=8'), ('latch0=101', 'latch0=105'), ('last0=161', 'last0=160'),
                         ('last1=166', 'last1=165'), ('plane_writes=2', 'plane_writes=0'), (visible, '')]:
                bad = flip.replace(a, b)
                with self.assertRaises(ValueError):
                    observation(bad, bad, **flags)
        for i in (0, 0x3ef0, 524287):
            saved = table[i*4:i*4+4]
            struct.pack_into('<I', table, i*4, 0x7f8ff001)
            with self.assertRaises(ValueError):
                backing(table)
            table[i*4:i*4+4] = saved
