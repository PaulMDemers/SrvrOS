import binascii
import subprocess
import unittest
from unittest.mock import patch
import hardware_trackpad as capture

class CaptureTests(unittest.TestCase):
    def setUp(self):
        self.metadata={'run':'0123456789abcdef','release':'fedcba9876543210'}
        self.data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump'])
    def completion(self,data):
        return f"COMPLETE {self.metadata['run']} {binascii.crc32(data)&0xffffffff:08x}\n".encode()
    def test_kernel_report_roundtrip(self):
        fields=capture.validate_result(self.metadata,self.data,self.completion(self.data))
        self.assertEqual(fields['status'],'CAPTURED')
        self.assertEqual(len(fields['sample_multi']),972)
    def test_air62_requires_native_usb_identity(self):
        metadata = dict(self.metadata, model='MacBookAir6,2')
        fields = capture.validate_result(metadata, self.data, self.completion(self.data))
        self.assertEqual(fields['status'], 'CAPTURED')
        for key in capture.AIR62_IDENTITY:
            with self.subTest(field=key):
                body = self.data.split(b'crc32=')[0].replace(f'{key}={fields[key]}\n'.encode(), f'{key}=0\n'.encode())
                data = body + f"crc32={binascii.crc32(body)&0xffffffff}\ncomplete={metadata['run']}\n".encode()
                with self.assertRaisesRegex(ValueError, 'identity mismatch'):
                    capture.validate_result(metadata, data, self.completion(data))
        with self.assertRaisesRegex(ValueError, 'raw input, pointer, scrolling'):
            capture.prepare('1234-ABCD', air62=True, desktop_io=True)


    def test_type4_capacity(self):
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-type4'])
        fields=capture.validate_result(self.metadata,data,self.completion(data))
        self.assertEqual(fields['request_bytes'],'526')
        self.assertEqual(len(fields['sample_multi']),1052)
        payload=data[:data.index(b'crc32=')].replace(b'report_type=4',b'report_type=3')
        altered=payload+f"crc32={binascii.crc32(payload)&0xffffffff}\ncomplete={self.metadata['run']}\n".encode()
        with self.assertRaises(ValueError):
            capture.validate_result(self.metadata,altered,self.completion(altered))
    def test_pro121_capture(self):
        fixtures=capture.boot.ROOT/'tools/fixtures'
        fields=capture.validate_result(
            {'run':'921394b7727d2164','release':'2836b541caeff77e'},
            (fixtures/'apple-05ac-0273-capture.txt').read_bytes(),
            (fixtures/'apple-05ac-0273-capture.done').read_bytes())
        self.assertEqual((fields['status'],fields['report_type'],fields['keyboard']),('CAPTURED','4','PASS'))
    def test_physical_capture(self):
        fixtures=capture.boot.ROOT/'tools/fixtures'
        fields=capture.validate_result(
            {'run':'69fe1189e88fb65d','release':'9640bd00eeb0ed49'},
            (fixtures/'apple-05ac-0291-capture.txt').read_bytes(),
            (fixtures/'apple-05ac-0291-capture.done').read_bytes())
        self.assertEqual(fields['status'],'CAPTURED')
        self.assertEqual(fields['keyboard'],'PASS')
        self.assertEqual(fields['reports'],'493')
        self.assertEqual(fields['errors'],'0')
    def test_pointer_trial_requires_measurements_and_desktop_exit(self):
        metadata=dict(self.metadata,pointer=True,model='MacBookAir6,2')
        with self.assertRaises(ValueError): capture.validate_result(metadata,self.data,self.completion(self.data))
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-pointer'])
        fields=capture.validate_result(metadata,data,self.completion(data))
        self.assertEqual(fields['pointer_trial'],'EXERCISED')
        self.assertEqual(fields['desktop_held_motion'],'3')
        for old,new in ((b'desktop_held_motion=3',b'desktop_held_motion=0'),
                        (b'desktop_held_motion=3',b'desktop_held_motion=6'),
                        (b'desktop_held_motion=3\n',b''),
                        (b'pointer_buttons=4',b'pointer_buttons=5'),
                        (b'pointer_buttons=4',b'pointer_buttons=2'),
                        (b'desktop_exit=PASS',b'desktop_exit=FAIL'),
                        (b'pointer_queue_overflows=0',b'pointer_queue_overflows=1')):
            payload=data[:data.index(b'crc32=')].replace(old,new)
            altered=payload+f"crc32={binascii.crc32(payload)&0xffffffff}\ncomplete={self.metadata['run']}\n".encode()
            with self.assertRaises(ValueError): capture.validate_result(metadata,altered,self.completion(altered))
    def test_air62_scroll_requires_both_directions_and_speed(self):
        metadata=dict(self.metadata,pointer=True,gestures=True,model='MacBookAir6,2')
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-scroll'])
        def validate(body):
            report=body+f"crc32={binascii.crc32(body)&0xffffffff}\ncomplete={metadata['run']}\n".encode()
            return capture.validate_result(metadata,report,self.completion(report))['gesture_trial']
        body=data.split(b'crc32=')[0]
        self.assertEqual(validate(body),'EXERCISED')
        for key in (b'desktop_scroll_positive=6',b'desktop_scroll_negative=5'):
            one=body.replace(key,key[:-1]+b'0')
            with self.assertRaises(ValueError): validate(one)
            self.assertEqual(validate(one.replace(b'gesture_trial=EXERCISED',b'gesture_trial=INCOMPLETE')),'INCOMPLETE')
            with self.assertRaises(ValueError): validate(body.replace(key+b'\n',b''))
        for old,new in ((b'desktop_start_speed=4',b'desktop_start_speed=3'),
                        (b'desktop_start_options=1',b'desktop_start_options=0'),
                        (b'gesture_scroll_events=12',b'gesture_scroll_events=10')):
            with self.assertRaises(ValueError): validate(body.replace(old,new))

    def test_gesture_measurements(self):
        metadata=dict(self.metadata,pointer=True,gestures=True)
        with self.assertRaises(ValueError): capture.validate_result(metadata,self.data,self.completion(self.data))
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-gestures'])
        self.assertEqual(capture.validate_result(metadata,data,self.completion(data))['gesture_trial'],'EXERCISED')
        payload=data[:data.index(b'crc32=')].replace(b'gesture_scroll_events=12',b'gesture_scroll_events=0')
        altered=payload+f"crc32={binascii.crc32(payload)&0xffffffff}\ncomplete={self.metadata['run']}\n".encode()
        with self.assertRaises(ValueError): capture.validate_result(metadata,altered,self.completion(altered))
    def test_air62_brightness(self):
        metadata=dict(self.metadata,pointer=True,gestures=True,tap_typing=True,model='MacBookAir6,2',
                      vertical_study=True,regular_desktop=True,brightness=True)
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-light'])
        self.assertEqual(capture.validate_result(metadata,data,self.completion(data))['brightness_trial'],'EXERCISED')
        for field in (b'pwm_bound=1',b'key_dim=1',b'brightness_restored=1',b'pwm_released=1',
                      b'key_raised=1',b'brightness_writes=2',b'pwm_sampled=1'):
            body=data.split(b'crc32=')[0].replace(field,field[:-1]+b'0')
            changed=body+f"crc32={binascii.crc32(body)&0xffffffff}\ncomplete={metadata['run']}\n".encode()
            with self.subTest(field=field),self.assertRaises(ValueError):
                capture.validate_result(metadata,changed,self.completion(changed))

    def test_air62_power(self):
        metadata=dict(self.metadata,pointer=True,gestures=True,tap_typing=True,model='MacBookAir6,2',
                      vertical_study=True,regular_desktop=True,brightness=True,power=True)
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-power'])
        self.assertEqual(capture.validate_result(metadata,data,self.completion(data))['power_trial'],'EXERCISED')
        for field in (b'power_started=1',b'power_stopped=1',b'power_phase=3',b'power_dc_samples=1',
                      b'power_ac_samples=2',b'power_fresh=1',b'power_ac=1',b'power_attempts=3'):
            body=data.split(b'crc32=')[0].replace(field,field[:-1]+b'0')
            changed=body+f"crc32={binascii.crc32(body)&0xffffffff}\ncomplete={metadata['run']}\n".encode()
            with self.subTest(field=field),self.assertRaises(ValueError):
                capture.validate_result(metadata,changed,self.completion(changed))

    def test_air62_sensors(self):
        metadata=dict(self.metadata,pointer=True,gestures=True,tap_typing=True,model='MacBookAir6,2',
                      vertical_study=True,regular_desktop=True,brightness=True,power=True,sensors=True)
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-sensors'])
        self.assertEqual(capture.validate_result(metadata,data,self.completion(data))['sensor_trial'],'EXERCISED')
        for field in (b'cpu_fresh=1',b'fan_fresh=1',b'fan_samples=3',b'lksb_checked=1',
                      b'key_f5=1',b'key_f6=1',b'power_stopped=1',b'lksb_match=1',b'cpu_flags=19'):
            body=data.split(b'crc32=')[0].replace(field,field[:-1]+b'0')
            changed=body+f"crc32={binascii.crc32(body)&0xffffffff}\ncomplete={metadata['run']}\n".encode()
            with self.subTest(field=field),self.assertRaises(ValueError):
                capture.validate_result(metadata,changed,self.completion(changed))

    def test_air62_keyboard_light(self):
        metadata=dict(self.metadata,pointer=True,gestures=True,tap_typing=True,model='MacBookAir6,2',
                      vertical_study=True,regular_desktop=True,brightness=True,power=True,sensors=True,keyboard_light=True)
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-keys'])
        self.assertEqual(capture.validate_result(metadata,data,self.completion(data))['keyboard_light_trial'],'EXERCISED')
        for field in (b'kbd_baseline=1',b'kbd_peak=64',b'kbd_up=2',b'kbd_down=2',
                      b'key_f5=3',b'key_f6=2',b'kbd_off=1',b'power_stopped=1',b'lksb_match=1'):
            body=data.split(b'crc32=')[0].replace(field,field[:-1]+b'0')
            changed=body+f"crc32={binascii.crc32(body)&0xffffffff}\ncomplete={metadata['run']}\n".encode()
            with self.subTest(field=field),self.assertRaises(ValueError):
                capture.validate_result(metadata,changed,self.completion(changed))

    def test_air62_audio_result(self):
        values=dict(state=2,error=0,codec=0x10134208,subsystem=0x106b7200,volume=10,
                    output=0,pending=0,caps=11,present=0,started=4,completed=4,
                    speaker=2,headphone=1,muted=1,inserted=1,removed=1,changes=4,mutes=1)
        fields={'audio_'+k:str(v) for k,v in values.items()}
        fields['desktop_exit']='PASS'
        self.assertTrue(capture.audio_result(fields))
        for k in ('audio_subsystem','audio_mutes','audio_caps'):
            self.assertFalse(capture.audio_result(dict(fields,**{k:'0'})))
        for k in ('audio_volume','audio_completed','audio_removed'):
            with self.assertRaises(ValueError):
                capture.audio_result(dict(fields,**{k:'26'}))
        del fields['audio_started']
        with self.assertRaises(ValueError): capture.audio_result(fields)

    def test_air62_full_range(self):
        metadata=dict(self.metadata,pointer=True,gestures=True,tap_typing=True,model='MacBookAir6,2',
                      vertical_study=True,regular_desktop=True,brightness=True,power=True,sensors=True,
                      keyboard_light=True,full_range=True)
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-range'])
        self.assertEqual(capture.validate_result(metadata,data,self.completion(data))['keyboard_light_trial'],'EXERCISED')
        for field in (b'kbd_peak=255',b'kbd_slider=1',b'kbd_off=1',b'key_f5=3',b'key_f6=2'):
            body=data.split(b'crc32=')[0].replace(field,field[:-1]+b'0')
            changed=body+f"crc32={binascii.crc32(body)&0xffffffff}\ncomplete={metadata['run']}\n".encode()
            with self.subTest(field=field),self.assertRaises(ValueError):
                capture.validate_result(metadata,changed,self.completion(changed))

    def test_regular_desktop_identity(self):
        metadata=dict(self.metadata,pointer=True,gestures=True,tap_typing=True,model='MacBookAir6,2',
                      vertical_study=True,regular_desktop=True)
        binary=str(capture.boot.ROOT/'build/tests/trackpad-capture-host')
        data=subprocess.check_output([binary,'--dump-apps'])
        self.assertEqual(capture.validate_result(metadata,data,self.completion(data))['desktop_session'],'apps')
        study=subprocess.check_output([binary,'--dump-air62-policy'])
        with self.assertRaisesRegex(ValueError,'regular desktop'): capture.validate_result(metadata,study,self.completion(study))
        with self.assertRaisesRegex(ValueError,'--air62'): capture.prepare('1234-ABCD',regular=True)

    def test_air62_tap_typing(self):
        metadata=dict(self.metadata,pointer=True,gestures=True,tap_typing=True,vertical_study=True,model='MacBookAir6,2')
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-air62-policy'])
        def validate(body):
            report=body+f"crc32={binascii.crc32(body)&0xffffffff}\ncomplete={metadata['run']}\n".encode()
            return capture.validate_result(metadata,report,self.completion(report))['tap_typing_trial']
        body=data.split(b'crc32=')[0]
        self.assertEqual(validate(body),'EXERCISED')
        for key in (b'tap_primary=2',b'tap_secondary=1',b'desktop_secondary_presses=1',b'gesture_typing_suppressed=3',
                    b'desktop_start_options=15',b'input_policy_options=15',b'desktop_scroll_positive=6'):
            with self.subTest(key=key), self.assertRaises(ValueError):
                validate(body.replace(key,key[:-1]+b'0'))
        for key in (b'desktop_vertical_commits=2',b'desktop_tap_pending_frames=4',b'desktop_typing_two_frames=1'):
            with self.assertRaises(ValueError): validate(body.replace(key,key[:-1]+b'99'))
            with self.assertRaises(ValueError): validate(body.replace(key+b'\n',b''))
        for value in (b'', b'desktop_secondary_presses=3\n'):
            with self.assertRaises(ValueError): validate(body.replace(b'desktop_secondary_presses=1\n',value))

    def test_tap_typing_coverage(self):
        metadata=dict(self.metadata,pointer=True,gestures=True,tap_typing=True)
        with self.assertRaises(ValueError): capture.validate_result(metadata,self.data,self.completion(self.data))
        data=subprocess.check_output([str(capture.boot.ROOT/'build/tests/trackpad-capture-host'),'--dump-policy'])
        self.assertEqual(capture.validate_result(metadata,data,self.completion(data))['tap_typing_trial'],'EXERCISED')
        for old,new in ((b'tap_primary=2',b'tap_primary=0'),(b'gesture_typing_suppressed=3',b'gesture_typing_suppressed=0'),(b'input_policy_options=14',b'input_policy_options=0')):
            payload=data[:data.index(b'crc32=')].replace(old,new)
            def seal(body):
                return body+f"crc32={binascii.crc32(body)&0xffffffff}\ncomplete={self.metadata['run']}\n".encode()
            altered=seal(payload)
            with self.assertRaises(ValueError): capture.validate_result(metadata,altered,self.completion(altered))
            altered=seal(payload.replace(b'tap_typing_trial=EXERCISED',b'tap_typing_trial=INCOMPLETE'))
            self.assertEqual(capture.validate_result(metadata,altered,self.completion(altered))['tap_typing_trial'],'INCOMPLETE')

    def test_physical_pointer_trial(self):
        fixtures=capture.boot.ROOT/'tools/fixtures'
        fields=capture.validate_result(
            {'run':'0133f0fdf2364d7b','release':'fecfea827320e7c3','pointer':True},
            (fixtures/'apple-05ac-0291-pointer.txt').read_bytes(),
            (fixtures/'apple-05ac-0291-pointer.done').read_bytes())
        self.assertEqual(fields['pointer_trial'],'EXERCISED')
        self.assertEqual(fields['desktop_exit'],'PASS')
        self.assertEqual(fields['pointer_motion'],'1905')
        self.assertEqual(fields['pointer_buttons'],'18')
        for key in ('pointer_cancels','pointer_queue_overflows','keyboard_dropped','errors','malformed'):
            self.assertEqual(fields[key],'0')
    def test_physical_scroll_trial(self):
        fixtures=capture.boot.ROOT/'tools/fixtures'
        fields=capture.validate_result(
            {'run':'c2bd37adbee95638','release':'a39982cf4c4499be','pointer':True,'gestures':True},
            (fixtures/'apple-05ac-0291-scroll.txt').read_bytes(),
            (fixtures/'apple-05ac-0291-scroll.done').read_bytes())
        self.assertEqual(fields['gesture_trial'],'EXERCISED')
        self.assertEqual(fields['gesture_scroll_events'],'1325')
        # Exercised scrolling does not imply exercised accidental-touch filters.
        self.assertEqual(fields['gesture_typing_suppressed'],'0')
        self.assertEqual(fields['gesture_palm_suppressed'],'0')
        for key in ('pointer_cancels','pointer_queue_overflows','keyboard_dropped','errors','malformed'):
            self.assertEqual(fields[key],'0')
    def test_physical_filter_exercise(self):
        fixtures=capture.boot.ROOT/'tools/fixtures'
        fields=capture.validate_result(
            {'run':'9ac0910666546aa2','release':'4108b7a4e581d201','pointer':True,'gestures':True},
            (fixtures/'apple-05ac-0291-filters.txt').read_bytes(),
            (fixtures/'apple-05ac-0291-filters.done').read_bytes())
        self.assertEqual(fields['gesture_typing_suppressed'],'22')
        self.assertEqual(fields['gesture_palm_suppressed'],'729')
        self.assertEqual(fields['gesture_max_touch_major'],'1489')
        self.assertEqual(fields['gesture_trial'],'EXERCISED')
    def test_truncation_corruption_missing_completion(self):
        for data,done in ((self.data[:-1],self.completion(self.data)),
                          (self.data.replace(b'AaZz09',b'AaZz08'),self.completion(self.data)),
                          (self.data,b'')):
            with self.assertRaises(ValueError): capture.validate_result(self.metadata,data,done)
    def test_inner_checksum_identity_and_coverage(self):
        corrupted=self.data.replace(b'AaZz09',b'AaZz08')
        with self.assertRaises(ValueError): capture.validate_result(self.metadata,corrupted,self.completion(corrupted))
        with self.assertRaises(ValueError): capture.validate_result(dict(self.metadata,release='0'*16),self.data,self.completion(self.data))
        payload=self.data[:self.data.index(b'crc32=')].replace(b'max_contacts=2',b'max_contacts=1')
        data=payload+f"crc32={binascii.crc32(payload)&0xffffffff}\ncomplete={self.metadata['run']}\n".encode()
        with self.assertRaises(ValueError): capture.validate_result(self.metadata,data,self.completion(data))
    def test_root_required_for_launch(self):
        with patch.object(capture.os,'geteuid',return_value=1000):
            with self.assertRaises(RuntimeError): capture.launch(None)

if __name__=='__main__': unittest.main()
