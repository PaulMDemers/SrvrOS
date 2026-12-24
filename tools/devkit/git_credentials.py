"""Supply an exact-URL HTTPS credential to an isolated SrvrOS test VM."""
from contextlib import contextmanager
import os
from pathlib import Path
import secrets
import tempfile

from .stage import ROOT, command


def record(url, username, password):
    """The SrvrOS HTTPS profile accepts three nonempty, printable lines."""
    fields = (url, username, password)
    if (not url.startswith("https://") or ":" in username or
            any(not field or any(not 33 <= ord(c) <= 126 for c in field) for field in fields)):
        raise ValueError("invalid HTTPS credential fields")
    data = ("\n".join(fields) + "\n").encode("ascii")
    if len(data) >= 2048:
        raise ValueError("oversized HTTPS credential")
    return data


@contextmanager
def credential_device(data):
    # Create only a random placeholder on disk. Patch an anonymous RAM copy
    # before QEMU opens it. The secret never appears on a command line.
    marker = secrets.token_bytes(len(data))
    with tempfile.TemporaryDirectory() as tmp:
        sdk = Path(tmp) / "sdk"
        sdk.mkdir()
        (sdk/"remote").write_bytes(marker)
        disk = sdk.parent/"placeholder.exfat"
        command(ROOT/"tools/mk_exfat_image.py", disk, "--sdk="+str(sdk))
        image = disk.read_bytes()
    pos = image.index(marker)
    if image.find(marker, pos + 1) != -1:
        raise RuntimeError("ambiguous credential marker")
    with os.fdopen(os.memfd_create("srvr-credential"), "w+b") as volume:
        volume.write(image)
        del image
        volume.seek(pos)
        volume.write(data)
        volume.flush()
        path = f"/proc/{os.getpid()}/fd/{volume.fileno()}"
        yield ["-drive", f"if=none,id=cred,file={path},format=raw,readonly=on",
               "-device", "virtio-blk-pci,drive=cred,disable-legacy=on"]
