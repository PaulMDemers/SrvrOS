"""Check guest-built UEFI USB disks or create an empty VM destination."""
import errno
import os
from pathlib import Path
import struct
import subprocess
import uuid
import zlib


def esp_extent(image):
    """Check both GPTs before using their EFI partition with mtools."""
    size = image.stat().st_size
    last = size//512-1
    with image.open("rb") as disk:
        def sectors(lba, count):
            disk.seek(lba*512)
            data = disk.read(count*512)
            if len(data) != count*512:
                raise ValueError("short disk read")
            return data

        def table(lba, alternate, entries):
            h = bytearray(sectors(lba, 1))
            magic, version, length, crc = struct.unpack_from("<8sIII", h)
            struct.pack_into("<I", h, 16, 0)
            if (magic != b"EFI PART" or version != 0x10000 or length != 92 or
                    crc != zlib.crc32(h[:length])):
                raise ValueError(f"invalid GPT header at {lba}")
            if struct.unpack_from("<4Q", h, 24) != (lba, alternate, 34, last-33):
                raise ValueError("incorrect GPT bounds")
            if struct.unpack_from("<QII", h, 72) != (entries, 128, 128):
                raise ValueError("incorrect GPT entry layout")
            parts = sectors(entries, 32)
            if struct.unpack_from("<I", h, 88)[0] != zlib.crc32(parts):
                raise ValueError("GPT array checksum")
            return h[56:72], parts

        mbr = sectors(0, 1)
        if (size%512 or mbr[510:] != bytes([0x55, 0xaa]) or mbr[450] != 0xee or
                struct.unpack_from("<II", mbr, 454) != (1,last)):
            raise ValueError("invalid protective MBR")
        guid, entries = table(1, last, 2)
        if (guid, entries) != table(last, 1, last-32):
            raise ValueError("GPT copies disagree")
        esp = uuid.UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b")
        start, end = struct.unpack_from("<QQ", entries, 32)
        if (entries[:16] != esp.bytes_le or any(entries[128:]) or
                not 34 <= start <= end <= last-33):
            raise ValueError("expected one EFI system partition")
        boot = sectors(start, 1)
        if (boot[82:90] != b"FAT32   " or boot[510:] != bytes([0x55, 0xaa]) or
                struct.unpack_from("<II", boot, 28) != (start, end-start+1) or
                boot != sectors(start+6, 1) or sectors(start+1, 1) != sectors(start+7, 1)):
            raise ValueError("invalid FAT32 metadata")
        reserved, copies = struct.unpack_from("<HB", boot, 14)
        length, = struct.unpack_from("<I", boot, 36)
        fat = start + reserved
        if (reserved < 9 or copies != 2 or not length or fat+2*length > end or
                sectors(fat, length) != sectors(fat+length, length)):
            raise ValueError("FAT copies missing or inconsistent")
        return start*512


def extract(image, boot):
    """Read the actual FAT directory and chains, without mounting the disk."""
    volume = f"{image}@@{esp_extent(image)}"
    boot.mkdir()
    for name in ("EFI/BOOT/BOOTX64.EFI", "boot/limine/limine.conf",
                 "boot/srvros.elf", "boot/initramfs.tar"):
        subprocess.run(["mcopy", "-i", volume, "::/"+name, boot/Path(name).name], check=True)


def verify(boot, disk):
    for name in ("BOOTX64.EFI", "limine.conf"):
        if (boot/name).read_bytes() != disk.read("sdk/system/"+name):
            raise RuntimeError("wrong USB file "+name)
    print("Verified both GPTs, FAT32 metadata and guest-built EFI application", flush=True)


def check_gap(disk, end):
    """Check allocated bytes, skipping zero-filled holes on large VM disks."""
    pos = disk.tell()
    while pos < end:
        if hasattr(os, "SEEK_DATA"):
            try:
                pos = min(end, os.lseek(disk.fileno(), pos, os.SEEK_DATA))
            except OSError as err:
                if err.errno == errno.ENXIO:
                    pos = end
                elif err.errno not in (errno.EINVAL, errno.ENOTSUP):
                    raise
        disk.seek(pos)
        n = min(1 << 20, end-pos)
        if disk.read(n) != bytes(n):
            raise RuntimeError("write outside the image and backup GPT")
        pos += n


def verify_written(source, target):
    """Allow only the protective MBR and GPT header changes for a larger disk."""
    if esp_extent(source) != esp_extent(target):
        raise RuntimeError("EFI partition moved")
    sectors = target.stat().st_size // 512
    size = source.stat().st_size
    if sectors*512 < size:
        raise RuntimeError("short destination")
    with source.open("rb") as parent, target.open("rb", buffering=0) as child:
        mbr = bytearray(parent.read(512))
        struct.pack_into("<I", mbr, 458, sectors-1)
        if child.read(512) != mbr:
            raise RuntimeError("wrong protective MBR")

        def header(backup):
            original = bytearray(parent.read(512))
            struct.pack_into("<Q", original, 24 if backup else 32, sectors-1)
            struct.pack_into("<Q", original, 48, sectors-34)
            if backup:
                struct.pack_into("<Q", original, 72, sectors-33)
            struct.pack_into("<I", original, 16, 0)
            struct.pack_into("<I", original, 16, zlib.crc32(original[:92]))
            if child.read(512) != original:
                raise RuntimeError("unexpected relocated GPT header")

        header(False)
        remaining = size - 35*512
        while remaining:
            n = min(1 << 20, remaining)
            if child.read(n) != parent.read(n):
                raise RuntimeError("USB payload differs from the source build")
            remaining -= n
        # The target was a sparse, zero-filled disk. The gap must stay blank.
        check_gap(child, (sectors-33)*512)
        if child.read(32*512) != parent.read(32*512):
            raise RuntimeError("wrong backup partition entries")
        header(True)


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description="Check the boot image and create a new empty second stick")
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    args = parser.parse_args()
    if "," in str(args.source) or "," in str(args.target) or not args.source.is_file():
        parser.error("use regular image paths without commas and an existing source")
    esp_extent(args.source)
    try:
        with args.target.open("xb") as blank:
            blank.truncate(256 << 20)
    except FileExistsError:
        parser.error(f"{args.target} already exists. Set SELFHOST_USB_BLANK to a new file.")
