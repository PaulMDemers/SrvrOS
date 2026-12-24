"""Stage only the public boot pins explicitly provisioned for a local source build."""
import ipaddress
import os
import re
import stat

import srvpkg
import srvpkg_policy
from srvpkg import exact, hex_string, integer, require


PUBLISHER = "srvpkg-system.pub"
POLICY = "srvpkg-system.conf"
ROLES = {"root", "snapshot", "targets", "timestamp"}


def read_optional(path, limit):
    try:
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    except FileNotFoundError:
        return None
    except OSError as error:
        raise ValueError(f"{path} must be a readable regular file, without links") from error
    try:
        info = os.fstat(fd)
        require(stat.S_ISREG(info.st_mode), f"{path} must be a regular file")
        data = os.read(fd, limit + 1)
        require(0 < len(data) == info.st_size <= limit, f"invalid size or incomplete read of {path}")
        return data
    finally:
        os.close(fd)


def check_policy(data):
    # Stage public input only. The live client checks signatures, trust
    # relationships, expiry and generation when it opens the repository.
    origin, floor, raw = data.split(b"\n")
    match = re.fullmatch(r"https://([A-Za-z0-9.-]{1,253})(?::([0-9]{1,5}))?", origin.decode("ascii"))
    require(match and 1 <= int(match[2] or "443") <= 65535, "expected an HTTPS origin without a path")
    if not re.search("[A-Za-z]", match[1]):
        ipaddress.IPv4Address(match[1])
    else:
        require(all(0 < len(label) <= 63 and not label.startswith("-") and not label.endswith("-")
                    for label in match[1].split(".")), "invalid DNS name")
    require(re.fullmatch(b"[1-9][0-9]{0,9}", floor) and int(floor) <= 2147483647,
            "invalid minimum catalog generation")
    require(0 < len(raw) <= 4096, "invalid root length")
    root = srvpkg.read_json(raw)
    exact(root, "signatures signed", "root")
    require(srvpkg.json_bytes(root) == raw + b"\n", "expected a compact public TUF root")
    signed = root["signed"]
    exact(signed, "_type consistent_snapshot expires keys roles spec_version version", "root metadata")
    keys, roles = signed["keys"], signed["roles"]
    require(signed["_type"] == "root" and integer(signed["version"], 1, 2147483647)
            and signed["consistent_snapshot"] is False and signed["spec_version"] == "1.0.31"
            and isinstance(signed["expires"], str)
            and re.fullmatch(r"[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z", signed["expires"])
            and isinstance(keys, dict) and len(keys) == 4 and isinstance(roles, dict) and roles.keys() == ROLES,
            "expected a four-role public TUF root")
    for keyid, key in keys.items():
        exact(key, "keytype keyval scheme", "root key")
        exact(key["keyval"], "public", "root public key")
        require(hex_string(keyid, 64) and key["keytype"] == key["scheme"] == "ed25519"
                and hex_string(key["keyval"]["public"], 64), "expected a public Ed25519 role key")
    for role in roles.values():
        exact(role, "keyids threshold", "root role")
        ids = role["keyids"]
        require(isinstance(ids, list) and len(ids) == 1 and hex_string(ids[0], 64)
                and integer(role["threshold"], 1, 1), "invalid root role")
    signatures = root["signatures"]
    require(isinstance(signatures, list) and len(signatures) == (1 if signed["version"] == 1 else 2),
            "invalid root signature count")
    for item in signatures:
        exact(item, "keyid sig", "root signature")
        require(hex_string(item["keyid"], 64) and hex_string(item["sig"], 128), "invalid root signature")


def read_pins(directory):
    require(not directory.is_symlink(), f"unexpected link to {directory}")
    key = read_optional(directory / PUBLISHER, srvpkg_policy.FEED_LIMIT)
    policy = read_optional(directory / POLICY, 272 + 4096 + 16)
    if key is None:
        require(policy is None, f"{POLICY} requires {PUBLISHER}")
        return {}
    feed = None
    if key.startswith((srvpkg_policy.PREFIX, srvpkg_policy.FEED)):
        try:
            if key.startswith(srvpkg_policy.FEED):
                feed = srvpkg_policy.Feed(key, "system").fresh()
            else:
                srvpkg_policy.Policy(key, "system")
        except ValueError as error:
            raise ValueError(f"invalid {PUBLISHER}: {error}") from error
    else:
        require(re.fullmatch(b"[0-9a-f]{64}\\n?", key), f"{PUBLISHER} must be a 64-digit lowercase hex public key")
    if policy is None:
        return {PUBLISHER: key}
    try:
        check_policy(policy)
        require(not feed or policy.startswith(feed.origin.encode() + b"\n"), "publisher feed origin mismatch")
    except ValueError as error:
        raise ValueError(f"invalid {POLICY}: {error}") from error
    return {PUBLISHER: key, POLICY: policy}


def stage(source, destination):
    pins = read_pins(source)
    destination.mkdir(parents=True, exist_ok=True)
    for name, data in pins.items():
        with (destination / name).open("xb") as stream:
            stream.write(data)
        (destination / name).chmod(0o444)


def writer_flags(source, staged):
    pins = read_pins(source)
    require(pins == read_pins(staged), "conflicting system pins, restage the source boot tree")
    flags = " -DSRVROS_SYSTEM_PUBLISHER" if PUBLISHER in pins else ""
    if POLICY in pins:
        flags += " -DSRVROS_SYSTEM_REPOSITORY"
    return flags
