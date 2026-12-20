"""Pass ordinary Air7,1 Home commands through the actual boot and display parsers."""
import subprocess
import sys

import hardware_boot as boot


def check(binary, mode, line, accepted):
    result = subprocess.run([binary, mode, line], timeout=10)
    assert result.returncode == (0 if accepted else 1), (binary, line, result.returncode)


home, trial, parser = sys.argv[1:4]
release = sys.argv[4] if len(sys.argv) == 5 else '0123456789abcdef'
desktop = boot.AIR_DESKTOP_PACED + 'laptop-probe-6ada85bb-auto-return'
diagnostic = boot.limine_config(release, desktop).split('cmdline: ')[1].splitlines()[0]
staged = None
if len(sys.argv) == 5:
    staged = boot.verify(boot.STAGE / release, release)['config_version']
    assert staged in (boot.AIR71_HOME + f'v{v}-desktop-6ada85bb' for v in (22, 54, 55, '55-keys', '55-range'))
for version in (22, 53, 54, 55, '55-keys', '55-range'):
    profile = boot.AIR71_HOME + f'v{version}-desktop-6ada85bb'
    config = boot.limine_config(release, profile)
    if profile == staged:
        root = boot.STAGE / release
        for name in ('limine.conf', 'loader/limine.conf'):
            assert (root / name).read_text() == config
        assert boot.digest(root / boot.AIR_HANDOFF) == boot.digest(boot.ROOT / 'build/intel-gt-air71/AIRBOOT.EFI')
        kernel = (root / 'srvros.elf').read_bytes()
        assert b'air71\0' in kernel and b'gt-desktop-v3 srvros.trackpad=gestures' not in kernel
    line = config.split('cmdline: ')[1].splitlines()[0]
    assert 'srvros.desktop=session' in line and 'srvros.capture' not in line
    assert ('srvros.battery=on' in line) == (version in (54, 55, '55-keys', '55-range'))
    services = "srvros.laptop-services=brightness srvros.audio=hda srvros.sensors=cpu srvros.smc=read-only srvros.usb-network=ecm"
    keys = version in ('55-keys', '55-range')
    if keys:
        services = services.replace('read-only', 'air71-range' if version == '55-range' else 'air71-keys')
        for bad in (line.replace('srvros.battery=on', ''), line + ' srvros.smc=read-only',
                    line.replace('srvros.audio=hda', ''), line + ' srvros.smc=air71-keys',
                    line + ' srvros.smc=air71-range'):
            check(home, 'air71-scanout', bad, False)
    assert line.endswith(services) == (version == 55 or keys)
    if staged == profile:
        assert (b'air71-brightness: changes=' in kernel) == (version == 55 or keys)
    check(trial, 'air71-scanout', line, False)
    for mode, binary in [('gt-bootstrap', parser), ('air71-scanout', home)]:
        check(binary, mode, line, not keys or binary == home)
        for bad in (diagnostic, line.replace('session', 'trial'), line.replace('6ada85bb', '6ada85b'),
                    line + ' srvros.audio=hda', line + ' srvros.capture=intel-display',
                    line.replace('gestures', 'pointer'), line + ' srvros.trackpad=gestures'):
            check(binary, mode, bad, False)
print('PASS Air7,1 Home startup and panel admission, services, battery options and trial isolation')
