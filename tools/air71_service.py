"""Socket-activated trial installer for Paul's MacBookAir7,1. Run installed copy with -ISB."""
import contextlib
import io
import json
import os
from pathlib import Path
import pwd
import re
import socket
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import air71_once as once
import hardware_boot as boot
import hardware_test
from check_exfat_allocation import select_partition

SOCKET = '/run/srvros-air71.sock'
RECOVERY = 'b01bbc5db9b59bd4'
RECOVERY_HASH = 'bc502f8e19858d71fb89506acc79b613fbff3cf7f7ef8c2d931313e5e4248165'
LOADER_HASH = '333f7a69379b1f47e019be215885cdc078b9edd6e9255cbe2f706d6c5ec0ef06'
VOLUME = '6ada85bb'
ESP_UUID = '051D-FBF0'
USB = Path('/dev/disk/by-partuuid/cdcf25cc-aa64-4468-b5e1-f562c2cddfec')
SERIAL = Path('/dev/disk/by-id/usb-_USB_DISK_3.0_071C56D68BF37909-0:0-part2')
EFI_PROFILE = boot.AIR_OBSERVER + 'laptop-probe-6ada85bb-auto-return'
EFI_WAKE_PROFILE = boot.AIR_WAKE_CHECK + 'laptop-probe-6ada85bb-auto-return'
EFI_RING_PROFILE = boot.AIR_RING_CHECK + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_PROFILE = boot.AIR_VCS1 + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_WPULSE_PROFILE = boot.AIR_VCS1_WPULSE + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_HRESET_PROFILE = boot.AIR_VCS1_HRESET + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_HWAKE_PROFILE = boot.AIR_VCS1_HWAKE + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_WIDGET_PROFILE = boot.AIR_VCS1_WIDGET + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_VENDOR_PROFILE = boot.AIR_VCS1_VENDOR + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_TRANSFER_PROFILE = boot.AIR_VCS1_TRANSFER + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_D3IDLE_PROFILE = boot.AIR_VCS1_D3IDLE + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_D3HOT_PROFILE = boot.AIR_VCS1_D3HOT + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_PREACK_PROFILE = boot.AIR_VCS1_PREACK + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_CRST_PROFILE = boot.AIR_VCS1_CRST + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_RESTART_PROFILE = boot.AIR_VCS1_RESTART + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_ROUTES_PROFILE = boot.AIR_VCS1_ROUTES + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_CODEC_PROFILE = boot.AIR_VCS1_CODEC + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_BCS_PROFILE = boot.AIR_VCS1_BCS + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_PCH_PROFILE = boot.AIR_VCS1_PCH + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_C7S_PROFILE = boot.AIR_VCS1_C7S + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_DEPTH_PROFILE = boot.AIR_VCS1_DEPTH + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_RTC_PROFILE = boot.AIR_VCS1_RTC + 'laptop-probe-6ada85bb-auto-return'
EFI_RC6_IDLE_PROFILE = boot.AIR_RC6_IDLE + 'laptop-probe-6ada85bb-auto-return'
EFI_VCS1_C3_PROFILE = boot.AIR_VCS1_C3 + 'laptop-probe-6ada85bb-auto-return'
EFI_CENSUS = {EFI_VCS1_WPULSE_PROFILE: 24, EFI_VCS1_HRESET_PROFILE: 23, EFI_VCS1_HWAKE_PROFILE: 22, EFI_VCS1_WIDGET_PROFILE: 21, EFI_VCS1_VENDOR_PROFILE: 20, EFI_VCS1_TRANSFER_PROFILE: 19, EFI_VCS1_D3IDLE_PROFILE: 18, EFI_VCS1_D3HOT_PROFILE: 17, EFI_VCS1_PREACK_PROFILE: 16, EFI_VCS1_CRST_PROFILE: 15, EFI_VCS1_RESTART_PROFILE: 14, EFI_VCS1_ROUTES_PROFILE: 13, EFI_VCS1_CODEC_PROFILE: 12, EFI_VCS1_BCS_PROFILE: 11, EFI_VCS1_PCH_PROFILE: 10, EFI_VCS1_C7S_PROFILE: 9, EFI_VCS1_DEPTH_PROFILE: 8, EFI_VCS1_RTC_PROFILE: 7, EFI_RC6_IDLE_PROFILE: 6, EFI_VCS1_C3_PROFILE: 5, EFI_VCS1_PROFILE: 4, EFI_WAKE_PROFILE: 1, EFI_RING_PROFILE: 3}
EFI_SCANOUT_PROFILE = boot.AIR_PROGRESS + 'laptop-probe-6ada85bb-auto-return'
EFI_DESKTOP_PROFILE = boot.AIR_DESKTOP_PACED + 'laptop-probe-6ada85bb-auto-return'
# v35 returns after a saved, unmounted capture, including sensor refusals.
CPU_PROFILE = 'ram-usb-v35-laptop-probe-6ada85bb'
AP_PLATFORM_PROFILE = 'ram-usb-v1-ap-platform-laptop-probe-6ada85bb'
AP_PACKAGE_PROFILE = 'ram-usb-v1-ap-package-laptop-probe-6ada85bb'
AP_C3_PROFILE = 'ram-usb-v1-ap-c3-laptop-probe-6ada85bb'
AP_ALLIDLE_PROFILE = 'ram-usb-v1-ap-allidle-laptop-probe-6ada85bb-auto-return'
AP_CYCLES_PROFILE = 'ram-usb-v1-ap-cycles-laptop-probe-6ada85bb-auto-return'
AP_SINGLE_PROFILE = 'ram-usb-v1-ap-single-laptop-probe-6ada85bb-auto-return'
AP_TIMER_PROFILE = 'ram-usb-v1-ap-timer-laptop-probe-6ada85bb-auto-return'
AP_OWNER_PROFILE = 'ram-usb-v1-ap-owner-laptop-probe-6ada85bb-auto-return'
MWAIT_PROFILE = 'ram-usb-v1-mwait-c3-laptop-probe-6ada85bb'
HOME_AC_PROFILE = 'ram-usb-v1-air71-home-ac-laptop-probe-6ada85bb-auto-return'
MONITOR_PROFILE = 'ram-usb-v1-air71-monitor-laptop-probe-6ada85bb-auto-return'
AC_PROFILE = 'ram-usb-v1-air71-ac-laptop-probe-6ada85bb-auto-return'
SMBUS_PROFILE = 'ram-usb-v1-air71-smbus-laptop-probe-6ada85bb-auto-return'
SAMPLE_PROFILE = 'ram-usb-v1-air71-battery-laptop-probe-6ada85bb-auto-return'
POWER_PROFILE = 'ram-usb-v1-air71-power-laptop-probe-6ada85bb-auto-return'
EFI_HOME_PROFILE = boot.AIR71_HOME + 'v22-desktop-6ada85bb'
EFI_BATTERY_HOME_PROFILE = boot.AIR71_HOME + 'v54-desktop-6ada85bb'
EFI_SERVICES_HOME_PROFILE = boot.AIR71_HOME + 'v55-desktop-6ada85bb'
EFI_KEYS_HOME_PROFILE = boot.AIR71_HOME + 'v55-keys-desktop-6ada85bb'
EFI_RANGE_HOME_PROFILE = boot.AIR71_HOME + 'v55-range-desktop-6ada85bb'
EFI_ATTACH_PROFILE = boot.AIR71_ATTACH + 'v22-desktop-6ada85bb'
EFI_PREPARE_PROFILE = boot.AIR71_PREPARE + 'v22-desktop-6ada85bb'
EFI_RECEIVE_PROFILE = boot.AIR71_RECEIVE + 'v22-desktop-6ada85bb'
EFI_SUSTAIN_PROFILE = boot.AIR71_SUSTAIN + 'v22-desktop-6ada85bb'
EFI_DISCOVER_PROFILE = boot.AIR71_DISCOVER + 'v22-desktop-6ada85bb'
EFI_HOLD_PROFILE = boot.AIR71_HOLD + 'v22-desktop-6ada85bb'
EFI_PROBE_PROFILE = boot.AIR71_PROBE + 'v22-desktop-6ada85bb'
EFI_ASSOC_PROFILE = boot.AIR71_ASSOC + 'v22-desktop-6ada85bb'
EFI_WPA_PROFILE = boot.AIR71_WPA + 'v22-desktop-6ada85bb'
EFI_DHCP_PROFILE = boot.AIR71_DHCP + 'v22-desktop-6ada85bb'
EFI_HTTP_PROFILE = boot.AIR71_HTTP + 'v22-desktop-6ada85bb'
EFI_SAVED_PROFILE = boot.AIR71_SAVED + 'v22-desktop-6ada85bb'
EFI_SAVEDCHECK_PROFILE = boot.AIR71_SAVEDCHECK + 'v22-desktop-6ada85bb'
EFI_DAILY_PROFILE = boot.AIR71_DAILY + 'v22-desktop-6ada85bb'
EFI_CONNECTED_PROFILE = boot.AIR71_CONNECTED + 'v22-desktop-6ada85bb'
EFI_RECONNECT_PROFILE = boot.AIR71_RECONNECT + 'v22-desktop-6ada85bb'
EFI_WIFI_PROFILE = boot.AIR71_WIFI + 'v22-desktop-6ada85bb'
EFI_GATEWAY_PROFILE = boot.AIR71_GATEWAY + 'v22-desktop-6ada85bb'
EFI_ENDURANCE_PROFILE = boot.AIR71_ENDURANCE + 'v22-desktop-6ada85bb'
EFI_WORKER_PROFILE = boot.AIR71_WORKER + 'v22-desktop-6ada85bb'
EFI_PROFILES = (EFI_SAVED_PROFILE, EFI_SAVEDCHECK_PROFILE, EFI_DAILY_PROFILE, EFI_CONNECTED_PROFILE, EFI_RECONNECT_PROFILE, EFI_WIFI_PROFILE, EFI_GATEWAY_PROFILE, EFI_ENDURANCE_PROFILE, EFI_WORKER_PROFILE, EFI_HTTP_PROFILE, EFI_DHCP_PROFILE, EFI_WPA_PROFILE, EFI_ASSOC_PROFILE, EFI_PROBE_PROFILE, EFI_HOLD_PROFILE, EFI_DISCOVER_PROFILE, EFI_SUSTAIN_PROFILE, EFI_RECEIVE_PROFILE, EFI_PREPARE_PROFILE, EFI_ATTACH_PROFILE, EFI_RANGE_HOME_PROFILE, EFI_KEYS_HOME_PROFILE, EFI_SERVICES_HOME_PROFILE, EFI_PROFILE, EFI_SCANOUT_PROFILE, EFI_DESKTOP_PROFILE, EFI_HOME_PROFILE, EFI_BATTERY_HOME_PROFILE, *EFI_CENSUS)
EFI_HASH = '56ea1c33d529b127aa71c9061469152a79536b875c64fb3156bcaa42720eb2bc'
PROFILE = re.compile(r'ram-usb-v1-intel-[a-z0-9-]{1,64}-laptop-probe-6ada85bb-auto-return')
# Wire order is fixed. No caller-controlled file names, archives or shell fragments.
LIMITS = {'manifest.json': 8192, 'loader/BOOTX64.EFI': 1048576,
          'srvros.elf': 32 << 20, 'initramfs.tar': 256 << 20,
          'limine.conf': 8192, 'loader/limine.conf': 8192}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def output(*args):
    return subprocess.check_output(args, stdin=subprocess.DEVNULL, text=True, timeout=30)


