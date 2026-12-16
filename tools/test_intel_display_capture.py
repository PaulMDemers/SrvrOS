import os
from pathlib import Path
import subprocess
import unittest
from intel_display_capture import capture_result


class CaptureTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root=Path(__file__).resolve().parents[1]
        cls.text=subprocess.check_output([str(root/'build/tests'/('intel-display-probe'+('.exe' if os.name=='nt' else ''))),'--report'],text=True)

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
