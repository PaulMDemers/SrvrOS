"""Build, install and reopen native packages using a private copy of a single source volume."""
import argparse
import hashlib
from pathlib import Path
import re
import secrets
import shutil
import tempfile

from devkit_smoke import CHECKS, check_pdb, check_program
from exfat_test_image import check_clean_image
from git_https_smoke import devices, shell
from git_selfhost_smoke import sync_disks
from install_devkit_https import read_disk
from selfhost_smoke import UEFI_LOADER, command, ovmf_args, run_guest

# Keep each heavy toolchain in a separate volatile build workspace.
PACKAGES = {"awk": ("20260426", [b"BYACC_LIVE_OK", b"AWK_LIVE_OK"]),
            "jq": ("1.8.2", [b"JQ_LIVE_OK"]),
            "bison": ("3.0.5", [b"BISON_SMOKE_OK"]),
            "sqlite": ("3.53.1", [b"SQLITE_LIVE_OK"]),
            "nano": ("8.4", [b"NANO_PTY_OK", b"NANO_LIVE_OK"]),
            "sed": ("4.1.5", [b"SED_AUTOTOOLS_OK"]),
            "lua": ("5.4.8", [b"LUA_SCRIPT_OK", b"LUA_EMBED_OK", b"LUA_LIVE_OK"]),
            "dash": ("0.5.12", [b"DASH_SMOKE_OK", b"DASH_LIVE_OK"]),
            "minigzip": ("1.3.2", [b"ZLIB_LIVE_OK", b"MINIGZIP_LIVE_OK"]),
            "pkgconf": ("2.5.1", [b"PKGCONF_OK"]),
            "samurai": ("1.3", [b"SAMU_HELLO_OK", b"SAMU_BUILD_OK"]),
            "flex": ("2.6.4", [b"M4_SMOKE_OK", b"FLEX_SMOKE_42"]),
            "meson": ("0.44.1", [b"CPYTHON_ZLIB_OK", b"CPYTHON_SQLITE_READ_OK",
                                  b"PYTHON_LIVE_OK", b"MESON_SMOKE_OK", b"MESON_LIVE_OK"]),
            "gdb": ("7.6.2", [b"GDB_SCRIPT_OK 42"]),
            "git": ("2.56.1.srvros", [b"GIT_SOURCES_READY", b"git version 2.56.1.srvros", b"GIT_LIVE_OK"]),
            "automake": ("1.17", [b"PERL_LIVE_OK", b"AUTOCONF_FROZEN", b"AUTOCONF_GENERATED",
                                  b"AUTOCONF_LIVE_OK", b"AUTOMAKE_GENERATED", b"AUTOMAKE_HELLO_OK",
                                  b"AUTOMAKE_LIVE_OK"]),
            "gcc": ("4.2.4", [b"GCC_NATIVE_42", b"CXX_NATIVE_42", b"CXX_VECTOR_42", b"GCC_GENERATORS_OK", b"GCC_LIVE_OK"]),
            "ninja": ("1.7.2", [b"UCLIBCXX_LIVE_OK", b"NINJA_LIVE_OK"]),
            "cmake": ("2.8.12.2", [b"CMAKE_LIVE_OK"])}
EXTERNAL = {"bash": ("5.3", [b"BASH_SMOKE_OK"]),
            "bsdtar": ("3.8.12", [b"BSDTAR_SMOKE_OK"]),
            "mpc": ("1.3.1", [b"GMP_LIVE_OK", b"MPFR_LIVE_OK", b"MPC_LIVE_OK"]),
            "binutils": ("2.24", [b"GNU_BINUTILS_OK", b"GNU_MODULE_OK", b"BINUTILS_LIVE_OK"]),
            "muon": ("0.7.1", [b"MUON_BUILD_OK", b"MUON_HEADER_OK", b"MUON_SMOKE_OK"])}
SUITES = {
    "base": "sqlite nano sed lua dash minigzip pkgconf samurai flex",
    "parsers": "awk jq bison",
    "python": "meson",
    "debug": "gdb",
    "network": "git",
    "autotools": "automake",
    "compiler": "gcc",
    "bootstrap": "binutils gcc",
    "cpp": "gcc ninja cmake",
}
VERSIONS = {"byacc": "20260126", "zlib": "1.3.2", "m4": "1.4.6", "python3": "3.10.19",
            "perl": "5.38.5", "autoconf": "2.72", "uclibcxx": "0.2.5",
            "gmp": "6.3.0", "mpfr": "4.2.2"}
