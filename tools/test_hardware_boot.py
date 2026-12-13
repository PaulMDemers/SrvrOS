#!/usr/bin/env python3
"""Check installer rollback/retention without root or the host EFI filesystem."""
import contextlib
import io
import hashlib
import json
from pathlib import Path
import subprocess
import struct
import tempfile
import unittest
import zlib
from unittest.mock import patch

import hardware_boot as boot


class InstallTests(unittest.TestCase):
    def test_wake_check_stage(self):
        self.check_census_stage("wake-check", 1)

    def test_entry_check_stage(self):
        self.check_census_stage("entry-check", 2)

    def test_ring_check_stage(self):
        self.check_census_stage("ring-check", 3)

    def check_census_stage(self, profile, version):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-early/AIRBOOT.EFI",
                     f"intel-gt-{profile}/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush=profile, laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), f"intel-gt-{profile}/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn(f"srvros.intel-ring=gt-bootstrap-{profile}-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], version)
        manifest["wake_census_version"] = 2 if version == 3 else 3 - version
        (stage / "manifest.json").write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, "Mismatched wake census"):
            boot.verify(stage)

    def test_observer_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-early/AIRBOOT.EFI",
                     "intel-gt-handoff/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="handoff", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-handoff/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-handoff-v1", recipe)
        self.assertIn("srvros.intel-wake=disabled", recipe)
        del manifest["efi_trace_version"]
        (stage / "manifest.json").write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, "Incomplete handoff"):
            boot.verify(stage)

    def test_early_trace_order_and_refusal(self):
        trace = boot.air_efi_trace
        release = "a"*16
        files = trace.seed(release)
        data = bytearray(files[trace.PROBE])
        def decode():
            return trace.decode(files[trace.GRUB], data, release)
        def mark(name, value):
            offset = (trace.STAGES.index(name)+1)*64
            data[offset:offset+64] = f"{name} {value:016x}\n".encode().ljust(64, b"\0")
        mark("entered", 10)
        mark("locate", 0)
        self.assertEqual(decode()["probe"], {"entered":10, "locate":0})
        mark("capture", (1<<32)|4)
        with self.assertRaisesRegex(ValueError, "sequence"):
            decode()
        mark("allocate", 0)
        data[384:448] = b"refused FirmwareActivity\n".ljust(64, b"\0")
        self.assertEqual(decode()["refusal"], "FirmwareActivity")
        mark("install", 0)
        with self.assertRaisesRegex(ValueError, "refusal"):
            decode()

    def test_ordinary_air_desktop(self):
        self.air_host.return_value = True
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-early/AIRBOOT.EFI",
                     "air72-desktop/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        for opts in ({}, dict(desktop_basic=True), dict(desktop_battery=True),
                     dict(desktop_battery=True, desktop_services=True)):
            with patch.object(boot, "ROOT", self.root), patch.object(
                    boot.subprocess, "check_output", side_effect=["a"*40, ""]):
                release = boot.stage(desktop_volume="37d8c5d0", **opts)
            stage = self.stage / release
            m = boot.verify(stage)
            self.assertTrue(m["config_version"].startswith(boot.AIR_HOME))
            self.assertTrue(m["source_bound"])
            self.assertEqual((stage / "srvros.elf").read_text(), "air72-desktop/srvros.elf")
            cfg = (stage / "limine.conf").read_text()
            self.assertIn("srvros.desktop=session", cfg)
            self.assertEqual("srvros.battery=on" in cfg, bool(opts.get("desktop_battery")))
            self.assertNotRegex(cfg, r"trial|srvros.capture|srvros.intel-")
            m.pop("efi_config_handoff")
            (stage / "manifest.json").write_text(json.dumps(m))
            with self.assertRaisesRegex(ValueError, "Air Home"):
                boot.verify(stage)
        with self.assertRaises(ValueError):
            boot.limine_config(release, boot.AIR_HOME+"v72-desktop-37d8c5d0")

    def test_native_desktop_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-early/AIRBOOT.EFI",
                     "intel-gt-desktop/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="desktop", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertEqual(manifest["desktop_present_version"], 3)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-desktop/srvros.elf")
        self.assertEqual((stage / "initramfs.tar").read_text(), "initramfs.tar")
        config = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-desktop-v3", config)
        self.assertEqual(config.split().count("srvros.trackpad=gestures"), 1)
        previous = manifest["config_version"].replace(boot.AIR_DESKTOP_PACED, boot.AIR_DESKTOP_INPUT)
        self.assertIn("srvros.intel-ring=gt-desktop-v2", boot.limine_config(release, previous))
        old = previous.replace(boot.AIR_DESKTOP_INPUT, boot.AIR_DESKTOP)
        self.assertIn("srvros.intel-ring=gt-desktop-v1", boot.limine_config(release, old))
        self.assertNotIn("srvros.trackpad=", boot.limine_config(release, old))
        (stage / "manifest.json").write_text(json.dumps({**manifest, "desktop_present_version": 1}))
        with self.assertRaisesRegex(ValueError, "Incomplete native desktop"):
            boot.verify(stage)
        for key in ("desktop_present_version", "progress_updates"):
            invalid = manifest.copy()
            del invalid[key]
            (stage / "manifest.json").write_text(json.dumps(invalid))
            with self.assertRaisesRegex(ValueError, "Incomplete native desktop"):
                boot.verify(stage)

    def test_native_scanout_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-early/AIRBOOT.EFI",
                     "intel-gt-scanout/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="scanout", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertEqual(manifest["native_scanout_version"], 3)
        self.assertEqual(manifest["efi_trace_version"], 1)
        self.assertEqual(manifest["progress_updates"], 64)
        legacy = manifest.copy()
        del legacy["progress_updates"]
        for old in (legacy, {**legacy, "peer_steps_version": 1}, {**legacy, "progress_updates": 50},
                    {**legacy, "progress_updates": 59}):
            (stage / "manifest.json").write_text(json.dumps(old))
            self.assertEqual(boot.verify(stage), old)
        for invalid in ({**manifest, "peer_steps_version": 1}, {**legacy, "peer_steps_version": 2}):
            (stage / "manifest.json").write_text(json.dumps(invalid))
            with self.assertRaisesRegex(ValueError, "Incomplete native scanout"):
                boot.verify(stage)
        for key in ("native_scanout_version", "efi_trace_version", "efi_config_handoff", "progress_updates"):
            (stage / "manifest.json").write_text(json.dumps({**manifest, key: 0}))
            with self.assertRaisesRegex(ValueError, "Incomplete native scanout"):
                boot.verify(stage)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / boot.AIR_HANDOFF).read_text(), "intel-gt-early/AIRBOOT.EFI")
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-scanout/srvros.elf")
        self.assertEqual((stage / "initramfs.tar").read_text(), "intel-gt-scanout/initramfs.tar")
        self.assertIn("srvros.intel-ring=gt-bootstrap-scanout-v3", (stage / "limine.conf").read_text())
        del manifest["sha256"][boot.AIR_HANDOFF]
        (stage / "manifest.json").write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, "Incomplete native scanout"):
            boot.verify(stage)

    def test_stage_and_bank_keep_initramfs_sparse_and_exact(self):
        from workflow.media import durable_copy

        for name in ('limine-binary/BOOTX64.EFI', 'kernel/srvros.elf'):
            path = self.root / 'build' / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        original = self.root / 'build/initramfs.tar'
        original.write_bytes(b'header' + bytes(8 * 1024 * 1024) + b'payload' + bytes(2 * 1024 * 1024))
        original.chmod(0o640)
        source_hash = boot.digest(original)
        with (
            patch.object(boot, 'ROOT', self.root),
            patch.object(boot.subprocess, 'check_output', side_effect=['tested-source', '']),
        ):
            release = boot.stage()

        staged, bank = self.stage / release, self.root / 'bank'
        original_stat = original.stat()
        durable_copy(staged, bank, sparse_initramfs=True)
        self.assertEqual(boot.verify(staged, release), boot.verify(bank, release))
        for directory in (staged, bank):
            archive = directory / 'initramfs.tar'
            copied_stat = archive.stat()
            self.assertEqual(boot.digest(archive), source_hash)
            self.assertEqual(copied_stat.st_mode, original_stat.st_mode)
            self.assertLess(copied_stat.st_blocks * 512, original_stat.st_size // 2)

    def test_gt_bootstrap_dedicated_stage_and_original_recipe(self):
        version='ram-usb-v1-intel-gt-bootstrap-laptop-probe-37d8c5d0-auto-return'
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-gt-bootstrap/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_gt_bootstrap=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-gt-bootstrap/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        from intel_gt_bootstrap import bootstrap_recipe
        cmd=next(l.split('cmdline:',1)[1].strip() for l in (self.stage/release/'limine.conf').read_text().splitlines() if 'cmdline:' in l)
        self.assertEqual(bootstrap_recipe(cmd),dict(volume='37d8c5d0',release=release));self.assertEqual(len(cmd.split()),15)

    def test_command_memory_dedicated_stage_and_original_recipe(self):
        version='ram-usb-v1-intel-command-memory-laptop-probe-37d8c5d0-auto-return'
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-ggtt-native/srvros.elf','intel-command-memory/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_command_memory=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-command-memory/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        from intel_vtd_native import drain_recipe
        cmd=next(l.split('cmdline:',1)[1].strip() for l in (self.stage/release/'limine.conf').read_text().splitlines() if 'cmdline:' in l)
        self.assertEqual(drain_recipe(cmd),dict(volume='37d8c5d0',release=release));self.assertEqual(len(cmd.split()),15)

    def test_ggtt_combined_dedicated_stage_and_legacy_recipe(self):
        version='ram-usb-v3-intel-ggtt-invalidate-laptop-probe-37d8c5d0-auto-return'
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-ggtt-native/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_ggtt_invalidate=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-ggtt-native/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        from intel_vtd_native import drain_recipe
        cmd=next(l.split('cmdline:',1)[1].strip() for l in (self.stage/release/'limine.conf').read_text().splitlines() if 'cmdline:' in l)
        self.assertEqual(drain_recipe(cmd),dict(volume='37d8c5d0',release=release))

    def test_vtd_drain_dedicated_stage_and_recipe(self):
        version='ram-usb-v1-intel-vtd-drain-laptop-probe-37d8c5d0-auto-return'
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-source-requester/srvros.elf','intel-vtd-drain/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_vtd_drain=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-vtd-drain/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        from intel_vtd_native import drain_recipe
        cmd=next(l.split('cmdline:',1)[1].strip() for l in (self.stage/release/'limine.conf').read_text().splitlines() if 'cmdline:' in l)
        self.assertEqual(drain_recipe(cmd),dict(volume='37d8c5d0',release=release));self.assertEqual(len(cmd.split()),15)

    def test_source_audit_dedicated_stage_and_recipe(self):
        version='ram-usb-v1-intel-source-audit-laptop-probe-37d8c5d0-auto-return'
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-source-requester/srvros.elf','intel-source-audit/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_source_audit=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-source-audit/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        from intel_source_audit import audit_recipe
        cmd=next(l.split('cmdline:',1)[1].strip() for l in (self.stage/release/'limine.conf').read_text().splitlines() if 'cmdline:' in l)
        self.assertEqual(audit_recipe(cmd),dict(volume='37d8c5d0',release=release));self.assertEqual(len(cmd.split()),15)

    def test_source_audit_refuses_mixed_profile_before_artifacts(self):
        for options in ({},dict(laptop_probe_volume='37d8c5d0',intel_source_requester=True),dict(laptop_probe_volume='37d8c5d0',intel_startup_buffers=True),dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',desktop_audio=True),dict(laptop_probe_volume='37d8c5d0',repeat=2),dict(laptop_probe_volume='37d8c5d0',desktop_scale=2)):
            with self.assertRaises(ValueError):boot.stage(intel_source_audit=True,**options)

    def test_source_engines_dedicated_stage_and_recipe(self):
        version='ram-usb-v1-intel-source-engines-laptop-probe-37d8c5d0-auto-return'
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-source-requester/srvros.elf','intel-source-engines/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_source_engines=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-source-engines/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        from intel_source_engines import engines_recipe
        cmd=next(l.split('cmdline:',1)[1].strip() for l in (self.stage/release/'limine.conf').read_text().splitlines() if 'cmdline:' in l)
        self.assertEqual(engines_recipe(cmd),dict(volume='37d8c5d0',release=release));self.assertEqual(len(cmd.split()),15)

    def test_source_engines_refuses_mixed_profile_before_artifacts(self):
        for options in ({},dict(laptop_probe_volume='37d8c5d0',intel_source_requester=True),dict(laptop_probe_volume='37d8c5d0',intel_startup_buffers=True),dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',desktop_audio=True),dict(laptop_probe_volume='37d8c5d0',repeat=2),dict(laptop_probe_volume='37d8c5d0',desktop_scale=2)):
            with self.assertRaises(ValueError):boot.stage(intel_source_engines=True,**options)

    def test_source_requester_dedicated_stage_and_recipe(self):
        version='ram-usb-v1-intel-source-requester-laptop-probe-37d8c5d0-auto-return'
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-startup-source/srvros.elf','intel-source-requester/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_source_requester=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-source-requester/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        from intel_source_requester import requester_recipe
        cmd=next(l.split('cmdline:',1)[1].strip() for l in (self.stage/release/'limine.conf').read_text().splitlines() if 'cmdline:' in l)
        self.assertEqual(requester_recipe(cmd),dict(volume='37d8c5d0',release=release))
        self.assertEqual(len(cmd.split()),15)

    def test_source_requester_refuses_mixed_profile_before_artifacts(self):
        for options in ({},dict(laptop_probe_volume='37d8c5d0',intel_startup_buffers=True),dict(laptop_probe_volume='37d8c5d0',intel_startup_source=True),dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',desktop_audio=True),dict(laptop_probe_volume='37d8c5d0',repeat=2),dict(laptop_probe_volume='37d8c5d0',desktop_scale=2)):
            with self.assertRaises(ValueError):boot.stage(intel_source_requester=True,**options)

    def test_startup_transfer_dedicated_stage_and_recipe(self):
        version='ram-usb-v1-intel-startup-transfer-laptop-probe-37d8c5d0-auto-return'
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-startup-source/srvros.elf','intel-startup-transfer/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_startup_transfer=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-startup-transfer/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        from intel_startup_transfer import transfer_recipe
        cmd=next(l.split('cmdline:',1)[1].strip() for l in (self.stage/release/'limine.conf').read_text().splitlines() if 'cmdline:' in l)
        self.assertEqual(transfer_recipe(cmd),dict(volume='37d8c5d0',release=release))
        self.assertEqual(len(cmd.split()),15)

    def test_startup_transfer_refuses_mixed_profile_before_artifacts(self):
        for options in ({},dict(laptop_probe_volume='37d8c5d0',intel_startup_buffers=True),dict(laptop_probe_volume='37d8c5d0',intel_startup_source=True),dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',desktop_audio=True),dict(laptop_probe_volume='37d8c5d0',repeat=2),dict(laptop_probe_volume='37d8c5d0',desktop_scale=2)):
            with self.assertRaises(ValueError):boot.stage(intel_startup_transfer=True,**options)

    def test_startup_buffers_dedicated_stage_and_recipe(self):
        version='ram-usb-v1-intel-startup-buffers-laptop-probe-37d8c5d0-auto-return'
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-startup-source/srvros.elf','intel-startup-buffers/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_startup_buffers=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-startup-buffers/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        from intel_startup_buffers import buffers_recipe
        cmd=next(l.split('cmdline:',1)[1].strip() for l in (self.stage/release/'limine.conf').read_text().splitlines() if 'cmdline:' in l)
        self.assertEqual(buffers_recipe(cmd),dict(volume='37d8c5d0',release=release))
        self.assertEqual(len(cmd.split()),15)

    def test_completion_dedicated_image(self):
        version='ram-usb-v1-intel-completion-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-completion/srvros.elf','initramfs.tar'):
            p=self.root/'build'/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_completion_audit=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-completion/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_pinned_reader_dedicated_image(self):
        version='ram-usb-v1-intel-readers-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-readers/srvros.elf','initramfs.tar'):
            p=self.root/'build'/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_reader_audit=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-readers/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_intel_wake_dedicated_image(self):
        version='ram-usb-v1-intel-wake-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        for token in ('srvros.intel-wake=trial','srvros.intel-firmware=read-only','srvros.intel-gt-preflight=read-only','srvros.intel-handoff=qualify','srvros.capture-failure=reboot'):
            self.assertIn(token,config)
        for options in ({},dict(laptop_probe_volume='37d8c5d0',intel_gt_firmware_capture=True),dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',aml_capture=True)):
            with self.assertRaises(ValueError):boot.stage(intel_wake_trial=True,**options)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-wake/srvros.elf','initramfs.tar'):
            p=self.root/'build'/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_wake_trial=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-wake/srvros.elf')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_intel_firmware_observation_profile(self):
        version='ram-usb-v1-intel-gt-firmware-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.capture=intel-display','srvros.intel-backing=read-only','srvros.intel-cache=read-only','srvros.intel-window=read-only','srvros.intel-handoff=qualify','srvros.intel-gt-preflight=read-only','srvros.intel-firmware=read-only','srvros.capture-failure=reboot'):
            self.assertIn(token,config)
        for token in ('srvros.audio=','srvros.aml=','srvros.battery=','srvros.intel-wake='):
            self.assertNotIn(token,config)
        for options in ({},dict(laptop_probe_volume='37d8c5d0',intel_gt_preflight_capture=True),dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',haswell_alias_context=True)):
            with self.assertRaises(ValueError):boot.stage(intel_gt_firmware_capture=True,**options)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_gt_firmware_capture=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_intel_display_observation_profile(self):
        version='ram-usb-v1-intel-display-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.capture=intel-display','srvros.storage=ram','srvros.capture-failure=reboot','srvros.workspace-volume=37d8c5d0'):
            self.assertIn(token,config)
        for token in ('srvros.laptop-services','srvros.aml','srvros.audio','srvros.ap=','srvros.battery='):
            self.assertNotIn(token,config)
        with self.assertRaises(ValueError):boot.stage(intel_display_capture=True)
        for options in (dict(hold_on_failure=True),dict(aml_capture=True),dict(cpu_load_capture=True),dict(battery_air61=True),dict(desktop_scale=2),dict(repeat=2),dict(posix_capture=True),dict(diagnostic=True),dict(storage_wait_capture=True)):
            with self.subTest(options=options),self.assertRaises(ValueError):
                boot.stage(intel_display_capture=True,laptop_probe_volume='37d8c5d0',**options)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_display_capture=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'kernel/srvros.elf')

    def test_intel_backing_observation_profile(self):
        version='ram-usb-v1-intel-backing-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.capture=intel-display','srvros.intel-backing=read-only','srvros.capture-failure=reboot'):
            self.assertIn(token,config)
        with self.assertRaises(ValueError):boot.stage(intel_backing_capture=True)
        for options in (dict(intel_display_capture=True),dict(hold_on_failure=True),dict(aml_capture=True),dict(desktop_scale=2),dict(repeat=2),dict(posix_capture=True),dict(diagnostic=True)):
            with self.subTest(options=options),self.assertRaises(ValueError):
                boot.stage(intel_backing_capture=True,laptop_probe_volume='37d8c5d0',**options)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_backing_capture=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_intel_dma_profile(self):
        version='ram-usb-v1-intel-dma-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        for token in ('srvros.capture=intel-display','srvros.intel-backing=read-only','srvros.intel-dma=read-only','srvros.capture-failure=reboot'):
            self.assertIn(token,config)
        self.assertNotIn('srvros.intel-lifetime=',config)
        for options in (dict(),dict(laptop_probe_volume='37d8c5d0',intel_lifetime_capture=True),dict(laptop_probe_volume='37d8c5d0',haswell_backing_capture=True),dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(intel_dma_capture=True,**options)

    def test_intel_window_observation_profile(self):
        version='ram-usb-v1-intel-window-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.capture=intel-display','srvros.intel-backing=read-only','srvros.intel-cache=read-only','srvros.intel-window=read-only','srvros.capture-failure=reboot'):
            self.assertIn(token,config)
        for options in ({},dict(laptop_probe_volume='37d8c5d0',intel_cache_capture=True),dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',haswell_firmware_capture=True)):
            with self.assertRaises(ValueError):boot.stage(intel_window_capture=True,**options)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_window_capture=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_intel_handoff_profile(self):
        version='ram-usb-v1-intel-handoff-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.capture=intel-display','srvros.intel-backing=read-only','srvros.intel-cache=read-only','srvros.intel-window=read-only','srvros.intel-handoff=qualify','srvros.capture-failure=reboot'):
            self.assertIn(token,config)
        for options in ({},dict(laptop_probe_volume='37d8c5d0',intel_cache_capture=True),dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',haswell_firmware_capture=True)):
            with self.assertRaises(ValueError):boot.stage(intel_handoff_capture=True,**options)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_handoff_capture=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_intel_gt_preflight_profile(self):
        version='ram-usb-v1-intel-gt-preflight-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.capture=intel-display','srvros.intel-backing=read-only','srvros.intel-cache=read-only','srvros.intel-window=read-only','srvros.intel-handoff=qualify','srvros.intel-gt-preflight=read-only','srvros.capture-failure=reboot'):
            self.assertIn(token,config)
        for options in ({},dict(laptop_probe_volume='37d8c5d0',intel_cache_capture=True),dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',haswell_firmware_capture=True)):
            with self.assertRaises(ValueError):boot.stage(intel_gt_preflight_capture=True,**options)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_gt_preflight_capture=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_intel_cache_observation_profile(self):
        version='ram-usb-v1-intel-cache-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.capture=intel-display','srvros.intel-backing=read-only','srvros.intel-cache=read-only','srvros.capture-failure=reboot'):
            self.assertIn(token,config)
        for token in ('srvros.intel-dma=','srvros.intel-lifetime=','srvros.battery=','srvros.audio=','srvros.aml='):
            self.assertNotIn(token,config)
        for options in ({},dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',intel_dma_capture=True)):
            with self.assertRaises(ValueError):boot.stage(intel_cache_capture=True,**options)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_cache_capture=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_intel_lifetime_profiles(self):
        for flag,part,mode in [('intel_lifetime_capture','intel-lifetime','shadow'),('intel_lifetime_fixture','intel-lifetime-fixture','fixture')]:
            version=f'ram-usb-v{2 if mode=="fixture" else 1}-{part}-laptop-probe-37d8c5d0-auto-return'
            config=boot.limine_config('0123456789abcdef',version)
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
            for token in ('srvros.capture=intel-display',f'srvros.intel-lifetime={mode}','srvros.capture-failure=reboot'):
                self.assertIn(token,config)
            self.assertEqual('srvros.intel-backing=read-only' in config,mode=='shadow')
            with self.assertRaises(ValueError):boot.stage(**{flag:True})
            for options in (dict(intel_display_capture=True),dict(intel_backing_capture=True),dict(hold_on_failure=True),dict(desktop_scale=2),dict(aml_capture=True),dict(repeat=2),dict(diagnostic=True)):
                with self.subTest(flag=flag,options=options),self.assertRaises(ValueError):
                    boot.stage(**{flag:True},laptop_probe_volume='37d8c5d0',**options)
            for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
                path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
            with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
                release=boot.stage(**{flag:True},laptop_probe_volume='37d8c5d0')
            self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_legacy_lifetime_fixture_config(self):
        old='ram-usb-v1-intel-lifetime-fixture-laptop-probe-37d8c5d0-auto-return'
        new='ram-usb-v2-intel-lifetime-fixture-laptop-probe-37d8c5d0-auto-return'
        self.assertEqual(boot.limine_config('0123456789abcdef',old),boot.limine_config('0123456789abcdef',new))
        self.assertNotEqual(boot.release_id({},old),boot.release_id({},new))


    def test_startup_source_dedicated_profile(self):
        version='ram-usb-v1-intel-startup-source-laptop-probe-37d8c5d0-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        from intel_startup_source import startup_recipe
        cmd=next(l.split('cmdline:',1)[1].strip() for l in config.splitlines() if 'cmdline:' in l)
        self.assertEqual(startup_recipe(cmd),dict(release='0123456789abcdef',volume='37d8c5d0'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for options in ({},dict(laptop_probe_volume='37d8c5d0',hold_on_failure=True),dict(laptop_probe_volume='37d8c5d0',intel_nonzero_source=True),dict(laptop_probe_volume='37d8c5d0',intel_nonzero_reset=True),dict(laptop_probe_volume='37d8c5d0',storage_metadata_trace=True)):
            with self.assertRaises(ValueError):boot.stage(intel_startup_source=True,**options)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','intel-nonzero-source/srvros.elf','intel-startup-source/srvros.elf','initramfs.tar'):
            p=self.root/'build'/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['tested-source','']):
            release=boot.stage(intel_startup_source=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'intel-startup-source/srvros.elf')

    def test_storage_metadata_gpu_profiles_are_exclusive(self):
        for flag in ('intel_startup_source','intel_nonzero_source','intel_nonzero_reset','intel_ring_entry','intel_ring_reset',
                     'intel_entry_requester','intel_joint','intel_gpu_hold','intel_display_capture'):
            for storage in (False,True):
                with self.subTest(flag=flag,storage=storage),self.assertRaises(ValueError):
                    boot.stage(laptop_probe_volume='37d8c5d0',storage_only_capture=storage,
                               storage_metadata_trace=True,**{flag:True})

    def test_storage_metadata_profile(self):
        version='ram-usb-v3-storage-only-laptop-probe-6ada85bb-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        for token in ('srvros.storage-metadata=on','srvros.storage-roles=on','srvros.capture=storage-only','srvros.capture-failure=reboot'):
            self.assertIn(token,config)
        for number in (1,2):self.assertNotIn('srvros.storage-metadata=',boot.limine_config('0123456789abcdef',f'ram-usb-v{number}-storage-only-laptop-probe-6ada85bb-auto-return'))
        for options in ({},dict(laptop_probe_volume='6ada85bb'),dict(laptop_probe_volume='6ada85bb',storage_only_capture=True,hold_on_failure=True),dict(laptop_probe_volume='6ada85bb',storage_only_capture=True,desktop_battery=True)):
            with self.assertRaises(ValueError):boot.stage(storage_metadata_trace=True,**options)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',storage_only_capture=True,storage_metadata_trace=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_storage_command_attribution_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-v2-storage-only-laptop-probe-6ada85bb-auto-return')
        self.assertIn('srvros.storage-roles=on',config)
        self.assertIn('srvros.capture=storage-only',config)
        old=boot.limine_config('0123456789abcdef','ram-usb-v1-storage-only-laptop-probe-6ada85bb-auto-return')
        self.assertNotIn('srvros.storage-roles=',old)
        self.assertEqual(hashlib.sha256(old.encode()).hexdigest(),'ada06e6310d14b5884dd588e73d233cf411d1eabae9300684f9f2339f5d44efd')
        for options in ({},dict(laptop_probe_volume='6ada85bb'),dict(laptop_probe_volume='6ada85bb',storage_only_capture=True,battery_air61=True),dict(laptop_probe_volume='6ada85bb',storage_only_capture=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(storage_command_trace=True,**options)

    def test_storage_only_isolated_profile(self):
        version='ram-usb-v1-storage-only-laptop-probe-6ada85bb-auto-return'
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        config=boot.limine_config('0123456789abcdef',version)
        for token in ('srvros.capture=storage-only','srvros.audio=hda','srvros.capture-failure=reboot','srvros.workspace-volume=6ada85bb'):
            self.assertIn(token,config)
        for token in ('srvros.battery=on','srvros.aml=probe','srvros.desktop=session','probe-autoreboot','srvros.power=','srvros.vtd-window=','srvros.capture-write-timing='):
            self.assertNotIn(token,config)
        for options in ({},dict(laptop_probe_volume='6ada85bb',hold_on_failure=True),dict(laptop_probe_volume='6ada85bb',battery_air61=True),dict(laptop_probe_volume='6ada85bb',desktop_volume='6ada85bb'),dict(laptop_probe_volume='6ada85bb',storage_wait_capture=True),dict(laptop_probe_volume='6ada85bb',audio_listen=True),dict(laptop_probe_volume='6ada85bb',repeat=2)):
            with self.assertRaises(ValueError):boot.stage(storage_only_capture=True,**options)

    def test_capture_write_timing_opt_in(self):
        for model,uuid in [('air61','6ada85bb'),('air72','37d8c5d0')]:
            version=f'ram-usb-v1-capture-write-{model}-desktop-{uuid}'
            self.assertTrue(boot.DESKTOP_RE.fullmatch(version))
            config=boot.limine_config('0123456789abcdef',version)
            self.assertIn('srvros.capture-write-timing=on',config)
            self.assertIn('srvros.desktop-audio-io=on',config)
            self.assertNotIn('srvros.aml=probe',config)
        for version in ['ram-usb-v74-desktop-6ada85bb','ram-usb-v80-desktop-37d8c5d0','ram-usb-v71-desktop-6ada85bb','ram-usb-v55-desktop-37d8c5d0','ram-usb-v1-audio-listen-laptop-probe-6ada85bb-auto-return']:
            self.assertNotIn('srvros.capture-write-timing=',boot.limine_config('0123456789abcdef',version))
        for options in ({},dict(desktop_volume='6ada85bb'),dict(desktop_volume='6ada85bb',desktop_battery=True,desktop_services=True)):
            with self.assertRaises(ValueError):boot.stage(desktop_capture_write_timing=True,**options)

    def test_legacy_stress_config_preserved(self):
        self.assertEqual(hashlib.sha256(boot.limine_config('0123456789abcdef','ram-usb-v74-desktop-6ada85bb').encode()).hexdigest(),'21a743f528f5599a0f4dc82b69ee8d61f741642645defd1ac7d93536f2801434')
        self.assertEqual(hashlib.sha256(boot.limine_config('0123456789abcdef','ram-usb-v80-desktop-37d8c5d0').encode()).hexdigest(),'4b2292c710ca76dbf5f3cd19a1128c62b667d58c04affe8003aa031eb2c8db49')

    def test_cli_help(self):
        self.assertEqual(subprocess.run(["python3",str(Path(boot.__file__)),"--help"],capture_output=True).returncode,0)

    def test_bounded_audio_listen_profile(self):
        version='ram-usb-v1-audio-listen-laptop-probe-6ada85bb-auto-return'
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        config=boot.limine_config('0123456789abcdef',version)
        for token in ('srvros.capture=audio-listen-30','srvros.audio=hda','srvros.capture-failure=reboot','srvros.workspace-volume=6ada85bb'):
            self.assertIn(token,config)
        for token in ('srvros.battery=on','srvros.aml=probe','srvros.desktop=session','probe-autoreboot','srvros.power=','srvros.vtd-window='):
            self.assertNotIn(token,config)
        for options in ({},dict(laptop_probe_volume='6ada85bb',hold_on_failure=True),dict(laptop_probe_volume='6ada85bb',battery_air61=True),dict(laptop_probe_volume='6ada85bb',desktop_volume='6ada85bb'),dict(laptop_probe_volume='6ada85bb',idle_capture=True)):
            with self.assertRaises(ValueError):boot.stage(audio_listen=True,**options)

    def test_navigation_attended_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-v76-desktop-37d8c5d0')
        for token in ('srvros.desktop=session','srvros.battery=on','srvros.desktop-guide=window-navigation','srvros.usb-network=ecm'):
            self.assertIn(token,config)
        for token in ('srvros.aml=probe','srvros.desktop-capacity-test','srvros.desktop-reopen-test','application-lifecycle'):
            self.assertNotIn(token,config)
        self.assertTrue(boot.DESKTOP_RE.fullmatch('ram-usb-v76-desktop-37d8c5d0'))
        for options in ({},dict(desktop_battery=True),dict(desktop_volume='37d8c5d0',desktop_battery=True,desktop_services=True,battery_air61=True),dict(desktop_volume='37d8c5d0',desktop_battery=True,desktop_services=True,desktop_lifecycle_trial=True)):
            with self.assertRaises(ValueError):boot.stage(desktop_navigation_trial=True,**options)

    def test_lifecycle_attended_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-v75-desktop-37d8c5d0')
        for token in ('srvros.desktop=session','srvros.battery=on','srvros.desktop-guide=application-lifecycle','srvros.audio=hda','srvros.usb-network=ecm'):
            self.assertIn(token,config)
        for token in ('srvros.aml=probe','srvros.desktop-capacity-test','srvros.desktop-reopen-test'):
            self.assertNotIn(token,config)
        self.assertNotIn('srvros.desktop-guide',boot.limine_config('0123456789abcdef','ram-usb-v55-desktop-37d8c5d0'))
        for options in ({},dict(desktop_battery=True),dict(desktop_volume='37d8c5d0',desktop_battery=True,desktop_services=True,battery_air61=True),dict(desktop_volume='37d8c5d0',desktop_battery=True,desktop_services=True,desktop_capacity_test=True)):
            with self.assertRaises(ValueError):boot.stage(desktop_lifecycle_trial=True,**options)

    def test_capacity_automatic_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-v73-desktop-37d8c5d0')
        for token in ('srvros.desktop=session','srvros.battery=on','srvros.desktop-capacity-test=on','srvros.audio=hda','srvros.usb-network=ecm'):
            self.assertIn(token,config)
        self.assertNotIn('srvros.aml=probe',config)
        self.assertNotIn('srvros.desktop-capacity-test',boot.limine_config('0123456789abcdef','ram-usb-v55-desktop-37d8c5d0'))
        for options in ({},dict(desktop_battery=True),dict(desktop_volume='37d8c5d0',desktop_battery=True,desktop_services=True,battery_air61=True)):
            with self.assertRaises(ValueError):boot.stage(desktop_capacity_test=True,**options)

    def test_air61_automatic_reopen_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-v72-desktop-6ada85bb')
        for token in ('srvros.desktop=session','srvros.battery=on','srvros.desktop-reopen-test=on','srvros.audio=hda','srvros.smc=read-only'):
            self.assertIn(token,config)
        self.assertNotIn('srvros.usb-network',config)
        normal=boot.limine_config('0123456789abcdef','ram-usb-v71-desktop-6ada85bb')
        self.assertNotIn('srvros.desktop-reopen-test',normal)
        for options in ({},dict(battery_air61=True),dict(desktop_battery=True,desktop_services=True)):
            with self.assertRaises(ValueError):boot.stage(desktop_reopen_test=True,**options)

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.stage = self.root / "stage"
        self.esp = self.root / "efi"
        self.base = self.esp / "EFI/srvros"
        self.snippet = self.root / "42_srvros"
        self.cfg = self.root / "grub.cfg"
        self.stage.mkdir()
        self.esp.mkdir()
        self.cfg.write_text("original Ubuntu config\n")
        self.fail_update = False
        self.stack = contextlib.ExitStack()
        self.addCleanup(self.stack.close)
        self.air_host = self.stack.enter_context(patch.object(boot, "air_desktop_host", return_value=False))
        for name, value in {"STAGE": self.stage, "ESP": self.esp, "BASE": self.base,
                            "SNIPPET": self.snippet, "GRUB_CFG": self.cfg}.items():
            self.stack.enter_context(patch.object(boot, name, value))
        self.stack.enter_context(patch.object(boot, "host_uuid", return_value="7000-79A2"))
        self.stack.enter_context(patch.object(boot.os, "geteuid", return_value=0))
        self.stack.enter_context(patch.object(boot.os, "sync"))
        self.stack.enter_context(patch.object(boot.shutil, "which", return_value="/mock/program"))
        self.stack.enter_context(patch.object(boot.subprocess, "run", side_effect=self.run_command))
        self.stack.enter_context(contextlib.redirect_stdout(io.StringIO()))

    def run_command(self, command, **kwargs):
        if command[0] == "update-grub":
            self.cfg.write_text("generated config\n")
            if self.fail_update:
                raise subprocess.CalledProcessError(1, command)
        return subprocess.CompletedProcess(command, 0)

    def payload(self, version, config_version=boot.CONFIG_VERSION):
        hashes = {name: hashlib.sha256((name + version).encode()).hexdigest()
                  for name in boot.FILES if not name.endswith("limine.conf")}
        release = boot.release_id(hashes, config_version)
        directory = self.stage / release
        directory.mkdir()
        for name in boot.FILES:
            path = directory / name
            path.parent.mkdir(exist_ok=True)
            path.write_text(boot.limine_config(release, config_version) if name.endswith("limine.conf") else name + version)
            hashes[name] = boot.digest(path)
        (directory / "manifest.json").write_text(json.dumps({"release": release, "sha256": hashes}))
        (self.stage / "latest").write_text(release)
        return release

    def test_install_reseeds_completed_gop_trace(self):
        trace = boot.air_efi_trace
        old, new = self.payload("old"), self.payload("new")
        for release in (old, new):
            manifest = self.stage / release / "manifest.json"
            manifest.write_text(json.dumps(dict(json.loads(manifest.read_text()), efi_trace_version=1)))
        boot.install(old)
        path = self.base / trace.PROBE
        seed = bytearray(path.read_bytes())
        for n, record in ((1, "entered 0000000000000000"), (2, "capture 0000000200000006"),
                          (6, "eg2-open 1 0 0 1 0")):
            seed[n * 64:(n + 1) * 64] = (record + "\n").encode().ljust(64, b"\0")
        # One pathless GOP on the console handle and one pathless EG2 child.
        routes = bytes.fromhex("0101 00010000 01010000 01010000 02010000")
        receipt = seed + b"GOP1" + struct.pack("<I", zlib.crc32(routes)) + routes
        path.write_bytes(receipt + b"x")
        with self.assertRaises(ValueError):
            boot.install(new)
        self.assertFalse((self.base / new).exists())
        self.assertEqual(path.read_bytes(), receipt + b"x")
        path.write_bytes(receipt)
        boot.install(new)
        self.assertEqual(trace.read(self.base, new)["grub"], "prepared")
        self.assertEqual(path.stat().st_size, 512)

    def test_install_checks_selected_release_identity(self):
        release = self.payload("requested")
        different = self.payload("different")
        (self.stage / release).rename(self.stage / "original")
        (self.stage / different).rename(self.stage / release)
        with self.assertRaises(ValueError):
            boot.install(release)
        self.assertFalse(self.snippet.exists())
        self.assertFalse(self.base.exists())

    def test_install_rejects_unlisted_files_and_links(self):
        release = self.payload("extra")
        source = self.stage / release
        for name in ("unlisted", "loader/unlisted"):
            entry = source / name
            entry.write_text("unexpected")
            with self.assertRaises(ValueError):
                boot.install(release)
            entry.unlink()
        loader = source / "loader"
        actual = self.stage / "backup"
        loader.rename(actual)
        loader.symlink_to(actual, target_is_directory=True)
        with self.assertRaises(ValueError):
            boot.install(release)
        self.assertFalse(self.base.exists())

    def test_native_desktop_profile(self):
        version="ram-usb-v17-desktop-37d8c5d0"
        release=self.payload("desktop", version)
        path=self.stage/release
        manifest=json.loads((path/"manifest.json").read_text());manifest["config_version"]=version
        (path/"manifest.json").write_text(json.dumps(manifest))
        self.assertEqual(boot.verify(path)["release"],release)
        config=(path/"limine.conf").read_text()
        for option in ("srvros.storage=ram","srvros.workspace-volume=37d8c5d0","srvros.trackpad=gestures","srvros.desktop=trial"):
            self.assertIn(option,config)
        self.assertNotIn("srvros.autotest",config)
        self.assertNotIn("srvros.trackpad-run",config)
        boot.install(release)
        self.assertEqual(json.loads((self.base/"state.json").read_text())["current"],release)

    def test_desktop_logging_profile(self):
        cfg=boot.limine_config("0123456789abcdef","ram-usb-v18-desktop-37d8c5d0")
        self.assertIn("srvros.desktop-release=0123456789abcdef",cfg)
        self.assertIn("srvros.laptop-services=probe",cfg)
        self.assertNotIn("laptop-services",boot.limine_config("0123456789abcdef","ram-usb-v17-desktop-37d8c5d0"))

    def test_audio_profile(self):
        version="ram-usb-v21-desktop-37d8c5d0"
        cfg=boot.limine_config("0123456789abcdef",version)
        self.assertIn('srvros.audio=hda',cfg)
        for flag in ('srvros.aml=probe','srvros.usb-network=ecm','srvros.sensors=cpu','srvros.smc=read-only'):self.assertIn(flag,cfg)
        self.assertIn('srvros.laptop-services=brightness',cfg)
        self.assertIn('srvros.desktop-release=0123456789abcdef',cfg)
        self.assertIsNotNone(boot.DESKTOP_RE.fullmatch(version))
        self.assertNotIn('srvros.audio=',boot.limine_config("0123456789abcdef","ram-usb-v20-desktop-37d8c5d0"))

    def test_session_workload_verifier(self):
        from desktop_session_workload import files, verify, SEED, ROUNDS
        run='0123456789abcdef'
        contents=files(run)
        prefix='session-'+run+'/'
        contents.update({prefix+'payload.bin':SEED,
                         prefix+'rounds.txt':''.join(f'{n}\n' for n in range(1,ROUNDS+1)).encode(),
                         prefix+'complete.txt':f'COMPLETE {run} {ROUNDS}\n'.encode()})
        self.assertEqual(verify(contents.__getitem__,run)['rounds'],60)
        for key in tuple(contents):
            saved=contents[key];contents[key]=b'incomplete'
            with self.assertRaises(ValueError): verify(contents.__getitem__,run)
            contents[key]=saved
        for bad in ('../bad','',run+'0'):
            with self.assertRaises(ValueError): files(bad)

    def test_device_check_profile(self):
        version='ram-usb-v58-desktop-37d8c5d0'
        self.assertIsNotNone(boot.DESKTOP_RE.fullmatch(version))
        cfg=boot.limine_config('0123456789abcdef',version)
        for token in ('srvros.desktop=trial','srvros.desktop-check=devices','srvros.usb-network=ecm','srvros.audio=hda','srvros.laptop-services=brightness','srvros.sensors=cpu','srvros.smc=read-only'):
            self.assertIn(token,cfg)
        for option in ('battery','aml','desktop-scale'):
            self.assertNotIn('srvros.'+option+'=',cfg)
        for legacy in ('22','37'):
            self.assertNotIn('srvros.desktop-check=',boot.limine_config('0123456789abcdef',f'ram-usb-v{legacy}-desktop-37d8c5d0'))
        for kwargs in ({}, {'desktop_volume':'37d8c5d0','desktop_scale':2}, {'desktop_volume':'37d8c5d0','desktop_battery':True}):
            with self.assertRaises(ValueError): boot.stage(desktop_device_checks=True,**kwargs)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='37d8c5d0',desktop_device_checks=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'kernel/srvros.elf')

    def test_basic_desktop_profile(self):
        cfg=boot.limine_config("0123456789abcdef","ram-usb-v53-desktop-6ada85bb")
        self.assertIn('srvros.desktop-release=0123456789abcdef',cfg)
        self.assertIn('srvros.desktop=trial',cfg)
        self.assertIn('srvros.trackpad=gestures',cfg)
        for option in ('laptop-services','aml','audio','smc','power','capture','sensors','usb-network'):
            self.assertNotIn('srvros.'+option+'=',cfg)
        for kwargs in ({}, {'desktop_scale':2}, {'desktop_audio':True}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_basic=True, **kwargs)

    def test_basic_brightness_profile(self):
        version='ram-usb-v56-desktop-6ada85bb'
        self.assertIsNotNone(boot.DESKTOP_RE.fullmatch(version))
        cfg=boot.limine_config('0123456789abcdef',version)
        for token in ('srvros.laptop-services=brightness','srvros.desktop=trial','srvros.trackpad=gestures','srvros.desktop-release=0123456789abcdef'):
            self.assertIn(token,cfg)
        for option in ('aml','audio','smc','power','capture','sensors','usb-network','battery','desktop-scale'):
            self.assertNotIn('srvros.'+option+'=',cfg)
        for kwargs in ({'desktop_scale':2},{'desktop_sensors':True},{'desktop_battery':True}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',desktop_basic=True,desktop_brightness=True,**kwargs)

        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',desktop_basic=True,desktop_brightness=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'kernel/srvros.elf')

    def test_basic_audio_profile(self):
        version='ram-usb-v57-desktop-6ada85bb'
        self.assertIsNotNone(boot.DESKTOP_RE.fullmatch(version))
        cfg=boot.limine_config('0123456789abcdef',version)
        for token in ('srvros.laptop-services=brightness','srvros.audio=hda','srvros.desktop=trial','srvros.trackpad=gestures'):
            self.assertIn(token,cfg)
        for option in ('aml','smc','power','capture','sensors','usb-network','battery','desktop-scale'):
            self.assertNotIn('srvros.'+option+'=',cfg)
        for kwargs in ({'desktop_scale':2},{'desktop_network':True},{'desktop_battery':True}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',desktop_basic=True,desktop_brightness=True,desktop_audio=True,**kwargs)
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',desktop_basic=True,desktop_audio=True)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',desktop_basic=True,desktop_brightness=True,desktop_audio=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_basic_sensors_profile(self):
        version='ram-usb-v59-desktop-6ada85bb'
        self.assertIsNotNone(boot.DESKTOP_RE.fullmatch(version))
        cfg=boot.limine_config('0123456789abcdef',version)
        for token in ('srvros.sensors=cpu','srvros.smc=read-only','srvros.audio=hda','srvros.laptop-services=brightness','srvros.desktop=trial'):
            self.assertIn(token,cfg)
        for option in ('aml','power','capture','usb-network','battery','desktop-scale'):
            self.assertNotIn('srvros.'+option+'=',cfg)
        for kwargs in ({'desktop_scale':2},{'desktop_network':True},{'desktop_battery':True}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',desktop_basic=True,desktop_brightness=True,desktop_audio=True,desktop_sensors=True,**kwargs)
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',desktop_basic=True,desktop_brightness=True,desktop_sensors=True)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',desktop_basic=True,desktop_brightness=True,desktop_audio=True,desktop_sensors=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_battery_desktop_profile(self):
        version="ram-usb-v54-desktop-37d8c5d0"
        cfg=boot.limine_config("0123456789abcdef",version)
        self.assertIsNotNone(boot.DESKTOP_RE.fullmatch(version))
        self.assertIn('srvros.desktop=session',cfg)
        self.assertIn('srvros.battery=on',cfg)
        self.assertNotIn('srvros.desktop=trial',cfg)
        for option in ('laptop-services','aml','audio','smc','power','capture','sensors','usb-network'):
            self.assertNotIn('srvros.'+option+'=',cfg)
        for kwargs in ({}, {'desktop_volume':'37d8c5d0','desktop_basic':True},
                       {'desktop_volume':'37d8c5d0','desktop_scale':2},
                       {'desktop_volume':'37d8c5d0','desktop_audio':True}):
            with self.assertRaises(ValueError):boot.stage(desktop_battery=True, **kwargs)
        for name in ('limine-binary/BOOTX64.EFI','acpi-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='37d8c5d0',desktop_battery=True)
        manifest=boot.verify(self.stage/release)
        self.assertEqual(manifest['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-battery/srvros.elf')

    def test_air61_ordinary_battery_profile(self):
        version='ram-usb-v70-desktop-6ada85bb'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIsNotNone(boot.DESKTOP_RE.fullmatch(version))
        for flag in ('srvros.desktop=session','srvros.battery=on','srvros.workspace-volume=6ada85bb'):
            self.assertIn(flag,cfg)
        for option in ('capture','aml','laptop-services','audio','smc','sensors','usb-network'):
            self.assertNotIn('srvros.'+option+'=',cfg)
        base=dict(desktop_volume='6ada85bb',desktop_battery=True,battery_air61=True)
        for extra in ({'desktop_scale':2},{'laptop_probe_volume':'6ada85bb'},
                      {'battery_home_work':True},{'hold_on_failure':True},{'desktop_basic':True}):
            with self.assertRaises(ValueError):boot.stage(**(base|extra))
        with self.assertRaises(ValueError):boot.stage(desktop_volume='6ada85bb',battery_air61=True)
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(**base)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air72_shared_diagnostic_profiles(self):
        profiles={'desktop_reopen_test':(79,'desktop-reopen-test=on'),
                  'desktop_audio_io_test':(80,'desktop-audio-io=on'),
                  'desktop_audio_io_attended':(81,'desktop-audio-io=attended'),
                  'desktop_power_test':(82,'desktop-power=on')}
        for name in ('limine-binary/BOOTX64.EFI','acpi-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        for flag,(version,token) in profiles.items():
            base=dict(desktop_volume='37d8c5d0',desktop_battery=True,desktop_services=True,**{flag:True})
            with self.subTest(flag=flag),patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
                release=boot.stage(**base)
            manifest=boot.verify(self.stage/release)
            self.assertEqual(manifest['config_version'],f'ram-usb-v{version}-desktop-37d8c5d0')
            self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-battery/srvros.elf')
            config=(self.stage/release/'limine.conf').read_text()
            for wanted in ('desktop=session','battery=on','audio=hda','sensors=cpu','smc=read-only',token):
                self.assertIn('srvros.'+wanted,config)
            for unwanted in ('aml=','usb-network=','idle=','desktop-guide='):
                self.assertNotIn('srvros.'+unwanted,config)
            self.assertEqual('srvros.power=read-only' in config,flag=='desktop_power_test')
            for extra in ({'desktop_scale':2},{'repeat':5},{'desktop_services':False},
                          {'desktop_battery':False},{'desktop_capacity_test':True},
                          {'desktop_device_checks':True},{'hold_on_failure':True},
                          *({other:True} for other in profiles if other!=flag)):
                with self.subTest(flag=flag,extra=extra),self.assertRaises(ValueError):boot.stage(**(base|extra))

    def test_air61_desktop_power_profile(self):
        version='ram-usb-v78-desktop-6ada85bb'
        config=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.desktop-power=on',config)
        self.assertIn('srvros.power=read-only',config)
        self.assertIn('srvros.battery=on',config)
        base=dict(desktop_volume='6ada85bb',desktop_battery=True,battery_air61=True,desktop_services=True,desktop_power_test=True)
        for extra in ({'desktop_reopen_test':True},{'desktop_audio_io_test':True},{'desktop_services':False},{'desktop_scale':2},{'desktop_lifecycle_trial':True}):
            with self.assertRaises(ValueError):boot.stage(**(base|extra))

        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(**base)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air61_automatic_audio_io_profile(self):
        version='ram-usb-v74-desktop-6ada85bb'
        cfg=boot.limine_config('0123456789abcdef',version)
        for token in ('desktop=session','battery=on','desktop-audio-io=on','audio=hda','sensors=cpu','smc=read-only'):
            self.assertIn('srvros.'+token,cfg)
        for token in ('aml=','usb-network=','desktop-reopen-test=','desktop-capacity-test='):
            self.assertNotIn('srvros.'+token,cfg)
        base=dict(desktop_volume='6ada85bb',desktop_battery=True,battery_air61=True,desktop_services=True,desktop_audio_io_test=True)
        for extra in ({'desktop_reopen_test':True},{'desktop_capacity_test':True},{'desktop_services':False}):
            with self.assertRaises(ValueError):boot.stage(**(base|extra))
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(**base)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_air61_attended_audio_io_profile(self):
        version='ram-usb-v77-desktop-6ada85bb'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.desktop-audio-io=attended',cfg)
        for token in ('desktop=session','battery=on','audio=hda','sensors=cpu','smc=read-only'):
            self.assertIn('srvros.'+token,cfg)
        for token in ('aml=','usb-network=','desktop-reopen-test=','desktop-capacity-test='):
            self.assertNotIn('srvros.'+token,cfg)
        base=dict(desktop_volume='6ada85bb',desktop_battery=True,battery_air61=True,desktop_services=True,desktop_audio_io_attended=True)
        for extra in ({'desktop_reopen_test':True},{'desktop_audio_io_test':True},{'desktop_capacity_test':True},{'desktop_services':False},{'desktop_scale':2},{'desktop_lifecycle_trial':True},{'desktop_navigation_trial':True}):
            with self.assertRaises(ValueError):boot.stage(**(base|extra))
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(**base)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_air61_combined_services_profile(self):
        version='ram-usb-v71-desktop-6ada85bb'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIsNotNone(boot.DESKTOP_RE.fullmatch(version))
        for option in ('desktop=session','battery=on','laptop-services=brightness',
                       'audio=hda','sensors=cpu','smc=read-only'):
            self.assertIn('srvros.'+option,cfg)
        for option in ('aml','capture','power','desktop-scale','usb-network'):
            self.assertNotIn('srvros.'+option+'=',cfg)
        base=dict(desktop_volume='6ada85bb',desktop_battery=True,battery_air61=True,desktop_services=True)
        for extra in ({'desktop_scale':2},{'desktop_network':True},{'battery_home_work':True},
                      {'desktop_device_checks':True},{'hold_on_failure':True}):
            with self.assertRaises(ValueError):boot.stage(**(base|extra))
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(**base)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_integrated_desktop_profile(self):
        version="ram-usb-v55-desktop-37d8c5d0"
        cfg=boot.limine_config("0123456789abcdef",version)
        self.assertIsNotNone(boot.DESKTOP_RE.fullmatch(version))
        for option in ('desktop=session','battery=on','laptop-services=brightness',
                       'audio=hda','sensors=cpu','smc=read-only','usb-network=ecm'):
            self.assertIn('srvros.'+option,cfg)
        for option in ('aml','capture','power','desktop-scale'):
            self.assertNotIn('srvros.'+option+'=',cfg)
        for kwargs in ({}, {'desktop_volume':'37d8c5d0'},
                       {'desktop_volume':'37d8c5d0','desktop_basic':True}):
            with self.assertRaises(ValueError):boot.stage(desktop_services=True,**kwargs)
        for name in ('limine-binary/BOOTX64.EFI','acpi-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='37d8c5d0',desktop_battery=True,desktop_services=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-battery/srvros.elf')

    def test_brightness_profile(self):
        cfg=boot.limine_config("0123456789abcdef","ram-usb-v20-desktop-37d8c5d0")
        self.assertIn('srvros.laptop-services=brightness',cfg)
        self.assertIn('srvros.desktop=trial',cfg)
        self.assertNotIn('probe-autoreboot',cfg)

    def test_desktop_excludes_optional_aml_probe(self):
        release="0123456789abcdef"
        old=boot.limine_config(release,"ram-usb-v21-desktop-37d8c5d0")
        new=boot.limine_config(release,"ram-usb-v22-desktop-37d8c5d0")
        self.assertEqual(new,old.replace(" srvros.aml=probe",""))
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name
            path.parent.mkdir(parents=True,exist_ok=True)
            path.write_bytes(b'test desktop payload')
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            staged=boot.stage(desktop_volume="37d8c5d0")
        manifest=boot.verify(self.stage/staged)
        self.assertEqual(manifest['config_version'],'ram-usb-v22-desktop-37d8c5d0')
        self.assertNotIn('srvros.aml=',(self.stage/staged/'limine.conf').read_text())

    def test_air61_battery_sampling_is_isolated(self):
        version="ram-usb-v61-laptop-probe-6ada85bb-auto-return"
        cfg=boot.limine_config("0123456789abcdef",version)
        self.assertIn('srvros.capture=battery ',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        for token in ('srvros.battery=on','srvros.desktop=','srvros.aml=','srvros.battery-preflight='):
            self.assertNotIn(token,cfg)
        for name in ('hold_on_failure','battery_preflight','battery_capture','battery_service','desktop_battery'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,**{name:True})
        with self.assertRaises(ValueError):boot.stage(battery_air61=True)
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air61_smbus_capture_is_isolated(self):
        version='ram-usb-v62-laptop-probe-6ada85bb-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-smbus ',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        for name in ('hold_on_failure','battery_service','battery_home','battery_smbus_files','desktop_battery'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_smbus=True,**{name:True})
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_smbus=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air61_smbus_transitions_is_isolated(self):
        version='ram-usb-v63-laptop-probe-6ada85bb-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-smbus-transitions ',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        for name in ('hold_on_failure','battery_service','battery_home','battery_smbus','desktop_battery'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_transitions=True,**{name:True})
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_transitions=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air61_smbus_files_is_isolated(self):
        version='ram-usb-v64-laptop-probe-6ada85bb-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-smbus-files ',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        for name in ('hold_on_failure','battery_service','battery_home','battery_smbus','battery_transitions','desktop_battery'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_smbus_files=True,**{name:True})
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_smbus_files=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air61_home_is_isolated(self):
        version='ram-usb-v65-laptop-probe-6ada85bb-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-home ',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        for name in ('hold_on_failure','battery_service','battery_smbus_files','battery_smbus','battery_transitions','desktop_battery'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_home=True,**{name:True})
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_home=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air61_home_session_is_isolated(self):
        version='ram-usb-v66-laptop-probe-6ada85bb-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-home-session ',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        for name in ('battery_home','battery_home_desktop','battery_home_transitions','hold_on_failure','battery_service','battery_smbus_files','battery_smbus','battery_transitions','desktop_battery'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_home_session=True,**{name:True})
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_home_session=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air61_home_desktop_is_isolated(self):
        version='ram-usb-v67-laptop-probe-6ada85bb-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-home-desktop ',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        for name in ('battery_home','battery_home_session','battery_home_transitions','hold_on_failure','battery_service','battery_smbus_files','battery_smbus','battery_transitions','desktop_battery'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_home_desktop=True,**{name:True})
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_home_desktop=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air61_home_transitions_is_isolated(self):
        version='ram-usb-v68-laptop-probe-6ada85bb-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-home-transitions ',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        for name in ('battery_home','battery_home_session','battery_home_desktop','hold_on_failure','battery_service','battery_smbus_files','battery_smbus','battery_transitions','desktop_battery'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_home_transitions=True,**{name:True})
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_home_transitions=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air61_home_work_is_isolated(self):
        with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='6ada85bb',battery_home_work=True)
        version='ram-usb-v69-laptop-probe-6ada85bb-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-home-work ',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        for name in ('battery_home','battery_home_session','battery_home_desktop','battery_home_transitions','hold_on_failure','battery_service','battery_smbus_files','battery_smbus','battery_transitions','desktop_battery'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_home_work=True,**{name:True})
        for name in ('limine-binary/BOOTX64.EFI','acpi-air61-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_air61=True,battery_home_work=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air61-battery/srvros.elf')

    def test_air61_battery_preflight(self):
        version="ram-usb-v60-laptop-probe-6ada85bb-auto-return"
        release=self.payload("preflight",version)
        path=self.stage/release/"manifest.json"
        m=json.loads(path.read_text());m["config_version"]=version;path.write_text(json.dumps(m))
        boot.install(release)
        cfg=boot.limine_config(release,version)
        self.assertIn('srvros.battery-preflight=air61',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        self.assertIn('srvros.laptop-services=probe-autoreboot',cfg)
        for forbidden in ('srvros.aml=', 'srvros.battery=on', 'srvros.capture=battery', 'srvros.audio=', 'srvros.smc=', 'srvros.desktop='):
            self.assertNotIn(forbidden,cfg)
        for option in ('battery_capture','desktop_basic','idle_capture','aml_capture','power_telemetry','keyboard_capture','cpu_load_capture','battery_home','desktop_device_checks'):
            with self.assertRaises(ValueError):
                boot.stage(laptop_probe_volume='6ada85bb',battery_preflight=True,**{option:True})
        with self.assertRaises(ValueError): boot.stage(battery_preflight=True)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_preflight=True)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)

    def test_automatic_laptop_probe_profile(self):
        version="ram-usb-v19-laptop-probe-37d8c5d0"
        release=self.payload("probe",version)
        path=self.stage/release/'manifest.json'
        m=json.loads(path.read_text());m['config_version']=version;path.write_text(json.dumps(m))
        boot.install(release)
        cfg=boot.limine_config(release,version)
        self.assertIn('srvros.laptop-services=probe-autoreboot',cfg)
        self.assertIn('srvros.workspace-volume=37d8c5d0',cfg)
        self.assertNotIn('srvros.desktop=trial',cfg)
        for options in ({'diagnostic':True},{'desktop_volume':'37d8c5d0'},{'workspace_volume':'37d8c5d0'}):
            with self.assertRaises(ValueError): boot.stage(laptop_probe_volume='37d8c5d0',**options)
        with self.assertRaises(ValueError): boot.stage(laptop_probe_volume='bad')

    def test_cli_accepts_standard_exfat_uuid(self):
        self.assertEqual(boot.compact_volume_uuid("37D8-C5D0"),"37d8c5d0")
        self.assertEqual(boot.compact_volume_uuid("37d8c5d0"),"37d8c5d0")
        for bad in ("-37d8c5d0","37d8--c5d0","37d8c5d00","not-a-uuid"):
            with self.assertRaises(boot.argparse.ArgumentTypeError): boot.compact_volume_uuid(bad)

    def test_posix_profile_is_separate(self):
        version='ram-usb-v1-posix-laptop-probe-37d8c5d0-auto-return'
        self.assertIsNotNone(boot.LAPTOP_PROBE_RE.fullmatch(version))
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=posix',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        for option in ('srvros.aml', 'srvros.battery', 'srvros.laptop-services', 'srvros.audio'):
            self.assertNotIn(option,cfg)
        for extra in ({},{'desktop_idle_capture':True},{'hold_on_failure':True},{'battery_air61':True},{'storage_wait_capture':True}):
            options={'posix_capture':True,**extra}
            if extra:options['laptop_probe_volume']='37d8c5d0'
            with self.assertRaises(ValueError):boot.stage(**options)

    def test_storage_wait_profile_is_separate(self):
        version='ram-usb-v1-storage-wait-laptop-probe-37d8c5d0-auto-return'
        self.assertIsNotNone(boot.LAPTOP_PROBE_RE.fullmatch(version))
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=storage-wait',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        self.assertNotIn('srvros.aml',cfg)
        for extra in ({},{'desktop_idle_capture':True},{'hold_on_failure':True},{'battery_air61':True},{'power_telemetry':True}):
            options={'storage_wait_capture':True,**extra}
            if extra:options['laptop_probe_volume']='37d8c5d0'
            with self.assertRaises(ValueError):boot.stage(**options)
        self.assertNotIn('storage-wait',boot.limine_config('0123456789abcdef','ram-usb-v26-laptop-probe-37d8c5d0-auto-return'))

    def test_desktop_idle_profile_is_separate(self):
        version="ram-usb-v25-laptop-probe-37d8c5d0"
        self.assertIsNotNone(boot.LAPTOP_PROBE_RE.fullmatch(version))
        config=boot.limine_config("0123456789abcdef",version)
        self.assertIn("srvros.capture=desktop-idle",config)
        self.assertIn("srvros.smc=read-only",config)
        self.assertNotIn("srvros.aml=probe",config)
        self.assertNotIn("srvros.desktop=trial",config)
        with self.assertRaises(ValueError): boot.stage(desktop_idle_capture=True)
        with self.assertRaises(ValueError): boot.stage(laptop_probe_volume='37d8c5d0',desktop_idle_capture=True,idle_capture=True)

    def test_power_telemetry_requires_explicit_desktop_idle(self):
        version='ram-usb-v26-laptop-probe-37d8c5d0'
        release=self.payload('power',version)
        path=self.stage/release/'manifest.json'
        manifest=json.loads(path.read_text());manifest['config_version']=version;path.write_text(json.dumps(manifest))
        self.assertEqual(boot.verify(path.parent)['release'],release)
        config=boot.limine_config(release,version)
        for flag in ('srvros.capture=desktop-idle','srvros.power=read-only','srvros.smc=read-only'):self.assertIn(flag,config)
        self.assertNotIn('srvros.aml=',config)
        for v in (23,24,25):self.assertNotIn('srvros.power=',boot.limine_config(release,f'ram-usb-v{v}-laptop-probe-37d8c5d0'))
        for options in ({},{'idle_capture':True},{'aml_capture':True},{'desktop_volume':'37d8c5d0'}):
            with self.assertRaises(ValueError):boot.stage(power_telemetry=True,**options)
        with self.assertRaises(ValueError):boot.stage(power_telemetry=True,desktop_idle_capture=True)

    def test_network_sensor_desktop_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-v37-desktop-0e535900')
        for flag in ('resolution: 2880x1800','srvros.desktop-scale=2','srvros.usb-network=ecm','srvros.smc=read-only','srvros.audio=hda'):
            self.assertIn(flag,cfg)
        self.assertNotIn('srvros.aml',cfg)
        self.assertNotIn('srvros.usb-network',boot.limine_config('0123456789abcdef','ram-usb-v36-desktop-0e535900'))
        with self.assertRaises(ValueError): boot.stage(desktop_network=True)

    def test_scaled_desktop_profile(self):
        cfg=boot.limine_config("0123456789abcdef","ram-usb-v29-desktop-37d8c5d0")
        self.assertIn("srvros.desktop-scale=2",cfg)
        self.assertIn("resolution: 2880x1800",cfg)
        self.assertIn("srvros.trackpad=gestures",cfg)
        self.assertNotIn("srvros.aml",cfg)
        with self.assertRaises(ValueError): boot.stage(desktop_scale=2)
        with self.assertRaises(ValueError): boot.stage(desktop_scale=3,desktop_volume="37d8c5d0")

    def test_scaled_audio_profile(self):
        cfg=boot.limine_config("0123456789abcdef","ram-usb-v31-desktop-37d8c5d0")
        for token in ("srvros.audio=hda","srvros.desktop-scale=2","srvros.laptop-services=brightness","resolution: 2880x1800"):
            self.assertIn(token,cfg)
        for token in ("srvros.aml=","srvros.smc=","srvros.usb-network="):
            self.assertNotIn(token,cfg)
        with self.assertRaises(ValueError): boot.stage(desktop_audio=True)

    def test_scaled_brightness_profile(self):
        cfg=boot.limine_config("0123456789abcdef","ram-usb-v30-desktop-37d8c5d0")
        self.assertIn("srvros.desktop-scale=2",cfg)
        self.assertIn("srvros.laptop-services=brightness",cfg)
        self.assertIn("resolution: 2880x1800",cfg)
        for forbidden in ("srvros.audio=", "srvros.aml=", "srvros.smc="):
            self.assertNotIn(forbidden,cfg)
        with self.assertRaises(ValueError): boot.stage(desktop_brightness=True)
        with self.assertRaises(ValueError): boot.stage(desktop_volume="37d8c5d0",desktop_brightness=True)

    def test_keyboard_capture_profile(self):
        version="ram-usb-v28-laptop-probe-37d8c5d0"
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        cfg=boot.limine_config("0123456789abcdef",version)
        self.assertIn("srvros.capture=keyboard",cfg)
        self.assertIn("srvros.laptop-services=probe-autoreboot",cfg)
        self.assertNotIn("srvros.aml",cfg)
        self.assertNotIn("srvros.capture=keyboard",boot.limine_config("0123456789abcdef","ram-usb-v19-laptop-probe-37d8c5d0"))
        with self.assertRaises(ValueError): boot.stage(keyboard_capture=True)
        with self.assertRaises(ValueError): boot.stage(keyboard_capture=True,idle_capture=True,laptop_probe_volume="37d8c5d0")

    def test_idle_capture_profile_is_separate_and_has_no_aml(self):
        version="ram-usb-v23-laptop-probe-37d8c5d0"
        release=self.payload("idle",version)
        path=self.stage/release/"manifest.json"
        manifest=json.loads(path.read_text());manifest["config_version"]=version
        path.write_text(json.dumps(manifest))
        boot.install(release)
        cfg=boot.limine_config(release,version)
        for flag in ('srvros.capture=idle','srvros.sensors=cpu','srvros.smc=read-only','srvros.audio=hda'):
            self.assertIn(flag,cfg)
        self.assertNotIn('srvros.aml=probe',cfg)
        self.assertNotIn('srvros.desktop=trial',cfg)
        self.assertNotIn('srvros.capture=idle',boot.limine_config(release,'ram-usb-v19-laptop-probe-37d8c5d0'))
        with self.assertRaises(ValueError): boot.stage(idle_capture=True)
        with self.assertRaises(ValueError): boot.stage(idle_capture=True,laptop_probe_volume='37d8c5d0',desktop_volume='37d8c5d0')

    def test_native_battery_is_explicit_separate_kernel(self):
        version = "ram-usb-v31-laptop-probe-37d8c5d0"
        release = self.payload("battery", version)
        cfg = boot.limine_config(release, version)
        self.assertIn('srvros.capture=battery', cfg)
        for flag in ('srvros.aml=', 'srvros.desktop=trial', 'srvros.laptop-services=', 'srvros.smc='):
            self.assertNotIn(flag, cfg)
        path = self.stage/release/"manifest.json"
        manifest = json.loads(path.read_text()); manifest["config_version"] = version
        path.write_text(json.dumps(manifest))
        boot.verify(self.stage/release)
        with self.assertRaises(ValueError): boot.stage(battery_capture=True)
        for other in ('idle_capture', 'aml_capture', 'desktop_idle_capture'):
            with self.assertRaises(ValueError):
                boot.stage(battery_capture=True, laptop_probe_volume='37d8c5d0', **{other:True})
        # Real staging with temporary payloads proves the special profile cannot
        # silently take the ordinary kernel (or the synthetic VM binding).
        for name, data in {'build/limine-binary/BOOTX64.EFI':b'loader',
                           'build/kernel/srvros.elf':b'normal',
                           'build/acpi-battery/srvros.elf':b'native',
                           'build/acpi-battery/vm.elf':b'model',
                           'build/initramfs.tar':b'initramfs'}.items():
            path = self.root/name; path.parent.mkdir(parents=True,exist_ok=True); path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged = boot.stage(battery_capture=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertTrue(boot.verify(self.stage/staged)['config_version'].endswith('-auto-return'))
        self.assertIn('srvros.capture-failure=reboot',(self.stage/staged/'limine.conf').read_text())

    def test_unattended_recipe_keeps_existing_and_guided_profiles(self):
        old='ram-usb-v33-laptop-probe-37d8c5d0'
        self.assertNotIn('srvros.capture-failure',boot.limine_config('0'*16,old))
        new=old+'-auto-return'
        release=self.payload('unattended',new)
        path=self.stage/release/'manifest.json'
        manifest=json.loads(path.read_text());manifest['config_version']=new
        path.write_text(json.dumps(manifest))
        self.assertEqual(boot.verify(path.parent)['config_version'],new)
        self.assertIn('srvros.capture-failure=reboot',boot.limine_config(release,new))
        self.assertNotIn('srvros.capture-failure',boot.limine_config('0'*16,'ram-usb-v32-laptop-probe-37d8c5d0'))
        with self.assertRaises(ValueError):boot.stage(hold_on_failure=True)

    def test_battery_transitions_preserve_v31_recipe(self):
        v31='ram-usb-v31-laptop-probe-37d8c5d0';v32='ram-usb-v32-laptop-probe-37d8c5d0'
        a=self.payload('battery',v31);b=self.payload('battery',v32)
        for release,version in ((a,v31),(b,v32)):
            path=self.stage/release/'manifest.json'
            manifest=json.loads(path.read_text());manifest['config_version']=version
            path.write_text(json.dumps(manifest))
        self.assertNotEqual(a,b)
        self.assertIn('srvros.capture=battery-transitions',boot.limine_config(b,v32))
        self.assertNotIn('battery-transitions',boot.limine_config(a,v31))
        boot.verify(self.stage/a);boot.verify(self.stage/b)
        with self.assertRaises(ValueError):boot.stage(battery_transitions=True)
        for other in ('battery_capture','idle_capture','aml_capture','desktop_idle_capture'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='37d8c5d0',battery_transitions=True,**{other:True})
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/acpi-battery/vm.elf':b'model','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_transitions=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')

    def test_battery_service_is_a_separate_native_recipe(self):
        version='ram-usb-v33-laptop-probe-37d8c5d0'
        release=self.payload('service',version);path=self.stage/release/'manifest.json'
        manifest=json.loads(path.read_text());manifest['config_version']=version
        path.write_text(json.dumps(manifest));boot.verify(path.parent)
        self.assertIn('srvros.capture=battery-service',boot.limine_config(release,version))
        for old in ('31','32'):
            self.assertNotIn('battery-service',boot.limine_config(release,f'ram-usb-v{old}-laptop-probe-37d8c5d0'))
        with self.assertRaises(ValueError):boot.stage(battery_service=True)
        for other in ('battery_capture','battery_transitions','idle_capture','aml_capture','desktop_idle_capture'):
            with self.assertRaises(ValueError):boot.stage(laptop_probe_volume='37d8c5d0',battery_service=True,**{other:True})
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/acpi-battery/vm.elf':b'model','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_service=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')

    def test_battery_usb_read_is_automatic_and_native(self):
        version='ram-usb-v34-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-usb-read',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_usb_read=True)
        with self.assertRaises(ValueError):boot.stage(battery_usb_read=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_usb_read=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_usb_read=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_usb_write_is_automatic_and_native(self):
        version='ram-usb-v36-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-usb-write',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_usb_write=True)
        with self.assertRaises(ValueError):boot.stage(battery_usb_write=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_usb_write=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_usb_write=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_filesystem_is_automatic_and_native(self):
        version='ram-usb-v38-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-filesystem',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_filesystem=True)
        with self.assertRaises(ValueError):boot.stage(battery_filesystem=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_filesystem=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_filesystem=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_desktop_is_automatic_and_native(self):
        version='ram-usb-v40-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-desktop',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_desktop=True)
        with self.assertRaises(ValueError):boot.stage(battery_desktop=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_desktop=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_desktop=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_text_is_automatic_and_native(self):
        version='ram-usb-v41-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-text',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_text=True)
        with self.assertRaises(ValueError):boot.stage(battery_text=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_text=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_text=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_text=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_load_is_automatic_and_native(self):
        version='ram-usb-v42-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-load',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_load=True)
        with self.assertRaises(ValueError):boot.stage(battery_load=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_load=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_load=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_load=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_app_files_is_automatic_and_native(self):
        version='ram-usb-v43-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-app-files',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_app_files=True)
        with self.assertRaises(ValueError):boot.stage(battery_app_files=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_app_files=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_app_files=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_app_files=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_home_desktop_is_automatic_and_native(self):
        version='ram-usb-v51-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-home-desktop',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_home_desktop=True)
        with self.assertRaises(ValueError):boot.stage(battery_home_desktop=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_home_desktop=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_home_desktop=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_home_desktop=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_home_transitions_is_automatic_and_native(self):
        version='ram-usb-v52-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-home-transitions',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_home_transitions=True)
        with self.assertRaises(ValueError):boot.stage(battery_home_transitions=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_home_transitions=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_home_transitions=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_home_transitions=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_home_session_is_automatic_and_native(self):
        version='ram-usb-v49-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-home-session',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_home_session=True)
        with self.assertRaises(ValueError):boot.stage(battery_home_session=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_home_session=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_home_session=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_home_session=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_home_is_automatic_and_native(self):
        version='ram-usb-v48-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-home',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_home=True)
        with self.assertRaises(ValueError):boot.stage(battery_home=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_home=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_home=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_home=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_smbus_files_is_automatic_and_native(self):
        version='ram-usb-v47-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-smbus-files',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_smbus_files=True)
        with self.assertRaises(ValueError):boot.stage(battery_smbus_files=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_smbus_files=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_smbus_files=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_smbus_files=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_smbus_is_automatic_and_native(self):
        version='ram-usb-v46-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-smbus',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_smbus=True)
        with self.assertRaises(ValueError):boot.stage(battery_smbus=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_smbus=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_smbus=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_smbus=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_query_is_automatic_and_native(self):
        version='ram-usb-v45-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-query',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_query=True)
        with self.assertRaises(ValueError):boot.stage(battery_query=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_query=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_query=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_query=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_battery_controls_is_automatic_and_native(self):
        version='ram-usb-v44-laptop-probe-37d8c5d0-auto-return'
        cfg=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=battery-controls',cfg)
        self.assertIn('srvros.capture-failure=reboot',cfg)
        with self.assertRaises(ValueError):boot.stage(battery_controls=True)
        with self.assertRaises(ValueError):boot.stage(battery_controls=True,laptop_probe_volume='37d8c5d0',hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(battery_controls=True,laptop_probe_volume='37d8c5d0',battery_service=True)
        with self.assertRaises(ValueError):boot.stage(battery_controls=True,laptop_probe_volume='37d8c5d0',battery_desktop=True)
        for name,data in {'build/limine-binary/BOOTX64.EFI':b'loader','build/kernel/srvros.elf':b'normal',
                          'build/acpi-battery/srvros.elf':b'native','build/initramfs.tar':b'init'}.items():
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['abc',b'']):
            staged=boot.stage(battery_controls=True,laptop_probe_volume='37d8c5d0')
        self.assertEqual((self.stage/staged/'srvros.elf').read_bytes(),b'native')
        self.assertEqual(boot.verify(self.stage/staged)['config_version'],version)

    def test_aml_capture_is_explicit_and_separate(self):
        version="ram-usb-v24-laptop-probe-37d8c5d0"
        release=self.payload("aml",version)
        path=self.stage/release/"manifest.json"
        manifest=json.loads(path.read_text());manifest["config_version"]=version
        path.write_text(json.dumps(manifest));boot.install(release)
        cfg=boot.limine_config(release,version)
        self.assertIn('srvros.capture=aml',cfg);self.assertIn('srvros.aml=probe',cfg)
        self.assertNotIn('srvros.desktop=trial',cfg);self.assertNotIn('srvros.audio=hda',cfg)
        with self.assertRaises(ValueError): boot.stage(aml_capture=True)
        with self.assertRaises(ValueError): boot.stage(laptop_probe_volume='37d8c5d0',aml_capture=True,idle_capture=True)

    def test_three_updates_keep_current_and_previous(self):
        releases = []
        for version in ("one", "two", "three"):
            releases.append(self.payload(version))
            boot.install()
        state = json.loads((self.base / "state.json").read_text())
        self.assertEqual(state["current"], releases[2])
        self.assertEqual(state["previous"], releases[1])
        self.assertFalse((self.base / releases[0]).exists())
        self.assertTrue((self.base / releases[1]).is_dir())
        self.assertIn("--id srvros-previous", self.snippet.read_text())
        # An identical redeploy must retain the previous release.
        boot.install()
        self.assertEqual(json.loads((self.base / "state.json").read_text()), state)

    def test_corrupt_obsolete_release_fails_before_install_mutation(self):
        first = self.payload("first"); boot.install(first)
        second = self.payload("second"); boot.install(second)
        third = self.payload("third")
        (self.base / first / "srvros.elf").write_bytes(b"corrupt")
        paths = (self.snippet, self.cfg, self.base / "state.json")
        before = {path: path.read_bytes() for path in paths}
        with patch.object(boot.subprocess, "run", side_effect=self.run_command) as command:
            with self.assertRaises(ValueError):
                boot.install(third)
            command.assert_not_called()
        self.assertFalse((self.base / third).exists())
        self.assertEqual(before, {path: path.read_bytes() for path in paths})
        self.assertTrue((self.base / first).exists())
        self.assertTrue((self.base / second).exists())

    def test_failed_update_restores_grub_and_old_selection(self):
        first = self.payload("one")
        boot.install()
        before = {path: path.read_bytes() for path in (self.snippet, self.cfg, self.base / "state.json")}
        self.payload("two")
        self.fail_update = True
        with self.assertRaises(subprocess.CalledProcessError):
            boot.install()
        for path, content in before.items():
            self.assertEqual(path.read_bytes(), content)
        self.assertTrue((self.base / first).is_dir())

    def test_failed_first_install_can_be_retried(self):
        self.payload("one")
        self.fail_update = True
        with self.assertRaises(subprocess.CalledProcessError):
            boot.install()
        self.assertFalse(self.snippet.exists())
        self.assertEqual(self.cfg.read_text(), "original Ubuntu config\n")
        self.fail_update = False
        boot.install()
        self.assertTrue(self.snippet.is_file())

    def test_upgrade_retains_old_configuration_release(self):
        old = self.payload("old", "ram-usb-v3-inputdiag")
        boot.install()
        current = self.payload("new")
        boot.install()
        state = json.loads((self.base / "state.json").read_text())
        self.assertEqual((state["current"], state["previous"]), (current, old))
        self.assertIn("srvros.inputdiag", (self.base / old / "limine.conf").read_text())
        self.assertNotIn("srvros.inputdiag", (self.base / current / "limine.conf").read_text())
        self.assertNotIn("srvros.log=debug", (self.base / current / "limine.conf").read_text())

    def test_all_configuration_versions_verify(self):
        for version in boot.CONFIG_VERSIONS:
            release = self.payload(version, version)
            boot.verify(self.stage / release)
        debug = boot.limine_config("0" * 16, boot.DIAGNOSTIC_VERSION)
        self.assertIn("srvros.inputprobe=1", debug)

    def test_hash_corruption_rejected_before_install(self):
        release = self.payload("one")
        (self.stage / release / "srvros.elf").write_text("corrupt")
        with self.assertRaises(ValueError):
            boot.install()
        self.assertFalse(self.base.exists())
        self.assertFalse(self.snippet.exists())

    def test_foreign_efi_directory_is_preserved(self):
        self.payload("one")
        self.base.mkdir(parents=True)
        foreign = self.base / "important.txt"
        foreign.write_text("keep me")
        with self.assertRaises(RuntimeError):
            boot.install()
        self.assertEqual(foreign.read_text(), "keep me")
        self.assertFalse(self.snippet.exists())

    def test_foreign_grub_snippet_is_preserved(self):
        self.payload("one")
        self.snippet.write_text("custom config\n")
        with self.assertRaises(RuntimeError):
            boot.install()
        self.assertEqual(self.snippet.read_text(), "custom config\n")
        self.assertFalse(self.base.exists())

    def test_keep_verified_previous_recovery(self):
        first=self.payload('accepted');boot.install(first)
        second=self.payload('trial');boot.install(second)
        third=self.payload('next')
        boot.install(third, keep_previous=True)
        state=json.loads((self.base/'state.json').read_text())
        self.assertEqual((state['current'],state['previous']),(third,first))
        self.assertTrue((self.base/first/'manifest.json').is_file())
        self.assertIn(first,self.snippet.read_text())
        with self.assertRaises(ValueError): boot.install(first, keep_previous=True)
        (self.base/first/'srvros.elf').write_bytes(b'bad')
        with self.assertRaises(ValueError): boot.install(second, keep_previous=True)
        self.assertEqual(json.loads((self.base/'state.json').read_text()),state)

    def test_autotest_profile_roundtrip_and_exact_install(self):
        version = 'ram-usb-v6-autotest-37d8c5d0-0123456789abcdef'
        release = self.payload('auto', version)
        path = self.stage / release / 'manifest.json'
        manifest = json.loads(path.read_text())
        manifest['config_version'] = version
        path.write_text(json.dumps(manifest))
        self.payload('different latest')
        boot.install(release)
        self.assertEqual(json.loads((self.base / 'state.json').read_text())['current'], release)
        cfg = (self.base / release / 'limine.conf').read_text()
        self.assertIn('srvros.autotest-volume=37d8c5d0', cfg)
        self.assertIn('srvros.autotest-run=0123456789abcdef', cfg)
        self.assertIn('srvros.autotest-release='+release, cfg)
        self.assertNotIn('srvros.usb-storage=rw', cfg)

    def test_workspace_profile_roundtrip_and_install(self):
        version = 'ram-usb-v7-workspace-37d8c5d0'
        release = self.payload('workspace', version)
        path = self.stage / release / 'manifest.json'
        manifest = json.loads(path.read_text())
        manifest['config_version'] = version
        path.write_text(json.dumps(manifest))
        boot.install(release)
        cfg = (self.base / release / 'limine.conf').read_text()
        self.assertIn('srvros.storage=ram srvros.workspace-volume=37d8c5d0', cfg)
        self.assertNotIn('srvros.usb-storage=rw', cfg)
        self.assertNotIn('srvros.autotest', cfg)

    def test_workspace_profile_conflicts_refused(self):
        for options in ({'diagnostic':True}, {'autotest_volume':'37d8c5d0'},
                        {'run_id':'0123456789abcdef'}):
            with self.assertRaises(ValueError): boot.stage(workspace_volume='37d8c5d0', **options)
        with self.assertRaises(ValueError): boot.stage(workspace_volume='bad')

    def test_gesture_profile(self):
        version='ram-usb-v12-trackpad-37d8c5d0-0123456789abcdef'
        release=self.payload('gestures',version)
        cfg=boot.limine_config(release,version)
        self.assertIn('srvros.trackpad=gestures',cfg)
        self.assertNotIn('srvros.trackpad=pointer',cfg)
        with self.assertRaises(ValueError): boot.stage(gestures=True)
    def test_tap_typing_profile(self):
        version='ram-usb-v50-trackpad-37d8c5d0-0123456789abcdef'
        release=self.payload('tap-typing',version)
        path=self.stage/release/'manifest.json'
        manifest=json.loads(path.read_text());manifest['config_version']=version
        path.write_text(json.dumps(manifest))
        cfg=boot.limine_config(release,version)
        self.assertIn('srvros.trackpad=gestures',cfg)
        self.assertIn('srvros.trackpad-policy=0123456789abcdef',cfg)
        self.assertNotIn('srvros.desktop-io=',cfg)
        boot.verify(self.stage/release)
        for args in ({}, {'desktop_io':True,'trackpad_run':'0123456789abcdef'}):
            with self.assertRaises(ValueError): boot.stage(tap_typing=True,**args)

    def test_pointer_profile(self):
        version='ram-usb-v11-trackpad-37d8c5d0-0123456789abcdef'
        release=self.payload('pointer',version)
        cfg=boot.limine_config(release,version)
        self.assertIn('srvros.trackpad=pointer',cfg)
        self.assertNotIn('srvros.trackpad=capture',cfg)
        with self.assertRaises(ValueError): boot.stage(pointer=True)

    def test_desktop_io_profile(self):
        for v in (14,15,16):
            version=f'ram-usb-v{v}-trackpad-37d8c5d0-0123456789abcdef'
            release=self.payload(f'desktop-io-{v}',version)
            cfg=boot.limine_config(release,version)
            self.assertIn('srvros.trackpad=gestures',cfg)
            self.assertIn('srvros.desktop-io=0123456789abcdef',cfg)
        with self.assertRaises(ValueError): boot.stage(desktop_io=True)
    def test_trackpad_profile_roundtrip_and_conflicts(self):
        version='ram-usb-v10-trackpad-37d8c5d0-0123456789abcdef'
        release=self.payload('trackpad',version)
        path=self.stage/release/'manifest.json'
        manifest=json.loads(path.read_text()); manifest['config_version']=version
        path.write_text(json.dumps(manifest)); boot.install(release)
        cfg=(self.base/release/'limine.conf').read_text()
        self.assertIn('srvros.trackpad=capture',cfg)
        self.assertIn('srvros.workspace-volume=37d8c5d0',cfg)
        self.assertIn('srvros.trackpad-release='+release,cfg)
        self.assertNotIn('srvros.usb-storage=rw',cfg)
        for args in ({'workspace_volume':'bad'},{'diagnostic':True},
                     {'workspace_volume':'37d8c5d0','autotest_volume':'37d8c5d0'},{}):
            with self.assertRaises(ValueError): boot.stage(trackpad_run='0123456789abcdef',**args)

    def test_unrecognized_profile_rejected(self):
        version = 'ram-usb-v5-autotest-37d8c5d0-0123456789abcdeg'
        release = self.payload('bad', version)
        path = self.stage / release / 'manifest.json'
        manifest = json.loads(path.read_text()); manifest['config_version'] = version
        path.write_text(json.dumps(manifest))
        with self.assertRaises(ValueError): boot.install(release)


class CombinedProfileTests(unittest.TestCase):
    def test_shared_version_numbers_keep_profile_specific_resolution(self):
        for version in (31, 36):
            probe=boot.limine_config("a"*16,f"ram-usb-v{version}-laptop-probe-12345678-auto-return")
            desktop=boot.limine_config("a"*16,f"ram-usb-v{version}-desktop-12345678")
            self.assertNotIn("resolution:",probe)
            self.assertIn("srvros.capture=battery",probe)
            self.assertIn("srvros.capture-failure=reboot",probe)
            self.assertIn("resolution: 2880x1800",desktop)
            self.assertNotIn("srvros.capture=battery",desktop)

    def test_load_and_battery_modes_are_exclusive(self):
        for mode in ("keyboard_capture", "cpu_load_capture"):
            with self.assertRaises(ValueError):
                boot.stage(laptop_probe_volume="12345678",battery_service=True,**{mode:True})


if __name__ == "__main__":
    unittest.main()
