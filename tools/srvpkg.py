#!/usr/bin/env python3
"""Build, inspect, or verify a SrvrOS binary package on a development host."""

import argparse
from contextlib import ExitStack
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tarfile
import tempfile
import zlib

import srvpkg_policy


BLOCK = 512
CHUNK = 64 * 1024
SCOPE_LIMITS = {"profile": (258, 32 << 20), "system": (4096, 256 << 20)}
MANIFEST_LIMIT = 2 << 20
SIGNATURE_LIMIT = 4096
PACKAGE_LIMIT = (256 + 12) << 20
PLATFORM = "x86_64-srvros"
ABI = "srvros-static-1"
ROOTS = {"apps", "bin", "include", "lib", "share"}
DOMAIN = b"SRVPKG-MANIFEST-v1\0"
ED25519_SPKI_PREFIX = bytes.fromhex("302a300506032b6570032100")
DEFAULT_VALIDATOR = Path(__file__).resolve().parents[1] / "build/tools/srvapp-host"
PACKAGE_ID = re.compile(r"[a-z][a-z0-9-]*(?:\.[a-z][a-z0-9-]*)+")
VERSION = re.compile(r"(?:0|[1-9][0-9]{0,8})(?:\.(?:0|[1-9][0-9]{0,8})){2}")


