"""Exercise the optional source disk across two disposable, offline UEFI boots."""
import argparse
import mmap
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from devkit.stage import BUNDLED, DEFAULT, TOOLS, ordered
from exfat_test_image import ExfatFixture
from selfhost_smoke import ROOT, UEFI_LOADER, command, ovmf_args, run_guest

CHECKS = {
    "bsdtar": [b"BSDTAR_SMOKE_OK"],
    "mpfr": [b"MPFR_SMOKE_OK"],
    "mpc": [b"MPC_SMOKE_OK"],
    "gmp": [b"GMP_SMOKE_OK"],
    "bash": [b"BASH_SMOKE_OK"],
    "binutils": [b"srvr_square(int)", b"srvr_square", b"probe.s:5", b"GNU_BINUTILS_OK",
                 b"DLFCN_SMOKE_OK", b"GNU_MODULE_OK"],
    "git": [b"GIT_HISTORY_OK", b"GIT_MERGE_OK"],
    "nano": [b"NANO_PTY_OK"],
    "python3": [b"CPYTHON_SMOKE_OK"],
    "pkgconf": [b"PKGCONF_OK"],
    "samurai": [b"SAMU_HELLO_OK", b"SAMU_BUILD_OK"],
    "m4": [b"M4_SMOKE_OK", b"ab-cd"],
    "sed": [b"SED_AUTOTOOLS_OK"],
    "autoconf": [b"AUTOCONF_FROZEN", b"REDIRECT_OK", b"AUTOCONF_GENERATED",
                 b"configure: SRVR_CONFIGURE_OK", b"AUTOCONF_OK"],
    "automake": [b"AUTOMAKE_GENERATED", b"AUTOMAKE_HELLO_OK", b"AUTOMAKE_OK"],
    "meson": [b"MESON_SMOKE_OK"],
    "gdb": [b"Dump of assembler code for function srvr_square:",
            b"End of assembler dump.", b"GDB_SCRIPT_OK 42"],
    "gcc": [b"GCC_NATIVE_42", b"CXX_NATIVE_42", b"CXX_VECTOR_42", b"GCC_PORTS_OK"],
    "cmake": [b"-- CMAKE_SCRIPT_OK 2.8.12.2", b"CMAKE_SMOKE_OK"],
    "ninja": [b"NINJA_HELLO_OK", b"NINJA_BUILD_OK"],
    "uclibcxx": [b"UCLIBCXX_SMOKE_42"],
    "dash": [b"DASH_SMOKE_OK"],
    "bison": [b"BISON_SMOKE_OK"],
    "flex": [b"FLEX_SMOKE_42"],
    "perl": [b"PERL_XS_MATCH", b"MINIPERL_OK", b"PERL_STATIC_OK"],
    "lua": [b"42"], "awk": [b"42"], "jq": [b"42"], "sqlite": [b"42"],
}


def check_run(serial, wait, output, script, markers):
    return check_program(serial, wait, output, "/fat/bin/sh /devkit/sdk/" + script, markers)


def check_program(serial, wait, output, program, markers):
    start = len(output)
    command(serial, wait, "run " + program, b"run: pid=", 10800)
    report = bytes(output[start:]).replace(b"\r", b"")
    if not re.search(rb"run: pid=\d+ exited status=0\n", report):
        return False
    if b"bad regular expression" in report or b"Fatal Python error" in report:
        return False
    return all(marker in report.splitlines() for marker in markers)


def check_pdb(serial, wait, python="/devkit/sdk/bin/python3", script="/devkit/sdk/python3/smoke.py"):
    """Stop before smoke.py writes any files, then step through its list comprehension."""
    serial.sendall(f"run {python} -B -S -m pdb {script}\n".encode())
    for cmd, marker in ((b"tbreak 9", b"Breakpoint 1"),
                        (b"continue", b"-> numbers = "),
                        (b"next", b"-> assert sum(numbers)"),
                        (b"p numbers[6] + 6", b"42")):
        wait(b"(Pdb) ", 60)
        serial.sendall(cmd + b"\n")
        wait(marker, 30)
    wait(b"(Pdb) ", 30)
    serial.sendall(b"quit\n")
    wait(b"exited status=0", 30)
    wait(b"srv> ", 30)
    print("Python debugger passed", flush=True)


