"""Exercise the pinned loader without an IOMMU, network or host disks."""
import argparse
import hashlib
import json
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from ssd_context import ARENA, END, PAGE, image, inspect, require
from loader_boundary import LOADER
from air_loader_iommu_smoke import Qtest, connect, default_ovmf_path, wait_for, wait_for_output

BINS = Path('build/tests/pro121-reserve')
LIMINE = Path('build/limine-binary/BOOTX64.EFI')
RELEASE = '0000000000000001'
CASES = ('reserved', 'child', 'context', 'held', 'gap', 'changed')
CHECK = 'kernel: check guest RAM\n'


def expected(mode):
    rows = ['efi: control 11 NVS + 1 loader data' if mode == 'gap' else 'efi: 12 NVS before LoadImage',
            'efi: conflicts refused=3 bytes intact before StartImage']
    if mode == 'reserved':
        rows[0] = 'efi: 12 reserved before LoadImage'
        rows += ['kernel: 12 reserved before PMM'] + [CHECK.rstrip()] * 3
        rows.append('kernel: allocation and reuse passed, 12 pages intact grants=0')
    elif mode in ('child', 'context'):
        rows[0] = 'efi: 11 reserved + 1 loader data child'
        name = 'peer leaf table' if mode == 'child' else 'SSD context'
        rows += [f'kernel: endpoints reserved, {name} reclaimable', 'kernel: refused map before PMM']
    elif mode == 'gap':
        rows.append('kernel: refused map before PMM')
    elif mode == 'changed':
        rows += ['efi: injected peer drift', 'kernel: refused bytes before PMM']
    else:
        rows += ['kernel: 12 NVS bytes intact before PMM',
                 'kernel: 245 allocations outside tables, 12 pages intact grants=0']
    return '\n'.join(rows) + '\n'


def verify_ram(cmd, log, debug, channel):
    # Only the disposable VM exposes these addresses. Read all twelve
    # synthetic pages externally, even if Limine supplied no direct mapping.
    im = image(BINS / 'peer')
    cmd += ['-qtest', f'unix:{channel},server=on,wait=off', '-qtest-log', '/dev/null']
    with socket.socket(socket.AF_UNIX) as sock, subprocess.Popen(
            cmd, stdout=log, stderr=subprocess.STDOUT) as proc:
        try:
            wait_for(lambda: connect(sock, channel), 'QTest unavailable')
            sock.settimeout(5)
            with sock.makefile('rwb', buffering=0) as stream:
                q = Qtest(stream)
                for stage in range(1, 4):
                    report = wait_for_output(debug, lambda s: s.count(CHECK) >= stage, proc, 60)
                    require(report == expected('reserved').split(CHECK)[0] + CHECK * stage,
                            'unexpected checkpoint order')
                    for addr, frame in im.frames.items():
                        want = bytes([0xa5])*PAGE if addr == END-PAGE else frame.data
                        got = q.command('read', addr, PAGE).to_bytes(PAGE, 'big')
                        require(got == want, f'page {addr:#x} changed at checkpoint {stage}')
                    q.command('writeb', ARENA-PAGE, stage)
            return proc.wait(timeout=10)
        finally:
            if proc.poll() is None:
                proc.kill()


def boot(mode, out, accel):
    debug, serial = out / (mode + '.debug'), out / (mode + '.serial')
    with tempfile.TemporaryDirectory(prefix='reserve-') as tmp:
        disk = Path(tmp) / 'esp'
        with disk.open('xb') as f:
            f.truncate(64 << 20)
        folder = '::EFI/srvros/' + RELEASE
        cfg = Path(tmp) / 'limine.conf'
        cfg.write_text(f'timeout: 0\nserial: yes\n/Reservation\n    protocol: limine\n'
                       f'    path: boot():/EFI/srvros/{RELEASE}/srvros.elf\n')
        def fat(tool, *args):
            subprocess.run([tool, '-i', disk, *args], check=True)
        fat('mformat', '::')
        fat('mmd', '::EFI', '::EFI/BOOT', '::EFI/srvros', folder, folder+'/loader')
        fat('mcopy', BINS/(mode+'.efi'), '::EFI/BOOT/BOOTX64.EFI')
        fat('mcopy', BINS/'guest.elf', folder+'/srvros.elf')
        fat('mcopy', LIMINE, folder+'/loader/BOOTX64.EFI')
        fat('mcopy', cfg, folder+'/loader/limine.conf')
        fat('mcopy', cfg, '::limine.conf')
        cmd = ['qemu-system-x86_64', '-machine', 'q35,max-ram-below-4g=1G', '-m', '1792M',
               '-accel', accel, '-cpu', 'host' if accel == 'kvm' else 'max',
               '-drive', f'if=pflash,format=raw,readonly=on,file={default_ovmf_path()}',
               '-drive', f'format=raw,file={disk}', '-nic', 'none', '-no-reboot',
               '-monitor', 'none', '-display', 'none', '-serial', f'file:{serial}',
               '-debugcon', f'file:{debug}', '-device', 'isa-debug-exit,iobase=0xf4,iosize=4']
        with (out / (mode+'.log')).open('xb') as log:
            if mode == 'reserved':
                rc = verify_ram(cmd, log, debug, Path(tmp)/'qtest')
            else:
                rc = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, timeout=90).returncode
        require(rc == 33 and debug.read_text() == expected(mode), f'{mode}: check {out}, status {rc}')
        print(mode, expected(mode).splitlines()[-1], flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--accel', choices=('tcg', 'kvm'), default='tcg')
    args = parser.parse_args()
    args.output.mkdir()
    details = inspect(image(BINS / 'peer'))
    pages = [addr for addr, _, _ in details['tables']]
    require(pages == [ARENA + i*PAGE for i in range(11)] + [END-PAGE] and
            not details['peer_buffer_access'] and not details['other_ssd_destinations'], 'layout drift')
    keep = struct.pack('<QQQQ', 0xc7b1dd30df4c8b88, 0x0a82e883a194f07b,
                       0x8ebaabe51f490179, 0x2aa86a59ffb4ab0f)
    require(keep not in (BINS/'guest.elf').read_bytes(), 'unexpected Keep IOMMU')
    files = [LIMINE, BINS/'peer', BINS/'guest.elf', *(BINS/(c+'.efi') for c in CASES)]
    def hashes():
        return {f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in files}
    before = hashes()
    require(before[LIMINE.name] == LOADER, 'wrong loader')
    for case in CASES:
        boot(case, args.output, args.accel)
    require(hashes() == before, 'binaries changed')
    (args.output/'result.json').write_text(json.dumps(dict(sha256=before, accel=args.accel,
        pages=len(pages), guest_only=True, grants=0, cases=CASES), indent=2))
