#!/usr/bin/env python3
"""Boot pinned Limine with Q35 VT-d active and test both handoff policies."""

import argparse
import json
import re
import shutil
import socket
import struct
import subprocess
import tempfile
from contextlib import nullcontext
from pathlib import Path

from hardware_boot_smoke import make_disk, wait_for as wait_for_output
from test_intel_peer_dma_q35 import (
    Controller, DENIED, DISPLAY_BARS, MARKER, ORIGINAL_ROOT, PAGE, VTD, Qtest, connect, wait_for,
)
from uefi_usb_smoke import default_ovmf_path


RELEASE = '0000000000000001'
EDU_SLOT = 0x14
ENABLE = 1 << 31
SET_ROOT = 1 << 30
INTERRUPT_REMAP = 1 << 25
SET_INTERRUPT_ROOT = 1 << 24
DISABLED = 0x41000000
ARENA_PAGES = 16
SCRATCH_OFFSET = 128
GRAPHICS_BACKING = (0x8c001000, 0x8d081000, 0x8d64c000)
AFTER_GRAPHICS = 0x90000000
CLONE_ROOT = 0x8e000000
INTERRUPT_ROOT = 0x8afa7000
FIRMWARE_STATUS = ENABLE | SET_ROOT | INTERRUPT_REMAP | SET_INTERRUPT_ROOT


def fixture_disk(directory, binaries, loader, preflight, mode):
    payload = directory / 'payload'
    (payload / 'loader').mkdir(parents=True)
    shutil.copyfile(loader, payload / 'loader/BOOTX64.EFI')
    shutil.copyfile(preflight, payload / 'loader/AIRPEER.EFI')
    shutil.copyfile(binaries / f'{mode}.elf', payload / 'srvros.elf')
    (payload / 'limine.conf').write_text(
        f'timeout: 0\nserial: yes\nverbose: yes\n/VT-d handoff fixture\n    protocol: limine\n'
        f'    path: boot():/EFI/srvros/{RELEASE}/srvros.elf\n')
    shutil.copyfile(payload / 'limine.conf', payload / 'loader/limine.conf')
    files = ('loader/BOOTX64.EFI', 'loader/AIRPEER.EFI', 'loader/limine.conf', 'limine.conf', 'srvros.elf')
    (payload / 'manifest.json').write_text(json.dumps({'sha256': dict.fromkeys(files)}))
    disk = directory / 'esp.img'
    make_disk(disk, binaries / 'preloader.efi', payload, RELEASE)
    return disk


def enable_root(qtest, root):
    assert not qtest.command('readl', VTD + 0x1c) & ENABLE
    # The EFI image built the actual identity tables. QTest supplies only
    # the emulated activation and independently checks the published bytes.
    qtest.command('writeq', VTD + 0x20, root)
    qtest.command('writel', VTD + 0x18, SET_ROOT)
    assert qtest.command('readl', VTD + 0x1c) & SET_ROOT
    qtest.command('writel', VTD + 0x18, ENABLE)
    assert qtest.command('readl', VTD + 0x1c) & ENABLE


def enable_interrupt_remapping(qtest):
    irta = INTERRUPT_ROOT | 7  # 256 16-byte interrupt table entries.
    qtest.command('write', INTERRUPT_ROOT, PAGE, '0x' + '00' * PAGE)
    qtest.command('writeq', VTD + 0xb8, irta)
    qtest.command('writel', VTD + 0x18, ENABLE | SET_INTERRUPT_ROOT)
    qtest.command('writel', VTD + 0x18, ENABLE | INTERRUPT_REMAP)
    assert qtest.command('readl', VTD + 0x1c) == FIRMWARE_STATUS
    return irta


def check_firmware_state(qtest, root, irta, interrupt_digest):
    assert qtest.command('readl', VTD + 0x1c) == FIRMWARE_STATUS
    assert qtest.command('readq', VTD + 0x20) == root
    assert qtest.command('readq', VTD + 0xb8) == irta
    assert table_digest(qtest, INTERRUPT_ROOT, 1) == interrupt_digest


