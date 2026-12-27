#!/usr/bin/env python3
"""Exercise growing shared files and a multi-region SQLite WAL on SrvrOS."""
import argparse
from contextlib import closing
import os
from pathlib import Path
import shutil
import sqlite3
import tempfile

from node_gyp import app_files
from node_linux_apps import App, forward_port, guest, request

DATABASE = "archive.app/archive.db"
SCRIPT = "/fat/apps/archive.app/archive.js"
OLD_LIMIT = 16 * 1024 * 1024


def verify(data, wal, version):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "archive.db"
        path.write_bytes(data)
        if wal:
            (path.parent / "archive.db-wal").write_bytes(wal)
        with closing(sqlite3.connect(path)) as db:
            if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
                raise RuntimeError("archive integrity check failed")
            rows = db.execute("SELECT * FROM records ORDER BY id")
            for i in range(1, 4609):
                payload = f"{i + version * 10000:08}".encode() + bytes(3832)
                if next(rows, None) != (i, version, int(version and i == 4608), payload):
                    raise RuntimeError(f"incorrect archive record {i} for version {version}")
            if next(rows, None) is not None:
                raise RuntimeError("unexpected extra records")


def test(args, disk):
    with guest(args, disk, memory="2048M", crash=True) as (serial, qmp):
        App(serial, "", program="growth").finish(
            0, "17 MiB shared growth, fork, range failure, writeback and reopen passed", timeout=240)
        app = App(serial, SCRIPT)
        app.wait(b"publisher ready", timeout=480)
        publisher = forward_port(app, qmp, b"publisher ready")
        report = forward_port(app, qmp, b"report ready")
        request(report, "POST", "/contend", 200, b"writer busy")
        request(publisher, "POST", "/publish", 200, b"published, reader blocked checkpoint", timeout=300)
        request(report, "POST", "/review", 200, b"snapshot advanced and reviewed", timeout=300)
        request(publisher, "POST", "/sync", 200, b"synced both commits", timeout=300)
    recover(args, disk)


def recover(args, disk):
    with app_files(disk, file_limit=32 * 1024 * 1024) as read:
        base = read(DATABASE)
        wal = read(DATABASE + "-wal")
        index = read(DATABASE + "-shm")
    if min(len(base), len(wal)) <= OLD_LIMIT:
        raise RuntimeError("neither file may remain within the old limit")
    frames, rem = divmod(len(wal) - 32, 4096 + 24)
    if rem or not 4062 < frames <= 4062 + 4096 or len(index) != 2 * 32768:
        raise RuntimeError(f"unexpected WAL layout: {frames} frames, {len(index)} index bytes")
    verify(base, None, 0)
    verify(base, wal, 1)
    print(f"verified {len(base)} database bytes, {len(wal)} WAL bytes, {frames} frames, "
          f"{len(index)} index bytes", flush=True)
    with guest(args, disk, memory="1536M") as (serial, _):
        App(serial, SCRIPT + " recover").finish(
            0, "recovered, checkpointed and reopened 4608 records", timeout=600)
    with app_files(disk, file_limit=32 * 1024 * 1024) as read:
        data = read(DATABASE)
        if len(data) <= OLD_LIMIT or read(DATABASE + "-wal", missing_ok=True):
            raise RuntimeError("expected a large checkpointed archive with an empty WAL")
    verify(data, None, 1)
    print("node-large-wal: all 4608 records and both commits verified after cold recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--disk", type=Path, required=True)
    parser.add_argument("--iso", required=True)
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--kvm", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.disk.parent) as tmp:
        test(args, Path(shutil.copyfile(args.disk, Path(tmp) / "archive.exfat")))