def payload_limits(manifest):
    if manifest.get('config_version') in EFI_PROFILES:
        return {**LIMITS, boot.AIR_HANDOFF: 1 << 20}
    return LIMITS


def menu(current, previous):
    require(previous == RECOVERY, 'recovery changed')
    manifest = json.loads((boot.BASE / current / 'manifest.json').read_bytes())
    traced = (current,) if manifest.get('config_version') in EFI_PROFILES else ()
    expected = boot.grub_config(ESP_UUID, current, previous,
                                handoff_releases=traced, trace_releases=traced)
    script = "#!/bin/sh\n" + boot.MARKER + "\ncat <<'SRVROS_GRUB'\n" + expected + "SRVROS_GRUB\n"
    require(boot.SNIPPET.read_text() == script, 'unexpected GRUB snippet')
    output('grub-script-check', boot.GRUB_CFG)
    cfg = boot.GRUB_CFG.read_text()
    hardware_test.check_ubuntu_default(Path('/etc/default/grub').read_text(), cfg)
    require(cfg.count(expected.strip()) == 1 and cfg.count('--id srvros-current') == 1
            and cfg.count('--id srvros-previous') == 1, 'GRUB pair mismatch')
    env = output('grub-editenv', '/boot/grub/grubenv', 'list')
    require(not re.search(r'^next_entry=.+', env, re.M), 'pending GRUB selection')
    efi = output('efibootmgr')
    require('BootOrder: 0000,0080' in efi.splitlines() and 'BootNext:' not in efi
            and re.search(r'^Boot0000\*\s+Ubuntu\b', efi, re.M), 'unexpected firmware selection')


