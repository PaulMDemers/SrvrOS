#!/usr/bin/env python3
"""Replay M12 with an existing SrvrOS C++ addon and its locked npm tarball."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

from node_better_sqlite3 import APP, GUEST, PACKAGE, serve_orders, verify_orders
from node_gyp import app_files
from node_linux_apps import App, guest


def stage(args, root):
    app = root / "orders.app"
    shutil.copytree(args.app, app)
    lock = json.loads((app / "package-lock.json").read_text())["packages"][PACKAGE]
    digest = hashlib.sha512(args.package.read_bytes()).digest()
    if lock["integrity"] != "sha512-" + base64.b64encode(digest).decode():
        raise RuntimeError("unexpected better-sqlite3 tarball")
    dest = app / PACKAGE
    with tarfile.open(args.package, "r:gz") as archive:
        for member in archive:
            path = Path(member.name).relative_to("package")
            if ".." in path.parts or not member.isfile():
                continue
            if path == Path("package.json") or (path.parts[0] == "lib" and path.suffix == ".js"):
                (dest / path).parent.mkdir(parents=True, exist_ok=True)
                (dest / path).write_bytes(archive.extractfile(member).read())
    release = dest / "build/Release"
    release.mkdir(parents=True)
    shutil.copyfile(args.addon, release / "better_sqlite3.node")
    disk = root / "orders.exfat"
    subprocess.run([sys.executable, "tools/mk_exfat_image.py", disk,
                    f"node={args.node}", f"--bundle={app}"], check=True)
    return disk


def test(args, root):
    disk = stage(args, root)
    opts = dict(virtio_disk=True, memory="1024M")
    with guest(args, disk, **opts) as (serial, _):
        App(serial, GUEST + "check.js").finish(0, "better-sqlite3 working")
        App(serial, GUEST + "import.js").finish(0, "committed 200 orders with savepoint rollback")
    with app_files(disk) as read:
        verify_orders(read(APP + "orders.db"), False)
    with guest(args, disk, **opts) as (serial, qmp):
        serve_orders(serial, qmp)
    with app_files(disk) as read:
        committed = verify_orders(read(APP + "orders.db"), True)
    with guest(args, disk, **opts) as (serial, _):
        App(serial, GUEST + "audit.js").finish(
            0, "read-only audit verified 201 orders through both bindings")
    with app_files(disk) as read:
        if read(APP + "orders.db") != committed:
            raise RuntimeError("read-only audit modified the database")
    print("dynamic-orders: ok")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("app", "package", "node", "addon", "iso"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--kvm", action="store_true")
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.node.parent) as tmp:
        test(args, Path(tmp))
