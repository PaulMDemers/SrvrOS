from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_coop import END, TIMED_END, STAGGER_END, HANDOFF_END, SELECT_END, STOP_END, measure, offset, stagger_delay, selective_delay
from test_pro121_glide import motion


def fixture(vm=False):
    text = motion(vm=vm)
    rows = []
    for line in text.splitlines():
        if not line.startswith('pro121-glide:'):
            continue
        i, _, _, _, _, _, query, origin, *_ = map(int, line.split()[1:])
        delay = offset(origin)
        if not 0 < delay <= 3500:
            continue
        due = query+delay+(10 if vm else 0)
        # The fixture's short miss is line 1089, already inside the lead.
        a = due-600 if vm else query+11
        first = -1 if vm else 1089
        second = -1 if vm else (origin+round(delay*537/5440)) % 1646
        fields = [i, due, query+10, int(vm), i+1, a, first, a+2, i+1,
                  1, i+1, due, second, due+2, i+1]
        rows.append('pro121-coop: '+' '.join(map(str, fields)))
    return text.replace('pro121-glide-end:', '\n'.join(rows+[END,'pro121-glide-end:']))


class Coop(unittest.TestCase):
    def test_measure(self):
        native = measure(fixture())
        self.assertEqual((native['requests'], native['recovered']), (24,24))
        self.assertFalse(native['live_allowed'])
        vm = measure(fixture(True), vm=True)
        self.assertEqual((vm['controls'], vm['fits']), (96,0))

    def test_invalid(self):
        text = fixture()
        row = next(s for s in text.splitlines() if s.startswith('pro121-coop:'))
        for bad in (text.replace(row,''), text.replace(END,''), text.replace(row,row+'\n'+row)):
            with self.assertRaises(ValueError):
                measure(bad)
        for col, bad in ((1,2),(2,1),(4,1),(5,1),(7,-2),(10,33),(11,0),(13,1646)):
            parts = row.split()
            parts[col] = str(bad)
            with self.subTest(col=col), self.assertRaises(ValueError):
                measure(text.replace(row,' '.join(parts)))

    def test_late_and_stale(self):
        text = fixture()
        row = next(s for s in text.splitlines() if s.startswith('pro121-coop:'))
        parts = row.split()
        parts[-1] = '5'
        self.assertEqual(measure(text.replace(row,' '.join(parts)))['fits'],23)
        parts[-1] = '4'
        parts[12] = parts[14] = str(int(parts[2])+4000)
        self.assertEqual(measure(text.replace(row,' '.join(parts)))['fits'],23)

    def test_timed_limits(self):
        lines = fixture(vm=True).replace(END, TIMED_END).splitlines()
        for i, line in enumerate(lines):
            if not line.startswith('pro121-coop: '):
                continue
            fields = line.split()
            entry = int(fields[3])
            fields[12] = str(entry+1500)
            fields[14] = str(entry+1502)
            lines[i] = ' '.join(fields+[str(entry), str(entry+1402)])
        result = measure('\n'.join(lines), vm=True)
        self.assertEqual((result['yield_cap'], result['followups'], result['fits']), (384,96,0))
        n = next(i for i,line in enumerate(lines) if line.startswith('pro121-coop: '))
        for col, delta in ((16,1400), (17,98), (10,383), (17,-1)):
            fields = lines[n].split()
            fields[col] = str(int(fields[col])+delta)
            with self.subTest(col=col, delta=delta), self.assertRaises(ValueError):
                measure('\n'.join(lines[:n]+[' '.join(fields)]+lines[n+1:]), vm=True)

    def test_stagger(self):
        lines = fixture().replace(END, STAGGER_END).splitlines()
        for n, line in enumerate(lines):
            if line.startswith('pro121-coop: '):
                # In this fixture only the second check yields, once.
                lines[n] += ' 0 '+line.split()[8]
        shifts = []
        for i in range(96):
            end = 1+i*30000
            delay = stagger_delay(i)
            shifts.append(f'pro121-stagger: {i} {end-delay} {end-4 if delay else 0} {end} {delay//4}')
        text = '\n'.join(lines).replace(STAGGER_END, '\n'.join(shifts+[STAGGER_END]))
        result = measure(text)
        self.assertEqual((result['waited'],result['waited_fits'],result['beyond_32']), (24,24,0))
        self.assertEqual((result['stagger']['shifted'],result['stagger']['capped']), (70,0))
        for bad in (text.replace(shifts[1], ''), text.replace(shifts[1], shifts[0]),
                    text.replace(STAGGER_END, TIMED_END), text.replace(shifts[0], shifts[0]+'1')):
            with self.assertRaises(ValueError):
                measure(bad)
        for col,delta in ((2,-30000),(3,4),(4,1),(4,-1),(5,400)):
            fields=shifts[17].split()
            fields[col]=str(int(fields[col])+delta)
            with self.subTest(col=col), self.assertRaises(ValueError):
                measure(text.replace(shifts[17],' '.join(fields)))

    def test_selective_limits(self):
        for pos in range(-1,1647):
            for i in range(16,24):
                gap = selective_delay(i,pos,10,20)
                room = min(1600,3200-stagger_delay(i))
                if 157 <= pos < 1090 and offset(pos)<=room:
                    self.assertTrue(offset(pos)<=gap+20<=min(room,offset(pos)+80))
                    self.assertEqual(selective_delay(i,pos,10,offset(pos)),0)
                else:
                    self.assertEqual(gap,0)
        self.assertEqual(selective_delay(1,1089,51,60),0)
        self.assertEqual(selective_delay(1,1089,10,9),0)

    def handoff_fixture(self,selective=False,stops=False):
        lines = fixture().replace(END,HANDOFF_END).splitlines()
        records = []
        seen = 0
        for n, line in enumerate(lines):
            if line.startswith('pro121-coop: '):
                lines[n] += ' 0 '+line.split()[8]
            if not line.startswith('pro121-glide: '):
                continue
            fields = list(map(int,line.split()[1:]))
            i,t,q,pos = fields[0],fields[3],fields[6],fields[7]
            if stops and i%12==5:
                # Longest missed window. No short worker request.
                pos = 157
                fields[4] = pos-99
            shift = stagger_delay(i)
            records.append(f'pro121-stagger: {i} {t-shift} {t-4 if shift else 0} {t} {shift//4}')
            delay = min(1600,3200-shift) if i>=16 else 0
            if selective:
                delay = selective_delay(i,pos,1,1,stop=stops and i%6==5)
            if i%4 == 3 and delay:
                seen = i+1
            a = q+1
            gap = [i,q,pos,a,a,a+delay-4 if delay else 0,a+delay,delay//4,seen]
            records.append('pro121-handoff: '+' '.join(map(str,gap)))
            fields[6:9] = [a+delay,(pos+round((delay+1)*537/5440))%1646,a+delay+1]
            for k in (9,10,11,13):
                fields[k] += delay+1
            fields[12] = (pos+round((fields[11]-q)*537/5440))%1646
            lines[n] = 'pro121-glide: '+' '.join(map(str,fields))
        text = '\n'.join(lines).replace(HANDOFF_END, '\n'.join(records+[HANDOFF_END]))
        if selective:
            text = text.replace(HANDOFF_END,STOP_END if stops else SELECT_END)
        return text,lines,records

    def test_selective(self):
        from pro121_select_replay import replay
        text,_,_ = self.handoff_fixture(True)
        proof = measure(text)
        self.assertTrue(proof['selective'])
        result = proof['handoff']
        self.assertEqual((result['delayed'],result['confirmed'],result['gained']), (24,24,24))
        self.assertEqual(result['lost'],0)
        with self.assertRaises(ValueError):
            measure(text.replace(SELECT_END,HANDOFF_END))
        with self.assertRaises(ValueError):
            replay(text)
        fixed,_,_ = self.handoff_fixture()
        with self.assertRaises(ValueError):
            measure(fixed.replace(HANDOFF_END,SELECT_END))
        self.assertEqual(replay(fixed)['gained'],24)
        self.assertEqual(replay(fixed,3500)['late'],24)

    def test_stop_waits(self):
        from pro121_stop_replay import replay
        active,_,_ = self.handoff_fixture(True)
        self.assertEqual(replay(active)['waits'],48)
        self.assertEqual(replay(active,refused=True)['fits'],0)
        self.assertEqual(replay(active,jitter=20000)['over_20ms'],48)
        text,lines,records = self.handoff_fixture(True,True)
        stops = measure(text)['handoff']['stops']
        self.assertEqual((stops['count'],stops['fits'],stops['delayed']),(16,16,16))
        self.assertEqual((stops['rows'][-1]['index'],stops['rows'][-1]['x']),(95,128))
        self.assertGreater(stops['order_us']['max'],10000)
        with self.assertRaises(ValueError):
            measure(text.replace(STOP_END,SELECT_END))
        with self.assertRaises(ValueError):
            replay(text)
        row = records[11]
        fields = row.split()
        fields[8]='3073'
        with self.assertRaises(ValueError):
            measure(text.replace(row,' '.join(fields)))
        row = next(s for s in lines if s.startswith('pro121-glide: 95 '))
        fields = row.split()
        fields[8]='-1'
        invalid = measure(text.replace(row,' '.join(fields)))['handoff']['stops']
        self.assertEqual((invalid['fits'],invalid['rows'][-1]['outcome']),(15,'invalid'))
        fields = row.split()
        for k in (11,12,14):
            fields[k]=str(int(fields[k])+600)
        fields[13]=str((int(fields[13])+59)%1646)
        over = measure(text.replace(row,' '.join(fields)))['handoff']['stops']
        self.assertEqual((over['fits'],over['rows'][-1]['outcome']),(15,'overrun'))

    def test_handoff(self):
        text,lines,records = self.handoff_fixture()
        result = measure(text)['handoff']
        self.assertEqual((result['received'],result['worker_hits'],result['confirmed']), (20,20,20))
        hand = records[2*19+1]
        for col,value in ((9,19),(9,21),(6,hand.split()[7]),(8,769),(2,1)):
            parts = hand.split()
            parts[col] = str(value)
            with self.subTest(col=col), self.assertRaises(ValueError):
                measure(text.replace(hand,' '.join(parts)))
        for bad in (text.replace(hand,''),text.replace(HANDOFF_END,STAGGER_END)):
            with self.assertRaises(ValueError):
                measure(bad)
        # Worker completion cannot be acquired before the second query.
        parts = records[7].split()
        parts[-1]='4'
        with self.assertRaises(ValueError):
            measure(text.replace(records[7],' '.join(parts)))
        row = next(s for s in lines if s.startswith('pro121-glide: 19 '))
        for col,delta in ((8,-400),(11,600)):
            parts=row.split()
            parts[col]=str(int(parts[col])+delta)
            if col==11:
                for k in (12,14):
                    parts[k]=str(int(parts[k])+delta)
                parts[13]=str((int(parts[13])+59)%1646)
            self.assertEqual(measure(text.replace(row,' '.join(parts)))['handoff']['confirmed'],19)

    def test_worker(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/'coop'
            subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror',
                            Path(__file__).with_suffix('.c'),'-o',exe],check=True)
            subprocess.run([exe],check=True,timeout=5)
