"""Local one-boot Air trial input. No password or PMK in build products.

The private kernel holds a random wrapping key. Never distribute the kernel
or combine an archive of it with a copy of a trial's wrapped USB record.
"""
import hashlib
import os
from pathlib import Path
import re
import secrets
import stat
import sys

MARKER = b'SRVBCM4360-WRAP1'


def profile_key(directory, *, air71=False, air62=False, pro112=False):
    """Keep a stable wrapping key outside the checkout for private BCM4360 builds."""
    directory.mkdir(mode=0o700, parents=True, exist_ok=True)
    info = directory.lstat()
    if not stat.S_ISDIR(info.st_mode) or info.st_uid != os.getuid() or info.st_mode & 0o077:
        raise ValueError("Expected private SrvrOS key directory")
    if sum((air71, air62, pro112)) > 1:
        raise ValueError("Choose a single BCM4360 profile")
    board = "pro112" if pro112 else "air62" if air62 else "air71" if air71 else "air72"
    path = directory / f"{board}-wifi-v1.key"
    # An enabled installation may already have a saved profile on USB.
    # A new key would make that profile unreadable on the next update.
    if pro112 and (directory / "pro112-home").is_dir() and not path.exists():
        raise ValueError("Restore the existing pro112-wifi-v1.key before updating Home")
    try:
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        pass
    else:
        with os.fdopen(fd, 'wb') as dest:
            dest.write(secrets.token_bytes(16))
            dest.flush()
            os.fsync(dest.fileno())
    with os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), 'rb') as src:
        st = os.fstat(src.fileno())
        if (not stat.S_ISREG(st.st_mode) or st.st_uid != os.getuid() or
                st.st_mode & 0o077 or st.st_nlink != 1 or st.st_size != 16):
            raise ValueError("Invalid private BCM4360 Wi-Fi key file")
        key = src.read(17)
        if len(key) != 16 or not any(key):
            raise ValueError("Invalid BCM4360 Wi-Fi key")
        return key


def image_key(image):
    if image.count(MARKER) != 1:
        raise ValueError('Missing or ambiguous Air wrapping key')
    start = image.index(MARKER) + len(MARKER)
    key = image[start:start+16]
    if len(key) != 16 or not any(key):
        raise ValueError('Invalid Air wrapping key')
    return key


def home_network(root):
    header = (root / 'kernel/include/srvros/air_home_network.h').read_bytes()
    names = re.findall(rb'^#define AIR_HOME_SSID "([^"\\\r\n]{1,32})"$', header, re.M)
    if len(names) != 1:
        raise ValueError('Expected one plain Air network literal')
    return names[0]


def read_password(path):
    flags = os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK
    try:
        with os.fdopen(os.open(path, flags), 'rb') as src:
            st = os.fstat(src.fileno())
            if not (stat.S_ISREG(st.st_mode) and st.st_nlink == 1 and st.st_uid == os.getuid()
                    and stat.S_IMODE(st.st_mode) == 0o600 and st.st_size <= 65):
                raise ValueError()
            data = src.read(66)
            if len(data) != st.st_size:
                raise ValueError()
            if data.endswith(b'\n'):
                data = data[:-1].removesuffix(b'\r')
            if not 8 <= len(data) <= 63 or any(c < 32 or c > 126 for c in data):
                raise ValueError()
            return data
    except (OSError, ValueError):
        raise ValueError('Air password must be one printable line in a private 0600 file') from None


def record_name(release):
    if not re.fullmatch('[0-9a-f]{16}', release):
        raise ValueError('Invalid Air release')
    return 'air-wifi-' + release + '.bin'


def wrap(key, release, ssid, path):
    from cryptography.hazmat.primitives.keywrap import aes_key_wrap
    record_name(release)
    pmk = hashlib.pbkdf2_hmac('sha1', read_password(path), ssid, 4096, 32)
    return aes_key_wrap(key, secrets.token_bytes(16) + release.encode('ascii') + pmk)


def stage(workspace, image, release, ssid, path):
    wrapped = wrap(image_key(image), release, ssid, path)
    output = workspace / record_name(release)
    # An existing record needs separate inspection. Never follow or replace it.
    fd = os.open(output, os.O_CREAT | os.O_EXCL | os.O_RDWR | os.O_NOFOLLOW, 0o600)
    try:
        with os.fdopen(fd, 'w+b') as out:
            out.write(wrapped)
            out.flush()
            os.fsync(out.fileno())
            out.seek(0)
            if out.read(73) != wrapped:
                raise ValueError('Air input readback failed')
    except BaseException:
        output.unlink(missing_ok=True)
        raise


if __name__ == '__main__':
    # Only the dedicated local kernel link invokes this pipe. It does
    # not access the Desktop or any network configuration.
    air71 = sys.argv[1:] == ['--air71-compiler-input']
    air62 = sys.argv[1:] == ['--air62-compiler-input']
    pro112 = sys.argv[1:] == ['--pro112-compiler-input']
    if (not air71 and not air62 and not pro112 and sys.argv[1:] != ['--compiler-input']) or sys.stdout.isatty():
        raise SystemExit('Build through a private BCM4360 target')
    persistent = profile_key(Path.home() / '.local' / 'share' / 'srvros' / 'private', air71=air71, air62=air62, pro112=pro112)
    print('const unsigned char bcm_home_wrap[16]={' + ','.join(map(str, persistent)) + '};')
    if air71 or air62 or pro112:
        sys.exit(0)
    data = MARKER + secrets.token_bytes(16)
    print('const unsigned char bcm_trial_wrap[32]={' + ','.join(map(str, data)) + '};')
