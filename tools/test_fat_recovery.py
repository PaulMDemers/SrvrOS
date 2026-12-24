"""Exercise commit and replay with disposable journaled FAT images."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

from mk_journal_fat import create_image
from test_fat import run


def fixture(image, bits, ordinary=False, sector=512, copies=2):
    kib = {12: 1440, 16: 16384, 32: 40960}[bits]
    if (sector, copies) != (512, 2):
        assert ordinary
        kib = {12: 2048, 16: 8192, 32: 69632}[bits]*sector//1024
        run("mkfs.fat", "-C", "-F", str(bits), "-f", str(copies), "-S", str(sector),
            "-s", "1", str(image), str(kib))
    elif ordinary:
        run("mkfs.fat", "-C", "-F", str(bits), str(image), str(kib))
    else:
        create_image(image, bits, kib)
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


def locator(image):
    with image.open("rb") as f:
        b = f.read(512)
    if b[3:11] == b"SRVRJ001":
        return 9 * 512
    sector = int.from_bytes(b[11:13], "little")
    spc = b[13]
    total = int.from_bytes(b[19:21], "little") or int.from_bytes(b[32:36], "little")
    size = int.from_bytes(b[22:24], "little") or int.from_bytes(b[36:40], "little")
    roots = int.from_bytes(b[17:19], "little")*32
    data = int.from_bytes(b[14:16], "little") + b[16]*size + (roots+sector-1)//sector
    return sector * (data + ((total-data)//spc-1)*spc)


def scratch_corruptions(pending, marker, sector):
    index = struct.unpack_from("<I", pending, marker+28)[0]*sector
    for offset in (marker+16, marker+28, marker+sector-1, index, index+sector, index+2*sector-1):
        bad = bytearray(pending)
        bad[offset] ^= 1
        yield bad
    # CRC-consistent redirected extent into the boot sector.
    bad = bytearray(pending)
    for h in (marker, marker+sector//2):
        struct.pack_into("<I", bad, h+28, 0)
        struct.pack_into("<I", bad, h+252, zlib.crc32(bad[h:h+252]))
    yield bad


def check_space(driver, folder, bits):
    image = folder / f"busy{bits}.img"
    fixture(image, bits, True)
    last = locator(image)
    with image.open("rb") as f:
        b = f.read(512)
    unit = b[13]*512
    payload = folder / "payload"
    sentinel = b"SRVRC002" + b"G"*(unit-8)
    payload.write_bytes(sentinel)
    for i in range(36):
        run("mcopy", "-i", image, payload, f"::H{i:02d}.BIN")
    # Count free clusters independently, then occupy the entire tail.
    reserved = int.from_bytes(b[14:16], "little")
    size = int.from_bytes(b[22:24], "little") or int.from_bytes(b[36:40], "little")
    data = reserved + b[16]*size + (int.from_bytes(b[17:19], "little")+15)//16
    with image.open("rb") as f:
        f.seek(reserved*512)
        table = f.read(size*512)

    def link(c):
        at, shift = divmod(c*bits, 8)
        return (int.from_bytes(table[at:at+4], "little") >> shift) & ((1 << min(bits, 28))-1)

    free = sum(link(c) == 0 for c in range(2, 3+(last-data*512)//unit))
    filler = folder / "filler"
    with filler.open("wb") as f:
        f.truncate((free-2)*unit)
    run("mcopy", "-i", image, filler, "::FILL.BIN")
    for name in ("SLOT", "LAST"):
        run("mcopy", "-i", image, payload, f"::{name}.BIN")
    run("fsck.fat", "-n", image)

    def attempt(mode, fault="none", at=0, status=0):
        result = subprocess.run([driver, image, f"fat{bits}", mode, "replace", fault, str(at)],
                                stdout=subprocess.PIPE)
        assert result.returncode == status, (bits, mode, result.returncode)
        return result.stdout.strip()

    original = image.read_bytes()
    assert original[last:last+unit] == sentinel
    attempt("full")
    assert image.read_bytes() == original and attempt("read") == b"0 0 0"
    # Even with free body space, no available locator means no commit.
    run("mdel", "-i", image, *(f"::H{i:02d}.BIN" for i in range(0, 36, 2)))
    original = image.read_bytes()
    attempt("full")
    assert image.read_bytes() == original
    # Leave isolated holes and just the second-to-last locator available.
    run("mdel", "-i", image, "::SLOT.BIN")
    attempt("txn", "flush-cut", 2, 78)
    pending = image.read_bytes()
    assert pending[last-unit:last-unit+8] == b"SRVRC002"
    assert struct.unpack_from("<I", pending, last-unit+24)[0] > 1
    assert attempt("read") == b"0 0 1" and image.read_bytes() == pending
    # A checksummed extent directed into an occupied cluster must fail closed.
    damaged = bytearray(pending)
    for h in (last-unit, last-unit+256):
        runs = struct.unpack_from("<I", damaged, h+24)[0]
        struct.pack_into("<I", damaged, h+28+8*(runs-1), last//512)
        struct.pack_into("<I", damaged, h+252, zlib.crc32(damaged[h:h+252]))
    image.write_bytes(damaged)
    attempt("reject")
    assert image.read_bytes() == damaged
    image.write_bytes(pending)
    attempt("recover")
    assert attempt("recover") == b"0 0 1"
    assert subprocess.check_output(["mtype", "-i", image, "::LAST.BIN"]) == sentinel
    assert not any(subprocess.check_output(["mtype", "-i", image, "::FILL.BIN"]))
    run("mdel", "-i", image, "::LAST.BIN")
    assert attempt("read") == b"0 0 1"
    run("fsck.fat", "-n", image)
    print(f"fat{bits} full disk, alternate locator and fragmented journal PASS", flush=True)


def check(driver, folder, bits, ordinary, sector=512, copies=2):
    label = "ordinary" if ordinary else "reserved"
    extended = (sector, copies) != (512, 2)
    if extended:
        label = f"{sector}B-{copies}fat"
    image = folder / f"fat{bits}-{label}.img"
    fixture(image, bits, ordinary, sector, copies)
    position = locator(image)
    # Leave five slots after the two dot entries, the two-slot directory
    # and three-slot file. A 255-byte move now has to extend every variant.
    with image.open("rb") as f:
        slots = f.read(14)[13] * sector//32
    empty = folder / "empty"
    empty.write_bytes(b"")
    for i in range(slots-12):
        run("mcopy", "-i", image, empty, f"::NEST/X{i:06d}")
    # Home sectors and journal body are near the beginning of the
    # fixture. An ordinary image also uses the last cluster as locator.
    prefix = min(image.stat().st_size, (1024 if bits==32 else 256)*1024)
    marker = min(prefix, position)
    def snapshot():
        with image.open("rb") as f:
            data = f.read(prefix)
            if position >= prefix:
                f.seek(position)
                data += f.read(sector)
            return data

    def restore(data):
        with image.open("r+b") as f:
            f.write(data[:prefix])
            if position >= prefix:
                f.seek(position)
                f.write(data[prefix:])

    baseline = snapshot()

    def attempt(mode, fault="none", at=0, status=0, block=sector):
        result = subprocess.run([driver, image, f"fat{bits}", mode, op, fault, str(at), str(block)],
                                stdout=subprocess.PIPE)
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
        assert not any(clean[marker:marker+sector])
        assert attempt("recover") == (0, 0, recovered)
        assert snapshot() == clean
        run("fsck.fat", "-n", image)
        return writes, flushes, recovered

    op = "replace"
    if extended:
        # A device block must not straddle logical sectors.
        attempt("reject", block=sector*2)
        assert snapshot() == baseline
        if bits == 32:
            # A real single FAT may select table zero explicitly. A pair
            # with mirroring disabled must never become a single-FAT writer.
            selected = bytearray(baseline)
            for boot in (0, 6*sector):
                struct.pack_into("<H", selected, boot+40, 0x80)
            restore(selected)
            attempt("txn" if copies == 1 else "reject")
            if copies == 1:
                assert verify() == (0, 0, 1)
            else:
                assert snapshot() == selected
            restore(baseline)
            if sector > 512:
                damaged = bytearray(baseline)
                damaged[7*sector-1] ^= 1
                restore(damaged)
                attempt("reject")
                assert snapshot() == damaged
                restore(baseline)

    operations = ("replace", "rename", "growth", "move", "write", "mkdir", "delete")
    if extended and (sector, copies) != (4096, 1):
        operations = ("replace", "growth")
    for op in operations:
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
            if pending is None and any(interrupted[marker:marker+sector]):
                pending = interrupted
            _, _, committed = verify()
            if committed:
                assert snapshot() == complete, (bits, op, fault, at)
            else:
                assert not any(interrupted[marker:marker+sector])
            count += 1
        assert pending is not None
        restore(pending)
        if bits in (12, 32):
            assert attempt("pending-usb") == (0, 0, 1) and snapshot() == pending
        rw, rf, committed = verify()
        assert committed and rw and rf
        for fault, at, status in boundaries(rw, rf):
            restore(pending)
            attempt("recover", fault, at, status)
            assert verify()[2] and snapshot() == complete
            count += 1
        if op == "replace" and sector > 512:
            # Either 512-byte block containing a marker copy can survive.
            # Replay on a smaller device block size than the original writer.
            for offset in (0, sector//2):
                mixed = bytearray(pending)
                mixed[marker+offset:marker+offset+512] = bytes(512)
                restore(mixed)
                assert attempt("read", block=512) == (0, 0, 1) and snapshot() == mixed
                assert attempt("recover", block=512)[2] and snapshot() == complete
                count += 1
        if op == "replace":
            for damaged in (scratch_corruptions(pending, marker, sector) if ordinary else corruptions(pending)):
                restore(damaged)
                attempt("reject")
                assert snapshot() == damaged
        print(f"fat{bits} {label} {op}: {count} interruption and replay cases PASS", flush=True)
    with image.open("rb") as f:
        f.seek(prefix)
        while chunk := f.read(1024*1024):
            assert chunk.count(0) == len(chunk)
    image.unlink()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="srvros-journal-") as tmp:
        for ordinary in (True, False):
            for width in (12, 16, 32):
                check(args.driver, Path(tmp), width, ordinary)
                if ordinary:
                    check_space(args.driver, Path(tmp), width)
        for sector in (512, 1024, 2048, 4096):
            for copies in (1, 2):
                if (sector, copies) != (512, 2):
                    for width in (12, 16, 32):
                        check(args.driver, Path(tmp), width, True, sector, copies)
