"""Boot a disposable Limine image and inspect every parked virtual CPU."""
import json
import os
from pathlib import Path
import re
import socket
import shutil
import subprocess as sp
import tempfile
import time

out = Path('build/pro121-park')
guest = out / 'guest.elf'
ovmf = Path(os.environ.get('OVMF_DIR', '/usr/share/OVMF'))


def require(value, reason):
    if not value:
        raise ValueError(reason)


def layout():
    table = sp.check_output(['nm', '-S', str(guest)], text=True)

    def symbol(name):
        line, = [line for line in table.splitlines() if line.endswith(' '+name)]
        return line.split()

    addr, size, _, _ = symbol('slots')
    stride, remainder = divmod(int(size, 16), 4)
    # Pin the AP assembly ABI independently of offsets in the guest.
    require(not remainder and stride == 0x91c0, 'unexpected slot layout')
    return (int(symbol('pro121_bsp_park')[0], 16),
            int(symbol('.halt')[0], 16) + 2, int(addr, 16), stride)


def check_regs(regs, profile, locations):
    bsp, ap, slots, stride = locations
    blocks = re.split(r'CPU#(\d+)\s+', regs)
    require(blocks[1::2] == list('0123'), 'incomplete CPU registers')
    for i, block in enumerate(blocks[2::2]):
        def field(name):
            val, = re.findall(r'\b' + name + r'=\s*([a-fA-F0-9]+)', block)
            return int(val, 16)

        require(field('RIP') == (ap if i else bsp) and field('HLT') == 1 and
                field('CPL') == 0 and not field('RFL') & 512, f'CPU {i} not parked')
        if not i:
            continue
        slot = slots + i * stride
        require(field('R12') == slot and field('GDT') == slot + 0x100 and
                field('IDT') == slot + 0x190, f'CPU {i} slot or descriptors')
        tr, = re.findall(r'TR\s*=0018\s+([0-9a-fA-F]+)\s+00000067', block)
        require(int(tr, 16) == slot + 0x128, f'CPU {i} task state')
        # UD2 pushes five words on IST1. Other processors never call C.
        fault = profile == 'pro121-vm-fault' and i == 2
        require(field('RSP') == slot + (0x9190-40 if fault else 0x5190),
                f'CPU {i} stack')
        require(field('R13') == (32 if profile == 'pro121-vm-park' else 0),
                f'CPU {i} command sequence')
        # The missing-ready loop compares STOP in memory without loading R14.
        if not fault and not (profile == 'pro121-vm-missing' and i == 2):
            require(field('R14') == 2**64-1, f'CPU {i} missing STOP')


def command(stream, name, **args):
    stream.write(json.dumps(dict(execute=name, arguments=args)).encode()+b'\n')
    while True:
        row = json.loads(stream.readline())
        if 'event' not in row:
            return row['return']


def run(folder, profile, count, locations):
    disk = folder/'disk'
    debug = folder/'trace'
    qmp = folder/'qmp'
    for p in (disk, debug, qmp):
        p.unlink(missing_ok=True)
    config = folder/'limine.conf'
    config.write_text(f'timeout: 0\n\n/Pro VM\n    protocol: limine\n    path: boot():/guest.elf\n    cmdline: {profile}\n')
    with disk.open('wb') as f:
        f.truncate(64*1024*1024)
    sp.run(['mkfs.fat', '-F', '32', disk], check=True, stdout=sp.DEVNULL)
    sp.run(['mmd', '-i', disk, '::/EFI', '::/EFI/BOOT'], check=True)
    sp.run(['mcopy', '-i', disk, 'build/limine-binary/BOOTX64.EFI', '::/EFI/BOOT/BOOTX64.EFI'], check=True)
    sp.run(['mcopy', '-i', disk, config, guest, '::/'], check=True)
    shutil.copyfile(ovmf/'OVMF_VARS_4M.fd',folder/'vars')
    args = ['qemu-system-x86_64','-machine','q35','-accel','kvm','-cpu','host',
            '-smp',f'{count},sockets=1,cores={count//2},threads=2','-m','256M',
            '-nodefaults','-no-reboot','-display','none','-nic','none','-device','VGA',
            '-drive',f'if=pflash,format=raw,readonly=on,file={ovmf}/OVMF_CODE_4M.fd',
            '-drive',f'if=pflash,format=raw,file={folder}/vars',
            '-drive',f'if=virtio,file={disk},format=raw,snapshot=on',
            '-debugcon',f'file:{debug}','-qmp',f'unix:{qmp},server=on,wait=off']
    deadline = time.monotonic()+40
    proc = sp.Popen(args)
    try:
        while True:
            require(proc.poll() is None and time.monotonic()<deadline, 'guest exit or timeout')
            text = debug.read_text() if debug.exists() else ''
            if text.endswith('\n') and text.splitlines()[-1].startswith(('READY','REFUSE')):
                break
            time.sleep(.05)
        print(profile, count, text.strip(), flush=True)
        if count!=4 or profile=='wrong':
            require(text==('REFUSE inventory\n' if count!=4 else 'REFUSE profile\n'), text)
            return
        fault = profile=='pro121-vm-fault'
        expected = ''.join(f'AP {i} id={i} state={3 if i==2 and fault else 2} fault={int(i==2 and fault)}\n'
                           for i in (1,2,3))
        expected += 'READY bsp=0 rounds=32\n' if profile=='pro121-vm-park' else 'REFUSE protocol\n'
        require(text==expected, text)
        with socket.socket(socket.AF_UNIX) as client:
            client.settimeout(5)
            client.connect(str(qmp))
            with client.makefile('rwb',buffering=0) as stream:
                require('QMP' in json.loads(stream.readline()),'QMP greeting')
                command(stream,'qmp_capabilities')
                for n in range(2):
                    time.sleep(.05)
                    regs=command(stream,'human-monitor-command', **{'command-line':'info registers -a'})
                    (out/f'{profile}-{n}.txt').write_text(regs)
                    check_regs(regs, profile, locations)
    finally:
        if proc.poll() is None:
            proc.terminate()
        try:
            proc.wait(timeout=5)
        except sp.TimeoutExpired:
            proc.kill()
            proc.wait()


if __name__ == '__main__':
    locations = layout()
    with tempfile.TemporaryDirectory() as tmp:
        for profile,count in [('pro121-vm-park',4),('pro121-vm-missing',4),
                              ('pro121-vm-fault',4),('pro121-vm-park',2),('wrong',4)]:
            run(Path(tmp),profile,count,locations)
    print('PASS Pro VM ownership and park checks')
