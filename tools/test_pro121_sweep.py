from pathlib import Path
import subprocess
import tempfile
import unittest

import test_pro121_phase
from pro121_sweep import sweep_report


class Sweep(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        test_pro121_phase.Phase.setUpClass()
        cls.log = (test_pro121_phase.Phase.log
                   .replace('elapsed=14000000','elapsed=8000000')
                   .replace('elapsed=34000000','elapsed=29000000')
                   .replace('elapsed=44000000','elapsed=45000000')
                   .replace('dwell_us=47000000','dwell_us=48000000'))
        for i, sample in enumerate([
                '762 605 0 0 5 20 0 10100 14100',
                '762 605 0 0 5 50 0 14101 18101',
                '562 445 0 1 5 20 0 28100 32100',
                '562 445 1 3 5 500 0 52100 72100'],1):
            cls.log += (f'pro121-sweep-start: {i}\npro121-sweep: {i} {sample}\n'
                        f'pro121-sweep-extra: {i} 0 0 0 0 0 0 0\n')
        cls.log += 'pro121-sweep-end: resized=1 bad=0\n'

    def test_partition(self):
        result = sweep_report(self.log)
        self.assertEqual(result['faster_second'], [True,True])
        self.assertEqual([r['sampled'] for r in result['conditions']],[0,0,1,2])
        self.assertEqual(result['conditions'][3]['comparison']['fixed']['false'],2)
        slower = sweep_report(self.log.replace('5 500 0','5 10 0'))
        self.assertEqual(slower['faster_second'], [True,False])

    def test_reject(self):
        for old,new in [('resized=1','resized=2'), ('562 445','762 605'),
                        ('1 3 5 500','0 3 5 500'), ('52100 72100','52101 72100'),
                        ('5 500 0','5 0 0'), ('extra: 3 0','extra: 3 1'),
                        ('start: 4','start: 3'), ('elapsed=8000000','elapsed=7000000')]:
            with self.subTest(old=old),self.assertRaises(ValueError):
                sweep_report(self.log.replace(old,new))

    def test_capture(self):
        source = """
#define main retry_fixture
#include "tools/test_pro121_retry.c"
#undef main
#include "userspace/deskd/pro121_sweep.h"
int main(void) {
    assert(sweep_phase(24000000)==3 && sweep_slot(3,24000000)==0);
    assert(sweep_slot(2,15999999)==1 && sweep_slot(2,16000000)==2);
    assert(sweep_slot(4,36999999)==3 && sweep_slot(4,37000000)==4);
    assert(sweep_prompt(3,0)[0]);
    sweep_transition(1);
    sweep.width=762;sweep.height=605;
    sweep_move(99,99,1000);sweep_move(20,1,2000);
    assert(sweep.rows[1].dx==20 && sweep.rows[1].dy==1);
    retry_log.count=24;
    sweep_retry(2,1,2,3000,NULL,(struct pro121_sample){.sampled_us=5000},false,true,5500);
    assert(sweep.rows[1].extra==1 && sweep.rows[1].gap_sum==2000);
    sweep_transition(2);
    assert(sweep.rows[1].end==24 && sweep.rows[2].begin==24);
    sweep_report();
    return 0;
}
"""
        with tempfile.TemporaryDirectory() as folder:
            exe = Path(folder)/'sweep'
            subprocess.run(['cc','-std=c11','-Wall','-Werror','-Ishared/include',
                            '-Iuserspace/widgets/include','-idirafter','userspace/lib/include',
                            '-x','c','-','-o',exe],input=source,text=True,check=True,
                           cwd=Path(__file__).resolve().parents[1])
            self.assertIn('extra: 1 1 1 1 2000 2000 2500 2500',
                          subprocess.check_output([exe],text=True))
