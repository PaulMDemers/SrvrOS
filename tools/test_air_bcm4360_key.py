"""Exercise the local Ubuntu writer and real kernel unwrap using only fake input."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile

import air_bcm4360_key as key


def reject(func, *args):
    try:
        func(*args)
    except (ValueError, FileExistsError):
        return
    raise AssertionError('invalid input accepted')


def main(binary):
    kek = b'\x01' + bytes(15)
    image = b'kernel' + key.MARKER + kek
    for bad in (b'', image + image, image[:-1], key.MARKER + bytes(16)):
        reject(key.image_key, bad)
    reject(key.record_name, '../0123456789abcdef')
    release = '0123456789abcdef'
    ssid = b'Example'
    password = b'  synthetic test  '
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        private = root / "private"
        first = key.profile_key(private)
        assert len(first) == 16 and first == key.profile_key(private)
        assert first != key.profile_key(root / "other")
        f = next(private.iterdir())
        local = key.profile_key(private, air71=True)
        assert local != first and local == key.profile_key(private, air71=True)
        air62 = key.profile_key(private, air62=True)
        assert air62 not in (first, local) and air62 == key.profile_key(private, air62=True)
        pro = key.profile_key(private, pro112=True)
        assert pro not in (first, local, air62) and pro == key.profile_key(private, pro112=True)
        reject(lambda: key.profile_key(private, pro112=True, air62=True))
        (private / "pro112-home").mkdir()
        assert key.profile_key(private, pro112=True) == pro
        (private / "pro112-wifi-v1.key").unlink()
        reject(lambda: key.profile_key(private, pro112=True))
        assert not (private / "pro112-wifi-v1.key").exists()
        f.chmod(0o644)
        reject(key.profile_key, private)
        f.chmod(0o600)
        f.write_bytes(b'bad')
        reject(key.profile_key, private)
        path = root / 'input'
        path.touch(mode=0o600)
        for data in (b'short', b'bad\ninput', b'x'*64, b'x'*66, b'bad\x00input', b'bad\xffinput'):
            path.write_bytes(data)
            reject(key.read_password, path)
        path.write_bytes(password + b'\r\n')
        path.chmod(0o644)
        reject(key.read_password, path)
        path.chmod(0o600)
        alias = root / 'alias'
        alias.symlink_to(path)
        reject(key.read_password, alias)
        assert key.read_password(path) == password
        key.stage(root, image, release, ssid, path)
        wrapped = (root / key.record_name(release)).read_bytes()
        reject(key.stage, root, image, release, ssid, path)
        assert (root / key.record_name(release)).read_bytes() == wrapped
        assert len(wrapped) == 72 and wrapped != key.wrap(kek, release, ssid, path)
        stale = key.wrap(kek, 'f'*16, ssid, path)
        want = hashlib.pbkdf2_hmac('sha1', password, ssid, 4096, 32)
        subprocess.run([binary], input=stale + wrapped + want, check=True)


if __name__ == '__main__':
    main(sys.argv[1])
