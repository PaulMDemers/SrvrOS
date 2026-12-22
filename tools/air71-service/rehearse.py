"""Exercise the local EFI shim and GRUB against scratch disks only, including menu execution."""
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import air71_once as once

efi = Path('/boot/efi/EFI/ubuntu')
base = Path('build/review/air71-return').resolve()
base.mkdir(parents=True, exist_ok=True)
cfg = (base.parent/'air71-grub-before.cfg').read_text()
header = cfg.split('### BEGIN /etc/grub.d/00_header ###')[1].split('if [ x"${feature_menuentry_id}"')[0]
release = '7b5f56d258888e8a'
assert 'save_env next_entry' in header and once.HOOK in cfg


def cmd(*args):
    sp.run(args, check=True)


def workspace(names):
    import binascii, struct, uuid
    from exfat_test_image import ExfatFixture, check_clean_image
    from mk_usb_image import gpt_header, gpt_entry
    path = Path('volume.img')
    with path.open('wb') as f:
        f.truncate(128*1024*1024)
    cmd('/usr/sbin/mkfs.exfat', '-c', '128K', path)
    cmd('/usr/sbin/tune.exfat', '-I', '0x6ada85bb', path)
    x = ExfatFixture(path.read_bytes())
    def directory(children):
        # Allocate clusters via the fixture and convert each directory to a checked directory entry.
        x.add_directory_files('srvros-work', {'.workspace':b'SRVROS-WORKSPACE-V1 6ada85bb\n',
                                              'Logs':bytes(x.cluster), **dict.fromkeys(children, bytes(x.cluster))})
        body = x.read('srvros-work')
        entries = dict(x.entries(body))
        first = lambda name: struct.unpack_from('<I', entries[name], 52)[0]
        def entry(name):
            return x.checked_entry(name, first(name), b'', 0x10, x.cluster, contiguous=False)
        root = x.data.index(body)
        logs = x.offset(first('Logs'))
        for off, data in ((root, entries['.workspace'] + entry('Logs')),
                          (logs, b''.join(entry(name) for name in children))):
            x.data[off:off+x.cluster] = data.ljust(x.cluster, b'\0')
    directory(names)
    path.write_bytes(x.data)
    check_clean_image(path)
    last = 2048 + len(x.data)//512 - 1
    backup = last + 33
    entries = bytearray(128*128)
    entries[128:256] = gpt_entry(uuid.UUID("ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"),
                                 uuid.uuid4(), 2048, last, 'Workspace')
    crc, guid = binascii.crc32(entries) & 0xffffffff, uuid.uuid4()
    mbr = bytearray(512)
    mbr[450] = 0xee
    mbr[510:] = b'\x55\xaa'
    struct.pack_into('<II',mbr,454,1,backup)
    with Path('usb.img').open('wb') as stream:
        stream.write(mbr)
        stream.write(gpt_header(1, backup, 34, last, 2, 128, crc, guid))
        stream.write(entries)
        stream.seek(2048*512)
        stream.write(x.data)
        stream.write(entries)
        stream.write(gpt_header(backup, 1, 34, last, backup-32, 128, crc, guid))


def boot(bs, name, expected, readonly=False, usb=True):
    shutil.copy('/usr/share/OVMF/OVMF_VARS_4M.fd', 'vars.fd')
    log = base/f'{bs}-{name}.log'
    with log.open('wb') as out:
        sp.run(['qemu-system-x86_64','-machine','q35,accel=kvm:tcg','-m','384M',
                '-display','none','-serial','stdio','-monitor','none','-net','none','-no-reboot',
                '-drive','if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd',
                '-drive','if=pflash,format=raw,file=vars.fd',
                '-drive','file=esp.img,format=raw,if=virtio,snapshot=on',
                '-drive','file=disk.img,format=raw,id=os,if=none'+(',readonly=on' if readonly else ''),
                *(['-device','qemu-xhci,id=usb','-drive','file=usb.img,format=raw,if=none,id=u',
                   '-device','usb-storage,drive=u,bus=usb.0'] if usb else []),
                '-device','nvme,id=n,serial=fixture',
                '-device',f'nvme-ns,drive=os,bus=n,logical_block_size={bs},physical_block_size=4096'],
               stdout=out, stderr=sp.STDOUT, timeout=85, check=True)
    raw = sp.check_output(['debugfs','-R','cat /boot/grub/'+once.NAME,'disk.img'], stderr=sp.DEVNULL)
    print(bs, name, [x for x in raw.splitlines() if x.startswith(b'srvros_')], flush=True)
    assert 'AIR71_EXECUTED='+expected in log.read_text(errors='replace'), log
    return raw


