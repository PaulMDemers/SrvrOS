"""Lossless copies of sparse run artifacts and packing of disposable VM disks."""
import gzip
import hashlib
import os
from pathlib import Path
import shutil
import tempfile

from workflow.store import atomic, fsync_dir, sha


def copy_sparse_image(source, destination):
    destination = Path(destination)
    with tempfile.NamedTemporaryFile(dir=destination.parent, prefix='.' + destination.name + '.',
                                     delete=False) as output:
        temporary = Path(output.name)
        try:
            with Path(source).open('rb') as original:
                for block in iter(lambda: original.read(1024 * 1024), b''):
                    if block.strip(b'\0'):
                        output.write(block)
                    else:
                        output.seek(len(block), os.SEEK_CUR)
                output.truncate()
                output.flush()
                os.fsync(output.fileno())
            temporary.replace(destination)
            fsync_dir(destination.parent)
        finally:
            temporary.unlink(missing_ok=True)


def unpacked_digest(path):
    with gzip.open(path, 'rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def archive_image(path):
    path = Path(path)
    packed = path.with_name(path.name + '.gz')
    if path.is_symlink() or not path.is_file():
        raise ValueError('Archive only a regular completed VM image')
    original, size = sha(path), path.stat().st_size
    if packed.exists():
        if packed.is_symlink() or unpacked_digest(packed) != original:
            raise ValueError('Existing archive differs; original image retained')
    else:
        temporary = packed.with_name(packed.name + '.packing')
        if temporary.is_symlink():
            raise ValueError('Unsafe archive temporary path')
        with temporary.open('wb') as output:
            with path.open('rb') as source, gzip.GzipFile(filename='', mode='wb',
                    fileobj=output, compresslevel=1, mtime=0) as destination:
                shutil.copyfileobj(source, destination, 1024*1024)
            output.flush()
            os.fsync(output.fileno())
        if unpacked_digest(temporary) != original or sha(path) != original:
            raise ValueError('Archive verification failed; original image retained')
        temporary.replace(packed)
    if sha(path) != original:
        raise ValueError('VM image changed; retain both artifacts for review')
    receipt = dict(original_name=path.name, original_sha256=original, original_bytes=size,
                   archive=packed.name, archive_sha256=sha(packed), archive_bytes=packed.stat().st_size,
                   method='gzip', roundtrip_verified=True)
    atomic(path.with_name(path.name + '.archive.json'), receipt)
    path.unlink()  # only after verified durable archive AND its receipt
    fsync_dir(path.parent)
    return receipt