class PackageError(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise PackageError(message)


def exact(value, fields, label):
    require(type(value) is dict and value.keys() == set(fields.split()), f"invalid {label} fields")


def integer(value, low, high):
    return type(value) is int and low <= value <= high


def package_id(value):
    return isinstance(value, str) and len(value) <= 63 and PACKAGE_ID.fullmatch(value) is not None


def version(value):
    return isinstance(value, str) and VERSION.fullmatch(value) is not None


def hex_string(value, length):
    return isinstance(value, str) and len(value) == length and re.fullmatch(r"[0-9a-f]+", value) is not None


def json_bytes(value):
    return (json.dumps(value, sort_keys=True, ensure_ascii=True, separators=(",", ":")) + "\n").encode()


def read_json(data):
    def object_pairs(pairs):
        result = {}
        for key, value in pairs:
            require(key not in result, "duplicate JSON key")
            result[key] = value
        return result

    def invalid_number(_value):
        raise PackageError("JSON numbers must be integers")

    try:
        return json.loads(data.decode("utf-8"), object_pairs_hook=object_pairs,
                          parse_float=invalid_number, parse_constant=invalid_number)
    except (UnicodeError, RecursionError, ValueError) as error:
        raise PackageError(f"invalid JSON: {error}") from error


def archive_header(name, size, mode, directory=False):
    member = tarfile.TarInfo(name)
    member.type = tarfile.DIRTYPE if directory else tarfile.REGTYPE
    member.mode, member.size = mode, size
    try:
        return member.tobuf(format=tarfile.USTAR_FORMAT, encoding="ascii", errors="strict")
    except ValueError as error:
        raise PackageError(f"path or size cannot be represented in ustar: {name!r}") from error


def validated_path(value):
    require(isinstance(value, str) and 0 < len(value) <= 255, "invalid payload path length")
    components = value.split("/")
    require(len(components) <= 16 and all(
        component and component not in {".", ".."} and not component.endswith((".", " "))
        and all(32 <= ord(c) <= 126 and c not in '\\:"*?<>|' for c in component)
        for component in components
    ), f"invalid payload path: {value!r}")
    return components


def release_tuple(item, prefix=""):
    return (*map(int, item[prefix + "version"].split(".")), item[prefix + "revision"])


def satisfies(pin, item):
    if pin["id"] != item["id"]:
        return False
    if "before_version" in pin:
        return release_tuple(pin) <= release_tuple(item) < release_tuple(pin, "before_")
    return release_tuple(item) == release_tuple(pin)


def validate_metadata(meta):
    exact(meta, "id name version revision platform abi scope requires applications", "package metadata")
    require(package_id(meta["id"]), "invalid package ID")
    name = meta["name"]
    require(isinstance(name, str) and 1 <= len(name) <= 96 and name == name.strip()
            and all(32 <= ord(c) <= 126 for c in name), "invalid package display name")
    require(version(meta["version"]) and integer(meta["revision"], 1, 2**31 - 1), "invalid package version")
    require(meta["platform"] == PLATFORM and meta["abi"] == ABI, "unsupported platform or ABI")
    require(meta["scope"] in ("profile", "system"), "invalid installation scope")
    require(meta["scope"] == "system" or not meta["id"].startswith("srvros."), "reserved system package ID")
    require(type(meta["requires"]) is list and len(meta["requires"]) <= 64, "invalid dependencies")
    dependencies = {meta["id"]}
    for dependency in meta["requires"]:
        bounded = isinstance(dependency, dict) and "before_version" in dependency
        exact(dependency, "id version revision" + (" before_version before_revision" if bounded else ""), "dependency")
        key = dependency["id"]
        require(package_id(key) and key not in dependencies and version(dependency["version"])
                and integer(dependency["revision"], 1, 2**31 - 1), "invalid or duplicate dependency")
        if bounded:
            require(version(dependency["before_version"]) and integer(dependency["before_revision"], 1, 2**31 - 1)
                    and release_tuple(dependency) < release_tuple(dependency, "before_"), "invalid dependency range")
        dependencies.add(key)
    apps = meta["applications"]
    require(type(apps) is list and len(apps) <= 32, "invalid applications list")
    require(meta["scope"] != "profile" or len(apps) == 1, "profile packages require one application")
    ids, paths = set(), set()
    for app in apps:
        exact(app, "id path", "application declaration")
        key, path = app["id"], app["path"]
        parts = validated_path(path)
        require(len(parts) == 2 and parts[0] == "apps" and len(parts[1]) > 4 and parts[1].endswith(".app"),
                "application must be directly under apps/ and end in .app")
        require(package_id(key) and key not in ids and path.lower() not in paths, "invalid or duplicate application")
        require(meta["scope"] == "system" or not key.startswith("srvros."), "reserved system application ID")
        ids.add(key)
        paths.add(path.lower())


def storage_size(size):
    return BLOCK + ((size + BLOCK - 1) // BLOCK) * BLOCK


def validate_manifest(manifest):
    exact(manifest, "id name version revision platform abi scope requires applications files payload", "manifest")
    validate_metadata({key: value for key, value in manifest.items() if key not in ("files", "payload")})
    count_limit, byte_limit = SCOPE_LIMITS[manifest["scope"]]
    entries = manifest["files"]
    require(type(entries) is list and 0 < len(entries) <= count_limit, "invalid payload entry count")
    apps = {item["path"] for item in manifest["applications"]}
    known = {}
    folded = set()
    total, tar_size = 0, 2 * BLOCK
    previous = ""
    for entry in entries:
        require(type(entry) is dict, "invalid inventory entry")
        directory = entry.get("type") == "directory"
        exact(entry, "path type mode" if directory else "path type mode size sha256", "inventory entry")
        path = entry["path"]
        parts = validated_path(path)
        require(parts[0] in ROOTS and (manifest["scope"] == "system" or parts[0] == "apps"),
                f"path outside package scope: {path!r}")
        require(path > previous and path.lower() not in folded, f"unsorted, duplicate, or case-colliding path: {path!r}")
        previous = path
        folded.add(path.lower())
        parent = path.rpartition("/")[0]
        require((parent and known.get(parent) == "directory") or (not parent and directory),
                f"missing directory for {path!r}")
        if parts[0] == "apps" and len(parts) >= 2:
            require("/".join(parts[:2]) in apps and (len(parts) > 2 or directory), f"undeclared application: {path!r}")
            if manifest["scope"] == "profile":
                require(all(part.lower() != ".srvpkg-receipt" for part in parts[2:]),
                        "reserved profile package receipt path")
                depth = len(parts) - (2 if directory else 3)
                require(depth <= 8, "profile package exceeds app store depth")
        mode = entry["mode"]
        size = 0
        if directory:
            require(integer(mode, 0o755, 0o755), "invalid directory mode")
        else:
            size = entry["size"]
            require(entry["type"] == "file" and type(mode) is int and mode in (0o644, 0o755)
                    and integer(size, 0, byte_limit) and hex_string(entry["sha256"], 64), "invalid regular file entry")
            require(parts[0] != "bin" or mode == 0o755, f"command requires execute permission: {path!r}")
        archive_header(path, size, mode, directory)
        total += size
        tar_size += storage_size(size)
        known[path] = entry["type"]
    require(total <= byte_limit, "payload exceeds scope byte limit")
    for app in apps:
        require(known.get(app + "/Contents/manifest.json") == "file", f"missing application manifest: {app!r}")
    payload = manifest["payload"]
    exact(payload, "size sha256 unpacked_size", "payload descriptor")
    require(integer(payload["size"], 1, PACKAGE_LIMIT) and hex_string(payload["sha256"], 64)
            and integer(payload["unpacked_size"], total, total), "invalid payload descriptor")
    return tar_size


def read_exact(stream, size):
    data = stream.read(size)
    require(len(data) == size, "truncated archive")
    return data


def read_header(stream):
    raw = read_exact(stream, BLOCK)
    require(raw[257:265] == b"ustar\0" + b"00" and raw[156:157] in (b"0", b"5"),
            "expected a regular file or directory ustar header")
    try:
        member = tarfile.TarInfo.frombuf(raw, "ascii", "strict")
    except (tarfile.HeaderError, UnicodeError, ValueError) as error:
        raise PackageError(f"invalid ustar header: {error}") from error
    require(member.size >= 0 and not member.linkname and not member.devmajor and not member.devminor,
            "invalid ustar member metadata")
    # Compare the ordinary pathname encoding to reject hidden text after NUL,
    # directory spelling aliases and alternate numeric encodings.
    expected = archive_header(member.name, member.size, member.mode, member.isdir())
    require(raw == expected, "noncanonical ustar header")
    return member


def padding(size):
    return b"\0" * (-size % BLOCK)


def end_archive(stream):
    require(read_exact(stream, 2 * BLOCK) == b"\0" * (2 * BLOCK) and not stream.read(1),
            "invalid ustar terminator or trailing data")


def small_member(stream, name, limit):
    member = read_header(stream)
    require(member.isfile() and member.name == name and member.mode == 0o644 and member.size <= limit,
            f"invalid or out-of-order {name} member")
    data = read_exact(stream, member.size)
    require(read_exact(stream, len(padding(member.size))) == padding(member.size), "invalid member padding")
    return data


def read_envelope(stream):
    require(small_member(stream, "srvpkg-format", 8) == b"1\n", "unsupported package format")
    manifest_bytes = small_member(stream, "manifest.json", MANIFEST_LIMIT)
    manifest = read_json(manifest_bytes)
    expected_size = validate_manifest(manifest)
    signatures = read_json(small_member(stream, "signatures.json", SIGNATURE_LIMIT))
    validate_signatures(signatures)
    member = read_header(stream)
    require(member.isfile() and member.name == "payload.tar.gz" and member.mode == 0o644
            and member.size == manifest["payload"]["size"], "invalid payload member")
    offset = stream.tell()
    stream.seek(member.size, os.SEEK_CUR)
    require(read_exact(stream, len(padding(member.size))) == padding(member.size), "invalid payload padding")
    end_archive(stream)
    stream.seek(offset)
    return manifest_bytes, manifest, signatures, expected_size


def validate_signatures(signatures):
    require(type(signatures) is list and 1 <= len(signatures) <= 16, "invalid signature count")
    previous = ""
    for item in signatures:
        exact(item, "key_id signature", "signature")
        key = item["key_id"]
        require(hex_string(key, 64) and key > previous and hex_string(item["signature"], 128),
                "invalid, duplicate, or unsorted Ed25519 signature")
        previous = key


def openssl(*arguments):
    try:
        return subprocess.run(["openssl", *arguments], stdin=subprocess.DEVNULL,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False, timeout=30)
    except (OSError, subprocess.TimeoutExpired) as error:
        raise PackageError(f"OpenSSL could not run: {error}") from error


def public_key(path, public):
    options = ("-pubin",) if public else ()
    result = openssl("pkey", *options, "-in", os.fspath(path), "-pubout", "-outform", "DER")
    der = result.stdout
    require(result.returncode == 0 and len(der) == len(ED25519_SPKI_PREFIX) + 32
            and der.startswith(ED25519_SPKI_PREFIX), "expected an Ed25519 PEM key")
    return hashlib.sha256(der).hexdigest(), der


def sign(data, keys, directory):
    message = directory / "message"
    message.write_bytes(DOMAIN + data)
    signatures = []
    for key in keys:
        key_id, _ = public_key(key, public=False)
        result = openssl("pkeyutl", "-sign", "-rawin", "-inkey", os.fspath(key), "-in", os.fspath(message))
        require(result.returncode == 0 and len(result.stdout) == 64, "Ed25519 signing failed")
        signatures.append({"key_id": key_id, "signature": result.stdout.hex()})
    signatures.sort(key=lambda item: item["key_id"])
    validate_signatures(signatures)
    return signatures


def verify_signatures(data, signatures, keys, directory, manifest, archive):
    trusted = {}
    owner = None
    for key in keys:
        with open(key, "rb") as pin:
            raw = pin.read(srvpkg_policy.FEED_LIMIT + 1)
        if raw.startswith((srvpkg_policy.PREFIX, srvpkg_policy.FEED)):
            require(len(keys) == 1, "a publisher policy must be the sole pin")
            policy = (srvpkg_policy.Feed(raw, manifest["scope"]).fresh().policy if raw.startswith(srvpkg_policy.FEED)
                      else srvpkg_policy.Policy(raw, manifest["scope"]))
            der = ED25519_SPKI_PREFIX + policy.select(manifest, archive)
            owner = hashlib.sha256(ED25519_SPKI_PREFIX + bytes.fromhex(policy.owner)).hexdigest()
            trusted[hashlib.sha256(der).hexdigest()] = der
        else:
            fingerprint, der = public_key(key, public=True)
            trusted[fingerprint] = der
    message, key_file, signature = (directory / name for name in ("message", "key.der", "signature"))
    message.write_bytes(DOMAIN + data)
    for item in signatures:
        key = trusted.get(item["key_id"])
        if key is None:
            continue
        key_file.write_bytes(key)
        signature.write_bytes(bytes.fromhex(item["signature"]))
        result = openssl("pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER",
                         "-inkey", os.fspath(key_file), "-in", os.fspath(message), "-sigfile", os.fspath(signature))
        if result.returncode == 0:
            return owner or item["key_id"]
    raise PackageError("no valid signature from a trusted key for this installation scope")


def inflate_payload(stream, expected_size, output):
    inflater = zlib.decompressobj(16 + zlib.MAX_WBITS)
    written = 0
    for chunk in iter(lambda: stream.read(CHUNK), b""):
        while chunk:
            require(not inflater.eof, "multiple gzip members or trailing compressed data")
            data = inflater.decompress(chunk, min(CHUNK, expected_size - written + 1))
            written += len(data)
            require(written <= expected_size and not inflater.unused_data, "gzip payload exceeds its signed bounds")
            output.write(data)
            chunk = inflater.unconsumed_tail
    require(inflater.eof and written == expected_size, "incomplete gzip payload or wrong tar size")
    output.seek(0)


def unpack_payload(stream, descriptor, expected_size, output):
    digest = hashlib.sha256()
    # Verify the exact staged byte stream before handing it to the inflater.
    with tempfile.TemporaryFile() as compressed:
        remaining = descriptor["size"]
        while remaining:
            chunk = read_exact(stream, min(CHUNK, remaining))
            remaining -= len(chunk)
            digest.update(chunk)
            compressed.write(chunk)
        require(digest.hexdigest() == descriptor["sha256"], "compressed payload hash mismatch")
        compressed.seek(0)
        inflate_payload(compressed, expected_size, output)


def payload_members(stream, manifest, scratch, validator, *, stage_system=False):
    # Ordinary verification needs only app trees for the bundle validator.
    # The image builder also needs the remaining verified files in scratch.
    for entry in manifest["files"]:
        member = read_header(stream)
        path = entry["path"]
        require(member.name == path and member.mode == entry["mode"]
                and member.isdir() == (entry["type"] == "directory") and member.size == entry.get("size", 0),
                f"payload header disagrees with signed inventory: {path!r}")
        output = scratch / path if stage_system or path == "apps" or path.startswith("apps/") else None
        if member.isdir():
            if output is not None:
                output.mkdir()
            continue
        digest = hashlib.sha256()
        with ExitStack() as stack:
            file = stack.enter_context(output.open("xb")) if output is not None else None
            remaining = member.size
            while remaining:
                part = read_exact(stream, min(CHUNK, remaining))
                remaining -= len(part)
                digest.update(part)
                if file is not None:
                    file.write(part)
        require(digest.hexdigest() == entry["sha256"], f"file hash mismatch: {path!r}")
        require(read_exact(stream, len(padding(member.size))) == padding(member.size), "invalid file padding")
    end_archive(stream)
    modes = {entry["path"]: entry["mode"] for entry in manifest["files"]}
    for app in manifest["applications"]:
        root = scratch / app["path"]
        try:
            result = subprocess.run([validator, "inspect", root], stdin=subprocess.DEVNULL,
                                    capture_output=True, check=False, timeout=30)
        except (OSError, subprocess.TimeoutExpired) as error:
            raise PackageError(f"app validator unavailable; build build/tools/srvapp-host: {error}") from error
        require(result.returncode == 0, f"invalid application bundle: {app['path']!r}")
        with (root / "Contents/manifest.json").open("rb") as file:
            info = read_json(file.read(4097))
        require(info["id"] == app["id"], f"application ID mismatch: {app['path']!r}")
        require(modes.get(f"{app['path']}/Contents/{info['entry']}") == 0o755,
                f"application entry lacks execute permission: {app['path']!r}")


def source_entries(root, limit, byte_limit):
    require(stat.S_ISDIR(root.lstat().st_mode), "payload root must be a real directory")
    entries, total = [], 0

    def visit(directory):
        nonlocal total
        for child in directory.iterdir():
            path = child.relative_to(root).as_posix()
            validated_path(path)
            info = child.lstat()
            is_dir = stat.S_ISDIR(info.st_mode)
            require(is_dir or stat.S_ISREG(info.st_mode), f"source must be a file or directory: {path!r}")
            require(len(entries) < limit, "source exceeds entry limit")
            mode = 0o755 if is_dir or info.st_mode & 0o111 else 0o644
            size = 0 if is_dir else info.st_size
            total += size
            require(total <= byte_limit, "source exceeds payload size limit")
            entries.append((path, child, info, is_dir, mode, size))
            if is_dir:
                visit(child)

    visit(root)
    return sorted(entries, key=lambda item: item[0]), total


def write_payload(path, root, scope):
    inventory = []
    entries, total = source_entries(root, *SCOPE_LIMITS[scope])
    with path.open("wb") as raw, gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=0) as output:
        for name, source, info, directory, mode, size in entries:
            output.write(archive_header(name, size, mode, directory))
            entry = {"path": name, "type": "directory" if directory else "file", "mode": mode}
            if not directory:
                digest = hashlib.sha256()
                fd = os.open(source, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
                with os.fdopen(fd, "rb") as file:
                    actual = os.fstat(fd)
                    require(stat.S_ISREG(actual.st_mode) and os.path.samestat(info, actual) and actual.st_size == size,
                            f"source changed during packing: {name!r}")
                    remaining = size
                    while remaining:
                        data = read_exact(file, min(CHUNK, remaining))
                        remaining -= len(data)
                        digest.update(data)
                        output.write(data)
                    after = os.fstat(fd)
                    require(not file.read(1) and after.st_mtime_ns == actual.st_mtime_ns
                            and after.st_ctime_ns == actual.st_ctime_ns,
                            f"source changed during packing: {name!r}")
                output.write(padding(size))
                entry.update(size=size, sha256=digest.hexdigest())
            inventory.append(entry)
        output.write(b"\0" * (2 * BLOCK))
    digest = hashlib.sha256()
    with path.open("rb") as compressed:
        for data in iter(lambda: compressed.read(CHUNK), b""):
            digest.update(data)
    return inventory, {"size": path.stat().st_size, "unpacked_size": total, "sha256": digest.hexdigest()}


def write_member(output, name, data):
    output.write(archive_header(name, len(data), 0o644))
    output.write(data)
    output.write(padding(len(data)))


def pack(args, scratch):
    with args.manifest.open("rb") as stream:
        data = stream.read(MANIFEST_LIMIT + 1)
    require(len(data) <= MANIFEST_LIMIT, "source manifest is too large")
    manifest = read_json(data)
    validate_metadata(manifest)
    payload = scratch / "payload.tar.gz"
    manifest["files"], manifest["payload"] = write_payload(payload, args.payload, manifest["scope"])
    size = validate_manifest(manifest)
    # Validate the exact staged bytes before signing them.
    with payload.open("rb") as compressed, tempfile.TemporaryFile() as tar:
        unpack_payload(compressed, manifest["payload"], size, tar)
        payload_members(tar, manifest, scratch, args.bundle_validator)
    data = json_bytes(manifest)
    require(len(data) <= MANIFEST_LIMIT, "generated manifest is too large")
    signatures = json_bytes(sign(data, args.sign_key, scratch))
    require(len(signatures) <= SIGNATURE_LIMIT, "signature table is too large")
    with tempfile.TemporaryDirectory(prefix=".srvpkg-", dir=args.output.parent) as staging:
        temporary = Path(staging) / "package"
        with temporary.open("xb") as archive, payload.open("rb") as compressed:
            write_member(archive, "srvpkg-format", b"1\n")
            write_member(archive, "manifest.json", data)
            write_member(archive, "signatures.json", signatures)
            payload_size = manifest["payload"]["size"]
            archive.write(archive_header("payload.tar.gz", payload_size, 0o644))
            for chunk in iter(lambda: compressed.read(CHUNK), b""):
                archive.write(chunk)
            archive.write(padding(payload_size) + b"\0" * (2 * BLOCK))
            require(archive.tell() <= PACKAGE_LIMIT, "package exceeds transport bound")
            archive.flush()
            os.fsync(archive.fileno())
        os.link(temporary, args.output)
    print(args.output)


def read_package(args, scratch):
    fd = os.open(args.package, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    with os.fdopen(fd, "rb") as package:
        info = os.fstat(package.fileno())
        require(stat.S_ISREG(info.st_mode) and info.st_size <= PACKAGE_LIMIT, "expected a bounded regular package file")
        data, manifest, signatures, size = read_envelope(package)
        if args.command == "inspect":
            print(json.dumps({"format": 1, "manifest": manifest,
                              "signing_keys": [item["key_id"] for item in signatures],
                              "verified": False}, indent=2, sort_keys=True))
            return
        keys = args.system_key if manifest["scope"] == "system" else args.trusted_key + args.system_key
        offset = package.tell()
        package.seek(0)
        digest = hashlib.sha256()
        for block in iter(lambda: package.read(CHUNK), b""):
            digest.update(block)
        package.seek(offset)
        signer = verify_signatures(data, signatures, keys, scratch, manifest, digest.hexdigest())
        with tempfile.TemporaryFile() as tar:
            unpack_payload(package, manifest["payload"], size, tar)
            payload_members(tar, manifest, scratch, args.bundle_validator)
    print(f"Verified {manifest['id']} {manifest['version']}-{manifest['revision']} ({manifest['scope']}, key {signer})")


def main():
    parser = argparse.ArgumentParser(prog="srvpkg", description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    build = commands.add_parser("pack", help="build a signed package from a manifest and payload directory")
    build.add_argument("manifest", type=Path)
    build.add_argument("payload", type=Path)
    build.add_argument("-o", "--output", type=Path, required=True)
    build.add_argument("--sign-key", type=Path, action="append", required=True)
    inspect = commands.add_parser("inspect", help="read unverified metadata without decompressing the payload")
    inspect.add_argument("package", type=Path)
    verify = commands.add_parser("verify", help="check the signature and every payload entry")
    verify.add_argument("package", type=Path)
    verify.add_argument("--trusted-key", type=Path, action="append", default=[], help="trust this key for profile packages")
    verify.add_argument("--system-key", type=Path, action="append", default=[], help="trust this key for system and profile packages")
    for subcommand in (build, verify):
        subcommand.add_argument("--bundle-validator", type=Path, default=DEFAULT_VALIDATOR)
    args = parser.parse_args()
    try:
        with tempfile.TemporaryDirectory(prefix="srvpkg-", dir="/tmp") as directory:
            scratch = Path(directory).resolve()
            if args.command == "pack":
                pack(args, scratch)
            else:
                read_package(args, scratch)
    except (ValueError, OSError, zlib.error) as error:
        print(f"srvpkg: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
