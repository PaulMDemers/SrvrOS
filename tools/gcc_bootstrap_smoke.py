"""Bootstrap the native GNU toolchain on empty storage and boot its UEFI output."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tarfile
import tempfile

from gcc_system_smoke import generation
from git_selfhost_smoke import pins
from selfhost_usb import extract
from exfat_test_image import check_clean_image


def seed_digest(image):
    with tempfile.TemporaryDirectory() as tmp:
        tree = Path(tmp) / 'usb'
        extract(image, tree)
        with tarfile.open(tree / 'initramfs.tar') as tar:
            with tar.extractfile('./clang.tar.xz') as f:
                return hashlib.file_digest(f, 'sha256').hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path, help='self-hosted USB prepared by gcc_seed.py')
    parser.add_argument('evidence', type=Path, help='new test directory')
    parser.add_argument('--kvm', action='store_true')
    args = parser.parse_args()
    args.tools = False
    base = args.evidence.resolve()
    base.mkdir(parents=True)
    disk = base / 'work.exfat'
    seed = seed_digest(args.image)
    print('Clang seed', seed, flush=True)
    with disk.open('xb') as stream:
        stream.truncate(4 << 30)
    subprocess.run(['/usr/sbin/mkfs.exfat', '-c', '32768', disk], check=True)
    print(check_clean_image(disk), flush=True)
    commits = pins()
    print('Building', commits, flush=True)
    image = generation(args, args.image, disk, base / 'build', commits, 0, bootstrap=True)
    if seed_digest(image) != seed:
        raise RuntimeError('output lost its compiler seed')
    generation(args, image, disk, base / 'offline', commits, 2)
    print('GCC bootstrap, complete system build and offline desktop boot passed', flush=True)


if __name__ == '__main__':
    main()
