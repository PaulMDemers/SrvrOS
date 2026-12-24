"""Air7,1 service protocol tests with no host writes, root, or real device operations."""
import hashlib
import io
import json
from pathlib import Path
import socket
import struct
import tempfile
import unittest
from unittest.mock import patch

import air71_service as service
import air71_client as client


class ServiceTests(unittest.TestCase):
    def setUp(self):
        self.old = '1' * 16
        self.new = '2' * 16
        self.files = {name: name.encode() for name in service.LIMITS}
        self.files['manifest.json'] = b'{}'
        self.seal = hashlib.sha256(self.files['manifest.json']).hexdigest()

    def wire(self, action='install'):
        return (f'{action} {self.old} {self.new} {self.seal}\n'.encode() +
                b''.join(struct.pack('!I', len(data)) + data for data in self.files.values()))

    def test_rejected_before_host_work(self):
        with patch.object(service, 'host') as host, patch.object(service.boot, 'install') as install:
            for line in (b'reboot\n', b'check\nx', b'status /dev/sda\n', b'install ../\n',
                         b'x' * 192, self.wire()[:-1], self.wire()+b'X',
                         self.wire().replace(self.new.encode(), b'../../etc/passwd'),
                         self.wire().replace(self.new.encode(), service.RECOVERY.encode()),
                         self.wire().replace(self.seal.encode(), b'0' * 64),
                         self.wire().partition(b'\n')[0] + b'\n' + struct.pack('!I', 8193)):
                with self.subTest(header=line[:40]), self.assertRaises((ValueError, struct.error)):
                    service.handle(io.BytesIO(line))
            host.assert_not_called()
            install.assert_not_called()

    def test_wrong_peer(self):
        sock, peer = socket.socketpair()
        with sock, peer, patch.object(service.pwd, 'getpwnam') as user:
            user.return_value.pw_uid = -1
            with self.assertRaises(ValueError):
                service.serve(sock)

    def test_failed_check_or_stale_target_cannot_install(self):
        with patch.object(service, 'verify_trial'), patch.object(service, 'host') as host, \
                patch.object(service, 'inspect') as inspect, patch.object(service.boot, 'install') as install:
            host.return_value = self.old
            inspect.side_effect = ValueError('media failed')
            with self.assertRaises(ValueError):
                service.handle(io.BytesIO(self.wire()))
            inspect.side_effect = None
            host.side_effect = [self.old, self.new]
            with self.assertRaises(ValueError):
                service.handle(io.BytesIO(self.wire()))
            install.assert_not_called()

    def test_verify_receives_fixed_files_and_stops_before_install(self):
        def verify(folder, release):
            self.assertEqual(release, self.new)
            self.assertEqual({name:(folder/name).read_bytes() for name in service.LIMITS}, self.files)
        with patch.object(service, 'verify_trial', side_effect=verify) as check, \
                patch.object(service, 'host', return_value=self.old), \
                patch.object(service, 'inspect', return_value='clean'), \
                patch.object(service.boot, 'install') as install:
            result = service.handle(io.BytesIO(self.wire('verify')))
            self.assertEqual(result, dict(current=self.old, checks='clean'))
            check.assert_called_once()
            install.assert_not_called()

    def test_wrong_loader_and_wrong_workspace(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp)
            for loader, volume in [('f'*64, service.VOLUME), (service.LOADER_HASH, '12345678')]:
                hashes = dict.fromkeys(service.boot.FILES, 'a'*64)
                hashes['loader/BOOTX64.EFI'] = loader
                version = f'ram-usb-v1-intel-takeover-laptop-probe-{volume}-auto-return'
                data = dict(sha256=hashes, release=self.new, git_dirty=True, git_head='a'*40,
                            config_version=version)
                (p/'manifest.json').write_text(json.dumps(data))
                with patch.object(service.boot, 'verify') as verify, self.assertRaises(ValueError):
                    service.verify_trial(p, self.new)
                verify.assert_not_called()

    def test_observer_transport_and_pin(self):
        hashes = dict.fromkeys(service.boot.FILES, 'b'*64)
        hashes['loader/BOOTX64.EFI'] = service.LOADER_HASH
        hashes[service.boot.AIR_HANDOFF] = service.EFI_HASH
        data = dict(release=self.new, sha256=hashes, git_head='a'*40, git_dirty=True,
                    config_version=service.EFI_PROFILE, source_bound=True,
                    efi_trace_version=1, efi_config_handoff=1)
        self.files[service.boot.AIR_HANDOFF] = b'helper'
        def receive():
            self.files['manifest.json'] = json.dumps(data).encode()
            self.seal = hashlib.sha256(self.files['manifest.json']).hexdigest()
            return service.handle(io.BytesIO(self.wire('verify')))
        with patch.object(service.boot, 'verify') as verify, patch.object(service, 'host', return_value=self.old), patch.object(service, 'inspect', return_value='clean'):
            receive()
            verify.assert_called_once()
            for key in ('source_bound','efi_trace_version','efi_config_handoff'):
                with self.subTest(key=key), patch.dict(data,{key:0}), self.assertRaises(ValueError):
                    receive()
            with patch.dict(hashes,{service.boot.AIR_HANDOFF:'0'*64}), self.assertRaises(ValueError):
                receive()
            for version, home in (("v22", service.EFI_HOME_PROFILE), ("v54", service.EFI_BATTERY_HOME_PROFILE),
                                  ("v55", service.EFI_SERVICES_HOME_PROFILE), ("v55-keys", service.EFI_KEYS_HOME_PROFILE),
                                  ("v55-range", service.EFI_RANGE_HOME_PROFILE), ("v22", service.EFI_ATTACH_PROFILE),
                                  ("v22", service.EFI_PREPARE_PROFILE), ("v22", service.EFI_RECEIVE_PROFILE),
                                  ("v22", service.EFI_SUSTAIN_PROFILE), ("v22", service.EFI_DISCOVER_PROFILE),
                                  ("v22", service.EFI_HOLD_PROFILE), ("v22", service.EFI_PROBE_PROFILE),
                                  ("v22", service.EFI_ASSOC_PROFILE), ("v22", service.EFI_WPA_PROFILE), ("v22", service.EFI_DHCP_PROFILE), ("v22", service.EFI_HTTP_PROFILE), ("v22", service.EFI_WORKER_PROFILE), ("v22", service.EFI_ENDURANCE_PROFILE), ("v22", service.EFI_SAVED_PROFILE), ("v22", service.EFI_SAVEDCHECK_PROFILE), ("v22", service.EFI_DAILY_PROFILE), ("v22", service.EFI_CONNECTED_PROFILE), ("v22", service.EFI_RECONNECT_PROFILE), ("v22", service.EFI_WIFI_PROFILE), ("v22", service.EFI_GATEWAY_PROFILE)):
                with patch.dict(data, config_version=home):
                    receive()
                    for bad in (dict(config_version=home.replace('air71', 'air72')),
                                dict(config_version=home.replace('6ada85bb', '37d8c5d0')),
                                dict(config_version=home.replace(version, 'v58')),
                                dict(config_version=home.replace(version, 'v53')),
                                dict(native_scanout_version=3), dict(desktop_present_version=3),
                                dict(source_bound=False), dict(efi_config_handoff=0)):
                        with patch.dict(data, bad), self.assertRaises(ValueError):
                            receive()
            for mode in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
                with patch.dict(data, config_version=service.EFI_ATTACH_PROFILE.replace("attach", mode)), self.assertRaises(ValueError):
                    receive()
            with patch.dict(data, config_version=service.EFI_SCANOUT_PROFILE):
                with self.assertRaises(ValueError):
                    receive()
                with patch.dict(data, native_scanout_version=3, progress_updates=64):
                    receive()
                    for bad in (dict(native_scanout_version=2), dict(progress_updates=61),
                                dict(wake_census_version=3), dict(desktop_present_version=3)):
                        with patch.dict(data, bad), self.assertRaises(ValueError):
                            receive()
            with patch.dict(data, config_version=service.EFI_DESKTOP_PROFILE,
                            native_scanout_version=3, progress_updates=64):
                with self.assertRaises(ValueError):
                    receive()
                with patch.dict(data, desktop_present_version=3):
                    receive()
                    for bad in (dict(desktop_present_version=2), dict(native_scanout_version=2),
                                dict(progress_updates=61), dict(wake_census_version=3),
                                dict(config_version=service.EFI_DESKTOP_PROFILE.replace("paced-", ""))):
                        with patch.dict(data, bad), self.assertRaises(ValueError):
                            receive()
            for profile, version in ((service.EFI_WAKE_PROFILE, 1), (service.EFI_RING_PROFILE, 3), (service.EFI_VCS1_PROFILE, 4), (service.EFI_VCS1_C3_PROFILE, 5), (service.EFI_RC6_IDLE_PROFILE, 6), (service.EFI_VCS1_RTC_PROFILE, 7), (service.EFI_VCS1_DEPTH_PROFILE, 8), (service.EFI_VCS1_C7S_PROFILE, 9), (service.EFI_VCS1_PCH_PROFILE, 10), (service.EFI_VCS1_PREACK_PROFILE, 16), (service.EFI_VCS1_D3HOT_PROFILE, 17), (service.EFI_VCS1_D3IDLE_PROFILE, 18), (service.EFI_VCS1_TRANSFER_PROFILE, 19), (service.EFI_VCS1_VENDOR_PROFILE, 20), (service.EFI_VCS1_WIDGET_PROFILE, 21), (service.EFI_VCS1_HWAKE_PROFILE, 22), (service.EFI_VCS1_HRESET_PROFILE, 23), (service.EFI_VCS1_WPULSE_PROFILE, 24), (service.EFI_VCS1_CRST_PROFILE, 15), (service.EFI_VCS1_RESTART_PROFILE, 14), (service.EFI_VCS1_ROUTES_PROFILE, 13), (service.EFI_VCS1_CODEC_PROFILE, 12), (service.EFI_VCS1_BCS_PROFILE, 11)):
                with self.subTest(profile=profile), patch.dict(data, config_version=profile):
                    with self.assertRaises(ValueError):
                        receive()
                    for wrong in {1, 2, 3, 4, 5, 10, 11} - {version}:
                        with patch.dict(data, wake_census_version=wrong), self.assertRaises(ValueError):
                            receive()
                    with patch.dict(data, wake_census_version=version):
                        receive()
            with patch.dict(data, config_version=service.EFI_PROFILE, wake_census_version=1):
                with self.assertRaises(ValueError):
                    receive()

    def test_cpu_profile_is_read_only(self):
        config = service.boot.limine_config(self.new, service.CPU_PROFILE)
        tokens = config.split("cmdline: ")[1].splitlines()[0].split()
        self.assertIn("srvros.capture=cpu-load", tokens)
        self.assertIn("srvros.power=read-only", tokens)
        self.assertIn("srvros.sensors=cpu", tokens)
        self.assertIn("srvros.smc=read-only", tokens)
        self.assertFalse(any(t.startswith(("srvros.idle=", "srvros.ap=")) for t in tokens))

    def test_power_preflight_is_exact(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(service.boot, 'verify') as verify:
            folder = Path(tmp)
            hashes = dict.fromkeys(service.boot.FILES, 'b'*64)
            hashes['loader/BOOTX64.EFI'] = service.LOADER_HASH
            data = dict(release=self.new, sha256=hashes, git_head='a'*40, git_dirty=True,
                        config_version=service.POWER_PROFILE)
            def check(profile):
                (folder/'manifest.json').write_text(json.dumps(dict(data, config_version=profile)))
                service.verify_trial(folder, self.new)
            check(service.POWER_PROFILE)
            check(service.SAMPLE_PROFILE)
            check(service.SMBUS_PROFILE)
            check(service.AC_PROFILE)
            check(service.MONITOR_PROFILE)
            check(service.HOME_AC_PROFILE)
            check(service.CPU_PROFILE)
            check(service.MWAIT_PROFILE)
            check(service.AP_OWNER_PROFILE)
            check(service.AP_TIMER_PROFILE)
            check(service.AP_ALLIDLE_PROFILE)
            check(service.AP_CYCLES_PROFILE)
            check(service.AP_SINGLE_PROFILE)
            check(service.AP_C3_PROFILE)
            check(service.AP_PACKAGE_PROFILE)
            check(service.AP_PLATFORM_PROFILE)
            self.assertEqual(verify.call_count,16)
            for wrong in (service.CPU_PROFILE.replace("6ada85bb", "12345678"),
                          service.CPU_PROFILE + "-auto-return",
                          service.CPU_PROFILE.replace("v35", "v1-mwait"),
                          service.AP_ALLIDLE_PROFILE.removesuffix("-auto-return"),
                          service.AP_CYCLES_PROFILE.removesuffix("-auto-return"),
                          service.AP_SINGLE_PROFILE.removesuffix("-auto-return"),
                          service.AP_ALLIDLE_PROFILE.replace("6ada85bb","12345678"),
                          service.AP_CYCLES_PROFILE.replace("6ada85bb","12345678"),
                          service.AP_SINGLE_PROFILE.replace("6ada85bb","12345678"),
                          service.AP_TIMER_PROFILE.removesuffix("-auto-return"),
                          service.AP_TIMER_PROFILE.replace("6ada85bb","12345678"),
                          service.AP_OWNER_PROFILE.removesuffix("-auto-return"),
                          service.AP_OWNER_PROFILE.replace("6ada85bb","12345678"),
                          service.AP_OWNER_PROFILE.replace("ap-owner","ap-c3"),
                          service.AP_OWNER_PROFILE.replace("ap-owner","ap-package"),
                          service.MWAIT_PROFILE+"-auto-return",
                          service.MWAIT_PROFILE.replace("6ada85bb","12345678"),
                          service.AP_C3_PROFILE.replace("6ada85bb","12345678"),
                          service.AP_PACKAGE_PROFILE.replace("6ada85bb","12345678"),
                          service.AP_PACKAGE_PROFILE+"-auto-return",
                          service.AP_PLATFORM_PROFILE.replace("6ada85bb","12345678"),
                          service.AP_PLATFORM_PROFILE+"-auto-return",
                          service.AP_PLATFORM_PROFILE.replace("ap-platform","ap-platform-write")):
                with self.assertRaises(ValueError):
                    check(wrong)
            for wrong in (service.HOME_AC_PROFILE.replace('6ada85bb','12345678'),
                          service.HOME_AC_PROFILE.removesuffix('-auto-return'),
                          service.HOME_AC_PROFILE.replace('home-ac','home-work')):
                with self.assertRaises(ValueError):
                    check(wrong)
            for wrong in (service.MONITOR_PROFILE.replace('6ada85bb','12345678'),
                          service.MONITOR_PROFILE.removesuffix('-auto-return'),
                          service.MONITOR_PROFILE.replace('monitor','monitor-work')):
                with self.assertRaises(ValueError):
                    check(wrong)
            for wrong in (service.AC_PROFILE.replace('6ada85bb','12345678'),
                          service.AC_PROFILE.removesuffix('-auto-return'),
                          service.AC_PROFILE.replace('air71-ac','air71-ac-files')):
                with self.assertRaises(ValueError):
                    check(wrong)
            for wrong in (service.SMBUS_PROFILE.replace('6ada85bb','12345678'),
                          service.SMBUS_PROFILE.removesuffix('-auto-return'),
                          service.SMBUS_PROFILE.replace('smbus','smbus-files')):
                with self.assertRaises(ValueError):
                    check(wrong)
            for wrong in (service.SAMPLE_PROFILE.replace('6ada85bb','12345678'),
                          service.SAMPLE_PROFILE.removesuffix('-auto-return'),
                          service.SAMPLE_PROFILE.replace('air71-battery','air71-battery-service')):
                with self.assertRaises(ValueError):
                    check(wrong)
            for wrong in ('v60', 'v61', 'v31'):
                with self.assertRaises(ValueError):
                    check(service.POWER_PROFILE.replace('v1-air71-power',wrong))
            for wrong in (service.POWER_PROFILE.replace('6ada85bb','12345678'),
                          service.POWER_PROFILE.removesuffix('-auto-return')):
                with self.assertRaises(ValueError):
                    check(wrong)

    def test_engine_prepare_requires_bound_source(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(service.boot, 'verify') as verify:
            folder = Path(tmp)
            hashes = dict.fromkeys(service.boot.FILES, 'b'*64)
            hashes['loader/BOOTX64.EFI'] = service.LOADER_HASH
            data = dict(release=self.new, sha256=hashes, git_head='a'*40, git_dirty=True,
                        config_version='ram-usb-v1-intel-engine-prepare-laptop-probe-6ada85bb-auto-return')
            def check():
                (folder/'manifest.json').write_text(json.dumps(data))
                service.verify_trial(folder, self.new)
            with self.assertRaises(ValueError):
                check()
            data['source_bound'] = False
            with self.assertRaises(ValueError):
                check()
            data['source_bound'] = True
            check()
            verify.assert_called_once_with(folder, self.new)
            data['config_version'] = data['config_version'].replace('engine-prepare', 'takeover')
            with self.assertRaises(ValueError):
                check()

    def test_remount_on_request_failure(self):
        with patch.object(client, 'USB') as usb, patch.object(client, 'SERIAL') as serial, \
                patch.object(client.Path, 'resolve') as resolve, patch.object(client, 'request', side_effect=OSError), \
                patch.object(client.hardware_test, 'volume_mount') as mount, patch.object(client.subprocess, 'run') as cmd:
            dev = resolve.return_value
            usb.resolve.return_value = serial.resolve.return_value = dev
            mount.return_value.stat.return_value.st_dev = dev.stat.return_value.st_rdev
            with self.assertRaises(OSError):
                client.run('check')
            self.assertEqual([call.args[0][1] for call in cmd.call_args_list], ['unmount', 'mount'])


class OnceTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.grub = Path(self.tmp.name)
        self.once = service.once
        patcher = patch.object(self.once, 'GRUB', self.grub)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.current = '1' * 16
        self.seal = 'a' * 64
        self.cfg = self.grub / 'grub.cfg'
        self.cfg.write_text(self.once.HOOK + '\n' + service.boot.grub_config('051D-FBF0', self.current, service.RECOVERY))
        self.env = self.grub / self.once.NAME
        self.hook = self.grub / 'custom.cfg'

    def send(self, request):
        if request.startswith('arm '):
            request = 'arm-usb ' + request[4:] + '\nsession-0000000000000001-00 session-0000000000000002-00'

        with patch.object(service, 'host', return_value=self.current), \
                patch.object(service.boot, 'digest', return_value=self.seal), \
                patch.object(service.boot, 'GRUB_CFG', self.cfg), \
                patch.object(service, 'output', return_value='next_entry=\n'):
            return service.handle(io.BytesIO((request+'\n').encode()))

    def test_refuse_legacy_and_unsafe_baselines(self):
        old = f'arm {self.current} {self.seal}\n'
        with self.assertRaises(ValueError):
            service.handle(io.BytesIO(old.encode()))
        a, b = 'session-0000000000000001-00', 'session-0000000000000002-00'
        for baseline in ('', a, f'{a} {a}', f'{b} {a}', f'{a} {b};halt', f'{a} {b}\nextra'):
            with self.subTest(baseline=baseline), self.assertRaises(ValueError):
                self.send(f'arm-usb {self.current} {self.seal}\n{baseline}')
        self.assertFalse(self.env.exists() or self.hook.exists())

    def test_max_baseline_roundtrip(self):
        request = f'arm-usb {self.current} {self.seal}\n'
        for count in (128, 129, 146, 147, self.once.MAX_SESSIONS):
            names = [f'session-{n:016x}-00' for n in range(count)]
            self.assertEqual(self.send(request + ' '.join(names))['selection'], 'armed')
            self.assertEqual(self.once.state(self.current), 'armed')
            self.assertIn(f'"$#" = "{count}"', self.hook.read_text())
            self.assertLessEqual(self.hook.stat().st_size, self.once.HOOK_BYTES)
            self.assertIn('/Logs/' + names[-1], self.hook.read_text())
            self.once.cancel()
        extra = names + ['session-ffffffffffffffff-00']
        with self.assertRaises(ValueError):
            self.once.validate_sessions(extra)
        with self.assertRaises(ValueError):
            self.send(request + ' '.join(extra))
        self.assertFalse(self.env.exists() or self.hook.exists())

    def test_arm_readback_consume_and_cancel(self):
        import subprocess
        request = f'arm {self.current} {self.seal}'
        self.assertEqual(self.send(request)['selection'], 'armed')
        self.assertEqual(self.send('status')['selection'], 'armed')
        with self.assertRaises(ValueError):
            self.send(request)
        subprocess.run(['grub-editenv', self.env, 'set',
                        f'{self.once.KEY}=used-{self.current}'], check=True)
        self.assertEqual(self.send('status')['selection'], 'used')
        with self.assertRaises(ValueError):
            self.send(request)
        self.assertEqual(self.send('cancel')['selection'], 'none')
        self.assertFalse(self.hook.exists() or self.env.exists())
        self.assertEqual(self.send('status')['selection'], 'none')

    def test_foreign_files_and_stale_release(self):
        for request in (f'arm {self.current} {"b"*64}', f'arm {"2"*16} {self.seal}',
                        f'arm {self.current} {self.seal} extra', 'arm ../path xyz'):
            with self.assertRaises(ValueError):
                self.send(request)
        self.assertFalse(self.hook.exists() or self.env.exists())
        self.hook.write_text('unrelated configuration')
        for request in ('cancel', f'arm {self.current} {self.seal}'):
            with self.assertRaises(ValueError):
                self.send(request)
            self.assertEqual(self.hook.read_text(), 'unrelated configuration')

    def test_no_hook_no_activation(self):
        self.cfg.write_text('missing')
        with self.assertRaises(ValueError):
            self.send(f'arm {self.current} {self.seal}')
        self.assertFalse(self.hook.exists() or self.env.exists())

    def test_corrupt_request_cancellable(self):
        self.send(f'arm {self.current} {self.seal}')
        self.env.write_bytes(b'invalid')
        with self.assertRaises(ValueError):
            self.send('status')
        self.send('cancel')
        self.assertFalse(self.hook.exists() or self.env.exists())

    def test_preexisting_symlink(self):
        self.env.symlink_to(self.cfg)
        with self.assertRaises(ValueError):
            self.send(f'arm {self.current} {self.seal}')
        self.assertTrue(self.env.is_symlink())
        self.assertFalse(self.hook.exists())
