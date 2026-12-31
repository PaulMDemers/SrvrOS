"""Publish a checked offline exFAT image without overwriting either input or output."""
from contextlib import contextmanager
import os
from pathlib import Path
import stat
import subprocess
import tempfile

DRIVER = Path(__file__).resolve().parents[1] / 'build/tests/exfat-driver'
UNDO_GUID = b'SrvrOS-undo-v001'


def check(command, required):
    result = subprocess.run(command, capture_output=True, text=True, env=dict(os.environ, LC_ALL='C'))
    output = result.stdout + result.stderr
    if result.returncode or required not in output or 'ERROR' in output or 'corrupted' in output:
        raise ValueError(f'Validation failed for {command[0]}: {output[-512:]}')


@contextmanager
def candidate(source, output):
    source = Path(source)
    output = Path(output).absolute()
    if not stat.S_ISREG(source.lstat().st_mode):
        raise ValueError('Input must be a regular image, never a device or symlink')
    if os.path.lexists(output):
        raise ValueError('Output already exists')
    with os.fdopen(os.open(source, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), 'rb') as src, \
            tempfile.TemporaryDirectory(dir=output.parent) as directory:
        if not stat.S_ISREG(os.fstat(src.fileno()).st_mode):
            raise ValueError('Input changed type')
        work = Path(directory) / 'candidate.exfat'
        with work.open('x+b') as dst:
            os.fchmod(dst.fileno(), 0o600)
            yield src, dst, work
            dst.flush()
            os.fsync(dst.fileno())
        # The candidate is complete. A concurrent creator must not be replaced.
        os.link(work, output)
        parent = os.open(output.parent, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(parent)
        finally:
            os.close(parent)
