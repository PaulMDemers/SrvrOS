"""Make a source-only, writable developer volume for an archive-capable SrvrOS."""
import argparse
import mmap
import struct
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PORTS = ROOT/"ports/srvros"
SDK = ROOT/"build/selfhost/sdk"
GUEST = "/devkit/sdk"
EXISTING = {"gcc", "byacc", "awk", "lua", "sqlite", "jq"}
TOOLS = {
    "git": ("git", ["/fat/bin/sh smoke.sh"]),
    "nano": ("nano", ["./nano --version", GUEST+"/bin/cc -o ptycheck ptycheck.c", "./ptycheck"]),
    "python3": ("python3", ["./python3 -B -S smoke.py", "./python3 -B -S sqlite_smoke.py write smoke.db"]),
    "dash": ("dash", ["./dash smoke.sh"]),
    "m4": ("m4", ["./m4 --gnu smoke.m4"]),
    "flex": ("flex", ["export M4=" + GUEST + "/m4/m4", "./flex -o smoke.c smoke.l",
                      GUEST+"/bin/cc -o smoke smoke.c", "./smoke"]),
    "bison": ("bison", ["export M4=" + GUEST + "/m4/m4", "./bison -o smoke.c smoke.y",
                        GUEST+"/bin/cc -o smoke smoke.c", "./smoke"]),
    "perl": ("miniperl perl", ["/fat/bin/sh smoke.sh"]),
    "sed": ("sed", ["/fat/bin/sh smoke.sh"]),
    "autoconf": ("autoconf autom4te autoheader chmod ls tr", ["/fat/bin/sh smoke.sh"]),
    "automake": ("automake aclocal", ["/fat/bin/sh smoke.sh"]),
    "byacc": ("byacc", ["./byacc -V"]),
    "awk": ("awk", ["./awk 'BEGIN {print 6*7}'"]),
    "lua": ("lua", ["./lua -e 'print(6*7)'"]),
    "jq": ("jq", ["./jq -M -n '6*7'"]),
    "sqlite": ("sqlite3", ["./sqlite3 -batch -list -noheader test.db 'create table t(i); insert into t values(42);'",
                           "./sqlite3 -batch -list -noheader test.db 'select i from t;'"]),
    "pkgconf": ("pkgconf pkg-config", ["/fat/bin/sh smoke.sh"]),
    "samurai": ("samu", ["/fat/bin/sh smoke.sh"]),
    "meson": ("meson", ["/fat/bin/sh smoke.sh"]),
    "gdb": ("gdb", ["/fat/bin/sh smoke.sh"]),
    "gcc": ("gcc g++", ["/fat/bin/sh smoke.sh", "/fat/bin/sh port.sh"]),
    "uclibcxx": ("", ["/fat/bin/sh smoke.sh"]),
    "ninja": ("ninja", ["/fat/bin/sh smoke.sh"]),
    "cmake": ("cmake", ["/fat/bin/sh smoke.sh"]),
    "mpfr": ("", ["/fat/bin/sh smoke.sh"]),
    "mpc": ("", ["/fat/bin/sh smoke.sh"]),
    "gmp": ("", ["/fat/bin/sh smoke.sh"]),
    "bsdtar": ("bsdtar", ["/fat/bin/sh smoke.sh"]),
    "bash": ("bash", ["./bash smoke.sh"]),
    "binutils": ("gas gld addr2line c++filt", ["/fat/bin/sh smoke.sh"]),
}
# "all" remains reproducible offline with only the checked-in sources.
OPTIONAL = {"bsdtar", "bash", "binutils", "gmp", "mpfr", "mpc"}
BUNDLED = [name for name in TOOLS if name not in OPTIONAL]
# Keep the small profile available for incremental port work.
DEFAULT = [name for name in BUNDLED if name not in {"gcc", "uclibcxx", "ninja", "cmake", "gdb"}]
REQUIRES = {
    "mpfr": ["gmp"], "mpc": ["mpfr"],
    "awk": ["byacc"], "flex": ["m4"], "bison": ["m4"], "perl": ["dash"],
    "autoconf": ["m4", "perl", "sed"], "automake": ["autoconf", "awk"],
    "meson": ["python3", "samurai"], "uclibcxx": ["gcc"], "ninja": ["uclibcxx"],
    "cmake": ["uclibcxx"],
}


