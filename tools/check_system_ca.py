"""Check the public trust snapshot before packing the standard boot image."""
import hashlib
from pathlib import Path
import ssl
import sys


def check(directory):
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
