"""Synthetic recovery tests. The optional flashrom run only uses its dummy backend."""
from hashlib import sha256
from pathlib import Path
from struct import iter_unpack, pack_into
import subprocess
import sys
import tempfile
import unittest

from air72_recovery import BOARD, SIZE, archive, compare, inspect


def fixture():
    # Synthetic, deliberately unbootable. No real unit or donor data.
    image = bytearray(b"\xff"*SIZE)
    pack_into("<II", image, 16, 0x0ff0a55a, 0x040002)
    image[32] = 4
    pack_into("<5I", image, 64, 0, 0x07ff0200, 0x01ff0001, 0xfff, 0xfff)
    image[0x1010:0x1014] = b"$FPT"
    image[0x1200:0x1204] = b"$MN2"
    fv = bytearray(72)
    pack_into("<Q4sIHH", fv, 32, 0x10000, b"_FVH", 0, 72, 0)
    fv[55] = 2
    pack_into("<II", fv, 56, 16, 4096)
    pack_into("<H", fv, 50, -sum(v for v, in iter_unpack("<H", fv)) & 65535)
    image[0x200000:0x200048] = fv
    image[0x200100:0x200100+len(BOARD)] = BOARD.encode()
    image[-16:] = b"TEST ONLY NO ROM"
    return image


class Recovery(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.paths = [self.root/f"read{i}" for i in range(3)]
        self.image = fixture()
        self.target = self.root/"private"

    def test_archive(self):
        for path in self.paths:
            path.write_bytes(self.image)
        result = archive(self.paths, self.target)
        self.assertEqual(result["regions"]["bios"], (0x200000, SIZE))
        self.assertEqual(result["visible_markers"], [BOARD])
        archive_path = self.target/"original.bin"
        self.assertEqual(archive_path.stat().st_mode & 0o077, 0)
        compare([archive_path, self.paths[0]], result["sha256"])
        with self.assertRaises(FileExistsError):
            archive(self.paths, self.target)
        with self.assertRaisesRegex(ValueError, "digest"):
            compare([archive_path, self.paths[0]], "0"*64)

    def test_descriptor_and_volumes(self):
        for start, data in [(16, b"bad!"), (32, b"\x05"), (22, b"\xff"),
                            (68, b"\x01\x00"), (70, b"\xff\x08"), (72, b"\xff\x0f"),
                            (0x1010, b"bad!"), (0x1200, b"bad!"), (0x200032, b"\0\0"),
                            (SIZE-16, b"\xff"*16)]:
            with self.subTest(start=start):
                broken = self.image.copy()
                broken[start:start+len(data)] = data
                with self.assertRaises(ValueError):
                    inspect(broken)
        for data in [bytes(SIZE), b"\xff"*SIZE, self.image[:-1]]:
            with self.assertRaises(ValueError):
                inspect(data)

    def test_bad_captures(self):
        first, second, third = self.paths
        first.write_bytes(self.image)
        second.hardlink_to(first)
        with self.assertRaisesRegex(ValueError, "same file"):
            archive(self.paths, self.target)
        second.unlink()
        second.symlink_to(first)
        with self.assertRaisesRegex(ValueError, "regular"):
            archive(self.paths, self.target)
        second.unlink()
        second.write_bytes(self.image)
        self.image[0x1600] ^= 1
        third.write_bytes(self.image)
        with self.assertRaisesRegex(ValueError, "comparison"):
            archive(self.paths, self.target)
        self.image[0x200100] = 0
        for path in self.paths:
            path.write_bytes(self.image)
        with self.assertRaisesRegex(ValueError, "identifier"):
            archive(self.paths, self.target)
        self.assertFalse(self.target.exists())


def rehearsal(executable):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        # Both the programmer and its backing file are fixed, never user options.
        def dummy(*args):
            proc = subprocess.run([executable, "-p",
                                   f"dummy:emulate=VARIABLE_SIZE,size={SIZE},image=chip.bin",
                                   *args], cwd=root, capture_output=True, text=True, timeout=90)
            if proc.returncode:
                raise RuntimeError((proc.stdout+proc.stderr)[-800:])

        image = fixture()
        (root/"chip.bin").write_bytes(image)
        reads = [root/f"dump{i}.bin" for i in range(3)]
        for path in reads:
            dummy("-r", path.name)
        dest = root/"private"
        digest = archive(reads, dest)["sha256"]
        if digest != sha256(image).hexdigest():
            raise ValueError("dummy capture mismatch")
        # Simulate loss of the descriptor, ME bytes, and reset sector.
        for offset in (0, 4096, SIZE-4096):
            image[offset:offset+4096] = bytes(4096)
        (root/"chip.bin").write_bytes(image)
        dummy("-r", "damaged.bin")
        try:
            compare([dest/"original.bin", root/"damaged.bin"], digest)
        except ValueError as err:
            if "full-chip comparison failed" not in str(err):
                raise
        else:
            raise ValueError("missed simulated damage")
        dummy("-w", "private/original.bin")
        dummy("-v", "private/original.bin")
        dummy("-r", "fresh.bin")
        compare([dest/"original.bin", root/"fresh.bin"], digest)
        print("PASS dummy 8 MiB SPI capture, damage detection, restore, verify and fresh read")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--dummy":
        rehearsal(sys.argv[2])
    else:
        unittest.main()