def volume_option(tools):
    # Each legacy profile fits on its own 512 MiB disk. Reserve another
    # 512 MiB for combinations with the GDB and C++ build trees.
    groups = [set(DEFAULT), {"gdb"}, {"gcc", "uclibcxx", "ninja", "cmake"}]
    return "--work-disk" if any(set(tools) <= group for group in groups) else "--work-disk-1g"


def ordered(names):
    plan = []
    def add(name):
        if name in plan:
            return
        for prerequisite in REQUIRES.get(name, []):
            add(prerequisite)
        plan.append(name)
    for name in names:
        if name == "all":
            for bundled in BUNDLED:
                add(bundled)
        else:
            add(name)
    return plan


def command(*args, cwd=ROOT):
    subprocess.run([sys.executable, *args], cwd=cwd, check=True)


def compiler(dest):
    # selfhost-sources prepared this matched source tree. Keep the guest
    # compiler independent of any host-built SDK objects.
    src = SDK/"bootstrap"
    shutil.copytree(SDK/"include", dest/"include")
    shutil.copytree(src/"tinycc", dest/"compiler")
    (dest/"lib").mkdir()
    for name in ("lib/posix_alloc.c", "lib/posix_file.c", "lib/signal_runtime.h",
                 "lib/posix_stdio.c", "lib/stdio_float.h", "lib/posix_math.c",
                 "lib/posix_wchar.c", "lib/posix_string.c", "compat.h"):
        shutil.copyfile(src/name, dest/"lib"/Path(name).name)
    shutil.copyfile(HERE/"lock.h", dest/"lib/devkit_lock.h")
    shutil.copyfile(HERE/"heap.inc", dest/"lib/devkit_heap.inc")
    shutil.copyfile(HERE/"elf-output.h", dest/"compiler/elf-output.h")
    shutil.copyfile(PORTS/"tinycc/test_case.c", dest/"compiler/test_case.c")
    subprocess.run(["patch", "-s", "-p1", "-i", HERE/"elf-output.patch"],
                   cwd=dest/"compiler", check=True)
    (dest/"compiler/driver.c").write_text(
        f'#define SDK "{GUEST}"\n#define SRVROS_ARCHIVES\n#define SRVROS_DEVKIT\n#include "cc.c"\n')
    (dest/"bin").mkdir()
    shutil.copyfile(HERE/"compiler.sh", dest/"compiler.sh")