VERSIONS.update({n: v for n, (v, _) in {**PACKAGES, **EXTERNAL}.items()})
REQUIRES = {
    "awk": "byacc", "bison": "m4", "minigzip": "zlib", "flex": "m4", "git": "zlib",
    "meson": "python3 samurai", "python3": "sqlite zlib", "gcc": "python3 awk", "uclibcxx": "gcc",
    "cmake": "uclibcxx", "ninja": "uclibcxx", "automake": "autoconf", "autoconf": "perl m4 awk",
    "perl": "dash sed", "bsdtar": "zlib", "mpc": "mpfr", "mpfr": "gmp", "muon": "samurai",
}


def closure(names):
    result = {}
    def add(name):
        if name not in result:
            result[name] = VERSIONS[name]
            for prerequisite in REQUIRES.get(name, "").split():
                add(prerequisite)
    for name in names:
        add(name)
    return result


def plan(suites, external=False):
    """Give each large build a fresh /build but retain /out for the whole run."""
    groups = {}
    for suite in suites:
        roots = SUITES[suite].split()
        if suite == "base" and external:
            roots.extend(EXTERNAL)
        groups[suite] = [roots] if suite == "cpp" else [[name] for name in roots]
    return groups


def installed_roots(disk, names):
    found = set()
    with read_disk(disk) as fs:
        for name in names:
            try:
                fs.read("local/receipts/" + name)
            except StopIteration:
                continue
            found.add(name)
    return found


def check_incremental_git(run):
    """Use a public historical cJSON checkout to exercise one real GitHub update."""
    old = "c859b25da02955fef659d658b8f324b5cde87be3"
    run("dhcp", "dhcp: 10.0.2.15")
    run("export old=" + old)
    run("export client=/out/local/bin/git")
    clone = run("$client clone --revision=$old https://github.com/DaveGamble/cJSON.git upstream",
                timeout=900)
    run("cd upstream")
    run("$client rev-parse HEAD", old)
    # A pinned clone is detached. Model a previously tracked public tip.
    run("$client update-ref refs/remotes/origin/master $old")
    update = run("$client fetch origin master", timeout=900)
    def pack_size(lines):
        sizes = [int(m[1]) for line in lines if (m := re.fullmatch(rb"Indexing (\d+) bytes", line))]
        if len(sizes) != 1:
            raise RuntimeError("expected one indexed Git pack")
        return sizes[0]
    before, after = pack_size(clone), pack_size(update)
    if after >= before:
        raise RuntimeError(f"expected a smaller cJSON update, received {after} after {before}")
    run("$client pull --ff-only origin master", timeout=900)
    run("$client rev-parse HEAD > current")
    run("$client rev-parse refs/remotes/origin/master > remote")
    run("cmp current remote")
    run("$client merge-base --is-ancestor $old HEAD")
    print(f"Guest GitHub clone {before} bytes, incremental fetch {after} bytes, pull passed", flush=True)


def check_build_generators(run):
    """Use installed generators from clean directories without their build trees."""
    run("mkdir ninja-demo")
    run("cd ninja-demo")
    run("export r=/out/ports/srvros/ninja")
    run("cp $r/hello.c hello.c")
    run("sed 's|/devkit/sdk/bin/cc|/fat/bin/cc|' $r/build.ninja > build.ninja")
    run("ninja -j 1")
    run("./hello", "NINJA_HELLO_OK")
    run("cd /build")
    run("mkdir cmake-demo")
    run("cd cmake-demo")
    run("export r=/out/ports/srvros/cmake")
    run("export CMAKE_ROOT=/out/local/share/cmake-2.8")
    run("cmake -P $r/smoke.cmake", "-- CMAKE_SCRIPT_OK 2.8.12.2")
    # Expand the long configuration flags in the guest to fit its serial line.
    run("export cc=-DCMAKE_C_COMPILER:FILEPATH=/fat/bin/cc")
    run("export makeflag=-DCMAKE_MAKE_PROGRAM=/fat/bin/gmake")
    run("cmake -DCMAKE_SYSTEM_NAME=Generic $cc $makeflag $r/demo", timeout=900)
    run("/fat/bin/gmake", timeout=900)
    run("./hello", "CMAKE_SMOKE_OK")
    run("cd /build")


