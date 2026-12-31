"""Bootstrap GCC 14.4 on empty storage, starting with the onboard C compiler."""
import argparse
from pathlib import Path
import subprocess
import tarfile
import tempfile

from gcc_system_smoke import generation
from git_selfhost_smoke import pins, check_onboard_clone
from selfhost_usb import extract
from exfat_test_image import check_clean_image, ExfatFixture


def check_live_tools(image):
    """Inspect both filesystems in the actual USB, before and after the build."""
    forbidden = {'clang.tar.xz', 'clang', 'clang++', 'gcc', 'g++', 'c++', 'cc1', 'cc1plus'}

    def reject(name):
        if Path(name).name in forbidden:
            raise RuntimeError('unexpected compiler payload: ' + name)

    def inspect(fs, directory, parent=''):
        for name, entry in fs.entries(directory):
            path = parent + name
            if entry[4] & 16:
                inspect(fs, fs.read(path), path + '/')
            else:
                reject(path)

    with tempfile.TemporaryDirectory() as tmp:
        tree = Path(tmp) / 'usb'
        extract(image, tree)
        with tarfile.open(tree / 'initramfs.tar') as tar:
            for member in tar:
                if not member.isdir():
                    reject(member.name)
            for name in ('./srvros.exfat', './build.exfat.prefix'):
                fs = ExfatFixture(tar.extractfile(name).read())
                inspect(fs, fs.chain(fs.root))
                if name == './srvros.exfat' and b'TinyCC 0.9.27' not in fs.read('bin/cc'):
                    raise RuntimeError('missing onboard TinyCC')
    print('Live TinyCC present, no C++ seed:', image, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path, help='plain self-hosted USB with TinyCC and Git HTTPS')
    parser.add_argument('evidence', type=Path, help='new test directory')
    parser.add_argument('--kvm', action='store_true')
    args = parser.parse_args()
    args.tools = False
    args.qemu = 'qemu-system-x86_64'
    check_live_tools(args.image)
    base = args.evidence.resolve()
    base.mkdir(parents=True)
    disk = base / 'work.exfat'
    with disk.open('xb') as stream:
        stream.truncate(4 << 30)
    subprocess.run(['/usr/sbin/mkfs.exfat', '-c', '32768', disk], check=True)
    print(check_clean_image(disk), flush=True)
    commits = pins()
    print('Building', commits, flush=True)
    image = generation(args, args.image, disk, base / 'build', commits, 0, bootstrap=True)
    check_live_tools(image)
    generation(args, image, disk, base / 'offline', commits, 2)
    print('GCC bootstrap, complete system build and offline desktop boot passed', flush=True)
    check_onboard_clone(args, image, base / 'diskless', commits['ports/upstream/cjson'])


if __name__ == '__main__':
    main()
