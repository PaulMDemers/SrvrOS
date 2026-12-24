#!/usr/bin/env python3
"""Test native node:sqlite and a guest-built compression addon across cold boots."""
from contextlib import closing
import json
from pathlib import Path
import shutil
import sqlite3
import tempfile
import zlib

from node_cxx import compiler_image
from node_gyp import app_files, main
from node_linux_apps import App, forward_port, guest, request

APP = "ledger.app/"
GUEST = "/fat/apps/" + APP
BEFORE = b'{"north":192,"south":128}'
AFTER = b'{"north":175,"south":145}'


def image(args):
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        root = Path(tmp)
        app = root / "ledger.app"
        shutil.copytree(args.port.parent / "sqlite" / app.name, app)
        if (app / "build").exists() or any(app.rglob("*.db")):
            raise RuntimeError("expected unbuilt ledger project and no database")
        # Use the exact zlib checkout already pinned for the SrvrOS SDK.
        source = Path("ports/upstream/zlib")
        (app / "zlib").mkdir()
        for path in [source / "LICENSE", *source.glob("*.h"), *source.glob("*.c")]:
            shutil.copyfile(path, app / "zlib" / path.name)
        compiler_image(args, root, "sqlite.exfat", app)


def verify_build(read):
    base = APP + "build/"
    config = json.loads(read(base + "srvros.json"))
    lib, module = config["plan"]
    if (config["mode"] != "Release" or lib.get("type") != "static_library" or
            lib["name"] != "deflate" or len(lib["sources"]) != 10 or
            module["name"] != "payload" or module["dependencies"] != ["deflate"]):
        raise RuntimeError("incorrect GYP dependency plan")
    build = base + "Release/"
    for obj in [f"deflate.{i}.o" for i in range(10)] + ["payload.0.o"]:
        data = read(build + obj)
        if not data.startswith(b"\x7fELF") or data[16:20] != b"\x01\x00>\x00":
            raise RuntimeError(f"expected x86-64 object {obj}")
    archive = read(build + "libdeflate.a")
    addon = read(build + "payload.node")
    if (not archive.startswith(b"!<arch>\n") or not addon.startswith(b"\x7fELF") or
            addon[16:20] != b"\x03\x00>\x00" or b"napi_register_module_v1" not in addon or
            any(symbol not in archive or symbol not in addon for symbol in (b"compress2", b"uncompress2"))):
        raise RuntimeError("missing static archive or native compression module")


def verify_disk(disk, transferred):
    with app_files(disk) as read:
        verify_build(read)
        data = read(APP + "stock.db")
    if not data.startswith(b"SQLite format 3\0"):
        raise RuntimeError("missing SQLite database")
    # Work on an independent copy. The next VM must see the guest's disk unmodified.
    with closing(sqlite3.connect(":memory:")) as db:
        db.deserialize(data)
        db.execute("PRAGMA query_only=ON")
        if (db.execute("PRAGMA integrity_check").fetchall() != [("ok",)] or
                db.execute("PRAGMA foreign_key_check").fetchall()):
            raise RuntimeError("invalid SQLite database")
        expected = json.loads(AFTER if transferred else BEFORE)
        if dict(db.execute("SELECT site, units FROM stock")) != expected:
            raise RuntimeError("unexpected stock balances")
        records = {}
        for key, site, amount, length, blob in db.execute("SELECT * FROM movement"):
            raw = zlib.decompress(blob)
            if len(raw) != length:
                raise RuntimeError("incorrect BLOB size")
            records[key] = (site, amount, raw.decode())
        wanted = {f"batch-{i}": ("north" if i % 2 else "south", 3 if i % 2 else 2,
                                f"Shipment {i} · " + "parts received " * 12)
                  for i in range(1, 129)}
        if transferred:
            wanted.update(credit=("south", 17, "Received from north"), debit=("north", -17, "Sent to south"))
        if records != wanted:
            raise RuntimeError("unexpected committed records or BLOB contents")
        print("host SQLite verified", len(records), "records and compressed payloads", flush=True)
    return data


def test(args):
    with tempfile.TemporaryDirectory(dir=args.disk.parent) as tmp:
        disk = Path(tmp) / "sqlite.exfat"
        shutil.copyfile(args.disk, disk)
        with guest(args, disk, memory="1536M") as (serial, _):
            App(serial, GUEST + "check.js").finish(0, "native sqlite 3.53.0", timeout=360)
            build = App(serial, "-C /fat/apps/ledger.app rebuild", program="node-gyp")
            build.finish(0, "tcc built build/Release/libdeflate.a",
                         "clang++ built build/Release/payload.0.o",
                         "tcc built build/Release/payload.node", timeout=1200)
            App(serial, GUEST + "import.js").finish(
                0, "stock import committed 128 and rolled back invalid batch", timeout=600)
        verify_disk(disk, False)
        with guest(args, disk, memory="1536M") as (serial, qmp):
            server = App(serial, GUEST + "server.js")
            port = forward_port(server, qmp, b"ledger ready")
            request(port, "GET", "/stock", 200, BEFORE)
            request(port, "POST", "/transfer", 409, BEFORE, b'{"units":999}')
            request(port, "POST", "/transfer", 201, AFTER, b'{"units":17}')
            server.finish(0)
        committed = verify_disk(disk, True)
        with guest(args, disk, memory="1536M") as (serial, _):
            App(serial, GUEST + "audit.js").finish(0, "read-only ledger verified 130 records", timeout=360)
        if verify_disk(disk, True) != committed:
            raise RuntimeError("read-only audit changed the database")
    print("node-sqlite: native SQL, static library, three boots, HTTP and independent database checks passed")


if __name__ == "__main__":
    main(image, test, ("clang", "clang-port", "sysroot"))