def check_debugger(run, packages):
    """Inspect an object built on this boot, including GNU debug info when available."""
    run("cp /out/ports/srvros/gdb/probe.c probe.c")
    if {"gcc", "binutils"} <= packages.keys():
        run("gcc -fuse-ld=bfd -g -MMD -MF probe.d -c -o probe.o probe.c")
        run("grep probe.c probe.d")
        run("gcc -fuse-ld=bfd -o probe probe.o")
        run("./probe")
        report = run("addr2line -f -s -j .text -e probe.o 0", "srvr_square")
        if not any(re.fullmatch(rb"probe\.c:[1-9][0-9]*", line) for line in report):
            raise RuntimeError("addr2line did not resolve the GCC source line")
    elif "gcc" in packages:
        run("gcc -O2 -c -o probe.o probe.c")
    else:
        run("cc -c -o probe.o probe.c")
    report = run("gdb -nx -batch -x /out/ports/srvros/gdb/smoke.gdb probe.o")
    if not all(line in report for line in CHECKS["gdb"]):
        raise RuntimeError("incomplete GDB symbol or disassembly check")


def bootstrap_path(report):
    roots = re.findall(rb"^built gcc in (/build/ports-[0-9]{6}/gcc)$",
                       report.replace(b"\r", b""), re.M)
    if len(roots) != 1:
        raise RuntimeError("expected exactly one fresh GCC build")
    return roots[0].decode() + "/build"