def host():
    require(Path('/sys/class/dmi/id/product_name').read_text().strip() == 'MacBookAir7,1'
            and boot.host_uuid() == ESP_UUID, 'wrong laptop or ESP')
    state = json.loads((boot.BASE / 'state.json').read_bytes())
    current = state['current']
    require(state['owner'] == boot.MARKER and boot.RELEASE_RE.fullmatch(current)
            and current != RECOVERY and state['previous'] == RECOVERY, 'wrong installed pair')
    require(boot.digest(boot.BASE / RECOVERY / 'manifest.json') == RECOVERY_HASH,
            'recovery manifest changed')
    boot.verify(boot.BASE / RECOVERY, RECOVERY)
    verify_trial(boot.BASE / current, current)
    menu(current, RECOVERY)
    return current


def verify_trial(folder, release):
    manifest = json.loads((folder / 'manifest.json').read_bytes())
    fields = {'config_version', 'git_dirty', 'git_head', 'release', 'sha256'}
    observer = manifest.get('config_version') in EFI_PROFILES
    if observer:
        if manifest['config_version'] == EFI_DESKTOP_PROFILE:
            fields.add('desktop_present_version')
            require(manifest.get('desktop_present_version') == 3, 'wrong Air7,1 desktop version')
        if manifest['config_version'] in (EFI_SCANOUT_PROFILE, EFI_DESKTOP_PROFILE):
            fields.update(('native_scanout_version', 'progress_updates'))
            require(manifest.get('native_scanout_version') == 3 and manifest.get('progress_updates') == 64,
                    'wrong Air7,1 presentation profile')
        if manifest['config_version'] in EFI_CENSUS:
            fields.add('wake_census_version')
            require(manifest.get('wake_census_version') == EFI_CENSUS[manifest['config_version']],
                    'wrong diagnostic census version')
        fields.update(('efi_trace_version', 'efi_config_handoff'))
        require(manifest.get('efi_trace_version') == manifest.get('efi_config_handoff') == 1
                and manifest['sha256'].get(boot.AIR_HANDOFF) == EFI_HASH,
                'only the pinned Air7,1 EFI helper is permitted')
    if observer or manifest.get('config_version') == 'ram-usb-v1-intel-engine-prepare-laptop-probe-6ada85bb-auto-return':
        fields.add('source_bound')
        require(manifest.get('source_bound') is True and
                re.fullmatch('[0-9a-f]{40}', manifest.get('git_head', '')), 'missing diagnostic source binding')
    require(set(manifest) == fields
            and manifest['release'] == release
            and (manifest['config_version'] in (EFI_HOME_PROFILE, EFI_BATTERY_HOME_PROFILE, EFI_SERVICES_HOME_PROFILE, EFI_KEYS_HOME_PROFILE, EFI_RANGE_HOME_PROFILE, EFI_ATTACH_PROFILE, EFI_PREPARE_PROFILE, EFI_RECEIVE_PROFILE, EFI_SUSTAIN_PROFILE, EFI_DISCOVER_PROFILE, EFI_HOLD_PROFILE, EFI_PROBE_PROFILE, EFI_ASSOC_PROFILE, EFI_WPA_PROFILE, EFI_DHCP_PROFILE, EFI_HTTP_PROFILE, EFI_WORKER_PROFILE, EFI_ENDURANCE_PROFILE, EFI_SAVED_PROFILE, EFI_SAVEDCHECK_PROFILE, EFI_DAILY_PROFILE, EFI_CONNECTED_PROFILE, EFI_RECONNECT_PROFILE, EFI_WIFI_PROFILE, EFI_GATEWAY_PROFILE, CPU_PROFILE, MWAIT_PROFILE, AP_ALLIDLE_PROFILE, AP_CYCLES_PROFILE, AP_SINGLE_PROFILE, AP_TIMER_PROFILE, AP_OWNER_PROFILE, AP_C3_PROFILE, AP_PACKAGE_PROFILE, AP_PLATFORM_PROFILE, POWER_PROFILE, SAMPLE_PROFILE, SMBUS_PROFILE, AC_PROFILE, MONITOR_PROFILE, HOME_AC_PROFILE) or PROFILE.fullmatch(manifest['config_version']))
            and set(manifest['sha256']) == set(payload_limits(manifest)) - {'manifest.json'}
            and manifest['sha256']['loader/BOOTX64.EFI'] == LOADER_HASH,
            'only pinned-loader diagnostics and standard Home for this workspace are allowed')
    boot.verify(folder, release)