def clear_test_faults(qtest):
    status = qtest.command('readl', VTD + 0x34)
    # The fixture's intentional denied DMA leaves primary fault records.
    # Keep the real controller's clean-fault admission intact.
    assert status & 2 and not status & ~0xff03
    cap = qtest.command('readq', VTD + 8)
    records = VTD + ((cap >> 24) & 0x3ff) * 16
    for index in range(((cap >> 40) & 0xff) + 1):
        qtest.command('writel', records + index * 16 + 12, 1 << 31)
    if status & 1:
        qtest.command('writel', VTD + 0x34, 1)
    assert qtest.command('readl', VTD + 0x34) == 0


def verify_root(qtest, root):
    receipt = root + ARENA_PAGES * PAGE
    assert qtest.command('readq', receipt) == int.from_bytes(b'AIRPRP02', 'little')
    assert qtest.command('readq', receipt + 8) == root
    assert qtest.command('readq', receipt + 24) == GRAPHICS_BACKING[0]
    assert 0 < qtest.command('readl', receipt + 32) <= ARENA_PAGES
    assert qtest.command('readl', receipt + 36) == ARENA_PAGES + 1
    assert qtest.command('readl', receipt + 40) == 0xfed91000
    assert qtest.command('readl', receipt + 44) == 0xc3000000
    assert qtest.command('readq', receipt + 48) == 0x8afa8000
    assert qtest.command('readq', receipt + 56) == 0x8afa7007
    digest = table_digest(qtest, root, ARENA_PAGES)
    assert qtest.command('readq', receipt + 16) == digest
    return digest


def table_digest(qtest, root, pages):
    digest = 14695981039346656037
    for offset in range(0, pages * PAGE, PAGE):
        data = qtest.command('read', root + offset, PAGE).to_bytes(PAGE, 'big')
        for (word,) in struct.iter_unpack('<Q', data):
            digest = ((digest ^ word) * 1099511628211) & ((1 << 64) - 1)
    return digest


def check_dma(qtest, edu, data, blocked):
    qtest.command('writeq', data, MARKER)
    qtest.dma(edu, data)
    qtest.command('writeq', data, DENIED)
    qtest.dma(edu, data, write=True)
    assert qtest.command('readq', data) == (DENIED if blocked else MARKER)


def early_identity(qtest, controller, root):
    assert not qtest.command('readl', VTD + 0x1c) & ENABLE
    qtest.command('writeq', VTD + 0x20, ORIGINAL_ROOT)
    qtest.command('writel', VTD + 0x18, DISABLED)
    irta = qtest.command('readq', VTD + 0xb8)
    controller.step(f'early-identity {ORIGINAL_ROOT:x} {root:x} {irta:x}', 6)
    return irta


