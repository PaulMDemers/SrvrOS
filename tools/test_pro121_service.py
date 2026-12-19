import unittest

from pro121_service import ALPHABET, unpack, verify


def packed(*values):
    result = ''
    for value in values:
        while value >= 32:
            result += ALPHABET[32 + (value & 31)]
            value >>= 5
        result += ALPHABET[value]
    return result


class ServiceTest(unittest.TestCase):
    def setUp(self):
        self.line = 'pro121-y: 0 ' + packed(12, 1, 12345678900, 900, 0, 0, 0)
        self.text = '\n'.join([
            'pro121-service: 1 250 4000 1',
            'pro121-frame: 0 12345678000 12345680000 1 1 0 0 2 1 0 0 0 0',
            'pro121-slice: 0 1 2 1 250 250', self.line])
        self.cost = dict(yields=[dict(graphics='framebuffer', caller='syscall_gfx_blit_copy')],
                         graphics=dict(framebuffer=dict(existing=1)))

    def test_delta_and_site_reuse(self):
        trace = self.line + packed(0, 1, 64, 222, 1, 2, 1)
        self.assertEqual(list(unpack(trace)), [[0,12,1,12345678900,900,0,0,0],
                                              [1,12,1,12345679864,222,1,2,1]])

    def test_bad_packing(self):
        for trace in (self.line[:-1], self.line+'!', self.line+'g',
                      self.line+'\n'+self.line, self.line+'\npro121-yield: 0',
                      'pro121-y: 0 '+packed(1,1,2**64,1,0,0,0)):
            with self.subTest(trace=trace), self.assertRaises(ValueError):
                list(unpack(trace))

    def test_threshold(self):
        self.assertEqual(verify(self.text,self.cost)['initial_yields'],1)
        for old, new in [('250 4000','250 250'), ('250 250','249 250'),
                         ('0 1 2 1','0 0 2 1'), ('1 1 0 0 2','1 2 0 0 2'),
                         ('12345680000','12345678910'), ('2 1 250','3 1 250')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                verify(self.text.replace(old,new),self.cost)

    def test_wrong_site(self):
        self.cost['yields'][0]['caller']='storage_bulk_transfer'
        with self.assertRaises(ValueError):
            verify(self.text,self.cost)

    def test_cumulative_receipts(self):
        from pro121_service import check_receipts
        for middle in (['session-a.log'], ['session-a.log', 'session-b.log']):
            files = {}
            data = b''
            for name in ['boot.log', *middle, 'exit.log']:
                data += f'workspace-log: snapshot={name} tail_limit=131072\n'.encode()
                files[name] = data
            self.assertEqual(check_receipts(data, files.get), len(files))
            files[middle[-1]] += b'x'
            with self.assertRaises(ValueError):
                check_receipts(data, files.get)

    def test_repeat_exclusion(self):
        from pro121_service import check_repeats
        lines = ['pro121-ref: 0 10 10 10', 'pro121-ref: 2 5000 5000 5000']
        copies, trials = [], []
        for i in range(16):
            start = 100 + i*100
            busy = i == 13
            owner = '0 5 45 33 0' if busy else '1 1 0 0 267'
            service = '0 0 0 0 0' if busy else '1 267 10 250 260'
            lines.append(f'pro121-frame: {i} {start} {start+40} {owner} 0 0 0 0 0')
            lines.append(f'pro121-slice: {i} {service}')
            copies.append(dict(begin=start-1,end=start+41,yields=dict(count=0 if busy else 10)))
            if i >= 4:
                trials.append(dict(frame=i,worker_owner=busy))
        text = '\n'.join(lines)
        self.assertEqual(check_repeats(text,copies,trials)['worker_fallback'],[13])
        trials[9]['worker_owner'] = False
        with self.assertRaises(ValueError):
            check_repeats(text,copies,trials)
        trials[9]['worker_owner'] = True
        copies[0]['yields']['count'] = 0
        with self.assertRaises(ValueError):
            check_repeats(text,copies,trials)
