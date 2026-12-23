"""Run the SrvrOS dlopen implementation with Linux syscalls and trusted x86-64 modules."""
import argparse
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parent
LIB = ROOT / "userspace/lib"


def malformed(path):
    """Mutate known fields of our assembled test module without running the results."""
    data = path.read_bytes()
    phoff, = struct.unpack_from("<Q", data, 32)
    stride, count = struct.unpack_from("<HH", data, 54)
    programs = [(offset, *struct.unpack_from("<IIQQQQQQ", data, offset))
                for offset in range(phoff, phoff + count * stride, stride)]
    text = next(p for p in programs if p[1] == 1 and p[2] == 5)
    rw = next(p for p in programs if p[1] == 1 and p[2] == 6)
    dynamic = next(p for p in programs if p[1] == 2)
    tags = {}
    for pos in range(dynamic[3], dynamic[3] + dynamic[6], 16):
        tag, value = struct.unpack_from("<QQ", data, pos)
        if not tag:
            break
        tags[tag] = (pos, value)

    def file_offset(address):
        return next(p[3] + address - p[4] for p in programs
                    if p[1] == 1 and p[4] <= address < p[4] + p[6])

    rela = file_offset(tags[7][1])
    hash_table = file_offset(tags[4][1])
    symtab = file_offset(tags[6][1])
    count, = struct.unpack_from("<I", data, hash_table + 4)
    func = next(i for i in range(symtab, symtab + 24 * count, 24) if data[i + 4] == 0x12)
    changes = {
        "wrong-machine": (18, "H", 3),
        "truncated-headers": (32, "Q", len(data) - 1),
        "rwx": (text[0] + 4, "I", 7),
        "overlap": (rw[0] + 16, "Q", (text[4] & ~4095) | (rw[4] & 4095)),
        "oversize": (rw[0] + 40, "Q", 1 << 50),
        "filesz": (rw[0] + 32, "Q", rw[7] + 1),
        "tls": (dynamic[0], "I", 7),
        "needed": (tags[4][0], "Q", 1),
        "textrel": (tags[4][0], "Q", 22),
        "constructor": (tags[4][0], "Q", 12),
        "bad-string-table": (tags[5][0] + 8, "Q", 2**64 - 1),
        "oversize-hash": (hash_table + 4, "I", 2**32 - 1),
        "undefined": (func + 6, "H", 0),
        "non-executable-symbol": (func + 8, "Q", rw[4]),
        "bad-name": (func, "I", tags[10][1]),
        "non-relative": (rela + 8, "Q", 1),
        "nonzero-symbol": (rela + 8, "Q", (1 << 32) | 8),
        "into-text": (rela, "Q", text[4]),
        "past-end": (rela, "Q", rw[4] + rw[7]),
        "invalid-addend": (rela + 16, "q", -1),
        "wrong-rela-size": (tags[8][0] + 8, "Q", 23),
    }
    for name, (pos, kind, value) in changes.items():
        changed = bytearray(data)
        struct.pack_into("<" + kind, changed, pos, value)
        dest = path.with_name(name + ".so")
        dest.write_bytes(changed)
        yield dest
    short = path.with_name("short.so")
    short.write_bytes(data[:40])
    yield short


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gas", default="as")
    parser.add_argument("--gld", default="ld")
    parser.add_argument("--cc", type=Path, help="optional native SDK host cross-compiler with -shared")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp).resolve()

        def run(*cmd):
            subprocess.run(cmd, cwd=work, check=True, timeout=45)

        # Keep the host runtime's own dynamic linker separate. Use SrvrOS
        # dlfcn.h with Linux's other headers and rename only the API under test.
        shutil.copyfile(LIB / "include/dlfcn.h", work / "dlfcn.h")
        names = ["dlopen", "dlsym", "dlclose", "dlerror", "dladdr"]
        flags = ["cc", "-I.", "-O2", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-pthread"]
        flags += [f"-D{name}=test_{name}" for name in names]
        loader = LIB / "src/posix_dlfcn.c"
        guest = TOOLS / "test_dlfcn_guest.c"
        run(*flags, "-o", "guest", guest, loader)
        run(*flags, "-Dmmap=test_mmap", "-Dmprotect=test_mprotect", "-Dmunmap=test_munmap",
            "-Dpthread_key_create=test_key_create", "-c", "-o", "wrapped.o", loader)
        run(*flags, "-o", "host", TOOLS / "test_dlfcn_host.c", "wrapped.o")
        run(args.gas, "--64", "-o", "add.o", TOOLS / "test_dlfcn_module.s")
        run(args.gld, "-shared", "--hash-style=sysv", "-z", "max-page-size=4096",
            "-o", "add.so", "add.o")
        module = work / "add.so"
        run("./guest", module)
        run("./host", module, *malformed(module))

        source = TOOLS / "test_dlfcn_module.c"
        run("cc", "-fPIC", "-c", "-o", "c.o", source)
        run(args.gld, "-shared", "--hash-style=sysv", "-z", "max-page-size=4096",
            "-o", "c.so", "c.o")
        run("./guest", work / "c.so")
        if args.cc:
            compiler = args.cc.resolve()
            # The standard SDK host compiler uses a relative SDK path.
            sdk = work / "build/ports/tinycc/sdk"
            sdk.parent.mkdir(parents=True)
            sdk.symlink_to(ROOT / "build/ports/tinycc/sdk", target_is_directory=True)
            run(compiler, "-shared", "-o", "native.so", source)
            run("./guest", work / "native.so")
            # Compile the static host, never execute the guest ELF on Linux.
            run(compiler, "-c", "-o", "guest.o", guest)
            run(compiler, "-c", "-o", "loader.o", loader)
            print("DLFCN_CROSS_OK")


if __name__ == "__main__":
    main()
