"""Exercise geometry, capture timing and rejection of misattributed copies."""
import unittest
from pro121_launch import LARGE, EXTREME, SHARED, FOURTH
from pro121_turn import bounds, classify, rectangles, size_reason


class Turn(unittest.TestCase):
    def test_bounds(self):
        for x,y,reason in [(96,24,'area'),(40,34,'height'),(64,36,'both'),(64,16,'fits')]:
            r=bounds(128,160,128+x,160+y)
            self.assertEqual(r,(256,320,1024+2*x,768+2*y))
            self.assertEqual(r,bounds(128+x,160+y,128,160))
            self.assertEqual(size_reason(*r[2:]),reason)
        self.assertEqual(size_reason(1200,800),'fits')
        self.assertEqual(size_reason(1152,832),'fits')
        self.assertEqual(bounds(-346,688,-320,680),(0,1360,384,240))

    def test_turns(self):
        # Disregard a tiny wobble, a slow reversal and motion before a re-grab.
        scan=dict(frames=[dict(ordered_us=1)]*96,guard=dict(moves=6,phases={
            'startup':dict(rectangles=0),'sample':dict(rectangles=0)}))
        rows=['pro121-turn-end: 6 0 6']
        rects=[]
        x=128
        for i,(t,dx,flags) in enumerate([(10,96,3),(20000,-1,2),(75010,-96,2),
                                        (151000,96,6),(165000,-96,3),(185000,96,6)]):
            rows.append(f'pro121-turn: {i} {t} {i} 1 1 {flags} {x} 160 {x+dx} 160 506 376')
            rects.append(dict(first_us=t+10,rect=bounds(x,160,x+dx,160)))
            x+=dx
        text='\n'.join(rows)
        batches,starts,releases=classify(text,scan,rects)
        self.assertEqual((starts,releases),(2,2))
        self.assertEqual([b['kind'] for b in batches],['first','early','reverse','steady','first','reverse'])
        for a,b in [('6 0 6','6 1 6'),('1 20000 1','1 20000 0'),('10 0 1 1 3','10 0 1 1 2'),
                    ('0 10 0','0 21 0'),('0 10 0 1','0 10 0 0')]:
            with self.assertRaises(ValueError):classify(text.replace(a,b,1),scan,rects)

    def test_sampled_redraw(self):
        scan=dict(frames=[dict(ordered_us=5,x=128,y=160)]*96+[
            dict(begin_us=40,ordered_us=55,x=192,y=176,dx=128,dy=32,events=1)],
            guard=dict(moves=0,phases={'startup':dict(rectangles=0),'sample':dict(rectangles=2)}))
        rects=[dict(first_us=t,end_us=t+4,left=1,update=i+1,rect=(256,320,1152,800))
               for i,t in enumerate((20,45))]
        text=FOURTH+"""
pro121-guard: 1 100 0 0 0
pro121-turn-end: 2 0 2
pro121-turn: 0 10 0 1 3 3 128 160 128 160 506 376 0 25
pro121-turn: 1 35 1 1 1 6 128 160 192 176 506 376 37 54"""
        batches,starts,releases=classify(text,scan,rects)
        self.assertEqual((starts,releases),(1,1))
        self.assertEqual([b['kind'] for b in batches],['redraw','first'])
        for old,new in [('1 3 3','1 1 3'),('128 160 128 160','129 160 129 160'),
                        ('0 25','0 41'),('192 176','128 160'),('0 1 3 3','0 0 3 3')]:
            with self.assertRaises(ValueError):
                classify(text.replace(old,new,1),scan,rects)

    def test_decision(self):
        text="""pro121-guard: 1 9000 0 0 0
pro121-pass: 0 3 2 100 0 16 0 0 0 0
pro121-rect-end: 1 0
pro121-rect: 0 101 256 320 1216 816 3 0 500 1500 2 0"""
        phases=dict(startup=dict(rectangles=0),sample=dict(rectangles=0),
                    sustained=dict(rectangles=1,bytes=3969024,strips=63,hits=2,unknown=0,
                                   retries=0,controls=0,limits=0,sizes=1,max_write_us=1500))
        scan=dict(guard=dict(phases=phases),intersections=[],uncertain=[])
        self.assertEqual(rectangles(text,scan,[],False)[0]['reason'],'area')
        for a,b in [('816 3','816 0'),('1500 2','1500 1'),('1 0\n','1 1\n'),('101','99'),('3 0 500','3 1 500')]:
            with self.assertRaises(ValueError):rectangles(text.replace(a,b,1),scan,[],False)

    def test_large_decision(self):
        text=LARGE+'''
pro121-guard: 1 9000 0 0 0
pro121-pass: 0 3 2 100 0 16 0 0 0 0
pro121-rect-end: 1 0
pro121-rect: 0 101 256 320 1216 816 0 1 1144 1800 0 0'''
        phases=dict(startup=dict(rectangles=0,overrun=0),sample=dict(rectangles=0,overrun=0),
                    sustained=dict(rectangles=1,bytes=3969024,strips=63,hits=0,unknown=0,
                                   retries=1,controls=0,limits=0,sizes=0,max_write_us=1800,overrun=0))
        scan=dict(guard=dict(phases=phases),intersections=[],uncertain=[])
        self.assertEqual(rectangles(text,scan,[],False)[0]['reason'],'fits')
        with self.assertRaises(ValueError):rectangles(text.replace('1144','1143'),scan,[],False)
        phases['sustained']['max_write_us']=1801
        late=text.replace('1144 1800','1144 1801')
        with self.assertRaises(ValueError):rectangles(late,scan,[],False)
        phases['sustained']['overrun']=1
        self.assertEqual(rectangles(late,scan,[],False)[0]['write_us'],1801)

    def test_third_timing(self):
        text=EXTREME+'''
pro121-guard: 1 20000 0 0 0
pro121-pass: 0 3 2 100 0 16 0 0 0 0
pro121-rect-end: 1 0
pro121-rect: 0 201 256 320 1630 980 0 1 1308 2400 0 0 4000 3'''
        empty=dict(rectangles=0,overrun=0,max_wait_us=0)
        phases=dict(startup=empty,sample=empty,
                    sustained=dict(rectangles=1,bytes=6389600,strips=98,hits=0,unknown=0,
                                   retries=1,controls=0,limits=0,sizes=0,max_write_us=2400,
                                   overrun=0,max_wait_us=4003))
        scan=dict(guard=dict(phases=phases),intersections=[],uncertain=[])
        r=rectangles(text,scan,[],False)[0]
        self.assertEqual((r['budget_us'],r['wait_us'],r['end_us']),(2400,4000,6600))
        for old,new in [('4000 3','4001 3'),('4000 3','3997 6'),('1308','1307'),('0 1 1308','0 0 1308'),
                        ('0 1 1308','3 1 1308'),('4000 3','4000')]:
            with self.assertRaises(ValueError):rectangles(text.replace(old,new),scan,[],False)

    def test_release_completion(self):
        text=EXTREME+'''
pro121-guard: 1 20000 0 0 0
pro121-turn-end: 1 0 1
pro121-turn: 0 100 0 1 3 7 128 160 431 266 506 376 120 6601'''
        scan=dict(frames=[dict(ordered_us=1)]*96,guard=dict(moves=1,phases={
            'startup':dict(rectangles=0),'sample':dict(rectangles=0)}))
        rects=[dict(first_us=201,end_us=6600,rect=[256,320,1630,980])]
        batches,starts,releases=classify(text,scan,rects)
        self.assertEqual((starts,releases),(1,1))
        self.assertEqual((batches[0]['position'],batches[0]['release_us']),([431,266],6481))
        for bad in ['99 6601','120 6599','0 6601','6602 6601','120 20001']:
            with self.assertRaises(ValueError):classify(text.replace('120 6601',bad),scan,rects)

    def test_shared_wait(self):
        text=SHARED+'''
pro121-guard: 1 30000 0 0 0
pro121-pass: 0 3 2 100 0 16 0 0 0 0
pro121-shared-wait: 10000 2 0
pro121-rect-end: 3 0
pro121-rect: 0 201 0 104 96 96 0 1 350 12 0 0 8037 1 2 8000
pro121-rect: 1 8400 0 104 96 96 0 1 350 12 0 0 1960 1 1 1963
pro121-rect: 2 11000 0 104 96 96 0 1 350 12 0 0 8001 1 1 8000'''
        empty=dict(rectangles=0,overrun=0,max_wait_us=0)
        phases=dict(startup=empty,sample=empty,
                    sustained=dict(rectangles=3,bytes=110592,strips=3,hits=0,unknown=0,
                                   retries=3,controls=0,limits=0,sizes=0,max_write_us=12,
                                   overrun=0,max_wait_us=8038))
        scan=dict(guard=dict(phases=phases),intersections=[],uncertain=[])
        rows=rectangles(text,scan,[],False)
        self.assertEqual([r['spent_before_us'] for r in rows],[0,8037,0])
        self.assertEqual([r['update'] for r in rows],[1,1,2])
        for old,new in [('10000 2 0','10000 2 1'),('10000 2 0','10000 1 0'),
                        ('1 1963','1 1964'),('1 1963','2 1963'),('2 8000','2 8038'),
                        ('2 8000','2 0'),('2 8000','1 8000')]:
            with self.assertRaises(ValueError):rectangles(text.replace(old,new,1),scan,[],False)