def integrated_checks(serial, wait, output):
    """Use one interactive shell, one PATH and the same files across tools."""
    serial.sendall(b"run /fat/bin/sh\n")
    wait(b"srvsh ready", 30)
    wait(b" $ ", 30)
    cases = [
        ("", "source /devkit/sdk/env.sh", []),
        ("git/git-smoke", "git show HEAD:topic.txt", [b"topic"]),
        ("bin", "../nano/ptycheck", CHECKS["nano"]),
        ("python3", "python3 -B -S smoke.py", CHECKS["python3"]),
        ("dash", "dash smoke.sh", CHECKS["dash"]),
        ("m4", "m4 --gnu smoke.m4", CHECKS["m4"]),
        ("flex", "flex -o again.c smoke.l && cc -o again again.c && ./again", CHECKS["flex"]),
        ("bison", "bison -o again.c smoke.y && cc -o again again.c && ./again", CHECKS["bison"]),
        ("perl", "perl -Ilib smoke.pl", [b"PERL_STATIC_OK"]),
        ("sed", "sed -n -f smoke.sed smoke.in", CHECKS["sed"]),
        ("autoconf", "autoconf --version", []),
        ("automake", "automake --version && gmake check-local", [b"AUTOMAKE_HELLO_OK"]),
        ("byacc", "byacc -V", []),
        ("awk", 'awk "BEGIN {print 6*7}"', [b"42"]),
        ("lua", 'lua -e "print(6*7)"', [b"42"]),
        ("jq", 'jq -M -n "6*7"', [b"42"]),
        ("sqlite", 'sqlite3 -batch -list -noheader test.db "select i from t;"', [b"42"]),
        ("pkgconf", "PKG_CONFIG_PATH=. pkg-config --modversion demo", [b"2.0"]),
        ("meson", "meson --version && samu -C out && ./out/hello", CHECKS["meson"]),
        ("ninja", "ninja -t clean && ninja -j 1 && ./hello", [b"NINJA_HELLO_OK"]),
        ("cmake", "cmake -P smoke.cmake && ./out/hello", CHECKS["cmake"]),
        ("gcc", "g++ -O2 -o again container.cpp && ./again", [b"CXX_VECTOR_42"]),
        ("uclibcxx", "./smoke", CHECKS["uclibcxx"]),
        ("gdb", "gcc -O2 -c -o again.o probe.c", []),
        ("gdb", "gdb -nx -batch -x smoke.gdb again.o", CHECKS["gdb"]),
    ]
    failed = []
    for folder, action, markers in cases:
        line = f"cd /devkit/sdk/{folder} && {action}" if folder else action
        start = len(output)
        serial.sendall((line + "; echo DEVKIT_STATUS=$?\n").encode())
        wait(b"\nDEVKIT_STATUS=", 300)
        wait(b" $ ", 30)
        report = bytes(output[start:]).replace(b"\r", b"").splitlines()
        if any(marker not in report for marker in [*markers, b"DEVKIT_STATUS=0"]):
            print("FAILED", line, flush=True)
            failed.append(line)
    serial.sendall(b"exit\n")
    wait(b"srv> ", 30)
    if not failed:
        print("Combined toolchain session passed", flush=True)
    return failed


