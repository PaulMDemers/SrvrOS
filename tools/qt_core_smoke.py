#!/usr/bin/env python3
"""Run the static QtCore event loop test in a disposable SrvrOS guest."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / 'build/qt/native'
ELF = NATIVE / 'target/bin/srvros_qtcore.elf'
MARKER = 'qtcore: UTF-8, thread, timer and socket notifier passed'


def run(*args):
    subprocess.run(args, check=True, cwd=ROOT)


def main():
    if not ELF.is_file():
        raise SystemExit('Build the guest test with ports/srvros/qtbase/configure.py --build core')
    with tempfile.TemporaryDirectory(dir=NATIVE) as work:
        disk = Path(work) / 'qtcore.exfat'
        run(sys.executable, 'tools/mk_exfat_image.py', disk, '--probe-userspace', f'qtcore={ELF}')
        run(sys.executable, 'tools/cxx_sdk_smoke.py', '--disk', disk, '--iso', 'build/srvros-x86_64.iso',
            '--probe', 'qtcore', MARKER, *(['--kvm'] if os.access('/dev/kvm', os.W_OK) else []))


if __name__ == '__main__':
    main()
