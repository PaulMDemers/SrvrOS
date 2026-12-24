#!/usr/bin/env python3
"""Interrupt live Node transactions and verify recovery on cold QEMU boots."""
import argparse
from contextlib import closing
import os
from pathlib import Path
import shutil
import sqlite3
import tempfile

from node_gyp import app_files
from node_linux_apps import App, forward_port, guest, request

APP = "tickets.app/"
GUEST = "/fat/apps/" + APP


def interrupt(args, disk):
    with guest(args, disk, memory="1536M", crash=True) as (serial, qmp):
        App(serial, "", program="shared-file").finish(
            0, "shared file permissions, private copy, fork, split, sync and reopen passed")
        server = App(serial, GUEST + "server.js")
        port = forward_port(server, qmp, b"tickets ready")
        desk = forward_port(server, qmp, b"second desk ready")
        request(port, "POST", "/contend", 200, b"both writers busy")
        request(desk, "POST", "/observe", 200, b"snapshots pinned")
        snapshot = b'{"snapshot":0,"current":1}'
        request(port, "GET", "/sales", 200, b'{"snapshot":0,"current":0}')
        request(port, "POST", "/seat/1", 201, snapshot)
        request(port, "POST", "/seat/1", 409, snapshot)
        request(port, "GET", "/sales", 200, snapshot)
        request(port, "POST", "/checkpoint", 200, b"remote readers blocked checkpoint and commit")
        request(desk, "POST", "/seat/2", 201, b"second sale committed")
        request(port, "POST", "/batch", 202, b'{"pending":true}')
        server.wait(b"transactions open after sync")
        request(desk, "POST", "/audit", 200, b"two visible sales")


def verify_sql(path, sold, mode):
    # SQLite may checkpoint, delete a WAL or replay a hot journal on open.
    # Always work on separate host copies, preserving the actual guest bytes.
    with closing(sqlite3.connect(path)) as db:
        if db.execute("PRAGMA journal_mode").fetchone() != (mode,):
            raise RuntimeError(f"unexpected journal mode for {path.name}")
        if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
            raise RuntimeError(f"integrity check failed for {path.name}")
        expected = [(i, f"customer-{i}" if i <= sold else None, bytes([i]) * 3072)
                    for i in range(1, 17)]
        if db.execute("SELECT * FROM seat ORDER BY id").fetchall() != expected:
            raise RuntimeError(f"incorrect ticket data in {path.name}")


def check_interruption(disk):
    with app_files(disk) as read:
        base = read(APP + "tickets.db")
        wal = read(APP + "tickets.db-wal")
        standby = read(APP + "standby.db")
        journal = read(APP + "standby.db-journal")
    if len(wal) < 32 or int.from_bytes(wal[:4], "big") not in (0x377f0682, 0x377f0683):
        raise RuntimeError("missing WAL header")
    page = int.from_bytes(wal[8:12], "big")
    if page != 4096 or (len(wal) - 32) % (page + 24):
        raise RuntimeError("unexpected WAL page size or incomplete frame")
    # A commit frame has a nonzero database size. With a freshly
    # truncated log, all frames after the last commit belong to the
    # interrupted batch. Check that it really reached the media.
    frames = range(32, len(wal), page + 24)
    commits = [i for i in frames if int.from_bytes(wal[i+4:i+8], "big")]
    if (not commits or commits[-1] == frames[-1] or
            b"pending" not in wal[commits[-1] + page + 24:] or
            any(wal[i+8:i+16] != wal[16:24] for i in frames)):
        raise RuntimeError("expected committed and uncommitted WAL frames")
    if not journal.startswith(bytes.fromhex("d9d505f920a163d7")) or b"pending" not in standby:
        raise RuntimeError("expected dirty standby pages and a hot rollback journal")
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "base.db").write_bytes(base)
        verify_sql(root / "base.db", 0, "wal")
        (root / "tickets.db").write_bytes(base)
        (root / "tickets.db-wal").write_bytes(wal)
        (root / "standby.db").write_bytes(standby)
        (root / "standby.db-journal").write_bytes(journal)
        verify_sql(root / "tickets.db", 2, "wal")
        verify_sql(root / "standby.db", 0, "delete")
    print("host recovered both sales from", len(frames), "WAL frames and replayed the hot journal", flush=True)


def check_clean(disk):
    with app_files(disk) as read:
        files = {name: read(APP + name) for name in ("tickets.db", "standby.db")}
        for name in ("tickets.db-wal", "standby.db-journal"):
            if read(APP + name, missing_ok=True):
                raise RuntimeError("unexpected journal after checkpoint: " + name)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        for name, data in files.items():
            (root / name).write_bytes(data)
        verify_sql(root / "tickets.db", 3, "wal")
        verify_sql(root / "standby.db", 1, "delete")
    print("host verified both checkpointed files and all 32 tickets", flush=True)
    return files


def test(args):
    with tempfile.TemporaryDirectory(dir=args.disk.parent) as tmp:
        disk = Path(tmp) / "wal.exfat"
        shutil.copyfile(args.disk, disk)
        interrupt(args, disk)
        check_interruption(disk)
        with guest(args, disk) as (serial, _):
            App(serial, GUEST + "recover.js").finish(
                0, "recovered both committed sales and rolled back standby",
                "new sales committed and WAL truncated", timeout=480)
        committed = check_clean(disk)
        with guest(args, disk) as (serial, _):
            App(serial, GUEST + "audit.js").finish(
                0, "audited both recovered databases read-only", timeout=360)
        if check_clean(disk) != committed:
            raise RuntimeError("read-only audit modified the database files")
    print("node-wal: shared mappings, two Node processes, snapshots, exclusion, crash recovery and checkpoint passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--disk", type=Path, required=True)
    parser.add_argument("--iso", required=True)
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--kvm", action="store_true")
    test(parser.parse_args())
