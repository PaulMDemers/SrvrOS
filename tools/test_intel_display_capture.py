import re
import os
from pathlib import Path
import subprocess
import unittest
from intel_display_capture import capture_result, pro121_layout, pro121_backing, pro121_fences, pro121_psr, pro121_cpu, pro121_private, pro121_page, pro121_classification, pro121_shared, pro121_gt


class CaptureTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root=Path(__file__).resolve().parents[1]
        cls.text=subprocess.check_output([str(root/'build/tests'/('intel-display-probe'+('.exe' if os.name=='nt' else ''))),'--report'],text=True)

    def test_air71_hotplug(self):
        root=Path(__file__).resolve().parents[1]
        exe=root/'build/tests'/('intel-display-probe'+('.exe' if os.name=='nt' else ''))
        command=('srvros.storage=ram srvros.workspace-volume=6ada85bb '
                 'srvros.desktop-release=0123456789abcdef srvros.capture=intel-display '
                 'srvros.intel-hpd=read-only srvros.capture-failure=reboot')
        def run(case, line=command):
            return subprocess.check_output([str(exe),'--air71-hpd',case,line],text=True)
        report='laptop-capture: boot options='+command+'\n'+run('observe')
        proof=capture_result(report)['hotplug']
        self.assertEqual([(e['port'],e['high']) for e in proof['events']],[('B',True),('B',False)])
        for bad in [report.replace('changed=1','changed=0'), report.replace('sample=100','sample=101'),
                    report.replace('srvros.intel-hpd=read-only ', ''),report.replace('sample=9 ', 'sample=1 ')]:
            with self.assertRaises(ValueError):
                capture_result(bad)
        self.assertIn('intel-hpd: v=1 status=observed samples=101 retained=0',report)
        edges=[line.split() for line in report.splitlines()
               if line.startswith('intel-hpd-level:') and not line.endswith('changed=0')]
        self.assertEqual([(row[1],row[-2],row[-1]) for row in edges],
                         [('sample=9','high=5','changed=1'),('sample=20','high=4','changed=1')])
        for case,status in [('map','map-failed'),('float','register-invalid'),
                            ('read','register-invalid'),('clock','clock-invalid'),
                            ('drift','unstable'),('retain','mapping-retained')]:
            text=run(case)
            self.assertIn('intel-hpd: v=1 status='+status+' ',text)
            self.assertNotIn('intel-hpd-level:',text)
        for bad in [command+' extra',command.replace('read-only','enable')]:
            self.assertNotIn('intel-hpd:',run('refuse',bad))

    def test_pro121_observer_only(self):
        root=Path(__file__).resolve().parents[1]
        exe=root/'build/tests'/('intel-display-probe'+('.exe' if os.name=='nt' else ''))
        text=subprocess.check_output([str(exe),'--pro121-report'],text=True)
        report=capture_result(text,pro121=True)
        self.assertTrue(report['observation_complete'])
        self.assertFalse(report['scanout_ownership'] or report['physical_tearfree'])
        self.assertEqual(report['rows']['relation'][0]['linear_relation'],1)
        self.assertTrue(report['active_pipes'][0]['panel_geometry'])
        self.assertEqual(report['active_pipes'][0]['frame_delta'],1)
        with self.assertRaises(ValueError):
            capture_result(text)
        for bad in (self.text,text.replace('linear_relation=1','linear_relation=0'),text.replace('pitch=10240','pitch=6144'),text.replace('maps=9','maps=8')):
            with self.assertRaises(ValueError):
                capture_result(bad,pro121=True)

    def test_pro121_fence_scan(self):
        root=Path(__file__).resolve().parents[1]
        exe=root/'build/tests'/('intel-display-probe'+('.exe' if os.name=='nt' else ''))
        def fixture(suffix):
            text=subprocess.check_output([str(exe),'--pro121-fence'+suffix],text=True)
            return text,pro121_backing(text,capture_result(text,pro121=True)['inherited_layout'])
        text,b=fixture('s')
        self.assertIn('intel-connector: v=1 transcoder=3 port=A pipe=0 link=edp source=2560x1600',text)
        self.assertNotIn('intel-connector:',self.text)
        report=pro121_fences(text,b)
        self.assertEqual(report['windows'],{0:dict(first=0,end=8192,pitch=10240,y=0)})
        self.assertEqual(report['candidate_page'],8192)
        self.assertFalse(report['flip_allowed'] or report['ownership_verified'])
        for old,new in [('end=8192','end=8193'),('first=8192','first=8193'),('maps=1064','maps=1063'),
                        ('pass=1 us=', 'pass=0 us='),('writes=0','writes=1'),('fenced=1','fenced=0')]:
            with self.assertRaises(ValueError):
                pro121_fences(text.replace(old,new),b)
        for mode,reason in [('-alias',7),('-reserved',5)]:
            report=pro121_fences(*fixture(mode))
            self.assertIsNone(report['candidate_page'])
            self.assertEqual(report['reason'],reason)
        for mode in ('-short','-drift'):
            bad,b=fixture(mode)
            self.assertIn('complete=0',bad)
            with self.assertRaises(ValueError):
                pro121_fences(bad,b)

    def test_pro121_psr(self):
        root=Path(__file__).resolve().parents[1]
        exe=root/'build/tests'/('intel-display-probe'+('.exe' if os.name=='nt' else ''))
        def fixture(mode):
            text=subprocess.check_output([str(exe),'--pro121-fence-'+mode],text=True)
            backing=pro121_backing(text,capture_result(text,pro121=True)['inherited_layout'])
            return text,pro121_fences(text,backing)

        text,scan=fixture('psr')
        self.assertEqual(scan['reason'],6)
        self.assertIsNone(scan['candidate_page'])
        result=pro121_psr(text,scan)
        self.assertEqual(result['run_gpu_pages'],[8704,16127])
        self.assertEqual(result['run_stolen_pages'],[8705,16128])
        self.assertEqual(result['span_gpu_pages'],[8704,12864])
        self.assertEqual(result['span_stolen_pages'],[8705,12865])
        self.assertFalse(result['enabled'] or result['flip_allowed'] or result['ownership_verified'])
        self.assertEqual(result['fields']['state'],0)
        self.assertEqual(result['fields']['link'],1)
        self.assertEqual(pro121_psr(text.replace('status=67108864','status=67108896'),scan)['fields']['unknown'],32)
        for old,new in [('samples=4','samples=3'),('status=67108864','status=0'),
                        ('8704..12864','8640..12800'),('8705..12865','8706..12866'),
                        ('8705..16128','8706..16129'),('8704..12864','8704..12863'),
                        ('ownership=none','ownership=owned')]:
            with self.assertRaises(ValueError):
                pro121_psr(text.replace(old,new),scan)
        with self.assertRaises(ValueError):
            pro121_psr(text+text,scan)
        busy=pro121_psr(*fixture('busy'))
        self.assertTrue(busy['enabled'] and busy['fields']['aux_error'] and busy['fields']['aux_sending'])
        self.assertEqual(busy['fields']['state'],3)
        self.assertFalse(busy['flip_allowed'])
        for mode in ('alias','reserved'):
            self.assertEqual(pro121_psr(*fixture(mode))['span_gpu_pages'],[0,0])
        drift=subprocess.check_output([str(exe),'--pro121-fence-psr-drift'],text=True)
        self.assertIn('complete=0 reason=2',drift)
        self.assertNotIn('pro121-psr:',drift)

    def test_pro121_cpu(self):
        scan=dict(reason=6,aux=4,reader_mismatches=0,entries=1048576,usable_limit_pages=16128,
                  windows={0:dict(first=0,end=8704,pitch=10240,y=0)})
        psr=dict(control=0x100001,status=0x4000000,run_gpu_pages=[8704,16127],
                 run_stolen_pages=[8705,16128],span_gpu_pages=[8704,12864],span_stolen_pages=[8705,12865])
        rows=['pro121-cpu: begin temporary exclusion']
        for view in range(2):
            for i,pat in enumerate((6,4,7,0)):
                rows.append(f'pro121-cpu: view={view} index={i} mtrr=0 pat={pat} effective=0')
        rows.append('pro121-cpu: result=0 stable=1 tagged=4160 data=0 aperture=0 data_pat=255 aperture_pat=255 '
                    'guard_error=0 entered=1 checked=1 closed=1 fenced=1 writes=0 ownership=none')
        text='\n'.join(rows)
        result=pro121_cpu(text,scan,psr)
        self.assertTrue(result['temporary_exclusion_closed'])
        self.assertEqual(result['strict_uc_indices'],[3])
        self.assertFalse(result['ownership_verified'] or result['flip_allowed'])
        refused=text.replace('entered=1 checked=1 closed=1','entered=0 checked=0 closed=0')
        for code,old,new in ((5,'tagged=4160','tagged=4159'),(6,'data=0 aperture=0 data_pat=255',
                               'data=12 aperture=0 data_pat=3'),(7,'guard_error=0','guard_error=12')):
            record=pro121_cpu(refused.replace('result=0',f'result={code}').replace(old,new),scan,psr)
            self.assertFalse(record['temporary_exclusion_closed'])
        for old,new in [('effective=0','effective=6'),('closed=1','closed=0'),('tagged=4160','tagged=4159'),
                        ('fenced=1','fenced=0'),('writes=0','writes=1'),('index=3','index=2')]:
            with self.assertRaises(ValueError):
                pro121_cpu(text.replace(old,new),scan,psr)
        with self.assertRaises(ValueError):
            pro121_cpu(text,scan,dict(psr,span_gpu_pages=[8704,12863]))

    def test_passive_gt(self):
        text="""pro121-private: phase=6 reason=0
pro121-gt: enter quiet=1
pro121-gt: status=1 maps=4 request=0 ack=0 swsci=32768 nvs=1
pro121-gt: fw=1 maps=2 major=2 boxes=31 nonzero=33 retired=6 fenced=1 engine_reads=0 writes=0 grant=0"""
        page=dict(asls_nonzero=1,swsci_nonzero=1)
        result=pro121_gt(text,page)
        self.assertTrue(result['console_muted'])
        self.assertIsNone(result['prior_cpu_view'])
        direct=text.replace('pro121-gt: fw=', 'pro121-gt: view=2 refusal=0\npro121-gt: fw=')
        self.assertEqual(pro121_gt(direct,page)['prior_cpu_view'],'unique-direct')
        for old,new in [('view=2','view=0'),('refusal=0','refusal=6'),('view=2','view=3')]:
            with self.assertRaises(ValueError):
                pro121_gt(direct.replace(old,new),page)
        denied=direct.replace('view=2 refusal=0','view=0 refusal=5').replace(
            'fw=1 maps=2 major=2 boxes=31 nonzero=33 retired=6',
            'fw=2 maps=0 major=0 boxes=0 nonzero=0 retired=4')
        self.assertEqual(pro121_gt(denied,page)['view_refusal'],'direct-map-identity')
        with self.assertRaises(ValueError):
            pro121_gt(denied.replace('refusal=5','refusal=0'),page)
        self.assertFalse(pro121_gt(text.replace('quiet=1','quiet=0'),page)['console_muted'])
        for reason in ('sync','fence','display busy','prerequisites'):
            with self.assertRaisesRegex(ValueError,'refused '+reason):
                pro121_gt('pro121-gt: refused '+reason,page)
        with self.assertRaises(ValueError):
            pro121_gt(text.replace('pro121-gt: enter quiet=1',''),page)
        self.assertFalse(result['exclusive_owner'])
        self.assertEqual(result['nonzero_fields'],['DRDY','ASLC'])
        refused=text.replace('fw=1 maps=2 major=2 boxes=31 nonzero=33 retired=6',
                             'fw=0 maps=0 major=0 boxes=0 nonzero=0 retired=4').replace('nvs=1','nvs=0')
        self.assertEqual(pro121_gt(refused,page)['firmware_status'],'refused')
        for old,new in [('status=1','status=5'),('fw=1','fw=6'),('retired=6','retired=5'),
                        ('boxes=31','boxes=1'),('fenced=1','fenced=0'),('grant=0','grant=1'),
                        ('engine_reads=0','engine_reads=1'),('nvs=1','nvs=0'),('writes=0','writes=1'),
                        ('ack=0','ack=4294967295')]:
            with self.assertRaises(ValueError):
                pro121_gt(text.replace(old,new),page)

    def test_shared_ranges(self):
        census=dict(repeated_pages=1,uniform_aliases=983039,stolen_references=983039,
                    longest_identical_run=983039,aperture_or_guard_aliases=983039)
        scan=dict(primary=0,windows={0:dict(first=0,end=8704)})
        def parse(text):
            return pro121_shared(text,census,scan,dict(run_gpu_pages=[8704,16127]))
        rows=['pro121-class: passes=4','pro121-class: groups=1',
              'pro121-shared: valid=1 runs=3 aperture=6 guard_present=1 guard_match=1 writes=0 grant=0',
              'pro121-shared: run=0 first=3999 end=4001',
              'pro121-shared: run=1 first=4127 end=4129',
              'pro121-shared: run=2 first=65534 end=65536','pro121-private: phase=6 reason=0']
        text='\n'.join(rows)
        result=parse(text)
        self.assertEqual([result[k] for k in ('image','translation_tail','remaining_fence','unfenced')],[1,2,1,2])
        self.assertEqual(result['total_references'],983046)
        guard='\n'.join(rows[:3]+rows[-1:]).replace('runs=3 aperture=6','runs=0 aperture=0')
        self.assertTrue(parse(guard)['guard_match'])
        self.assertFalse(parse(text.replace('guard_match=1','guard_match=0'))['guard_match'])
        for old,new in [('guard_present=1','guard_present=0'),('valid=1','valid=0'),('runs=3','runs=33'),
                        ('aperture=6','aperture=5'),('run=2','run=1'),('grant=0','grant=1'),
                        ('65534 end=65536','8704 end=8706'),('65534 end=65536','4129 end=4131'),
                        ('65534 end=65536','65535 end=65537'),('3999 end=4001','0 end=2')]:
            with self.assertRaises(ValueError):
                parse(text.replace(old,new))
        with self.assertRaises(ValueError):
            parse(guard.replace('guard_match=1','guard_match=0'))

    def test_page_observer(self):
        def sample(i):
            return f'pro121-page: sample={i} valid=11 drift=0 bme=1 pending=0 asls=1 swsci=0'
        text='\n'.join(['pro121-private: begin unbound RAM',sample(0),
            'pro121-private: checkpoint=0 passes=2',sample(1),sample(2),
            'pro121-private: checkpoint=1 passes=2',sample(3),
            'pro121-page: slot=65536 samples=4 changed=0 zero=9,9,9,9 client=2 writes=0',
            'pro121-private: phase=6 reason=0'])
        self.assertFalse(pro121_page(text)['hardware_owner'])
        empty=text.replace('65536 samples=4','0 samples=0').replace('9,9,9,9','0,0,0,0')
        self.assertIsNone(pro121_page(empty)['slot'])
        scan=dict(entries=1048576,windows={0:dict(end=8704)})
        report=empty.replace('pro121-private: phase=',(
            'pro121-class: passes=4 entries=1048576 drift=0 zero=0 invalid=10 unknown=0 single=9 uniform=983018 mixed=2\n'
            'pro121-class: groups=2 largest=983018 flags=1 cross=0 stolen=9 longest=983018 writes=0 grant=0\n'
            'pro121-private: phase='))
        def parse(log):
            return pro121_classification(log,pro121_page(log),scan)
        self.assertEqual(parse(report)['present'],983029)
        for old,new in [('drift=0 zero','drift=1 zero'),('flags=1','flags=2'),('zero=0 invalid','zero=1 invalid'),
                        ('mixed=2','mixed=1'),('cross=0','cross=983021'),('unknown=0','unknown=1'),
                        ('grant=0','grant=1'),('groups=2','groups=0'),('largest=983018','largest=1')]:
            with self.assertRaises(ValueError):
                parse(report.replace(old,new))
        for old,new in [('65536','65535'),('65536','1048575'),('changed=0','changed=1'),
                        ('drift=0','drift=1'),('9,9,9,9','9,9,9,8'),('writes=0','writes=1'),
                        ('valid=11','valid=8'),(sample(2),sample(1)),(sample(3),'')]:
            with self.assertRaises(ValueError):
                pro121_page(text.replace(old,new))

    def test_private_lifecycle(self):
        text="""pro121-cpu: result=0 stable=1
pro121-private: begin unbound RAM
pro121-private: checkpoint=0 passes=2 maps=4136 retained=0 hits=0
pro121-private: checkpoint=1 passes=2 maps=4136 retained=0 hits=0
pro121-private: phase=6 reason=0 created=3 scans=2 verified=3 released=3 fenced=1 bound=0 gpu_writes=0 ownership=ram-only
"""
        cpu=dict(temporary_exclusion_closed=True)
        result=pro121_private(text,cpu)
        self.assertFalse(result['gpu_bound'] or result['ownership_verified'] or result['flip_allowed'])
        for before,after in [('hits=0','hits=1'),('released=3','released=2'),('fenced=1','fenced=0'),
                             ('checkpoint=1','checkpoint=0'),('bound=0','bound=1'),('passes=2','passes=1'),
                             ('retained=0','retained=1'),('gpu_writes=0','gpu_writes=1')]:
            with self.assertRaises(ValueError):
                pro121_private(text.replace(before,after),cpu)
        with self.assertRaises(ValueError):
            pro121_private(text,dict(temporary_exclusion_closed=False))

        pair=('pro121-pair: ram_model=1 first=65536 second=69760 pages=4160 '
              'mapped=8320 checked=8320 restored=8320 retired=1 gpu_writes=0 hardware_owner=0 flips=0')
        paired=text.replace('created=3','created=6').replace('verified=3 released=3','verified=6 released=6')
        report=paired.replace('pro121-private: phase=',pair+'\npro121-private: phase=')
        first='pro121-scan-end: checkpoint=0 views=1 completed=1 phase=3 ok=1'
        second='pro121-scan-end: checkpoint=1 views=1 completed=2 phase=6 ok=1'
        report=report.replace('pro121-private: checkpoint=1',first+'\npro121-private: checkpoint=1')
        report=report.replace(pair,second+'\n'+pair)
        result=pro121_private(report,cpu,True)
        self.assertEqual((result['surfaces'],result['driver_pages'],result['shadow_entries_restored']),(2,8320,8320))
        self.assertFalse(result['gpu_bound'] or result['ownership_verified'] or result['flip_allowed'])
        for invalid in (text,paired,report+pair,report.replace(second,''),report.replace('completed=2','completed=1'),
                        report.replace('views=1','views=0'),report.replace('69760','65536'),report.replace('retired=1','retired=0'),
                        report.replace('restored=8320','restored=8319'),report.replace('released=6','released=3'),
                        report.replace('hardware_owner=0','hardware_owner=1'),report.replace('flips=0','flips=1')):
            with self.assertRaises(ValueError):
                pro121_private(invalid,cpu,True)

    def test_pro121_ggtt(self):
        root=Path(__file__).resolve().parents[1]
        exe=root/'build/tests'/('intel-display-probe'+('.exe' if os.name=='nt' else ''))
        text=subprocess.check_output([str(exe),'--pro121-ggtt'],text=True)
        layout=capture_result(text,pro121=True)['inherited_layout']
        report=pro121_backing(text,layout)
        self.assertEqual(report['matching_fences'],1)
        self.assertFalse(report['flip_allowed'] or report['ownership_verified'])
        self.assertEqual(report['samples'][0]['present'],4000)
        self.assertEqual(report['samples'][1]['tail_present'],0)
        for before,after in [('maps=34','maps=33'),('retained=0 fences','retained=1 fences'),
                             ('pass=1','pass=0'),('reads=12596','reads=12595'),
                             ('tail_present=0','tail_present=1'),('stolen=4000','stolen=4001'),
                             ('fenced=1','fenced=0'),('status=1 maps','status=7 maps')]:
            with self.subTest(before=before),self.assertRaises(ValueError):
                pro121_backing(text.replace(before,after,1),layout)
        with self.assertRaises(ValueError):
            pro121_backing(text,None)

    def test_pro121_populated_tail(self):
        # Aggregate counts from 15f46730b495cded. Present tail entries may alias.
        text = """pro121-ggtt: begin read-only
pro121-ggtt: status=1 maps=34 retained=0 fences=1 fenced=1 writes=0 ownership=none
pro121-ggtt: pass=0 us=2057 reads=12596 fb_pages=4000 image=4000 present=4000 stolen=4000 contiguous=1 tail=128 tail_present=128 tail_stolen=128
pro121-ggtt: pass=1 us=2053 reads=12596 fb_pages=4000 image=4000 present=4000 stolen=4000 contiguous=1 tail=128 tail_present=128 tail_stolen=128
"""
        layout = dict(required_translations=4128)
        report = pro121_backing(text, layout)
        self.assertTrue(report['stable_reads'])
        self.assertFalse(report['ownership_verified'] or report['flip_allowed'])
        for sample in report['samples']:
            self.assertEqual((sample['present'], sample['stolen']), (4000, 4000))
            self.assertTrue(sample['contiguous'])
            self.assertEqual((sample['tail_present'], sample['tail_stolen']), (128, 128))
        for bad in (text.replace('tail_stolen=128', 'tail_stolen=127', 1),
                    text.replace('tail_present=128', 'tail_present=129'),
                    text.replace('tail_present=128', 'tail_present=127')):
            with self.assertRaises(ValueError):
                pro121_backing(bad, layout)

    def test_pro121_tiled_span(self):
        # Synthetic addresses and unobserved hardware state grant no ownership.
        primary=dict(source=0x09ff063f,control=0x98000400,stride=10240,surface=0,
                     offset=0,live=0,cursor_control=0,cursor_base=0)
        off=dict(control=0,cursor_control=0,cursor_base=0)
        edp=dict(htotal=0x0a9f09ff,vtotal=0x066d063f,vblank=0x066d063f,
                 ddi=0x82010006,config=0xc0000000)
        rows=dict(pipe=[primary,off,off],transcoder=[dict(config=0,ddi=0) for _ in range(3)]+[edp],
                  relation=[dict(active_planes=1)],framebuffer=[dict(physical=0xb0000000)])
        layout=pro121_layout(rows)
        self.assertEqual((layout['image_bytes'],layout['image_pages'],layout['required_translations']),
                         (16384000,4000,4128))
        self.assertEqual((layout['horizontal_total'],layout['vertical_total'],layout['blank_lines']),
                         (2720,1646,46))
        self.assertFalse(layout['backing_verified'] or layout['flip_allowed'])
        for row, key, mask in ((primary,'control',1024),(primary,'live',4096),
                               (primary,'stride',512),(primary,'cursor_control',1),
                               (edp,'vblank',1),(edp,'ddi',1),(off,'control',1),
                               (rows['transcoder'][0],'config',1<<31),
                               (rows['framebuffer'][0],'physical',4096)):
            row[key]^=mask
            self.assertIsNone(pro121_layout(rows))
            row[key]^=mask

    def test_actual_producer_receipt(self):
        result=capture_result(self.text)
        self.assertEqual(result['status'],'observed')
        self.assertTrue(result['observation_complete'])
        self.assertFalse(result['scanout_ownership'])
        self.assertFalse(result['physical_tearfree'])
        self.assertEqual(result['rows']['sample'][0]['reads'],58)

    def test_air71_efi_recipe(self):
        from hardware_boot import AIR_OBSERVER, limine_config
        command = limine_config('0123456789abcdef', AIR_OBSERVER+'laptop-probe-6ada85bb-auto-return').split('cmdline: ')[1].splitlines()[0]
        binary = Path(__file__).resolve().parents[1]/'build/tests'/('intel-display-capture'+('.exe' if os.name=='nt' else ''))
        subprocess.run([str(binary),command],check=True,capture_output=True)

    def test_air71_efi_wake_recipe(self):
        from hardware_boot import AIR_WAKE_CHECK, limine_config
        command = limine_config('0123456789abcdef', AIR_WAKE_CHECK+'laptop-probe-6ada85bb-auto-return').split('cmdline: ')[1].splitlines()[0]
        binary = Path(__file__).resolve().parents[1]/'build/tests'/('intel-display-capture'+('.exe' if os.name=='nt' else ''))
        subprocess.run([str(binary),command],check=True,capture_output=True)

    def test_air71_efi_ring_recipe(self):
        from hardware_boot import AIR_RING_CHECK, limine_config
        command = limine_config('0123456789abcdef', AIR_RING_CHECK+'laptop-probe-6ada85bb-auto-return').split('cmdline: ')[1].splitlines()[0]
        binary = Path(__file__).resolve().parents[1]/'build/tests'/('intel-display-capture'+('.exe' if os.name=='nt' else ''))
        subprocess.run([str(binary),command],check=True,capture_output=True)

    def test_air71_observation_only(self):
        from hardware_boot import limine_config
        profile = 'ram-usb-v1-intel-display-laptop-probe-6ada85bb-auto-return'
        config = limine_config('0123456789abcdef', profile)
        command = config.split('cmdline: ')[1].splitlines()[0]
        binary = Path(__file__).resolve().parents[1]/'build/tests'/('intel-display-capture'+('.exe' if os.name=='nt' else ''))
        subprocess.run([str(binary),command],check=True,capture_output=True)
        line = 'laptop-capture: boot options=' + command
        report = self.text.replace('subsystem=0x11b106b','subsystem=0x11a106b').replace(
            'width=1440 height=900 pitch=6144','width=1366 height=768 pitch=5632')
        report = report.replace('source=0x59f0383','source=0x55502ff').replace('stride=0x1800','stride=0x1600')
        valid = line + '\n' + report
        from intel_display_capture import air71_trial_result
        data = {'boot.log': ('cmdline: ' + command).encode(),
                'exit.log': (valid + '\nlaptop-capture: completed=yes\n').encode()}
        result = air71_trial_result(data, '0123456789abcdef', '6ada85bb')
        for damaged in ({**data, 'boot.log': b''},
                        {**data, 'exit.log': data['exit.log'].replace(b'completed=yes', b'completed=NO')},
                        {**data, 'exit.log': data['exit.log'].replace(b'6ada85bb', b'01234567')}):
            with self.assertRaises(ValueError):
                air71_trial_result(damaged, '0123456789abcdef', '6ada85bb')
        self.assertTrue(result['observation_complete'])
        self.assertFalse(result['scanout_ownership'] or result['physical_tearfree'])
        self.assertTrue(result['air71_layout']['planes'][0]['geometry_matches'])
        tiled = valid.replace('control=0x98000000','control=0xd8000400').replace('linear_relation=1','linear_relation=0')
        layout = capture_result(tiled)['air71_layout']
        self.assertTrue(layout['planes'][0]['tiled'])
        self.assertFalse(layout['backing_proven'])
        for extra in ('srvros.intel-dma=read-only', 'srvros.intel-backing=read-only srvros.intel-dma=read-only srvros.intel-lifetime=shadow'):
            with self.assertRaises(ValueError):
                capture_result(valid.replace('srvros.capture-failure=reboot',extra+' srvros.capture-failure=reboot'))
        for damaged in (report, valid.replace(' srvros.capture-failure=reboot',''),
                        valid.replace('linear_relation=1','linear_relation=0'),
                        valid.replace('source=0x55502ff','source=0x59f0383'),valid.replace(line,line+' srvros.intel-backing=read-only'),
                        valid.replace('pitch=5632','pitch=6144'),valid.replace('0xb000000c','0xa000000c'),
                        valid.replace('physical=0xb0000000','physical=0xbffff000')):
            with self.assertRaises(ValueError):
                capture_result(damaged)

    def test_absent_and_truncated(self):
        self.assertIsNone(capture_result('unrelated boot log\n'))
        lines=self.text.splitlines()
        for index,line in enumerate(lines):
            if ': v=' in line:
                with self.subTest(index=index),self.assertRaises(ValueError):
                    capture_result('\n'.join(lines[:index]+lines[index+1:]))

    def test_duplicates_versions_and_ownership(self):
        summary=next(line for line in self.text.splitlines() if line.startswith('intel-display-observe: v='))
        for extra in (summary,summary.replace('v=1','v=2'),summary.replace('maps=9','maps=9 maps=9')):
            with self.assertRaises(ValueError):capture_result(self.text+'\n'+extra)
        for old,new in [('capture_writes=0','capture_writes=1'),('ownership=none','ownership=owned'),('ggtt_backing=unproven','ggtt_backing=owned')]:
            with self.subTest(old=old),self.assertRaises(ValueError):capture_result(self.text.replace(old,new))

    def test_inconsistent_or_invalid_positive(self):
        rows=self.text.splitlines()
        mutations={
            'intel-display-identity: v=1 sample=1':('command=0x6','command=0x4'),
            'intel-display-sample: v=1 sample=1':('reads=58','reads=57'),
            'intel-display-pipe: v=1 sample=1 pipe=0':('stride=0x1800','stride=0x1000'),
            'intel-display-framebuffer:':('bpp=32','bpp=24'),
            'intel-display-relation:':('active_planes=1','active_planes=0'),
        }
        for prefix,(old,new) in mutations.items():
            changed=[line.replace(old,new) if line.startswith(prefix) else line for line in rows]
            self.assertNotEqual(rows,changed)
            with self.subTest(prefix=prefix),self.assertRaises(ValueError):capture_result('\n'.join(changed))
        for value in ['18446744073709551616','-1','0x10000000000000000']:
            with self.assertRaises(ValueError):capture_result(self.text.replace('maps=9','maps='+value))

    def test_refusal_stays_incomplete(self):
        refused=self.text.replace('status=observed','status=identity-refused')
        result=capture_result(refused)
        self.assertEqual(result['status'],'identity-refused')
        self.assertFalse(result['observation_complete'])
        self.assertFalse(result['physical_tearfree'])

    def test_pro_wake_release(self):
        from intel_display_capture import pro121_wake
        data=('pro121-wake: phase=8 maps=9 retired=9 writes=3 reason=0 released=1 mapping_writes=0\n'
              'pro121-wake: request=65536 ack=0 thread=0 polls=5 elapsed_us=835 reads=60 observed=1 stable=1 enabled=0 pending=0\n')
        for n in range(2):
            for base in (0x2000,0x12000,0x1a000,0x1c000,0x22000):
                data+=f'pro121-queue: pass={n} base={base} tail=0 head=0 start=0 ctl=0 lo=0 hi=0\n'
        self.assertTrue(pro121_wake(data)['released'])
        for bad in ('released=0','retired=8','pending=1','thread=3','ack=1','request=1',
                    'elapsed_us=300001','tail=8','lo=4','ctl=1','base=42','pass=2','hi=4294967295'):
            with self.assertRaises(ValueError):
                pro121_wake(re.sub(bad.split('=')[0]+r'=\d+',bad,data,count=1))
        with self.assertRaises(ValueError):
            pro121_wake(data+data)

    def test_pro_retirement_observation(self):
        from intel_display_capture import pro121_retirement
        wake=dict(enabled=0,pending=0,elapsed_us=3000,stable=True)
        data=('pro121-retire: samples=2 reads=92 reason=0 complete=1 drift=0 open=255 retired=0 tlb_writes=0 sa_writes=0 grant=0\n'
              'pro121-retire: primary=1 cursor=0 sprite=0 mismatch=0 changed=0 tp=0,0 sa=0,0\n'
              'pro121-retire: us=1000 enabled=0 pending=0 flip=4 tlb=2 idle=1\n')
        for n in range(2):
            data+=f'pro121-retire: pass={n} rcs=512,0,0 bcs=0,0,0\n'
            for e,reg in enumerate((0x4260,0x4264,0x4270,0x4268,0x426c)):
                data+=f'pro121-retire: pass={n} engine={e} wait={int(e==2)} reg={reg} tlb={int(e==1)}\n'
        result=pro121_retirement(data,wake)
        self.assertFalse(result['mapping_allowed'] or result['invalidation_issued'] or result['readers_retired'])
        for old,new in [('open=255','open=0'),('idle=1','idle=3'),('drift=0','drift=1'),
                        ('flip=4','flip=0'),('sa=0,0','sa=1,0'),('wait=1','wait=0'),
                        ('rcs=512','rcs=0'),('tlb=2','tlb=0'),('reg=16992','reg=1'),
                        ('tlb_writes=0','tlb_writes=1'),('grant=0','grant=1'),('us=1000','us=4000')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                pro121_retirement(data.replace(old,new,1),wake)
