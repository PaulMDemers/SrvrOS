#!/usr/bin/env python3
"""Measure live Node RSS at a two-process WAL snapshot barrier on Q35."""
import argparse
from contextlib import closing
import gzip
import json
import os
from pathlib import Path
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile

from node_gyp import app_files
from node_linux_apps import App, guest


def measure(args, tmp, node, iso, label, probe=None):
    disk = tmp / (label + ".exfat")
    image = [sys.executable, "tools/mk_exfat_image.py", disk, f"node={node}",
             f"--bundle={tmp / 'sales.app'}"]
    if probe:
        image.append(f"anonymous={probe}")
    subprocess.run(image, check=True)
    print(f"{label} Q35, {args.memory} MiB", flush=True)
    with guest(argparse.Namespace(**{**vars(args), "iso": iso}), disk,
               memory=f"{args.memory}M", virtio_disk=True) as (serial, _):
        if probe:
            App(serial, "", program="anonymous").finish(0, "anonymous: ok")
        command = "/fat/apps/sales.app/report.js"
        report = App(serial, command + (" late-pool" if args.late_pool else ""))
        report.finish(0, "report: WAL snapshot advanced",
                      "report: verified 2048 sales and gzip archive", timeout=360)
        match = re.findall(rb"report: RSS bytes (\d+) (\d+) (\d+)", report.data)
        if len(match) != 1:
            raise RuntimeError("missing or duplicate RSS sample")
        parent, child, combined = map(int, match[0])
        if not parent or not child or parent + child != combined:
            raise RuntimeError("inconsistent process RSS")
    # SQLite needs a file-backed connection to open a WAL-format database.
    with app_files(disk) as read:
        path = tmp / (label + ".db")
        path.write_bytes(read("sales.app/sales.db"))
        wal = read("sales.app/sales.db-wal", missing_ok=True)
        if wal:
            Path(str(path) + "-wal").write_bytes(wal)
        with closing(sqlite3.connect(path)) as db:
            rows = db.execute("SELECT * FROM sales ORDER BY id").fetchall()
            expected = [(i, i * 5 + (125 if i == 1 else 0)) for i in range(1, 2049)]
            if rows != expected or db.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
                raise RuntimeError("invalid persisted sales")
        summary = json.loads(gzip.decompress(read("sales.app/snapshot.gz")))
        if summary != [{"department": d, "amount": sum(i * 5 for i in range(1, 2049) if i % 64 == d)}
                       for d in range(64)]:
            raise RuntimeError("archive differs from original snapshot")
    print(f"{label} verified 2048 sales and 64 department totals, combined RSS {combined} bytes")
    return combined


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("iso", "node", "probe", "app"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--baseline-iso", type=Path)
    parser.add_argument("--baseline-node", type=Path)
    parser.add_argument("--late-pool", action="store_true",
                        help="Start libuv workers only after SQLite opens the database")
    parser.add_argument("--memory", type=int, default=1024)
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--kvm", action="store_true")
    args = parser.parse_args()
    if bool(args.baseline_iso) != bool(args.baseline_node):
        parser.error("provide both the baseline ISO and Node binary")
    with tempfile.TemporaryDirectory(dir=args.node.parent) as tmp:
        root = Path(tmp)
        (root / "sales.app").mkdir()
        shutil.copyfile(args.app, root / "sales.app/report.js")
        if args.baseline_node:
            before = measure(args, root, args.baseline_node, args.baseline_iso, "baseline")
        after = measure(args, root, args.node, args.iso, "current", args.probe)
        if args.baseline_node:
            if after >= before:
                raise RuntimeError("combined resident memory did not decrease")
            print(f"RSS saved {before - after} bytes ({100 * (1 - after / before):.1f}%)")
        print("node-memory: ok")


if __name__ == "__main__":
    main()
