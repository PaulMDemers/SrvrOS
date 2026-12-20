from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_phase import decode, phase_report, predict
import test_pro121_retry


class Phase(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        test_pro121_retry.Retry.setUpClass()
        cls.log = test_pro121_retry.Retry.receipt + (
            'pro121-phase-control: 12200 20200 1 2\n'
            'pro121-phase-pair: 0 32100 3 4 4 40001\n'
            'pro121-phase-pair: 1 52100 5 6 6 60001\n'
            'pro121-phase-pair: 2 72100 7 8 8 80001\n'
            'pro121-phase: 1 10000 +271027102710\n'
            'pro121-phase: 5 50000 +2710271027102710\n'
            'pro121-phase-end: v=1 count=9 invalid=0\n')

    def test_outcomes(self):
        report = phase_report(self.log)
        self.assertEqual(report['comparison']['fixed'], dict(kept=1, false=2, lost=0, avoided=0))
        self.assertEqual(report['tick_abs_error_median_us'], 0)
        votes = [p['timing']['votes'] for p in report['pairs']]
        self.assertEqual(votes, [votes[0]]*3)
        self.assertEqual(report['pairs'][0]['timing']['phase_us'], 2105)
        self.assertEqual(predict(report['pairs'][0]['first'], -9990)[0], 10010)
        with self.assertRaises(ValueError):
            predict(report['pairs'][0]['first'], 6)

    def test_future_jitter(self):
        changed = self.log.replace('271027102710\n','271027102774\n',1)
        a,b = [phase_report(x)['pairs'][0]['timing'] for x in
               (self.log,changed.replace('40001','40101'))]
        self.assertEqual(a['votes'], b['votes'])
        self.assertEqual(b['tick_error_us'], 100)

    def test_bad_clock(self):
        for old,new in [('invalid=0','invalid=1'),('count=9','count=8'),
                        ('5 50000','6 50000'),('2710','0000'),('2710','271'),
                        ('12200','12201'),('32100','42100'),('40001','39999'),
                        ('pair: 2','pair: 1')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                phase_report(self.log.replace(old,new))

    def test_recorder(self):
        source = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
static uint64_t timer_irq_ticks;
static void console_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap,fmt);
    unsigned long long a=va_arg(ap,uint64_t);
    unsigned long long b=va_arg(ap,uint64_t);
    if(fmt[12]=='-')printf("pro121-phase-end: v=1 count=%llu invalid=%llu\n",a,b);
    else printf("pro121-phase: %llu %llu +%s\n",a,b,va_arg(ap,char*));
    va_end(ap);
}
#include "kernel/src/arch/x86_64/pro121_phase.inc"
int main(void) {
    pro121_phase_record(100);
    pro121_phase_open();
    for(timer_irq_ticks=1;timer_irq_ticks<=6000;timer_irq_ticks++)
        pro121_phase_record(10000*timer_irq_ticks+(timer_irq_ticks>42?70000:0));
    pro121_phase_close();
    pro121_phase_open();
    pro121_phase_record(20);
    timer_irq_ticks+=2;
    pro121_phase_record(30);
    pro121_phase_close();
}
"""
        with tempfile.TemporaryDirectory() as folder:
            exe = Path(folder)/'phase'
            subprocess.run(['cc','-std=c11','-Wall','-Werror','-x','c','-','-o',exe],
                           cwd=Path(__file__).resolve().parents[1],input=source,text=True,check=True)
            log = subprocess.check_output([exe],text=True)
        self.assertTrue(log.endswith('pro121-phase-end: v=1 count=1 invalid=1\n'))
        self.assertEqual(decode(log.rsplit('pro121-phase:',1)[0]),
                         (1,[i*10000+70000*(i>42) for i in range(1,6001)]))
