"""An attended USB entry in Ubuntu's existing 41_custom include.

Run as the desktop user. Only fixed, system-owned commands need sudo.
Never write a default, regenerate grub.cfg, or replace an existing include.
"""
import hashlib
import os
from pathlib import Path
import re
import subprocess

from ubuntu_grub import check_ubuntu_default

GRUB = Path('/boot/grub')
CFG = GRUB/'grub.cfg'
ENV = GRUB/'grubenv'
CUSTOM = GRUB/'custom.cfg'


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def entry_id(config):
    digest = config['base']
    require(re.fullmatch('[a-f0-9]{40}|[a-f0-9]{64}', digest), 'Invalid image digest')
    return 'srvros-usb-' + digest[:16]


def menu(config):
    uuid = config['esp_uuid']
    require(re.fullmatch('[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}', uuid), 'Invalid USB FAT UUID')
    return f"""# Managed by SrvrOS selfhost_pair_trial.py for {config['base']}
menuentry 'SrvrOS USB trial' --id {entry_id(config)} {{
    insmod part_gpt
    insmod fat
    insmod chain
    set srvr_saved_root=$root
    unset srvr_usb
    echo 'SrvrOS USB trial - looking for {uuid}'
    if search --no-floppy --fs-uuid --set=srvr_usb {uuid} ; then
        echo "SrvrOS USB found on $srvr_usb"
        set root=$srvr_usb
        if [ -f ($srvr_usb)/boot/srvros.elf -a -f ($srvr_usb)/boot/initramfs.tar -a -f ($srvr_usb)/boot/limine/limine.conf ] ; then
            if chainloader /EFI/BOOT/BOOTX64.EFI ; then
                echo 'SrvrOS USB - starting Limine'
                boot
                echo 'USB loader returned to GRUB'
            else
                echo 'USB EFI loader failed to load'
            fi
        else
            echo 'Incomplete SrvrOS USB boot files'
        fi
    else
        echo 'USB not visible to GRUB - try the boot stick directly on the Mac'
    fi
    set root=$srvr_saved_root
    set default=0
    echo 'Photograph this message and return to Ubuntu'
    sleep 12
}}
"""


def read_env():
    require(ENV.is_file() and not ENV.is_symlink() and ENV.stat().st_size == 1024,
            'Expected a standard GRUB environment block')
    text = subprocess.check_output(['grub-editenv', ENV, 'list'], text=True,
                                   stderr=subprocess.PIPE)
    return dict(line.split('=', 1) for line in text.splitlines() if line)


def owned(config):
    if not os.path.lexists(CUSTOM):
        return False
    require(not CUSTOM.is_symlink() and CUSTOM.is_file() and CUSTOM.stat().st_uid == 0
            and not CUSTOM.stat().st_mode & 0o022 and CUSTOM.read_bytes() == menu(config).encode(),
            'Existing /boot/grub/custom.cfg is not this trial. Leaving it alone.')
    return True


def validate(config, defaults, generated, env):
    check_ubuntu_default(defaults, generated)
    require(not env.get('next_entry') and not env.get('prev_saved_entry'),
            'Another GRUB selection is pending. Check grubenv first.')
    include = re.search(r'^\s*source\s+\$\{config_directory\}/custom\.cfg\s*$', generated, re.M)
    require(include and include.start() > generated.index('menuentry '),
            'Expected the Ubuntu 41_custom include after the Ubuntu entry')
    steps = [re.search(pattern, generated, re.M) for pattern in (
        r'^\s*set default="\$\{next_entry\}"\s*$', r'^\s*set next_entry=\s*$',
        r'^\s*save_env next_entry\s*$', r'^\s*set default="0"\s*$')]
    require(all(steps) and all(a.start() < b.start() for a, b in zip(steps, steps[1:])),
            'Missing GRUB one-shot support')
    require(entry_id(config) not in generated, 'Conflicting GRUB USB entry')
    for role in ('current', 'previous'):
        release = config['recovery'][role]
        require(f'--id srvros-{role} ' in generated and
                f'chainloader /EFI/srvros/{release}/loader/BOOTX64.EFI' in generated,
                f'Check the installed {role} recovery entry')


def check(config):
    require(subprocess.check_output(['findmnt', '-n', '-o', 'FSTYPE', '-T', ENV],
                                    text=True).strip() == 'ext4',
            'Expected the Air Ubuntu ext4 GRUB volume')
    defaults = Path('/etc/default/grub').read_text()
    for extra in sorted(Path('/etc/default/grub.d').glob('*.cfg')):
        defaults += '\n' + extra.read_text()
    installed = owned(config)
    env = read_env()
    generated = subprocess.check_output(['sudo', 'cat', CFG], text=True)
    validate(config, defaults, generated, env)
    for text in (generated, menu(config)):
        subprocess.run(['grub-script-check'], text=True, input=text, check=True)
    print('PASS  Ubuntu default, recovery entries, GRUB syntax and one-shot support')
    return dict(usb_id=entry_id(config), included=installed,
                grub_cfg=hashlib.sha256(generated.encode()).hexdigest(),
                next_entry=env.get('next_entry', ''))


def sudo(*args, **kwargs):
    subprocess.run(['sudo', *args], check=True, **kwargs)


def install(config):
    # Hard link a complete, checked file. ln -T cannot replace an existing path.
    stage = subprocess.check_output(['sudo', 'mktemp', str(GRUB/'.srvros-usb.XXXXXXXX')],
                                    text=True).strip()
    require(re.fullmatch(r'/boot/grub/\.srvros-usb\.[a-zA-Z0-9]{8}', stage),
            'Unexpected temporary GRUB path')
    try:
        sudo('tee', stage, input=menu(config).encode(), stdout=subprocess.DEVNULL)
        sudo('chmod', '0644', stage)
        sudo('grub-script-check', stage)
        sudo('ln', '-T', stage, CUSTOM)
    finally:
        sudo('unlink', stage)


def cleanup(config):
    if not owned(config):
        require(read_env().get('next_entry') != entry_id(config),
                'Trial selection without its include. Inspect grubenv manually.')
        return
    if read_env().get('next_entry') == entry_id(config):
        sudo('grub-editenv', ENV, 'unset', 'next_entry')
        require(read_env().get('next_entry') != entry_id(config), 'Could not cancel USB selection')
    require(owned(config), 'Trial include changed')
    sudo('unlink', CUSTOM)
    print('Removed the SrvrOS USB trial entry. Ubuntu remains the default.')


def reboot(config, before, ready):
    require(check(config) == before, 'GRUB changed after preflight')
    try:
        if not before['included']:
            install(config)
        require(owned(config) and not read_env().get('next_entry'), 'GRUB selection changed')
        sudo('grub-reboot', entry_id(config))
        require(read_env().get('next_entry') == entry_id(config), 'GRUB one-shot readback failed')
        ready()
        print('GRUB will start SrvrOS USB trial once. Leave Option released.', flush=True)
        subprocess.run(['systemctl', 'reboot'], check=True)
    except (Exception, KeyboardInterrupt):
        cleanup(config)
        raise
