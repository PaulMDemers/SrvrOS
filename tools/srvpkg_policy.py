"""A trusted package pin with append-only key transitions and release bans."""
import hashlib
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
