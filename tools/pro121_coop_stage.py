"""Assemble the Pro coalescing build locally without changing latest or boot state."""
import json
import shutil
import sys
import subprocess
import tempfile
from pathlib import Path

import hardware_boot as boot
from pro121_coop import COALESCE_END

VERSION = 'ram-usb-v1-pro121-auto-desktop-8adf57e0'
# Match the kernel of dispatch release 68c73db79a93b2ed exactly.
KERNEL = 'c46ba585ceebf8d2bf0ed680ea86d6ed4bc031fefb4be57244054382ed8fb87a'


def stage(pass_kernel=None,wide=False,launch=False):
    def git(*args):
        return subprocess.check_output(['git', *args], cwd=boot.ROOT, text=True).strip()

    head = git('rev-parse', 'HEAD')
    if git('status', '--porcelain'):
        raise ValueError('dirty diagnostic source')
    sources = {'loader/BOOTX64.EFI': 'limine-binary/BOOTX64.EFI',
               'srvros.elf': 'pro121-scan/srvros.elf',
               'initramfs.tar': 'pro121-coop/initramfs.tar'}
    if pass_kernel:
        folder = 'pro121-launch' if launch else 'pro121-wide' if wide else 'pro121-pass'
        sources.update({name:folder+'/'+name for name in ('srvros.elf','initramfs.tar')})
    boot.STAGE.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=boot.STAGE) as tmp:
        target = Path(tmp)/'image'
        (target/'loader').mkdir(parents=True)
        for name, src in sources.items():
            shutil.copyfile(boot.ROOT/'build'/src, target/name)
        hashes = {name:boot.digest(target/name) for name in sources}
        marker = b'pro121-wide-end:' if wide else COALESCE_END.encode()
        if hashes['srvros.elf'] != (pass_kernel or KERNEL) or marker not in (target/'initramfs.tar').read_bytes():
            raise ValueError('wrong scan kernel or desktop')
        if pass_kernel:
            from pro121_pass import DESKTOP
            # The compiler may inline each short log tag into several stores.
            symbols = subprocess.check_output(['nm','--defined-only',target/'srvros.elf'],text=True)
            hooks = {row.split()[-1] for row in symbols.splitlines() if ' T ' in row}
            required = {'pro121_pass_command','pro121_pass_write','pro121_pass_done','pro121_pass_report'}
            if launch:
                required.add('pro121_launch_try')
            desktop = (target/'initramfs.tar').read_bytes()
            from pro121_launch import SHARED
            if launch != (b'pro121-launch-desktop:' in desktop) or (launch and SHARED.encode() not in desktop):
                raise ValueError('launch scheduling profile mismatch')
            if launch and (b'pro121-drag-total:' not in desktop or b'pro121-coverage:' not in (target/'srvros.elf').read_bytes()):
                raise ValueError('missing full-session guard')
            if launch and (b'pro121-turn-end:' not in desktop or b'pro121-rect-end:' not in (target/'srvros.elf').read_bytes()):
                raise ValueError('missing turn attribution')
            if launch and b'pro121-launch-three:' not in (target/'srvros.elf').read_bytes():
                raise ValueError('missing kernel launch tiers')
            if launch and b'pro121-shared-wait:' not in (target/'srvros.elf').read_bytes():
                raise ValueError('missing shared wait accounting')
            tag = b'pro121-wide-manual:' if wide else DESKTOP.encode()
            if (tag not in desktop or
                    not required.issubset(hooks)):
                raise ValueError('wrong pass kernel or desktop')
        release = boot.release_id(hashes, VERSION)
        for name in ('limine.conf', 'loader/limine.conf'):
            (target/name).write_text(boot.limine_config(release, VERSION))
            hashes[name] = boot.digest(target/name)
        manifest = dict(release=release, sha256=hashes, config_version=VERSION,
                        git_head=head, git_dirty=False)
        (target/'manifest.json').write_text(json.dumps(manifest, indent=2))
        boot.verify(target, release)
        dest = boot.STAGE/release
        if not dest.exists():
            target.rename(dest)
        if boot.verify(dest, release)['sha256'] != hashes:
            raise ValueError('existing release mismatch')
        return release


if __name__ == '__main__':
    if len(sys.argv)==1:
        print(stage())
    elif len(sys.argv)==3 and sys.argv[1] in ('--pass','--wide','--launch') and len(sys.argv[2])==64:
        print(stage(sys.argv[2],sys.argv[1]!='--pass',sys.argv[1]=='--launch'))
    else:
        raise SystemExit('expected no arguments or (--pass|--wide|--launch) KERNEL_SHA256')
