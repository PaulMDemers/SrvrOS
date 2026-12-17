"""Stream to disposable regular-file images and check committed prefixes."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def run(*args):
    return subprocess.check_output(args, stderr=subprocess.PIPE)


def check(driver, folder, kind, large, full=False):
    disk = folder/"volume.img"
    ext = kind.startswith("ext")
    size = 65*1024*1024+123 if large else 8197+65536
    mb = 96 if large else {"fat12": 1, "fat16": 16, "fat32": 48}.get(kind, 32)
    with disk.open("wb") as f:
        f.truncate(mb*1024*1024)
    if ext:
        run("mke2fs", "-q", "-F", "-t", kind, "-b", "4096" if large else "1024", disk)
        if full:
            run("tune2fs", "-o", "journal_data", disk)
    else:
        sectors = {"fat12": 64, "fat16": 4, "fat32": 2}
        opts = ["-s", str(sectors[kind])] if large else []
        run("mkfs.fat", "-F", kind[3:], *opts, disk)
    original = None if large else disk.read_bytes()

    def test(mode, at=0, code=0):
        p = subprocess.run([driver, disk, kind, mode, str(size), str(at)], stdout=subprocess.PIPE)
        assert p.returncode == code, (kind, mode, at, p.returncode)
        return p.stdout

    def verify():
        if ext:
            run("e2fsck", "-fn", disk)
            return run("debugfs", "-R", "cat /stream.bin", disk)
        run("fsck.fat", "-n", disk)
        return run("mtype", "-i", disk, "::stream.bin")

    writes, flushes, peak = map(int, test("normal").split())
    assert peak < 2*1024*1024, peak
    # The pattern repeats after 256 pages. The C reader checks each byte too.
    unit = bytes((i*13+(i >> 12)+37) & 255 for i in range(256*4096))
    payload = verify()
    assert len(payload) == size
    for i in range(0, size, len(unit)):
        assert payload[i:i+len(unit)] == unit[:size-i]
    if large:
        print(kind, size, "bytes, peak additional driver heap", peak, "PASS", flush=True)
        return
    for mode, points in (("cut", range(1, flushes+1)), ("fail", (1, writes))):
        for at in points:
            disk.write_bytes(original)
            test(mode, at, 78 if mode == "cut" else 0)
            test("recover")
            recovered = verify()
            if mode == "cut":
                commit = flushes-3 if kind in ("ext3", "ext4") else 2
                assert recovered == (payload if at >= commit else payload[:8197]), (kind, at)
            else:
                assert recovered in (payload[:8197], payload)
    if kind == "fat12":
        disk.write_bytes(original)
        filler = folder/"filler"
        filler.write_bytes(b"x"*(970*1024))
        run("mcopy", "-i", disk, filler, "::filler")
        test("full")
        assert verify() == b""
    print(kind, "full data" if full else "default", flushes, "flush cuts and I/O errors PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    parser.add_argument("--large-only", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="srvros-stream-") as tmp:
        for fs in ("ext4", "fat12", "fat16", "fat32", "ext2", "ext3"):
            check(args.driver, Path(tmp), fs, True)
            if not args.large_only:
                check(args.driver, Path(tmp), fs, False)
                if fs in ("ext3", "ext4"):
                    check(args.driver, Path(tmp), fs, False, True)
