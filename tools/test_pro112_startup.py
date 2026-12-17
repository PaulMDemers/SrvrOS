import unittest

from pro112_wake import motion_result


def fixture(pause=36):
    rows = ['pro112-motion: v=1 arms=301 latches=301 spans=302 pages=5303 '
            f'count0=3 count1=304 first=100 last={404+2*pause}']
    rows += [f'pro112-motion-frames: index={i} data=0x0001000100010001' for i in range(0,300,4)]
    rows.append('pro112-motion-frames: index=300 data=0x0000000000000001')
    for n in (*range(12), 300):
        arm = 100+n+min(2,n)*pause
        last = arm+1+(pause if n<2 else 3 if n==300 else 0)
        old = 0 if n==0 else 0x14000000 if n%2 else 0x15800000
        target = 0 if n==300 else 0x15800000 if n%2 else 0x14000000
        t = arm*16670
        rows.append(f'pro112-start: n={n} to={target:#018x} arm={arm} latch={arm+1} last={last} '
                    f'polls=2 changed=2 lo={t} line0=1776 hi={t+2} line1=1777')
        for j in range(3):
            delta = int(j>0)
            line = 1799 if j else 1788
            lo = t+100+delta*100
            rows.append(f'pro112-scan: n={n} phase={j} live={target if j else old:#018x} '
                        f'delta={delta} frame={arm+delta} lo={lo} line0={line} hi={lo+2} line1={line}')
    return rows


class Startup(unittest.TestCase):
    def test_immediate(self):
        rows = fixture(0)
        proof = motion_result(rows, startup=True, immediate=True)
        self.assertEqual((proof['stationary'], proof['missed_refreshes'], proof['restored_frames']), (0,0,3))
        self.assertEqual([v['latch'] for v in proof['scans']], [*range(101,113),401])
        with self.assertRaises(ValueError):
            motion_result(rows, startup=True)
        for pause in (1,36):
            with self.assertRaises(ValueError):
                motion_result(fixture(pause), startup=True, immediate=True)

    def test_frame_edge_inside_old_address_poll(self):
        # Native composite flip 5 read LIVE before FRAME across lines 1798–1799.
        rows = fixture(0)
        old = 78+5*4
        rows[old] = (rows[old].replace('delta=0 frame=105', 'delta=1 frame=106')
                     .replace('line0=1788', 'line0=1798').replace('line1=1788', 'line1=1799'))
        for i in (old+1,old+2):
            rows[i] = rows[i].replace('1799', '1810')
        proof = motion_result(rows, startup=True, immediate=True)
        scan = proof['scans'][5]
        self.assertEqual(scan['old']['frame'], scan['new']['frame'])
        self.assertEqual(scan['old']['lines'], [1798,1799])
        self.assertEqual((scan['latch']-scan['arm'], proof['missed_refreshes']), (1,0))

    def test_stationary(self):
        rows = fixture()
        proof = motion_result(rows, startup=True)
        self.assertEqual((proof['stationary'], proof['missed_refreshes'], proof['restored_frames']), (72,0,3))
        self.assertEqual([v['bracket_us'] for v in proof['scans']], [102]*13)
        with self.assertRaises(ValueError):
            motion_result(rows)

    def test_first_poll_and_delayed_count(self):
        rows = fixture()
        rows[77] = rows[77].replace('changed=2', 'changed=1')
        rows[78] = ('pro112-scan: n=0 phase=0 live=0x0000000000000000 delta=0 frame=0 '
                    'lo=0 line0=0 hi=0 line1=0')
        rows[79] = rows[79].replace('delta=1 frame=101', 'delta=0 frame=100').replace('166720','166710')
        proof = motion_result(rows, startup=True)
        self.assertIsNone(proof['scans'][0]['old'])
        self.assertEqual(proof['scans'][0]['bracket_us'], 102)

    def test_bad_telemetry(self):
        for index, old, new in [(77,'last=137','last=136'), (77,'changed=2','changed=3'),
                                (78,'line0=1788','line0=1852'), (79,'line1=1799','line1=4294967295'),
                                (79,'1667202','1667000'), (80,'phase=2','phase=1'),
                                (80,'delta=1','delta=0'), (81,'15800000','14000000'),
                                (85,'latch=175','latch=176'), (-1,'frame=473','frame=472')]:
            rows = fixture()
            self.assertIn(old, rows[index])
            rows[index] = rows[index].replace(old, new)
            with self.assertRaises(ValueError):
                motion_result(rows, startup=True)
