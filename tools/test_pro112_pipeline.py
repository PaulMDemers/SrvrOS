import unittest

from pro112_pipeline import DIGITS, join, summary


def encode(*values):
    return ''.join(DIGITS[(v >> shift) & 63] for v in values for shift in (12, 6, 0))


class Pipeline(unittest.TestCase):
    def setUp(self):
        self.proof = dict(vm=False, frames=3, moves=2, tiles=10351, elapsed_us=14500000)
        self.motion = dict(frames=3, intervals=[1, 2, 1, 1], latch_frames=[1]*4)
        self.client = 'pipe112-u: 1 '+encode(2, 20, 14000, 2000, 17200, 1600,
                                          3, 10, 7000, 1000, 8350, 900)
        self.kernel = 'pipe112-k: 1 '+encode(0, 0, 5175, 4000, 50, 4500, 50, 500, 3500, 5,
                                           0, 16100, 5175, 3000, 50, 3500, 50, 500, 10000, 5,
                                           0, 8300, 1, 200, 50, 10, 50, 500, 7500, 5)

    def test_join(self):
        rows = join(self.client+'\n'+self.kernel, self.proof, self.motion)
        self.assertEqual(rows[0]['to_arm'], 23205)
        self.assertEqual(rows[0]['other_before_arm'], 85)
        self.assertEqual(rows[0]['syscall_other'], 95)
        self.assertEqual(rows[1]['refreshes'], 1)
        self.assertEqual(summary(rows)['median']['compose'], 10500)

    def test_gaps(self):
        log = self.client+'\n'+self.kernel+'\ngap112-u: 1 '
        good = encode(3,25,5,3,10,6,1,1)
        def sample(seq=2,ready=4,clients=8):
            return encode(seq,10,5,ready,2,clients,2,1)
        rows = join(log+sample()+good, self.proof, self.motion)
        self.assertEqual((rows[0]['between'],rows[0]['ready']), (80,32))
        for bad in [sample(3),sample(ready=6),sample(clients=9),sample()[:-1]]:
            with self.assertRaises(ValueError):
                join(log+bad+good, self.proof, self.motion)

    def test_reject(self):
        log = self.client+'\n'+self.kernel
        for bad in [self.client, self.kernel, log[:-1], log+'\n'+self.client,
                    log.replace('k: 1','k: 2'), log.replace(encode(3,10),encode(2,10)),
                    log.replace(encode(3500),encode(262143)),
                    log.replace(encode(16100),encode(100)),
                    log.replace(encode(17200),encode(17000)),
                    log.replace(encode(5175),encode(5174))]:
            with self.assertRaises(ValueError):
                join(bad, self.proof, self.motion)

    def test_vm(self):
        log = self.client+'\npipe112-k: 1 '+''.join(
            encode(0, 123 if n else 0, 5175 if n<2 else 1, 50, 0, 0, 0, 0, 0, 0)
            for n in range(3))
        proof = dict(self.proof, vm=True)
        self.assertEqual(len(join(log, proof)), 2)
        with self.assertRaises(ValueError):
            join(self.client+'\n'+self.kernel, proof)

    def test_delta_accounting(self):
        base = (self.client+'\n'+self.kernel+'\nreuse112-user: moves=2 reused=2\n'
                'reuse112-k: 1 '+encode(5175,5,3520)*2)
        trace = base+encode(12,0,3)
        rows = join(trace, self.proof, self.motion)
        self.assertEqual((rows[-1]['candidates'],rows[-1]['lines']), (12,3))
        for bad in [base,base+encode(0,0,1),base+encode(12,0,65),base+encode(12,0,0),
                    trace.replace('reused=2','reused=0'),trace.replace('moves=2','moves=1')]:
            with self.assertRaises(ValueError):
                join(bad,self.proof,self.motion)
