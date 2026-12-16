"""Create a new FAT image with a reserved SrvrOS metadata journal."""
import argparse
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib


def create_image(path, bits, kib):
    path = Path(path)
    if bits not in (12, 16, 32) or kib <= 0:
        raise ValueError("invalid FAT type or size")
    # Keep the formatter isolated from the requested destination. Link the
    # finished regular file only if the destination does not already exist.
    with tempfile.TemporaryDirectory(dir=path.parent) as folder:
        image = Path(folder) / "new.img"
        subprocess.run(["mkfs.fat", "-C", "-F", str(bits), "-S", "512", "-R", "256",
                        str(image), str(kib)], check=True, stdout=subprocess.DEVNULL)
        with image.open("r+b") as f:
            boot = bytearray(f.read(512))
            sector, spc, reserved, copies, roots = struct.unpack_from("<HBHBH", boot, 11)
            total = int.from_bytes(boot[19:21], "little") or int.from_bytes(boot[32:36], "little")
            table = int.from_bytes(boot[22:24], "little") or int.from_bytes(boot[36:40], "little")
            clusters = (total - reserved - copies * table - (roots + 15) // 16) // spc
            width = 12 if clusters < 4085 else 16 if clusters < 65525 else 32
            if (width != bits or sector != 512 or reserved < 256 or copies != 2 or
                    clusters + 1 >= (1 << min(bits, 28)) - 16 or table > 32768):
                raise ValueError("unsupported FAT geometry, choose a different image size")
            if bits == 32 and struct.unpack_from("<HH", boot, 48) != (1, 6):
                raise ValueError("unexpected FAT32 FSInfo or backup location")
            f.seek(8*512)
            if any(f.read(248*512)):
                raise ValueError("formatter used the requested journal area")
            boot[3:11] = b"SRVRJ001"
            for number in ((0, 6) if bits == 32 else (0,)):
                f.seek(number * 512)
                f.write(boot)
            descriptor = b"SRVRJ001" + struct.pack("<I", zlib.crc32(boot))
            f.seek(8*512)
            f.write(descriptor + struct.pack("<I", zlib.crc32(descriptor)))
            f.flush()
            os.fsync(f.fileno())
        subprocess.run(["fsck.fat", "-n", str(image)], check=True, stdout=subprocess.DEVNULL)
        os.link(image, path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("--fat", choices=(12, 16, 32), type=int, required=True)
    parser.add_argument("--kib", type=int, required=True, help="size in KiB")
    args = parser.parse_args()
    create_image(args.image, args.fat, args.kib)
