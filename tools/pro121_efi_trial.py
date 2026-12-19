"""Offline configuration for the native observation image. No installation or arming."""
import hardware_boot
import hardware_test


def configuration(uuid, release, recovery):
    if release == recovery or not recovery:
        raise ValueError('a separate standard recovery release is required')
    menu = hardware_boot.grub_config(uuid, release, recovery)
    if not int(release, 16) or not int(recovery, 16):
        raise ValueError('zero release')
    directory = f'/EFI/srvros/{release}'
    loader = f'chainloader {directory}/loader/BOOTX64.EFI'
    if menu.count(loader) != 1:
        raise ValueError('unexpected loader layout')
    menu = menu.replace(loader, f'chainloader {directory}/loader/PROBOOT.EFI')
    limine = f"""timeout: 0
/Pro EFI observation
    protocol: limine
    path: boot():{directory}/srvros.elf
    cmdline: srvros.storage=ram srvros.pro121-efi=observe srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release={release}
"""
    return menu, limine


def verify_return(defaults, config, menu):
    """Additional precondition for the existing pro121_cycle one-shot helper."""
    hardware_test.check_ubuntu_default(defaults, config)
    if config.count(menu) != 1 or config.count('--id srvros-current ') != 1:
        raise ValueError('expected one installed Pro observation menu')
