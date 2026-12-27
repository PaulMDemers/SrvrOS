#!/usr/bin/env python3
"""Compile published C++ addons with npm ci in a fresh SrvrOS guest."""
import hashlib
import json
from pathlib import Path
import shutil
import tempfile

from node_cxx import compiler_image
from node_gyp import app_files, main, tarball
from node_linux_apps import App, forward_port, guest, request

# SHA-256 values for the original source and binding.gyp in each locked tarball.
ADDONS = {
    "microtime": ("microtime", "microtime.cc",
                  "27e63805d57af55c61c2b656adfbd00a7dcd216b95d2919097d52c27c766a90e",
                  "371d183f16613f43f9f02b57d3ec309e2d14f5c543d495c8df760914e6d5ce0e"),
    "msgpackr-extract": ("extract", "extract.cpp",
                         "5d402a20b6b79905eb0f40b0315591d1a676d3cb89e5a494a989eea1e7d5b065",
                         "72b0856ef1d21c3f2d7f45c92276081414ef653ecfe2d490b1f130a630d47799"),
}
APP = "events.app/"
MODULES = APP + "node_modules/"


def image(args):
    app = args.port.parent / "registry/events.app"
    if any(p.name == "node_modules" or p.suffix in (".o", ".node", ".tgz") for p in app.rglob("*")):
        raise RuntimeError("registry fixture must start without installed dependencies")
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        compiler_image(args, Path(tmp), "registry.exfat", app)


def verify_disk(disk, lock):
    with app_files(disk) as read:
        if read(APP + "package-lock.json") != lock:
            raise RuntimeError("npm ci modified the project lockfile")
        for key, pkg in json.loads(lock)["packages"].items():
            if not key or pkg.get("optional"):
                continue
            installed = json.loads(read(APP + key + "/package.json"))
            if installed["version"] != pkg["version"] or "node_modules/" + installed["name"] != key:
                raise RuntimeError(f"unexpected installed version for {key}")
        for name, (target, source, src_hash, gyp_hash) in ADDONS.items():
            base = MODULES + name + "/"
            for file, digest in [("src/" + source, src_hash), ("binding.gyp", gyp_hash)]:
                if hashlib.sha256(read(base + file)).hexdigest() != digest:
                    raise RuntimeError("unexpected source: " + base + file)
            build = base + "build/"
            config = json.loads(read(build + "srvros.json"))
            plan, = config["plan"]
            if (config["mode"] != "Release" or plan["name"] != target or
                    plan["sources"] != ["/fat/apps/" + base + "src/" + source] or
                    any(flag.startswith("-DENABLE_V8_API") for flag in plan["cxxflags"])):
                raise RuntimeError("unexpected build plan for " + name)
            output = build + "Release/" + target
            for suffix, kind in [(".0.o", 1), (".node", 3)]:
                elf = read(output + suffix)
                if (elf[:6] != b"\x7fELF\x02\x01" or elf[16:20] != bytes([kind, 0, 62, 0]) or
                        b"napi_register_module_v1" not in elf):
                    raise RuntimeError("unexpected x86-64 Node-API ELF: " + output + suffix)
        archive = read(APP + "events.msgpack")
        if archive[:1] != b"\x96" or archive.count("Café station".encode()) != 3 or archive.count(b"Waterfront") != 3:
            raise RuntimeError("unexpected MessagePack archive")


def test(args):
    with app_files(args.disk) as read:
        lock = read(APP + "package-lock.json")
    with tempfile.TemporaryDirectory(dir=args.disk.parent) as tmp:
        disk = Path(tmp) / "registry.exfat"
        shutil.copyfile(args.disk, disk)
        with guest(args, disk, memory="1792M") as (serial, qmp):
            npm = App(serial, "-C /fat/apps/events.app ci --omit=optional --no-audit --no-progress "
                      "--foreground-scripts --loglevel=http", program="npm")
            markers = [line for target, *_ in ADDONS.values() for line in
                       (f"clang++ built build/Release/{target}.0.o", f"tcc built build/Release/{target}.node")]
            npm.finish(0, *markers, timeout=2100)
            for key, pkg in json.loads(lock)["packages"].items():
                if not key or pkg.get("optional"):
                    continue
                url = tarball(key.removeprefix("node_modules/"), pkg["version"])
                if pkg["resolved"] != url or ("GET 200 " + url).encode() not in npm.data:
                    raise RuntimeError("missing public download: " + url)
            recorder = App(serial, "/fat/apps/events.app/record.js")
            recorder.finish(0, "recorded station events 6", timeout=360)
            server = App(serial, "/fat/apps/events.app/server.js")
            port = forward_port(server, qmp, b"stations ready")
            request(port, "GET", "/stations", 200, '["Café station","Waterfront"]'.encode())
            request(port, "POST", "/average", 400, b'{"error":"invalid MessagePack"}', b"")
            request(port, "POST", "/average", 404, b'{"error":"unknown station"}', b"\xa4West")
            request(port, "POST", "/average", 200, b'{"count":3,"celsius":21}',
                    b"\xad" + "Café station".encode())
            server.finish(0)
        verify_disk(disk, lock)
    print("node-registry: public C++ sources, npm ci, native MessagePack, clock, HTTP and disk checks passed")


if __name__ == "__main__":
    main(image, test, ("clang", "clang-port", "sysroot"))
