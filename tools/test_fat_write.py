"""Independent FAT readback and whole-write/flush interruption tests."""
from pathlib import Path
import argparse
import subprocess
import tempfile

from test_fat import create, run


def read(image, path):
    return subprocess.check_output(["mtype", "-i", image, "::" + path])


def check_interrupted(image, bits, original, replacement, operation="replace"):
    # mtools can refuse a dirty FAT. Walk the root fixture through each
    # mirror independently before allowing fsck to change anything.
    with image.open("rb") as f:
        boot = f.read(512)
        sector = int.from_bytes(boot[11:13], "little")
        unit = boot[13] * sector
        reserved = int.from_bytes(boot[14:16], "little") * sector
        length = int.from_bytes(boot[36:40] if bits == 32 else boot[22:24], "little") * sector
        roots = int.from_bytes(boot[17:19], "little") * 32
        start = reserved + 2 * length + roots
        root = start - roots
        if bits == 32:
            root += (int.from_bytes(boot[44:48], "little") - 2) * unit
        f.seek(root)
        entries = f.read(roots or unit)
        live = {entries[i:i+11] for i in range(0, len(entries), 32)}
        aliases = {b"DATA    BIN"}
        if operation == "rename":
            aliases.add(b"YEARLY~1TXT")
        names = live & aliases
        if operation == "overwrite":
            assert b"OLD     BIN" in live
        else:
            assert names
        contents = (original, replacement) if operation == "replace" else (original,)
        files = [(name, contents) for name in names]
        if operation == "overwrite":
            files.append((b"OLD     BIN", (original, b"anchor") if names else (original,)))
        for name, expected in files + [(b"LOCKED  TXT", (b"anchor",))]:
            entry = next(entries[i:i+32] for i in range(0, len(entries), 32) if entries[i:i+11] == name)
            size = int.from_bytes(entry[28:32], "little")
            assert size in {len(data) for data in expected}
            for mirror in range(2):
                cluster = int.from_bytes(entry[26:28], "little")
                if bits == 32:
                    cluster |= int.from_bytes(entry[20:22], "little") << 16
                data = bytearray()
                mask = (1 << min(bits, 28)) - 1
                for _ in range((size + unit - 1) // unit):
                    assert 2 <= cluster < mask - 15
                    f.seek(start + (cluster - 2) * unit)
                    data.extend(f.read(unit))
                    f.seek(reserved + mirror * length + cluster * bits // 8)
                    value = int.from_bytes(f.read(4 if bits == 32 else 2), "little")
                    cluster = (value >> (cluster * bits % 8)) & mask
                assert cluster >= mask - 7 and bytes(data[:size]) in expected


def check(driver, folder, bits):
    image = folder / f"fat{bits}.img"
    create(image, bits)
    anchor = folder / "anchor"
    anchor.write_bytes(b"anchor")
    run("mcopy", "-i", image, anchor, "::LOCKED.TXT")
    run("mcopy", "-i", image, anchor, "::OLD.BIN")
    run("mattrib", "-i", image, "+r", "::LOCKED.TXT")
    baseline = image.read_bytes()
    original = read(image, "DATA.BIN")
    replacement = b"replacement payload"

    def attempt(mode, at=0, code=0, operation="replace"):
        r = subprocess.run([driver, image, f"fat{bits}", mode, str(at), operation], stdout=subprocess.PIPE)
        assert r.returncode == code, (bits, mode, at, r.returncode)
        return r.stdout

    attempt("exercise")
    run("fsck.fat", "-n", image)
    assert read(image, "DATA.BIN") == replacement
    assert read(image, "NEST/Long File Name.txt") == replacement
    assert read(image, "NEST/Old destination.txt") == replacement
    assert read(image, "NEST/new.txt") == replacement
    assert read(image, "mixed.txt") == replacement
    assert read(image, "1234567890123") == replacement
    for i in range(20):
        assert read(image, f"Another parent/Archive 2026/Weekly report {i:02d}.txt") == replacement
    assert read(image, "BIG.BIN") == bytes((i * 37) & 255 for i in range(400123))
    assert read(image, "ZERO.TXT") == b""
    assert read(image, "LOCKED.TXT") == b"anchor"
    print(f"fat{bits}: create, overwrite, truncate, delete, remount and external verification PASS", flush=True)

    if bits == 32:
        with image.open("rb") as f:
            f.seek(488 + 512)
            primary = f.read(8)
            f.seek(488 + 7 * 512)
            assert f.read(8) == primary
    reserved = int.from_bytes(baseline[14:16], "little")
    size = int.from_bytes(baseline[36:40] if bits == 32 else baseline[22:24], "little")
    # Two valid names with different short aliases but identical full folds.
    # The short entries and their LFN checksums stay untouched.
    ambiguous = bytearray(baseline)
    for alias, name in [(b"LONGFI~1TXT", "Straße summary.txt"), (b"EMPTYF~1TXT", "STRASSE SUMMARY.TXT")]:
        slot = ambiguous.index(alias)
        units = (name + "\0").encode("utf-16le").ljust(52, b"\xff")
        for index in range(2):
            pos = slot - (index+1)*32
            assert ambiguous[pos+11] == 15 and ambiguous[pos] & 63 == index+1
            for j, off in enumerate([1,3,5,7,9,14,16,18,20,22,24,28,30]):
                start = (index*13+j)*2
                ambiguous[pos+off:pos+off+2] = units[start:start+2]
    image.write_bytes(ambiguous)
    attempt("reject")
    assert image.read_bytes() == ambiguous
    del ambiguous
    # Fill the root with live 8.3 records. Only FAT32 can extend it.
    full = bytearray(baseline)
    root = (reserved + 2 * size) * 512
    slots = int.from_bytes(full[17:19], "little")
    if bits == 32:
        root += (int.from_bytes(full[44:48], "little") - 2) * full[13] * 512
        slots = full[13] * 16
    for i in range(slots):
        pos = root + i * 32
        if full[pos] in (0, 0xe5):
            full[pos:pos+32] = f"F{i:07d}TXT".encode() + bytes([32]) + bytes(20)
    image.write_bytes(full)
    attempt("full")
    if bits != 32:
        assert read(image, "OLD.BIN") == original
    else:
        run("mdir", "-i", image, "::More directory space/")
    run("fsck.fat", "-n", image)
    del full
    # Both copies agree, but no directory entry owns cluster 100.
    lost = bytearray(baseline)
    for i in range(2):
        at = (reserved + i * size) * 512 + 100 * bits // 8
        width = 4 if bits == 32 else 2
        assert not any(lost[at:at+width])
        lost[at:at+width] = ((1 << min(bits, 28)) - 1).to_bytes(width, "little")
    image.write_bytes(lost)
    attempt("reject")
    assert image.read_bytes() == lost
    del lost
    if bits == 32:
        damaged = bytearray(baseline)
        damaged[512] ^= 1
        image.write_bytes(damaged)
        attempt("reject")
        assert image.read_bytes() == damaged
    if bits != 12:
        dirty = bytearray(baseline)
        for i in range(2):
            dirty[(reserved + i * size) * 512 + (3 if bits == 16 else 7)] &= 0x7f if bits == 16 else 0xf7
        image.write_bytes(dirty)
        attempt("reject")
        assert image.read_bytes() == dirty

    for operation in ("replace", "rename", "mkdir", "overwrite"):
        image.write_bytes(baseline)
        writes, flushes = map(int, attempt("count", operation=operation).split())
        assert writes and flushes
        run("fsck.fat", "-n", image)
        if operation == "rename":
            assert read(image, "Yearly totals.txt") == original
        if operation == "overwrite":
            assert read(image, "OLD.BIN") == original
        if operation == "mkdir":
            run("mdir", "-i", image, "::Yearly reports/")
        for mode, count, status in [("write", writes, 0), ("flush", flushes, 0),
                                    ("cut", writes, 77), ("flush-cut", flushes, 78)]:
            for at in range(1, count + 1):
                image.write_bytes(baseline)
                attempt(mode, at, status, operation)
                check_interrupted(image, bits, original, replacement, operation)
                # Rename cuts may leave two names sharing a chain. Do not
                # assume an offline repair tool will choose a particular one.
                if operation != "replace":
                    continue
                repaired = subprocess.run(["fsck.fat", "-a", image], stdout=subprocess.DEVNULL)
                assert repaired.returncode in (0, 1), (mode, at)
                run("fsck.fat", "-n", image)
                assert read(image, "DATA.BIN") in (original, replacement)
                assert read(image, "LOCKED.TXT") == b"anchor"
            print(f"fat{bits}: {operation} {mode} {count} boundaries PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="srvros-fat-write-") as temp:
        for width in (12, 16, 32):
            check(args.driver, Path(temp), width)
