#!/usr/bin/env python3
"""Prepare a personalized MacBookPro8,1 trial in a new directory of regular files."""
import argparse
import os
import secrets
import shutil
from pathlib import Path
from types import SimpleNamespace

from desktop_signin_smoke import enter_account, sign_out
from exfat_test_image import ExfatFixture
from installed_disk_smoke import data_image, partitions, verified_build
from local_signin_smoke import ROOT, VM, copy_esp, prepare_stage, region_hash, save_json
from installation_image import digest, identity_config, verify_image
from mk_usb_image import build_image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--ovmf', required=True)
    parser.add_argument('--ovmf-vars', required=True)
    parser.add_argument('--accel', choices=('tcg','kvm'), default='tcg')
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    args = parser.parse_args()
    args.installation_salts = True
    args.boot_wait = 120
    build = verified_build(ROOT)
    out = args.directory.resolve()
    out.mkdir(mode=0o700, parents=False, exist_ok=False)
    fs = ExfatFixture((ROOT / 'build/srvros.exfat').read_bytes())
    fs.add_directory_files('credential-salts', {f'salt-{i}': os.urandom(16) for i in range(64)})
    fs.add_directory_files('account-trial', {'Checklist.txt': (ROOT / 'docs/multi-user-trial.txt').read_bytes()})
    source = out / 'system.exfat'
    source.write_bytes(fs.data)
    del fs
    plan, _ = prepare_stage(out / 'desktop', 'desktop', volume=source)
    ids = plan['gpt']
    guid = ids['exfat_partition_guid']
    prepare_stage(out / 'recovery', 'recovery', guid)
    provision = out / 'desktop/image.img'
    copy_esp(out / 'recovery/image.img', provision)
    password = secrets.token_hex(14).encode()
    with (out / 'owner-password.txt').open('xb') as secret:
        os.fchmod(secret.fileno(), 0o600)
        secret.write(password + b'\n')
    with VM(provision, out, 'first-owner', args, 'recovery') as vm:
        vm.extra_redactions.append(password)
        vm.send(b'run /fat/bin/local-enroll first-owner owner')
        for prompt in (b'New password: ', b'Confirm password: '):
            vm.wait(prompt)
            vm.send(password)
        vm.wait(b' exited status=0')
        vm.wait(b'\nsrv> ')
        vm.finish()
    source.write_bytes(data_image(provision, *partitions(provision)[1]))
    config = out / 'native.conf'
    config.write_bytes(identity_config(guid, auth='desktop').replace(
        b'srvros.auth=desktop', b'srvros.auth=desktop srvros.ehci-root=trial'))
    image = out / 'multiuser.img'
    build_image(SimpleNamespace(esp_size_mib=288, exfat=str(source),
        bootx64=str(ROOT / 'build/limine-binary/BOOTX64.EFI'), bootia32=None,
        kernel=str(ROOT / 'build/kernel/srvros.elf'), initramfs=str(out / 'desktop/bootstrap.tar'),
        config=str(config), output=str(image), disk_guid=ids['disk_guid'],
        esp_guid=ids['esp_partition_guid'], data_guid=guid, data_name=ids['exfat_partition_name']))
    verify_image(image, dict(plan, config=config.read_text()), (out / 'desktop/bootstrap.tar').read_bytes())
    if region_hash(image, *partitions(image)[1]) != digest(source):
        raise RuntimeError('Personalized system partition differs from the enrolled volume')
    # Exercise the first boot and a returning sign-in without changing the artifact.
    check = out / 'acceptance.img'
    shutil.copyfile(image, check)
    artifact_hash = digest(image)
    if digest(check) != artifact_hash:
        raise RuntimeError('Acceptance disk differs from the hardware candidate')
    for label in ('acceptance', 'returning-owner'):
        with VM(check, out, label, args, 'desktop') as vm:
            vm.extra_redactions.append(password)
            enter_account(vm, 'owner', 1000, password=password)
            sign_out(vm)
            vm.finish()
    save_json(out / 'receipt.json', {'build': build, 'sha256': artifact_hash, 'image': image.name,
        'root_guid': guid, 'hardware': 'MacBookPro8,1',
        'qemu': 'first-owner enrollment and two graphical sign-in and sign-out boots'})
    print(image)


if __name__ == '__main__':
    main()
