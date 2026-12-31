"""Check the ISO sparse member with an independent tar reader."""
from pathlib import Path
import tarfile
import tempfile

from pack_desktop_initramfs import DISK, PAGE, pack


def check(root, size, sparse):
    source, destination = root / 'in.tar', root / 'out.tar'
    with source.open('wb') as file:
        disk = tarfile.TarInfo('./srvros.exfat')
        disk.size = size
        # Only the fixture on the host is sparse. The input tar header
        # describes a fully stored file including the entire zero suffix.
        file.write(disk.tobuf(tarfile.USTAR_FORMAT))
        file.write(b'boot')
        file.seek(2 * PAGE + 3, 1)
        file.write(b'last')
        file.seek(size - 2 * PAGE - 11, 1)
        other = tarfile.TarInfo('./init')
        other.size = 4
        file.write(other.tobuf(tarfile.USTAR_FORMAT))
        file.write(b'init' + bytes(3 * 512 - 4))
    pack(source, destination)
    with tarfile.open(destination, 'r:') as archive:
        disk = archive.getmember('./srvros.exfat')
        assert disk.size == size and disk.issparse() == sparse
        if sparse:
            assert destination.stat().st_size < 65536
            assert (disk.offset_data + disk.sparse[0][1]) % PAGE == 0
        data = archive.extractfile(disk)
        assert data.read(4) == b'boot'
        data.seek(2 * PAGE + 7)
        assert data.read(4) == b'last'
        assert not data.read(PAGE).strip(b'\0')
        data.seek(size - PAGE)
        assert data.read() == bytes(PAGE)
        assert archive.extractfile(other.name).read() == b'init'


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as directory:
        check(Path(directory), DISK, True)
        check(Path(directory), 4 * PAGE, False)
