#!/usr/bin/env python3
"""Exercise the C++ SDK through a Node-API addon across two disposable boots."""
import argparse
from contextlib import closing
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
import tempfile

from node_gyp import app_files
from node_linux_apps import App, forward_port, guest, request


def run(args, tmp):
    app = tmp / "quotes.app"
    app.mkdir()
    for name in ("batch.js", "server.js"):
        shutil.copyfile(args.app / name, app / name)
    for name in ("quotes.node", "libquote.so"):
        shutil.copyfile(args.build / name, app / name)
    disk = tmp / "quotes.exfat"
    subprocess.run([sys.executable, "tools/mk_exfat_image.py", disk,
                    f"node={args.node}", f"--bundle={app}", f"exceptions={args.build / 'exceptions'}",
                    f"cxx-start={args.build / 'cxx-start'}", f"libquote.so={args.build / 'libquote.so'}"], check=True)
    with guest(args, disk, virtio_disk=True, memory="1024M") as (serial, _):
        App(serial, "", program="exceptions").finish(
            0, "exceptions: nested rethrow, exception_ptr and RAII passed",
            "exceptions: recovered from thread exhaustion",
            "exceptions: cross-library catch, TLS isolation and deferred unload passed")
        App(serial, "", program="cxx-start").finish(
            0, "startup: imported C++ exception caught",
            "startup: TLS, local static and global destruction passed")
        App(serial, "/fat/apps/quotes.app/batch.js").finish(
            0, "batch: isolated two native workers and committed 3525 cents", timeout=300)
    with guest(args, disk, virtio_disk=True, memory="1024M") as (serial, qmp):
        service = App(serial, "/fat/apps/quotes.app/server.js")
        port = forward_port(service, qmp, b"quotes ready")
        request(port, "POST", "/quote", 422, b"ERR_QUANTITY 3525",
                b'{"sku":"invalid","qty":0,"cents":100}')
        request(port, "POST", "/quote", 422, b"ERR_OVERFLOW 3525",
                b'{"sku":"overflow","qty":2147483647,"cents":150}')
        request(port, "POST", "/quote", 201, b"saved 4125",
                b'{"sku":"coffee","qty":4,"cents":150}')
        service.finish(0, "quotes: rolled back both native exceptions and committed the next request")
    with app_files(disk) as read, closing(sqlite3.connect(":memory:")) as db:
        db.deserialize(read("quotes.app/quotes.db"))
        rows = db.execute("SELECT * FROM quotes ORDER BY sku").fetchall()
        if rows != [("beans", 2625), ("coffee", 600), ("tea", 900)] or (
                db.execute("PRAGMA integrity_check").fetchall() != [("ok",)]):
            raise RuntimeError(f"unexpected persisted invoices: {rows}")
    print("node-exceptions: host SQLite verified 4125 cents, three rows and integrity")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("iso", "build", "node", "app"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--kvm", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        run(args, Path(tmp))