def receive(stream, stage, release, seal):
    require(boot.RELEASE_RE.fullmatch(release) and release != RECOVERY
            and re.fullmatch('[0-9a-f]{64}', seal), 'invalid release or seal')
    dest = stage / release
    (dest / 'loader').mkdir(parents=True)
    def receive_file(name, limit):
        size, = struct.unpack('!I', stream.read(4))
        require(0 < size <= limit, 'invalid size for ' + name)
        with (dest / name).open('xb') as f:
            while size:
                data = stream.read(min(size, 1 << 20))
                require(data, 'truncated upload')
                f.write(data)
                size -= len(data)
    receive_file('manifest.json', LIMITS['manifest.json'])
    path = dest / 'manifest.json'
    require(boot.digest(path) == seal, 'manifest seal mismatch')
    manifest = json.loads(path.read_bytes())
    require(isinstance(manifest, dict), 'invalid manifest')
    for name, limit in payload_limits(manifest).items():
        if name != 'manifest.json':
            receive_file(name, limit)
    require(not stream.read(1), 'trailing upload data')
    verify_trial(dest, release)


def device():
    inventory = json.loads(output('lsblk', '--json', '--tree', '-o',
                                  'PATH,TYPE,TRAN,UUID,FSTYPE,MOUNTPOINTS'))
    dev = Path(select_partition(inventory, VOLUME))
    require(dev == USB.resolve(strict=True) == SERIAL.resolve(strict=True)
            and dev.is_block_device() and re.fullmatch('/dev/sd[a-z]+[0-9]+', str(dev)),
            'unexpected USB device')
    return dev


