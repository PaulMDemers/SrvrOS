import unittest

from pro121_paired import collision, read_overlap, table


class PairedTest(unittest.TestCase):
    worker = [0,100,120,140,160,170,450,470,1,42]
    frame = [0,240,360,0,6,140,33,0,42,7,7,100,0]
    bulk = [0,210,410,3,33,6,1,512,1,140]

    def test_held_and_usb(self):
        self.assertTrue(read_overlap(self.worker,self.frame,[self.bulk])['usb_overlap'])
        for b in ([], [self.bulk[:-1]+[101]], [[0,210,290]+self.bulk[3:]]):
            r=read_overlap(self.worker,self.frame,b)
            self.assertTrue(r['worker_owner'])
            self.assertFalse(r['usb_overlap'])

    def test_after_release(self):
        frame=[0,490,690,1,1,0,0,267,43,7,7,100,0]
        self.assertFalse(read_overlap(self.worker,frame,[self.bulk])['worker_owner'])

    def test_inconsistent(self):
        for n,value in [(3,1),(4,0),(5,0),(6,3),(8,41)]:
            frame=self.frame.copy()
            frame[n]=value
            with self.assertRaises(ValueError):
                read_overlap(self.worker,frame,[self.bulk])
        with self.assertRaises(ValueError):
            read_overlap(self.worker,self.frame,[[0,90,410]+self.bulk[3:]])
        with self.assertRaises(ValueError):
            table('pro121-test: 18446744073709551616','test',1)

    def test_scanout_wrap(self):
        u=dict(nominal_consistent=True,rect=(0,0,16,8),pre=dict(line=1645),lines=1)
        self.assertTrue(collision(u))
        u['lines']=0
        self.assertFalse(collision(u))
        u['nominal_consistent']=False
        self.assertIsNone(collision(u))
