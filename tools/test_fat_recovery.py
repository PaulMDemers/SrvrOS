"""Exercise commit and replay with disposable journaled FAT images."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

from mk_journal_fat import create_image
from test_fat import run


def fixture(image, bits):
    create_image(image, bits, {12: 1440, 16: 16384, 32: 40960}[bits])
    data = image.parent / "payload"
    for directory in ("NEST", "Source tree", "NEST/Empty tree"):
        run("mmd", "-i", image, "::" + directory)
    for name, value in [("Original long file.txt", b"source contents"),
                        ("Source tree/Child.txt", b"source contents"),
                        ("NEST/Existing target.txt", b"old"), ("ANCHOR.TXT", b"anchor")]:
        data.write_bytes(value)
        run("mcopy", "-i", image, data, "::" + name)
    run("fsck.fat", "-n", image)


def boundaries(writes, flushes):
    for name, count, status in (("cut", writes, 77), ("flush-cut", flushes, 78),
                                ("tear", writes, 79), ("write", writes, 0), ("flush", flushes, 0)):
        for at in range(1, count+1):
            yield name, at, status


def corruptions(pending):
    # All offsets are relative to the disposable 512-byte-sector fixture.
    for at in [3, 8*512+12, 9*512+16, 10*512, 11*512, 12*512]:
        damaged = bytearray(pending)
        damaged[at] ^= 1
        yield damaged
    # Forge a checksum-consistent record pointing to a live data sector.
    # Only sectors actually consumed by the metadata walk may be replayed.
    bad = bytearray(pending)
    first = bad.index(b"anchor", 256*512) // 512
    struct.pack_into("<I", bad, 10*512, first)
    bad[11*512:12*512] = bad[first*512:(first+1)*512]
    bad[12*512:13*512] = bytes(512)
    identity, count = struct.unpack_from("<II", bad, 9*512+8)
    digest = zlib.crc32(bad[10*512:(11+2*count)*512], identity)
    for h in [9*512, 9*512+256]:
        struct.pack_into("<I", bad, h+16, digest)
        struct.pack_into("<I", bad, h+20, zlib.crc32(bad[h:h+20]))
    yield bad


def check(driver, folder, bits):
    image = folder / f"fat{bits}.img"
    fixture(image, bits)
    # Leave five slots after the two dot entries, the two-slot directory
    # and three-slot file. A 255-byte move now has to extend every variant.
    with image.open("rb") as f:
        slots = f.read(14)[13] * 16
    empty = folder / "empty"
    empty.write_bytes(b"")
    for i in range(slots-12):
        run("mcopy", "-i", image, empty, f"::NEST/X{i:06d}")
    # The allocation tables and these small fixtures fit in the first 2 MiB.
    # Restore just that prefix between runs and verify the untouched tail.
    with image.open("rb") as f:
        baseline = f.read(2*1024*1024)
        assert not any(f.read())

    def restore(data):
        with image.open("r+b") as f:
            f.write(data)

    def snapshot():
        with image.open("rb") as f:
            return f.read(len(baseline))

    def attempt(mode, fault="none", at=0, status=0):
        result = subprocess.run([driver, image, f"fat{bits}", mode, op, fault, str(at)], stdout=subprocess.PIPE)
        assert result.returncode == status, (bits, op, mode, fault, at, result.returncode)
        if not status:
            return tuple(map(int, result.stdout.split()))

    def verify():
        old = snapshot()
        _, _, visible = attempt("read")
        assert snapshot() == old
        writes, flushes, recovered = attempt("recover")
        assert visible == recovered
        clean = snapshot()
        assert not any(clean[9*512:10*512])
        assert attempt("recover") == (0, 0, recovered)
        assert snapshot() == clean
        run("fsck.fat", "-n", image)
        return writes, flushes, recovered

    for op in ("replace", "rename", "growth", "move", "write", "mkdir", "delete"):
        restore(baseline)
        writes, flushes, _ = attempt("txn")
        assert verify() == (0, 0, 1)
        complete = snapshot()
        count = 0
        pending = None
        for fault, at, status in boundaries(writes, flushes):
            restore(baseline)
            attempt("txn", fault, at, status)
            interrupted = snapshot()
            if pending is None and any(interrupted[9*512:10*512]):
                pending = interrupted
            _, _, committed = verify()
            if committed:
                assert snapshot() == complete, (bits, op, fault, at)
            else:
                assert not any(interrupted[9*512:10*512])
            count += 1
        assert pending is not None
        restore(pending)
        rw, rf, committed = verify()
        assert committed and rw and rf
        for fault, at, status in boundaries(rw, rf):
            restore(pending)
            attempt("recover", fault, at, status)
            assert verify()[2] and snapshot() == complete
            count += 1
        if op == "replace":
            for damaged in corruptions(pending):
                restore(damaged)
                attempt("reject")
                assert snapshot() == damaged
        print(f"fat{bits} {op}: {count} interruption and replay cases PASS", flush=True)
    with image.open("rb") as f:
        f.seek(len(baseline))
        assert not any(f.read())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="srvros-journal-") as tmp:
        for width in (12, 16, 32):
            check(args.driver, Path(tmp), width)
