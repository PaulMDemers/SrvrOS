"""Build, install and reopen native packages using a private copy of a single source volume."""
import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from devkit_smoke import check_program
from exfat_test_image import check_clean_image
from git_https_smoke import devices, shell
from git_selfhost_smoke import sync_disks
from install_devkit_https import read_disk
from selfhost_smoke import UEFI_LOADER, command, ovmf_args, run_guest

PACKAGES = {"sqlite": ("3.53.1", [b"SQLITE_LIVE_OK"]),
            "nano": ("8.4", [b"NANO_PTY_OK", b"NANO_LIVE_OK"]),
            "sed": ("4.1.5", [b"SED_AUTOTOOLS_OK"]),
            "lua": ("5.4.8", [b"LUA_SCRIPT_OK", b"LUA_EMBED_OK", b"LUA_LIVE_OK"]),
            "dash": ("0.5.12", [b"DASH_SMOKE_OK", b"DASH_LIVE_OK"]),
            "minigzip": ("1.3.2", [b"ZLIB_LIVE_OK", b"MINIGZIP_LIVE_OK"]),
            "pkgconf": ("2.5.1", [b"PKGCONF_OK"]),
            "samurai": ("1.3", [b"SAMU_HELLO_OK", b"SAMU_BUILD_OK"]),
            "flex": ("2.6.4", [b"M4_SMOKE_OK", b"FLEX_SMOKE_42"])}
EXTERNAL = {"bash": ("5.3", [b"BASH_SMOKE_OK"]),
            "bsdtar": ("3.8.12", [b"BSDTAR_SMOKE_OK"]),
            "mpc": ("1.3.1", [b"GMP_LIVE_OK", b"MPFR_LIVE_OK", b"MPC_LIVE_OK"]),
            "binutils": ("2.24", [b"GNU_BINUTILS_OK", b"GNU_MODULE_OK", b"BINUTILS_LIVE_OK"]),
            "muon": ("0.7.1", [b"MUON_BUILD_OK", b"MUON_HEADER_OK", b"MUON_SMOKE_OK"])}
DEPENDENCIES = {"zlib": "1.3.2", "m4": "1.4.6"}


def exercise(args):
    base = args.evidence.resolve()
    base.mkdir(parents=True)
    disk = base / "work.exfat"
    shutil.copyfile(args.sources, disk)
    packages = dict(PACKAGES)
    if args.fetch or args.cached:
        packages.update(EXTERNAL)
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
        if evidence.name == "install":
            program("/fat/bin/sh /out/os/tools/portkit/build.sh single",
                    [b"minigzip 1.3.2 requires zlib", b"flex 2.6.4 requires m4"])
            if args.fetch:
                program("/fat/bin/sh -c dhcp", [b"dhcp: 10.0.2.15"])
                for name in EXTERNAL:
                    program("/build/srvrports fetch " + name, [f"verified {name} {EXTERNAL[name][0]}".encode()])
                    print("Fetched", name, flush=True)
            for name, (version, markers) in packages.items():
                program("/build/srvrports install " + name,
                        [*markers, f"installed {name} {version}".encode()])
                print("Installed", name, flush=True)
            # Save this run's manager for verification with an empty /build.
            program("/fat/bin/cp /build/srvrports /out/local/bin/srvrports", [])
            program("/fat/bin/chmod 755 /out/local/bin/srvrports", [])
        else:
            for name, (version, _) in packages.items():
                program("/out/local/bin/srvrports check " + name, [f"checked {name} {version}".encode()])
            run = shell(wait, serial, output)
            run("export PATH=/out/local/bin:/fat/bin:/")
            run("export M4=/out/local/bin/m4")
            run("cd /build")
            run("flex -o again.c /out/ports/srvros/flex/smoke.l")
            run("cc -o again again.c")
            run("./again", "FLEX_SMOKE_42")
            run("samu --version", "1.9.0")
            run("pkg-config --version", "2.5.1")
            run("echo retained > text")
            run("minigzip < text > compressed")
            run("minigzip -d < compressed > copy")
            run("cmp text copy")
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

    sessions = ("reopen",) if getattr(args, "installed", False) else ("install", "reopen")
    for session in sessions:
        logs = base / session
        logs.mkdir()
        with tempfile.TemporaryDirectory() as tmp:
            hardware = devices(disk, args.kvm) if session == "install" and args.fetch else flags
            run_guest(args.qemu, None, logs, Path(tmp), args.image.resolve(), test,
                      "3072M", usb_boot=True, extra_devices=hardware)
        print(session, "passed", flush=True)
    print(check_clean_image(disk), flush=True)
    with read_disk(disk) as fs:
        versions = {name: v for name, (v, _) in packages.items()}
        versions.update(DEPENDENCIES)
        if "mpc" in packages:
            versions.update(gmp="6.3.0", mpfr="4.2.2")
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
    releases = parser.add_mutually_exclusive_group()
    releases.add_argument("--fetch", action="store_true", help="enable networking for the additional pinned releases")
    releases.add_argument("--cached", action="store_true", help="test the additional packages with /out/distfiles populated")
    parser.add_argument("--installed", action="store_true",
                        help="recheck a previously installed work disk, adding --cached for external packages")
    options = parser.parse_args()
    if options.installed and options.fetch:
        parser.error("--installed only runs offline checks")
    exercise(options)
