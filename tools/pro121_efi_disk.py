"""Disposable Q35 USB workspace for the Pro EFI test."""
from pathlib import Path
import subprocess
import sys
import os
from exfat_test_image import ExfatFixture, check_clean_image
from trackpad_capture_smoke import workspace_disk
import pro121_efi_report as report


def create(folder):
    volume = folder / 'volume'
    with volume.open('xb') as f:
        f.truncate(128 << 20)
    for cmd in [['mkfs.exfat', '-c', '128K'], ['tune.exfat', '-I', '0x8adf57e0']]:
        subprocess.run([*cmd, volume], check=True, stdout=subprocess.DEVNULL)
    fs = ExfatFixture(volume.read_bytes())
    fs.add_directory_files('srvros-work', {'.workspace': b'SRVROS-WORKSPACE-V1 8adf57e0\n'})
    workspace_disk(folder / 'usb', bytes(fs.data), 'gpt')


def verify(folder, refusal=False):
    volume = folder / 'volume'
    with (folder / 'usb').open('rb') as disk:
        disk.seek(2048 * 512)
        volume.write_bytes(disk.read(128 << 20))
    print(check_clean_image(volume))
    fs = ExfatFixture(volume.read_bytes())
    root = 'srvros-work/Logs'
    sessions = [name for name, _ in fs.entries(fs.read(root))]
    if len(sessions) != 1 + int(refusal):
        raise ValueError("unexpected session count")
    first = folder / 'first'
    if refusal:
        original = first.read_text()
        sessions.remove(original)
        for name in report.FILES:
            if fs.read(f'{root}/{original}/{name}') != (folder / name).read_bytes():
                raise ValueError('prior session changed')
    session, = sessions
    logs = {n: fs.read(f'{root}/{session}/{n}') for n in report.FILES}
    if os.environ.get('PRO121_CPU_WAKE_TEST') == '1':
        from pro121_cpu_wake import replay
        if os.environ.get('PRO121_ALL_TEST') == '1':
            from pro121_all import replay
        elif os.environ.get('PRO121_RTC_TEST') == '1':
            from pro121_cpu_wake import replay_rtc as replay
        elif os.environ.get('PRO121_CPU_PAIR_TEST') == '1':
            from pro121_cpu_wake import replay_pair as replay
        elif os.environ.get('PRO121_CPU_CYCLES_TEST') == '1':
            from pro121_cpu_wake import replay_cycles as replay
        result = replay(session, logs, '0000000000000001', synthetic=True)['status']
    elif os.environ.get('PRO121_PEER_TEST') == '1':
        from pro121_peer import replay
        result = replay(session, logs, '0000000000000001', synthetic=True)['status']
    elif os.environ.get('PRO121_RESIDENCY_TEST') == '1':
        from pro121_parked import replay
        window = replay(session, logs, '0000000000000001', synthetic=True)
        result = window['status']
        if not refusal and (abs(window['package_W']-3) > .001 or
                            window['residency_pct']['core0_c7'] != 50 or
                            window['residency_pct']['package_c3'] != 25):
            raise ValueError('synthetic counters not reproduced')
    else:
        result = report.verify(session, logs, '0000000000000001', synthetic=True,
                               park=os.environ.get('PRO121_CPU_TEST') == '1',
                               vtd=os.environ.get('PRO121_VTD_TEST') == '1')
    if result != ('missing' if refusal else 'consistent'):
        raise ValueError('wrong result')
    if not refusal:
        first.write_text(session)
        for name, data in logs.items():
            (folder / name).write_bytes(data)
    print(session, result)


if __name__ == '__main__':
    {'create': create, 'verify': verify, 'refusal': lambda path: verify(path, True)}[sys.argv[1]](Path(sys.argv[2]))
