#!/usr/bin/env python3
"""Build the public better-sqlite3 package in SrvrOS and test order persistence."""
from contextlib import closing
import hashlib
import json
from pathlib import Path
import sqlite3
import shutil
import tempfile

from node_cxx import compiler_image
from node_gyp import app_files, main, tarball
from node_linux_apps import App, forward_port, guest, request

APP = "orders.app/"
GUEST = "/fat/apps/" + APP
PACKAGE = "node_modules/better-sqlite3"
BEFORE = b'{"count":200,"cents":220000,"available":[300,400]}'
AFTER = b'{"count":201,"cents":222625,"available":[297,400]}'


def image(args):
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        compiler_image(args, Path(tmp), "better.exfat", args.port.parent / "better/orders.app")


def install(serial):
    npm = App(serial, "-C " + GUEST + " ci --ignore-scripts --maxsockets=1 --no-audit "
              "--loglevel=http", program="npm")
    npm.finish(0, timeout=2400)
    for name, version in (("better-sqlite3", "13.2.0"), ("node-addon-api", "8.9.2")):
        if ("GET 200 " + tarball(name, version)).encode() not in npm.data:
            raise RuntimeError("missing public download for " + name)
    build = App(serial, "-C " + GUEST + PACKAGE + " rebuild", program="node-gyp")
    build.finish(0, "clang++ built build/Release/better_sqlite3.0.o",
                 "tcc built build/Release/better_sqlite3.node", timeout=1800)
    App(serial, GUEST + "check.js").finish(0, "better-sqlite3 working", timeout=300)


def verify(disk, lock, committed):
    with app_files(disk) as read:
        if read(APP + "package-lock.json") != lock:
            raise RuntimeError("guest modified the registry lock")
        for key, entry in json.loads(lock)["packages"].items():
            if key and json.loads(read(APP + key + "/package.json"))["version"] != entry["version"]:
                raise RuntimeError("wrong version for " + key)
        base = APP + PACKAGE + "/"
        for file, digest in [
            ("binding.gyp", "a265a08fb92d0bbb93f596a53134e58ea89c74faec771725dec6940cea63be3f"),
            ("src/better_sqlite3.cpp", "1ad1f6729e0884e1a8496b4f0d47a9a576de6e5f9939e0850cf6dcb1e2251d0f"),
        ]:
            if hashlib.sha256(read(base + file)).hexdigest() != digest:
                raise RuntimeError("unexpected registry source: " + file)
        config = json.loads(read(base + "build/srvros.json"))
        plan, = config["plan"]
        if (plan["name"] != "better_sqlite3" or config["mode"] != "Release" or
                plan["sources"] != ["/fat/apps/" + base + "build/srvros/better_sqlite3.cpp"] or
                plan["libraries"] != ["-lsqlite3"] or
                not {"-DNAPI_VERSION=10", "-std=c++20"}.issubset(plan["cxxflags"])):
            raise RuntimeError("unexpected better-sqlite3 build plan")
        for suffix, kind in ((".0.o", 1), (".node", 3)):
            elf = read(base + "build/Release/better_sqlite3" + suffix)
            if (elf[:6] != b"\x7fELF\x02\x01" or elf[16:20] != bytes([kind, 0, 62, 0]) or
                    any(symbol not in elf for symbol in (b"napi_register_module_v1", b"sqlite3_open_v2",
                                                         b"sqlite3_randomness", b".init_array"))):
                raise RuntimeError("missing guest C++ object or shared module")
        data = read(APP + "orders.db")

    return verify_orders(data, committed)


def verify_orders(data, committed):
    with closing(sqlite3.connect(":memory:")) as db:
        db.deserialize(data)
        db.execute("PRAGMA query_only=ON")
        if (db.execute("PRAGMA integrity_check").fetchall() != [("ok",)] or
                db.execute("PRAGMA foreign_key_check").fetchall()):
            raise RuntimeError("invalid orders database")
        products = db.execute("SELECT * FROM product ORDER BY sku").fetchall()
        if products != [("beans", 875, 297 if committed else 300), ("tea", 450, 400)]:
            raise RuntimeError("incorrect inventory or prices")
        expected = {f"batch-{i}": ("beans", 2) if i % 2 else ("tea", 1) for i in range(1, 201)}
        if committed:
            expected["web-1"] = ("beans", 3)
        for key, sku, qty, blob in db.execute("SELECT * FROM orders"):
            if (expected.pop(key, None) != (sku, qty) or
                    blob != f"Café · {key}\0{sku} × {qty}".encode()):
                raise RuntimeError("unexpected order or receipt")
        if expected:
            raise RuntimeError("missing orders")
    print("host SQLite verified", 201 if committed else 200, "orders and receipts", flush=True)
    return data


def serve_orders(serial, qmp):
    server = App(serial, GUEST + "server.js")
    port = forward_port(server, qmp, b"orders ready")
    request(port, "GET", "/orders", 200, BEFORE)
    request(port, "POST", "/orders", 409, BEFORE, b'{"id":"batch-2","sku":"beans","qty":8}')
    request(port, "POST", "/orders", 409, BEFORE, b'{"id":"web-1","sku":"tea","qty":501}')
    request(port, "POST", "/orders", 201, AFTER, b'{"id":"web-1","sku":"beans","qty":3}')
    server.finish(0, "mixed WAL snapshot verified")


def test(args):
    with app_files(args.disk) as read:
        lock = read(APP + "package-lock.json")
    with tempfile.TemporaryDirectory(dir=args.disk.parent) as tmp:
        disk = Path(tmp) / "better.exfat"
        shutil.copyfile(args.disk, disk)
        with guest(args, disk, memory="1792M") as (serial, _):
            install(serial)
            App(serial, GUEST + "import.js").finish(
                0, "committed 200 orders with savepoint rollback", timeout=600)
        verify(disk, lock, False)
        with guest(args, disk, memory="1792M") as (serial, qmp):
            serve_orders(serial, qmp)
        committed = verify(disk, lock, True)
        with guest(args, disk, memory="1792M") as (serial, _):
            App(serial, GUEST + "audit.js").finish(
                0, "read-only audit verified 201 orders through both bindings", timeout=360)
        if verify(disk, lock, True) != committed:
            raise RuntimeError("read-only audit modified the database")
    print("node-better-sqlite3: public install, guest build, orders, HTTP and three boots passed")


if __name__ == "__main__":
    main(image, test, ("clang", "clang-port", "sysroot"))
