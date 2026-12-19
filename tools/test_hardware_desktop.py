import tempfile
import unittest
from pathlib import Path
import hardware_desktop as desktop

class CollectionTests(unittest.TestCase):
    def test_wifi_station_attention(self):
        row = ("air-bcm4360: station_ie=22 default_ie=0 raw_m1=1 raw_m3=1 sta_m3=1 "
               "conflict=0 peer_exit=0x0000000000000000 reason=0")
        self.assertFalse(desktop.needs_attention(row))
        for old, new in (("reason=0", "reason=3"), ("conflict=0", "conflict=1"),
                         ("0000 reason", "0001 reason"), ("reason=0", "reason=0 SAVE FAILED")):
            self.assertTrue(desktop.needs_attention(row.replace(old, new)))

    def test_wifi_departure_attention(self):
        row = "air-bcm4360: link_leave_reason=8 peer_mask=3 drain_polls=1 released=1 listen_polls=20 m1=1"
        self.assertFalse(desktop.needs_attention(row))
        self.assertFalse(desktop.needs_attention(row.replace("reason=8", "reason=3")))
        self.assertFalse(desktop.needs_attention(
            "air-bcm4360: link_leave_reason=0 peer_mask=0 drain_polls=0 released=0 listen_polls=1000 m1=0"))
        for old, new in (("reason=8", "reason=0"), ("reason=8", "reason=4"), ("peer_mask=3", "peer_mask=0"),
                         ("released=1", "released=0"), ("drain_polls=1", "drain_polls=201"),
                         ("listen_polls=20", "listen_polls=1001"), ("m1=1", "m1=1 SAVE FAILED")):
            self.assertTrue(desktop.needs_attention(row.replace(old, new)))

    def test_scheduler_phase_attention(self):
        row = ("app-phase-sched: pid=8 role=5 window=1 stage=first-draw "
               "start_us=4085258 end_us=4101749 blocked_us=0 ready_us=6044 "
               "blocks=0 dispatches=1 exclusions=0 invalid=0 max_ready_us=6044 reason=0")
        self.assertFalse(desktop.needs_attention(row))
        wake = row.replace("blocks=0", "blocks=1")
        for reason in (1, 2):
            self.assertFalse(desktop.needs_attention(wake.replace("reason=0", f"reason={reason}")))
        self.assertTrue(desktop.needs_attention(wake.replace("reason=0", "reason=3")))
        for field in ("invalid", "reason", "exclusions"):
            self.assertTrue(desktop.needs_attention(row.replace(field+"=0", field+"=1")))
        for bad in (row+" SAVE FAILED", row.replace("4101749", "1"), row.replace("pid=8", "pid=?")):
            self.assertTrue(desktop.needs_attention(bad))

    def test_admission_attention_decodes_the_entire_observation(self):
        from test_intel_admission import line
        for queries in (0, 924):
            self.assertFalse(desktop.needs_attention(line(queries=queries).strip()))
        refusal=line(queries=3,code=7,pages=1350,phase=1,reason=7,value=2).strip()
        self.assertTrue(desktop.needs_attention(refusal))
        self.assertTrue(desktop.needs_attention(line(code=300).strip()))
        good=line(queries=924).strip()
        for bad in (good.replace('v=1','v=2'),good+' unexpected=0',
                    good.replace('queries=924','queries=2000001'),
                    good.replace('code=0','code=8'),
                    good.replace('value=0','value=1'),
                    good.replace('v=1','v=01'),
                    good.replace(' detail=0',''),
                    good.replace('intel-admission:','intel-admission-unknown:'),
                    'intel-admission:'):
            with self.subTest(row=bad):self.assertTrue(desktop.needs_attention(bad))

    def test_audio_completion_requires_a_whole_line(self):
        from audio_io_stress_smoke import completion_line
        for ending in (b'\n',b'\r\n'):
            for result in (b'PASS',b'FAIL'):
                line=b'desktop-audio-io: result='+result+b' unmounted=yes; returning to Ubuntu'+ending
                for split in range(len(line)):
                    self.assertIsNone(completion_line(b'earlier output\n'+line[:split]),(result,ending,split))
                self.assertEqual(completion_line(b'earlier output\n'+line+b'later'),line)
        self.assertIsNone(completion_line(b'unrelated: result=PASS unmounted=yes\n'))

    def test_audio_overlap_query_distinguishes_exit_from_live_failure(self):
        import subprocess
        from unittest.mock import Mock
        from audio_io_stress_smoke import sampled_usb_written
        process=Mock();process.poll.return_value=None
        qmp=Mock();qmp.call.return_value=[{'device':'stick','stats':{'wr_bytes':123}}]
        self.assertEqual(sampled_usb_written(qmp,process),123)
        process.poll.return_value=0;qmp.reset_mock()
        self.assertIsNone(sampled_usb_written(qmp,process));qmp.call.assert_not_called()
        process.poll.return_value=None;qmp.call.side_effect=BrokenPipeError('closing')
        process.wait.return_value=0
        self.assertIsNone(sampled_usb_written(qmp,process));process.wait.assert_called_with(timeout=2)
        process.wait.side_effect=subprocess.TimeoutExpired('qemu',2)
        with self.assertRaises(BrokenPipeError):sampled_usb_written(qmp,process)
        # A live protocol error and a missing stick remain test failures.
        qmp.call.side_effect=RuntimeError('QMP error')
        with self.assertRaises(RuntimeError):sampled_usb_written(qmp,process)
        qmp.call.side_effect=None;qmp.call.return_value=[]
        with self.assertRaises(StopIteration):sampled_usb_written(qmp,process)

    def test_saved_load_receipts_require_complete_independent_agreement(self):
        from audio_io_stress_smoke import saved_load_receipts
        audio=b'audio-io: result=PASS seconds=60 start_us=1000000 end_us=63000000 first_io_us=1000100 last_io_us=59000000 bursts=30 bytes=7864320 max_burst_us=3000000 pcm_bytes=11520000 underruns=0 worker_status=0 volume=1\n'
        life=b'desktop-life: result=PASS cycles=21 max_loop_us=130000 max_ready_us=1000000 max_close_us=1000000 errors=0 limit_us=500000 first_us=7500000 last_us=52000000\n'
        saved=audio+life
        a,b=saved_load_receipts([saved,saved],audio)
        self.assertEqual(int(a[1]),21);self.assertEqual(int(b[2]),63000000)
        broken=audio.replace(b'start_us=',b'start_udeskd: screenshot saved\ns=')
        # A valid saved row stands independently of damaged UART. The fragment
        # alone cannot substitute for a saved audio row or durable disk receipt.
        saved_load_receipts([broken,saved],audio)
        for snapshots,receipt in [([broken+life],audio),([audio+life[:-1]],audio),
                ([saved],audio[:-1]),([saved],audio.replace(b'63000000',b'64000000')),
                ([saved,life.replace(b'cycles=21',b'cycles=22')],audio),
                ([saved,audio.replace(b'result=PASS',b'result=FAIL')],audio),
                ([audio+life.replace(b'130000',b'530000')],audio),
                ([audio+life.replace(b'7500000',b'1')],audio)]:
            with self.assertRaises(AssertionError):saved_load_receipts(snapshots,receipt)

    def test_app_phase_accounting_keeps_failures_visible(self):
        row = ("app-phase-sched: pid=8 role=5 window=1 stage=first-controls start_us=3744979 "
               "end_us=3746342 blocked_us=0 ready_us=0 blocks=0 dispatches=0 exclusions=0 "
               "invalid=0 max_ready_us=0 reason=0")
        self.assertFalse(desktop.needs_attention(row))
        for bad in (row.replace("invalid=0", "invalid=1"), row.replace("reason=0", "reason=1"),
                    row.replace("blocks=0 ", ""), row + " failure=1", "deskd: closing pid=9 reason=surface-copy"):
            with self.subTest(row=bad):
                self.assertTrue(desktop.needs_attention(bad))

    def test_capacity_accounting_keeps_failures_visible(self):
        row = "deskd: resources reason=opened clients=24 children=24 clipboard_peers=24 window_capacity=32 cache_bytes=33177600 cache_budget=100663296 gui_queue_budget=2097152 gui_queue_depth=64 gui_surface_record_budget=262144 gui_surface_pixel_budget=268435456"
        self.assertFalse(desktop.needs_attention(row))
        self.assertFalse(desktop.needs_attention(row.replace("opened", "retired")))
        for bad in (row + " error=1", row.replace("opened", "quota"),
                    row.replace("clients=24", "clients=invalid"),
                    "document-capacity: result=FAIL checkpoints=4 pooled=yes retired=1",
                    "chooser-capture: FAIL",
                    "desktop-capacity: result=FAIL launched=23 reaped=23 errors=1 screenshot=no normal_exit=1"):
            self.assertTrue(desktop.needs_attention(bad))

    def test_pointer_movement_tap_counter_is_not_a_runtime_failure(self):
        row="trackpad-tap-reject: reason=movement count=77 two_finger=22 max_age_us=100008 max_travel=506"
        self.assertFalse(desktop.needs_attention(row))
        for bad in (row+" error=1",row.replace("reason=movement","reason=clock"),
                    row.replace("count=77","count=bad"),"deskd: closing pid=42 reason=surface-copy",
                    "deskd: deferred frame pid=42 reason=cache-memory"):
            self.assertTrue(desktop.needs_attention(bad))

    def test_battery_preflight_requires_complete_bounded_evidence(self):
        header='battery-preflight: model=MacBookAir6,1 pm1_control=0x0 pm1_status=0x1 pm1_enable=0x0 ec_status=0x0 SCI=9 EC_GPE=0x4e\n'
        rows=''.join(f'battery-preflight: gpe_byte={i} status=0x0 enable=0x0\n' for i in range(16))
        done='battery-preflight: complete reads=36 writes=0; no EC data/commands, AML, ACPI mode, SCI ownership or battery samples\n'
        text=header+rows+done
        self.assertFalse(desktop.battery_preflight_result(text)['battery_samples'])
        other=text.replace('MacBookAir6,1','MacBookAir7,1')
        self.assertFalse(desktop.battery_preflight_result(other, air71=True)['battery_samples'])
        self.assertIsNone(desktop.battery_preflight_result(other))
        self.assertIsNone(desktop.battery_preflight_result(text, air71=True))
        self.assertIsNone(desktop.battery_preflight_result(other+header, air71=True))
        for bad in (header+rows,rows+done,text.replace('gpe_byte=15','gpe_byte=14'),text.replace('ec_status=0x0','ec_status=0x100'),text+'battery-preflight: REFUSED',text+header):
            self.assertIsNone(desktop.battery_preflight_result(bad))

    def test_automatic_return_does_not_clear_failure(self):
        self.assertTrue(desktop.needs_attention("laptop-capture: completed=NO"))
        self.assertTrue(desktop.needs_attention("battery: FAILED operation deadline"))
        self.assertIsNone(desktop.battery_service_result(
            "laptop-capture: returning to Ubuntu through normal firmware/GRUB boot\n"))

    def test_release_identity_requires_complete_boot_option(self):
        release="0620ce5e026b2f32"
        text=(f"cmdline: srvros.desktop-release={release}\n"
              f"desktop-trial: boot options=srvros.desktop-release={release}\n"
              "terminal: srvros.desktop-release=ffffffffffffffff\n"
              "cmdline: srvros.desktop-release=11111111111111111\n"
              "cmdline: srvros.desktop-release=2222222222222222suffix\n")
        self.assertEqual(desktop.session_releases(text),[release])
        self.assertEqual(desktop.session_releases("desktop started\n"),[])

    def test_battery_requires_five_fresh_samples_and_clean_retirement(self):
        rows=[f"battery: sample={i} ac_present=1 soc=86 voltage_uv=12000000 current_ua=-250000 capacity=4300000 full=5000000 unit=1 temp_mc=24950 valid=0x3f age_us=100 ac_us={i*1000} start_us={i*1000+1} end_us={i*1000+500}" for i in range(1,6)]
        tail=["battery: PASS samples=5 notifications=2 queries=1 attached=1 detached=1 heap=0 errors=0 denied=0; physical accuracy NOT_TESTED",
              "battery-capture: returned=yes clean=yes; physical accuracy NOT_TESTED"]
        text='\n'.join(rows+tail)
        result=desktop.battery_diagnostic(text)
        self.assertTrue(result['runtime_complete']);self.assertEqual(result['physical_accuracy'],'manual-pending')
        self.assertEqual(result['samples'][0]['capacity_unit'],'uAh')
        for bad in ('\n'.join(rows+tail[:1]),text+'\n'+tail[-1],text.replace('sample=5','sample=4'),
                    text.replace('age_us=100','age_us=1000001'),text.replace('soc=86','soc=101'),
                    text.replace('valid=0x3f','valid=0x01'),text.replace('heap=0','heap=1'),
                    text.replace('detached=1','detached=0'),text.replace('clean=yes','clean=NO'),
                    text+'\nbattery: HALTED test',text.replace('end_us=1500','end_us=999')):
            self.assertIsNone(desktop.battery_diagnostic(bad),bad)
        held='battery: foreign-event held enable=0x189c original=0x40'
        restored='battery: foreign-event restored enable=0x189c original=0x40 protected_writes=1'
        with_event='\n'.join([held]+rows+[restored]+tail)
        self.assertTrue(desktop.battery_diagnostic(with_event)['foreign_event']['restored'])
        for bad in (with_event.replace(restored,''),with_event.replace(held,''),
                    with_event.replace(restored,restored+'\n'+restored),
                    with_event.replace(restored,restored.replace('0x40','0x80')),
                    with_event.replace('protected_writes=1','protected_writes=0'),
                    with_event.replace(restored,'')+'\n'+restored):
            self.assertIsNone(desktop.battery_diagnostic(bad),bad)
        held2=held.replace('0x189c','0x189e').replace('0x40','0x04')
        restored2=restored.replace('0x189c','0x189e').replace('0x40','0x04')
        multiple='\n'.join([held,held2]+rows+[restored,restored2]+tail)
        self.assertEqual(len(desktop.battery_diagnostic(multiple)['foreign_events']),2)
        parked="laptop-capture: battery media parked=yes fault-reset=armed"
        matched=("battery-native: matched Air7,1 EC=0x0062/0x0066 SCI=9 GPE=0x004e "
                 "IGDM=0x000000008ad03190 mode=0; foreign GPE66/GPE72 retained")
        native='\n'.join([parked,matched,multiple,'laptop-capture: completed=yes'])
        self.assertTrue(desktop.air71_battery_diagnostic(native)['runtime_complete'])
        for bad in (native.replace('Air7,1','Air7,2'), native.replace('ac_present=1','ac_present=0',1),
                    native.replace('0x189e','0x189d'),native.replace('8ad03190','8ad03194'),
                    native.replace(parked,''),native.replace(held,'')+'\n'+held,
                    native.replace('completed=yes','completed=NO'),native+'\n'+matched):
            self.assertIsNone(desktop.air71_battery_diagnostic(bad))
        for bad in (multiple.replace(restored2,''),multiple.replace(held2,held),
                    multiple.replace(restored2,restored),multiple.replace(restored2,restored2.replace('0x04','0x40'))):
            self.assertIsNone(desktop.battery_diagnostic(bad),bad)
        self.assertTrue(desktop.needs_attention('battery: HALTED operation deadline'))
        self.assertTrue(desktop.needs_attention('battery: REFUSED platform/resource ownership preflight'))
        self.assertTrue(desktop.needs_attention('battery-transition: INCOMPLETE phases=1'))
        self.assertTrue(desktop.needs_attention('battery-transition-capture: returned=yes clean=NO'))

    def test_idle_measurement_requires_complete_exit_record(self):
        record="idle-capture: elapsed_us=60000000 sampled_ticks=6000 idle_ticks=5700 switches=12000 preemptions=25 completed=yes"
        self.assertEqual(desktop.idle_sample(record)["idle_sample_percent"],95)
        for bad in (record.replace("60000000","1000"),record.replace("sampled_ticks=6000","sampled_ticks=0"),
                    record.replace("idle_ticks=5700","idle_ticks=6001"),record.replace("completed=yes","completed=NO"),
                    "terminal: "+record, record+"\n"+record, ""):
            self.assertIsNone(desktop.idle_sample(bad))
        self.assertEqual(desktop.session_releases("laptop-capture: boot options=srvros.desktop-release=0123456789abcdef"),["0123456789abcdef"])

    def test_desktop_idle_requires_saved_capture_and_successful_return(self):
        line="desktop-idle: elapsed_us=60000000 sampled_ticks=6000 idle_ticks=5400 switches=12000 preemptions=25 frames=120 fb_bytes=9000 measured=yes"
        tail="\ndesktop-idle: completed=yes screenshot=yes\ndesktop-idle-capture: returned=yes clean=yes"
        record=line+tail
        self.assertEqual(desktop.desktop_idle_sample(record)["idle_sample_percent"],90)
        for bad in (line,record.replace("clean=yes","clean=NO"),record.replace("screenshot=yes","screenshot=NO"),
                    record.replace("60000000","1000"),record.replace("idle_ticks=5400","idle_ticks=6001"),
                    record+"\n"+line,record+"\ndeskd: FAIL", "terminal: "+record):
            self.assertIsNone(desktop.desktop_idle_sample(bad))

    def test_device_summary_order_and_attention(self):
        newer="workspace-devices: audio_state=4 error=3 started=2 completed=1 monotonic_us=200"
        older="workspace-devices: audio_state=2 error=0 started=1 completed=1 monotonic_us=100"
        self.assertEqual(desktop.device_summaries(newer+"\n"+older)["audio"]["monotonic_us"],200)
        self.assertTrue(desktop.needs_attention(newer))
        self.assertFalse(desktop.needs_attention(older))
        self.assertTrue(desktop.needs_attention("smc: state=4 flags=0 error=1"))
        self.assertFalse(desktop.needs_attention("smc: state=1 flags=0 error=0"))
        critical="workspace-devices: thermal_state=2 flags=0x0000000000000008 core_mc=-1000 monotonic_us=300"
        self.assertTrue(desktop.needs_attention("workspace-devices: pcm_state=6 underruns=0 monotonic_us=500"))
        self.assertTrue(desktop.needs_attention("workspace-devices: pcm_state=4 underruns=1 monotonic_us=500"))
        self.assertFalse(desktop.needs_attention("workspace-devices: pcm_state=4 underruns=0 monotonic_us=500"))
        self.assertTrue(desktop.needs_attention(critical))
        self.assertEqual(desktop.device_snapshot(critical)[1]["core_mc"],-1000)
        for bad in ("workspace-devices: audio_state=4 monotonic_us=oops","workspace-devices: audio_state=4","audio_state=4 monotonic_us=1"):
            self.assertIsNone(desktop.device_snapshot(bad))

    def test_power_samples_remain_diagnostic(self):
        good="workspace-devices: power_state=2 flags=3 package_mw=6010 active_mhz=1424 rejected=0 monotonic_us=200"
        stale=good.replace("flags=3","flags=4").replace("monotonic_us=200","monotonic_us=300")
        self.assertFalse(desktop.needs_attention(good))
        self.assertTrue(desktop.needs_attention(stale))
        self.assertTrue(desktop.needs_attention(good.replace("rejected=0","rejected=1")))
        self.assertEqual(desktop.device_summaries(stale+"\n"+good)["power"]["flags"],4)

    def test_power_uses_only_covered_idle_interval(self):
        header=("desktop-idle: elapsed_us=60000000 sampled_ticks=6000 idle_ticks=5400 switches=12000 preemptions=25 frames=1 fb_bytes=9000 measured=yes\n"
                "desktop-idle-window: start_us=10000000 end_us=70000000\n"
                "desktop-idle: completed=yes screenshot=yes\ndesktop-idle-capture: returned=yes clean=yes\n")
        def sample(at,energy,a,m,n):
            return (f"workspace-devices: power_state=2 flags=3 energy_shift=14 nominal_mhz=2200 sample_us={at} interval_us=1000000 "
                    f"samples={n} rejected=0 energy={energy} aperf={a} mperf={m} monotonic_us={at+100000}\n")
        one=sample(20000000,0xffffff00,100,100,20)
        two=sample(30000000,(0xffffff00+1638400)&0xffffffff,15000000100,10000000100,30)
        three=sample(40000000,(0xffffff00+3276800)&0xffffffff,30000000100,20000000100,40)
        text=header+one+two+three
        result=desktop.power_idle_sample(text)
        self.assertEqual((result['covered_us'],result['desktop_window_us'],result['average_package_mw'],result['active_cpu0_mhz']),(20000000,60000000,10000,3300))
        # Screenshot save is outside the measurement window; never include it.
        later=sample(80000000,0,0,0,80)
        self.assertEqual(desktop.power_idle_sample(text+later),result)
        self.assertEqual(desktop.power_idle_sample(text+two.replace('monotonic_us=30100000','monotonic_us=30200000')),result)
        for bad in (text.replace('clean=yes','clean=NO'),text.replace('end_us=70000000','end_us=69999999'),
                    text.replace('energy_shift=14','energy_shift=16'),text.replace('rejected=0','rejected=1'),
                    text.replace('power_state=2','power_state=1'),text.replace('flags=3','flags=4'),
                    text.replace('nominal_mhz=2200','nominal_mhz=0'),text.replace('sample_us=30000000','sample_us=26000000'),
                    header+one+three,header+one+two+three.replace('samples=40','samples=30'),
                    text+two.replace('energy=1638144','energy=3'),text.replace('mperf=20000000100','mperf=1'),
                    header+one+two+three.replace('energy=3276544','energy=0')):
            self.assertIsNone(desktop.power_idle_sample(bad),bad)

    def test_logger_service_gap_version(self):
        from workspace_cost import logger_cost
        from test_storage_wait_result import CaptureTests
        text=CaptureTests().detailed(3)
        detail='\n'.join(l.replace('scope=comparison','scope=logger') for l in text.splitlines()
                         if l.startswith('usb-timing:') and 'id=1000000 ' in l)
        row=('workspace-cost: version=3 name=session-a.log start_us=1000000 end_us=1001000 bytes=100 '
             'prepare_us=100 write_us=600 verify_us=100 sync_us=200 cbw_calls=2 cbw_us=100 '
             'data_calls=8 data_us=200 csw_calls=2 csw_us=300 failures=0 ok=1 valid=1')
        result=logger_cost(row+'\n'+detail,999999,2000000)
        self.assertIsNotNone(result)
        self.assertEqual(result['records'][0]['transfers'][0]['service_checks'],512)
        old=CaptureTests().detailed()
        old_detail='\n'.join(l.replace('scope=comparison','scope=logger') for l in old.splitlines()
                         if l.startswith('usb-timing:') and 'id=1000000 ' in l)
        for bad in (row,row+'\n'+old_detail,row+'\n'+detail.replace('service_gap_max_us=26','service_gap_max_us=0')):
            self.assertIsNone(logger_cost(bad,999999,2000000))

    def test_logger_individual_transfer_records(self):
        from workspace_cost import logger_cost
        from test_storage_wait_result import CaptureTests
        text=CaptureTests().detailed()
        detail='\n'.join(l.replace('scope=comparison','scope=logger') for l in text.splitlines()
                         if l.startswith('usb-timing:') and 'id=1000000 ' in l)
        row=('workspace-cost: version=2 name=session-a.log start_us=1000000 end_us=1001000 bytes=100 '
             'prepare_us=100 write_us=600 verify_us=100 sync_us=200 cbw_calls=2 cbw_us=100 '
             'data_calls=8 data_us=200 csw_calls=2 csw_us=300 failures=0 ok=1 valid=1')
        result=logger_cost(row+'\n'+detail,999999,2000000)
        self.assertIsNotNone(result);self.assertEqual(len(result['records'][0]['transfers']),3)
        self.assertEqual(logger_cost(row+'\n'+detail+'\n'+detail,999999,2000000),result)
        for bad in (row,row+'\n'+detail.replace('phase=1','phase=0'),
                    row+'\n'+detail.replace('callback_us=100','callback_us=101'),
                    row+'\n'+detail.replace('observed_calls=2','observed_calls=0')):
            self.assertIsNone(logger_cost(bad,999999,2000000))

    def test_logger_cost_requires_complete_idle_and_valid_bounded_records(self):
        header=("desktop-idle: elapsed_us=60000000 sampled_ticks=6000 idle_ticks=5400 switches=12000 preemptions=25 frames=1 fb_bytes=9000 measured=yes\n"
                "desktop-idle-window: start_us=10000000 end_us=70000000\n"
                "desktop-idle: completed=yes screenshot=yes\ndesktop-idle-capture: returned=yes clean=yes\n")
        row=("workspace-cost: version=1 name=session-a.log start_us=20000000 end_us=20000200 bytes=4000 "
             "prepare_us=20 write_us=100 verify_us=30 sync_us=50 cbw_calls=2 cbw_us=10 "
             "data_calls=2 data_us=40 csw_calls=2 csw_us=60 failures=0 ok=1 valid=1\n")
        result=desktop.desktop_logger_cost(header+row)
        self.assertEqual(result['totals']['elapsed_us'],200)
        self.assertEqual(result['count'],1)
        self.assertEqual(desktop.desktop_logger_cost(header+row+row),result)
        outside=row.replace('start_us=20000000','start_us=80000000').replace('end_us=20000200','end_us=80000200')
        self.assertEqual(desktop.desktop_logger_cost(header+row+outside),result)
        for bad in (header, header.replace('clean=yes','clean=NO')+row,
                    header+row.replace('valid=1','valid=0'),header+row.replace('ok=1','ok=0'),
                    header+row.replace('sync_us=50','sync_us=51'),header+row.replace('csw_us=60','csw_us=600'),
                    header+row.replace('bytes=4000','bytes=65537'),header+row.replace('failures=0','failures=1'),
                    header+row.replace('version=1','version=2'),header+row.replace('cbw_calls=2','cbw_calls=0'),
                    header+row+row.replace('bytes=4000','bytes=5000'),
                    header+row+row.replace('start_us=20000000','start_us=20000100').replace('end_us=20000200','end_us=20000300')):
            self.assertIsNone(desktop.desktop_logger_cost(bad),bad)

    def test_worker_window_requires_completed_desktop(self):
        from test_scheduler_activity import block
        header=("desktop-idle: elapsed_us=60000000 sampled_ticks=6000 idle_ticks=5400 switches=12000 preemptions=25 frames=1 fb_bytes=9000 measured=yes\n"
                "desktop-idle-window: start_us=10000000 end_us=70000000\n"
                "desktop-idle: completed=yes screenshot=yes\ndesktop-idle-capture: returned=yes clean=yes\n")
        rows=''.join(block(at,i,i*200,i*100,i*50) for i,at in enumerate((20000000,30000000,40000000)))
        result=desktop.desktop_worker_sample(header+rows)
        self.assertEqual(result['workers'][0]['switches'],400)
        for bad in (header,header.replace('clean=yes','clean=NO')+rows,
                    header.replace('end_us=70000000','end_us=69999999')+rows,
                    header+rows+"worker-snapshot: us=80000000 count=1 version=1\n"):
            self.assertIsNone(desktop.desktop_worker_sample(bad))

    def test_transition_summary_requires_all_phases_and_retirement(self):
        rows=[]
        for phase in range(3):
            g=phase*3+1;t=g*2000000
            rows.append(f'battery-transition: accepted={phase} stable=3 first_gen={g} last_gen={g+2} first_us={t} ac_us={t+4000000} start_us={t+4000001} end_us={t+4000100} relative_soc=86 voltage_uv=12000000 current_ua={-250000 if phase==1 else 0} capacity=4300000 full=5000000 design=6000000 unit=1 valid=0x1f')
        restore=['battery: foreign-event restored enable=0x189c original=0x40 protected_writes=1',
                 'battery: foreign-event restored enable=0x189e original=0x04 protected_writes=1']
        tail=['battery-transition: PASS phases=3 samples=9 notifications=10 queries=9 attached=1 detached=1 heap=0 errors=0 denied=0; retired=yes',
              'battery-transition-capture: returned=yes clean=yes; physical accuracy NOT_TESTED']
        text='\n'.join(restore+rows+tail)
        self.assertTrue(desktop.battery_transitions(text)['transition_complete'])
        for bad in (text.replace(rows[1],''),text.replace(restore[1],''),text.replace(restore[1],restore[0]),
                    text.replace('stable=3','stable=2'),text.replace('last_gen=6','last_gen=5'),
                    text.replace('current_ua=-250000','current_ua=0'),text.replace('first_us=8000000','first_us=1'),
                    text.replace('relative_soc=86','relative_soc=101'),text.replace('valid=0x1f','valid=0x0b'),
                    text.replace('samples=9','samples=8'),text.replace('clean=yes','clean=NO'),
                    text.replace('samples=9',f'samples={2**64}'),
                    text+'\n'+tail[1].replace('clean=yes','clean=NO'),
                    text.replace('detached=1','detached=0'),text+'\n'+tail[0],text+'\nbattery: HALTED test',
                    text.replace('PASS phases=3','INCOMPLETE phases=1'),text.replace(tail[1],'')):
            self.assertIsNone(desktop.battery_transitions(bad),bad)

    def test_service_requires_reader_sample_and_each_retired_lifetime(self):
        sample='battery-service-test: sample epoch=2 generation=5 flags=11 age_us=20 ac_us=1000 start_us=1001 end_us=1500 relative_soc=98 voltage_uv=8300000 current_ua=0 capacity=6100000 full=6300000 design=7150000 unit=1 valid=63'
        restore=['battery: foreign-event restored enable=0x189c original=0x40 protected_writes=1',
                 'battery: foreign-event restored enable=0x189e original=0x04 protected_writes=1']
        retired=lambda epoch,attempts:f'battery-service: retired epoch={epoch} attempts={attempts} rejected=0 queries=75 notifications=76 attached=1 detached=1 heap=0 errors=0 denied=0'
        summary='battery-service-test: PASS reads=66000 busy_reads=14000 max_read_us=100 stale=0 recovered=0 stop_timeout=1 epochs=3; retired=yes'
        finish='battery-service-capture: returned=yes clean=yes; physical accuracy NOT_TESTED'
        text='\n'.join([sample]+restore+[retired(2,5)]+restore+[retired(3,0),summary,finish])
        result=desktop.battery_service_result(text)
        proof='battery-usb-read: PASS reads=200 commands=200 busy_reads=50 progress_bursts=4 bursts=40 max_burst_us=270000 bytes_per_read=4096 writes=0; retired=yes'
        overlap=text.replace(summary,proof+'\n'+summary)
        self.assertTrue(desktop.battery_usb_read_result(overlap)['read_complete'])
        for bad in (overlap.replace('progress_bursts=4','progress_bursts=0'),
                    overlap.replace('commands=200','commands=199'),
                    overlap.replace('busy_reads=50','busy_reads=201'),
                    overlap.replace('writes=0','writes=1'),overlap+'\n'+proof,
                    overlap.replace(proof+'\n','')+'\n'+proof,
                    overlap.replace('max_burst_us=270000','max_burst_us=249999'),
                    overlap.replace('reads=200',f'reads={2**64}'),overlap.replace(finish,'')):
            self.assertIsNone(desktop.battery_usb_read_result(bad),bad)
        prepared='workspace-scratch: prepared path=/work/srvros-work/battery-io-0000000000001234.bin raw_offset=2097152 bytes=4096; unmounted=yes aliases=revoked'
        revoked='workspace-scratch: revoked clean=yes'
        write='battery-usb-write: PASS cycles=200 commands=600 busy_cycles=50 progress_bursts=4 bursts=40 max_burst_us=270000 bytes_per_cycle=4096; retired=yes revoked=yes'
        written=prepared+'\n'+text.replace(summary,revoked+'\n'+write+'\n'+summary)
        self.assertTrue(desktop.battery_usb_write_result(written)['write_complete'])
        for bad in (written.replace('commands=600','commands=599'),written.replace('progress_bursts=4','progress_bursts=0'),
                    written.replace('busy_cycles=50','busy_cycles=201'),written.replace('raw_offset=2097152','raw_offset=0'),
                    written.replace('raw_offset=2097152','raw_offset=1'),written.replace('clean=yes','clean=NO'),
                    written.replace('aliases=revoked','aliases=enabled'),written.replace(revoked+'\n',''),
                    written+'\n'+prepared,written+'\n'+write,written.replace(finish,''),
                    written.replace('cycles=200',f'cycles={2**64}'),written.replace(prepared+'\n','')+'\n'+prepared):
            self.assertIsNone(desktop.battery_usb_write_result(bad),bad)
        image_prepared='workspace-image: prepared path=/work/srvros-work/battery-fs.img raw_offset=2097152 bytes=16777216; unmounted=yes aliases=revoked'
        image_revoked='workspace-image: revoked clean=yes'
        image_result='battery-filesystem: PASS cycles=200 commands=600 busy_cycles=50 progress_bursts=4 bursts=40 max_burst_us=270000 elapsed_us=60000000; retired=yes revoked=yes'
        image_text=image_prepared+'\n'+text.replace(summary,image_revoked+'\n'+image_result+'\n'+summary)
        self.assertTrue(desktop.battery_filesystem_result(image_text)['isolated_complete'])
        for bad in (image_text.replace('elapsed_us=60000000','elapsed_us=59999999'),
                    image_text.replace('commands=600','commands=599'),image_text.replace('cycles=200',f'cycles={2**64}'),
                    image_text.replace('progress_bursts=4','progress_bursts=0'),image_text.replace('busy_cycles=50','busy_cycles=201'),
                    image_text.replace(image_revoked,'workspace-image: revoked clean=NO'),image_text.replace(finish,''),
                    image_text+'\n'+image_result,image_text.replace(image_prepared+'\n','')+'\n'+image_prepared):
            self.assertIsNone(desktop.battery_filesystem_result(bad),bad)
        stepped=image_text.replace('bursts=40 max_burst_us=270000 elapsed_us=60000000',
            'bursts=3600 max_burst_us=5000 elapsed_us=60000000 steps=3600 max_step_us=4900 slowest_step=5')
        self.assertEqual(desktop.battery_filesystem_result(stepped)['steps'],3600)
        for bad in (stepped.replace('steps=3600','steps=3599'),
                    stepped.replace('bursts=3600','bursts=3599'),
                    stepped.replace('max_step_us=4900','max_step_us=5001'),
                    stepped.replace('slowest_step=5','slowest_step=18'),
                    stepped.replace('steps=3600',f'steps={2**64}'),
                    stepped.replace(' steps=3600 max_step_us=4900 slowest_step=5','')):
            self.assertIsNone(desktop.battery_filesystem_result(bad),bad)
        profile_header='battery-filesystem-profile: cycle=7 step=5 elapsed_us=4800 io_us=60'
        phase=lambda n,active: (f'battery-filesystem-phase: phase={n} reads={2 if active else 0} '
            f'read_bytes={1024 if active else 0} read_us={10 if active else 0} read_max_us={5 if active else 0} '
            f'writes={2 if active else 0} write_bytes={8192 if active else 0} '
            f'write_us={20 if active else 0} write_max_us={10 if active else 0} '
            f'flushes={1 if active else 0} flush_us={30 if active else 0} flush_max_us={30 if active else 0}')
        phases=[phase(n,n==2) for n in range(4)]
        detail='\n'.join([profile_header]+phases)
        profiled=stepped.replace('slowest_step=5;', 'slowest_step=5 profile=1;').replace(summary,detail+'\n'+summary)
        profile=desktop.battery_filesystem_result(profiled)['profile']
        self.assertEqual(profile['other_us'],4740)
        self.assertEqual(profile['phases']['data']['write_bytes'],8192)
        for bad in (profiled.replace(profile_header+'\n',''),profiled.replace(phases[1]+'\n',''),
                    profiled.replace('phase=3','phase=2'),profiled.replace('cycle=7','cycle=200'),
                    profiled.replace('step=5 elapsed','step=4 elapsed'),
                    profiled.replace('elapsed_us=4800','elapsed_us=4901'),
                    profiled.replace('io_us=60','io_us=59'),
                    profiled.replace('read_us=10','read_us=11'),
                    profiled.replace('read_max_us=5','read_max_us=11'),
                    profiled.replace('read_bytes=1024','read_bytes=512'),
                    profiled.replace('read_bytes=1024','read_bytes=1025'),
                    profiled.replace('reads=2 read_bytes=1024','reads=0 read_bytes=1024'),
                    profiled.replace('write_bytes=8192',f'write_bytes={2**64}'),
                    profiled.replace('cycle=7',f'cycle={2**64}'),
                    profiled.replace(' profile=1',''),profiled+'\n'+profile_header,
                    profiled.replace(detail+'\n','')+'\n'+detail):
            self.assertIsNone(desktop.battery_filesystem_result(bad),bad)
        with tempfile.TemporaryDirectory() as temp:
            workspace=Path(temp);proof=desktop.battery_usb_write_result(written)
            scratch_path=workspace/'battery-io-0000000000001234.bin'
            with self.assertRaises(ValueError):desktop.verify_battery_scratch(workspace,proof)
            scratch_path.write_bytes(bytes((i+199)&255 for i in range(4096)))
            self.assertEqual(len(desktop.verify_battery_scratch(workspace,proof)),4096)
            scratch_path.write_bytes(bytes(4096))
            with self.assertRaises(ValueError):desktop.verify_battery_scratch(workspace,proof)
            scratch_path.write_bytes(b'bad')
            with self.assertRaises(ValueError):desktop.verify_battery_scratch(workspace,proof)
            scratch_path.unlink();scratch_path.symlink_to(workspace/'other')
            with self.assertRaises(ValueError):desktop.verify_battery_scratch(workspace,proof)
        self.assertTrue(result['reader_complete']);self.assertTrue(result['stop_wait_timed_out'])
        self.assertEqual(result['sample']['generation'],5)
        self.assertTrue(desktop.battery_service_result('\n'.join(restore+[retired(1,0)])+'\n'+text))
        for bad in (text.replace(sample,''),text.replace(restore[1],'',1),
                    text.replace(retired(3,0),''),text.replace('heap=0','heap=1'),
                    text.replace('detached=1','detached=0'),text.replace('rejected=0','rejected=1'),
                    text.replace('reads=66000','reads=999'),text.replace('busy_reads=14000','busy_reads=0'),
                    text.replace('flags=11','flags=13'),text.replace('age_us=20','age_us=6000001'),
                    text.replace('epoch=3','epoch=4'),text.replace('attempts=5','attempts=4'),
                    text.replace('end_us=1500','end_us=999'),text.replace('valid=63','valid=7'),
                    text.replace('relative_soc=98','relative_soc=101'),text.replace('unit=1','unit=0'),
                    text.replace('full=6300000','full=0'),text.replace('retired=yes','retired=NO'),
                    text.replace('protected_writes=1','protected_writes=0'),
                    text.replace(sample,'')+'\n'+sample,text+'\n'+summary,text.replace(finish,''),
                    text+'\nbattery: HALTED live state retained',
                    text+'\n'+finish.replace('clean=yes','clean=NO'),
                    text.replace('reads=66000',f'reads={2**64}')):
            self.assertIsNone(desktop.battery_service_result(bad),bad)
        self.assertTrue(desktop.needs_attention('battery-service-test: FAIL sample deadline'))
        self.assertTrue(desktop.needs_attention('battery-service-capture: returned=yes clean=NO'))

    def test_text_capture_collection_requires_complete_exit_proof(self):
        from test_battery_desktop_records import TEXT
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            boot=b'laptop-capture: boot options=srvros.desktop-release=0123456789abcdef srvros.capture=battery-text\n'
            tail=b'battery-text-capture: returned=yes clean=yes; physical accuracy NOT_TESTED\n'
            (folder/'boot.log').write_bytes(boot)
            for payload,valid in ((boot+TEXT+tail,True),(boot+TEXT,False),
                                  (boot+TEXT.replace(b'hex=4141',b'hex=4142')+tail,False),
                                  (boot+tail,False)):
                (folder/'exit.log').write_bytes(payload)
                _,report=desktop.collect(mount,'37d8c5d0',root/'out')
                item=report['sessions'][0]
                self.assertEqual(item['battery_text'] is not None,valid)
                self.assertIsNone(item['battery_desktop'])
                self.assertEqual(bool(item['attention']),not valid)
                self.assertEqual(report['hardware_acceptance'],'manual-pending')

    def test_loaded_text_requires_saved_image_verification(self):
        from test_battery_desktop_records import LOAD
        from unittest.mock import patch
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            boot=b'laptop-capture: boot options=srvros.desktop-release=0123456789abcdef srvros.capture=battery-load\n'
            tail=b'battery-load-capture: returned=yes clean=yes; physical accuracy NOT_TESTED\n'
            (folder/'boot.log').write_bytes(boot);(folder/'exit.log').write_bytes(boot+LOAD+tail)
            with patch.object(desktop,'verify_battery_image',return_value='verified-fixture-hash') as verify:
                _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
                self.assertTrue(item['battery_load']['image_verified']);self.assertFalse(item['attention'])
                self.assertEqual(verify.call_args.args[1]['cycles'],10)
                self.assertIsNone(item['battery_text']);self.assertIsNone(item['battery_desktop'])
            with patch.object(desktop,'verify_battery_image',side_effect=ValueError('wrong saved image')):
                _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
                self.assertIsNone(item['battery_load']);self.assertIn('collection: wrong saved image',item['attention'])
            (folder/'exit.log').write_bytes(boot+tail)
            _,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertIn('collection: Text/filesystem overlap completion missing or invalid',report['sessions'][0]['attention'])

    def test_missing_image_path_is_invalid_evidence(self):
        from unittest.mock import patch
        from battery_filesystem_image import SIZE
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);image=root/'battery-fs.img'
            with image.open('wb') as f:f.truncate(SIZE)
            # ExfatFixture.read raises StopIteration for a missing expected path.
            # A later recipe can replace the disposable image while old logs stay.
            with patch('battery_filesystem_image.verify',side_effect=StopIteration):
                with self.assertRaisesRegex(ValueError,'contents do not match'):
                    desktop.verify_battery_image(root,{'cycles':1},root)
            self.assertFalse((root/'battery-filesystem.exfat').exists())

    def test_application_files_require_saved_image_verification(self):
        from test_battery_desktop_records import FILES
        from unittest.mock import patch
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            boot=b'laptop-capture: boot options=srvros.desktop-release=0123456789abcdef srvros.capture=battery-app-files\n'
            tail=b'battery-app-files-capture: returned=yes clean=yes; physical accuracy NOT_TESTED\n'
            (folder/'boot.log').write_bytes(boot);(folder/'exit.log').write_bytes(boot+FILES+tail)
            with patch.object(desktop,'verify_battery_image',return_value='verified-fixture-hash') as verify:
                _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
                self.assertTrue(item['battery_app_files']['image_verified']);self.assertFalse(item['attention'])
                self.assertEqual(verify.call_args.args[1]['file_cycles'],5)
                self.assertEqual(verify.call_args.args[3].__name__,'verify_app_image')
                self.assertIsNone(item['battery_text']);self.assertIsNone(item['battery_desktop'])
            with patch.object(desktop,'verify_battery_image',side_effect=ValueError('wrong saved image')):
                _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
                self.assertIsNone(item['battery_app_files']);self.assertIn('collection: wrong saved image',item['attention'])
            (folder/'exit.log').write_bytes(boot+tail)
            _,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertIn('collection: battery application-file completion missing or invalid',report['sessions'][0]['attention'])

    def test_smbus_files_require_image_and_exact_recipe(self):
        from test_battery_smbus_files_records import FILES_PROOF
        from unittest.mock import patch
        native=FILES_PROOF.replace(b'0000062f',b'0000189c').replace(b'0000062e',b'0000189e')
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            boot=b'laptop-capture: boot options=srvros.desktop-release=0123456789abcdef srvros.capture=battery-smbus-files\n'
            (folder/'boot.log').write_bytes(boot);(folder/'exit.log').write_bytes(boot+native)
            with patch.object(desktop,'verify_battery_image',return_value='verified-fixture-hash') as verify:
                _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
                self.assertTrue(item['battery_smbus_files']['image_verified']);self.assertFalse(item['attention'])
                self.assertIsNone(item['battery_smbus'])
                self.assertEqual(verify.call_args.args[3].__name__,'verify_app_image')
            with patch.object(desktop,'verify_battery_image',side_effect=ValueError('wrong saved image')):
                _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
                self.assertIsNone(item['battery_smbus_files']);self.assertIn('collection: wrong saved image',item['attention'])
            (folder/'exit.log').write_bytes(boot+native.replace(b'smbus-e:1',b'smbus-e:2'))
            _,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertTrue(report['sessions'][0]['attention'])
            self.assertIsNone(desktop.battery_smbus_files_result((boot+native).replace(b'capture=battery-smbus-files',b'capture=battery-smbus-files-other').decode()))

    def test_battery_smbus_collection(self):
        from test_battery_native_smbus_records import PROOF
        native=PROOF.replace(b'0000062f',b'0000189c').replace(b'0000062e',b'0000189e')
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            boot=b'laptop-capture: boot options=srvros.desktop-release=0123456789abcdef srvros.capture=battery-smbus\n'
            (folder/'boot.log').write_bytes(boot)
            (folder/'exit.log').write_bytes(boot+native)
            _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
            self.assertEqual(item['battery_smbus']['events'],3);self.assertFalse(item['attention'])
            for bad in (boot,boot+PROOF,boot+native[:-1],boot+native+native,
                        boot+native.replace(b'outcome=completed',b'outcome=not-exercised')):
                (folder/'exit.log').write_bytes(bad)
                _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
                self.assertIsNone(item['battery_smbus'])
                self.assertIn('collection: native SMBus completion missing, invalid or not exercised',item['attention'])
            self.assertIsNone(desktop.battery_smbus_result((boot+native).replace(b'srvros.capture=battery-smbus',b'srvros.capture=battery-smbus-other').decode()))

    def test_battery_query_collection(self):
        from test_battery_native_query_records import PROOF
        native=PROOF.replace(b'0000062f',b'0000189c').replace(b'0000062e',b'0000189e')
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            boot=b'laptop-capture: boot options=srvros.desktop-release=0123456789abcdef srvros.capture=battery-query\n'
            (folder/'boot.log').write_bytes(boot)
            (folder/'exit.log').write_bytes(boot+native)
            _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
            self.assertEqual(item['battery_query']['code'],255);self.assertFalse(item['attention'])
            for bad in (boot,boot+PROOF,boot+native[:-1],boot+native+native,
                        boot+native.replace(b'outcome=returned-failure',b'outcome=not-exercised')):
                (folder/'exit.log').write_bytes(bad)
                _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
                self.assertIsNone(item['battery_query'])
                self.assertIn('collection: native query return missing, invalid or not exercised',item['attention'])
            self.assertIsNone(desktop.battery_query_result((boot+native).replace(b'srvros.capture=battery-query',b'srvros.capture=battery-query-other').decode()))

    def test_continuous_home_desktop_collection_requires_saved_screenshot(self):
        import struct
        from test_battery_home_desktop_records import fixture
        native=fixture().replace(b'0x62f',b'0x189c').replace(b'0x62e',b'0x189e')
        boot=b'laptop-capture: boot options=srvros.desktop-release=0123456789abcdef srvros.capture=battery-home-desktop\n'
        shot=(b'deskd: screenshot captured path=/work/srvros-work/Screenshots/Screen-1-2-3.bmp width=2 height=2\n'
              b'deskd: screenshot saved status=0 path=/work/srvros-work/Screenshots/Screen-1-2-3.bmp\n')
        proof=boot+native.replace(b'desktop-idle: completed=',shot+b'desktop-idle: completed=')
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);work=root/'usb/srvros-work';folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            for name in desktop.FILES:(folder/name).write_bytes(proof if name=='exit.log' else boot)
            images=work/'Screenshots';images.mkdir();image=images/'Screen-1-2-3.bmp'
            bmp=bytearray(70);bmp[:2]=b'BM';struct.pack_into('<I',bmp,2,70);struct.pack_into('<IIiiHHI',bmp,10,54,40,2,2,1,32,0);image.write_bytes(bmp)
            out,report=desktop.collect(root/'usb','37d8c5d0',root/'out');item=report['sessions'][0]
            self.assertEqual(item['battery_home_desktop']['screenshot']['width'],2);self.assertFalse(item['attention'])
            self.assertEqual((out/item['session']/image.name).read_bytes(),bmp)
            for bad in (proof.replace(b'clean=yes',b'clean=NO'),proof.replace(b'0x189c',b'0x62f'),proof.replace(shot,b''),proof.replace(shot.splitlines(keepends=True)[0],b''),proof+shot,proof.replace(b'Screen-1-2-3.bmp',b'../private.bmp')):
                (folder/'exit.log').write_bytes(bad)
                _,report=desktop.collect(root/'usb','37d8c5d0',root/'out');self.assertIsNone(report['sessions'][0]['battery_home_desktop'])
            (folder/'exit.log').write_bytes(proof)
            image.write_bytes(bmp[:-1])
            _,report=desktop.collect(root/'usb','37d8c5d0',root/'out');self.assertIsNone(report['sessions'][0]['battery_home_desktop'])
            image.unlink();image.symlink_to(folder/'boot.log')
            _,report=desktop.collect(root/'usb','37d8c5d0',root/'out');self.assertIsNone(report['sessions'][0]['battery_home_desktop'])

    def test_guided_home_transitions_require_all_three_images(self):
        import struct
        from test_battery_home_desktop_records import transitions_fixture
        native=transitions_fixture().replace(b'0x62f',b'0x189c').replace(b'0x62e',b'0x189e')
        boot=b'laptop-capture: boot options=srvros.desktop-release=0123456789abcdef srvros.capture=battery-home-transitions\n'
        proof=boot+native
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);work=root/'usb/srvros-work';folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            for name in desktop.FILES:(folder/name).write_bytes(proof if name=='exit.log' else boot)
            images=work/'Screenshots';images.mkdir()
            bmp=bytearray(70);bmp[:2]=b'BM';struct.pack_into('<I',bmp,2,70);struct.pack_into('<IIiiHHI',bmp,10,54,40,2,2,1,32,0)
            for i in range(3):(images/f'Screen-{i}.bmp').write_bytes(bmp)
            out,report=desktop.collect(root/'usb','37d8c5d0',root/'out');item=report['sessions'][0]
            self.assertFalse(item['attention']);self.assertEqual(len(item['battery_home_transitions']['screenshots']),3)
            for i in range(3):
                image=images/f'Screen-{i}.bmp';self.assertEqual((out/item['session']/image.name).read_bytes(),bmp)
                for bad in (None,bmp[:-1]):
                    if bad is None:image.unlink()
                    else:image.write_bytes(bad)
                    _,report=desktop.collect(root/'usb','37d8c5d0',root/'out')
                    self.assertIsNone(report['sessions'][0]['battery_home_transitions'])
                    image.write_bytes(bmp)
            (folder/'session-a.log').unlink()
            _,report=desktop.collect(root/'usb','37d8c5d0',root/'out');self.assertIsNone(report['sessions'][0]['battery_home_transitions'])

    def test_home_session_collects_exact_work_files_and_native_proof(self):
        from test_battery_control_files_records import fixture,home_fixture
        native=home_fixture(fixture()).replace(b'enable=0x62f',b'enable=0x189c').replace(b'enable=0x62e',b'enable=0x189e')
        boot=b'laptop-capture: boot options=srvros.desktop-release=0123456789abcdef srvros.capture=battery-home-session\n'
        before=b'laptop-capture: battery Home mounted=yes logging-paused=yes fault-reset=disabled\n'
        after=b'battery-home-session-capture: returned=yes clean=yes; physical accuracy NOT_TESTED\nlaptop-capture: completed=yes\n'
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            study=mount/'battery-study';study.mkdir()
            (study/'anchor.txt').write_bytes(b'Untouched ordinary workspace data\n')
            for i in range(1,6):(study/f'text-{i}.txt').write_bytes(b'AA')
            (folder/'boot.log').write_bytes(boot)
            proof=boot+before+native+after
            (folder/'exit.log').write_bytes(proof)
            out,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
            self.assertTrue(item['battery_home_session']['files_verified']);self.assertFalse(item['attention'])
            self.assertEqual(item['session'],folder.name)
            self.assertEqual((out/item['session']/'exit.log').read_bytes(),proof)
            backup=out/item['session']/'battery-home-session'
            self.assertEqual((backup/'text-5.txt').read_bytes(),b'AA')
            for bad in (proof.replace(b'held=1',b'held=0'),proof.replace(b'clean=yes',b'clean=NO'),
                        proof.replace(b'complete=yes',b'complete=NO'),proof.replace(b'enable=0x189c',b'enable=0x62f'),
                        proof+b'battery: HALTED bad\n',proof+b'battery: FAILED bad\n',proof[:-1]):
                (folder/'exit.log').write_bytes(bad)
                _,report=desktop.collect(mount,'37d8c5d0',root/'out')
                self.assertIsNone(report['sessions'][0]['battery_home_session'])
            (folder/'exit.log').write_bytes(proof)
            (study/'text-5.txt').write_bytes(b'AB')
            _,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertIsNone(report['sessions'][0]['battery_home_session'])
            self.assertTrue(report['sessions'][0]['attention'])
            self.assertEqual(report['sessions'][0]['session'],folder.name)

    def test_battery_controls_collection(self):
        from test_battery_controls_records import BASE
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            boot=b'laptop-capture: boot options=srvros.desktop-release=0123456789abcdef srvros.capture=battery-controls\n'
            tail=b'battery-controls-capture: returned=yes clean=yes; physical accuracy NOT_TESTED\n'
            (folder/'boot.log').write_bytes(boot)
            (folder/'exit.log').write_bytes(boot+BASE+tail)
            _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
            self.assertEqual(item['battery_controls']['lifetimes'],2);self.assertFalse(item['attention'])
            for bad in (boot+tail,boot+BASE,boot+BASE+tail+tail,
                        boot+BASE+tail+b'battery-ui: FAIL phase=2\n',
                        boot+BASE+tail[:-1],boot+BASE+tail.replace(b'clean=yes',b'clean=NO')):
                (folder/'exit.log').write_bytes(bad)
                _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
                self.assertIsNone(item['battery_controls'])
                self.assertIn('collection: battery controls completion missing or invalid',item['attention'])
            self.assertIsNone(desktop.battery_controls_result((boot+BASE+tail).replace(b'srvros.capture=battery-controls',b'srvros.capture=battery-controls-other').decode()))

    def test_boot_only_session_is_incomplete(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            (folder/'boot.log').write_text('laptop-capture: boot options=srvros.desktop-release=6a2f90f72a0e4b96 srvros.capture=battery\n')
            _,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
            self.assertFalse(item['exit_snapshot_present'])
            self.assertIsNone(item['battery_diagnostic'])
            self.assertIn('collection: missing exit snapshot; session incomplete',item['attention'])
            self.assertEqual(report['hardware_acceptance'],'manual-pending')

    def test_extended_logs_preserve_every_byte_and_old_snapshots(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            for length in (65536,65537,131072,131073,159281,262144,262145,524288,524289,1048576):
                payload=b'prefix\n'+b'x'*(length-12)+b'\nend\n'
                self.assertEqual(len(payload),length)
                (folder/'exit.log').write_bytes(payload)
                out,report=desktop.collect(mount,'37d8c5d0',root/'out')
                self.assertEqual((out/folder.name/'exit.log').read_bytes(),payload)
                self.assertEqual(report['hardware_acceptance'],'manual-pending')
            (folder/'exit.log').write_bytes(b'x'*1048577)
            with self.assertRaises(ValueError): desktop.collect(mount,'37d8c5d0',root/'out')

    def test_explicit_radio_capture_is_bounded_and_identity_scoped(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work';name='session-0000000000000001-00'
            folder=work/'Logs'/name;folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            release='0123456789abcdef';header=f'cmdline: srvros.desktop-release={release} srvros.wifi-held-channel=1 srvros.capture=wifi-firmware srvros.capture-failure=reboot\n'.encode()
            for size in (desktop.MAX_LOG_BYTES+1,1063627,desktop.RADIO_LOG_BYTES):
                payload=header+b'x'*(size-len(header));(folder/'exit.log').write_bytes(payload)
                with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'default')
                self.assertFalse((root/'default').exists())
                out,report=desktop.collect(mount,'37d8c5d0',root/'out',radio_capture=(name,release))
                self.assertEqual((out/name/'exit.log').read_bytes(),payload)
                self.assertEqual(report['hardware_acceptance'],'manual-pending')
            (folder/'exit.log').write_bytes(header+b'x'*desktop.RADIO_LOG_BYTES)
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'oversize',radio_capture=(name,release))
            self.assertFalse((root/'oversize').exists())
            payload=header+b'x'*desktop.MAX_LOG_BYTES
            for bad in (payload.replace(b'cmdline: ',b'command: '),payload.replace(b'held-channel=1',b'held-channel=0'),payload.replace(b'0123456789abcdef',b'1123456789abcdef'),payload.replace(b'capture-failure=reboot',b'capture-failure=halted')):
                (folder/'exit.log').write_bytes(bad)
                with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'bad',radio_capture=(name,release))
                self.assertFalse((root/'bad').exists())
            conflict=payload+b'\ncmdline: srvros.desktop-release=ffffffffffffffff\n'
            (folder/'exit.log').write_bytes(conflict)
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'mixed',radio_capture=(name,release))
            (folder/'exit.log').write_bytes(header)
            (folder/'checkpoint-00.log').write_bytes(payload)
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'checkpoint',radio_capture=(name,release))
            (folder/'checkpoint-00.log').unlink()
            (folder/'exit.log').write_bytes(payload)
            for identity in ((name,'ffffffffffffffff'),('session-0000000000000002-00',release)):
                with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'wrong',radio_capture=identity)
            (folder/'exit.log').unlink();(folder/'exit.log').symlink_to(folder/'boot.log');(folder/'boot.log').write_bytes(payload)
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'link',radio_capture=(name,release))
            for identity in ((),('bad',release),(name,'bad'),[name,release],(None,release)):
                with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'bad-id',radio_capture=identity)

    def test_cal5_cleanup_capture_has_separate_explicit_limit(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work';name='session-0000000000000001-00'
            folder=work/'Logs'/name;folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            release='0123456789abcdef'
            header=f'cmdline: srvros.desktop-release={release} srvros.wifi-held-channel=1 srvros.capture=wifi-firmware srvros.capture-failure=reboot srvros.wifi-cal5-cleanup=1 srvros.wifi-cal5=1 srvros.wifi-stack5=1 srvros.wifi-stream5=1\n'.encode()
            for size in (desktop.RADIO_LOG_BYTES+1,desktop.CAL5_LOG_BYTES):
                payload=header+b'x'*(size-len(header));(folder/'exit.log').write_bytes(payload)
                for identity in (None,(name,release)):
                    with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'old',radio_capture=identity)
                out,report=desktop.collect(mount,'37d8c5d0',root/'new',radio_capture=(name,release),cal5_cleanup_capture=True)
                self.assertEqual((out/name/'exit.log').read_bytes(),payload)
                self.assertEqual(report['hardware_acceptance'],'manual-pending')
            for token in (b'srvros.wifi-cal5-cleanup=1',b'srvros.wifi-cal5=1',b'srvros.wifi-stack5=1',b'srvros.wifi-stream5=1'):
                (folder/'exit.log').write_bytes(header.replace(token,b'')+b'x'*desktop.RADIO_LOG_BYTES)
                with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'wrong',radio_capture=(name,release),cal5_cleanup_capture=True)
            (folder/'exit.log').write_bytes(header+b'x'*desktop.CAL5_LOG_BYTES)
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'oversize',radio_capture=(name,release),cal5_cleanup_capture=True)
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'noidentity',cal5_cleanup_capture=True)

    @staticmethod
    def reconnect_capture_fixture(root):
        from hardware_boot import limine_config
        mount=root/'usb';work=mount/'srvros-work';name='session-0000000000000001-00'
        folder=work/'Logs'/name;folder.mkdir(parents=True)
        volume='12345678';release='0123456789abcdef'
        (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 '+volume+'\n')
        config=limine_config(release,'ram-usb-wifi-fw-v140-laptop-probe-'+volume+'-auto-return')
        command=next(s.strip()[9:] for s in config.splitlines() if s.strip().startswith('cmdline: '))
        header=('cmdline: '+command+'\n'
                'wifi-reconnect5-boot: net_init_deferred=1 worker_deferred=1\n'
                'laptop-capture: boot options='+command+'\n').encode()
        for snapshot in ('boot.log','exit.log'):(folder/snapshot).write_bytes(header)
        return mount,folder,volume,name,release,header

    def test_reconnect_capture_preserves_small_and_large_v140_snapshots(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount,folder,volume,name,release,header=self.reconnect_capture_fixture(root)
            for size in (len(header),desktop.MAX_LOG_BYTES+1,desktop.RADIO_LOG_BYTES+1,desktop.CAL5_LOG_BYTES):
                payload=header+b'x'*(size-len(header))
                for snapshot in ('boot.log','exit.log'):(folder/snapshot).write_bytes(payload)
                out,report=desktop.collect(mount,volume,root/'out',radio_capture=(name,release),
                                           cal5_cleanup_capture=True,reconnect5_capture=True)
                for snapshot in ('boot.log','exit.log'):
                    self.assertEqual((out/name/snapshot).read_bytes(),payload)
                self.assertEqual(report['hardware_acceptance'],'manual-pending')
                self.assertEqual(report['sessions'][0]['releases'],[release])
                self.assertTrue(report['sessions'][0]['exit_snapshot_present'])
            (folder/'exit.log').write_bytes(header+b'x'*desktop.CAL5_LOG_BYTES)
            with self.assertRaises(ValueError):desktop.collect(mount,volume,root/'too-big',
                radio_capture=(name,release),cal5_cleanup_capture=True,reconnect5_capture=True)
            self.assertFalse((root/'too-big').exists())

    def test_reconnect_capture_requires_explicit_matching_session_and_snapshots(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount,folder,volume,name,release,header=self.reconnect_capture_fixture(root)
            base=dict(radio_capture=(name,release),cal5_cleanup_capture=True,reconnect5_capture=True)
            for options in (dict(reconnect5_capture=True),dict(base,cal5_cleanup_capture=False),
                            dict(base,http5_capture=True),dict(base,reconnect5_capture='yes'),
                            dict(base,radio_capture=('session-0000000000000002-00',release)),
                            dict(base,radio_capture=(name,'f'*16))):
                with self.subTest(options=options),self.assertRaises(ValueError):desktop.collect(mount,volume,root/'bad',**options)
                self.assertFalse((root/'bad').exists())
            with self.assertRaises(ValueError):desktop.collect(mount,'f'*8,root/'bad',**base)
            for snapshot in ('boot.log','exit.log'):
                path=folder/snapshot;path.unlink()
                with self.subTest(missing=snapshot),self.assertRaises(ValueError):desktop.collect(mount,volume,root/'bad',**base)
                self.assertFalse((root/'bad').exists());path.write_bytes(header)

    def test_reconnect_capture_checks_both_snapshot_identities_at_every_size(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount,folder,volume,name,release,header=self.reconnect_capture_fixture(root)
            lines=header.decode().splitlines()
            variants=[header.replace(b'srvros.desktop-release='+release.encode(),b'srvros.desktop-release='+b'f'*16),
                      header.replace(b'srvros.workspace-volume='+volume.encode(),b'srvros.workspace-volume='+b'f'*8),
                      header+lines[0].encode()+b'\n',
                      header+lines[2].encode()+b'\n',
                      ('\n'.join([lines[2],lines[1],lines[0]])+'\n').encode(),
                      header.replace(b'srvros.wifi-reconnect5=1',b'srvros.wifi-http5=1'),
                      header.replace(b'srvros.wifi-cal5-cleanup=1',b''),
                      header.replace(b'srvros.wifi-reconnect5=1',b'srvros.wifi-reconnect5=1 srvros.wifi-provider5=1'),
                      header.replace(b'srvros.wifi-reconnect5=1',b'srvros.wifi-reconnect5=1 srvros.wifi-reconnect5=1'),
                      header.replace(b'srvros.wifi-reconnect5=1',b'srvros.wifi-reconnect5=10')]
            for snapshot in ('boot.log','exit.log'):
                for large in (False,True):
                    for n,bad in enumerate(variants):
                        payload=bad+(b'x'*(desktop.RADIO_LOG_BYTES+1-len(bad)) if large else b'')
                        (folder/snapshot).write_bytes(payload)
                        with self.subTest(snapshot=snapshot,large=large,variant=n),self.assertRaises(ValueError):
                            desktop.collect(mount,volume,root/'bad',radio_capture=(name,release),
                                            cal5_cleanup_capture=True,reconnect5_capture=True)
                        self.assertFalse((root/'bad').exists())
                    (folder/snapshot).write_bytes(header)

    def test_bounded_power_checkpoints(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work';folder=work/'Logs/session-0000000000000001-00'
            folder.mkdir(parents=True);(work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            for i in range(33):(folder/f'checkpoint-{i:02x}.log').write_text(f'checkpoint {i}\n')
            out,_=desktop.collect(mount,'37d8c5d0',root/'out')
            for i in range(32):self.assertEqual((out/folder.name/f'checkpoint-{i:02x}.log').read_bytes(),(folder/f'checkpoint-{i:02x}.log').read_bytes())
            self.assertFalse((out/folder.name/'checkpoint-20.log').exists())
            (folder/'checkpoint-00.log').unlink();(folder/'checkpoint-00.log').symlink_to(folder/'checkpoint-01.log')
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'out')

    def test_joined_provider_read_budget_keeps_older_sessions_bounded(self):
        prefix=b'intel-vtd-drain: v=6 b=unqualified\nintel-command-ownership: v=1 b=unqualified\n'
        self.assertEqual(desktop.session_log_limit(prefix),98304)
        self.assertEqual(desktop.session_log_limit(prefix.replace(b'v=6',b'v=5')),65536)
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            payload=prefix+b'x'*(98304-len(prefix));(folder/'exit.log').write_bytes(payload)
            out,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertEqual((out/folder.name/'exit.log').read_bytes(),payload)
            self.assertEqual(report['hardware_acceptance'],'manual-pending')
            (folder/'exit.log').write_bytes(payload+b'x')
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'out')
            legacy=prefix.replace(b'v=6',b'v=5')
            (folder/'exit.log').write_bytes(legacy+b'x'*(65537-len(legacy)))
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'out')

    def test_full_gt_read_budget_preserves_raw_without_accepting_receipts(self):
        prefix=b'intel-wake-summary: v=37 unqualified\nintel-bootstrap-summary: v=7 unqualified\n'
        self.assertEqual(desktop.session_log_limit(prefix),98304)
        for version in range(1,13):
            self.assertEqual(desktop.session_log_limit(prefix.replace(b'v=7 ',f'v={version} '.encode())),98304)
        for bad in (prefix.replace(b'v=7 ',b'v=13 '),prefix.replace(b'v=7 ',b'v=012 '),
                    prefix.replace(b'v=37 ',b'v=36 '),prefix.split(b'\n',1)[1]):
            self.assertEqual(desktop.session_log_limit(bad),65536)
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work'
            folder=work/'Logs/session-0000000000000001-00';folder.mkdir(parents=True)
            (work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            payload=prefix+b'x'*(98304-len(prefix));(folder/'exit.log').write_bytes(payload)
            out,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertEqual((out/folder.name/'exit.log').read_bytes(),payload)
            self.assertEqual(report['hardware_acceptance'],'manual-pending')
            self.assertIsNone(report['sessions'][0]['intel_gt_bootstrap'])
            (folder/'exit.log').write_bytes(payload+b'x')
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'out')
            (folder/'exit.log').write_bytes(payload.replace(b'v=7 ',b'v=8 '))
            out,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertEqual((out/folder.name/'exit.log').read_bytes(),payload.replace(b'v=7 ',b'v=8 '))
            self.assertIsNone(report['sessions'][0]['intel_gt_bootstrap'])
            wire9 = payload.replace(b'v=7 ',b'v=9 ')
            (folder/'exit.log').write_bytes(wire9)
            out,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertEqual((out/folder.name/'exit.log').read_bytes(),wire9)
            self.assertIsNone(report['sessions'][0]['intel_gt_bootstrap'])
            (folder/'exit.log').write_bytes(wire9 + b'x')
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'out')
            wire10 = payload.replace(b'v=7 ', b'v=10 ')[:-1]
            (folder/'exit.log').write_bytes(wire10)
            out,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertEqual((out/folder.name/'exit.log').read_bytes(),wire10)
            self.assertIsNone(report['sessions'][0]['intel_gt_bootstrap'])
            wire11 = wire10.replace(b'v=10 ',b'v=11 ')
            (folder/'exit.log').write_bytes(wire11)
            out,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertEqual((out/folder.name/'exit.log').read_bytes(),wire11)
            self.assertIsNone(report['sessions'][0]['intel_gt_bootstrap'])
            wire12 = wire11.replace(b'v=11 ',b'v=12 ')
            (folder/'exit.log').write_bytes(wire12)
            out,report=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertEqual((out/folder.name/'exit.log').read_bytes(),wire12)
            self.assertIsNone(report['sessions'][0]['intel_gt_bootstrap'])
            (folder/'exit.log').write_bytes(wire12.replace(b'v=12 ',b'v=13 '))
            with self.assertRaises(ValueError):desktop.collect(mount,'37d8c5d0',root/'out')

    def test_logs_and_unsafe_paths(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);mount=root/'usb';work=mount/'srvros-work';folder=work/'Logs/session-0000000000000001-00'
            folder.mkdir(parents=True);(work/'.workspace').write_text('SRVROS-WORKSPACE-V1 37d8c5d0\n')
            (folder/'boot.log').write_text('laptop-probe: unsupported chipset\n')
            (folder/'session-a.log').write_text('deskd: closing pid=3 reason=input-timeout\n')
            (folder/'exit.log').write_text('backlight: provider=ready initial_percent=14\ndeskd: brightness requested=50 result=-1\ndeskd: exited frames=20\n')
            out,report=desktop.collect(mount,'37d8c5d0',root/'out');item=report['sessions'][0]
            self.assertTrue(item['exit_snapshot_present'] and item['desktop_exit_seen'])
            self.assertEqual(len(item['brightness']),2);self.assertEqual(len(item['attention']),2);self.assertEqual(len(item['probe']),1)
            self.assertEqual((out/item['session']/'exit.log').read_bytes(),(folder/'exit.log').read_bytes())
            self.assertEqual(report['hardware_acceptance'],'manual-pending')
            self.assertEqual(item['releases'],[])
            (folder/'boot.log').write_text('cmdline: srvros.desktop-release=0620ce5e026b2f32\n')
            (folder/'exit.log').write_text('cmdline: srvros.desktop-release=d61e60a82a295d84\n')
            _,mixed=desktop.collect(mount,'37d8c5d0',root/'out')
            self.assertEqual(mixed['sessions'][0]['releases'],['0620ce5e026b2f32','d61e60a82a295d84'])
            self.assertIn('collection: conflicting boot release identities',mixed['sessions'][0]['attention'])
            (folder/'exit.log').unlink();(folder/'exit.log').symlink_to(folder/'boot.log')
            with self.assertRaises(ValueError): desktop.collect(mount,'37d8c5d0',root/'out')
            (folder/'exit.log').unlink();(folder/'exit.log').write_bytes(b'x'*(desktop.MAX_LOG_BYTES+1))
            with self.assertRaises(ValueError): desktop.collect(mount,'37d8c5d0',root/'out')
            with self.assertRaises(ValueError): desktop.collect(mount,'12345678',root/'out')

class CacheRetirementTests(unittest.TestCase):
    def test_complete_zero_reservation_with_actual_reuse(self):
        from audio_io_stress_smoke import cache_retirement
        prefix=b'desktop-cache-retired: version=1 bytes=0 retained=0 reuses=26'
        for ending in (b'\n',b'\r\n'):
            line=prefix+ending
            for split in range(len(line)):
                self.assertIsNone(cache_retirement(line[:split]))
            self.assertEqual(cache_retirement(line),dict(bytes=0,retained=0,reuses=26))
            self.assertIsNone(cache_retirement(line+line))
        for key,value in ((b'bytes=0',b'bytes=1'),(b'retained=0',b'retained=1'),
                          (b'reuses=26',b'reuses=0'),(b'version=1',b'version=2')):
            self.assertIsNone(cache_retirement(prefix.replace(key,value)+b'\n'))
        self.assertIsNone(cache_retirement(b'interleaved'+prefix+b'\n'))

class CheckpointBarrierTests(unittest.TestCase):
    def test_matching_committed_generation_and_legacy_stage(self):
        from audio_io_stress_smoke import checkpoint_durable
        name,at=b'session-a.log',b'123'
        receipt=b'workspace-log: durable snapshot=session-a.log monotonic_us=123'
        self.assertTrue(checkpoint_durable(receipt+b'\r\n',0,name,at))
        self.assertTrue(checkpoint_durable(receipt+b'\n',0,name,at))
        self.assertFalse(checkpoint_durable(receipt,0,name,at))
        self.assertFalse(checkpoint_durable(receipt+b'4\nworkspace: flushed\n',0,name,at))
        self.assertFalse(checkpoint_durable(receipt+b'\nworkspace: flushed\n',0,b'session-b.log',at))
        self.assertFalse(checkpoint_durable(receipt+b'\n',len(receipt)+1,name,at))
        self.assertTrue(checkpoint_durable(b'workspace: flushed\n',0,name,at))
        self.assertFalse(checkpoint_durable(b'workspace: flushed\n',19,name,at))
        broken=receipt+b'worker interleaved\n'
        self.assertFalse(checkpoint_durable(broken,0,name,at))
        self.assertTrue(checkpoint_durable(broken,0,name,at,[b'prefix\n'+receipt+b'\n']))
        self.assertFalse(checkpoint_durable(broken,0,name,at,[receipt+b'4\n']))
        self.assertFalse(checkpoint_durable(broken,0,name,at,[b'interleaved'+receipt+b'\n']))
        self.assertFalse(checkpoint_durable(broken,0,name,at,[receipt]))

    def test_checkpoint_discovery_from_exact_durable_generation(self):
        from audio_io_stress_smoke import checkpoint_candidates,checkpoint_durable
        broken=b'workspace-log: snapshot=session-b.log monotdesktop-launch: ignored\n'
        durable=b'workspace-log: durable snapshot=session-b.log monotonic_us=23633856\n'
        output=broken+durable
        rows=checkpoint_candidates(output)
        self.assertEqual(len(rows),1)
        name,at,after=rows[0]
        self.assertEqual((name,at),(b'session-b.log',b'23633856'))
        self.assertTrue(checkpoint_durable(output,after,name,at))
        self.assertFalse(checkpoint_candidates(broken+durable[:-1]))
        self.assertFalse(checkpoint_candidates(broken+durable.replace(b'23633856',b'236oops33856')))
        self.assertFalse(checkpoint_durable(output,after,name,b'23633857'))


if __name__=='__main__': unittest.main()