def exercise(args):
    base = args.evidence.resolve()
    base.mkdir(parents=True)
    disk = base / "work.exfat"
    shutil.copyfile(args.sources, disk)
    groups = plan(args.suite or ["base"], args.fetch or args.cached)
    recipes = {**PACKAGES, **EXTERNAL}
    packages = {n: recipes[n] for batch in groups.values() for names in batch for n in names}
    versions = closure(packages)
    # Force GCC to create its temporary assembly file next to a persistent
    # output. Never overwrite a project in the copied checkout.
    project = "/out/gcc-check-" + secrets.token_hex(4)
    flags = ["-accel", "kvm"] if args.kvm else []
    flags += [*ovmf_args(), "-drive", f"if=none,id=ports,file={disk},format=raw",
              "-device", "virtio-blk-pci,drive=ports,disable-legacy=on", "-nic", "none"]

    def test(qmp, wait, serial, evidence, output):
        def program(line, markers):
            if not check_program(serial, wait, output, line, markers):
                raise RuntimeError(f"{line} failed during {evidence.name}")

        if UEFI_LOADER not in output:
            raise RuntimeError("expected source-built UEFI loader")
        command(serial, wait, "mount exfat virtio0 /out", b"type=exfat mode=rw", 240)
        if suite == "readback":
            program(project + "/probe", [b"GCC_NATIVE_42"])
            program(project + "/vector", [b"CXX_VECTOR_42"])
        elif suite == "github":
            run = shell(wait, serial, output)
            run("export PATH=/out/local/bin:/fat/bin:/")
            run("cd /build")
            check_incremental_git(run)
            serial.sendall(b"exit\n")
            wait(b"srv> ", 60)
        elif suite is not None:
            program("/fat/bin/sh /out/os/tools/portkit/build.sh single",
                    [b"minigzip 1.3.2 requires zlib", b"flex 2.6.4 requires m4"])
            if network:
                program("/fat/bin/sh -c dhcp", [b"dhcp: 10.0.2.15"])
                for name in (["binutils"] if suite == "bootstrap" else EXTERNAL):
                    program("/build/srvrports fetch " + name, [f"verified {name} {EXTERNAL[name][0]}".encode()])
                    print("Fetched", name, flush=True)
            # A single invocation shares the work tree of common prerequisites.
            for names in groups[suite]:
                expected = []
                for name in names:
                    version, markers = packages[name]
                    if name in existing:
                        expected.append(f"checked {name} {version}".encode())
                    else:
                        expected.extend([*markers, f"installed {name} {version}".encode()])
                start = len(output)
                program("/build/srvrports install " + " ".join(names), expected)
                if suite == "bootstrap" and names == ["gcc"]:
                    folder = bootstrap_path(bytes(output[start:]))
                    run = shell(wait, serial, output)
                    run("cd " + folder)
                    lines = run("sh stage2.sh", "GCC_STAGE2_OK", timeout=10800)
                    for marker in (b"GCC_STAGE2_START", b"GCC_LINKED_cc1", b"GCC_LINKED_cc1plus",
                                   b"GCC_NATIVE_42", b"CXX_NATIVE_42", b"CXX_VECTOR_42"):
                        if marker not in lines:
                            raise RuntimeError(f"missing stage two result {marker!r}")
                    if lines.count(b"GCC_NATIVE_42") != 2:
                        raise RuntimeError("expected stage two C probes with both linkers")
                    serial.sendall(b"exit\n")
                    wait(b"srv> ", 60)
                print("Verified", *names, flush=True)
                existing.update(closure(names))
            # Save this run's manager for verification with an empty /build.
            if suite == next(reversed(groups)):
                program("/fat/bin/cp /build/srvrports /out/local/bin/srvrports", [])
                program("/fat/bin/chmod 755 /out/local/bin/srvrports", [])
        else:
            for name, (version, _) in packages.items():
                program("/out/local/bin/srvrports check " + name, [f"checked {name} {version}".encode()])
            if "python3" in versions:
                check_pdb(serial, wait, "/out/local/bin/python3", "/out/ports/srvros/python3/smoke.py")
            run = shell(wait, serial, output)
            run("export PATH=/out/local/bin:/fat/bin:/")
            run("export M4=/out/local/bin/m4")
            run("cd /build")
            if "parsers" in groups:
                run("awk 'BEGIN {print 6*7}'", "42")
                run("jq -M -n '6*7'", "42")
                run("bison -o parse.c /out/ports/srvros/bison/smoke.y")
                run("cc -o parse parse.c")
                run("./parse", "BISON_SMOKE_OK")
            if "base" in groups:
                run("flex -o again.c /out/ports/srvros/flex/smoke.l")
                run("cc -o again again.c")
                run("./again", "FLEX_SMOKE_42")
                run("samu --version", "1.9.0")
                run("pkg-config --version", "2.5.1")
                run("echo retained > text")
                run("minigzip < text > compressed")
                run("minigzip -d < compressed > copy")
                run("cmp text copy")
            if "git" in packages:
                run("/out/local/bin/git --version", "git version 2.56.1.srvros")
                run("git init repo")
                run("cd repo")
                run("echo hello > example")
                run("git add example")
                run("git ls-files", "example")
                run("cd /build")
            if "automake" in packages:
                run("cp /out/ports/srvros/perl/smoke.pl smoke.pl")
                run("perl smoke.pl", "PERL_STATIC_OK")
                run("autoconf --version", "autoconf (GNU Autoconf) 2.72")
                run("automake --version", "automake (GNU automake) 1.17")
                run("aclocal --version", "aclocal (GNU automake) 1.17")
                run("mkdir project")
                run("cd project")
                run("export recipe=/out/ports/srvros/automake")
                run("cp $recipe/configure.ac configure.ac")
                run("cp $recipe/hello.c hello.c")
                run("sed 's|/devkit/sdk/bin/cc|/fat/bin/cc|' $recipe/Makefile.am > Makefile.am")
                run("export CONFIG_SHELL=/out/local/bin/dash")
                run("export SHELL=$CONFIG_SHELL")
                run("export MAKE=/fat/bin/gmake")
                run("aclocal", timeout=1800)
                run("automake --add-missing --copy", timeout=1800)
                run("autoconf", timeout=1800)
                run("dash ./configure", timeout=1800)
                run("gmake check-local", "AUTOMAKE_HELLO_OK")
                run("cd /build")
            if "gcc" in packages:
                run("export r=/out/ports/srvros/gcc")
                run("gcc -O2 -DEXTERNAL -o multi $r/probe.c $r/multiply.c")
                run("./multi", "GCC_NATIVE_42")
                run("mkdir " + project)
                run("cd " + project)
                run("gcc -O2 -o probe $r/probe.c")
                run("./probe", "GCC_NATIVE_42")
                run("g++ -O2 -o vector $r/container.cpp")
                run("./vector", "CXX_VECTOR_42")
                run("cd /build")
            if "cmake" in packages:
                run("ninja --version", "1.7.2")
                check_build_generators(run)
            if "meson" in packages:
                run("python3 -B -S /out/ports/srvros/python3/smoke.py", "CPYTHON_SMOKE_OK")
                run("python3 -B -S /out/ports/srvros/python3/sqlite_smoke.py write data.db", "CPYTHON_SQLITE_WRITE_OK")
                run("export AR=/fat/bin/ar")
                run("meson setup /out/ports/srvros/meson/demo out")
                run("samu -C out -j 1")
                run("./out/hello", "MESON_SMOKE_OK")
            if "gdb" in packages:
                check_debugger(run, packages)
            if "sqlite" in packages:
                run("sqlite3 -batch -noheader sample.db 'select 6*7;'", "42")
            if "nano" in packages:
                run("cc -o /build/nano-pty /out/ports/srvros/nano/ptycheck.c")
                run("cd /out/local/bin")
                run("/build/nano-pty", "NANO_PTY_OK")
                run("cd /build")
            if "sed" in packages:
                run("/out/local/bin/sed --version", "GNU sed version 4.1.5")
                run("/out/local/bin/sed 's/retained/SED_OK/' text", "SED_OK")
            if "lua" in packages:
                run("/out/local/bin/lua -E -e 'print(6*7)'", "42")
                run("cc -I/out/local/include -o embed /out/ports/srvros/lua/embed.c -L/out/local/lib -llua")
                run("./embed", "LUA_EMBED_OK")
            if "dash" in packages:
                run("/out/local/bin/dash /out/ports/srvros/dash/smoke.sh", "DASH_SMOKE_OK")
            if "binutils" in packages:
                run("c++filt _Z11srvr_squarei", "srvr_square(int)")
            if "muon" in packages:
                run("export recipe=/out/ports/srvros/muon")
                run("sh $recipe/smoke.sh $recipe /out/local/bin/muon /out/local/bin/samu", "MUON_SMOKE_OK")
            if "bash" in packages:
                run("bash -c 'echo BASH_REOPEN_OK'", "BASH_REOPEN_OK")
                run("bsdtar -czf data.tar.gz text")
                run("bsdtar -tf data.tar.gz", "text")
                run("cd /out/ports/srvros/mpc")
                run("cc -I/out/local/include -L/out/local/lib -o /build/test probe.c -lmpc -lmpfr -lgmp")
                run("/build/test", "MPC_SMOKE_OK")
            serial.sendall(b"exit\n")
            wait(b"srv> ", 60)
        sync_disks(serial, wait, ["/out"])

    sessions = [] if args.installed else list(groups)
    sessions.append(None)  # Reopen all installed packages together.
    if "gcc" in packages:
        sessions.append("readback")
    if args.github:
        sessions.append("github")
    for suite in sessions:
        session = "reopen"
        network = suite == "github" or (suite in ("base", "bootstrap") and args.fetch)
        if suite in ("readback", "github"):
            session = suite
        elif suite is not None:
            session = "install" if len(groups) == 1 else "install-" + suite
            existing = installed_roots(disk, packages)
            if suite == "bootstrap" and existing:
                raise RuntimeError("bootstrap requires a source volume without installed GCC or Binutils")
        logs = base / session
        logs.mkdir()
        with tempfile.TemporaryDirectory() as tmp:
            hardware = devices(disk, args.kvm) if network else flags
            run_guest(args.qemu, None, logs, Path(tmp), args.image.resolve(), test,
                      "3072M", usb_boot=True, extra_devices=hardware)
        print(session, "passed", flush=True)
    print(check_clean_image(disk), flush=True)
    with read_disk(disk) as fs:
        for name, version in versions.items():
            header, *lines = fs.read("local/receipts/" + name).decode("ascii").splitlines()
            if header != name + " " + version or not lines:
                raise RuntimeError("invalid receipt for " + name)
            for line in lines:
                digest, path = line.split("  ")
                if hashlib.sha256(fs.read("local/" + path)).hexdigest() != digest:
                    raise RuntimeError("installed file mismatch " + path)
    print("SRVRPORTS_GUEST_OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("sources", type=Path, help="one-volume Git checkout from smoke-git-selfhost-single")
    parser.add_argument("evidence", type=Path)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--kvm", action="store_true")
    parser.add_argument("--suite", choices=SUITES, action="append",
                        help="build group, repeat to use one persistent volume (default base)")
    releases = parser.add_mutually_exclusive_group()
    releases.add_argument("--fetch", action="store_true", help="enable networking for the additional pinned releases")
    releases.add_argument("--cached", action="store_true", help="test the additional packages with /out/distfiles populated")
    parser.add_argument("--installed", action="store_true",
                        help="recheck a previously installed work disk, adding --cached for external packages")
    parser.add_argument("--github", action="store_true",
                        help="after the offline checks, test the installed Git on public cJSON over HTTPS")
    options = parser.parse_args()
    if options.suite and "bootstrap" in options.suite:
        if options.suite != ["bootstrap"] or options.installed:
            parser.error("use --suite bootstrap alone with a fresh source volume")
        if not (options.fetch or options.cached):
            parser.error("bootstrap needs --cached or --fetch for Binutils")
    elif options.suite and "base" not in options.suite and (options.fetch or options.cached):
        parser.error("optional external releases belong to the base suite")
    if options.installed and options.fetch:
        parser.error("--installed only runs offline checks")
    if options.github and "network" not in (options.suite or []):
        parser.error("--github requires --suite network")
    exercise(options)