def run(args):
    tools = ordered(args.tools)
    errors = []
    base = args.evidence.resolve()
    base.mkdir(parents=True, exist_ok=False)
    work = base/"work.exfat"
    if args.sources or args.installed:
        shutil.copyfile(args.sources or args.installed, work)
    else:
        subprocess.run([sys.executable, ROOT/"tools/devkit/stage.py", work, "--tools", *tools], check=True)
    flags = ["-accel", "kvm"] if args.kvm else []
    devices = [*flags, *ovmf_args(), "-drive", f"if=none,id=kit,file={work},format=raw",
               "-device", "virtio-blk-pci,drive=kit,disable-legacy=on", "-nic", "none"]

    def test(qmp, wait, serial, evidence, output):
        if UEFI_LOADER not in output:
            raise RuntimeError("expected source-built UEFI loader")
        start = len(output)
        command(serial, wait, "mount exfat virtio0 /devkit", b"type=exfat mode=", 180)
        if b"type=exfat mode=rw" not in output[start:]:
            raise RuntimeError(f"developer volume is read-only during {evidence.name}")
        if evidence.name == "build":
            if not check_run(serial, wait, output, "compiler.sh", [b"DEVKIT_CC_OK"]):
                raise RuntimeError("development compiler failed")
            for name in tools:
                expected = [*CHECKS.get(name, []), ("DEVKIT_"+name.upper()+"_OK").encode()]
                if name == "python3":
                    expected.extend([b"CPYTHON_ZLIB_OK", b"CPYTHON_SQLITE_WRITE_OK"])
                ok = check_run(serial, wait, output, name+"/test.sh", expected)
                print(name, "PASS" if ok else "FAILED", flush=True)
                if not ok:
                    errors.append(name)
            if {"gcc", "binutils"}.issubset(tools) and not {"gcc", "binutils"}.intersection(errors):
                if not check_run(serial, wait, output, "gcc/check-gnu.sh",
                                 [b"gnu.o: gnu.c gnu.h", b"GCC_GNU_C_OK", b"multiply", b"gnu.c:4",
                                  b"GCC_GNU_CXX_OK", b"GCC_GNU_OK"]):
                    errors.append("gcc-gnu")
                else:
                    print("GNU C and C++ linking passed", flush=True)
        else:
            command(serial, wait, "run /devkit/sdk/bin/cc --version", b"SrvrOS cc (TinyCC")
            if "git" in tools and "git" not in errors:
                if not check_run(serial, wait, output, "reopen.sh", [b"GIT_REOPEN_OK"]):
                    raise RuntimeError("persisted Git repository check failed")
            probes = {
                "bsdtar": [("bin/bsdtar -tf /devkit/sdk/bsdtar/demo.tar.gz", [b"demo/src/example.h"])],
                "bash": [("bin/bash -c true", [])],
                "binutils": [("binutils/dltest /devkit/sdk/binutils/add.so", [b"DLFCN_SMOKE_OK"]),
                             ("bin/c++filt _Z11srvr_squarei", [b"srvr_square(int)"]),
                             ("bin/addr2line -f -s -j .text -e /devkit/sdk/binutils/combined.o 0",
                              [b"srvr_square", b"probe.s:5"])],
                "gdb": [("bin/gdb -nx -batch -x /devkit/sdk/gdb/smoke.gdb /devkit/sdk/gdb/probe.o",
                         CHECKS["gdb"])],
                "python3": [("bin/python3 -V", [b"Python 3.10.19"])],
                "gcc": [("bin/gcc -O2 -o /devkit/sdk/gcc/reopen-c /devkit/sdk/gcc/probe.c", []),
                        ("gcc/reopen-c", [b"GCC_NATIVE_42"]),
                        ("bin/g++ -O2 -o /devkit/sdk/gcc/reopen-cxx /devkit/sdk/gcc/container.cpp", []),
                        ("gcc/reopen-cxx", [b"CXX_VECTOR_42"])],
                "ninja": [("bin/ninja --version", [b"1.7.2"])],
                "cmake": [("bin/cmake -P /devkit/sdk/cmake/smoke.cmake", [CHECKS["cmake"][0]])],
            }
            if not args.installed:
                probes["python3"].append(("bin/python3 -B -S /devkit/sdk/python3/sqlite_smoke.py "
                                          "read /devkit/sdk/python3/smoke.db", [b"CPYTHON_SQLITE_READ_OK"]))
            libs = ""
            for lib in ("gmp", "mpfr", "mpc"):
                libs = f" -l{lib}" + libs
                path = f"/devkit/sdk/{lib}"
                probes[lib] = [(f"bin/cc -o {path}/reopen {path}/probe.c{libs}", []),
                               (lib + "/reopen", CHECKS[lib])]
            for name, commands in probes.items():
                if name in tools and name not in errors:
                    for program, markers in commands:
                        if not check_program(serial, wait, output, "/devkit/sdk/" + program, markers):
                            raise RuntimeError("persisted tool failed: " + program)
            if "python3" in tools and "python3" not in errors:
                check_pdb(serial, wait)
            if set(BUNDLED).issubset(tools) and not errors:
                errors.extend(integrated_checks(serial, wait, output))
        command(serial, wait, "fsck /devkit", b"leaks=0 fat=0 errors=0 ok", 180)
        command(serial, wait, "sync", b"sync: complete", 180)

    sessions = ("reboot",) if args.installed else ("build", "reboot")
    for session in sessions:
        logs = base/session
        logs.mkdir()
        with tempfile.TemporaryDirectory() as tmp:
            run_guest(args.qemu, None, logs, Path(tmp), args.image.resolve(), test,
                      "1536M", usb_boot=True, extra_devices=devices)
    with work.open("rb") as stream:
        disk = ExfatFixture(stream.read(512))
        with mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as image:
            disk.data = image
            verify_install(disk, tools, errors)
    if errors:
        raise RuntimeError(f"failed guest checks: {errors}")
    print("Persistent disk checks passed" if args.installed else
          "Offline build, install and persistent disk checks passed")


def verify_install(disk, tools, errors):
    required = {"bin/cc": b"\x7fELF", "lib/libc.a": b"!<arch>\n",
                "lib/libsrvrui.a": b"!<arch>\n", "lib/crt.o": b"\x7fELF"}
    if "gcc" in tools and "gcc" not in errors:
        required.update({"gcc/cc1": b"\x7fELF", "gcc/cc1plus": b"\x7fELF"})
    for lib in ("gmp", "mpfr", "mpc"):
        if lib in tools and lib not in errors:
            required[f"lib/lib{lib}.a"] = b"!<arch>\n"
            if not disk.read(f"sdk/include/{lib}.h"):
                raise RuntimeError("missing installed header for " + lib)
    if "uclibcxx" in tools and "uclibcxx" not in errors:
        required["uclibcxx/libuclibcxx.a"] = b"!<arch>\n"
    for path, magic in required.items():
        if not disk.read("sdk/" + path).startswith(magic):
            raise RuntimeError("developer SDK file mismatch " + path)
    for name in tools:
        if name in errors:
            continue
        for executable in TOOLS[name][0].split():
            data = disk.read(f"sdk/bin/{executable}")
            if data[:4] != b"\x7fELF" or data != disk.read(f"sdk/{name}/{executable}"):
                raise RuntimeError("installed tool mismatch " + executable)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("evidence", type=Path)
    inputs = parser.add_mutually_exclusive_group()
    inputs.add_argument("--sources", type=Path)
    inputs.add_argument("--installed", type=Path,
                        help="retest a private copy of a previous smoke run's work.exfat")
    parser.add_argument("--tools", nargs="+", choices=[*TOOLS, "all"], default=DEFAULT)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--kvm", action="store_true")
    run(parser.parse_args())
