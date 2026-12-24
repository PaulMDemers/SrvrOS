"""Check developer volume inode assignments and optional full disk geometry."""
import argparse
import mmap
from pathlib import Path
import subprocess
import sys
import tempfile

from devkit.stage import BUNDLED, DEFAULT, OPTIONAL, TOOLS, initialize_metadata, ordered, volume_option
from exfat_test_image import ExfatFixture


def check(path):
    subprocess.run([sys.executable, Path(__file__).with_name("mk_exfat_image.py"),
                    path, "--capture-only"], check=True)
    disk = ExfatFixture(path.read_bytes())
    disk.add_directory_file("sdk", "hello.c", b"int main(void) {return 0;}\n")
    path.write_bytes(disk.data)
    initialize_metadata(path)
    stamped = path.read_bytes()
    actual = ExfatFixture(stamped)
    assert actual.read("sdk/hello.c") == disk.read("sdk/hello.c")
    lines = actual.read(".srvros/meta").decode("ascii").splitlines()
    assert lines.pop(0) == "SRVROSMETA1"
    nodes = {}
    ids = set()
    for row in lines:
        name, *fields = row.split("\t")
        inode, mode, links, uid, gid, access, modified, changed = map(int, fields)
        assert name not in nodes and not name.startswith("/devkit/.srvros")
        assert 1 << 28 < inode < 1 << 63 and inode not in ids
        assert uid == gid == access == modified == changed == 0
        nodes[name] = mode, links
        ids.add(inode)
    assert nodes["/devkit"] == nodes["/devkit/sdk"] == (0o40755, 2)
    assert nodes["/devkit/sdk/hello.c"] == (0o100644, 1)
    try:
        initialize_metadata(path)
    except ValueError:
        assert path.read_bytes() == stamped
    else:
        raise AssertionError("accepted an existing metadata directory")


def check_profiles():
    plan = ordered(["all"])
    assert len(plan) == len(BUNDLED) and set(plan) == set(BUNDLED) and not OPTIONAL.intersection(plan)
    extended = ordered(["all", *sorted(OPTIONAL), "all"])
    assert len(extended) == len(TOOLS) and set(extended) == set(TOOLS)
    assert volume_option(extended) == "--work-disk-1g"
    assert ordered(["mpc", "gmp"]) == ["gmp", "mpfr", "mpc"]
    assert plan.index("gcc") < plan.index("uclibcxx") < plan.index("cmake")
    assert plan.index("python3") < plan.index("meson")
    for small in (DEFAULT, ["gdb"], ordered(["ninja", "cmake"])):
        assert volume_option(small) == "--work-disk"
    for mixed in (plan, ["git", "gdb"], ["gcc", "gdb"], ["git", "gcc"]):
        assert volume_option(mixed) == "--work-disk-1g"


def check_full(path, option, size, mount):
    subprocess.run([sys.executable, Path(__file__).with_name("mk_exfat_image.py"),
                    path, option], check=True)
    initialize_metadata(path, mount=mount)
    with path.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
        disk = ExfatFixture(data[:512])
        disk.data = data
        assert len(data) == size and disk.cluster == 16384
        assert disk.count > size // disk.cluster - 100
        assert disk.fat + (disk.count + 2) * 4 <= disk.heap
        assert disk.offset(disk.count + 1) + disk.cluster <= len(data)
        assert disk.count <= disk.cluster * 8
        assert disk.read(".srvros/meta").startswith(f"SRVROSMETA1\n{mount}\t".encode())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--full", action="store_true", help="check 1 and 1.5 GiB temporary volumes")
    args = parser.parse_args()
    check_profiles()
    assert ordered(["cmake", "ninja"]) == ["gcc", "uclibcxx", "cmake", "ninja"]
    assert ordered(["automake"])[-3:] == ["byacc", "awk", "automake"]
    with tempfile.TemporaryDirectory() as name:
        check(Path(name) / "kit.exfat")
        if args.full:
            check_full(Path(name) / "full.exfat", volume_option(ordered(["all"])), 1 << 30, "/devkit")
            check_full(Path(name) / "full.exfat", "--work-disk-1536m", 1536 << 20, "/out")
    print("DEVKIT_METADATA_OK")
