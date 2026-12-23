"""Run each synthetic boot separately and parse the real adapter's output."""
import os
import re
from pathlib import Path
import subprocess
import unittest

from pro121_exclusion import routes
from hardware_boot import limine_config
from intel_display_capture import pro121_wake, pro121_retirement, pro121_traffic, pro121_timeline, pro121_guards, pro121_blitter, pro121_initialization


class ProCompletion(unittest.TestCase):
    def test_init_adapter(self):
        self.check_adapter('init')

    def test_stream_adapter(self):
        self.check_adapter('stream')

    def test_compare_adapter(self):
        self.check_adapter('compare')

    def test_linear_adapter(self):
        self.check_adapter('linear')

    def check_adapter(self, profile):
        from pro121_init_report import replay, survey
        from test_pro121_first import receipt, session, release
        exe = f'pro121-{profile}-adapter' + ('.exe' if os.name == 'nt' else '')
        path = Path(__file__).resolve().parents[1] / 'build' / 'tests' / exe
        cmd = (f'srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-bcs={profile} '
               'srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=' + 'a'*16)
        # Missing backing and late binding, then the RAM-only survey faults.
        # Stream adds one remote flag change and one torn read per walk.
        for case in range(21, {'init': 40, 'stream': 52, 'compare': 58, 'linear': 56}[profile]):
            with self.subTest(refusal=case):
                output = subprocess.check_output([str(path), str(case)], input=cmd+'\n', text=True,
                                                 env={k:v for k,v in os.environ.items() if k != 'PRO121_REPORT'})
                self.assertEqual(output.strip(), 'pre-wake refusal verified')
        for case, state in [(16, 'preserve_disabled'), (17, 'preserve_firmware'), (4, None), (15, None)]:
            text = subprocess.check_output([str(path), str(case)], input=cmd+'\n',
                                           text=True, env=dict(os.environ, PRO121_REPORT='1'))
            if state:
                self.assertEqual(text.splitlines()[0],
                                 'ram-survey: import=2 layout=2 watched=4 entries=1048576 private_frames=0')
                self.assertEqual(survey(text)['initialization']['state'], state)
                for old, new in [('protected=1', 'protected=0'), ('retire=0', 'retire=1'), ('grant=0', 'grant=1')]:
                    with self.assertRaises(ValueError):
                        survey(text.replace(old, new))
                logs = receipt()
                data = logs['boot.log'].decode().split('pro121-wake:')[0].replace('bcs=first', f'bcs={profile}')
                stream = profile != 'init'
                compare = profile == 'compare'
                linear = profile == 'linear'
                options = dict(stream=profile == 'stream', compare=compare, linear=linear)
                if stream:
                    for n in range(4):
                        data += f'pro121-page: sample={n} valid=11 drift=0 bme=1 pending=0 asls=1 swsci=1\n'
                    if linear:
                        data += 'pro121-linear: begin=7 end=8 checked=9 linear=1 unchanged=1 accepted=1\n'
                    if compare:
                        data += ('pro121-compare: begin=7 linear_end=8 grouped_start=9 end=10 '
                                 'linear=1 unchanged=1 grouped=1 accepted=1\n')
                    data += ('pro121-stream: layout=2 watched=4 entries=1048576 matches=3 ring=16 '
                             'shared=49154 guard=1 private_frames=0 writes=0 grant=0\n')
                    text, count = re.subn(r'pro121-clock: point0_done=\d+ released=\d+',
                                          'pro121-clock: point0_done=11 released=12', text)
                    self.assertEqual(count, 1)
                data += text + 'pro121-first: end=13 same_table=1 bound=1\n'
                data += 'list_running=1 receive_running=1 issued_or_active=0\ntranslation=0 root_present=1\n' * 2
                data += 'observed=1 fenced=1 domain_verified=0 live_allowed=0\n'
                for name in logs:
                    if name == 'exit.log':
                        data += 'pro121-efi-return: checkpoint=1 guards=1 workspace=8adf57e0\n'
                    data += f'workspace-log: snapshot={name} monotonic_us=1 total_before={len(data)} tail_limit=131072\n'
                    logs[name] = data.encode()
                result = replay(session, logs, release, **options)
                self.assertEqual(result['initialization']['state'], state)
                if linear:
                    self.assertEqual(result['classifier_ticks'], dict(begin=7, linear=1, recheck=1, end=9))
                if compare:
                    self.assertEqual(result['classifier_ticks'], dict(begin=7, linear=1, recheck=1, grouped=1, end=10))
                with self.assertRaises(ValueError):
                    replay(session, logs, release, stream=not stream)
                faults = [(b'bound=1', b'bound=0'), (b'fenced=1', b'fenced=0'),
                          (f'bcs={profile}'.encode(), b'bcs=' + b'x'*len(profile))]
                if stream:
                    faults.extend([(b'point0_done=11', b'point0_done=12'), (b'matches=3', b'matches=2'),
                                   (b'sample=3 valid', b'sample=2 valid'),
                                   (b'private_frames=0', b'private_frames=1'), (b'pro121-stream:', b'pro121-absent:')])
                if linear:
                    faults.extend([(b'linear=1', b'linear=0'), (b'unchanged=1', b'unchanged=0'),
                                   (b'accepted=1', b'accepted=0'), (b'checked=9', b'checked=8'),
                                   (b'pro121-linear:', b'pro121-absent:')])
                if compare:
                    faults.extend([(b'linear=1', b'linear=0'), (b'grouped=1', b'grouped=0'),
                                   (b'unchanged=1', b'unchanged=0'), (b'accepted=1', b'accepted=0'),
                                   (b'linear_end=8', b'linear_end=9'), (b'pro121-compare:', b'pro121-missing:')])
                for old, new in faults:
                    with self.assertRaises(ValueError):
                        replay(session, {k: v.replace(old, new) for k, v in logs.items()}, release, **options)
            else:
                with self.assertRaises(ValueError):
                    survey(text)

    def test_first_adapter(self):
        exe = 'pro121-first-adapter' + ('.exe' if os.name == 'nt' else '')
        path = Path(__file__).resolve().parents[1] / 'build' / 'tests' / exe
        cmd = ('srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-bcs=first '
               'srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=' + 'a'*16)
        for case in (2, 4, 15, 16, 17):
            with self.subTest(case=case):
                text = subprocess.check_output([str(path), str(case)], input=cmd+'\n',
                                               text=True, env=dict(os.environ, PRO121_REPORT='1'))
                state = {16: 1, 17: 2}.get(case, 0)
                self.assertIn(f'pro121-first: inherited={state} first=16111 pages=16 stable=0 writes=0 retire=0 grant=0', text)

    def test_adapter(self):
        exe = 'pro121-wake-adapter' + ('.exe' if os.name == 'nt' else '')
        path = Path(__file__).resolve().parents[1] / 'build' / 'tests' / exe
        cfg = limine_config('a'*16, 'ram-usb-v1-pro121-wake-desktop-8adf57e0')
        cmd = cfg.split('cmdline: ')[1].splitlines()[0]
        for case in range(21):
            with self.subTest(case=case):
                text = subprocess.check_output([str(path), str(case)], input=cmd+'\n',
                                               text=True, env=dict(os.environ, PRO121_REPORT='1'))
                self.assertEqual(text.count('pro121-port: bcs_sealed=1 firmware_excluded=0 peers_excluded=0 grant=0'), 1)
                if case >= 18:
                    with self.assertRaises(ValueError):
                        routes(text, {}, {})
                    continue
                if case in (16,17):
                    wake=pro121_wake(text)
                    completion=pro121_retirement(text,wake)
                    trace=pro121_timeline(text,wake,completion)
                    guards=pro121_guards(text,wake,trace)
                    bcs=pro121_blitter(text,wake,guards,trace)
                    observation = routes(text, wake, bcs)
                    self.assertFalse(observation['ownership_verified'] or observation['retirement_allowed'])
                    self.assertEqual(observation['changed'], ['parm_nonzero','parm_changed'] if case==17 else [])
                    for old, new in [('phase=2 begin=', 'phase=1 begin='), ('subsystem=013f106b','subsystem=011b106b'),
                                     ('ownership=0','ownership=1'), ('acpi=128','acpi=0'), ('wake_begin=', 'wake_begin=9')]:
                        with self.assertRaises(ValueError):
                            routes(text.replace(old,new), wake, bcs)
                    policy=pro121_initialization(text,wake,completion,bcs,require_port=True)
                    self.assertTrue(policy['bcs_software_sealed'])
                    self.assertFalse(policy['firmware_excluded'] or policy['peers_excluded'])
                    port=next(line for line in text.splitlines() if line.startswith('pro121-port:'))
                    legacy=text.replace(port,'')
                    self.assertNotIn('bcs_software_sealed',pro121_initialization(legacy,wake,completion,bcs))
                    for bad in ('',port+'\n'+port,port.replace('sealed=1','sealed=0'),
                                port.replace('firmware_excluded=0','firmware_excluded=1'),
                                port.replace('peers_excluded=0','peers_excluded=1'),port.replace('grant=0','grant=1')):
                        with self.assertRaises(ValueError):
                            pro121_initialization(text.replace(port,bad),wake,completion,bcs,require_port=True)
                    self.assertEqual(policy['state'],'preserve_disabled' if case==16 else 'preserve_firmware')
                    self.assertFalse(policy['retirement_allowed'] or policy['mapping_allowed'])
                    for old,new in [('protected=1','protected=0'),('backing=1','backing=0'),
                                    ('first=16111','first=16110'),('pages=16 protected','pages=15 protected'),
                                    (f'pro121-init: state={case-15}','pro121-init: state=0')]:
                        with self.assertRaises(ValueError):
                            pro121_initialization(text.replace(old,new),wake,completion,bcs)
                    with self.assertRaises(ValueError):
                        pro121_initialization(text,wake,dict(completion,flip_wait=16),bcs)
                    self.assertIn(f'pro121-init: state={case-15} first=16111 pages=16 protected=1 backing=1 writes=0 retire=0 grant=0',text)
                    continue
                if case not in (0, 13):
                    with self.assertRaises(ValueError):
                        pro121_retirement(text, pro121_wake(text))
                    continue
                result = pro121_retirement(text, pro121_wake(text))
                self.assertEqual(result['transactions_pending'], [case == 13]*2)
                self.assertEqual(result['tlb_pending'], 4 if case else 0)
                self.assertEqual(result['flip_wait'], 16 if case else 0)
                self.assertEqual(result['mismatch'], 1 if case else 0)
                self.assertFalse(result['mapping_allowed'] or result['invalidation_issued'])

                trace=pro121_timeline(text,pro121_wake(text),result)
                series=pro121_guards(text,pro121_wake(text),trace)
                bcs=pro121_blitter(text,pro121_wake(text),series,trace)
                self.assertEqual(pro121_initialization(text,pro121_wake(text),result,bcs)['state'],'blocked')
                self.assertFalse(bcs['mapping_allowed'] or bcs['retirement_proved'])
                self.assertEqual([p['enabled'] for p in bcs['samples']],[case==13]+[False]*4)
                self.assertEqual([c['fields'] for c in bcs['changes']],[['start','ctl']] if case else [])
                for old,new in [('point=4 begin_us=', 'point=3 begin_us='),
                                ('samples=5 complete=1','samples=5 complete=0')]:
                    with self.assertRaises(ValueError):
                        pro121_blitter(text.replace(old,new),pro121_wake(text),series,trace)
                self.assertTrue(series['timing_matched'])
                self.assertFalse(series['mapping_allowed'] or series['cause_established'])
                self.assertEqual(series['engine_ack_open'],case==13)
                self.assertTrue(trace['timing_matched'])
                self.assertFalse(trace['mapping_allowed'])
                self.assertEqual(trace['engine_ack_open'],case==13)
                traffic=pro121_traffic(text)
                self.assertTrue(traffic['stable'])
                self.assertFalse(traffic['traffic_held'] or traffic['mapping_allowed'])
                for row in traffic['samples']:
                    for key in ('arbiter_open','engines_open','widi_open','gam_idle'):
                        self.assertEqual(row[key],case==13)
                    self.assertEqual(row['slice_mask'],3 if case else 0)
                    self.assertFalse(row['reset_overlap'])
                for old,new in [('words=23','words=22'),('requests=0','requests=1'),
                                ('first=5','first=0'),('first=20 data=','first=20 data=4294967295,')]:
                    with self.assertRaises(ValueError):
                        pro121_traffic(text.replace(old,new,1))
                if case==13:
                    changed=pro121_traffic(text.replace('first=0 data=95,95,0,','first=0 data=95,95,4,',1))
                    self.assertFalse(changed['stable'])
                    self.assertTrue(changed['samples'][0]['reset_overlap'])

    def test_idle_messages(self):
        # Pro12,1 native packet order, including the render context mask.
        first=[255,127,0,0xc0001f,31,31,31,31,31,0,31,0,0,0,0,1,1174405760,227,0,0,255,127,0]
        def decode(second):
            lines=['pro121-traffic: passes=2 words=23 requests=0 grants=0']
            for n,words in enumerate((first,second)):
                for j in range(0,23,5):
                    data=','.join(map(str,words[j:j+5]))
                    lines.append(f'pro121-traffic: pass={n} first={j} data={data}')
            return pro121_traffic('\n'.join(lines))

        same=decode(first)
        self.assertTrue(same['stable'])
        self.assertFalse(same['idle_message_only'])
        second=first.copy()
        second[3:8]=[0xc00010,16,16,16,16]
        report=decode(second)
        self.assertFalse(report['stable'])
        self.assertTrue(report['idle_message_only'] and report['engine_ack_stable'])
        self.assertEqual(report['engine_xor'],[15]*5)
        self.assertEqual(report['changed_words'],list(range(3,8)))
        for n,sample in enumerate(report['samples']):
            for i,msg in enumerate(sample['idle_messages']):
                self.assertEqual(msg['offset'],0x8000+4*i)
                self.assertEqual(msg['register'],'MSG_IDLE_'+('CS','VCS0','VCS1','BCS','VECS')[i])
                for key in ('idle','gt_c6_allowed','primary_gate_allowed'):
                    self.assertEqual(msg[key],n==0)
                self.assertIs(msg['secondary_gate_allowed'],n==0 if i==0 else None)
                self.assertTrue(msg['go_ack'])
                self.assertFalse(msg['flush_block_ack'])
        for index,mask in ((3,16),(7,32),(3,64),(3,0x400000),(8,1),(22,1)):
            mixed=second.copy()
            mixed[index]^=mask
            result=decode(mixed)
            self.assertFalse(result['idle_message_only'] or result['stable'])
            self.assertEqual(result['engine_ack_stable'],mask not in (16,32))
            self.assertFalse(result['mapping_allowed'] or result['traffic_held'])

    def test_timeline(self):
        def parse(starts,edit=None):
            rows=['pro121-time: samples=6 complete=1']
            for i,t in enumerate(starts):
                value=31 if i!=1 else 16
                rows.append(f'pro121-time: window={i//3} point={i%3} start_us={t} end_us={t+2} idle={value},31,31,31,31')
            log='\n'.join(rows)
            if edit:
                log=log.replace(*edit,1)
            return pro121_timeline(log,dict(elapsed_us=100000),dict(elapsed_us=30000))

        times=[1000,11000,21000,40000,50400,60500]
        result=parse(times)
        self.assertTrue(result['timing_matched'])
        self.assertEqual(result['quiet_lag_us'],[0,400,500])
        self.assertEqual(result['audit_xor'],[[15,0,0,0,0]]*2)
        self.assertEqual(result['quiet_xor'],[[0]*5]*2)
        self.assertFalse(parse(times[:-1]+[61001])['timing_matched'])
        self.assertFalse(parse(times,('idle=31','idle=63'))['engine_ack_open'])
        for bad in (times[:-1],times[:-1]+[59999],times[:-1]+[100000],
                    [1000,11000,31002,40000,50400,70600]):
            with self.assertRaises(ValueError):
                parse(bad)
        for edit in [('complete=1','complete=0'),('point=1','point=0'),
                     ('idle=31','idle=4294967295'),('end_us=1002','end_us=999'),
                     ('start_us=11000','start_us=1002')]:
            with self.assertRaises(ValueError):
                parse(times,edit)

    def test_guard_comparison(self):
        rows=['pro121-guard: awake_us=100 samples=10 complete=1 slot_us=2500']
        for b,schedule in enumerate(((0,2,0,0,2),(0,0,2,2,0))):
            for i,extra in enumerate(schedule):
                t=110+50000*b+3300*i
                idle=16 if extra else 31
                rows.append(f'pro121-guard: block={b} point={i} extra={extra} extra_us={extra*800} '
                            f'start_us={t} end_us={t+2} idle={idle},31,31,31,31')
        def decode(edit=None):
            log='\n'.join(rows)
            if edit:
                log=log.replace(*edit,1)
            return pro121_guards(log,dict(elapsed_us=70000),
                                 dict(audit=[dict(start_us=20000)],quiet=[dict(end_us=49000)]))
        report=decode()
        self.assertEqual(report['first_delay_us'],10)
        self.assertEqual(report['groups']['usual']['busy_endpoints'],0)
        self.assertEqual(report['groups']['extra']['busy_endpoints'],4)
        self.assertEqual(report['groups']['extra']['became_busy'],3)
        self.assertEqual(report['groups']['usual']['became_idle'],2)
        rows.extend(['pro121-guard: 1 900 0 0 0','pro121-coverage: 0'])
        self.assertEqual(decode(),report)
        for bad in ('1 900 0 0', '1 900 0 0 0\npro121-guard: 1 900 0 0 0'):
            with self.assertRaises(ValueError):
                decode(('1 900 0 0 0',bad))
        del rows[-2:]
        self.assertFalse(decode(('extra_us=1600','extra_us=2600'))['timing_matched'])
        self.assertFalse(decode(('idle=31','idle=63'))['engine_ack_open'])
        for edit in [('complete=1','complete=0'),('point=2','point=3'),('extra=2','extra=0'),
                     ('idle=16','idle=4294967295'),('extra_us=1600','extra_us=0'),
                     ('awake_us=100','awake_us=111'),('start_us=3410','start_us=2300'),
                     ('end_us=112','end_us=109'),('end_us=63312','end_us=70001')]:
            with self.assertRaises(ValueError):
                decode(edit)

    def test_blitter_boundaries(self):
        raw=dict(tail=0,head=0,start=0,ctl=0,lo=1,hi=0)
        wake=dict(elapsed_us=50000,samples=[{'bcs0':raw}]*2)
        guards=dict(awake_us=100,early=[dict(start_us=110),dict(end_us=10000)],
                    late=[dict(end_us=45000)])
        timeline=dict(audit=[dict(start_us=21000)])
        def decode(change_point=-1,edit=None):
            rows=['pro121-bcs: samples=5 complete=1 base=139264 writes=0']
            for i,t in enumerate((101,10100,15000,20000,46000)):
                row=f'pro121-bcs: point={i} begin_us={t} end_us={t+2} tail=0 head=0 start=0 ctl=0 lo=1 hi=0'
                if i==change_point:
                    row=row.replace(*edit)
                rows.append(row)
            return pro121_blitter('\n'.join(rows),wake,guards,timeline)
        self.assertFalse(decode()['changes'])
        busy=decode(4,('tail=0','tail=8'))
        self.assertTrue(busy['samples'][-1]['pending'])
        self.assertEqual(busy['changes'][0]['fields'],['tail'])
        self.assertFalse(busy['mapping_allowed'])
        for point,edit in ((0,('end_us=103','end_us=111')),
                           (1,('begin_us=10100','begin_us=9999')),
                           (2,('ctl=0','ctl=1')),
                           (3,('start=0','start=4096')),
                           (4,('hi=0','hi=4294967295')),
                           (4,('46000','44999')),
                           (4,('end_us=46002','end_us=45999'))):
            with self.assertRaises(ValueError):
                decode(point,edit)
