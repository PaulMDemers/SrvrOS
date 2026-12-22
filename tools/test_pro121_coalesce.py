"""Replay a stop-wait receipt through deskd's C implementation on a RAM display."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import pro121_glide as glide
from pro121_coop import measure, STOP_END, COALESCE_END
import test_pro121_coop as fixtures


def build(dest):
    subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror',
                    str(Path(__file__).with_suffix('.c')),'-o',str(dest)],check=True)


def replay(text, exe, vm=False):
    measure(text,vm=vm)
    if STOP_END not in text.splitlines():
        raise ValueError('need a stop-wait baseline')
    lines = text.splitlines()
    motion = [(n,list(map(int,s.split()[1:]))) for n,s in enumerate(lines) if s.startswith('pro121-glide:')]
    requests = [list(map(int,s.split()[1:])) for s in lines if s.startswith('pro121-handoff:')]
    data = ''
    for (_,g),h in zip(motion,requests,strict=True):
        data += ' '.join(map(str,[g[0],g[2],*g[3:6],*h[1:4],*g[6:9]]))+'\n'
    records = subprocess.check_output([exe],input=data,text=True).splitlines()
    for (n,g),r in zip(motion,records,strict=True):
        if r.split()[2]=='0':
            # Simulated receipt only. Keep the next move's original phase.
            g[9:] = [0,0,g[8],g[7],g[8]]
            lines[n] = 'pro121-glide: '+' '.join(map(str,g))
    return '\n'.join(lines).replace(STOP_END,'\n'.join(records+[COALESCE_END])).replace(glide.END,glide.MERGE_END)


class Coalesce(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/'merge'
            build(exe)
            cls.text = replay(fixtures.Coop().handoff_fixture(True,True)[0],exe)
        cls.records = [s for s in cls.text.splitlines() if s.startswith('pro121-merge:')]

    def test_delivery(self):
        result = measure(self.text)
        m = result['merge']
        self.assertTrue(m['held'])
        self.assertEqual(m['last_generation'],96)
        self.assertEqual(len(m['stops']),16)
        self.assertEqual(m['stops'][-1],128)
        self.assertLessEqual(m['peak'],2)
        self.assertEqual(m['scripted_bytes'],3244032*(96-len(m['held'])))
        self.assertFalse(result['motion']['pending'])

    def test_corruption(self):
        held = next(s for s in self.records if s.split()[2]=='0')
        stop = self.records[-1]
        for row,replacement in [(held,''),(held,held+'\n'+held),(stop,'pro121-merge: 95 0 0 1 95 0 0'),
                                (glide.MERGE_END,glide.END),(COALESCE_END,STOP_END)]:
            with self.assertRaises(ValueError):
                measure(self.text.replace(row,replacement))
        for row,field,value in [(held,3,'8'),(held,4,'3'),(held,5,'96'),(held,6,'1'),
                                (stop,3,'7'),(stop,5,'94'),(stop,7,'1')]:
            altered = row.split()
            altered[field] = value
            with self.assertRaises(ValueError):
                measure(self.text.replace(row,' '.join(altered)))
        i = held.split()[1]
        line = next(s for s in self.text.splitlines() if s.startswith(f'pro121-glide: {i} '))
        with self.assertRaises(ValueError):
            measure(self.text.replace(line,line.replace(' 0 0 ',' 1 1 ')))

    def test_ordinary_repaint(self):
        held = next(s for s in self.records if s.split()[2]=='0')
        result = measure(self.text.replace(held,held[:-1]+'1'))
        self.assertEqual(result['merge']['interrupted'],[int(held.split()[1])])
        self.assertEqual(result['motion']['superseded'],len(result['merge']['held'])-1)

    def test_repaired_stop(self):
        stop = self.records[-1]
        fields = stop.split()
        fields[3], fields[6] = '15','1'
        result = measure(self.text.replace(stop,' '.join(fields)))
        self.assertEqual(result['merge']['repairs'],[95])
        self.assertEqual(result['handoff']['stops']['rows'][-1]['outcome'],'repair')


if __name__=='__main__':
    if len(sys.argv)==1:
        unittest.main()
    else:
        vm = '--vm' in sys.argv
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/'merge'
            build(exe)
            synthetic = replay(Path(sys.argv[1]).read_text(),exe,vm)
            print(json.dumps(dict(simulated=True, merge=measure(synthetic,vm)['merge']),indent=2))
