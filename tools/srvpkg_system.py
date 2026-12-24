#!/usr/bin/env python3
"""Manage signed add-ons in an offline SrvrOS image build directory."""

import argparse
from contextlib import contextmanager
import fcntl
import hashlib
import io
import os
from pathlib import Path
import stat
import sys
import tempfile

import srvpkg as pkg
import srvpkg_policy
from srvpkg import require

MAX_PACKAGES = 128
MAX_BYTES = 256 << 20
CATALOG = "system-packages.json"


def read_regular(path, limit):
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    with os.fdopen(fd, "rb") as f:
        st = os.fstat(fd)
        require(stat.S_ISREG(st.st_mode) and st.st_size <= limit, f"invalid input file {path}")
        data = f.read(limit + 1)
        require(len(data) == st.st_size, f"input size changed for {path}")
        return data


@contextmanager
def locked(store, write=False):
    if write:
        store.mkdir(mode=0o700, parents=True, exist_ok=True)
    require(store.is_dir() and not store.is_symlink(), "expected an image package directory")
    fd = os.open(store, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX if write else fcntl.LOCK_SH)
        yield
    finally:
        os.close(fd)


def read_catalog(store, create=False):
    try:
        catalog = pkg.read_json(read_regular(store / CATALOG, 1 << 20))
    except FileNotFoundError:
        if create:
            return {"generation": 0, "active": {}, "previous": None, "highest": {}}
        raise
    pkg.exact(catalog, "generation active previous highest", "system catalog")
    require(pkg.integer(catalog["generation"], 1, 2**31 - 1), "invalid system generation")
    for name in ("active", "previous", "highest"):
        entries = catalog[name]
        if name == "previous" and entries is None:
            continue
        require(type(entries) is dict and len(entries) <= (1024 if name == "highest" else MAX_PACKAGES),
                "invalid system catalog size")
        for key, record in entries.items():
            pkg.exact(record, "id version revision archive signer", "system entry")
            require(pkg.package_id(key) and record["id"] == key and pkg.version(record["version"])
                    and pkg.integer(record["revision"], 1, 2**31 - 1)
                    and pkg.hex_string(record["archive"], 64) and pkg.hex_string(record["signer"], 64),
                    "invalid system entry")
    for entries in (catalog["active"], catalog["previous"] or {}):
        for key, record in entries.items():
            floor = catalog["highest"].get(key)
            require(floor and floor["signer"] == record["signer"] and
                    (record == floor or pkg.release_tuple(record) < pkg.release_tuple(floor)),
                    "inconsistent system package history")
    return catalog


def verify(data, keys, scratch):
    stream = io.BytesIO(data)
    raw, manifest, signatures, expected = pkg.read_envelope(stream)
    require(manifest["scope"] == "system", "expected a system package")
    signer = pkg.verify_signatures(raw, signatures, keys, scratch, manifest, hashlib.sha256(data).hexdigest())
    with tempfile.TemporaryFile() as tar:
        pkg.unpack_payload(stream, manifest["payload"], expected, tar)
        pkg.payload_members(tar, manifest, scratch, pkg.DEFAULT_VALIDATOR, stage_system=True)
    record = {k: manifest[k] for k in ("id", "version", "revision")}
    record.update(archive=hashlib.sha256(data).hexdigest(), signer=signer)
    return record, manifest


def check_graph(manifests):
    seen, visiting = set(), set()

    def visit(key):
        if key in seen:
            return
        require(key not in visiting, f"dependency cycle at {key}")
        visiting.add(key)
        for pin in manifests[key]["requires"]:
            dep = pin["id"]
            require(dep in manifests and pkg.satisfies(pin, manifests[dep]), f"{key} needs a compatible {dep}")
            visit(dep)
        visiting.remove(key)
        seen.add(key)

    for key in manifests:
        visit(key)


def materialize(store, entries, keys, root, staged=None):
    """Recheck each archive and its receipt before any files enter the image."""
    require(len(entries) <= MAX_PACKAGES, "too many system packages")
    manifests, paths, owners = {}, {}, set()
    total = 0
    for key, expected in sorted(entries.items()):
        name = expected["archive"] + ".srvpkg"
        source = staged / name if staged and (staged / name).exists() else store / name
        data = read_regular(source, pkg.PACKAGE_LIMIT)
        require(hashlib.sha256(data).hexdigest() == expected["archive"], f"archive mismatch for {key}")
        with tempfile.TemporaryDirectory() as work:
            scratch = Path(work)
            record, manifest = verify(data, keys, scratch)
            require(expected == record, f"receipt mismatch for {key}")
            total += manifest["payload"]["unpacked_size"]
            require(total <= MAX_BYTES, "combined system packages exceed 256 MiB")
            for app in manifest["applications"]:
                require(app["id"] not in owners, f"duplicate application {app['id']}")
                owners.add(app["id"])
            for item in manifest["files"]:
                path = item["path"]
                directory = item["type"] == "directory"
                previous = paths.get(path.lower())
                shared = directory and previous == (path, True) and not path.startswith("apps/")
                require(previous is None or shared, f"system ownership conflict at {path}")
                paths[path.lower()] = (path, directory)
                target = root / path
                if directory:
                    target.mkdir(exist_ok=True)
                else:
                    require(not path.startswith("bin/") or (path.count("/") == 1 and item["size"]),
                            "system commands must be nonempty files directly under bin")
                    with target.open("xb") as output:
                        output.write((scratch / path).read_bytes())
                    target.chmod(item["mode"])
            manifests[key] = manifest
    check_graph(manifests)
    return manifests


