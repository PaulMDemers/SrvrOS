"""Synthetic kernel writer receipts. No MMIO or desktop access."""
import unittest
import subprocess
import tempfile
from pathlib import Path
from pro121_pass import inspect, DESKTOP


def fixture(vm=False):
    lines=[DESKTOP]
    launches=[]
    count=0
    def add(tag,*fields):
        lines.append('pro121-'+tag+': '+' '.join(map(str,fields)))
    def sample(t,line=1220,frame=17):
        return [t,t,0,0,0] if vm else [t,t,line,frame,frame]
    for n in range(96):
        t=1000+n*30000
        launches.append([n,0,0,t,0,t,t+10,0,t+11,t+1020,t+1021,t+1022,0,t+1023])
        if n==1:
            add('write',count,8,2,300,400,10,10,*sample(t-500),*sample(t-499))
            count+=1
        for j in range(56):
            y=320+96*(j//7)+15*(j%7)
            start=t+20+j*16
            add('write',count,8,3,256,y,1056,6 if j%7==6 else 15,
                *sample(start),*sample(start+5))
            count+=1
        if n%6==5:
            a=sample(t+1100)
            b=a if vm else sample(t+1100+round(1700*5440/537),1274,18)
            add('stop',n+1,count,1 if vm else 920,0 if vm else 1700,*a,*b)
    add('pass',int(vm),8,500,3000000,count,16,0,0,0,0)
    return '\n'.join(lines),launches,dict(held=[],repairs=[],copies=96)


class Pass(unittest.TestCase):
    def test_kernel_gate(self):
        # Post-copy and next launch DSL at stops 6,48,66,84 from c54d3ec35f4ddf7f.
        samples=[(1227,103),(1223,78),(1225,144),(1226,94)]
        data=''.join(f'{a} {(b-a)%1646}\n' for a,b in samples)
        root=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe=Path(tmp)/'pass'
            subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-O2',
                            '-I',str(root/'kernel/include'),str(Path(__file__).with_suffix('.c')),
                            '-o',str(exe)],check=True)
            result=subprocess.check_output([exe],input=data,text=True)
            self.assertIn('4 early overwrite replays',result)

    def test_trace(self):
        for vm in (False,True):
            result=inspect(*fixture(vm),vm)
            self.assertEqual(result['complete_passes'],0 if vm else 16)
            self.assertEqual(result['other'],[56])
            self.assertEqual(result['chunks'],5377)
            self.assertEqual(result['strips'],768)
            self.assertEqual(result['per_strip'][-1]['first_chunk'],5370)
            self.assertEqual(result['guards'][-1]['generation'],96)

    def test_incomplete(self):
        text,launches,merge=fixture()
        first=text.splitlines()[1]
        stop=next(s for s in text.splitlines() if s.startswith('pro121-stop:'))
        for initial,changed in [(first,''),(first,first+'\n'+first),(DESKTOP,''),
                                (first,first.replace(' 320 ',' 321 ')),
                                (first,first.replace(' 8 3 ',' 9 3 ')),
                                (stop,stop.replace(' 1700 ',' 54 ')),
                                (stop,stop.replace(' 18 18',' 17 17')),
                                (stop,stop.replace(' 337 ',' 336 '))]:
            self.assertNotEqual(initial,changed)
            with self.assertRaises(ValueError):
                inspect(text.replace(initial,changed),launches,merge,False)
        with self.assertRaises(ValueError):
            inspect(text,launches,merge,True)

    def test_early_next_frame(self):
        text,launches,merge=fixture()
        launches[6][3]=launches[5][-1]+6000
        with self.assertRaisesRegex(ValueError,'overwritten'):
            inspect(text,launches,merge,False)

    def test_overlap_and_uncertain(self):
        text,launches,merge=fixture()
        first=text.splitlines()[1]
        changed=first.replace(' 1220 ',' 321 ')
        self.assertEqual(inspect(text.replace(first,changed),launches,merge,False)['intersections'],[0])
        changed=first.replace(' 1220 ',' 321 ',1)
        self.assertEqual(inspect(text.replace(first,changed),launches,merge,False)['unknown'],[0])
