from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_coop import END, TIMED_END, STAGGER_END, measure, offset, stagger_delay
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

    def test_worker(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/'coop'
            subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror',
                            Path(__file__).with_suffix('.c'),'-o',exe],check=True)
            subprocess.run([exe],check=True,timeout=5)
