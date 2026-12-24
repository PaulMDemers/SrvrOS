#!/usr/bin/env python3
"""Build the guest compiler disk and exercise npm's node-gyp in SrvrOS."""
import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from node_linux_apps import App, Reader, guest, npm_programs, stage_npm


def stage_gyp(args, root):
    npm = stage_npm(args.src / "deps/npm", root)
    modules = npm / "node_modules"
    gyp = modules / "node-gyp"
    if json.loads((gyp / "package.json").read_text())["version"] != "12.3.0":
        raise RuntimeError("review node-gyp backend for new upstream")
    for backend in ("srvros.js", "better-sqlite3.js"):
        shutil.copyfile(args.port / backend, gyp / "lib" / backend)
    for command in ("configure", "build"):
        (gyp / "lib" / (command + ".js")).write_text(
            f"module.exports = require('./srvros').{command}\n")
    shutil.copyfile(args.port / "link-bin.js", modules / "bin-links/lib/link-bin.js")
    # The native /fat/bin/node-gyp takes the place of npm's Unix sh script.
    (modules / "@npmcli/run-script/lib/node-gyp-bin/node-gyp").unlink()
    compiler = root / "tcc.app"
    headers = compiler / "include"
    shutil.copytree(args.tcc / "src/include", headers)
    shutil.copyfile(args.tcc / "src/COPYING", compiler / "COPYING")
    shutil.copyfile(args.compiler_port / "stdint.h", headers / "stdint.h")
    for name in ("node_api", "node_api_types", "js_native_api", "js_native_api_types"):
        shutil.copyfile(args.src / "src" / (name + ".h"), headers / (name + ".h"))
    shutil.copyfile(args.src / "deps/sqlite/sqlite3.h", headers / "sqlite3.h")
    for name in ("assert", "errno", "fcntl", "limits", "locale", "stdlib", "stdio", "string", "time",
                 "wchar", "sys/types"):
        dest = headers / (name + ".h")
        dest.parent.mkdir(exist_ok=True)
        shutil.copyfile(Path("userspace/lib/include") / (name + ".h"), dest)
    (headers / "srvros").mkdir()
    for name in ("path_limits", "exec_limits", "io_limits"):
        shutil.copyfile(Path("shared/include/srvros") / (name + ".h"),
                        headers / "srvros" / (name + ".h"))
    return npm, compiler


def image(args):
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        root = Path(tmp)
        npm, compiler = stage_gyp(args, root)
        subprocess.run([sys.executable, Path(__file__).with_name("mk_exfat_image.py"),
                        args.build / "gyp.exfat", "--node-npm",
                        *npm_programs(args), f"node-gyp={args.build}/node-gyp",
                        f"tcc={args.tcc}/tcc", f"--bundle={npm}", f"--bundle={compiler}",
                        f"--bundle={args.port}/frames.app", f"--bundle={args.port}/stats.app"],
                       check=True)


PACKAGES = {
    "bufferutil": ("4.0.9", "sha512-WDtdLmJvAuNNPzByAYpRo2rF1Mmradw6gvWsQKf63476DDXmomT9zUiGypLcG4ibIM67vhAj8jJRdbmEws2Aqw=="),
    "node-gyp-build": ("4.8.4", "sha512-LA4ZjwlnUblHVgq0oBF3Jl/6h/Nvs5fzBLwdEF4nuxnFdsfajde4WfxtJr3CaiH+F6ewcIB/q4jQ4UzPyid+CQ=="),
    "ws": ("8.18.3", "sha512-PEIGCY5tSlUt50cqyMXfCzX+oOPqN0vuGqWzbcJ2xvnkzkq46oOpz7dQaTDBdfICb4N14+GARUDw2XV2N4tvzg=="),
}
FEED = b"SrvrOS shipping update 101: east 1075g west 830g\n" * 20
SUMMARY = f"20 records, {len(FEED)} bytes"


def tarball(name, version):
    return f"https://registry.npmjs.org/{name}/-/{name}-{version}.tgz"


@contextmanager
def app_files(disk, *, file_limit=4*1024*1024):
    with disk.open("rb") as stream:
        stream.seek(100)
        reader = Reader(stream, f"{int.from_bytes(stream.read(4), 'little'):08x}")

        def read(path, *, missing_ok=False):
            info = (reader.root,)
            for name in ("apps/" + path).split("/"):
                entry = next((e for key, _, e in reader.directory(*info) if key == name), None)
                if entry is None:
                    if missing_ok:
                        return None
                    raise RuntimeError(f"missing {path}")
                info = reader.stream_info(entry)
            return b"".join(part for _, part in reader.chunks(*info, limit=file_limit))

        yield read


def verify_disk(disk):
    with app_files(disk) as read:
        packages = json.loads(read("frames.app/package-lock.json"))["packages"]
        for name, (version, integrity) in PACKAGES.items():
            pkg = packages[f"node_modules/{name}"]
            if (pkg["version"] != version or pkg["integrity"] != integrity or
                    pkg["resolved"] != tarball(name, version)):
                raise RuntimeError(f"unexpected lock entry for {name}")
        for directory, mode, name in (("frames.app/node_modules/bufferutil", "Release", "bufferutil"),
                                      ("stats.app", "Debug", "stats")):
            plan = json.loads(read(f"{directory}/build/srvros.json"))
            elf = read(f"{directory}/build/{mode}/{name}.node")
            if (plan["mode"] != mode or plan["plan"][0]["name"] != name or
                    not elf.startswith(b"\x7fELF") or b"napi_register_module_v1" not in elf):
                raise RuntimeError(f"unexpected build of {name}")
        if (read("frames.app/received.txt") != FEED or
                read("stats.app/report.txt") != SUMMARY.encode()):
            raise RuntimeError("incorrect decoded feed or summary")


def test(args):
    with tempfile.TemporaryDirectory(dir=args.disk.parent) as tmp:
        disk = Path(tmp) / "gyp.exfat"
        shutil.copyfile(args.disk, disk)
        with guest(args, disk, memory="1280M") as (serial, _):
            install = App(serial, "-C /fat/apps/frames.app install --no-audit --no-fund "
                          "--no-progress --foreground-scripts --loglevel=http", program="npm")
            install.finish(0, "tcc built build/Release/bufferutil.node", timeout=1500)
            for name, (version, _) in PACKAGES.items():
                if ("GET 200 " + tarball(name, version)).encode() not in install.data:
                    raise RuntimeError(f"missing registry download for {name}")
            app = App(serial, "/fat/apps/frames.app/frames.js")
            app.finish(0, "native WebSocket frame verified", timeout=300)
            build = App(serial, "-C /fat/apps/stats.app rebuild --debug", program="node-gyp")
            build.finish(0, "tcc built build/Debug/stats.node", timeout=360)
            report = App(serial, "/fat/apps/stats.app/report.js")
            report.finish(0, "feed summary " + SUMMARY, timeout=300)
        verify_disk(disk)
    print("node-gyp: registry, Release and Debug builds, WebSocket feed and readback passed")


def main(image_command=image, test_command=test, extra=()):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(required=True)
    build = commands.add_parser("image")
    for name in ("build", "src", "port", "tcc", "compiler-port", "sh", "env", *extra):
        build.add_argument("--" + name, required=True, type=Path)
    build.set_defaults(run=image_command)
    check = commands.add_parser("test")
    check.add_argument("--disk", type=Path, required=True)
    check.add_argument("--iso", required=True)
    check.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    check.add_argument("--kvm", action="store_true")
    check.set_defaults(run=test_command)
    args = parser.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
