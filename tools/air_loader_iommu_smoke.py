#!/usr/bin/env python3
"""Boot pinned Limine with Q35 VT-d active and test both handoff policies."""

import argparse
import json
import re
import shutil
import socket
import subprocess
import tempfile
from pathlib import Path

from hardware_boot_smoke import make_disk, wait_for as wait_for_output
from test_intel_peer_dma_q35 import DENIED, MARKER, PAGE, VTD, Qtest, connect, wait_for
from uefi_usb_smoke import default_ovmf_path


RELEASE = '0000000000000001'
EDU_SLOT = 0x14
ENABLE = 1 << 31
SET_ROOT = 1 << 30


def fixture_disk(directory, binaries, loader, mode):
    payload = directory / 'payload'
    (payload / 'loader').mkdir(parents=True)
    shutil.copyfile(loader, payload / 'loader/BOOTX64.EFI')
    shutil.copyfile(binaries / f'{mode}.elf', payload / 'srvros.elf')
    (payload / 'limine.conf').write_text(
        f'timeout: 0\n/VT-d handoff fixture\n    protocol: limine\n'
        f'    path: boot():/EFI/srvros/{RELEASE}/srvros.elf\n')
    shutil.copyfile(payload / 'limine.conf', payload / 'loader/limine.conf')
    files = ('loader/BOOTX64.EFI', 'loader/limine.conf', 'limine.conf', 'srvros.elf')
    (payload / 'manifest.json').write_text(json.dumps({'sha256': dict.fromkeys(files)}))
    disk = directory / 'esp.img'
    make_disk(disk, binaries / 'preloader.efi', payload, RELEASE)
    return disk


def enable_root(qtest, root):
    assert not qtest.command('readl', VTD + 0x1c) & ENABLE
    assert qtest.command('readq', VTD + 0x10) & (1 << 6), 'Q35 lacks pass-through context support'
    # Keep the EFI SATA boot path available. Block the test endpoint by
    # leaving its context absent. The EFI fixture allocated and zeroed both
    # table pages as NVS before giving QTest their physical address.
    context = root + PAGE
    qtest.command('writeq', root, context | 1)
    for devfn in range(256):
        if devfn != EDU_SLOT * 8:
            qtest.command('writeq', context + 16 * devfn, 9)  # Present, TT pass-through.
            qtest.command('writeq', context + 16 * devfn + 8, 2)  # 48-bit address width.
    qtest.command('writeq', VTD + 0x20, root)
    qtest.command('writel', VTD + 0x18, SET_ROOT)
    assert qtest.command('readl', VTD + 0x1c) & SET_ROOT
    qtest.command('writel', VTD + 0x18, ENABLE)
    assert qtest.command('readl', VTD + 0x1c) & ENABLE


def check_dma(qtest, edu, data, blocked):
    qtest.command('writeq', data, MARKER)
    qtest.dma(edu, data)
    qtest.command('writeq', data, DENIED)
    qtest.dma(edu, data, write=True)
    assert qtest.command('readq', data) == (DENIED if blocked else MARKER)


def boot(directory, args, mode):
    directory.mkdir()
    disk = fixture_disk(directory, args.binaries, args.loader, mode)
    debug, trace, channel = (directory / name for name in ('debug', 'trace', 'qtest.sock'))
    events = directory / 'events'
    events.write_text('vtd_reg_write_gcmd\nvtd_reg_dmar_root\n')
    command = [args.qemu, '-machine', 'q35', '-m', '512',
               '-drive', f'if=pflash,format=raw,readonly=on,file={args.ovmf}',
               '-display', 'none', '-serial', f'file:{directory / "serial"}', '-monitor', 'none', '-nic', 'none', '-no-reboot',
               '-device', 'intel-iommu,intremap=off,pt=on', '-device', f'edu,addr={EDU_SLOT:#x}',
               '-drive', f'format=raw,file={disk}',
               '-debugcon', f'file:{debug}', '-qtest', f'unix:{channel},server=on,wait=off', '-qtest-log', '/dev/null',
               '-trace', f'events={events},file={trace}']
    keep = mode == 'keep'
    with (directory / 'qemu.log').open('w') as log, socket.socket(socket.AF_UNIX) as sock:
        with subprocess.Popen(command, stdout=log, stderr=log) as process:
            try:
                output = wait_for_output(debug, lambda s: 'srvr-iommu-efi root=' in s and s.endswith('\n'), process, 35)
                match = re.search(r'^srvr-iommu-efi root=([0-9a-f]+)$', output, re.MULTILINE)
                assert match, output
                root = int(match[1], 16)
                assert root % PAGE == 0 and 0x100000 <= root <= 0x10000000 - 3 * PAGE
                wait_for(lambda: connect(sock, channel), 'QTest could not connect')
                sock.settimeout(5)
                data = root + 2 * PAGE
                with sock.makefile('rwb', buffering=0) as stream:
                    qtest = Qtest(stream)
                    edu = qtest.edu(EDU_SLOT)
                    enable_root(qtest, root)
                    check_dma(qtest, edu, data, True)
                    qtest.command('writeb', data + 8, 1)
                    wait_for_output(debug, lambda s: 'srvr-iommu-kernel ' in s and s.endswith('\n'), process, 35)
                    assert f'srvr-iommu-kernel keep={int(keep)}\n' in debug.read_text()
                    assert bool(qtest.command('readl', VTD + 0x1c) & ENABLE) == keep
                    if keep:
                        assert qtest.command('readq', VTD + 0x20) == root
                    check_dma(qtest, edu, data, keep)
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=10)
    events = trace.read_text()
    writes = re.findall(r'vtd_reg_write_gcmd status 0x[0-9a-f]+ value 0x([0-9a-f]+)', events)
    values = [int(value, 16) for value in writes]
    assert values[:2] == [SET_ROOT, ENABLE], events
    if keep:
        assert values == [SET_ROOT, ENABLE] and events.count('vtd_reg_dmar_root') == 1, events
    else:
        assert len(values) > 2 and not values[-1] & ENABLE, events
    print(f'{mode}: same root and DMA denial survived Limine' if keep else
          'default: Limine disabled translation and DMA reached the reserved test page')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--ovmf', default=default_ovmf_path())
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('binaries', type=Path)
    parser.add_argument('loader', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='air-iommu-') as temporary:
        directory = args.output_dir or Path(temporary)
        directory.mkdir(parents=True, exist_ok=True)
        for mode in ('default', 'keep'):
            boot(directory / mode, args, mode)
    print('air-loader-iommu-smoke: PASS (Q35 transport; zero native GPU authority)')


if __name__ == '__main__':
    main()
