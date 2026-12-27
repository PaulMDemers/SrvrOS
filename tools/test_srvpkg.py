#!/usr/bin/env python3
"""Host contract checks for SrvrOS packages and signing."""

import copy
from datetime import datetime, timedelta, timezone
import gzip
import hashlib
import io
import json
import os
import resource
import shutil
from pathlib import Path
import struct
import subprocess
import sys
import tarfile
import tempfile
import unittest

import srvpkg


TOOL = Path(__file__).with_name("srvpkg.py")


def static_elf():
    size = 64 + 56 + 1
    ident = b"\x7fELF\x02\x01\x01" + bytes(9)
    return (struct.pack("<16sHHIQQQIHHHHHH", ident, 2, 62, 1, 0x400078, 64, 0, 0, 64, 56, 1, 0, 0, 0)
            + struct.pack("<IIQQQQQQ", 1, 5, 0, 0x400000, 0, size, size, 4096) + b"\xc3")


class PackageTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # Native profile and app-store paths must fit the guest limits,
        # even when the build uses a deeply nested TMPDIR for disk images.
        cls.directory = tempfile.TemporaryDirectory(prefix="srvpkg-tests-", dir="/tmp")
        cls.addClassCleanup(cls.directory.cleanup)
        root = Path(cls.directory.name)
        cls.signing_key, cls.public_key = root / "private.pem", root / "public.pem"
        other, cls.untrusted = root / "other.pem", root / "other-public.pem"
        for private, public in ((cls.signing_key, cls.public_key), (other, cls.untrusted)):
            subprocess.run(["openssl", "genpkey", "-algorithm", "Ed25519", "-out", private], check=True)
            subprocess.run(["openssl", "pkey", "-in", private, "-pubout", "-out", public], check=True)

    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="case-", dir=self.directory.name)
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.payload = self.root / "payload"
        self.output = self.root / "test.srvpkg"
        self.recipe = self.root / "recipe.json"
        self.metadata = {
            "id": "org.example.sketch-tools", "name": "Sketch Tools", "version": "1.2.0", "revision": 1,
            "platform": "x86_64-srvros", "abi": "srvros-static-1", "scope": "profile", "requires": [],
            "applications": [{"id": "org.example.sketch", "path": "apps/Sketch.app"}],
        }
        self.bundle = self.payload / "apps/Sketch.app/Contents"
        self.bundle_manifest = self.bundle / "manifest.json"
        self.bundle_entry = self.bundle / "bin/sketch"
        self.bundle_entry.parent.mkdir(parents=True)
        self.bundle_entry.write_bytes(static_elf())
        self.bundle_entry.chmod(0o755)
        self.bundle_manifest.write_bytes(srvpkg.json_bytes({
            "format": 1, "id": "org.example.sketch", "name": "Sketch", "version": "1.0.0", "platform": "x86_64-srvros",
            "sdk": 1, "entry": "bin/sketch", "documents": ["bmp"],
        }))

    def cli(self, *args, failure=None):
        result = subprocess.run([sys.executable, TOOL, *map(os.fspath, args)], capture_output=True, text=True)
        if failure is None:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertIn(failure, result.stderr)
        return result.stdout

    def pack(self, path=None, failure=None):
        self.recipe.write_bytes(srvpkg.json_bytes(self.metadata))
        self.cli("pack", self.recipe, self.payload, "-o", path or self.output, "--sign-key", self.signing_key, failure=failure)

    def read_package(self):
        with tarfile.open(self.output) as tar:
            self.assertEqual(tar.getnames(), ["srvpkg-format", "manifest.json", "signatures.json", "payload.tar.gz"])
            return json.load(tar.extractfile("manifest.json")), tar.extractfile("payload.tar.gz").read()

    def rewrite(self, manifest, payload, *, raw_manifest=None, invalid_signature=False):
        data = raw_manifest if raw_manifest is not None else srvpkg.json_bytes(manifest)
        signatures = srvpkg.sign(data, [self.signing_key], self.root)
        if invalid_signature:
            signatures[0]["signature"] = "ff" * 64
        target = self.root / "modified.srvpkg"
        with target.open("wb") as stream:
            srvpkg.write_member(stream, "srvpkg-format", b"1\n")
            srvpkg.write_member(stream, "manifest.json", data)
            srvpkg.write_member(stream, "signatures.json", srvpkg.json_bytes(signatures))
            srvpkg.write_member(stream, "payload.tar.gz", payload)
            stream.write(bytes(1024))
        return target

    def set_payload(self, manifest, payload):
        manifest["payload"].update(size=len(payload), sha256=hashlib.sha256(payload).hexdigest())

    def test_profile_roundtrip_and_reproducibility(self):
        self.pack()
        meta = json.loads(self.cli("inspect", self.output))
        self.assertEqual(meta["format"], 1)
        self.assertFalse(meta["verified"])
        self.assertEqual(meta["manifest"]["applications"], self.metadata["applications"])
        self.assertEqual(len(meta["signing_keys"]), 1)
        self.cli("verify", self.output, "--trusted-key", self.public_key)
        initial = self.output.read_bytes()
        repeat = self.root / "repeat.srvpkg"
        os.utime(self.bundle_entry, (24000, 24000))
        self.pack(repeat)
        self.assertEqual(initial, repeat.read_bytes())
        self.pack(failure="File exists")
        self.assertEqual(self.output.read_bytes(), initial)
        self.cli("verify", self.output, "--trusted-key", self.untrusted, failure="no valid signature")

    def native(self, *args, failure=None, preexec=None):
        executable = os.environ.get("SRVPKG_NATIVE")
        if not executable:
            self.skipTest("native package executable was not built")
        home = self.root / "home"
        home.mkdir(exist_ok=True)
        env = {**os.environ, "SRVPKG_SYSTEM_ROOT": str(self.root),
            "HOME": str(home), "SRVROS_DESKTOP_HOME": str(home),
            "SRVROS_PROFILE_ID": "12345678-1234-4234-8234-123456789abc",
            "XDG_CONFIG_HOME": str(home / ".config"), "XDG_DATA_HOME": str(home / ".local/share"),
            "XDG_CACHE_HOME": str(home / ".cache"),
        }
        result = subprocess.run([executable, *map(os.fspath, args)], env=env,
                                capture_output=True, text=True, preexec_fn=preexec)
        if failure == "interrupted":
            self.assertLess(result.returncode, 0, result.stderr)
        elif failure is not None:
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertIn(failure, result.stderr)
        else:
            self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def trust_native(self):
        key = self.root / "publisher.hex"
        der = subprocess.check_output(["openssl", "pkey", "-pubin", "-in", self.public_key, "-outform", "DER"])
        key.write_text(der[-32:].hex() + "\n")
        self.assertIn(hashlib.sha256(der).hexdigest(), self.native("trust", key, "Test Publisher"))

    def test_signed_publisher_policy(self):
        self.pack()
        self.trust_native()
        owner = (self.root / "publisher.hex").read_text().strip()
        key = self.untrusted.with_name("other.pem")
        authority = subprocess.check_output(["openssl", "pkey", "-pubin", "-in", self.untrusted,
                                             "-outform", "DER"])[-32:].hex()
        pin = self.root / "publisher.feed"
        issued = datetime.now(timezone.utc) - timedelta(minutes=1)
        msg = self.root / "message"

        def envelope(seq, days=2, extra=""):
            end = issued + timedelta(days=days)
            msg.write_text(f"srvpkg-update-v1 {authority} {seq} {issued:%Y-%m-%dT%H:%M:%SZ} "
                           f"{end:%Y-%m-%dT%H:%M:%SZ} https://apps.example\n"
                           f"srvpkg-policy-v1 profile {owner}\n{extra}")
            sig = subprocess.check_output(["openssl", "pkeyutl", "-sign", "-inkey", key, "-rawin", "-in", msg])
            return b"srvpkg-feed-v1 " + sig.hex().encode() + b"\n" + msg.read_bytes()

        def enroll(data, failure=None):
            pin.write_bytes(data)
            self.native("publisher-policy", pin, hashlib.sha256(data).hexdigest(), failure=failure)

        first = envelope(1)
        enroll(first)
        self.cli("verify", self.output, "--trusted-key", pin)
        self.native("verify", self.output)
        for bad in (envelope(0), envelope(2, 8), first.replace(b"apps.example", b"test.example")):
            enroll(bad, "Invalid")
            with self.assertRaises(ValueError):
                srvpkg.srvpkg_policy.Feed(bad, "profile")
        enroll(envelope(2, extra="revoke org.example.sketch-tools 1.2.0 1\n"))
        self.native("verify", self.output, failure="trusted publisher")
        enroll(first, "rollback")
        enroll(envelope(3), "rollback")
        enroll(msg.read_bytes().partition(b"\n")[2], "rollback")

    def test_native_review_contract_and_interrupted_upgrade(self):
        self.pack()
        self.assertIn("unverified", self.native("inspect", self.output))
        self.native("verify", self.output, failure="trusted publisher")
        self.trust_native()
        self.assertIn("Test Publisher", self.native("verify", self.output))
        manifest, payload = self.read_package()
        self.native("verify", self.rewrite(manifest, payload, invalid_signature=True), failure="trusted publisher")
        self.native("verify", self.rewrite(manifest, payload[:-1] + bytes([payload[-1] ^ 1])), failure="hash mismatch")
        self.assertIn("Package active.", self.native("install", self.output))
        store = self.root / "home/.local/share/srvros/apps/org.example.sketch"
        marker = store / "active"
        active = marker.read_text()
        self.assertTrue((store / active.strip() / "Contents/bin/sketch").is_file())
        self.native("install", self.output)
        self.assertEqual(marker.read_text(), active)
        self.metadata.update(version="1.2.1")
        (self.bundle / "resource").write_bytes(b"x" * 65536)
        upgrade = self.root / "upgrade.srvpkg"
        self.pack(upgrade)

        def limit_staged_writes():
            resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
            resource.setrlimit(resource.RLIMIT_FSIZE, (8192, 8192))

        self.native("install", upgrade, failure="interrupted", preexec=limit_staged_writes)
        self.assertEqual(marker.read_text(), active)
        self.assertIn("1.2.1-1", self.native("install", upgrade))
        self.assertNotEqual(marker.read_text(), active)
        self.native("install", self.output, failure="conflicts")
        self.native("remove", self.metadata["id"])
        self.assertFalse(marker.exists())
        self.assertTrue((store / active.strip()).is_dir())

    def test_native_inventory_rollback_and_cleanup(self):
        self.assertIn("No installed profile packages", self.native("list"))
        self.assertIn("No matching package history", self.native("history"))
        self.trust_native()
        package = self.metadata["id"]
        app = self.metadata["applications"][0]["id"]
        store = self.root / "home/.local/share/srvros/apps" / app
        marker = store / "active"
        generations = []
        for revision in (1, 2, 3):
            self.metadata["revision"] = revision
            archive = self.root / f"release-{revision}.srvpkg"
            self.pack(archive)
            self.native("install", archive)
            generations.append(store / marker.read_text().splitlines()[0])
            self.assertIn(f"{package}\t1.2.0-{revision}\t{app}\t", self.native("list"))
            if revision == 1:
                self.native("rollback", package, failure="No rollback release")
        active, previous = generations[-1], generations[-2]
        self.assertIn("1.2.0-2", self.native("rollback", package))
        self.assertEqual(marker.read_text().splitlines(), [previous.name, active.name])
        self.assertIn("1.2.0-3", self.native("rollback", package))
        self.assertEqual(marker.read_text().splitlines(), [active.name, previous.name])

        abandoned = store / "p-1-1.app"
        abandoned.mkdir()
        (abandoned / "incomplete").write_text("unfinished")
        (store / ".active-p-1-1.app").write_text("p-1-1.app\n")
        outside = self.root / "outside"
        outside.mkdir()
        (outside / "data").write_text("profile data")
        (abandoned / "outside").symlink_to(outside, target_is_directory=True)
        raw_store = store.parent / "org.example.raw"
        raw = raw_store / "g-1-1.app"
        raw_contents = raw / "Contents"
        raw_contents.mkdir(parents=True)
        raw_manifest = json.loads(self.bundle_manifest.read_bytes())
        raw_manifest["id"] = "org.example.raw"
        (raw_contents / "manifest.json").write_bytes(srvpkg.json_bytes(raw_manifest))
        (raw_contents / "bin").mkdir()
        (raw_contents / "bin/sketch").write_bytes(static_elf())
        self.assertIn("Would remove 2 generation(s) and 1 pending marker(s)", self.native("auto-clean", "plan"))
        self.assertTrue(abandoned.exists() and generations[0].exists())
        self.assertTrue((store / ".active-p-1-1.app").exists())
        self.assertIn("Removed 2 generation(s) and 1 pending marker(s)", self.native("clean"))
        self.assertTrue(active.is_dir() and previous.is_dir() and raw.is_dir())
        self.assertFalse(abandoned.exists() or generations[0].exists())
        self.assertEqual((outside / "data").read_text(), "profile data")
        self.native("remove", package)
        self.assertIn("No installed profile packages", self.native("list"))
        self.assertIn("Removed 2 generation(s)", self.native("clean"))
        self.assertIn("Removed 0 generation(s)", self.native("clean"))
        self.assertFalse(store.exists())
        history = self.native("history", package)
        rows = [line.split("\t")[1:5] for line in history.splitlines()[1:]]
        self.assertEqual(rows, [
            ["ok", "remove", package, "-"],
            ["ok", "rollback", package, "1.2.0-3"],
            ["ok", "rollback", package, "1.2.0-2"],
            ["ok", "upgrade", package, "1.2.0-3"],
            ["ok", "upgrade", package, "1.2.0-2"],
            ["failed", "rollback", package, "-"],
            ["ok", "install", package, "1.2.0-1"],
        ])
        self.assertIn("No rollback release", self.native("history", "--failed"))
        self.assertEqual(self.native("history").count("\tok\tclean\t"), 2)

    def test_native_legacy_receipts_support_rollback(self):
        self.trust_native()
        package = self.metadata["id"]
        store = self.root / "home/.local/share/srvros/apps/org.example.sketch"
        marker = store / "active"
        for revision in (1, 2):
            self.metadata["revision"] = revision
            archive = self.root / f"release-{revision}.srvpkg"
            self.pack(archive)
            self.native("install", archive)
            current = marker.read_text().splitlines()[0]
            legacy = f"g-{revision:x}-1.app"
            (store / current).rename(store / legacy)
            marker.write_text(legacy + "\n")
        pending = store / ".active-g-30-1.app"
        pending.write_text("g-30-1.app\n")
        shutil.copytree(store / "g-1-1.app", store / "g-30-1.app")
        self.assertIn("Would remove 1 generation(s) and 1 pending marker(s)", self.native("auto-clean", "plan"))
        self.assertTrue(pending.exists() and (store / "g-30-1.app").exists())
        self.assertIn("Removed 1 generation(s) and 1 pending marker(s)", self.native("clean"))
        self.assertEqual(marker.read_text(), "g-2-1.app\n")
        self.assertTrue((store / "g-1-1.app").is_dir())
        self.assertFalse(pending.exists() or (store / "g-30-1.app").exists())
        self.assertIn("1.2.0-1", self.native("rollback", package))
        self.assertEqual(marker.read_text().splitlines(), ["g-1-1.app", "g-2-1.app"])

    def test_dependency_range_validation(self):
        pin = dict(id="org.example.library", version="1.2.0", revision=3,
                   before_version="1.10.0", before_revision=2)
        self.metadata["requires"] = [pin]
        self.pack()
        for version, revision, expected in (("1.2.0", 2, False), ("1.2.0", 3, True),
                                            ("1.9.0", 11, True), ("1.10.0", 1, True),
                                            ("1.10.0", 2, False), ("2.0.0", 1, False)):
            item = dict(id=pin["id"], version=version, revision=revision)
            self.assertEqual(srvpkg.satisfies(pin, item), expected)
        for fields in ({"before_version": "1.2.0", "before_revision": 3},
                       {"before_version": "1.1.0"}, {"before_revision": True},
                       {"before_revision": 0}, {"before_version": "x"}):
            self.metadata["requires"] = [dict(pin, **fields)]
            with self.assertRaisesRegex(ValueError, "invalid dependency range"):
                srvpkg.validate_metadata(self.metadata)
        for key in ("before_version", "before_revision"):
            self.metadata["requires"] = [{k: v for k, v in pin.items() if k != key}]
            with self.assertRaisesRegex(ValueError, "invalid dependency fields"):
                srvpkg.validate_metadata(self.metadata)

    def test_native_exact_dependencies_and_ownership(self):
        self.pack()
        self.trust_native()
        required = {key: self.metadata[key] for key in ("id", "version", "revision")}
        base = copy.deepcopy(self.metadata)
        new_app = "org.example.tools"
        self.metadata.update(id="org.example.tools-package",
                             applications=[{"id": new_app, "path": "apps/Sketch.app"}],
                             requires=[required])
        app = json.loads(self.bundle_manifest.read_bytes())
        self.bundle_manifest.write_bytes(srvpkg.json_bytes({**app, "id": new_app}))
        dependent = self.root / "dependent.srvpkg"
        self.pack(dependent)
        self.native("install", dependent, failure="dependency")
        self.native("install", self.output)
        self.native("install", dependent)
        self.assertIn("Checked 2 package(s) and 1 active dependency pin", self.native("check"))
        shown = self.native("show", self.metadata["id"])
        self.assertIn("Requires: org.example.sketch-tools 1.2.0-1", shown)
        self.assertIn(hashlib.sha256(dependent.read_bytes()).hexdigest(), shown)
        self.assertIn("Active org.example.tools-package 1.2.0-1 requires org.example.sketch-tools 1.2.0-1",
                      self.native("why", required["id"]))
        self.native("mark", "auto", required["id"])
        self.assertIn("Dependency mark: automatic", self.native("show", required["id"]))
        self.native("mark", "manual", required["id"])
        self.assertIn("Dependency mark: none", self.native("show", required["id"]))
        self.native("hold", required["id"])
        self.assertEqual(self.native("holds").strip(), required["id"])
        self.native("unhold", required["id"])
        self.assertIn("No package holds", self.native("holds"))
        self.native("remove", required["id"], failure="dependency")
        self.bundle_manifest.write_bytes(srvpkg.json_bytes(app))
        self.metadata = {**base, "revision": 2}
        upgrade = self.root / "revision.srvpkg"
        self.pack(upgrade)
        self.native("install", upgrade, failure="dependency")
        self.metadata["id"] = "org.example.replacement"
        conflict = self.root / "conflict.srvpkg"
        self.pack(conflict)
        self.native("install", conflict, failure="conflicts")
        self.native("remove", "org.example.tools-package")
        self.native("install", upgrade)
        self.bundle_manifest.write_bytes(srvpkg.json_bytes({**app, "id": new_app}))
        self.metadata.update(id="org.example.tools-package",
                             applications=[{"id": new_app, "path": "apps/Sketch.app"}],
                             requires=[{**required, "revision": 2}])
        dependent_upgrade = self.root / "dependent-upgrade.srvpkg"
        self.pack(dependent_upgrade)
        self.native("install", dependent_upgrade)
        self.native("rollback", required["id"], failure="dependency")
        self.assertIn(f'{required["id"]}\t1.2.0-2\t', self.native("list"))
        self.native("remove", "org.example.tools-package")
        self.native("rollback", required["id"])
        self.native("remove", required["id"])

    def test_system_addons_image_and_recovery(self):
        from exfat_test_image import ExfatFixture
        import srvpkg_system as system

        keys = [self.public_key]
        store = self.root / "store"
        with self.assertRaisesRegex(ValueError, "system package"):
            self.pack()
            system.transaction(store, keys, "install", [self.output])
        self.metadata["scope"] = "system"
        files = {"bin/sketch-convert": static_elf(), "lib/libsketch.a": b"!<arch>\n",
                 "include/sketch.h": b"int sketch(void);\n", "share/sketch/manual": b"manual\n"}
        for name, data in files.items():
            path = self.payload / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            path.chmod(0o755 if name.startswith("bin/") else 0o644)
        first = self.root / "first.srvpkg"
        self.pack(first)
        with self.assertRaisesRegex(ValueError, "trusted key"):
            system.transaction(store, [self.untrusted], "install", [first])
        original = system.transaction(store, keys, "install", [first])
        self.assertEqual(system.transaction(store, keys, "install", [first]), original)
        image = self.root / "addons.exfat"
        command = [sys.executable, TOOL.with_name("mk_exfat_image.py"), image, "--probe-userspace",
                   f"--system-store={store}", f"--system-key={self.public_key}"]
        subprocess.run(command, check=True)
        filesystem = ExfatFixture(image.read_bytes())
        for name, data in files.items():
            self.assertEqual(filesystem.read(name), data)
        self.assertEqual(filesystem.read("apps/Sketch.app/Contents/bin/sketch"), static_elf())
        receipt = json.loads(filesystem.read("share/srvpkg-system.json"))
        self.assertEqual(receipt["packages"], original["active"])
        before = hashlib.sha256(image.read_bytes()).digest()
        collision = subprocess.run([*command, f"SKETCH-CONVERT={self.bundle_entry}"], capture_output=True)
        self.assertNotEqual(collision.returncode, 0)
        self.assertIn(b"conflicts with image", collision.stderr)
        self.assertEqual(hashlib.sha256(image.read_bytes()).digest(), before)
        self.metadata["revision"] = 2
        second = self.root / "second.srvpkg"
        self.pack(second)
        upgrade = system.transaction(store, keys, "install", [second])
        self.assertEqual(upgrade["previous"], original["active"])
        with self.assertRaisesRegex(ValueError, "downgrade"):
            system.transaction(store, keys, "install", [first])
        restored = system.transaction(store, keys, "rollback", [])
        self.assertEqual(restored["active"], original["active"])
        self.assertEqual(restored["highest"], upgrade["highest"])
        record = restored["active"][self.metadata["id"]]
        (store / (record["archive"] + ".srvpkg")).write_bytes(b"truncated")
        self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)
        self.assertEqual(hashlib.sha256(image.read_bytes()).digest(), before)

    def test_system_addons_graph_and_ownership(self):
        import srvpkg_system as system

        self.metadata.update(scope="system", requires=[dict(id="srvros.lib", version="1.0.0",
                                                            revision=1, before_version="1.1.0", before_revision=1)])
        parent = self.root / "parent.srvpkg"
        self.pack(parent)
        store = self.root / "store"
        keys = [self.public_key]
        with self.assertRaisesRegex(ValueError, "needs a compatible"):
            system.transaction(store, keys, "install", [parent])
        shutil.rmtree(self.payload / "apps")
        self.metadata.update(id="srvros.lib", version="1.0.0", revision=2, requires=[], applications=[])
        lib = self.payload / "lib/libsketch.a"
        lib.parent.mkdir()
        lib.write_bytes(b"!<arch>\n")
        dep = self.root / "lib.srvpkg"
        self.pack(dep)
        pair = system.transaction(store, keys, "install", [parent, dep])
        with self.assertRaisesRegex(ValueError, "needs a compatible"):
            system.transaction(store, keys, "remove", ["srvros.lib"])
        self.metadata["id"] = "srvros.duplicate"
        self.pack()
        with self.assertRaisesRegex(ValueError, "ownership conflict"):
            system.transaction(store, keys, "install", [self.output])
        self.assertEqual(system.read_catalog(store), pair)
        removed = system.transaction(store, keys, "remove", list(pair["active"]))
        self.assertFalse(removed["active"])
        self.assertEqual(system.transaction(store, keys, "rollback", [])["active"], pair["active"])

    def test_live_system_trust_modes_and_history(self):
        self.metadata["scope"] = "system"
        command = self.payload / "bin/sketch-convert"
        command.parent.mkdir()
        command.write_bytes(static_elf())
        command.chmod(0o755)
        self.pack()
        self.trust_native()
        self.native("verify", self.output, failure="separate installer")
        self.native("system", "install", self.output, failure="publisher key")
        volume = self.root / "fat"
        volume.mkdir(mode=0o755)
        key = self.root / "etc/srvpkg-system.pub"
        key.parent.mkdir(mode=0o755)
        shutil.copyfile(self.root / "publisher.hex", key)
        key.chmod(0o666)
        self.native("system", "install", self.output, failure="publisher key")
        key.chmod(0o644)
        self.native("system", "plan", self.output)
        self.assertFalse((volume / "bin").exists())
        self.native("system", "install", self.output)
        installed = volume / "bin/sketch-convert"
        self.assertEqual(installed.read_bytes(), command.read_bytes())
        self.assertEqual(installed.stat().st_mode & 0o777, 0o755)
        installed.chmod(0o644)
        self.native("system", "check", failure="modified")
        installed.chmod(0o755)
        self.metadata["name"] = "Changed"
        self.output.unlink()
        self.pack()
        self.native("system", "install", self.output, failure="changed release")
        for revision in (2, 3):
            self.output.unlink()
            self.metadata["revision"] = revision
            self.pack()
            self.native("system", "install", self.output)
        self.assertIn("Removed 1", self.native("system", "clean"))
        self.native("system", "rollback")
        self.assertIn("1.2.0-2", self.native("system", "check"))
        self.native("system", "remove", self.metadata["id"])
        self.assertFalse(installed.exists())

    def test_system_payload_and_scope_trust(self):
        self.metadata["scope"] = "system"
        self.metadata["requires"] = [{"id": "srvros.sdk", "version": "1.0.0", "revision": 2}]
        for name, data, mode in (("bin/sketch-convert", static_elf(), 0o755), ("lib/libsketch.a", b"!<arch>\n", 0o644),
                                 ("include/sketch.h", b"int sketch(void);\n", 0o644), ("share/sketch/manual", b"manual\n", 0o644)):
            path = self.payload / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            path.chmod(mode)
        self.pack()
        manifest, payload = self.read_package()
        with tarfile.open(fileobj=io.BytesIO(payload), mode="r:gz") as tar:
            self.assertEqual(tar.getmember("bin/sketch-convert").mode, 0o755)
            self.assertIn("lib/libsketch.a", tar.getnames())
            self.assertIn("apps/Sketch.app/Contents/bin/sketch", tar.getnames())
        self.assertEqual(manifest["requires"], self.metadata["requires"])
        self.cli("verify", self.output, "--trusted-key", self.public_key, failure="installation scope")
        self.cli("verify", self.output, "--system-key", self.public_key)
        self.metadata["scope"] = "profile"
        self.pack(self.root / "invalid.srvpkg", failure="path outside package scope")

    def test_refuse_invalid_source_and_bundle(self):
        link = self.bundle / "link"
        link.symlink_to(self.bundle_manifest)
        self.pack(failure="source must be a file or directory")
        link.unlink()
        self.bundle_entry.chmod(0o644)
        self.pack(failure="lacks execute permission")
        self.bundle_entry.chmod(0o755)
        self.metadata["applications"][0]["id"] = "org.example.other"
        self.pack(failure="application ID mismatch")
        self.assertFalse(self.output.exists())

    def test_refuse_changed_manifest_or_signature(self):
        self.pack()
        manifest, payload = self.read_package()
        forged = self.rewrite(manifest, payload, invalid_signature=True)
        self.cli("verify", forged, "--trusted-key", self.public_key, failure="no valid signature")
        duplicate = b'{"id":"org.example.other",' + srvpkg.json_bytes(manifest)[1:]
        forged = self.rewrite(manifest, payload, raw_manifest=duplicate)
        self.cli("inspect", forged, failure="duplicate JSON key")
        manifest["files"][-1]["path"] = "apps/Sketch.app/Contents/../escape"
        forged = self.rewrite(manifest, payload)
        self.cli("verify", forged, "--trusted-key", self.public_key, failure="invalid payload path")

    def test_refuse_case_collisions_and_nested_apps(self):
        (self.bundle / "manifest.JSON").write_bytes(self.bundle_manifest.read_bytes())
        if len(list(self.bundle.glob("manifest.*"))) == 2:
            self.pack(failure="case-colliding path")
            (self.bundle / "manifest.JSON").unlink()
        self.metadata["applications"][0]["path"] = "apps/nested/Sketch.app"
        self.pack(failure="directly under apps/")

    def test_refuse_corruption_and_extra_members(self):
        self.pack()
        original, payload = self.read_package()
        altered = bytearray(payload)
        altered[len(altered) // 2] ^= 1
        forged = self.rewrite(original, altered)
        self.cli("verify", forged, "--trusted-key", self.public_key, failure="compressed payload hash mismatch")
        manifest = copy.deepcopy(original)
        manifest["files"][-1]["sha256"] = "ff" * 32
        forged = self.rewrite(manifest, payload)
        self.cli("verify", forged, "--trusted-key", self.public_key, failure="file hash mismatch")
        concatenated = payload + gzip.compress(b"")
        manifest = copy.deepcopy(original)
        self.set_payload(manifest, concatenated)
        forged = self.rewrite(manifest, concatenated)
        self.cli("verify", forged, "--trusted-key", self.public_key, failure="gzip")
        self.output.write_bytes(self.output.read_bytes() + b"x")
        self.cli("inspect", self.output, failure="trailing data")

    def test_refuse_signed_payload_with_wrong_headers_or_excess_output(self):
        self.pack()
        original, payload = self.read_package()
        unpacked = gzip.decompress(payload)
        entry = original["files"][0]
        wrong_mode = srvpkg.archive_header(entry["path"], 0, 0o700, True) + unpacked[512:]
        for data, reason in ((wrong_mode, "disagrees with signed inventory"), (unpacked + b"x", "signed bounds")):
            encoded = gzip.compress(data)
            manifest = copy.deepcopy(original)
            self.set_payload(manifest, encoded)
            forged = self.rewrite(manifest, encoded)
            self.cli("verify", forged, "--trusted-key", self.public_key, failure=reason)


if __name__ == "__main__":
    unittest.main()