def stage(dest, tools):
    dest.mkdir(parents=True)
    compiler(dest)
    shutil.copyfile(HERE/"reopen.sh", dest/"reopen.sh")
    if set(BUNDLED).issubset(tools):
        shutil.copyfile(HERE/"env.sh", dest/"env.sh")
    lines = ["set -e", "/fat/bin/sh " + GUEST + "/compiler.sh"]
    for name in tools:
        directory = dest/name
        script = "guest.py" if name in EXISTING else "stage.py"
        command(PORTS/name/script, directory)
        for filename in ("smoke.sh", "build.sh", "Makefile", "build.ninja"):
            path = directory/filename
            if path.is_file():
                text = path.read_text().replace("/build/sdk/bootstrap/workcc", GUEST+"/bin/cc")
                path.write_text(text.replace("/build/sdk/ar/ar", "/fat/bin/ar"))
        executable, checks = TOOLS[name]
        if name == "gcc" and "binutils" in tools:
            (directory/"check-gnu.sh").write_text("set -e\ncd /devkit/sdk/gcc\n/fat/bin/sh gnu.sh\n")
        if name == "binutils":
            for fixture in ("test_dlfcn_module.s", "test_dlfcn_guest.c"):
                shutil.copyfile(ROOT/"tools"/fixture, directory/fixture)
            shutil.copyfile(HERE/"modules.sh", directory/"modules.sh")
            checks = [*checks, "/fat/bin/sh modules.sh"]
        commands = ["set -e", f"cd {GUEST}/{name}", "/fat/bin/sh build.sh"]
        if name in {"gmp", "mpfr", "mpc"}:
            commands.append("/fat/bin/sh install.sh")
        for binary in executable.split():
            commands += [f"cp {binary} ../bin/{binary}", f"chmod 755 ../bin/{binary}"]
        (directory/"devkit-install.sh").write_text("\n".join(commands)+"\n")
        verify = ["set -e", f"cd {GUEST}/{name}", "/fat/bin/sh devkit-install.sh",
                  *checks, "echo DEVKIT_" + name.upper() + "_OK"]
        (directory/"test.sh").write_text("\n".join(verify)+"\n")
        lines.append(f"/fat/bin/sh {GUEST}/{name}/devkit-install.sh")
    (dest/"build.sh").write_text("\n".join(lines + ["echo DEVKIT_COMPLETE"])+"\n")
    for p in dest.rglob("*"):
        if p.is_file() and (p.suffix.lower() in {".o", ".a", ".pyc", ".so", ".elf", ".img"} or
                            p.read_bytes()[:4] == b"\x7fELF"):
            raise ValueError(f"unexpected product {p}")


def initialize_metadata(image, mount="/devkit", executable_prefixes=()):
    """Assign the new workspace stable IDs apart from volatile boot mounts."""
    # A live image allocates low inode numbers during startup, including
    # for transient log updates. Their count can differ between boots.
    # A collision with an unrelated live inode makes the mount read-only.
    # Preserve ordinary imported modes and unknown timestamps. Never apply
    # this to an existing user volume.
    if str(ROOT / "tools") not in sys.path:
        sys.path.insert(0, str(ROOT / "tools"))
    from exfat_test_image import ExfatFixture

    with image.open("r+b") as stream, mmap.mmap(stream.fileno(), 0) as data:
        disk = ExfatFixture(data[:512])
        disk.data = data
        records = ["SRVROSMETA1\n"]
        def visit(path, directory):
            mode, links = (0o40755, 2) if directory is not None else (0o100644, 1)
            if directory is None and path.startswith(executable_prefixes):
                mode = 0o100755
            inode = (1 << 28) + len(records)
            records.append(f"{path}\t{inode}\t{mode}\t{links}\t0\t0\t0\t0\t0\n")
            if directory is None:
                return
            for name, entry in disk.entries(directory):
                if name.lower() == ".srvros" or not name.isascii() or not name.isprintable():
                    raise ValueError(f"unsupported developer volume name {name!r}")
                child = None
                if entry[4] & 0x10:
                    first, size = struct.unpack_from("<IQ", entry, 52)
                    child = disk.chain(first, size, bool(entry[33] & 2))
                visit(path + "/" + name, child)

        visit(mount, disk.chain(disk.root))
        disk.add_directory_files(".srvros", {"meta": "".join(records).encode("ascii")})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--tools", nargs="+", choices=[*TOOLS, "all"], default=DEFAULT)
    args = parser.parse_args()
    if args.output.exists() or args.output.is_symlink():
        parser.error("choose a new file to preserve any existing work")
    args.tools = ordered(args.tools)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.output.parent) as tmp:
        sdk = Path(tmp).resolve()/"sdk"
        stage(sdk, args.tools)
        image = sdk.parent/"devkit.exfat"
        command(ROOT/"tools/mk_exfat_image.py", image, volume_option(args.tools), "--sdk="+str(sdk))
        initialize_metadata(image)
        args.output.hardlink_to(image)
    print("Developer volume", args.output, args.tools)


if __name__ == "__main__":
    main()
