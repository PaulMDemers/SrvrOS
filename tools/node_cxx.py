#!/usr/bin/env python3
"""Run the SrvrOS C++ Node-API package build, importer and HTTP service."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from node_gyp import app_files, main, stage_gyp, tarball
from node_linux_apps import App, forward_port, guest, npm_programs, pack_npm, request


PACKAGES = {
    "node-addon-api": ("8.5.0", "sha512-/bRZty2mXUIFY/xU5HLvveNHlswNJej+RnxBjOMkidWfwZzgTbPG1E3K5TOxRLOR+5hX7bSofy8yf1hZevMS8A=="),
    "node-gyp-build": ("4.8.4", "sha512-LA4ZjwlnUblHVgq0oBF3Jl/6h/Nvs5fzBLwdEF4nuxnFdsfajde4WfxtJr3CaiH+F6ewcIB/q4jQ4UzPyid+CQ=="),
    "csv-parse": ("5.6.0", "sha512-l3nz3euub2QMg5ouu5U09Ew9Wf6/wQ8I++ch1loQ0ljmzhmfZYrH9fflS22i/PQEvsPvxCwxgz5q7UB8K1JO4Q=="),
}
ROUTES = b'{"Dock, North":{"p50":31,"p95":43},"Depot":{"p50":16,"p95":18}}'


def stage_headers(args, root):
    sdk = root / "sdk.app"
    llvm = args.clang / "usr/lib/llvm-14"
    shutil.copytree(llvm / "include/c++/v1", sdk / "cxx")
    shutil.copytree(args.sysroot / "include", sdk / "include")
    shutil.copyfile(args.clang_port / "math.hpp", sdk / "math.hpp")
    (sdk / "builtin").mkdir()
    builtin = llvm / "lib/clang/14.0.6/include"
    for pattern in ("std*.h", "__stddef_max_align_t.h", "limits.h", "float.h"):
        for header in builtin.glob(pattern):
            shutil.copy(header, sdk / "builtin")
    (sdk / "node").mkdir()
    shutil.copy(args.src / "deps/sqlite/sqlite3.h", sdk / "node")
    for name in ("node_api", "node_api_types", "js_native_api", "js_native_api_types"):
        shutil.copy(args.src / "src" / (name + ".h"), sdk / "node")
    for notice in (args.clang / "usr/share/doc").glob("*/copyright"):
        shutil.copyfile(notice, sdk / (notice.parent.name + ".txt"))
    return sdk


def compiler_image(args, root, disk, app):
    npm, tcc = stage_gyp(args, root)
    sdk = stage_headers(args, root)
    subprocess.run([sys.executable, Path(__file__).with_name("mk_exfat_image.py"),
                    args.build / disk, "--node-cxx",
                    *npm_programs(args), f"node-gyp={args.build}/node-gyp",
                    f"tcc={args.tcc}/tcc", f"clang++={args.clang}/clang++",
                    *(f"--bundle={bundle}" for bundle in (npm, tcc, sdk, app))],
                   check=True)


def image(args):
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        root = Path(tmp)
        fixtures = args.port.parent / "cxx"
        app = root / "fleet.app"
        shutil.copytree(fixtures / app.name, app)
        native = fixtures / "transit"
        if any(p.suffix in (".node", ".o") for p in native.rglob("*")):
            raise RuntimeError("expected source-only native package")
        (app / "transit.tgz").write_bytes(pack_npm(native))
        compiler_image(args, root, "cxx.exfat", app)


def verify_disk(disk):
    with app_files(disk) as read:
        packages = json.loads(read("fleet.app/package-lock.json"))["packages"]
        for name, (version, integrity) in PACKAGES.items():
            entry = packages["node_modules/" + name]
            if (entry["version"] != version or entry["resolved"] != tarball(name, version)
                    or entry["integrity"] != integrity):
                raise RuntimeError(f"unexpected lockfile entry for {name}")
        if packages["node_modules/transit"]["resolved"] != "file:transit.tgz":
            raise RuntimeError("unexpected native package source")
        build = "fleet.app/node_modules/transit/build/"
        plan = json.loads(read(build + "srvros.json"))["plan"][0]
        if "-std=c++17" not in plan["cxxflags"] or len(plan["sources"]) != 2:
            raise RuntimeError("unexpected node-gyp configuration")
        obj = read(build + "Release/transit.0.o")
        module = read(build + "Release/transit.node")
        if (not obj.startswith(b"\x7fELF") or obj[16:20] != b"\x01\0>\0" or
                not module.startswith(b"\x7fELF") or module[16:20] != b"\x03\0>\0" or
                b"napi_register_module_v1" not in module or b"nearest_rank" not in module):
            raise RuntimeError("missing x86-64 C++ object or mixed-language addon")
        if read("fleet.app/report.json") != ROUTES:
            raise RuntimeError("incorrect transit report")


def test(args):
    with tempfile.TemporaryDirectory(dir=args.disk.parent) as tmp:
        disk = Path(tmp) / "cxx.exfat"
        shutil.copyfile(args.disk, disk)
        with guest(args, disk, memory="1536M") as (serial, qmp):
            npm = App(serial, "-C /fat/apps/fleet.app install --no-audit --no-fund "
                      "--no-progress --foreground-scripts --loglevel=http", program="npm")
            npm.finish(0, "clang++ built build/Release/transit.0.o",
                       "tcc built build/Release/transit.node", timeout=1800)
            for name, (version, _) in PACKAGES.items():
                if ("GET 200 " + tarball(name, version)).encode() not in npm.data:
                    raise RuntimeError(f"missing public download for {name}")
            importer = App(serial, "/fat/apps/fleet.app/import.js")
            importer.finish(0, "imported transit samples 10", timeout=360)
            server = App(serial, "/fat/apps/fleet.app/server.js")
            port = forward_port(server, qmp, b"transit ready")
            request(port, "GET", "/routes", 200, ROUTES)
            request(port, "POST", "/times", 400, b'{"error":"invalid sample"}', b"[]")
            request(port, "POST", "/times", 200, b'{"p50":7,"p95":4294967295}',
                    b"[4294967295,2,9,7,1]")
            server.finish(0)
        verify_disk(disk)
    print("node-cxx: public dependencies, guest C++ build, CSV, HTTP and disk readback passed")


if __name__ == "__main__":
    main(image, test, ("clang", "clang-port", "sysroot"))
