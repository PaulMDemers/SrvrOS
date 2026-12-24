"""Measure physical memory with two simultaneous instances of the same Node ELF."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from node_linux_apps import App, guest
from node_runtime_smoke import read_until

PROBE = """const { freemem } = require('node:os')
const { execFileSync } = require('node:child_process')
const assert = require('node:assert/strict')
if (process.argv[2] === 'child') {
  console.log(freemem())
} else {
  const before = freemem()
  const during = Number(execFileSync(process.execPath, [__filename, 'child'], { encoding: 'utf8' }))
  assert.ok(during > 0 && during < before)
  console.log('free bytes', before, during, freemem())
}
"""


def verify_sharing(serial, minimum):
    serial.sendall(b'memstat\n')
    reply = read_until(serial, b'\nsrv> ', 30)
    stats = re.search(rb'elf: frames=(\d+) refs=(\d+) peak_saved=(\d+) pages', reply)
    if not stats or stats.groups()[:2] != (b'0', b'0') or int(stats[3]) < minimum:
        raise RuntimeError(f'expected sharing and full reclamation: {reply[-750:]!r}')
    print(stats[0].decode(), flush=True)


def measure(args, disk, iso, sharing):
    with guest(argparse.Namespace(**vars(args), iso=iso), disk, memory='1152M', virtio_disk=True) as (serial, _):
        app = App(serial, 'measure.cjs')
        app.finish(0, timeout=360)
        sample = re.search(rb'free bytes (\d+) (\d+) (\d+)', app.data)
        before, during, after = map(int, sample.groups())
        if after <= during:
            raise RuntimeError('child did not release memory')
        if sharing:
            verify_sharing(serial, minimum=32768)
        print(iso, 'incremental physical bytes', before - during, flush=True)
        return before - during


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--node', type=Path, default=Path('build/node-linux/node.stripped'))
    parser.add_argument('--baseline', type=Path)
    parser.add_argument('--kernel-iso', type=Path, required=True)
    parser.add_argument('--kvm', action='store_true')
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.node.parent) as folder:
        disk = Path(folder) / 'memory.exfat'
        probe = Path(folder) / 'measure.cjs'
        probe.write_text(PROBE)
        subprocess.run([sys.executable, 'tools/mk_exfat_image.py', disk,
                        f'node={args.node}', f'measure.cjs={probe}'], check=True)
        if args.baseline:
            old = measure(args, disk, args.baseline, False)
        new = measure(args, disk, args.kernel_iso, True)
        if args.baseline:
            print('physical bytes saved', old - new)
            if old - new < 128 * 1024 * 1024:
                raise RuntimeError('expected at least 128 MiB saved by sharing Node')


if __name__ == '__main__':
    main()
