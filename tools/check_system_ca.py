"""Check the public trust snapshot before packing the standard boot image."""
import hashlib
import json
import re
from pathlib import Path
import ssl
import sys


def check_policy(path):
    if path.is_symlink():
        raise ValueError("CA policy must be a regular file")
    if not path.exists():
        return
    policy = path.read_bytes()
    origin, floor, raw = policy.decode("ascii").split("\n")
    if (len(origin) >= 272 or not re.fullmatch(r"https://[A-Za-z0-9.-]+(?::[0-9]{1,5})?", origin)
            or not re.fullmatch("[1-9][0-9]{0,9}", floor) or int(floor) > 2147483647
            or len(raw) > 4096 or "PRIVATE KEY" in raw):
        raise ValueError("expected an HTTPS origin, minimum generation and compact public TUF root")
    root = json.loads(raw)["signed"]
    if (root["_type"] != "root" or root["version"] != 1 or len(root["keys"]) != 4
            or any(set(key["keyval"]) != {"public"} for key in root["keys"].values())):
        raise ValueError("expected a version-one public CA update root")
    print(f"system-ca: update origin {origin}, minimum {floor}, policy SHA-256 {hashlib.sha256(policy).hexdigest()}")


def check(directory):
    check_policy(directory / "ca-update.conf")
    data = (directory / "certs/ca-certificates.crt").read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    notice = (directory / "NOTICE").read_text(encoding="ascii")
    if not notice.endswith("SHA-256\n" + digest + "\n"):
        raise ValueError("system CA bundle differs from the reviewed snapshot in NOTICE")
    if not data or len(data) > 512 * 1024 or b"PRIVATE KEY" in data:
        raise ValueError("expected a public PEM bundle up to 512 KiB")
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.load_verify_locations(cadata=data.decode("ascii"))
    count = data.count(b"-----BEGIN CERTIFICATE-----")
    stats = context.cert_store_stats()
    if not count or stats["x509"] != count or stats["x509_ca"] != count or stats["crl"]:
        raise ValueError("expected distinct CA certificates only")
    print(f"system-ca: {count} roots, SHA-256 {digest}")


if __name__ == "__main__":
    check(Path(sys.argv[1]))
