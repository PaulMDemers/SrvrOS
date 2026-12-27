#!/usr/bin/env python3
"""Drive a guest-built SQLite catalogue and WAL, each larger than guest RAM."""
import argparse
from contextlib import closing
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import tempfile

from inspect_hardware_test import Reader
from node_linux_apps import App, forward_port, guest, request

SCRIPT = "/fat/apps/warehouse.app/warehouse.js"
MEMORY_MIB = 1024
RAM = MEMORY_MIB * 1024**2
MEMORY = f"{MEMORY_MIB}M"


def publish(args, disk):
    with guest(args, disk, virtio_disk=True, memory=MEMORY, crash=True) as (serial, qmp):
        if args.mapped:
            App(serial, "", program="demand").finish(
                0, "EOF padding, rejected protection fault and mapped unlink passed",
                "writable faults, eviction across fork, protection, descriptor aliases and sync passed")
        app = App(serial, SCRIPT + (" mapped" if args.mapped else ""))
        app.wait(b"warehouse ready", timeout=2400)
        writer = forward_port(app, qmp, b"warehouse ready")
        reviewer = forward_port(app, qmp, b"reviewer ready")
        request(reviewer, "POST", "/contend", 200, b"busy")
        request(writer, "POST", "/publish", 200, b"publishing")
        app.wait(b"snapshot blocked checkpoint", timeout=2400)
        request(reviewer, "POST", "/review", 200, b"reviewed", timeout=180)
        request(writer, "POST", "/sync", 200, b"synced", timeout=180)


def recover(args, disk):
    with guest(args, disk, virtio_disk=True, memory=MEMORY) as (serial, _):
        if args.mapped:
            App(serial, "wal", program="demand").finish(
                0, "mapped WAL larger than RAM, checked every frame and both commits", timeout=1200)
        App(serial, SCRIPT + (" recover mapped" if args.mapped else " recover")).finish(
            0, "recovered both warehouse commits", "warehouse checkpoint complete",
            "warehouse verified 17408 objects read-only", timeout=3600)


def extract(disk, directory, *, after):
    """Stream cluster data to independent copies. Never let host SQLite alter the guest disk."""
    with disk.open("rb") as stream:
        reader = Reader(stream, "53525652")
        location = (reader.root,)
        for name in ("apps", "warehouse.app"):
            entry = next(e for key, _, e in reader.directory(*location) if key == name)
            location = reader.stream_info(entry)
        entries = {key: reader.stream_info(e) for key, _, e in reader.directory(*location)}
        base = "warehouse.db"
        size = entries[base][1]
        wal = entries.get(base + "-wal", (0, 0))[1]
        expected_wal = wal == 0 if after else wal > RAM
        if size <= RAM or not expected_wal:
            raise RuntimeError(f"unexpected lengths: database={size}, WAL={wal}, guest RAM={RAM}")
        for name in [base, base + "-wal"] if wal else [base]:
            with (directory / name).open("wb") as output:
                for _, part in reader.chunks(*entries[name], limit=reader.size):
                    output.write(part)
        print(f"guest RAM {RAM}, database {size}, WAL {wal} bytes", flush=True)
        if wal:
            frames, remainder = divmod(wal - 32, 65536 + 24)
            if frames < 17408 or remainder:
                raise RuntimeError("incomplete WAL")
            print(f"extracted {frames} WAL frames", flush=True)
        return directory / base


def verify(path, generation):
    with closing(sqlite3.connect(path)) as db:
        if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
            raise RuntimeError("warehouse integrity check failed")
        rows = db.execute("SELECT * FROM objects ORDER BY id")
        zeros = bytes(59992)
        for i in range(1, 17409):
            tag = f"{generation * 100000 + i:08d}".encode()
            expected = (i, generation, int(generation and i == 17408), tag + zeros)
            if next(rows, None) != expected:
                raise RuntimeError(f"incorrect generation {generation} object {i}")
        if next(rows, None):
            raise RuntimeError("unexpected extra objects")
    print(f"verified all 17408 generation {generation} objects", flush=True)


def check(disk, *, after):
    with tempfile.TemporaryDirectory(dir=disk.parent) as tmp:
        path = extract(disk, Path(tmp), after=after)
        if not after:
            # Open the base under a different name, away from its WAL.
            original = path.with_name("original.db")
            os.link(path, original)
            verify(original, 0)
            original.unlink()
        verify(path, 1)


def test(args):
    with tempfile.TemporaryDirectory(dir=args.disk.parent) as tmp:
        disk = Path(tmp) / "warehouse.exfat"
        subprocess.run(["cp", "--sparse=always", str(args.disk), str(disk)], check=True)
        publish(args, disk)
        check(disk, after=False)
        recover(args, disk)
        check(disk, after=True)
        if shutil.which("fsck.exfat"):
            subprocess.run(["fsck.exfat", "-n", str(disk)], check=True)
        target = "node-mapped-wal" if args.mapped else "node-cached-wal"
        print(f"{target}: multi-process snapshots, commits and cold recovery passed", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--disk", type=Path, required=True)
    parser.add_argument("--iso", required=True)
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--mapped", action="store_true")
    parser.add_argument("--kvm", action="store_true")
    test(parser.parse_args())