with tempfile.TemporaryDirectory(dir=base) as td:
    os.chdir(td)
    cmd('truncate','-s','80M','esp.img')
    cmd('mkfs.vfat','-F','32','esp.img')
    cmd('mmd','-i','esp.img','::EFI','::EFI/BOOT','::EFI/ubuntu')
    cmd('mcopy','-i','esp.img',efi/'shimx64.efi','::EFI/BOOT/BOOTX64.EFI')
    cmd('mcopy','-i','esp.img',efi/'grubx64.efi','::EFI/BOOT/grubx64.efi')
    Path('grub.cfg').write_text('serial --speed=115200\nterminal_output serial\nsearch --file --set=root /air71fixture\nset prefix=($root)/boot/grub\nconfigfile $prefix/grub.cfg\n')
    for dest in ('ubuntu','BOOT'):
        cmd('mcopy','-i','esp.img','grub.cfg',f'::EFI/{dest}/grub.cfg')
    once.GRUB = g = Path('fixture/boot/grub')
    g.mkdir(parents=True)
    Path('fixture/air71fixture').touch()
    cmd('grub-editenv',g/'grubenv','create')
    def entry(title, ident, outcome):
        return f"menuentry '{title}' --id {ident} {{\n echo AIR71_EXECUTED={outcome}\n halt\n}}\n"
    menu = (header + entry('Ubuntu','ubuntu','ubuntu') + once.HOOK + '\nset timeout_style=menu\nset timeout=1\n'
            + entry('SrvrOS (current, RAM filesystem) - '+release,'srvros-current','current')
            + entry('SrvrOS (previous, RAM filesystem) - b01bbc5db9b59bd4','srvros-previous','previous'))
    (g/'grub.cfg').write_text(menu)
    (g/'x86_64-efi').mkdir()
    shutil.copy('/boot/grub/x86_64-efi/exfat.mod', g/'x86_64-efi')
    names = [f'session-{i:016x}-00' for i in range(once.MAX_SESSIONS)]
    once.arm(release, menu, names)
    workspace(names)
    for bs in (4096, 512):
        cmd('mkfs.ext4','-q','-F','-b','4096','-d','fixture','disk.img','64M')
        assert b'=used-' in boot(bs, 'first', 'current')
        assert b'=used-' in boot(bs, 'second', 'ubuntu')
    cmd('mkfs.ext4','-q','-F','-b','4096','-d','fixture','disk.img','64M')
    # Deliberately leave the ticket armed, as if the first GRUB write never persisted.
    workspace(names + ['session-000000000000fffe-00'])
    assert b'=used-' in boot(4096, 'replayed-ticket', 'ubuntu')
    workspace(names[1:] + ['session-000000000000fffe-00'])
    cmd('mkfs.ext4','-q','-F','-b','4096','-d','fixture','disk.img','64M')
    assert b'=used-' in boot(4096, 'replaced-session', 'ubuntu')
    cmd('mkfs.ext4','-q','-F','-b','4096','-d','fixture','disk.img','64M')
    assert b'=used-' in boot(4096, 'missing-workspace', 'ubuntu', usb=False)
    cmd('mkfs.ext4','-q','-F','-b','4096','-d','fixture','disk.img','64M')
    assert b'=armed-' in boot(4096, 'write-failure', 'ubuntu', True, usb=False)
    once.cancel()
    cmd('mkfs.ext4','-q','-F','-b','4096','-d','fixture','disk.img','64M')
    boot(4096, 'cancel', 'ubuntu')