def inspect():
    # Run all filesystem parsers in a separate transient, read-only device sandbox.
    dev = device()
    args = ['systemd-run', '--quiet', '--wait', '--pipe', '--collect',
            '-p', 'DynamicUser=yes', '-p', 'SupplementaryGroups=disk',
            '-p', 'DevicePolicy=closed', '-p', f'DeviceAllow={dev} r',
            '-p', 'PrivateNetwork=yes', '-p', 'ProtectHome=yes',
            '-p', 'NoNewPrivileges=yes', '-p', 'CapabilityBoundingSet=',
            '-p', 'RuntimeMaxSec=90', '-p', 'MemoryMax=384M',
            '/usr/bin/python3', '-ISB', str(Path(__file__).resolve()), 'offline']
    run = subprocess.run(args, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, text=True, timeout=110)
    print(run.stdout, flush=True)
    require(run.returncode == 0 and device() == dev, 'USB inspection failed: ' + run.stdout[-900:])
    return run.stdout[-2048:]


def offline():
    require(os.geteuid() != 0, 'filesystem checker must be unprivileged')
    dev = device()
    subprocess.run(['/usr/sbin/fsck.exfat', '-n', str(dev)], check=True)
    for extra in ([], ['--require-writable']):
        require(device() == dev, 'USB changed')
        subprocess.run(['/usr/bin/python3', '-ISB', str(Path(__file__).resolve()), 'allocation',
                        *extra], check=True)


