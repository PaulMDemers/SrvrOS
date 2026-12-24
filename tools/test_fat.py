"""Build disposable FAT images with independent tools. No loop devices."""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess
import tempfile

from exfat_test_image import ExfatFixture


def run(*args):
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL)


def create(image, bits):
    with image.open("wb") as stream:
        stream.truncate({12: 1440, 16: 16384, 32: 40960}[bits] * 1024)
    run("mkfs.fat", "-F", str(bits), "-s", "2" if bits == 16 else "1", image)
    payload = image.parent / "payload"
    payload.write_bytes(bytes((17 * i + 3) & 255 for i in range(9001)))
    run("mcopy", "-i", image, payload, "::DATA.BIN")
    run("mmd", "-i", image, "::NEST")
    payload.write_bytes(b"nested")
    run("mcopy", "-i", image, payload, "::NEST/Long File Name.txt")
    payload.write_bytes(b"")
    run("mcopy", "-i", image, payload, "::NEST/Empty File.txt")
    run("fsck.fat", "-n", image)


def check(driver, image, bits, other):
    name = f"fat{bits}"
    data = bytearray(image.read_bytes())
    sector, spc, reserved, copies, roots = struct.unpack_from("<HBHBH", data, 11)
    table = struct.unpack_from("<H", data, 22)[0] or struct.unpack_from("<I", data, 36)[0]
    start = (reserved + copies * table) * sector
    base = start + ((roots * 32 + sector - 1) // sector) * sector
    file_entry = data.index(b"DATA    BIN", start)
    first = struct.unpack_from("<H", data, file_entry + 26)[0]
    unit = sector * spc
    assert copies == 2

    def link(c, value, count=copies):
        for t in range(count):
            at = (reserved + t * table) * sector + c * bits // 8
            if bits == 12:
                current = struct.unpack_from("<H", data, at)[0]
                shift = 4 * (c % 2)
                value16 = (current & ~(4095 << shift)) | (value << shift)
                struct.pack_into("<H", data, at, value16)
            else:
                struct.pack_into("<H" if bits == 16 else "<I", data, at, value)

    def exercise(case, result="reject"):
        image.write_bytes(data)
        before = hashlib.sha256(data).digest()
        subprocess.run([driver, image, name, result, other], check=True)
        assert hashlib.sha256(image.read_bytes()).digest() == before, case
        print(name, case, "PASS", flush=True)

    exercise("ordinary", "read")
    if bits == 12:
        total = struct.unpack_from("<H", data, 19)[0]
        struct.pack_into("<I", data, 32, total)
        exercise("matching-sector-counts", "read")
        struct.pack_into("<I", data, 32, total + 1)
        exercise("conflicting-sector-counts", "readonly")
        struct.pack_into("<I", data, 32, 0)
    if bits in (12, 32):
        link(341, (1 << min(bits, 28)) - 1)
        exercise("lost-cluster", "readonly")
        link(341, 0)
    # Move the second cluster to a free cluster well beyond the file.
    # FAT12 entry 341 straddles a 512-byte sector.
    moved = 341
    src, dst = base + (first - 1) * unit, base + (moved - 2) * unit
    data[dst:dst + unit] = data[src:src + unit]
    link(first, moved)
    link(moved, first + 2)
    link(first + 1, 0)
    exercise("fragmented", "read")
    run("fsck.fat", "-n", image)
    link(first, first, 1)
    exercise("mirrors-disagree")
    link(first, first)
    exercise("cycle")
    link(first, 0)
    exercise("free-link")
    link(first, (1 << min(bits, 28)) - 1)
    exercise("short-chain")
    link(first, moved)
    directory = data.index(b"NEST       ", start)
    old = data[directory + 26:directory + 28]
    struct.pack_into("<H", data, directory + 26, first)
    exercise("directory-crosslink")
    data[directory + 26:directory + 28] = old
    data[13] = 0
    exercise("invalid-unit")
    data[13] = spc
    struct.pack_into("<H", data, 19, 0)
    struct.pack_into("<I", data, 32, 0xffffffff)
    exercise("oversized-volume")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="srvros-fat-") as temp:
        root = Path(temp)
        other = root / "existing.exfat"
        with other.open("wb") as stream:
            stream.truncate(32 * 1024 * 1024)
        run("mkfs.exfat", other)
        exfat = ExfatFixture(other.read_bytes())
        exfat.add_directory_file("pair", "anchor", b"existing")
        other.write_bytes(exfat.data)
        for bits in (12, 16, 32):
            image = root / f"card{bits}.img"
            create(image, bits)
            check(args.driver, image, bits, other)


if __name__ == "__main__":
    main()