def boot(directory, args, mode):
    directory.mkdir()
    keep = mode != 'default'
    owner = mode == 'owner'
    replace = mode == 'clone'
    disk = fixture_disk(directory, args.binaries, args.loader, args.preflight, 'keep' if keep else 'default')
    debug, trace, channel = (directory / name for name in ('debug', 'trace', 'qtest.sock'))
    events = directory / 'events'
    events.write_text('vtd_reg_write_gcmd\nvtd_reg_dmar_root\n')
    # Q35 moves RAM above 4 GiB once it reaches the 2.75 GiB split.
    # Keep the Air backing addresses in emulated low RAM.
    command = [args.qemu, '-machine', 'q35', '-m', '2560M',
               '-drive', f'if=pflash,format=raw,readonly=on,file={args.ovmf}',
               '-display', 'none', '-serial', f'file:{directory / "serial"}', '-monitor', 'none', '-nic', 'none', '-no-reboot',
               '-device', f'intel-iommu,intremap={"on" if replace else "off"}',
               '-device', f'edu,addr={EDU_SLOT:#x},dma_mask=0xffffffff',
               '-drive', f'format=raw,file={disk}',
               '-debugcon', f'file:{debug}', '-qtest', f'unix:{channel},server=on,wait=off', '-qtest-log', '/dev/null',
               '-trace', f'events={events},file={trace}']
    if replace:
        command += ['-object', 'memory-backend-memfd,id=aperture,size=256M,share=on',
                    '-device', 'ivshmem-plain,addr=0x10,memdev=aperture',
                    '-object', 'memory-backend-memfd,id=registers,size=16M,share=on',
                    '-device', 'ivshmem-plain,addr=0x11,memdev=registers']
    control = subprocess.Popen([args.control, '--qemu-control'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               text=True) if owner or replace else nullcontext()
    with control as endpoint, (directory / 'qemu.log').open('w') as log, socket.socket(socket.AF_UNIX) as sock:
        with subprocess.Popen(command, stdout=log, stderr=log) as process:
            try:
                output = wait_for_output(debug, lambda s: 'srvr-iommu-efi root=' in s and s.endswith('\n'), process, 35)
                assert 'srvr-iommu-efi segment zero root bridge verified\n' in output
                assert 'srvr-iommu-efi native refused foreign hardware\n' in output
                clone = re.search(r'^srvr-iommu-efi clone=8e000000 pages=(\d+)$', output, re.MULTILINE)
                assert clone and 0 < int(clone[1]) <= ARENA_PAGES, output
                match = re.search(r'^srvr-iommu-efi root=([0-9a-f]+)$', output, re.MULTILINE)
                assert match, output
                root = int(match[1], 16)
                assert root % PAGE == 0 and 0x100000 <= root <= 0x10000000 - (ARENA_PAGES + 1) * PAGE
                wait_for(lambda: connect(sock, channel), 'QTest could not connect')
                sock.settimeout(5)
                data = root + ARENA_PAGES * PAGE + SCRATCH_OFFSET
                with sock.makefile('rwb', buffering=0) as stream:
                    qtest = Qtest(stream)
                    edu = qtest.edu(EDU_SLOT)
                    digest = verify_root(qtest, root)
                    protected_dma = (data, *GRAPHICS_BACKING)
                    if replace:
                        qtest.shared_memory_bar(0x10, DISPLAY_BARS[0])
                        qtest.shared_memory_bar(0x11, 0xc0000000)
                        protected_dma += DISPLAY_BARS
                    if owner:
                        controller = Controller(qtest, endpoint)
                        irta = early_identity(qtest, controller, root)
                    else:
                        enable_root(qtest, root)
                        for target in protected_dma:
                            check_dma(qtest, edu, target, True)
                    check_dma(qtest, edu, AFTER_GRAPHICS, False)
                    if replace:
                        clear_test_faults(qtest)
                        irta = enable_interrupt_remapping(qtest)
                        interrupt_digest = table_digest(qtest, INTERRUPT_ROOT, 1)
                        controller = Controller(qtest, endpoint)
                        clone_pages = int(clone[1])
                        clone_digest = table_digest(qtest, CLONE_ROOT, clone_pages)
                        controller.step(f'relocate {root:x} {CLONE_ROOT:x} {irta:x}', 5)
                        check_firmware_state(qtest, CLONE_ROOT, irta, interrupt_digest)
                        for target in protected_dma:
                            check_dma(qtest, edu, target, True)
                        check_dma(qtest, edu, AFTER_GRAPHICS, False)
                        qtest.dma(edu, CLONE_ROOT, write=True)
                        assert table_digest(qtest, CLONE_ROOT, clone_pages) == clone_digest
                    qtest.command('writeb', data + 8, 1)
                    guest = wait_for_output(debug, lambda s: f'srvr-iommu-kernel keep={int(keep)}\n' in s or
                                            'srvr-iommu-kernel unsupported\n' in s, process, 35)
                    assert f'srvr-iommu-kernel prepared root={root:016x} digest={digest:016x}\n' in guest, guest
                    assert 'srvr-iommu-kernel table lifetime reservation verified\n' in guest, guest
                    assert 'srvr-iommu-kernel unpublished clone digest verified\n' in guest, guest
                    assert f'srvr-iommu-kernel keep={int(keep)}' in guest, guest
                    assert bool(qtest.command('readl', VTD + 0x1c) & ENABLE) == keep
                    if keep:
                        assert qtest.command('readq', VTD + 0x20) == (CLONE_ROOT if replace else root)
                    if replace:
                        check_firmware_state(qtest, CLONE_ROOT, irta, interrupt_digest)
                        controller.step('verify', 5)
                        assert table_digest(qtest, CLONE_ROOT, clone_pages) == clone_digest
                    assert verify_root(qtest, root) == digest
                    if owner:
                        controller.step(f'boot-adopt {ORIGINAL_ROOT:x} {root + PAGE:x} {irta:x}', 0, success=False)
                        controller.step(f'boot-adopt {ORIGINAL_ROOT:x} {root:x} {irta:x}', 0)
                        controller.step('verify', 0)
                    for target in protected_dma:
                        check_dma(qtest, edu, target, keep)
                    check_dma(qtest, edu, AFTER_GRAPHICS, False)
                    if replace:
                        qtest.dma(edu, CLONE_ROOT, write=True)
                        assert table_digest(qtest, CLONE_ROOT, clone_pages) == clone_digest
                        controller.step('restore', 10)
                        check_firmware_state(qtest, root, irta, interrupt_digest)
                        for target in protected_dma:
                            check_dma(qtest, edu, target, True)
                        check_dma(qtest, edu, AFTER_GRAPHICS, False)
                        assert verify_root(qtest, root) == digest
                    if owner:
                        controller.step('restore', 7)
                        assert qtest.command('readl', VTD + 0x1c) == DISABLED
                        assert qtest.command('readq', VTD + 0x20) == ORIGINAL_ROOT
                        assert qtest.command('readq', VTD + 0xb8) == irta
                        check_dma(qtest, edu, data, False)
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=10)
                if owner or replace:
                    endpoint.stdin.close()
                    assert endpoint.wait(timeout=10) == 0
    events = trace.read_text()
    writes = re.findall(r'vtd_reg_write_gcmd status 0x[0-9a-f]+ value 0x([0-9a-f]+)', events)
    values = [int(value, 16) for value in writes]
    if owner:
        assert values == [DISABLED, SET_ROOT, ENABLE, 0, SET_ROOT], events
        assert events.count(f'vtd_reg_dmar_root addr {root:#x} ') == 1, events
        print('owner: adopted the retained root without stores and restored the exact predecessor')
        return
    assert values[:2] == [SET_ROOT, ENABLE], events
    if replace:
        relocate = SET_ROOT | ENABLE | INTERRUPT_REMAP
        assert values == [SET_ROOT, ENABLE, ENABLE | SET_INTERRUPT_ROOT, ENABLE | INTERRUPT_REMAP,
                          relocate, relocate], events
        assert events.count(f'vtd_reg_dmar_root addr {CLONE_ROOT:#x} ') == 1, events
        assert events.count(f'vtd_reg_dmar_root addr {root:#x} ') == 2, events
        print('clone: guarded replacement and restoration kept DMA and interrupt remapping enabled across Limine')
        return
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
    parser.add_argument('preflight', type=Path)
    parser.add_argument('control', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='air-iommu-') as temporary:
        directory = args.output_dir or Path(temporary)
        directory.mkdir(parents=True, exist_ok=True)
        for mode in ('default', 'keep', 'owner', 'clone'):
            boot(directory / mode, args, mode)
    print('air-loader-iommu-smoke: PASS (Q35 transport; zero native GPU authority)')


if __name__ == '__main__':
    main()
