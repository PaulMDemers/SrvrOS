"""Local source-boot staging contracts. Trust verification runs in srvpkg."""
import os
from pathlib import Path
import stat
import tempfile
import unittest

import srvpkg
import system_pins as pins


def policy(version=1):
    # Synthetic public fields for format checks. These signatures grant no trust.
    keys, roles = {}, {}
    for i, name in enumerate(sorted(pins.ROLES), 1):
        keyid = f"{i:064x}"
        keys[keyid] = {"keytype": "ed25519", "scheme": "ed25519", "keyval": {"public": keyid}}
        roles[name] = {"keyids": [keyid], "threshold": 1}
    signed = {"_type": "root", "consistent_snapshot": False, "expires": "2035-01-01T00:00:00Z",
              "spec_version": "1.0.31", "version": version, "keys": keys, "roles": roles}
    signatures = [{"keyid": roles["root"]["keyids"][0], "sig": "ab" * 64}]
    if version > 1:
        signatures.append({"keyid": "cd" * 32, "sig": "ef" * 64})
    return b"https://packages.example.org:8443\n2\n" + srvpkg.json_bytes({"signed": signed, "signatures": signatures})[:-1]


class PinTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.source = Path(temp.name) / "etc"
        self.source.mkdir()
        self.dest = Path(temp.name) / "staged"
        self.key = self.source / pins.PUBLISHER
        self.policy = self.source / pins.POLICY

    def stage(self):
        pins.stage(self.source, self.dest)
        return pins.writer_flags(self.source, self.dest).split()

    def test_default_and_key_only(self):
        self.assertEqual(self.stage(), [])
        self.assertEqual(list(self.dest.iterdir()), [])
        self.key.write_bytes(b"ab" * 32)
        self.assertEqual(self.stage(), ["-DSRVROS_SYSTEM_PUBLISHER"])
        self.assertFalse((self.dest / pins.POLICY).exists())

    def test_system_signer_policy(self):
        data = b"srvpkg-policy-v1 system " + b"af" * 32 + b"\nrotate " + b"bf" * 32 + b"\n"
        self.key.write_bytes(data)
        self.assertEqual(self.stage(), ["-DSRVROS_SYSTEM_PUBLISHER"])
        self.assertEqual((self.dest / pins.PUBLISHER).read_bytes(), data)
        self.key.write_bytes(data.replace(b"system", b"profile"))
        with self.assertRaisesRegex(ValueError, pins.PUBLISHER):
            pins.read_pins(self.source)

    def test_public_pair_and_rotation(self):
        self.key.write_bytes(b"ac" * 32 + b"\n")
        (self.source / "private.pem").write_text("must stay on the host")
        for version in (1, 2):
            self.dest = self.source.parent / f"stage-{version}"
            self.policy.write_bytes(policy(version))
            self.assertEqual(self.stage(), ["-DSRVROS_SYSTEM_PUBLISHER", "-DSRVROS_SYSTEM_REPOSITORY"])
            self.assertEqual(set(self.dest.iterdir()), {self.dest / pins.PUBLISHER, self.dest / pins.POLICY})
            for p in self.dest.iterdir():
                self.assertEqual(p.read_bytes(), (self.source / p.name).read_bytes())
                self.assertEqual(stat.S_IMODE(p.stat().st_mode), 0o444)

    def test_conflicting_or_unpaired_inputs(self):
        self.policy.write_bytes(policy())
        with self.assertRaisesRegex(ValueError, "requires"):
            self.stage()
        self.key.write_bytes(b"ac" * 32)
        self.stage()
        self.key.write_bytes(b"dc" * 32)
        with self.assertRaisesRegex(ValueError, "conflicting"):
            pins.writer_flags(self.source, self.dest)

    def test_only_regular_files(self):
        self.key.write_bytes(b"ac" * 32)
        for path in (self.policy, self.key):
            path.unlink(missing_ok=True)
            path.symlink_to("missing")
            with self.assertRaisesRegex(ValueError, "regular file"):
                self.stage()
            path.unlink()
            os.mkfifo(path)
            with self.assertRaisesRegex(ValueError, "regular file"):
                self.stage()
            path.unlink()

    def test_reject_malformed_and_private_inputs_before_copying(self):
        for key in (b"", b"00" * 31, b"AB" * 32, b"aa" * 32 + b"\n\n", b"-----BEGIN PRIVATE KEY-----"):
            self.key.write_bytes(key)
            with self.assertRaisesRegex(ValueError, pins.PUBLISHER):
                self.stage()
        self.key.write_bytes(b"bc" * 32)
        good = policy()
        for bad in (good.replace(b"https:", b"http:"), good.replace(b"8443", b"65536"),
                    good.replace(b"\n2\n", b"\n0\n"), good.replace(b'"public"', b'"private"'),
                    good[:-8], good + b"\n", good + b" " * 4096):
            self.policy.write_bytes(bad)
            with self.assertRaisesRegex(ValueError, pins.POLICY):
                self.stage()
        self.assertFalse(self.dest.exists())


if __name__ == "__main__":
    unittest.main()