def handle(stream):
    line = stream.readline(192)
    require(line.endswith(b'\n'), 'invalid header')
    fields = line[:-1].decode('ascii').split(' ')
    if fields == ['cancel']:
        require(not stream.read(1), 'unexpected data')
        once.cancel()
        return dict(selection='none', checks='')
    if len(fields) == 3 and fields[0] == 'arm-usb':
        line = stream.readline(once.BASELINE_BYTES)
        require(line.endswith(b'\n') and not stream.read(1), 'invalid USB baseline')
        names = once.validate_sessions(line[:-1].decode('ascii').split(' '))
        _, release, seal = fields
        require(boot.RELEASE_RE.fullmatch(release) and re.fullmatch('[0-9a-f]{64}', seal),
                'invalid one-time target')
        require(host() == release and boot.digest(boot.BASE / release / 'manifest.json') == seal,
                'stale one-time target')
        require(once.state(release) == 'none', 'clear the previous selection first')
        env = output('grub-editenv', '/boot/grub/grubenv', 'list')
        require(not re.search(r'^(recordfail|initrdfail|prev_entry|env_block|boot_once)=.+', env, re.M),
                'Ubuntu recovery or alternative environment active')
        # No installation, default change or reboot is part of this request.
        once.arm(release, boot.GRUB_CFG.read_text(), names)
        return dict(current=release, selection='armed', checks='')
    if fields in (['status'], ['check']):
        require(not stream.read(1), 'unexpected data')
        current = host()
        return dict(current=current, selection=once.state(current), usb_return_guard=True,
                    checks=inspect() if fields == ['check'] else '')
    require(len(fields) == 4 and fields[0] in ('verify', 'install'), 'unknown operation')
    action, old, release, seal = fields
    require(boot.RELEASE_RE.fullmatch(old) and old != release, 'invalid prior release')
    with tempfile.TemporaryDirectory(prefix='air71-') as tmp:
        stage = Path(tmp)
        receive(stream, stage, release, seal)
        require(host() == old, 'installed release changed')
        checks = inspect()
        if action == 'install':
            require(host() == old, 'installed release changed during inspection')
            require(once.state(old) == 'none', 'clear the one-time selection before installing')
            boot.STAGE = stage
            # The installed verifier reads only the private, sealed snapshot.
            with contextlib.redirect_stdout(io.StringIO()):
                boot.install(release, keep_previous=True, validate_menu=menu)
            require(host() == release, 'installed image mismatch')
            require(boot.digest(boot.BASE / release / 'manifest.json') == seal, 'installed seal mismatch')
        return dict(current=release if action == 'install' else old, checks=checks)


def serve(sock):
    _, uid, _ = struct.unpack('3i', sock.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
    require(uid == pwd.getpwnam('paul').pw_uid == 1000, 'wrong peer')
    sock.settimeout(45)
    try:
        with sock.makefile('rb') as stream:
            result = handle(stream)
        reply = dict(ok=True, **result)
    except Exception as exc:
        print('Air7,1 request refused:', repr(exc), flush=True)
        reply = dict(ok=False, error=str(exc)[:1300])
    sock.sendall(json.dumps(reply).encode() + b'\n')


if __name__ == '__main__':
    if sys.argv[1:] == ['remove-selection']:
        require(os.geteuid() == 0, 'root cleanup only')
        once.cancel()
    elif sys.argv[1:] == ['offline']:
        offline()
    elif sys.argv[1:] in (['allocation'], ['allocation', '--require-writable']):
        import check_exfat_allocation
        sys.argv[1:] = ['--mountpoint', '/work', '--uuid', VOLUME] + sys.argv[2:]
        sys.exit(check_exfat_allocation.main())
    else:
        require(len(sys.argv) == 1 and os.geteuid() == 0, 'expected system service')
        with socket.socket(fileno=0) as connection:
            serve(connection)