def effective_keys(store, keys, work):
    """Use a verified successor of the independently provisioned image pin."""
    try:
        source = pkg.read_json(read_regular(store / "repository/verified/source.json", 256 << 10))
    except FileNotFoundError:
        return keys
    require(isinstance(source, dict), "invalid system package source")
    if "publisher_feed" not in source:
        return keys
    require(len(keys) == 1 and isinstance(source["publisher_feed"], str), "expected a signed system publisher pin")
    initial = srvpkg_policy.Feed(read_regular(keys[0], srvpkg_policy.FEED_LIMIT), "system")
    current = srvpkg_policy.Feed(source["publisher_feed"].encode("ascii"), "system", initial.policy.owner)
    require(current.origin == source.get("origin") and current.policy.data.decode() == source.get("publisher_policy"),
            "conflicting system publisher policy")
    current.follows(initial).fresh()
    path = work / "publisher.feed"
    path.write_bytes(current.data)
    return [path]


def transaction(store, keys, action, inputs):
    with locked(store, True), tempfile.TemporaryDirectory(dir=store) as work:
        catalog = read_catalog(store, create=action == "install")
        proposed = catalog["active"].copy()
        staged = Path(work)
        keys = effective_keys(store, keys, staged)
        if action == "rollback":
            require(catalog["previous"] is not None, "no previous system generation")
            proposed = catalog["previous"]
        elif action == "remove":
            for key in inputs:
                require(key in proposed, f"system package not installed: {key}")
                del proposed[key]
        else:
            seen = set()
            for source in inputs:
                data = read_regular(source, pkg.PACKAGE_LIMIT)
                with tempfile.TemporaryDirectory() as scratch:
                    record, _ = verify(data, keys, Path(scratch))
                key = record["id"]
                require(key not in seen, f"duplicate system package {key}")
                seen.add(key)
                floor = catalog["highest"].get(key)
                if floor:
                    require(floor["signer"] == record["signer"], f"publisher changed for {key}")
                    require(record == floor or pkg.release_tuple(record) > pkg.release_tuple(floor),
                            f"refusing downgrade or changed release of {key}")
                proposed[key] = catalog["highest"][key] = record
                (staged / (record["archive"] + ".srvpkg")).write_bytes(data)
        require(len(catalog["highest"]) <= 1024, "system history is full")
        with tempfile.TemporaryDirectory() as scratch:
            materialize(store, proposed, keys, Path(scratch), staged)
        if proposed == catalog["active"]:
            return catalog
        for path in staged.glob("*.srvpkg"):
            destination = store / path.name
            if destination.exists() or destination.is_symlink():
                require(read_regular(destination, pkg.PACKAGE_LIMIT) == path.read_bytes(), "archive collision")
            else:
                os.link(path, destination)
        require(catalog["generation"] < 2**31 - 1, "system generation exhausted")
        catalog.update(generation=catalog["generation"] + 1, active=proposed,
                       previous=catalog["active"] if catalog["generation"] else None)
        new = staged / CATALOG
        new.write_bytes(pkg.json_bytes(catalog))
        os.replace(new, store / CATALOG)
        return catalog


def load(store, keys, root):
    with locked(store), tempfile.TemporaryDirectory() as work:
        keys = effective_keys(store, keys, Path(work))
        catalog = read_catalog(store)
        manifests = materialize(store, catalog["active"], keys, root)
        return catalog, manifests


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--store", type=Path, required=True)
    parser.add_argument("--system-key", type=Path, required=True, action="append")
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("install").add_argument("inputs", type=Path, nargs="+")
    commands.add_parser("remove").add_argument("inputs", nargs="+")
    commands.add_parser("rollback")
    commands.add_parser("list")
    args = parser.parse_args()
    if args.action == "list":
        with tempfile.TemporaryDirectory() as scratch:
            catalog, _ = load(args.store, args.system_key, Path(scratch))
    else:
        catalog = transaction(args.store, args.system_key, args.action, getattr(args, "inputs", []))
    print(f'System generation {catalog["generation"]}')
    for key, item in sorted(catalog["active"].items()):
        print(f'{key}\t{item["version"]}-{item["revision"]}\t{item["signer"]}')


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as error:
        sys.exit(f"srvpkg-system: {error}")
