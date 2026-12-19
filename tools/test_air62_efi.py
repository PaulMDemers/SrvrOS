"""Exercise the native EFI trial through the real FAT32 and VFS code."""
from pathlib import Path
import mmap
import os
import subprocess
import sys
import tempfile

from air62_ssd_probe import EFI_NAMES, efi_reference


def run(*args):
    subprocess.run(args, check=True)


def exercise(driver):
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        image = root / "esp.img"
        with image.open("wb") as stream:
            stream.truncate(300 * 1024 * 1024)
        run("mkfs.fat", "-F", "32", image)
        ubuntu = root / "EFI" / "ubuntu"
        ubuntu.mkdir(parents=True)
        for i, name in enumerate(EFI_NAMES):
            (ubuntu / name).write_bytes(bytes([i]) * (99 + i * 65537))
        run("mcopy", "-s", "-i", image, root / "EFI", "::/")
        expected = [f"{f['name']} {f['size']} {f['sha256']}" for f in efi_reference(ubuntu)]
        output = subprocess.check_output([driver, image, "pass"], text=True)
        assert output.splitlines() == expected * 2
        # Inject a read failure in the final file, after four successful reads.
        with image.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
            offset = data.find((ubuntu / EFI_NAMES[-1]).read_bytes())
        assert offset > 0 and offset % 512 == 0
        partial = subprocess.check_output([driver, image, "fail"], text=True,
                                          env=dict(os.environ, SRVROS_FAIL_READ_OFFSET=str(offset)))
        assert partial.splitlines() == expected[:-1] * 2
        run("mcopy", "-i", image, ubuntu / "grub.cfg", "::/EFI/ubuntu/extra")
        run(driver, image, "fail")
        run("mdel", "-i", image, "::/EFI/ubuntu/extra", "::/EFI/ubuntu/shimx64.efi")
        run(driver, image, "fail")
        run("mcopy", "-i", image, ubuntu / "shimx64.efi", "::/EFI/ubuntu/")
        run(driver, image, "pass")
        with image.open("r+b") as stream:
            stream.truncate(8192)
        run(driver, image, "fail")
    print("Air6,2 EFI FAT32 mount, enumeration, read-only admission and cleanup passed")


if __name__ == "__main__":
    exercise(sys.argv[1])
