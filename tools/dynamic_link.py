#!/usr/bin/env python3
"""Exercise the SDK linker, optionally with the Node invoice application."""
import argparse
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
import tempfile

from node_gyp import app_files
from node_linux_apps import App, guest


def image(args, root):
    build = args.build
    app = root / "invoice.app"
    (app / "lib").mkdir(parents=True)
    (app / "missing").mkdir()
    for name in ("libprices.so", "consumer.so", "broken.so"):
        shutil.copyfile(build / name, app / name)
    shutil.copyfile(build / "libprices.so", app / "missing/libprices.so")
    # Exercise GNU hash without a section table. Only program headers matter.
    data = bytearray((build / "libscale.so").read_bytes())
    data[40:48] = bytes(8)
    data[58:64] = bytes(6)
    (app / "lib/libscale.so").write_bytes(data)
    (app / "invalid.so").write_bytes(data[:48])
    disk = root / "dl.exfat"
    files = [f"{name}={build / name}" for name in ("dlprobe", "startup", "startup-missing")]
    if args.node:
        files.append(f"node={args.node}")
        shutil.copyfile(build / "invoice.node", app / "invoice.node")
        shutil.copyfile(args.addon, app / "totals.node")
        for name in ("invoice.js", "audit.js"):
            shutil.copyfile(args.app / name, app / name)
    subprocess.run([sys.executable, "tools/mk_exfat_image.py", disk,
                    *files, f"--bundle={app}"], check=True)
    return disk


def test(args, root):
    disk = image(args, root)
    opts = dict(entropy=bool(args.node), virtio_disk=bool(args.node))
    with guest(args, disk, **opts) as (serial, _):
        App(serial, "", program="dlprobe").finish(
            0, "dlprobe: binding, visibility, rollback, thread errors and unload passed")
        missing = App(serial, "", program="startup-missing")
        missing.finish(127, "srvros: dynamic startup failed: Shared object not found: libscale.so")
        if b"dependencies ready" in missing.data:
            raise RuntimeError("main ran with a missing dependency")
        App(serial, "", program="startup").finish(0, "startup: dependencies ready before main")
        if args.node:
            App(serial, "/fat/apps/invoice.app/invoice.js").finish(
                0, "invoice: two native addons committed 3525 cents")
    if args.node:
        with guest(args, disk, **opts) as (serial, _):
            App(serial, "/fat/apps/invoice.app/audit.js").finish(
                0, "invoice: reopened and verified native prices")
        with app_files(disk) as read:
            database = root / "sales.db"
            database.write_bytes(read("invoice.app/sales.db"))
        connection = sqlite3.connect(database)
        try:
            rows = connection.execute("SELECT * FROM sales ORDER BY sku").fetchall()
            if rows != [("beans", 2625), ("tea", 900)]:
                raise RuntimeError(f"unexpected invoices: {rows!r}")
        finally:
            connection.close()
        print("host SQLite verified both invoices")
    print("dynamic-link: ok")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--iso", required=True)
    parser.add_argument("--node", type=Path)
    parser.add_argument("--addon", type=Path)
    parser.add_argument("--app", type=Path)
    parser.add_argument("--kvm", action="store_true")
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    args = parser.parse_args()
    if args.node and not (args.addon and args.app):
        parser.error("--node requires --addon and --app")
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        test(args, Path(tmp))
