"""A trusted package pin with append-only key transitions and release bans."""
from datetime import datetime, timedelta, timezone
import hashlib
import ipaddress
from pathlib import Path
import subprocess
import tempfile
import re

PREFIX = b"srvpkg-policy-v1 "
LIMIT = 65536
KEY = r"[0-9a-f]{64}"
ID = r"[a-z][a-z0-9-]*(?:\.[a-z][a-z0-9-]*)+"
NUMBER = r"(?:0|[1-9][0-9]{0,8})"
VERSION = rf"{NUMBER}\.{NUMBER}\.{NUMBER}"


class Policy:
    def __init__(self, data, scope, owner=None):
        if not data.endswith(b"\n") or len(data) > LIMIT or scope not in ("profile", "system"):
            raise ValueError("invalid publisher policy size or scope")
        lines = data[:-1].decode("ascii").split("\n")
        header = re.fullmatch(rf"srvpkg-policy-v1 {scope} ({KEY})", lines[0])
        if not header or owner is not None and header[1] != owner:
            raise ValueError("publisher policy scope or owner mismatch")
        self.data = data
        self.owner = self.active = header[1]
        self.keys = {self.owner}
        self.kept = {}
        self.revoked = set()
        pending = False
        for line in lines[1:]:
            keep = re.fullmatch(rf"keep ({KEY})", line)
            rotate = re.fullmatch(rf"rotate ({KEY})", line)
            revoke = re.fullmatch(rf"revoke ({ID}) ({VERSION}) ([1-9][0-9]{{0,9}})", line)
            if keep and keep[1] not in self.kept:
                self.kept[keep[1]] = self.active
                pending = True
            elif rotate and rotate[1] not in self.keys:
                self.active = rotate[1]
                self.keys.add(self.active)
                pending = False
            elif revoke and not pending and len(revoke[1]) <= 63 and int(revoke[3]) <= 2147483647:
                self.revoked.add(revoke.groups())
            else:
                raise ValueError("invalid publisher policy transition")
        if pending:
            raise ValueError("incomplete publisher key rotation")

    def check(self, manifest):
        release = manifest["id"], manifest["version"], str(manifest["revision"])
        if release in self.revoked:
            raise ValueError("revoked package release " + " ".join(release))

    def select(self, manifest, archive):
        self.check(manifest)
        return bytes.fromhex(self.kept.get(archive, self.active))

    @property
    def digest(self):
        return hashlib.sha256(self.data).hexdigest()


# The first envelope is independently pinned. Later envelopes must verify
# against that key and extend the installed policy, even after expiry.
FEED = b"srvpkg-feed-v1 "
FEED_LIMIT = LIMIT + 640
DOMAIN = "srvpkg-update-v1"
STAMP = "%Y-%m-%dT%H:%M:%SZ"


class Feed:
    def __init__(self, data, scope, owner=None, verify=None):
        if len(data) > FEED_LIMIT:
            raise ValueError("oversized publisher feed")
        line, _, message = data.partition(b"\n")
        if not re.fullmatch(FEED + b"[0-9a-f]{128}", line):
            raise ValueError("invalid publisher feed signature")
        header, _, policy = message.partition(b"\n")
        domain, authority, seq, issued, expires, origin = header.decode("ascii").split(" ")
        host = re.fullmatch(r"https://([A-Za-z0-9.-]{1,253})(?::([0-9]{1,5}))?", origin)
        if (domain != DOMAIN or not re.fullmatch(KEY, authority)
                or not re.fullmatch("[1-9][0-9]{0,9}", seq) or int(seq) > 2147483647
                or not host or not 1 <= int(host[2] or "443") <= 65535):
            raise ValueError("invalid publisher feed header")
        if not re.search("[A-Za-z]", host[1]):
            ipaddress.IPv4Address(host[1])
        elif any(not 0 < len(part) <= 63 or part.startswith("-") or part.endswith("-")
                 for part in host[1].split(".")):
            raise ValueError("invalid publisher feed hostname")
        self.issued = datetime.strptime(issued, STAMP).replace(tzinfo=timezone.utc)
        self.expires = datetime.strptime(expires, STAMP).replace(tzinfo=timezone.utc)
        if (self.issued.strftime(STAMP) != issued or self.expires.strftime(STAMP) != expires
                or not timedelta(0) < self.expires - self.issued <= timedelta(days=7)):
            raise ValueError("invalid publisher feed window")
        self.scope = scope
        self.authority, self.sequence, self.origin = authority, int(seq), origin
        self.policy = Policy(policy, scope, owner)
        self.data = data
        self.digest = hashlib.sha256(data).hexdigest()
        (verify or verify_openssl)(bytes.fromhex(authority), bytes.fromhex(line[len(FEED):].decode()), message)

    def fresh(self, now=None):
        if not self.issued <= (now or datetime.now(timezone.utc)) < self.expires:
            raise ValueError("expired or future publisher feed")
        return self

    def follows(self, old, *, repin=False):
        if (self.origin != old.origin or (not repin and self.authority != old.authority)
                or self.issued < old.issued
                or not self.policy.data.startswith(old.policy.data)
                or self.sequence <= old.sequence and self.data != old.data):
            raise ValueError("publisher feed rollback, fork or authority change")
        return self


def verify_openssl(key, signature, message):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "key.der").write_bytes(bytes.fromhex("302a300506032b6570032100") + key)
        (root / "signature").write_bytes(signature)
        (root / "message").write_bytes(message)
        result = subprocess.run(["openssl", "pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER",
                                 "-inkey", "key.der", "-in", "message", "-sigfile", "signature"],
                                cwd=root, capture_output=True)
        if result.returncode:
            raise ValueError("invalid publisher feed signature")
