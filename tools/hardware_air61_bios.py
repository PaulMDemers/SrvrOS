"""Collect the local Air6,1 BIOS through its read-only MTD character device."""

import hashlib
import os
from pathlib import Path
import stat

BIOS_SIZE = 8 * 1024 * 1024
READ_CHUNK = 128 * 1024
BIOS_DEVICE = Path("/dev/mtd0ro")
MTD_INFO = Path("/sys/class/mtd/mtd0")


def read_exact(stream):
    data = bytearray()
    while len(data) < BIOS_SIZE:
        chunk = stream.read(min(READ_CHUNK, BIOS_SIZE - len(data)))
        if not chunk:
            raise ValueError("Short Air6,1 BIOS read")
        data.extend(chunk)
    if stream.read(1):
        raise ValueError("Air6,1 BIOS device exceeds its expected size")
    return data


def read_bios():
    if Path("/sys/class/dmi/id/product_name").read_text().strip() != "MacBookAir6,1":
        raise ValueError("Air6,1 BIOS snapshot requires the local MacBookAir6,1")
    if ((MTD_INFO / "name").read_text().strip() != "BIOS" or
            int((MTD_INFO / "size").read_text().strip()) != BIOS_SIZE or
            (MTD_INFO / "dev").read_text().strip() != "90:0"):
        raise ValueError("Unexpected Air6,1 BIOS MTD geometry")
    flags = os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW
    with os.fdopen(os.open(BIOS_DEVICE, flags), "rb", buffering=0) as stream:
        device = os.fstat(stream.fileno())
        if not stat.S_ISCHR(device.st_mode) or device.st_rdev != os.makedev(90, 1):
            raise ValueError("Device is not the read-only BIOS MTD endpoint")
        return read_exact(stream)


def archive_bios(path, data, owner):
    if len(data) != BIOS_SIZE:
        raise ValueError("Unexpected Air6,1 BIOS snapshot length")
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_CLOEXEC
    with os.fdopen(os.open(path, flags, 0o600), "wb") as stream:
        stream.write(data)
        stream.flush()
        os.fsync(stream.fileno())
        os.fchown(stream.fileno(), owner, -1)
    return {"device": str(BIOS_DEVICE), "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
