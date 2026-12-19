"""Exercise explicit optical mounts with a real, disposable ISO image."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile


def check(driver, folder):
    tree = folder/"tree"
    (tree/"SUB").mkdir(parents=True)
    (tree/"HELLO.TXT").write_bytes(b"hello")
    (tree/"SUB"/"EMPTY").touch()
    (tree/"SUB"/"DATA.BIN").write_bytes(bytes(i & 255 for i in range(9001)))
    disk = folder/"data.iso"
    subprocess.run(["xorriso", "-as", "mkisofs", "-quiet", "-o", disk, tree], check=True)
    original = disk.read_bytes()

    def run(mode):
        before = disk.read_bytes()
        subprocess.run([driver, disk, mode, "2048", "iso9660"], check=True)
        assert disk.read_bytes() == before

    run("read")
    pvd = 16*2048
    root = struct.unpack_from("<I", original, pvd+158)[0]*2048
    for at in (pvd+1, pvd+84, pvd+128, pvd+158, root, root+2, root+25, root+32, root+33):
        damaged = bytearray(original)
        damaged[at] ^= 128
        disk.write_bytes(damaged)
        run("reject")
    child = original.index(b"SUB", root+68, root+2048)-33
    assert original[child+25] & 2
    sub = struct.unpack_from("<I", original, child+2)[0]*2048
    # Reject a directory cycle and a mismatched parent even when both
    # byte orders agree on the out-of-place directory address.
    for record, block in ((child, root//2048), (sub+original[sub], sub//2048)):
        damaged = bytearray(original)
        struct.pack_into("<I", damaged, record+2, block)
        struct.pack_into(">I", damaged, record+6, block)
        disk.write_bytes(damaged)
        run("reject")
    print("ISO 9660 primary tree, stream, read-only policy and malformed records PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    with tempfile.TemporaryDirectory() as tmp:
        check(parser.parse_args().driver, Path(tmp))
