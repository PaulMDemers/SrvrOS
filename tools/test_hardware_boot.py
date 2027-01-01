#!/usr/bin/env python3
"""Check installer rollback/retention without root or the host EFI filesystem."""
import contextlib
import io
import hashlib
import json
from pathlib import Path
import subprocess
import struct
import tarfile
import tempfile
import unittest
import zlib
from unittest.mock import patch

import hardware_boot as boot


class SmokeReleaseTests(unittest.TestCase):
    def test_usb_write_trial_targets(self):
        name=b"SR123ABC.TXT"
        rows=[(11,8192,8192),(22,16384,14336),(33,32768,30720)]
        request=boot.usb_write_request(name,rows)
        self.assertEqual(request,name+struct.pack("<9I",11,8192,8192,22,16384,14336,33,32768,30720))
        for invalid in [rows[:2], [rows[0],rows[1],rows[1]], [rows[1],rows[0],rows[2]]]:
            with self.assertRaises(ValueError):
                boot.usb_write_request(name,invalid)
        with self.assertRaises(ValueError):
            boot.usb_write_request(b"../hello.txt",rows)
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"initramfs.tar"
            with tarfile.open(path,"w",format=tarfile.USTAR_FORMAT):
                pass
            with self.assertRaises(ValueError):
                boot.add_usb_write_trial(path,request[:-1])
            boot.add_usb_write_trial(path,request)
            with tarfile.open(path) as archive:
                self.assertEqual(archive.extractfile("Home-check.txt").read(),boot.AIR72_USB_WRITE_GUIDE % name)
                self.assertEqual(archive.extractfile("cfg/usb-write-trial.bin").read(),request)
            with self.assertRaises(ValueError):
                boot.add_usb_write_trial(path,request)

    def test_partitioned_usb_trial(self):
        ids=[bytes([i])*n for i,n in enumerate((4,16,16,16),1)]
        name=b"SR123ABC.TXT"
        request=boot.usb_four_request(name,264192,ids)
        self.assertEqual(len(request),72)
        for bad in [ids[:3],ids[:3]+[ids[1]],[bytes(4)]+ids[1:]]:
            with self.assertRaises(ValueError):
                boot.usb_four_request(name,264192,bad)
        with self.assertRaises(ValueError):
            boot.usb_four_request(name,264191,ids)
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"initramfs.tar"
            with tarfile.open(path,"w",format=tarfile.USTAR_FORMAT):
                pass
            with self.assertRaises(ValueError):
                boot.add_usb_write_trial(path,request.replace(b"USR4",b"USRX"))
            boot.add_usb_write_trial(path,request)
            with tarfile.open(path) as archive:
                self.assertEqual(archive.extractfile("Home-check.txt").read(),boot.AIR72_USB_FOUR_GUIDE % name)
                self.assertEqual(archive.extractfile("cfg/usb-write-trial.bin").read(),request)

    def test_pro112_board_match(self):
        with tempfile.TemporaryDirectory() as tmp:
            dmi = Path(tmp)
            self.assertFalse(boot.pro112_desktop_host(dmi))
            (dmi/"product_name").write_text("MacBookPro11,2\n")
            (dmi/"board_name").write_text("Mac-3CBD00234E554E41\n")
            self.assertTrue(boot.pro112_desktop_host(dmi))
            (dmi/"product_name").write_text("MacBookPro11,3")
            self.assertFalse(boot.pro112_desktop_host(dmi))
            (dmi/"product_name").write_text("MacBookPro11,2")
            (dmi/"board_name").write_text("unknown")
            self.assertFalse(boot.pro112_desktop_host(dmi))

    def test_release_selection_before_vm_start(self):
        import hardware_boot_smoke as smoke

        with tempfile.TemporaryDirectory() as directory, patch.object(boot, "STAGE", Path(directory)):
            latest = boot.STAGE / "latest"
            explicit = "0123456789abcdef"
            for mode in ([], ["--ehci-probe"]):
                for options, expected in [(["--release", explicit], explicit), ([], "fedcba9876543210")]:
                    with self.subTest(mode=mode, options=options):
                        latest.unlink(missing_ok=True)
                        if not options:
                            latest.write_text(expected + "\n")
                        args = ["smoke", "--output-dir", directory + "/logs", *mode, *options]
                        with patch("sys.argv", args), patch.object(boot, "verify", side_effect=StopIteration) as verify:
                            with self.assertRaises(StopIteration):
                                smoke.main()
                            verify.assert_called_once_with(boot.STAGE / expected, expected)

            args = ["smoke", "--output-dir", directory + "/logs", "--release", "../invalid"]
            with patch("sys.argv", args), patch.object(boot, "verify") as verify, contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit) as error:
                    smoke.main()
                self.assertEqual(error.exception.code, 2)
                verify.assert_not_called()


class InstallTests(unittest.TestCase):
    def test_workspace_preference_bytes(self):
        from hardware_boot_smoke import workspace_preferences_bytes

        base = (b"\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\nwallpaper=0\n"
                b"pointer_speed=5\npointer_acceleration=0\n")
        for version, fields in (
                (2, b""), (3, b"disable_while_typing=0\n"),
                (4, b"tap_to_click=1\ntwo_finger_tap=1\n"),
                (8, b"theme_accent=0\nglass_level=1\ntheme_style=0\ndisplay_scale=1\n"
                    b"display_width=0\ndisplay_height=0\ncursor_icon=0\ncursor_scale=100\n")):
            base += fields
            header = f"srvros-desktop-v{version}".encode()
            self.assertEqual(workspace_preferences_bytes(header, 0), header + base)
            self.assertEqual(workspace_preferences_bytes(header, 1),
                             header + base.replace(b"acceleration=0", b"acceleration=1"))
        with self.assertRaises(ValueError):
            workspace_preferences_bytes(b"srvros-desktop-v99", 0)

    def test_settings_close_with_interleaved_retirement(self):
        from hardware_boot_smoke import settings_closed

        message = "desktools: exited role=settings failure=0\n"
        self.assertTrue(settings_closed(message))
        retired = "deskd: retired pid=8\n"
        exit_line = "deskd: child-exit pid=8 status=0 tick=1006\n"
        for part in ("role=settings", "failure=0"):
            offset = message.index(part) + 1
            split = message[:offset] + retired + message[offset:]
            self.assertFalse(settings_closed(split))
            self.assertTrue(settings_closed(split + exit_line))
            self.assertFalse(settings_closed(split + exit_line.replace("pid=8", "pid=9")))
            self.assertFalse(settings_closed(split + exit_line.replace("status=0", "status=1")))
            self.assertFalse(settings_closed(split.replace("=0", "=1") + exit_line))

    def test_smoke_release_selection(self):
        import hardware_boot_smoke as smoke

        latest, explicit = "a" * 16, "b" * 16
        (self.stage / "latest").write_text(latest + "\n")
        for flags, expected in [([], latest), (["--release", explicit], explicit),
                                (["--ehci-probe"], latest), (["--release", "../bad"], None)]:
            with self.subTest(flags=flags), patch("sys.argv", [
                    "smoke", "--output-dir", str(self.root / "logs"), *flags
            ]), patch.object(boot, "verify", side_effect=RuntimeError("stop before VM")) as verify:
                if expected is None:
                    with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as error:
                        smoke.main()
                    self.assertEqual(error.exception.code, 2)
                    verify.assert_not_called()
                else:
                    with self.assertRaisesRegex(RuntimeError, "stop before VM"):
                        smoke.main()
                    verify.assert_called_once_with(self.stage / expected, expected)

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

    def test_air71_wake_observer_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 1)

    def test_air71_vcs1_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 4)

    def test_air71_vcs1_wpulse_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-wpulse/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-wpulse-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-wpulse/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-wpulse-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 24)

    def test_air71_vcs1_hreset_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-hreset/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-hreset-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-hreset/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hreset-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 23)

    def test_air71_vcs1_hwake_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-hwake/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-hwake-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-hwake/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hwake-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 22)

    def test_air71_vcs1_widget_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-widget/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-widget-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-widget/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-widget-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 21)

    def test_air71_vcs1_vendor_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-vendor/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-vendor-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-vendor/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-vendor-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 20)

    def test_air71_vcs1_transfer_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-transfer/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-transfer-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-transfer/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-transfer-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 19)

    def test_air71_vcs1_d3idle_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-d3idle/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-d3idle-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-d3idle/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3idle-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 18)

    def test_air71_vcs1_d3hot_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-d3hot/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-d3hot-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-d3hot/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3hot-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 17)

    def test_air71_vcs1_preack_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-preack/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-preack-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-preack/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-preack-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 16)

    def test_air71_vcs1_crst_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-crst/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-crst-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-crst/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-crst-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 15)

    def test_air71_vcs1_restart_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-restart/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-restart-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-restart/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-restart-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 14)

    def test_air71_vcs1_routes_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-routes/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-routes-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-routes/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-routes-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 13)

    def test_air71_vcs1_codec_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-codec/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-codec-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-codec/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-codec-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 12)

    def test_air71_vcs1_bcs_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-bcs/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-bcs-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-bcs/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-bcs-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 11)

    def test_air71_vcs1_pch_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-pch/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-pch-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-pch/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-pch-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 10)

    def test_air71_vcs1_c7s_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-c7s/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-c7s-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-c7s/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-c7s-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 9)

    def test_air71_vcs1_depth_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-depth/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-depth-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-depth/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-depth-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 8)

    def test_air71_vcs1_rtc_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-rtc/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-rtc-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-rtc/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-rtc-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 7)

    def test_air71_rc6_idle_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-rc6-idle/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-rc6-idle-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-rc6-idle/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-rc6-idle-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 6)

    def test_air71_vcs1_c3_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-wake-check-vcs1-c3/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="wake-check-vcs1-c3-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-wake-check-vcs1-c3/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-wake-check-vcs1-c3-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 5)

    def test_air71_ring_observer_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-ring-check/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="ring-check-air71", laptop_probe_volume="37d8c5d0")
        stage = self.stage / release
        manifest = boot.verify(stage)
        self.assertTrue(manifest["source_bound"])
        self.assertNotIn("native_scanout_version", manifest)
        self.assertFalse((self.stage / "latest").exists())
        self.assertEqual((stage / "srvros.elf").read_text(), "intel-gt-ring-check/srvros.elf")
        recipe = (stage / "limine.conf").read_text()
        self.assertIn("srvros.intel-ring=gt-bootstrap-ring-check-v1", recipe)
        self.assertIn("srvros.intel-wake=trial", recipe)
        self.assertEqual(manifest["wake_census_version"], 3)

    def test_air71_observer_stage(self):
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "intel-gt-handoff/srvros.elf", "intel-gt-scanout/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(intel_gt_flush="handoff-air71", laptop_probe_volume="37d8c5d0")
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

    def test_air_bcm4360_cli(self):
        stage = ["hardware_boot.py", "stage", "--desktop-volume", "37D8-C5D0"]
        for mode in ("attach", "prepare", "receive", "tx-hold", "probe-once", "associate", "wpa-proof", "home", "desktop", "desktop-guide", "desktop-sleep", "desktop-lid", "desktop-profiles", "desktop-profiles-guide", "check", "power"):
            option = "--air-bcm4360" if mode == "attach" else "--air-bcm4360-" + mode
            with self.subTest(mode=mode), patch("sys.argv", stage + [option]), patch.object(boot, "stage") as run:
                boot.main()
                run.assert_called_once()
                self.assertEqual(run.call_args.kwargs["air_bcm4360"], mode)
        with patch("sys.argv", stage + ["--air72-s3-preflight"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-preflight")
        with patch("sys.argv", stage + ["--air72-s3-lid"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-lid")
        with patch("sys.argv", stage + ["--air72-s3-route"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-route")
        with patch("sys.argv", stage + ["--air72-s3-wake"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-wake")
        with patch("sys.argv", stage + ["--air72-s3-entry"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-entry")
        with patch("sys.argv", stage + ["--air72-s3-return"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-return")
        with patch("sys.argv", stage + ["--air72-s3-controller"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-controller")
        with patch("sys.argv", stage + ["--air72-s3-peers"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-peers")
        with patch("sys.argv", stage + ["--air72-s3-reset"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-reset")
        with patch("sys.argv", stage + ["--air72-s3-connect"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-connect")
        with patch("sys.argv", stage + ["--air72-s3-state"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-state")
        with patch("sys.argv", stage + ["--air72-s3-xhci"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-xhci")
        with patch("sys.argv", stage + ["--air72-s3-arm"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-arm")
        with patch("sys.argv", stage + ["--air72-s3-events"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-events")
        with patch("sys.argv", stage + ["--air72-s3-rehearse"]), patch.object(boot, "stage") as run:
            boot.main()
            self.assertEqual(run.call_args.kwargs["air_bcm4360"], "s3-rehearse")
        with patch("sys.argv", stage + ["--air72-s3-rehearse", "--air72-s3-preflight"]), \
                contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            boot.main()
        for args in (stage[:2], stage + ["--air-bcm4360-wpa-proof"], stage + ["--diagnostic"]):
            with patch("sys.argv", args + ["--air-bcm4360-home"]), patch.object(boot, "stage") as run, \
                    contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as error:
                boot.main()
            self.assertEqual(error.exception.code, 2)
            run.assert_not_called()

    def test_air61_bcm4360_attach(self):
        self.air61_host.return_value = True
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-early/AIRBOOT.EFI",
                     "air72-bcm4360/srvros.elf"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        (self.root / "build/air61-home").mkdir()
        with tarfile.open(self.root / "build/air61-home/initramfs.tar", "w", format=tarfile.USTAR_FORMAT):
            pass
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""] * 15):
            for mode in set(boot.AIR_BCM4360_MODES) - {"attach", "prepare", "receive", "tx-hold", "probe-once", "associate", "wpa-proof", "check", "home", "desktop"}:
                with self.assertRaisesRegex(ValueError, "attach/prepare"):
                    boot.stage(desktop_volume="37d8c5d0", air_bcm4360=mode)
            trial = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="attach")
            radio = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="prepare")
            rx = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="receive")
            held = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="tx-hold")
            probe = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="probe-once")
            assoc = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="associate")
            wpa = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="wpa-proof")
            check = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="check")
            home = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="home")
            kernel = self.root / "build/air61-wifi/srvros.elf"
            kernel.parent.mkdir()
            kernel.write_text("private combined kernel")
            combined = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop")
            saved = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop-profiles")
            offline = self.root / "build/air61-services/srvros.elf"
            offline.parent.mkdir()
            offline.write_text("offline kernel")
            fallback = self.stage / boot.stage(desktop_volume="37d8c5d0")
            self.assertEqual((fallback / "srvros.elf").read_bytes(), offline.read_bytes())
            (kernel.parent / "home.enabled").touch()
            self.assertEqual(boot.stage(desktop_volume="37d8c5d0"), saved.name)
            self.assertEqual(boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop"), combined.name)
            guided = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop-profiles-guide")
            with tarfile.open(guided / "initramfs.tar") as image:
                self.assertEqual(image.extractfile("Home-check.txt").read(), boot.AIR61_HOME_GUIDE)
            self.assertNotEqual(guided, saved)
            with patch.object(boot, "air61_desktop_host", return_value=False):
                with self.assertRaisesRegex(ValueError, "MacBookAir6,1"):
                    boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop-profiles")
        self.assertEqual(boot.verify(saved)["config_version"], "ram-usb-v7-air61-home-37d8c5d0")
        self.assertEqual((saved / "srvros.elf").read_bytes(), kernel.read_bytes())
        self.assertEqual((saved / "limine.conf").read_text(),
                         boot.limine_config(saved.name, "ram-usb-v6-air61-home-37d8c5d0").replace(
                             "srvros.air61-wifi=home", "srvros.air61-wifi=profiles"))
        self.assertEqual(boot.verify(combined)["config_version"], "ram-usb-v6-air61-home-37d8c5d0")
        self.assertEqual((combined / "srvros.elf").read_text(), kernel.read_text())
        cfg = (combined / "limine.conf").read_text()
        self.assertIn("srvros.air61-wifi=home", cfg)
        self.assertEqual(cfg.replace(" srvros.air61-wifi=home", ""),
                         boot.limine_config(combined.name, "ram-usb-v5-air61-home-37d8c5d0"))
        self.assertEqual(boot.verify(home)["config_version"], boot.AIR61_BCM4360_HOME+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=home", (home / "limine.conf").read_text())
        self.assertEqual(boot.verify(check)["config_version"], boot.AIR61_BCM4360_CHECK+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=check", (check / "limine.conf").read_text())
        self.assertEqual(boot.verify(wpa)["config_version"], boot.AIR61_BCM4360_WPA+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=wpa-proof", (wpa / "limine.conf").read_text())
        self.assertEqual(boot.verify(assoc)["config_version"], boot.AIR61_BCM4360_ASSOC+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=associate", (assoc / "limine.conf").read_text())
        self.assertEqual(boot.verify(probe)["config_version"], boot.AIR61_BCM4360_PROBE+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=probe-once", (probe / "limine.conf").read_text())
        self.assertEqual(boot.verify(held)["config_version"], boot.AIR61_BCM4360_HOLD+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=tx-hold", (held / "limine.conf").read_text())
        self.assertEqual(boot.verify(rx)["config_version"], boot.AIR61_BCM4360_RECEIVE+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=receive", (rx / "limine.conf").read_text())
        self.assertEqual(boot.verify(radio)["config_version"], boot.AIR61_BCM4360_PREPARE+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=prepare", (radio / "limine.conf").read_text())
        self.assertEqual(boot.verify(trial)["config_version"], boot.AIR61_BCM4360+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=attach", (trial / "limine.conf").read_text())
        self.assertEqual((trial / "srvros.elf").read_text(), "air72-bcm4360/srvros.elf")

    def test_air71_attach(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-attach/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="attach")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_ATTACH+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=attach", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-attach/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_ATTACH.replace("attach",bad)+"v22-desktop-6ada85bb")

    def test_air71_prepare(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-prepare/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="prepare")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_PREPARE+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=prepare", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-prepare/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_PREPARE.replace("prepare",bad)+"v22-desktop-6ada85bb")

    def test_air71_receive(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-receive/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="receive")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_RECEIVE+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=receive", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-receive/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_RECEIVE.replace("receive",bad)+"v22-desktop-6ada85bb")

    def test_air71_sustain(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-sustain/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="sustain")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_SUSTAIN+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=sustain", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-sustain/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_SUSTAIN.replace("sustain",bad)+"v22-desktop-6ada85bb")

        for host in (None, boot.AIR_HOME):
            self.air_host.return_value = host
            with self.assertRaisesRegex(ValueError, "MacBookAir7,1"):
                boot.stage(desktop_volume="6ada85bb", air_bcm4360="sustain")

    def test_air71_discover(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-discover/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="discover")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_DISCOVER+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=discover", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-discover/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_DISCOVER.replace("discover",bad)+"v22-desktop-6ada85bb")

        for host in (None, boot.AIR_HOME):
            self.air_host.return_value = host
            with self.assertRaisesRegex(ValueError, "MacBookAir7,1"):
                boot.stage(desktop_volume="6ada85bb", air_bcm4360="discover")

    def test_air71_hold(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-tx-hold/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="tx-hold")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_HOLD+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=tx-hold", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-tx-hold/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_HOLD.replace("tx-hold",bad)+"v22-desktop-6ada85bb")

    def test_air71_probe(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-probe-once/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="probe-once")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_PROBE+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=probe-once", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-probe-once/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_PROBE.replace("probe-once",bad)+"v22-desktop-6ada85bb")

    def test_air71_associate(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-associate/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="associate")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_ASSOC+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=associate", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-associate/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_ASSOC.replace("associate",bad)+"v22-desktop-6ada85bb")

    def test_air71_wpa(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-wpa-proof/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="wpa-proof")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_WPA+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=wpa-proof", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-wpa-proof/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_WPA.replace("wpa-proof",bad)+"v22-desktop-6ada85bb")

    def test_air71_saved(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-saved/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="saved")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_SAVED+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=saved srvros.battery=on", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-saved/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        self.assertIn("srvros.smc=air71-range", (stage/"limine.conf").read_text())
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_SAVED.replace("saved",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_SAVED+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="saved")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="saved")

    def test_air71_savedcheck(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-savedcheck/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="savedcheck")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_SAVEDCHECK+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=savedcheck srvros.battery=on", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-savedcheck/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        self.assertIn("srvros.smc=air71-range", (stage/"limine.conf").read_text())
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_SAVEDCHECK.replace("savedcheck",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_SAVEDCHECK+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="savedcheck")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="savedcheck")

    def test_air71_daily(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-daily/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="daily")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_DAILY+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=daily srvros.battery=on", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-daily/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        self.assertIn("srvros.smc=air71-range", (stage/"limine.conf").read_text())
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_DAILY.replace("daily",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_DAILY+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="daily")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="daily")

    def test_air71_connected(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-connected/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="connected")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_CONNECTED+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=connected srvros.battery=on", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-connected/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        self.assertIn("srvros.smc=air71-range", (stage/"limine.conf").read_text())
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_CONNECTED.replace("connected",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_CONNECTED+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="connected")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="connected")

    def test_air71_reconnect(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-reconnect/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="reconnect")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_RECONNECT+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=reconnect", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-reconnect/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        self.assertIn("srvros.smc=air71-range", (stage/"limine.conf").read_text())
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_RECONNECT.replace("reconnect",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_RECONNECT+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="reconnect")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="reconnect")

    def test_air71_wifi(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-wifi/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="wifi")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_WIFI+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=wifi", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-wifi/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        self.assertIn("srvros.smc=air71-range", (stage/"limine.conf").read_text())
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_WIFI.replace("wifi",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_WIFI+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="wifi")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="wifi")

    def test_air71_gateway(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-gateway/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="gateway")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_GATEWAY+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=gateway", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-gateway/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_GATEWAY.replace("gateway",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_GATEWAY+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="gateway")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="gateway")

    def test_air71_endurance(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-endurance/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="endurance")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_ENDURANCE+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=endurance", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-endurance/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_ENDURANCE.replace("endurance",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_ENDURANCE+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="endurance")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="endurance")

    def test_air71_worker(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-worker/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="worker")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_WORKER+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=worker", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-worker/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_WORKER.replace("worker",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_WORKER+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="worker")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="worker")

    def test_air71_http(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-http/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="http")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_HTTP+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=http", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-http/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_HTTP.replace("http",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_HTTP+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="http")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="http")

    def test_air71_dhcp(self):
        self.air_host.return_value = boot.AIR71_HOME
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-air71/AIRBOOT.EFI",
                     "air71-dhcp/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            stage = self.stage / boot.stage(desktop_volume="6ada85bb", air_bcm4360="dhcp")
        self.assertEqual(boot.verify(stage)["config_version"], boot.AIR71_DHCP+"v22-desktop-6ada85bb")
        self.assertIn("srvros.bcm4360=dhcp", (stage/"limine.conf").read_text())
        self.assertEqual((stage/"srvros.elf").read_text(), "air71-dhcp/srvros.elf")
        self.assertEqual((stage/boot.AIR_HANDOFF).read_text(), "intel-gt-air71/AIRBOOT.EFI")
        for bad in ("tx", "probe", "assoc", "check", "wpa", "desktop", "home"):
            with self.assertRaises(ValueError):
                boot.limine_config(stage.name, boot.AIR71_DHCP.replace("dhcp",bad)+"v22-desktop-6ada85bb")

        with self.assertRaises(ValueError):
            boot.limine_config(stage.name, boot.AIR71_DHCP+"v22-desktop-37d8c5d0")
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="37d8c5d0", air_bcm4360="dhcp")
        self.air_host.return_value = boot.AIR_HOME
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume="6ada85bb", air_bcm4360="dhcp")

    def test_air_bcm4360(self):
        opts = dict(desktop_volume="37d8c5d0", air_bcm4360=True)
        for other in (dict(air_edimax_package=self.root), dict(air_edimax_auto=True),
                      dict(repeat=2), dict(desktop_scale=2), dict(workspace_volume="37d8c5d0")):
            with self.assertRaisesRegex(ValueError, "BCM4360"):
                boot.stage(**opts, **other)
        with self.assertRaisesRegex(ValueError, "BCM4360"):
            boot.limine_config("a"*16, boot.AIR_BCM4360 + "v55-desktop-37d8c5d0")
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-early/AIRBOOT.EFI",
                     "air72-bcm4360/srvros.elf", "air72-park/srvros.elf", "air72-idle/srvros.elf",
                     "air72-rc6/srvros.elf", "air72-desktop/srvros.elf"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with tarfile.open(self.root / "build/initramfs.tar", "w", format=tarfile.USTAR_FORMAT):
            pass
        def git_output(command, *, cwd, text=False):
            self.assertEqual(cwd, self.root)
            return {("git", "rev-parse", "HEAD"): "a"*40,
                    ("git", "status", "--porcelain"): b""}[tuple(command)]

        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=git_output):
            with self.assertRaisesRegex(ValueError, "MacBookAir7,2"):
                boot.stage(**opts)
            self.air_host.return_value = boot.AIR71_HOME
            for mode in set(boot.AIR_BCM4360_MODES) - {"attach", "prepare", "receive"}:
                with self.assertRaises(ValueError):
                    boot.stage(desktop_volume="37d8c5d0", air_bcm4360=mode)
            self.air_host.return_value = boot.AIR_HOME
            trial = self.stage / boot.stage(**opts)
            interactive = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="home")
            proof = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="wpa-proof")
            assoc = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="associate")
            probe = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="probe-once")
            held = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="tx-hold")
            receive = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="receive")
            prepare = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="prepare")
            home = self.stage / boot.stage(desktop_volume="37d8c5d0")
            (self.root / "build/air72-bcm4360/home.enabled").touch()
            ordinary = self.stage / boot.stage(desktop_volume="37d8c5d0")
            guided = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop-guide")
            data = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop-ssd-rw")
            self.assertEqual(boot.verify(data)["config_version"], boot.verify(ordinary)["config_version"])
            with tarfile.open(data/"initramfs.tar") as image:
                self.assertEqual(image.extractfile("Home-ssd-rw").read(), b"Ubuntu ext4 rw\n")
            with tarfile.open(ordinary/"initramfs.tar") as image:
                self.assertNotIn("Home-ssd-rw", image.getnames())
                self.assertNotIn("Home-ssd-files", image.getnames())
            files = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop-ssd-files")
            self.assertEqual(boot.verify(files)["config_version"], boot.verify(ordinary)["config_version"])
            with tarfile.open(files/"initramfs.tar") as image:
                self.assertEqual(image.extractfile("Home-ssd-rw").read(), b"Ubuntu ext4 rw\n")
                self.assertRegex(image.extractfile("Home-ssd-files").read(), rb"^[0-9a-f]{16}$")
            usb = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop-usb-guide")
            self.assertEqual(boot.verify(usb)["config_version"],boot.verify(ordinary)["config_version"])
            self.assertEqual((usb/"srvros.elf").read_bytes(), (ordinary/"srvros.elf").read_bytes())
            with tarfile.open(usb/"initramfs.tar") as image:
                self.assertEqual(image.extractfile("Home-check.txt").read(), boot.AIR72_USB_GUIDE)
                self.assertEqual(image.getmember("Home-check.txt").mode, 0o444)
            self.assertEqual(boot.verify(guided)["config_version"],boot.verify(ordinary)["config_version"])
            self.assertEqual((guided/"srvros.elf").read_bytes(), (ordinary/"srvros.elf").read_bytes())
            with tarfile.open(guided/"initramfs.tar") as image:
                self.assertEqual(image.extractfile("Home-check.txt").read(), boot.AIR72_HOME_GUIDE)
            with self.assertRaisesRegex(ValueError, "already present"):
                boot.add_air72_home_guide(guided/"initramfs.tar")
            sleep = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop-sleep")
            self.assertEqual(boot.verify(sleep)["config_version"], boot.verify(ordinary)["config_version"])
            self.assertEqual((sleep/"srvros.elf").read_bytes(), (ordinary/"srvros.elf").read_bytes())
            with tarfile.open(sleep/"initramfs.tar") as image:
                self.assertEqual(image.extractfile("Sleep-check.txt").read(), boot.AIR72_SLEEP_GUIDE)
                self.assertNotIn("Home-check.txt",image.getnames())
            with self.assertRaises(ValueError):
                boot.add_air72_home_guide(sleep/"initramfs.tar")
            lid = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="desktop-lid")
            self.assertNotEqual(lid, sleep)
            self.assertEqual(boot.verify(lid)["config_version"], boot.verify(ordinary)["config_version"])
            self.assertEqual((lid/"srvros.elf").read_bytes(), (ordinary/"srvros.elf").read_bytes())
            self.assertIsNone(boot.air72_preflight_mode(lid/"initramfs.tar"))
            with tarfile.open(lid/"initramfs.tar") as image:
                self.assertEqual(image.extractfile("Sleep-check.txt").read(), boot.AIR72_LID_GUIDE)
                self.assertEqual(image.getmember("Sleep-check.txt").mode, 0o444)
                self.assertNotIn("Home-check.txt", image.getnames())
                self.assertNotIn("Home-ssd-rw", image.getnames())
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(lid/"initramfs.tar", "s3-entry")
            survey = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-preflight")
            self.assertEqual(boot.verify(survey)["config_version"], boot.verify(ordinary)["config_version"])
            rehearsal = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-rehearse")
            events = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-events")
            arm = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-arm")
            usb = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-xhci")
            self.assertEqual(boot.air72_preflight_mode(usb/"initramfs.tar"), "s3-xhci")
            state = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-state")
            self.assertEqual(boot.air72_preflight_mode(state/"initramfs.tar"), "s3-state")
            connect = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-connect")
            self.assertEqual(boot.air72_preflight_mode(connect/"initramfs.tar"), "s3-connect")
            reset = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-reset")
            self.assertEqual(boot.air72_preflight_mode(reset/"initramfs.tar"), "s3-reset")
            lid = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-lid")
            self.assertEqual(boot.air72_preflight_mode(lid/"initramfs.tar"), "s3-lid")
            route = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-route")
            self.assertEqual(boot.air72_preflight_mode(route/"initramfs.tar"), "s3-route")
            wake = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-wake")
            self.assertEqual(boot.air72_preflight_mode(wake/"initramfs.tar"), "s3-wake")
            peers = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-peers")
            self.assertEqual(boot.air72_preflight_mode(peers/"initramfs.tar"), "s3-peers")
            controller = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-controller")
            self.assertEqual(boot.air72_preflight_mode(controller/"initramfs.tar"), "s3-controller")
            dispatch = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-return")
            self.assertEqual(boot.air72_preflight_mode(dispatch/"initramfs.tar"), "s3-return")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(dispatch/"initramfs.tar", "s3-controller")
            entry = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="s3-entry")
            self.assertEqual(boot.air72_preflight_mode(entry/"initramfs.tar"), "s3-entry")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(entry/"initramfs.tar", "s3-return")
            self.assertEqual(len({entry, dispatch, controller, peers, wake, route, lid, reset, connect, state, usb, arm, events, rehearsal, survey, ordinary}), 16)
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(controller/"initramfs.tar", "s3-peers")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(peers/"initramfs.tar", "s3-wake")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(wake/"initramfs.tar", "s3-route")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(route/"initramfs.tar", "s3-lid")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(lid/"initramfs.tar", "s3-reset")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(reset/"initramfs.tar", "s3-connect")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(connect/"initramfs.tar", "s3-state")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(state/"initramfs.tar", "s3-connect")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(state/"initramfs.tar", "s3-xhci")
            self.assertEqual(boot.verify(arm)["config_version"], boot.verify(ordinary)["config_version"])
            self.assertEqual(boot.air72_preflight_mode(arm/"initramfs.tar"), "s3-arm")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(arm/"initramfs.tar", "s3-events")
            self.assertEqual(boot.verify(events)["config_version"], boot.verify(ordinary)["config_version"])
            self.assertEqual(boot.air72_preflight_mode(events/"initramfs.tar"), "s3-events")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(events/"initramfs.tar", "s3-rehearse")
            with self.assertRaises(ValueError):
                boot.add_air72_home_guide(events/"initramfs.tar")
            self.assertEqual(boot.verify(rehearsal)["config_version"], boot.verify(ordinary)["config_version"])
            self.assertEqual(boot.air72_preflight_mode(rehearsal/"initramfs.tar"), "s3-rehearse")
            self.assertEqual(boot.air72_preflight_mode(survey/"initramfs.tar"), "s3-preflight")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(rehearsal/"initramfs.tar")
            with self.assertRaises(ValueError):
                boot.add_air72_home_guide(rehearsal/"initramfs.tar", sleep=True)
            self.assertTrue(boot.has_air72_preflight(survey/"initramfs.tar"))
            self.assertFalse(boot.has_air72_preflight(ordinary/"initramfs.tar"))
            with self.assertRaises(ValueError):
                boot.add_air72_home_guide(survey/"initramfs.tar")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(guided/"initramfs.tar")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(files/"initramfs.tar", "s3-entry")
            with self.assertRaises(ValueError):
                boot.add_home_guide(survey/"initramfs.tar", b"Ubuntu ext4 rw\n", "Home-ssd-rw")
            with self.assertRaises(ValueError):
                boot.add_air72_preflight(survey/"initramfs.tar")
            with tarfile.open(ordinary/"initramfs.tar") as image:
                self.assertNotIn("Home-check.txt", image.getnames())
                self.assertNotIn("Sleep-check.txt", image.getnames())
            auto = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="check")
            discharge = self.stage / boot.stage(desktop_volume="0ef50236", air_bcm4360="discharge")
            power = self.stage / boot.stage(desktop_volume="37d8c5d0", air_bcm4360="power")
            park = self.stage / boot.stage(desktop_volume="0ef50236", air_bcm4360="park")
            idle = self.stage / boot.stage(desktop_volume="0ef50236", air_bcm4360="idle")
            rc6 = self.stage / boot.stage(desktop_volume="0ef50236", air_bcm4360="rc6")
        self.assertEqual(boot.verify(rc6)["config_version"], boot.AIR_BCM4360_RC6+"v22-desktop-0ef50236")
        self.assertEqual((rc6 / "srvros.elf").read_text(), "air72-rc6/srvros.elf")
        self.assertIn("srvros.bcm4360=rc6", (rc6 / "limine.conf").read_text())
        with self.assertRaisesRegex(ValueError, "reference Air7,2"):
            boot.limine_config("a"*16, boot.AIR_BCM4360_RC6+"v22-desktop-37d8c5d0")
        self.assertEqual(boot.verify(idle)["config_version"], boot.AIR_BCM4360_IDLE+"v22-desktop-0ef50236")
        self.assertEqual((idle / "srvros.elf").read_text(), "air72-idle/srvros.elf")
        self.assertIn("srvros.bcm4360=idle", (idle / "limine.conf").read_text())
        with self.assertRaisesRegex(ValueError, "reference Air7,2"):
            boot.limine_config("a"*16, boot.AIR_BCM4360_IDLE+"v22-desktop-37d8c5d0")
        self.assertEqual(boot.verify(park)["config_version"], boot.AIR_BCM4360_PARK+"v22-desktop-0ef50236")
        self.assertEqual((park / "srvros.elf").read_text(), "air72-park/srvros.elf")
        self.assertIn("srvros.bcm4360=park", (park / "limine.conf").read_text())
        with self.assertRaisesRegex(ValueError, "reference Air7,2"):
            boot.limine_config("a"*16, boot.AIR_BCM4360_PARK+"v22-desktop-37d8c5d0")
        self.assertNotEqual(power, ordinary)
        self.assertEqual(boot.verify(power)["config_version"], boot.AIR_BCM4360_POWER+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=power", (power / "limine.conf").read_text())
        self.assertEqual(boot.verify(discharge)["config_version"], boot.AIR_BCM4360_DISCHARGE+"v22-desktop-0ef50236")
        self.assertEqual((discharge / "srvros.elf").read_text(), "air72-bcm4360/srvros.elf")
        self.assertIn("srvros.bcm4360=discharge", (discharge / "limine.conf").read_text())
        self.assertNotIn("srvros.bcm4360=discharge", (ordinary / "limine.conf").read_text())
        with self.assertRaisesRegex(ValueError, "reference Air7,2"):
            boot.limine_config("a"*16, boot.AIR_BCM4360_DISCHARGE+"v22-desktop-37d8c5d0")
        self.assertNotIn("srvros.bcm4360=power", (ordinary / "limine.conf").read_text())
        self.assertIn("srvros.bcm4360=desktop", (ordinary / "limine.conf").read_text())
        self.assertIn("srvros.bcm4360=check", (auto / "limine.conf").read_text())
        self.assertEqual((ordinary / "srvros.elf").read_text(), "air72-bcm4360/srvros.elf")
        self.assertEqual(boot.verify(interactive)["config_version"], boot.AIR_BCM4360_HOME+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=home", (interactive / "limine.conf").read_text())
        self.assertEqual((interactive / "srvros.elf").read_text(), "air72-bcm4360/srvros.elf")
        self.assertEqual(boot.verify(proof)["config_version"], boot.AIR_BCM4360_PROOF+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=wpa-proof", (proof / "limine.conf").read_text())
        self.assertEqual(boot.verify(assoc)["config_version"], boot.AIR_BCM4360_ASSOC+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=associate", (assoc / "limine.conf").read_text())
        self.assertEqual(boot.verify(probe)["config_version"], boot.AIR_BCM4360_PROBE+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=probe-once", (probe / "limine.conf").read_text())
        self.assertEqual(boot.verify(held)["config_version"], boot.AIR_BCM4360_HOLD+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=tx-hold", (held / "limine.conf").read_text())
        self.assertEqual(boot.verify(receive)["config_version"], boot.AIR_BCM4360_RECEIVE+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=receive", (receive / "limine.conf").read_text())
        self.assertEqual(boot.verify(prepare)["config_version"], boot.AIR_BCM4360_PREPARE+"v22-desktop-37d8c5d0")
        self.assertIn("srvros.bcm4360=prepare", (prepare / "limine.conf").read_text())
        self.assertEqual(boot.verify(trial)["config_version"], boot.AIR_BCM4360+"v22-desktop-37d8c5d0")
        self.assertEqual((trial / "srvros.elf").read_text(), "air72-bcm4360/srvros.elf")
        self.assertEqual((home / "srvros.elf").read_text(), "air72-desktop/srvros.elf")
        self.assertNotIn("srvros.bcm4360=", (home / "limine.conf").read_text())
        recipe = (trial / "limine.conf").read_text()
        self.assertEqual(recipe.count("srvros.bcm4360=attach"), 1)
        self.assertNotIn("srvros.usb-network=", recipe)

    def test_edimax_home(self):
        import wifi_firmware_package as package
        import wifi_wpa5_credentials as private
        opts = dict(desktop_volume="37d8c5d0", air_edimax_package=self.root)
        with self.assertRaisesRegex(ValueError, "Edimax"):
            boot.stage(desktop_volume="37d8c5d0", air_edimax_auto=True)
        for other in (dict(wifi_wpa5_pmk="key"), dict(wifi_firmware_package="pkg"),
                      dict(desktop_basic=True), dict(diagnostic=True)):
            with self.assertRaisesRegex(ValueError, "Edimax"):
                boot.stage(**opts, **other)
            with self.assertRaisesRegex(ValueError, "Edimax"):
                boot.stage(**opts, air_edimax_auto=True, **other)
        with self.assertRaisesRegex(ValueError, "Edimax"):
            boot.limine_config("a"*16, boot.AIR_EDIMAX+"v55-desktop-37d8c5d0")
        for name in ("limine-binary/BOOTX64.EFI", "intel-gt-early/AIRBOOT.EFI", "air72-desktop/srvros.elf"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        (self.root / "mt7610e.bin").write_bytes(b"image")
        (self.root / "LICENCE.mediatek").write_bytes(b"license")
        archive = self.root / "build/initramfs.tar"
        with tarfile.open(archive, "w", format=tarfile.USTAR_FORMAT):
            pass
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "run"), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]*6), patch.object(
                package, "inspect", return_value={}), patch.object(
                package, "LICENSE_SHA256", hashlib.sha256(b"license").hexdigest()):
            self.air_host.return_value = False
            with self.assertRaisesRegex(ValueError, "MacBookAir7,2"):
                boot.stage(**opts)
            self.air_host.return_value = boot.AIR_HOME
            staged = self.stage / boot.stage(**opts)
            manifest = boot.verify(staged)
            self.assertEqual(manifest["config_version"], boot.AIR_EDIMAX+"v22-desktop-37d8c5d0")
            self.assertIn("srvros.usb-network=edimax5", (staged / "limine.conf").read_text())
            package.verify_initramfs(staged / "initramfs.tar")
            private.verify_initramfs(staged / "initramfs.tar", False)
            auto = self.stage / boot.stage(**opts, air_edimax_auto=True)
            self.assertNotEqual(staged, auto)
            self.assertEqual(boot.verify(auto)["config_version"], boot.AIR_EDIMAX_AUTO+"v22-desktop-37d8c5d0")
            self.assertIn("srvros.usb-network=edimax5-auto", (auto / "limine.conf").read_text())
            with self.assertRaisesRegex(ValueError, "Choose one"):
                boot.stage(**opts, air_edimax_replug=True, air_edimax_auto=True)
            replug = self.stage / boot.stage(**opts, air_edimax_replug=True)
            self.assertNotIn(replug, (staged, auto))
            self.assertEqual(boot.verify(replug)["config_version"], boot.AIR_EDIMAX_REPLUG+"v22-desktop-37d8c5d0")
            self.assertIn("srvros.usb-network=edimax5-replug", (replug / "limine.conf").read_text())
            private.verify_initramfs(replug / "initramfs.tar", False)
            with self.assertRaisesRegex(ValueError, "Choose one"):
                boot.stage(**opts, air_edimax_replug=True, air_edimax_surprise=True)
            live = self.stage / boot.stage(**opts, air_edimax_surprise=True)
            self.assertNotIn(live, (staged, auto, replug))
            self.assertEqual(boot.verify(live)["config_version"], boot.AIR_EDIMAX_SURPRISE+"v22-desktop-37d8c5d0")
            self.assertIn("srvros.usb-network=edimax5-surprise", (live / "limine.conf").read_text())
            private.verify_initramfs(live / "initramfs.tar", False)
            private.verify_initramfs(auto / "initramfs.tar", False)
            with tarfile.open(archive, "a") as tar:
                tar.addfile(tarfile.TarInfo(private.NAME))
            with self.assertRaisesRegex(ValueError, "private PMK forbidden"):
                boot.stage(**opts)

    def test_pro112_info_requires_explicit_unified_trial(self):
        for name in ("limine-binary/BOOTX64.EFI", "pro112-battery-info/srvros.elf", "pro112-battery-values/srvros.elf",
                     "pro112-battery-desktop/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.object(boot, "ROOT", self.root), patch.dict(
                boot.os.environ, {"SRVROS_PRO112_BATTERY_INFO": "1"}), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]*3):
            with self.assertRaisesRegex(ValueError, "Unified Retina"):
                boot.stage(desktop_volume="37d8c5d0")
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_UNIFIED": "1"}):
                release = boot.stage(desktop_volume="37d8c5d0", desktop_retina=True)
            self.assertEqual((self.stage / release / "srvros.elf").read_text(), "pro112-battery-info/srvros.elf")

            with patch.dict(boot.os.environ, {"SRVROS_PRO112_BATTERY_VALUES": "1"}):
                with self.assertRaisesRegex(ValueError, "one battery"):
                    boot.stage(desktop_volume="37d8c5d0", desktop_retina=True)
                del boot.os.environ["SRVROS_PRO112_BATTERY_INFO"]
                with self.assertRaisesRegex(ValueError, "Unified Retina"):
                    boot.stage(desktop_volume="37d8c5d0")
                boot.os.environ["SRVROS_PRO112_UNIFIED"] = "1"
                values = boot.stage(desktop_volume="37d8c5d0", desktop_retina=True)
                self.assertNotEqual(values, release)
                self.assertEqual((self.stage / values / "srvros.elf").read_text(), "pro112-battery-values/srvros.elf")

                boot.os.environ["SRVROS_PRO112_BATTERY_DESKTOP"] = "1"
                with self.assertRaisesRegex(ValueError, "one battery"):
                    boot.stage(desktop_volume="37d8c5d0", desktop_retina=True)
                del boot.os.environ["SRVROS_PRO112_BATTERY_VALUES"]
                desktop = boot.stage(desktop_volume="37d8c5d0", desktop_retina=True)
                self.assertNotIn(desktop, (values, release))
                self.assertEqual((self.stage / desktop / "srvros.elf").read_text(), "pro112-battery-desktop/srvros.elf")

    def test_ordinary_pro112_home(self):
        for name in ("limine-binary/BOOTX64.EFI", "pro112-interactive/srvros.elf",
                     "pro112-battery-desktop/srvros.elf",
                     "kernel/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        volume = "37d8c5d0"
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]*7):
            other = boot.stage(desktop_volume=volume)
            self.pro112_host.return_value = True
            ordinary = boot.stage(desktop_volume=volume)
            basic = boot.stage(desktop_volume=volume, desktop_basic=True)
            retina = boot.stage(desktop_volume=volume, desktop_retina=True)
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_UNIFIED": "1"}):
                explicit = boot.stage(desktop_volume=volume, desktop_retina=True)
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_HOME": "1"}):
                home = boot.stage(desktop_volume=volume, desktop_retina=True)
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_INTERACTIVE": "1"}):
                interactive = boot.stage(desktop_volume=volume, desktop_retina=True)
        for release in (home, interactive):
            self.assertEqual((self.stage / release / "srvros.elf").read_text(), "pro112-interactive/srvros.elf")
        self.assertEqual(ordinary, explicit)
        self.assertEqual(len({ordinary, basic, retina, other}), 4)
        for release in (ordinary, basic, retina, other):
            folder = self.stage / release
            boot.verify(folder)
            self.assertEqual("srvros.pro112-interactive=full" in (folder/"limine.conf").read_text(),
                             release == ordinary)
            self.assertEqual((folder/"srvros.elf").read_text(),
                             "pro112-battery-desktop/srvros.elf" if release == ordinary else "kernel/srvros.elf")

    def test_pro112_saved_wifi_default(self):
        for name in ("limine-binary/BOOTX64.EFI", "initramfs.tar", "kernel/srvros.elf",
                     "pro112-wifi/srvros.elf", "pro112-battery-desktop/srvros.elf"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        volume = "37d8c5d0"
        self.pro112_wifi.return_value = True
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]*6):
            foreign = boot.stage(desktop_volume=volume)
            self.pro112_host.return_value = True
            ordinary = boot.stage(desktop_volume=volume)
            basic = boot.stage(desktop_volume=volume, desktop_basic=True)
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_UNIFIED": "1"}):
                unified = boot.stage(desktop_volume=volume, desktop_retina=True)
                with patch.dict(boot.os.environ, {"SRVROS_PRO112_WIFI": "1"}):
                    explicit = boot.stage(desktop_volume=volume, desktop_retina=True)
                with patch.dict(boot.os.environ, {"SRVROS_PRO112_BATTERY_DESKTOP": "1"}):
                    offline = boot.stage(desktop_volume=volume, desktop_retina=True)
            # A clean tree must request the Wi-Fi build, even with an old offline ELF.
            (self.root / "build/pro112-wifi/srvros.elf").unlink()
            with self.assertRaises(FileNotFoundError):
                boot.stage(desktop_volume=volume)
        self.assertEqual(ordinary, unified)
        self.assertEqual(ordinary, explicit)
        private = self.stage / ordinary / "srvros.elf"
        self.assertEqual(private.read_text(), "pro112-wifi/srvros.elf")
        self.assertEqual(private.stat().st_mode & 0o077, 0)
        for other in (basic, foreign):
            self.assertEqual((self.stage / other / "srvros.elf").read_text(), "kernel/srvros.elf")
        self.assertEqual((self.stage / offline / "srvros.elf").read_text(), "pro112-battery-desktop/srvros.elf")

    def test_ordinary_air61_home(self):
        for name in ("limine-binary/BOOTX64.EFI", "air61-services/srvros.elf",
                     "air61-home/initramfs.tar", "kernel/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        for host, basic in ((True, False), (True, True), (False, False)):
            self.air61_host.return_value = host
            with patch.object(boot, "ROOT", self.root), patch.object(
                    boot.subprocess, "check_output", side_effect=["a"*40, ""]):
                release = boot.stage(desktop_volume="37d8c5d0", desktop_basic=basic)
            stage = self.stage / release
            m = boot.verify(stage)
            selected = host and not basic
            self.assertEqual(bool(boot.AIR61_HOME_RE.fullmatch(m["config_version"])), selected)
            cfg = (stage / "limine.conf").read_text()
            self.assertEqual("srvros.desktop=session" in cfg, selected)
            self.assertEqual("srvros.hsw-bind=two-private" in cfg, selected)
            self.assertEqual("srvros.air61-services=home" in cfg, selected)
            self.assertNotRegex(cfg, r"hsw-client=drag|hsw-session=home")
            if selected:
                self.assertEqual((stage / "srvros.elf").read_text(), "air61-services/srvros.elf")
                self.assertEqual(m["config_version"], "ram-usb-v5-air61-home-37d8c5d0")
                old = boot.limine_config(release,"ram-usb-v1-air61-home-37d8c5d0")
                self.assertIn("srvros.desktop=session srvros.air61-services=home",cfg)
                prior = boot.limine_config(release,"ram-usb-v2-air61-home-37d8c5d0")
                self.assertIn("srvros.hsw-wake=home-adaptive ", cfg)
                self.assertEqual(cfg.replace("home-adaptive","kernel-bit-once"),prior)
                self.assertEqual(prior.replace(" srvros.air61-services=home",""),old)
                self.assertEqual((stage / "initramfs.tar").read_text(), "air61-home/initramfs.tar")

    def test_air61_idle_trial(self):
        for name in ("limine-binary/BOOTX64.EFI", "air61-idle/srvros.elf", "air61-home/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        for host,basic in ((False,False),(True,True),(True,False)):
            self.air61_host.return_value = host
            with patch.object(boot, "ROOT", self.root), patch.object(
                    boot.subprocess, "check_output", side_effect=["a"*40, ""]):
                opts = dict(desktop_volume="37d8c5d0", desktop_basic=basic, air61_idle_trial=True)
                if not host or basic:
                    with self.assertRaises(ValueError):
                        boot.stage(**opts)
                    continue
                release = boot.stage(**opts)
            stage = self.stage / release
            self.assertEqual(boot.verify(stage)["config_version"], "ram-usb-v3-air61-home-37d8c5d0")
            self.assertEqual((stage/"srvros.elf").read_text(), "air61-idle/srvros.elf")
            cfg = (stage/"limine.conf").read_text()
            self.assertIn("srvros.hsw-wake=home-idle-trial",cfg)
            self.assertEqual(cfg.replace("home-idle-trial","kernel-bit-once"),
                             boot.limine_config(release,"ram-usb-v2-air61-home-37d8c5d0"))

            with patch.object(boot, "ROOT", self.root), patch.object(
                    boot.subprocess, "check_output", side_effect=["a"*40, ""]):
                adaptive = boot.stage(desktop_volume="37d8c5d0", air61_idle_trial="adaptive")
            self.assertNotEqual(adaptive, release)
            trial = self.stage / adaptive
            self.assertEqual(boot.verify(trial)["config_version"], "ram-usb-v4-air61-home-37d8c5d0")
            self.assertEqual((trial / "limine.conf").read_text(),
                             cfg.replace(release, adaptive).replace("home-idle-trial", "home-adaptive-trial"))

    def test_air71_range_isolation(self):
        for host,extra in ((boot.AIR_HOME, {}), (None, {}), (boot.AIR71_HOME, dict(air71_keylight=True)),
                           (boot.AIR71_HOME, dict(desktop_services=False)), (boot.AIR71_HOME, dict(desktop_basic=True))):
            self.air_host.return_value=host
            opts=dict(desktop_battery=True, desktop_services=True, air71_keylight_range=True)
            opts.update(extra)
            with self.assertRaisesRegex(ValueError,"Keyboard light"):
                boot.stage(desktop_volume="6ada85bb", **opts)

    def test_air71_keyboard_isolation(self):
        for host,extra in ((boot.AIR_HOME,{}),(None,{}),(boot.AIR71_HOME,dict(desktop_basic=True)),
                           (boot.AIR71_HOME,dict(desktop_battery=False)),(boot.AIR71_HOME,dict(repeat=2))):
            self.air_host.return_value=host
            opts=dict(desktop_battery=True, desktop_services=True, air71_keylight=True)
            opts.update(extra)
            with self.assertRaisesRegex(ValueError,"Keyboard light"):
                boot.stage(desktop_volume="6ada85bb", **opts)

    def test_ordinary_air_desktop(self):
        for prefix, kernel, helper in ((boot.AIR_HOME, "air72-desktop", "intel-gt-early"),
                                       (boot.AIR71_HOME, "air71-desktop", "intel-gt-air71")):
            with self.subTest(profile=prefix):
                self.check_ordinary_air_desktop(prefix, kernel, helper)

    def check_ordinary_air_desktop(self, prefix, kernel, helper):
        self.air_host.return_value = prefix
        for name in ("limine-binary/BOOTX64.EFI", f"{helper}/AIRBOOT.EFI",
                     f"{kernel}/srvros.elf", "air71-services/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        for opts in ({}, dict(desktop_basic=True), dict(desktop_battery=True),
                     dict(desktop_battery=True, desktop_services=True),
                     dict(desktop_battery=True, desktop_services=True, air71_keylight=True),
                     dict(desktop_battery=True, desktop_services=True, air71_keylight_range=True)):
            if (opts.get("air71_keylight") or opts.get("air71_keylight_range")) and prefix != boot.AIR71_HOME:
                continue
            with patch.object(boot, "ROOT", self.root), patch.object(
                    boot.subprocess, "check_output", side_effect=["a"*40, ""]), patch.object(
                    boot.subprocess, "run") as strip:
                release = boot.stage(desktop_volume="37d8c5d0", **opts)
            strip.assert_called_once()
            command = strip.call_args.args[0]
            self.assertEqual(command[:2], ["objcopy", "--strip-debug"])
            self.assertEqual(Path(command[2]).parent.parent, self.stage)
            self.assertTrue(strip.call_args.kwargs["check"])
            stage = self.stage / release
            m = boot.verify(stage)
            self.assertTrue(m["config_version"].startswith(prefix))
            self.assertEqual("srvros.smc=air71-range" in (stage/"limine.conf").read_text(),bool(opts.get("air71_keylight_range")))
            self.assertEqual("srvros.smc=air71-keys" in (stage/"limine.conf").read_text(),bool(opts.get("air71_keylight")))
            self.assertTrue(m["source_bound"])
            expected = "air71-services" if prefix == boot.AIR71_HOME and opts.get("desktop_services") else kernel
            self.assertEqual((stage / "srvros.elf").read_text(), f"{expected}/srvros.elf")
            self.assertEqual((stage / boot.AIR_HANDOFF).read_text(), f"{helper}/AIRBOOT.EFI")
            cfg = (stage / "limine.conf").read_text()
            self.assertIn("srvros.desktop=session", cfg)
            self.assertEqual("srvros.battery=on" in cfg, bool(opts.get("desktop_battery")))
            self.assertNotRegex(cfg, r"trial|srvros.capture|srvros.intel-")
            m.pop("efi_config_handoff")
            (stage / "manifest.json").write_text(json.dumps(m))
            with self.assertRaisesRegex(ValueError, "Air Home"):
                boot.verify(stage)
        with self.assertRaises(ValueError):
            boot.limine_config(release, prefix+"v72-desktop-37d8c5d0")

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

    def test_realtek_ip_profile_has_distinct_auto_return_recipe(self):
        release = "0123456789abcdef"
        version = "ram-usb-rtl8188cu-v5-laptop-probe-12345678-auto-return"
        ip = boot.limine_config(release, version)
        wpa = boot.limine_config(release, version.replace("-v5-", "-v4-"))
        self.assertEqual(ip, wpa.replace("capture=wifi-rtl8188cu-wpa2", "capture=wifi-rtl8188cu-ip"))
        with self.assertRaisesRegex(ValueError, "private station credential"):
            boot.stage(rtl8188cu_ip=True)

    def test_realtek_desktop_profile_has_distinct_auto_return_recipe(self):
        release = "0123456789abcdef"
        version = "ram-usb-rtl8188cu-v6-laptop-probe-12345678-auto-return"
        desktop = boot.limine_config(release, version)
        ip = boot.limine_config(release, version.replace("-v6-", "-v5-"))
        self.assertEqual(desktop, ip.replace("capture=wifi-rtl8188cu-ip", "capture=wifi-rtl8188cu-desktop"))
        with self.assertRaisesRegex(ValueError, "private station credential"):
            boot.stage(rtl8188cu_desktop=True)
        with self.assertRaisesRegex(ValueError, "IP probe or desktop"):
            boot.stage(rtl8188cu_ip=True, rtl8188cu_desktop=True, rtl8188cu_wpa2=Path("fixture"))

    def test_rtl8188cu_identity_stage(self):
        self.verify_usb_wifi_identity_stage("rtl8188cu")

    def test_rtl8822bu_identity_stage(self):
        self.verify_usb_wifi_identity_stage("rtl8822bu")

    def test_netgear_station_record_is_separate_from_realtek_record(self):
        import rtl8188cu_credentials as credential
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            record = root / "station"
            archive = root / "initramfs.tar"
            station = b"\x02\x01\x02\x03\x04\x05"
            bssid = b"\x02\x05\x04\x03\x02\x01"
            record.write_bytes(credential.NETGEAR_MAGIC + station + bssid + bytes(range(32)))
            record.chmod(0o600)
            with tarfile.open(archive, "w"):
                pass
            with self.assertRaisesRegex(ValueError, "Invalid Realtek station record"):
                credential.add_to_initramfs(record, archive)
            credential.add_to_initramfs(record, archive, netgear=True)
            credential.verify_initramfs(archive, True, netgear=True)
            credential.verify_initramfs(archive, False)
            with self.assertRaisesRegex(ValueError, "Unexpected private Realtek credential"):
                credential.verify_initramfs(archive, False, netgear=True)

    def test_netgear_cutoff_record_round_trips_privately(self):
        import rtl8188cu_credentials as credential
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            record, archive = root / "station", root / "initramfs.tar"
            binding = b"\x02\x01\x02\x03\x04\x05\x02\x05\x04\x03\x02\x01"
            plain = credential.NETGEAR_MAGIC + binding + bytes(32)
            probe = plain + bytes([credential.NETGEAR_CUTS.index("beacon") + 1])
            record.write_bytes(probe)
            record.chmod(0o600)
            with tarfile.open(archive, "w"):
                pass
            credential.add_to_initramfs(record, archive, netgear=True)
            credential.verify_initramfs(archive, True, netgear=True)
            with self.assertRaisesRegex(ValueError, "preserve-ip station record"):
                credential.verify_initramfs(archive, True, netgear=True, preserve_ip=True)
            with tarfile.open(archive) as bundle:
                self.assertEqual(bundle.extractfile(credential.NETGEAR_NAME).read(), probe)
            for invalid in (plain + b"\0", plain + b"\xff", probe + b"\0"):
                with self.assertRaisesRegex(ValueError, "Invalid Realtek station record"):
                    credential.validate(invalid, netgear=True)
            with self.assertRaisesRegex(ValueError, "Invalid Realtek station record"):
                credential.validate(credential.MAGIC + probe[8:])
            record.write_bytes(plain + bytes([credential.NETGEAR_CUTS.index("preserve-ip") + 1]))
            with tarfile.open(archive, "w"):
                pass
            credential.add_to_initramfs(record, archive, netgear=True)
            credential.verify_initramfs(archive, True, netgear=True, preserve_ip=True)

    def test_netgear_desktop_recipe(self):
        version = "ram-usb-rtl8822bu-v7-laptop-probe-12345678-auto-return"
        config = boot.limine_config("0123456789abcdef", version)
        self.assertIn("srvros.capture=wifi-rtl8822bu-desktop srvros.startup-journal=1", config)
        with self.assertRaisesRegex(ValueError, "requires the private station record"):
            boot.stage(rtl8822bu_desktop=True)

    def test_netgear_unattended_recipe(self):
        version = "ram-usb-rtl8822bu-v8-laptop-probe-12345678-auto-return"
        config = boot.limine_config("0123456789abcdef", version)
        self.assertIn("srvros.capture=wifi-rtl8822bu-auto srvros.startup-journal=1 "
                      "srvros.capture-failure=reboot", config)
        with self.assertRaisesRegex(ValueError, "requires the private station record"):
            boot.stage(rtl8822bu_auto=True)
        with self.assertRaisesRegex(ValueError, "Choose one Netgear desktop trial"):
            boot.stage(rtl8822bu_auto=True, rtl8822bu_desktop=True)

    def test_netgear_hub_reattach_recipe(self):
        version = "ram-usb-rtl8822bu-v9-laptop-probe-12345678-auto-return"
        config = boot.limine_config("0123456789abcdef", version)
        self.assertIn("srvros.capture=wifi-rtl8822bu-replug srvros.startup-journal=1 "
                      "srvros.capture-failure=reboot", config)
        with self.assertRaisesRegex(ValueError, "requires the private station record"):
            boot.stage(rtl8822bu_replug=True)
        with self.assertRaisesRegex(ValueError, "Choose one Netgear desktop trial"):
            boot.stage(rtl8822bu_auto=True, rtl8822bu_replug=True)

    def test_netgear_post_reattach_checks_recipe(self):
        version = "ram-usb-rtl8822bu-v10-laptop-probe-12345678-auto-return"
        config = boot.limine_config("0123456789abcdef", version)
        self.assertIn("srvros.capture=wifi-rtl8822bu-replug-check srvros.startup-journal=1 "
                      "srvros.capture-failure=reboot", config)
        with self.assertRaisesRegex(ValueError, "requires the private station record"):
            boot.stage(rtl8822bu_replug_check=True)
        with self.assertRaisesRegex(ValueError, "Choose one Netgear desktop trial"):
            boot.stage(rtl8822bu_replug=True, rtl8822bu_replug_check=True)

    def test_netgear_cutoff_decoder_distinguishes_timeout_and_missing_target(self):
        from rtl8822bu_station_cut import decode
        sample = ("rtl8822bu-station-cut: phase=beacon ready=1 cr=0x6ff pause=0xff grant=0xdd03 "
                  "rx_pending=4 ring_index=42 wp=0x3fa40 rp=0x3fa40 usb=0 elapsed_us=250004 "
                  "cc=0 residue=0 pending=1 drained=0 after_wp=0x3fa40 after_rp=0x3fa40\n")
        summary = "rtl8822bu-station-cut-result: cut=6 result=station-cut-out\n"
        stop = ("rtl8822bu-station-cut-stop: owned_before=1 done_after=1 cc=26 residue=80 "
                "deq=0x6c42a1 trb=0x6c42a0 end=0x6c42b0\n")
        result = decode(sample + summary + stop, "beacon")
        self.assertEqual(result["result"], "station-cut-out")
        self.assertEqual(result["stop"]["residue"], 80)
        result = decode("rtl8822bu-station-cut-result: cut=6 result=no-target\n", "beacon")
        self.assertEqual(result["result"], "no-target")
        self.assertIsNone(result["probe"])
        with self.assertRaisesRegex(ValueError, "different queue depth or ring index"):
            decode(sample.replace("rx_pending=4", "rx_pending=3") + summary, "beacon")
        with self.assertRaisesRegex(ValueError, "wrong cutoff"):
            decode(sample + summary, "rf-grant")

    def test_netgear_stopped_receive_cursor_uses_the_ring_cycle(self):
        from rtl8822bu_station_cut import receive_stop_matches

        base = 0x6C6000
        stop = dict(deq=base + 0x60, oldest=base + 0x60, next=base + 0x60, pending=0, verified=1)
        wrap = dict(posted=69, completed=69, producer_laps=1, completed_laps=1, stopped=1)
        self.assertTrue(receive_stop_matches(stop, wrap, base))
        self.assertFalse(receive_stop_matches(dict(stop, deq=stop["deq"] | 1), wrap, base))
        self.assertFalse(receive_stop_matches(stop, dict(wrap, completed_laps=0), base))
        self.assertFalse(receive_stop_matches(dict(stop, pending=1), wrap, base))

        across_link = dict(deq=base + 0x3F1, oldest=base, next=base + 0x40, pending=4, verified=1)
        first_wrap = dict(posted=67, completed=63, producer_laps=1, completed_laps=1, stopped=1)
        self.assertTrue(receive_stop_matches(across_link, first_wrap, base))
        self.assertFalse(receive_stop_matches(dict(across_link, deq=base + 0x3F0), first_wrap, base))
        second_wrap = dict(wrap, posted=132, completed=132, producer_laps=2, completed_laps=2)
        self.assertTrue(receive_stop_matches(dict(stop, deq=stop["deq"] | 1), second_wrap, base))
        self.assertTrue(receive_stop_matches(dict(stop, deq=stop["deq"] | 1), None, base))
        self.assertFalse(receive_stop_matches(dict(stop, verified=0), wrap, base))

    def test_netgear_h2c_trace_locates_first_change_with_complete_prefix(self):
        from rtl8822bu_station_cut import H2C_PHASES, H2C_PRESERVE_PHASES, H2C_SPLIT_PHASES, decode_h2c_trace

        def sample(phase, pointer, valid=1):
            return (f"rtl8822bu-h2c-trace: phase={phase} wp_raw={pointer:#x} rp_raw={pointer:#x} "
                    f"wp_read=1 rp_read=1 valid={valid} rx_before=4 rx_after=4\n")

        for boundary, expected in enumerate(H2C_PHASES[1:], start=1):
            log = "".join(sample(phase, 0x3FA40 if index < boundary else 0x3FA00)
                          for index, phase in enumerate(H2C_PHASES))
            result = decode_h2c_trace(log)
            self.assertEqual(result["first_change"], expected)
            self.assertTrue(result["all_boundaries_saved"])
        unchanged = "".join(sample(phase, 0x3FA40) for phase in H2C_PHASES)
        self.assertIsNone(decode_h2c_trace(unchanged)["first_change"])
        self.assertTrue(decode_h2c_trace(unchanged)["pointers_preserved"])
        for boundary, expected in enumerate(H2C_SPLIT_PHASES[3:6], start=3):
            log = "".join(sample(phase, 0x3FA40 if index < boundary else 0x3FA00)
                          for index, phase in enumerate(H2C_SPLIT_PHASES))
            result = decode_h2c_trace(log, "dma-bits")
            self.assertEqual(result["first_change"], expected)
            self.assertFalse(result["pointers_preserved"])
        held = "".join(sample(phase, 0x3FA40) for phase in H2C_PRESERVE_PHASES)
        self.assertTrue(decode_h2c_trace(held, "dma-preserve")["pointers_preserved"])
        start = sample("startup-drained", 0x8003FA40)
        after_security = sample("security", 0x3FA00)
        self.assertIsNone(decode_h2c_trace(start + after_security)["first_change"])
        self.assertIsNone(decode_h2c_trace(start + sample("rx-only", 0, 0) + after_security)["first_change"])
        self.assertEqual(decode_h2c_trace(start)["samples"]["startup-drained"]["wp"], 0x3FA40)

    def test_netgear_preserved_association_receipt_keeps_control_and_station_results(self):
        from rtl8822bu_station_cut import decode
        sample = ("rtl8822bu-station-cut: phase=preserve-assoc ready=1 cr=0x6bf pause=0xff grant=0xdd03 "
                  "rx_pending=4 ring_index=42 wp=0x3fa40 rp=0x3fa40 usb=1 elapsed_us=94000 "
                  "cc=1 residue=0 pending=0 drained=1 after_wp=0x3fa60 after_rp=0x3fa60\n")
        for outcome in ("ready", "no-target", "station-exchange"):
            summary = f"rtl8822bu-station-cut-result: cut=13 result={outcome}\n"
            receipt = decode(sample + summary, "preserve-assoc")
            self.assertEqual(receipt["control_result"], "station-cut-complete")
            self.assertEqual(receipt["result"], outcome)

    def test_rtl8822bu_firmware_recipe(self):
        release = "0123456789abcdef"
        identity = "ram-usb-rtl8822bu-v1-laptop-probe-12345678-auto-return"
        firmware = identity.replace("-v1-", "-v2-")
        self.assertEqual(boot.limine_config(release, firmware), boot.limine_config(release, identity).replace(
            "srvros.capture=wifi-rtl8822bu ", "srvros.capture=wifi-rtl8822bu-firmware "))
        board = identity.replace("-v1-", "-v3-")
        self.assertEqual(boot.limine_config(release, board), boot.limine_config(release, identity).replace(
            "srvros.capture=wifi-rtl8822bu ", "srvros.capture=wifi-rtl8822bu-board "))
        phy = identity.replace("-v1-", "-v4-")
        self.assertEqual(boot.limine_config(release, phy), boot.limine_config(release, identity).replace(
            "srvros.capture=wifi-rtl8822bu ", "srvros.capture=wifi-rtl8822bu-phy "))
        passive = identity.replace("-v1-", "-v5-")
        self.assertEqual(boot.limine_config(release, passive), boot.limine_config(release, identity).replace(
            "srvros.capture=wifi-rtl8822bu ", "srvros.capture=wifi-rtl8822bu-passive "))
        station = identity.replace("-v1-", "-v6-")
        self.assertEqual(boot.limine_config(release, station), boot.limine_config(release, identity).replace(
            "srvros.capture=wifi-rtl8822bu ", "srvros.capture=wifi-rtl8822bu-wpa2 "))
        with self.assertRaisesRegex(ValueError, "passive receive profile"):
            boot.stage(rtl8822bu_wpa2=Path("record"))
        with self.assertRaisesRegex(ValueError, "pinned PHY profile"):
            boot.stage(rtl8822bu_passive=True)
        with self.assertRaisesRegex(ValueError, "pinned firmware and a separate profile"):
            boot.stage(rtl8822bu_phy=Path("fixture"))
        with self.assertRaisesRegex(ValueError, "pinned firmware and a separate profile"):
            boot.stage(rtl8822bu_phy=Path("fixture"), rtl8822bu_firmware=Path("firmware"), rtl8822bu_board=True)
        with self.assertRaisesRegex(ValueError, "pinned firmware"):
            boot.stage(rtl8822bu_board=True)
        with self.assertRaisesRegex(ValueError, "bound startup journal"):
            boot.stage(rtl8822bu_board=True, rtl8822bu_firmware=Path("fixture"), laptop_probe_volume="12345678")
        with self.assertRaisesRegex(ValueError, "bound startup journal"):
            boot.stage(rtl8822bu_firmware=Path("fixture"), laptop_probe_volume="12345678")
        with self.assertRaisesRegex(ValueError, "Choose one RTL8822BU profile"):
            boot.stage(rtl8822bu_firmware=Path("fixture"), rtl8822bu_identity=True)

    def verify_usb_wifi_identity_stage(self, chipset):
        import struct
        import tarfile
        import startup_journal as journal

        descriptor = (journal.magic("SRVRSTARTDESC1") +
                      struct.pack("<QQQQ",100000,2097152,1048576,10485760) +
                      bytes(range(16)) + bytes(64))
        path = self.root / "usb-wifi-journal"
        path.write_bytes(descriptor)
        for name in ("limine-binary/BOOTX64.EFI","kernel/srvros.elf"):
            binary = self.root / "build" / name
            binary.parent.mkdir(parents=True,exist_ok=True)
            binary.write_bytes(b"fixture")
        with tarfile.open(self.root / "build/initramfs.tar","w",format=tarfile.USTAR_FORMAT):
            pass
        args = {f"{chipset}_identity": True, "laptop_probe_volume": "12345678", "startup_journal": path}
        with patch.object(boot,"ROOT",self.root), patch.object(
                boot.subprocess,"check_output",side_effect=["test-revision\n",""]):
            release = boot.stage(**args)
            payload = self.stage / release
            self.assertEqual(boot.verify(payload)["config_version"],
                             f"ram-usb-{chipset}-v1-laptop-probe-12345678-auto-return")
            self.assertEqual(journal.verify_initramfs(payload / "initramfs.tar"),descriptor)
            self.assertIn(f"cmdline: srvros.storage=ram srvros.workspace-volume=12345678 "
                          f"srvros.desktop-release={release} srvros.capture=wifi-{chipset} "
                          "srvros.startup-journal=1 srvros.capture-failure=reboot\n",
                          (payload / "limine.conf").read_text())
        for invalid in (dict(startup_journal=None),dict(wifi_capture=True),dict(hold_on_failure=True)):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                boot.stage(**dict(args,**invalid))

    def test_early5_stage_and_profile(self):
        import struct
        import tarfile
        import startup_journal as journal
        version='ram-usb-wifi-fw-v144-laptop-probe-12345678-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        base=boot.limine_config('0123456789abcdef',version.replace('v144-','v121-'))
        self.assertEqual(config,base.replace('srvros.storage=ram','srvros.storage=ram srvros.startup-journal=1').replace('srvros.wifi-cal5=1','srvros.wifi-cal5=1 srvros.wifi-early5=1'))
        tokens=next(l.split(':',1)[1].split() for l in config.splitlines() if l.strip().startswith('cmdline:'))
        args={t.split('=',1)[0][7:].replace('-','_'):True for t in tokens if t.startswith('srvros.wifi-')}
        descriptor=journal.magic('SRVRSTARTDESC1')+struct.pack('<QQQQ',100000,2097152,1048576,10485760)+bytes(range(16))+bytes(64)
        path=self.root/'early-journal';path.write_bytes(descriptor)
        args.update(startup_journal=path,laptop_probe_volume='12345678',wifi_firmware_package=self.root/'package')
        args['wifi_firmware_package'].mkdir()
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf'):
            p=self.root/'build'/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(b'fixture')
        with tarfile.open(self.root/'build/initramfs.tar','w',format=tarfile.USTAR_FORMAT):pass
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']*3),patch('wifi_firmware_package.add_to_initramfs'),patch('wifi_firmware_package.verify_initramfs'):
            payloads=[]
            for number,arm in ((144,None),(145,'early'),(146,'late')):
                staged_args=dict(args,wifi_early5_timing=arm)
                release=boot.stage(**staged_args)
                manifest=boot.verify(self.stage/release)
                self.assertEqual(manifest['config_version'],version.replace('v144-','v'+str(number)+'-'))
                self.assertEqual(journal.verify_initramfs(self.stage/release/'initramfs.tar'),descriptor)
                payloads.append({k:v for k,v in manifest['sha256'].items() if not k.endswith('limine.conf')})
            self.assertEqual(payloads,[payloads[0]]*3)
        for arm in ('unknown',False,1):
            with self.subTest(arm=arm),self.assertRaises(ValueError):boot.stage(**dict(args,wifi_early5_timing=arm))
        with self.assertRaises(ValueError):boot.stage(**dict(args,wifi_early5=False,wifi_early5_timing='late'))
        for field in ('wifi_early5','wifi_cal5','startup_journal'):
            changed=dict(args);changed[field]=False
            if field=='wifi_early5':changed['startup_journal']=path
            with self.subTest(missing=field),self.assertRaises(ValueError):boot.stage(**changed)
        for field in ('wifi_discovery5','wifi_stack5','wifi_reconnect5','wifi_cal5_cleanup','hold_on_failure','wifi_desktop_trial'):
            changed=dict(args);changed[field]=True
            with self.subTest(extra=field),self.assertRaises(ValueError):boot.stage(**changed)
        for bad in (version.replace('-auto-return',''),):
            with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',bad)

    def test_early5_absent_radio_receipt(self):
        from hardware_boot_smoke import verify_early5_absent_radio
        text='cmdline: srvros.wifi-early5=1 srvros.startup-journal=1\n'
        bootrow='wifi-early5-boot: calibration_only=1 net_init_deferred=1 worker_deferred=1\n'
        verify_early5_absent_radio(text+bootrow)
        for bad in (text, text+bootrow+bootrow, text+bootrow+'wifi-cal5-progress: attempted\n',
                    text+bootrow+'wifi-early5-boundary: version=1 step=0 completed_before=0 completed_after=0\n'):
            with self.subTest(bad=bad),self.assertRaises((ValueError,AssertionError)):
                verify_early5_absent_radio(bad)

    def test_rx_compare_absent_radio_requires_matching_logger(self):
        from hardware_boot_smoke import verify_early5_absent_radio
        for arm in ('early','late'):
            text=('cmdline: srvros.wifi-early5=1 srvros.startup-journal=1 srvros.wifi-early5-timing='+arm+'\n'
                  'wifi-early5-boot: calibration_only=1 net_init_deferred=1 worker_deferred=1\n')
            logger=f'wifi-rx-compare5-log: version=1 parked=1 periodic=0 before_mac={int(arm=="early")}\n'
            verify_early5_absent_radio(text+logger)
            for bad in (text,text+logger.replace('parked=1','parked=0'),text+logger+logger):
                with self.assertRaises((ValueError,AssertionError)):verify_early5_absent_radio(bad)
            refused=text+logger.replace('parked=1','parked=0')
            verify_early5_absent_radio(refused,require_logger_parked=False)
            for bad in (text,text+logger,refused+'wifi-rx-compare5-owner: version=1 before_mac=0 capacity=32 configured=1\n'):
                with self.assertRaises((ValueError,AssertionError)):
                    verify_early5_absent_radio(bad,require_logger_parked=False)

    def test_power5_profile(self):
        version='ram-usb-wifi-fw-v123-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v123-','v122-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-discovery5=1','srvros.wifi-discovery5=1 srvros.wifi-power5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)

    def test_data5_profile(self):
        version="ram-usb-wifi-fw-v131-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",version),boot.limine_config("0123456789abcdef",version.replace("v131-","v130-")).replace("srvros.wifi-wpa5=1","srvros.wifi-wpa5=1 srvros.wifi-data5=1"))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version.replace("-auto-return",""))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version,legacy_wifi_calibration=True)
        with self.assertRaises(ValueError):boot.stage(wifi_data5=True)
    def test_data5_stage_complete_parent(self):self._stage_power5_child(True,True,True,True,True,True,True)

    def test_stream5_profile(self):
        version='ram-usb-wifi-fw-v135-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v135-','v128-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-eapol5=1','srvros.wifi-eapol5=1 srvros.wifi-stream5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.wifi-wpa5=1','srvros.wifi-data5=1','srvros.wifi-provider5=1','srvros.wifi-reuse5=1','srvros.wifi-nop5=1'):
            self.assertNotIn(token,config)
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
        with self.assertRaises(ValueError):boot.stage(wifi_stream5=True)

    def test_stream5_stage_complete_parent(self):self._stage_power5_child(True,True,True,True,True,stream=True)

    def test_stream5_dhcp_profile(self):
        version='ram-usb-wifi-fw-v136-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v136-','v135-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-stream5=1','srvros.wifi-stream5=1 srvros.wifi-stream5-dhcp=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
        with self.assertRaises(ValueError):boot.stage(wifi_stream5_dhcp=True)

    def test_stream5_dhcp_stage_complete_parent(self):self._stage_power5_child(True,True,True,True,True,stream=True,dhcp=True)

    def test_stack5_profile(self):
        version='ram-usb-wifi-fw-v137-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v137-','v135-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-stream5=1','srvros.wifi-stream5=1 srvros.wifi-stack5=1'))
        self.assertNotIn('srvros.wifi-stream5-dhcp=1',config)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
        with self.assertRaises(ValueError):boot.stage(wifi_stack5=True)
        with self.assertRaises(ValueError):boot.stage(wifi_stack5=True,wifi_stream5=True,wifi_stream5_dhcp=True)

    def test_desktop_owner_profile(self):
        version='ram-usb-wifi-fw-v150-laptop-probe-12345678-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v150-','v138-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-stack5=1',
            'srvros.wifi-stack5=1 srvros.wifi-desktop-owner=1 srvros.trackpad=gestures'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.stage(wifi_desktop_owner=True)

    def test_desktop_owner_keeps_the_accepted_connection_prerequisites(self):
        version='ram-usb-wifi-fw-v151-laptop-probe-12345678-auto-return'
        release='0123456789abcdef'
        parent=boot.limine_config(release,version.replace('v151-','v149-'))
        config=boot.limine_config(release,version)
        self.assertEqual(config,parent.replace(' srvros.wifi-reconnect5=1 srvros.wifi-reconnect5-http=1',
            ' srvros.wifi-desktop-owner=1 srvros.trackpad=gestures'))
        with self.assertRaises(ValueError):boot.limine_config(release,version.replace('-auto-return',''))

    def test_desktop_owner_stage_complete_parent(self):
        self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,
            desktop_owner=True,prime=True,survey=True,first_auth=True,journal="desktop")

    def test_desktop_reconnect_stage_complete_parent(self):
        self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,
            desktop_owner=True,desktop_reconnect=True,prime=True,survey=True,first_auth=True,journal="desktop")
        with self.assertRaises(ValueError):boot.stage(wifi_desktop_reconnect=True)

    def test_desktop_auto_http_stage_complete_parent(self):
        self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,
            desktop_owner=True,desktop_reconnect=True,desktop_auto_http=True,prime=True,survey=True,
            first_auth=True,journal="desktop")
        with self.assertRaises(ValueError):boot.stage(wifi_desktop_auto_http=True)

    def test_reconnect5_profile(self):
        version='ram-usb-wifi-fw-v140-laptop-probe-12345678-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v140-','v138-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-stack5=1','srvros.wifi-stack5=1 srvros.wifi-reconnect5=1'))
        self.assertNotIn('srvros.wifi-http5=1',config)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
        for args in ({'wifi_reconnect5':True},{'wifi_reconnect5':True,'wifi_stack5':True},
                     {'wifi_reconnect5':True,'wifi_stack5':True,'wifi_cal5_cleanup':True,'wifi_http5':True},
                     {'wifi_reconnect5':True,'wifi_stack5':True,'wifi_cal5_cleanup':True,'wifi_stream5_dhcp':True}):
            with self.subTest(args=args),self.assertRaises(ValueError):boot.stage(**args)

    def test_reconnect5_stage_complete_parent(self):
        self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,reconnect=True)

    def test_reconnect5_journal_stage_complete_parent(self):
        self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,reconnect=True,journal='reconnect')

    def test_startup_only_stage_complete_parent(self):
        self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,reconnect=True,journal='startup')

    def test_reconnect5_cli_refusals(self):
        for args in (['stage'],['install','--wifi-stack5','--wifi-cal5-cleanup'],
                     ['stage','--wifi-stack5'],['stage','--wifi-stack5','--wifi-cal5-cleanup','--wifi-http5'],
                     ['stage','--wifi-stack5','--wifi-cal5-cleanup','--wifi-stream5-dhcp']):
            with patch('sys.argv',['hardware_boot.py',*args,'--wifi-reconnect5']),contextlib.redirect_stderr(io.StringIO()),self.assertRaises(SystemExit):boot.main()

    def test_reconnect5_absent_radio_receipt(self):
        from hardware_boot_smoke import verify_reconnect5_absent_radio
        bootrow='wifi-reconnect5-boot: net_init_deferred=1 worker_deferred=1\n'
        row='wifi-reconnect5-final: version=1 complete=0 connections=0 parent_restored=0 provider_retired=0 retained_contexts=2 backend_retired=0\n'
        cmd='cmdline: srvros.wifi-reconnect5=1\n'
        log=cmd+bootrow+row
        verify_reconnect5_absent_radio(log.encode())
        for bad in (log.replace(row,''),log+row,log.replace('complete=0','complete=1'),
                    log.replace('connections=0','connections=1'),log.replace('parent_restored=0','parent_restored=1'),
                    log.replace('provider_retired=0','provider_retired=1'),log.replace('retained_contexts=2','retained_contexts=1'),
                    log.replace('backend_retired=0','backend_retired=1'),log+'wifi-reconnect5-begin: version=1 generation=1 adapter_parent_held=1\n',
                    log+'wifi-http5-prepare: prepared=1 retained=1\n',log+'wifi-stack5: complete=1\n',
                    log+'wifi-stream5-plan: tx=0 rx=0\n',log+bootrow,cmd+row+bootrow):
            with self.subTest(bad=bad),self.assertRaises(AssertionError):verify_reconnect5_absent_radio(bad)

    def test_http_reconnect5_absent_radio_reservation_and_legacy_closure(self):
        from hardware_boot_smoke import verify_http_reconnect5_absent_radio as verify
        from wifi_http_reconnect5_log import BOOT
        cmd='cmdline: srvros.wifi-reconnect5-http=1 srvros.startup-journal=1\n'
        final='wifi-http-reconnect5-final: version=1 complete=0 connections=0 parent_restored=0 provider_retired=0 retained_contexts=2 backend_retired=0\n'
        reserve='wifi-http-reservation5: version=1 reserved=1 retained=1\n'
        prepare='wifi-http-reconnect5-prepare: version=1 generation=1 prepared=1 retained=1\n'
        abort='wifi-http-reconnect5-abort: version=1 generation=1 attempted=0 quiescent=1 child_retired=1 worker_allocated=1 worker_finished=1 retained=1\n'
        prefix=cmd+BOOT+'\n';current=prefix+reserve+final;legacy=prefix+prepare+abort+final
        for log in (current,legacy):
            verify(log.encode());verify(log,require_prepare=False)
        verify(prefix+final,require_prepare=False)
        for bad in (prefix+final,current+reserve,current.replace(reserve,''),
                    prefix+final+reserve,cmd+reserve+BOOT+'\n'+final,
                    current.replace('reserved=1','reserved=0'),current.replace('retained=1','retained=0'),
                    current.replace('reservation5: version=1','reservation5: version=2'),
                    current.replace('reservation5:','reservation5-unknown:'),
                    current+prepare+abort,current+prepare.replace('version=1','version=2'),
                    legacy.replace(abort,''),legacy.replace('worker_finished=1','worker_finished=0'),
                    legacy+reserve,current.replace('connections=0','connections=1')):
            with self.subTest(bad=bad),self.assertRaises(AssertionError):verify(bad)
        for row in ('wifi-http5-workload:', 'wifi-stack5:', 'wifi-stream5-plan:',
                    'wifi-reconnect5-begin:', 'wifi-dhcp-radio5:', 'wifi-packet5:', 'wifi-encrypted5:'):
            with self.subTest(row=row),self.assertRaises(AssertionError):verify(current+row+'\n')
        with self.assertRaises(AssertionError):verify(current,require_prepare=1)

    def test_http5_profile(self):
        version='ram-usb-wifi-fw-v139-laptop-probe-12345678-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v139-','v138-'))
        self.assertEqual(boot.limine_config('0123456789abcdef',version),base.replace('srvros.wifi-stack5=1','srvros.wifi-stack5=1 srvros.wifi-http5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for bad in (version.replace('-auto-return',''),):
            with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',bad)
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
        for args in ({'wifi_http5':True},{'wifi_http5':True,'wifi_stack5':True}):
            with self.assertRaises(ValueError):boot.stage(**args)
    def test_http5_stage_complete_parent(self):self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,http=True)
    def test_http5_cli_refusals(self):
        for args in (['stage'],['install','--wifi-stack5','--wifi-cal5-cleanup'],['stage','--wifi-stack5']):
            with patch('sys.argv',['hardware_boot.py',*args,'--wifi-http5']),contextlib.redirect_stderr(io.StringIO()),self.assertRaises(SystemExit):boot.main()

    def test_cal5_cleanup_profile(self):
        version='ram-usb-wifi-fw-v138-laptop-probe-12345678-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        base=boot.limine_config('0123456789abcdef',version.replace('v138-','v137-'))
        self.assertEqual(config,base.replace('srvros.wifi-cal5=1','srvros.wifi-cal5=1 srvros.wifi-cal5-cleanup=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.stage(wifi_cal5_cleanup=True)
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)

    def test_cal5_cleanup_stage_complete_parent(self):self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True)

    def test_cal5_cleanup_cli_refusals(self):
        for options in (['stage'],['install','--wifi-stack5']):
            with patch('sys.argv',['hardware_boot.py',*options,'--wifi-cal5-cleanup']),contextlib.redirect_stderr(io.StringIO()),self.assertRaises(SystemExit) as error:boot.main()
            self.assertEqual(error.exception.code,2)

    def test_http_reconnect5_stage_complete_parent(self):
        self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,reconnect=True,journal='reconnect',http_reconnect=True)

    def test_prime5_stage_complete_parent(self):
        self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,reconnect=True,journal='reconnect',http_reconnect=True,prime=True)

    def test_first_auth5_stage_complete_parent(self):
        self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,reconnect=True,journal='reconnect',http_reconnect=True,prime=True,survey=True,first_auth=True)

    def test_first_auth5_refuses_incomplete_parent(self):
        for args in ({},{'wifi_cal5_prime':True},{'wifi_reconnect5_http':True}):
            with self.subTest(args=args),self.assertRaises(ValueError):boot.stage(wifi_first_auth5=True,**args)
        for command in (['stage'],['install']):
            with patch('sys.argv',['hardware_boot.py',*command,'--wifi-first-auth5']),contextlib.redirect_stderr(io.StringIO()),self.assertRaises(SystemExit):boot.main()

    def test_survey5_stage_complete_parent(self):
        self._stage_power5_child(True,True,True,True,True,stream=True,stack=True,cleanup=True,reconnect=True,journal='reconnect',http_reconnect=True,prime=True,survey=True)

    def test_survey5_requires_primed_http_parent(self):
        for args in ({},{'wifi_cal5_prime':True},{'wifi_reconnect5_http':True}):
            with self.subTest(args=args),self.assertRaises(ValueError):boot.stage(wifi_survey5=True,**args)

    def test_prime5_requires_http_parent(self):
        for args in ({},{'wifi_reconnect5':True},{'wifi_early5':True}):
            with self.subTest(args=args),self.assertRaises(ValueError):boot.stage(wifi_cal5_prime=True,**args)

    def test_http_reconnect5_requires_complete_journaled_parent(self):
        for args in ({},{'wifi_reconnect5':True},{'wifi_reconnect5':True,'wifi_reconnect5_journal':True}):
            with self.subTest(args=args),self.assertRaises(ValueError):boot.stage(wifi_reconnect5_http=True,**args)

    def test_stack5_stage_complete_parent(self):self._stage_power5_child(True,True,True,True,True,stream=True,stack=True)

    def test_stack5_cli_refusals(self):
        for options in (['stage'],['install','--wifi-stream5'],['stage','--wifi-stream5','--wifi-stream5-dhcp']):
            stderr=io.StringIO()
            with patch('sys.argv',['hardware_boot.py',*options,'--wifi-stack5']),contextlib.redirect_stderr(stderr),self.assertRaises(SystemExit) as error:boot.main()
            self.assertEqual(error.exception.code,2)
            self.assertIn('Production stack probe requires',stderr.getvalue())

    def test_stream5_dhcp_cli_refusals(self):
        for options in (['stage'],['install','--wifi-stream5'],['stage','--wifi-eapol5','--wifi-wpa5-pmk','unused']):
            stderr=io.StringIO()
            with patch('sys.argv',['hardware_boot.py',*options,'--wifi-stream5-dhcp']),contextlib.redirect_stderr(stderr),self.assertRaises(SystemExit) as error:boot.main()
            self.assertEqual(error.exception.code,2)
            self.assertIn('DHCP retry requires encrypted-stream stage',stderr.getvalue())

    def test_stream5_cli_refusals(self):
        for options in (['stage'],['install','--wifi-eapol5','--wifi-wpa5-pmk','unused'],['stage','--wifi-eapol5'],['stage','--wifi-eapol5','--wifi-wpa5-pmk','unused','--wifi-data5']):
            stderr=io.StringIO()
            with patch('sys.argv',['hardware_boot.py',*options,'--wifi-stream5']),contextlib.redirect_stderr(stderr),self.assertRaises(SystemExit) as error:
                boot.main()
            self.assertEqual(error.exception.code,2)
            self.assertIn('Encrypted stream requires',stderr.getvalue())

    def test_stream5_smoke_classification(self):
        import ast
        source=Path(boot.__file__).with_name('hardware_boot_smoke.py')
        main=next(n for n in ast.parse(source.read_text()).body if isinstance(n,ast.FunctionDef) and n.name=='main')
        names={'wifi_firmware','wifi_ui_capture','wifi_5ghz_prereq','wifi_calibration','wifi_capture','wifi_nop5','wifi_stream5','wifi_stream5_dhcp','wifi_stack5','wifi_http5','wifi_reconnect5','wifi_http_reconnect5','wifi_desktop_owner'}
        nodes=[n for n in main.body if (isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id in names for t in n.targets)) or (isinstance(n,ast.If) and isinstance(n.test,ast.Name) and n.test.id in ('wifi_nop5','wifi_stream5'))]
        code=compile(ast.Module(body=nodes,type_ignores=[]),str(source),'exec')
        for version in (128,130,134,135,136,137,138,139,140,142,143,147,150,151,152):
            config=boot.limine_config('0123456789abcdef',f'ram-usb-wifi-fw-v{version}-laptop-probe-12345678-auto-return')
            (self.root/'limine.conf').write_text(config)
            env={'probe':True,'manifest':{'config_version':f'ram-usb-wifi-fw-v{version}-laptop-probe-12345678-auto-return'},'source':self.root}
            exec(code,env)
            self.assertTrue(env['wifi_capture'] and env['wifi_firmware'] and env['wifi_5ghz_prereq'])
            self.assertEqual(env['wifi_stream5'],version in (135,136,137,138,139,140,142,143,147,150,151,152))
            self.assertEqual(env['wifi_stack5'],version in (137,138,139,140,142,143,147,150,151,152))
            self.assertEqual(env['wifi_desktop_owner'],version in (150,151,152))
            self.assertEqual(env['wifi_http5'],version==139)
            self.assertEqual(env['wifi_reconnect5'],version in (140,142,143,147))
            self.assertEqual(env['wifi_http_reconnect5'],version in (143,147))
        for invalid in (config.replace('srvros.wifi-stream5=1','srvros.wifi-stream5=1 srvros.wifi-wpa5=1'),config.replace('srvros.wifi-stream5=1','srvros.wifi-stream5=10')):
            (self.root/'limine.conf').write_text(invalid)
            with self.assertRaises(AssertionError):exec(code,env)

    def test_http5_smoke_tail_budget(self):
        import ast
        source=Path(boot.__file__).with_name('hardware_boot_smoke.py')
        tree=ast.parse(source.read_text())
        choices=[n.test.left for n in ast.walk(tree) if isinstance(n,ast.Assert) and isinstance(n.test,ast.Compare) and
            isinstance(n.test.left,ast.IfExp) and any(isinstance(x,ast.Constant) and x.value==b'tail_limit=4194304' for x in ast.walk(n.test.left))]
        self.assertEqual(len(choices),1)
        code=compile(ast.Expression(choices[0]),str(source),'eval')
        for version,limit in ((135,2097152),(136,2097152),(137,2097152),(138,4194304),(139,4194304),(140,4194304),(142,4194304)):
            self.assertEqual(eval(code,{'manifest':{'config_version':f'ram-usb-wifi-fw-v{version}-laptop-probe-12345678-auto-return'}}),f'tail_limit={limit}'.encode())

    def test_http5_smoke_absent_owner_retired(self):
        from hardware_boot_smoke import verify_http5_absent_radio
        from wifi_http5_log import WORKLOAD_KEYS, RX_HANDOFF_KEYS
        from http_dhcp_log import PREFIX as DHCP_PREFIX, KEYS as DHCP_KEYS
        prefix='wifi-http5-prepare: prepared=1 retained=1\n'
        bridge='wifi-http5-bridge: version=1 prepared=1 capture_attempted=0 callback_attempted=0 quiescent=1 child_retired=1 worker_finished=1 retained=1\n'
        fields=dict(version=2,complete=0,phase=2,reason=15,prepared=1,worker_allocated=1,attempted=0,
            dhcp=0,retries=0,dns=0,route=0,handoff=0,go=0,child_status=137,child_observed=1,child_reaped=1,child_retired=1,
            tcp_empty=0,provider_drained=0,receiver_closed=0,worker_finished=1,quiescent=1,refs_scrubbed=1,test_override=0,
            request_bytes=4159,body_bytes=3072,body_eof=0,bootstrap_polls=0,worker_polls=0,worker_turns=0,supervisor_turns=0,elapsed_us=0,retained=0)
        self.assertEqual(list(fields),WORKLOAD_KEYS.split())
        row='wifi-http5-workload: '+' '.join(k+'='+str(v) for k,v in fields.items())+'\n'
        empty_handoff='wifi-http5-rx-handoff: '+' '.join(k+'='+str(int(k in ('version','retained'))) for k in RX_HANDOFF_KEYS.split())+'\n'
        diagnostic=DHCP_PREFIX+': '+' '.join(k+'=0' for k in DHCP_KEYS.split())+'\n'
        log=prefix+bridge+diagnostic+row
        verify_http5_absent_radio(log.encode())
        verify_http5_absent_radio((prefix+bridge+empty_handoff+diagnostic+row).encode())
        for bad in (log.replace(prefix,''),log+row,log.replace('child_retired=1','child_retired=0'),
            log.replace('child_observed=1','child_observed=0'),log.replace('child_reaped=1','child_reaped=0'),
            log.replace('child_status=137','child_status=0'),log.replace('receiver_closed=0','receiver_closed=1'),
            log.replace('version=2','version=1'),log.replace(' receiver_closed=0',''),
            log.replace('worker_finished=1','worker_finished=0'),log.replace('quiescent=1','quiescent=0'),
            log.replace('go=0','go=1'),log.replace('body_eof=0','body_eof=1'),log.replace('refs_scrubbed=1','refs_scrubbed=0'),
            log+'wifi-http5-held-state: version=1 site=2\n',log.replace('version=2','version=02'),
            log.replace('version=2 complete=0','complete=0 version=2'),log.replace('retained=0','retained=0 extra=1')):
            with self.subTest(bad=bad),self.assertRaises(AssertionError):verify_http5_absent_radio(bad)
        for changed in (empty_handoff.replace('complete=0','complete=1'),
            empty_handoff.replace('raw_pending=0','raw_pending=1'),empty_handoff.replace('provider_closing=0','provider_closing=1'),
            empty_handoff.replace('endpoint_stop_proof=0','endpoint_stop_proof=1'),empty_handoff.replace('rx_ticket=0','rx_ticket=1'),
            empty_handoff.replace('version=1','version=01'),empty_handoff+'wifi-http5-rx-handoff: duplicate=1\n'):
            with self.subTest(handoff=changed),self.assertRaises(AssertionError):verify_http5_absent_radio(prefix+bridge+changed+diagnostic+row)

        for key in DHCP_KEYS.split():
            changed=diagnostic.replace(' '+key+'=0',' '+key+'=1')
            with self.subTest(dhcp=key),self.assertRaises(AssertionError):verify_http5_absent_radio(prefix+bridge+changed+row)
        for changed in ('',diagnostic+diagnostic,diagnostic.replace('version=0','version=00'),
                diagnostic.rstrip()+' extra=0\n'):
            with self.assertRaises(AssertionError):verify_http5_absent_radio(prefix+bridge+changed+row)
        with self.assertRaises(AssertionError):verify_http5_absent_radio(prefix+diagnostic+bridge+row)

    def test_nop5_profile(self):
        version='ram-usb-wifi-fw-v134-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v134-','v126-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-tx5-owner=1','srvros.wifi-tx5-owner=1 srvros.wifi-nop5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.wifi-join5=1','srvros.wifi-eapol5=1','srvros.wifi-wpa5=1','srvros.wifi-data5=1','srvros.wifi-provider5=1','srvros.wifi-reuse5=1'):
            self.assertNotIn(token,config)
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
        with self.assertRaises(ValueError):boot.stage(wifi_nop5=True)

    def test_nop5_stage_complete_parent(self):self._stage_power5_child(True,True,True,nop=True)

    def test_nop5_cli_refusals(self):
        for options in (['stage'],['install','--wifi-tx5-owner'],['stage','--wifi-tx5-owner','--wifi-join5'],['stage','--wifi-tx5-owner','--wifi-wpa5-pmk','unused']):
            stderr=io.StringIO()
            with patch('sys.argv',['hardware_boot.py',*options,'--wifi-nop5']),contextlib.redirect_stderr(stderr),self.assertRaises(SystemExit) as error:
                boot.main()
            self.assertEqual(error.exception.code,2)
            self.assertIn('Controller NoOp fence requires',stderr.getvalue())

    def test_nop5_smoke_classification(self):
        import ast
        source=Path(boot.__file__).with_name('hardware_boot_smoke.py')
        module=ast.parse(source.read_text())
        main=next(n for n in module.body if isinstance(n,ast.FunctionDef) and n.name=='main')
        names={'wifi_firmware','wifi_ui_capture','wifi_5ghz_prereq','wifi_calibration','wifi_capture','wifi_nop5'}
        nodes=[n for n in main.body if (isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id in names for t in n.targets)) or (isinstance(n,ast.If) and isinstance(n.test,ast.Name) and n.test.id=='wifi_nop5')]
        self.assertTrue(nodes)
        code=compile(ast.Module(body=nodes,type_ignores=[]),str(source),'exec')
        for version,nop in ((126,False),(133,False),(134,True)):
            config=boot.limine_config('0123456789abcdef',f'ram-usb-wifi-fw-v{version}-laptop-probe-12345678-auto-return')
            (self.root/'limine.conf').write_text(config)
            env={'probe':True,'manifest':{'config_version':f'ram-usb-wifi-fw-v{version}-laptop-probe-12345678-auto-return'},'source':self.root}
            exec(code,env)
            self.assertTrue(env['wifi_capture'] and env['wifi_firmware'] and env['wifi_5ghz_prereq'])
            self.assertEqual(env['wifi_nop5'],nop)
        (self.root/'limine.conf').write_text(config+' srvros.wifi-wpa5=1')
        with self.assertRaises(AssertionError):exec(code,env)

    def test_reuse5_profile(self):
        version='ram-usb-wifi-fw-v133-laptop-probe-0e535900-auto-return'
        self.assertEqual(boot.limine_config('0123456789abcdef',version),boot.limine_config('0123456789abcdef',version.replace('v133-','v132-')).replace('srvros.wifi-provider5=1','srvros.wifi-provider5=1 srvros.wifi-reuse5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.stage(wifi_reuse5=True)
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
    def test_reuse5_stage_complete_parent(self):self._stage_power5_child(True,True,True,True,True,True,True,True,True)

    def test_provider5_profile(self):
        version='ram-usb-wifi-fw-v132-laptop-probe-0e535900-auto-return'
        self.assertEqual(boot.limine_config('0123456789abcdef',version),boot.limine_config('0123456789abcdef',version.replace('v132-','v131-')).replace('srvros.wifi-data5=1','srvros.wifi-data5=1 srvros.wifi-provider5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
        with self.assertRaises(ValueError):boot.stage(wifi_provider5=True)
    def test_provider5_stage_complete_parent(self):self._stage_power5_child(True,True,True,True,True,True,True,True)

    def test_wpa5_profile(self):
        version="ram-usb-wifi-fw-v130-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",version),boot.limine_config("0123456789abcdef",version.replace("v130-","v128-")).replace("srvros.wifi-eapol5=1","srvros.wifi-eapol5=1 srvros.wifi-wpa5=1"))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version.replace("-auto-return",""))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version,legacy_wifi_calibration=True)
        with self.assertRaises(ValueError):boot.stage(wifi_wpa5=True,wifi_eapol5=True)
        with self.assertRaises(ValueError):boot.stage(wifi_wpa5_pmk=self.root/'unused')
    def test_wpa5_stage_complete_parent(self):self._stage_power5_child(True,True,True,True,True,True)

    def test_eapol5_profile(self):
        version="ram-usb-wifi-fw-v128-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",version),boot.limine_config("0123456789abcdef",version.replace("v128-","v127-")).replace("srvros.wifi-join5=1","srvros.wifi-join5=1 srvros.wifi-eapol5=1"))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version.replace("-auto-return",""))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version,legacy_wifi_calibration=True)
    def test_eapol5_stage_complete_parent(self):self._stage_power5_child(True,True,True,True,True)

    def test_join5_profile(self):
        version='ram-usb-wifi-fw-v127-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v127-','v126-'))
        self.assertEqual(boot.limine_config('0123456789abcdef',version),base.replace('srvros.wifi-tx5-owner=1','srvros.wifi-tx5-owner=1 srvros.wifi-join5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
    def test_join5_stage_complete_parent(self):self._stage_power5_child(True,True,True,True)

    def test_tx5_owner_profile(self):
        version='ram-usb-wifi-fw-v126-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v126-','v125-'))
        self.assertEqual(boot.limine_config('0123456789abcdef',version),base.replace('srvros.wifi-peer5=1','srvros.wifi-peer5=1 srvros.wifi-tx5-owner=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
    def test_tx5_owner_stage_complete_parent(self):self._stage_power5_child(True,True,True)

    def test_peer5_profile(self):
        version='ram-usb-wifi-fw-v125-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v125-','v124-'))
        self.assertEqual(boot.limine_config('0123456789abcdef',version),base.replace('srvros.wifi-handoff5=1','srvros.wifi-handoff5=1 srvros.wifi-peer5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
    def test_peer5_stage_complete_parent(self):self._stage_power5_child(True,True)

    def test_handoff5_profile(self):
        version='ram-usb-wifi-fw-v124-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v124-','v123-'))
        self.assertEqual(boot.limine_config('0123456789abcdef',version),base.replace('srvros.wifi-power5=1','srvros.wifi-power5=1 srvros.wifi-handoff5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)

    def test_power5_stage_complete_parent(self):self._stage_power5_child(False)
    def test_handoff5_stage_complete_parent(self):self._stage_power5_child(True)
    def _stage_power5_child(self,handoff,peer=False,tx=False,join=False,eapol=False,wpa=False,data=False,provider=False,reuse=False,nop=False,stream=False,dhcp=False,stack=False,cleanup=False,http=False,reconnect=False,journal=None,http_reconnect=False,prime=False,survey=False,first_auth=False,desktop_owner=False,desktop_reconnect=False,desktop_auto_http=False):
        flags="mac_startup mcu_probe radio_reset write_probe pair_probe timing_probe mac_basics mac_format bbp_ready bbp_core bbp_front bbp_agc bbp_batch compact agc_more agc_next agc_tail rxc_start rxc_tail txbe_start bbp_table mac_route mac_policy mac_policy_validate mac_protect mac_contention mac_txsw mac_beacon mac_vht mac_buffer mac_fce_observe mac_fce_validate mac_ampdu bbp_after_mac bbp_switch dcoc skey wcid mac_tail mac_fixed efuse_map mac_address mac_address_validate mac_board ant_snapshot ant_init rf_probe rf_table rf_bank5 rf_bank6 rf_vga 5ghz_prereq 5ghz_band 5ghz_channel a20_cycle frontend pa5_cycle bbp5_cycle held_channel trim5_channel dac5 vco5 channel_vco5 cal5 discovery5 power5".split()
        args={'wifi_'+k:True for k in flags}
        if handoff:args['wifi_handoff5']=True
        if peer:args['wifi_peer5']=True
        if tx:args['wifi_tx5_owner']=True
        if join:args['wifi_join5']=True
        if eapol:args['wifi_eapol5']=True
        if data:args['wifi_data5']=True
        if provider:args['wifi_provider5']=True
        if reuse:args['wifi_reuse5']=True
        if nop:args['wifi_nop5']=True
        if stream:args['wifi_stream5']=True
        if dhcp:args['wifi_stream5_dhcp']=True
        if stack:args['wifi_stack5']=True
        if cleanup:args['wifi_cal5_cleanup']=True
        if http:args['wifi_http5']=True
        if reconnect:args['wifi_reconnect5']=True
        if http_reconnect:args['wifi_reconnect5_http']=True
        if prime:args['wifi_cal5_prime']=True
        if survey:args['wifi_survey5']=True
        if first_auth:args['wifi_first_auth5']=True
        if desktop_owner:args['wifi_desktop_owner']=True
        if desktop_reconnect:args['wifi_desktop_reconnect']=True
        if desktop_auto_http:args['wifi_desktop_auto_http']=True
        if journal:
            import struct
            import startup_journal as j
            descriptor=j.magic('SRVRSTARTDESC1')+struct.pack('<QQQQ',100000,2097152,1048576,10485760)+bytes(range(16))+bytes(64)
            args['startup_journal']=self.root/'journal-descriptor'
            args['startup_journal'].write_bytes(descriptor)
            args['wifi_reconnect5_journal']=journal=='reconnect'
        if wpa or stream:
            from wifi_wpa5_credentials import MAGIC
            if wpa:args['wifi_wpa5']=True
            args['wifi_wpa5_pmk']=self.root/'private-pmk'
            args['wifi_wpa5_pmk'].write_bytes(MAGIC+b'\x07Demers5'+bytes(25)+bytes(32));args['wifi_wpa5_pmk'].chmod(0o600)
        args.update(laptop_probe_volume='12345678',wifi_firmware_package=self.root/'package')
        args['wifi_firmware_package'].mkdir()
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        if wpa or stream:
            import tarfile
            with tarfile.open(self.root/'build/initramfs.tar','w',format=tarfile.USTAR_FORMAT):pass
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']),patch('wifi_firmware_package.add_to_initramfs') as add,patch('wifi_firmware_package.verify_initramfs'):
            release=boot.stage(**args)
            add.assert_called_once()
            manifest=boot.verify(self.stage/release)
        self.assertEqual(manifest['config_version'],f'ram-usb-wifi-fw-v{156 if desktop_auto_http else 152 if desktop_reconnect else 151 if desktop_owner else 149 if first_auth else 148 if survey else 147 if prime else 143 if http_reconnect else 142 if journal=='reconnect' else 141 if journal=='startup' else 140 if reconnect else 139 if http else 138 if cleanup else 137 if stack else 136 if dhcp else 135 if stream else 134 if nop else 133 if reuse else 132 if provider else 131 if data else 130 if wpa else 128 if eapol else 127 if join else 126 if tx else 125 if peer else 124 if handoff else 123}-laptop-probe-12345678-auto-return')
        self.assertIn('srvros.wifi-power5=1',(self.stage/release/'limine.conf').read_text())
        if survey:self.assertIn('srvros.wifi-survey5=1',(self.stage/release/'limine.conf').read_text())
        if handoff:self.assertIn('srvros.wifi-handoff5=1',(self.stage/release/'limine.conf').read_text())
        if peer:self.assertIn('srvros.wifi-peer5=1',(self.stage/release/'limine.conf').read_text())
        if tx:self.assertIn('srvros.wifi-tx5-owner=1',(self.stage/release/'limine.conf').read_text())
        if data:self.assertIn('srvros.wifi-data5=1',(self.stage/release/'limine.conf').read_text())
        if nop:self.assertIn('srvros.wifi-nop5=1',(self.stage/release/'limine.conf').read_text())
        if stream:self.assertIn('srvros.wifi-stream5=1',(self.stage/release/'limine.conf').read_text())
        if reconnect:self.assertIn('srvros.wifi-reconnect5=1',(self.stage/release/'limine.conf').read_text())
        if journal:
            import startup_journal as j
            self.assertEqual(j.verify_initramfs(self.stage/release/'initramfs.tar'),descriptor)
            config=(self.stage/release/'limine.conf').read_text()
            self.assertEqual('srvros.startup-journal=1' in config,journal in ('reconnect','desktop'))
            self.assertEqual('srvros.startup-diagnostic=1' in config,journal=='startup')
        for missing in (('wifi_eapol5','wifi_wpa5_pmk') if stream else ())+(('wifi_tx5_owner',) if nop else ())+(('wifi_data5',) if provider else ())+(('wifi_wpa5',) if data else ())+(('wifi_join5',) if eapol else ())+(('wifi_tx5_owner',) if join else ())+ (('wifi_peer5',) if tx else ())+ (('wifi_handoff5',) if peer else ())+ (('wifi_power5',) if handoff else ())+('wifi_discovery5','wifi_cal5','wifi_channel_vco5','wifi_vco5','wifi_rf_vga'):
            with self.subTest(missing=missing),self.assertRaises(ValueError):boot.stage(**dict(args,**{missing:False}))
        for extra in ('hold_on_failure','wifi_desktop_trial','wifi_rf_g20','wifi_scan','haswell_firmware_capture'):
            with self.subTest(extra=extra),self.assertRaises(ValueError):boot.stage(**dict(args,**{extra:True}))
        if nop:
            for extra in ('wifi_join5','wifi_eapol5','wifi_wpa5','wifi_data5','wifi_provider5','wifi_reuse5'):
                with self.subTest(extra=extra),self.assertRaisesRegex(ValueError,'Controller NoOp fence'):
                    boot.stage(**dict(args,**{extra:True}))
            for pmk in (Path('unused'), ''):
                with self.assertRaisesRegex(ValueError,'Controller NoOp fence'):
                    boot.stage(**dict(args,wifi_wpa5_pmk=pmk))

        if stream:
            for extra in ('wifi_wpa5','wifi_data5','wifi_provider5','wifi_reuse5','wifi_nop5'):
                with self.subTest(extra=extra),self.assertRaisesRegex(ValueError,'Encrypted stream'):
                    boot.stage(**dict(args,**{extra:True}))

    def test_discovery5_profile(self):
        version='ram-usb-wifi-fw-v122-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v122-','v121-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-cal5=1','srvros.wifi-cal5=1 srvros.wifi-discovery5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.replace('-auto-return',''))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)

    def test_discovery5_stage_complete_parent(self):
        flags="mac_startup mcu_probe radio_reset write_probe pair_probe timing_probe mac_basics mac_format bbp_ready bbp_core bbp_front bbp_agc bbp_batch compact agc_more agc_next agc_tail rxc_start rxc_tail txbe_start bbp_table mac_route mac_policy mac_policy_validate mac_protect mac_contention mac_txsw mac_beacon mac_vht mac_buffer mac_fce_observe mac_fce_validate mac_ampdu bbp_after_mac bbp_switch dcoc skey wcid mac_tail mac_fixed efuse_map mac_address mac_address_validate mac_board ant_snapshot ant_init rf_probe rf_table rf_bank5 rf_bank6 rf_vga 5ghz_prereq 5ghz_band 5ghz_channel a20_cycle frontend pa5_cycle bbp5_cycle held_channel trim5_channel dac5 vco5 channel_vco5 cal5 discovery5".split()
        args={'wifi_'+k:True for k in flags}
        args.update(laptop_probe_volume='12345678',wifi_firmware_package=self.root/'package')
        args['wifi_firmware_package'].mkdir()
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root),patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']),patch('wifi_firmware_package.add_to_initramfs') as add,patch('wifi_firmware_package.verify_initramfs'):
            release=boot.stage(**args)
            add.assert_called_once()
            manifest=boot.verify(self.stage/release)
        self.assertEqual(manifest['config_version'],'ram-usb-wifi-fw-v122-laptop-probe-12345678-auto-return')
        self.assertIn('srvros.wifi-discovery5=1',(self.stage/release/'limine.conf').read_text())
        for missing in ('wifi_cal5','wifi_channel_vco5','wifi_vco5','wifi_rf_vga'):
            with self.subTest(missing=missing),self.assertRaises(ValueError):boot.stage(**dict(args,**{missing:False}))
        for extra in ('hold_on_failure','wifi_desktop_trial','wifi_rf_g20','wifi_scan'):
            with self.subTest(extra=extra),self.assertRaises(ValueError):boot.stage(**dict(args,**{extra:True}))

    def test_cal5_profile(self):
        version='ram-usb-wifi-fw-v121-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v121-','v120-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-channel-vco5=1','srvros.wifi-channel-vco5=1 srvros.wifi-cal5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_channel_vco5=True,hold_on_failure=True),dict(haswell_backing_capture=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_cal5=True,**options)

    def test_channel_vco_profile(self):
        version='ram-usb-wifi-fw-v120-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v120-','v119-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-vco5=1','srvros.wifi-vco5=1 srvros.wifi-channel-vco5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_vco5=True,hold_on_failure=True),dict(haswell_backing_capture=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_channel_vco5=True,**options)

    def test_common_vco_profile(self):
        version='ram-usb-wifi-fw-v119-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v119-','v118-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-dac5=1','srvros.wifi-dac5=1 srvros.wifi-vco5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_dac5=True,hold_on_failure=True),dict(haswell_backing_capture=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_vco5=True,**options)

    def test_common_dac_profile(self):
        version='ram-usb-wifi-fw-v118-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v118-','v117-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-trim5-channel=1','srvros.wifi-trim5-channel=1 srvros.wifi-dac5=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_trim5_channel=True,hold_on_failure=True),dict(haswell_backing_capture=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_dac5=True,**options)

    def test_fresh_trim_channel_profile(self):
        version='ram-usb-wifi-fw-v117-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v117-','v116-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-held-channel=1','srvros.wifi-held-channel=1 srvros.wifi-trim5-channel=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_held_channel=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_trim5_channel=True,**options)

    def test_held_channel_profile(self):
        version='ram-usb-wifi-fw-v116-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v116-','v115-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-bbp5-cycle=1','srvros.wifi-bbp5-cycle=1 srvros.wifi-held-channel=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for options in ({},dict(wifi_bbp5_cycle=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_held_channel=True,**options)
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))

    def test_bbp5_cycle_profile(self):
        version='ram-usb-wifi-fw-v115-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v115-','v114-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-pa5-cycle=1','srvros.wifi-pa5-cycle=1 srvros.wifi-bbp5-cycle=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_pa5_cycle=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_bbp5_cycle=True,**options)

    def test_pa5_cycle_profile(self):
        version='ram-usb-wifi-fw-v114-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v114-','v113-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-frontend=1','srvros.wifi-frontend=1 srvros.wifi-pa5-cycle=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_frontend=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_pa5_cycle=True,**options)

    def test_frontend_profile(self):
        version='ram-usb-wifi-fw-v113-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v113-','v112-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-a20-cycle=1','srvros.wifi-a20-cycle=1 srvros.wifi-frontend=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_a20_cycle=True),dict(wifi_a20_cycle=True,wifi_5ghz_channel=True,wifi_5ghz_band=True,wifi_5ghz_prereq=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_frontend=True,**options)

    def test_a20_cycle_profile(self):
        version='ram-usb-wifi-fw-v112-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v112-','v110-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-5ghz-channel=1','srvros.wifi-5ghz-channel=1 srvros.wifi-a20-cycle=1'))
        self.assertNotIn('srvros.wifi-a20-inventory=1',config)
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_5ghz_channel=True),dict(wifi_5ghz_channel=True,wifi_5ghz_band=True,wifi_5ghz_prereq=True,hold_on_failure=True),dict(wifi_5ghz_channel=True,wifi_5ghz_band=True,wifi_5ghz_prereq=True,wifi_a20_inventory=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_a20_cycle=True,**options)

    def test_a20_inventory_profile(self):
        version='ram-usb-wifi-fw-v111-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v111-','v110-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-5ghz-channel=1','srvros.wifi-5ghz-channel=1 srvros.wifi-a20-inventory=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_5ghz_channel=True),dict(wifi_5ghz_channel=True,wifi_5ghz_band=True,wifi_5ghz_prereq=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_a20_inventory=True,**options)

    def test_5ghz_channel_restore_profile(self):
        version='ram-usb-wifi-fw-v110-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v110-','v109-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-5ghz-band=1','srvros.wifi-5ghz-band=1 srvros.wifi-5ghz-channel=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.wifi-band2g=1','srvros.wifi-rf-g20=1','srvros.wifi-rf-trim=1','srvros.wifi-scan=1'):
            self.assertNotIn(token,config)
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_5ghz_band=True),dict(wifi_5ghz_band=True,wifi_5ghz_prereq=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_5ghz_channel=True,**options)

    def test_5ghz_band_restore_profile(self):
        version='ram-usb-wifi-fw-v109-laptop-probe-0e535900-auto-return'
        base=boot.limine_config('0123456789abcdef',version.replace('v109-','v108-'))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertEqual(config,base.replace('srvros.wifi-5ghz-prereq=1','srvros.wifi-5ghz-prereq=1 srvros.wifi-5ghz-band=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for token in ('srvros.wifi-band2g=1','srvros.wifi-rf-g20=1','srvros.wifi-rf-trim=1','srvros.wifi-scan=1'):
            self.assertNotIn(token,config)
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        for options in ({},dict(wifi_5ghz_prereq=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_5ghz_band=True,**options)

    def test_5ghz_prerequisite_profile(self):
        version='ram-usb-wifi-fw-v108-laptop-probe-0e535900-auto-return'
        config=boot.limine_config('0123456789abcdef',version)
        base=boot.limine_config('0123456789abcdef',version.replace('v108-','v69-'))
        self.assertEqual(config,base.replace('srvros.wifi-rf-vga=1','srvros.wifi-rf-vga=1 srvros.wifi-5ghz-prereq=1'))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for forbidden in ('srvros.wifi-band2g=1','srvros.wifi-rf-g20=1','srvros.wifi-rf-trim=1','srvros.wifi-rf-cal=1','srvros.wifi-desktop-trial=1','srvros.wifi-scan=1'):
            self.assertNotIn(forbidden,config)
        for v in (version.removesuffix('-auto-return'),):
            with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',v)
        with self.assertRaises(ValueError):boot.limine_config('0123456789abcdef',version,legacy_wifi_calibration=True)
        for options in ({},dict(wifi_rf_vga=True),dict(wifi_rf_vga=True,wifi_firmware_package=Path('unused'),wifi_rf_g20=True),dict(wifi_rf_vga=True,wifi_firmware_package=Path('unused'),hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_5ghz_prereq=True,**options)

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
        self.pro112_host = self.stack.enter_context(patch.object(boot, "pro112_desktop_host", return_value=False))
        self.pro112_wifi = self.stack.enter_context(patch.object(boot, "pro112_wifi_enabled", return_value=False))
        self.air61_host = self.stack.enter_context(patch.object(boot, "air61_desktop_host", return_value=False))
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

    def test_wifi_channel_observe_profile(self):
        v="ram-usb-wifi-fw-v76-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v76-","v75-"))
        self.assertEqual(config.replace(" srvros.wifi-channel-observe=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_channel_observe=True)

    def test_ehci_split_trial_stages_exact_ram_only_payload(self):
        for name in ("limine-binary/BOOTX64.EFI", "kernel/srvros.elf"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True)
            path.write_bytes(b"fixture")
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""]):
            release = boot.stage(ehci_split_trial=True)
        payload = self.stage / release
        self.assertEqual(boot.verify(payload, release)["config_version"], boot.EHCI_TRIAL_VERSION)
        config = (payload / "limine.conf").read_text()
        self.assertEqual(config, (payload / "loader/limine.conf").read_text())
        self.assertIn(f"cmdline: srvros.storage=ram srvros.ehci=split-trial srvros.ehci-release={release}\n", config)
        self.assertEqual((payload / "initramfs.tar").read_bytes(), bytes(1024))
        with self.assertRaises(ValueError):
            boot.stage(diagnostic=True, ehci_split_trial=True)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""]):
            keyboard = boot.stage(ehci_keyboard_trial=True)
        keyboard_payload = self.stage / keyboard
        self.assertNotEqual(release, keyboard)
        self.assertEqual(boot.verify(keyboard_payload, keyboard)["config_version"], boot.EHCI_KEYBOARD_VERSION)
        self.assertEqual((keyboard_payload / "initramfs.tar").read_bytes(), bytes(1024))
        self.assertIn(f"cmdline: srvros.storage=ram srvros.ehci=keyboard-trial srvros.ehci-release={keyboard}\n",
                      (keyboard_payload / "limine.conf").read_text())
        with self.assertRaises(ValueError):
            boot.stage(ehci_split_trial=True, ehci_keyboard_trial=True)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""]):
            trackpad = boot.stage(ehci_trackpad_trial=True)
        trackpad_payload = self.stage / trackpad
        self.assertNotIn(trackpad, (release, keyboard))
        self.assertEqual(boot.verify(trackpad_payload, trackpad)["config_version"], boot.EHCI_TRACKPAD_VERSION)
        self.assertEqual((trackpad_payload / "initramfs.tar").read_bytes(), bytes(1024))
        self.assertIn(f"cmdline: srvros.storage=ram srvros.ehci=trackpad-trial srvros.ehci-release={trackpad}\n",
                      (trackpad_payload / "limine.conf").read_text())
        with self.assertRaises(ValueError):
            boot.stage(ehci_keyboard_monitor=True, ehci_trackpad_trial=True)

    def test_ehci_ethernet_probe_binds_release_and_workspace(self):
        for name in ("limine-binary/BOOTX64.EFI", "kernel/srvros.elf"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True)
            path.write_bytes(b"fixture")
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""]):
            release = boot.stage(ehci_ethernet_volume="0d9b53a0")
        payload = self.stage / release
        self.assertEqual(boot.verify(payload, release)["config_version"],
                         "ram-usb-v1-macbookpro8-1-ehci-ethernet-log-0d9b53a0")
        self.assertEqual((payload / "initramfs.tar").read_bytes(), bytes(1024))
        self.assertIn(
            f"cmdline: srvros.storage=ram srvros.ehci=ethernet-probe srvros.ehci-release={release} "
            "srvros.ehci-log-volume=0d9b53a0\n", (payload / "limine.conf").read_text())
        with self.assertRaises(ValueError):
            boot.stage(ehci_ethernet_volume="invalid")
        with self.assertRaises(ValueError):
            boot.stage(ehci_ethernet_volume="0d9b53a0", ehci_split_trial=True)
        with self.assertRaises(ValueError):
            boot.stage(ehci_ethernet_dhcp=True)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""]):
            packets = boot.stage(ehci_ethernet_volume="0d9b53a0", ehci_ethernet_dhcp=True)
        self.assertNotEqual(packets, release)
        self.assertEqual(boot.verify(self.stage / packets, packets)["config_version"],
                         "ram-usb-v2-macbookpro8-1-ehci-ethernet-log-0d9b53a0")
        self.assertIn(f"srvros.ehci=ethernet-dhcp srvros.ehci-release={packets}",
                      (self.stage / packets / "limine.conf").read_text())

    def test_ehci_sdxc_modes_have_distinct_release_profiles(self):
        executables = tuple(f"userspace/{Path(member).name}.elf" for member in boot.EHCI_DESKTOP_FILES[:-1])
        for name in ("limine-binary/BOOTX64.EFI", "kernel/srvros.elf", *executables):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"fixture")
        with self.assertRaises(ValueError):
            boot.stage(ehci_sdxc_read=True)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""] * 6):
            probe = boot.stage(ehci_sdxc_volume="0d9b53a0")
            read = boot.stage(ehci_sdxc_volume="0d9b53a0", ehci_sdxc_read=True, ehci_sdxc_run="0123456789abcdef")
            mount = boot.stage(ehci_sdxc_volume="0d9b53a0", ehci_sdxc_mount=True)
            write = boot.stage(ehci_sdxc_volume="0d9b53a0", ehci_sdxc_write=True)
            desktop = boot.stage(ehci_sdxc_volume="0d9b53a0", ehci_sdxc_desktop=True)
            automatic = boot.stage(ehci_sdxc_volume="0d9b53a0", ehci_sdxc_auto=True)
        self.assertEqual(len({probe, read, mount, write, desktop, automatic}), 6)
        for release, mode in ((probe, "sdxc-probe"), (read, "sdxc-read"), (mount, "sdxc-mount"),
                              (write, "sdxc-write"), (desktop, "sdxc-desktop"), (automatic, "sdxc-auto")):
            payload = self.stage / release
            boot.verify(payload, release)
            self.assertIn(f"srvros.ehci={mode} srvros.ehci-release={release} srvros.ehci-log-volume=0d9b53a0",
                          (payload / "limine.conf").read_text())

    def test_ehci_display_probe_binds_release_and_workspace(self):
        for name in ("limine-binary/BOOTX64.EFI", "kernel/srvros.elf"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True)
            path.write_bytes(b"fixture")
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""] * 2):
            release = boot.stage(ehci_display_volume="0d9b53a0")
            repeat = boot.stage(ehci_display_volume="0d9b53a0", ehci_display_run="0123456789abcdef")
        self.assertNotEqual(release, repeat)
        for key in (release, repeat):
            payload = self.stage / key
            version = boot.verify(payload, key)["config_version"]
            self.assertEqual(boot.EHCI_DISPLAY_RE.fullmatch(version)[1], "0d9b53a0")
            self.assertEqual((payload / "initramfs.tar").read_bytes(), bytes(1024))
            config = (payload / "limine.conf").read_text()
            self.assertIn("resolution: 1280x800", config)
            self.assertIn(f"cmdline: srvros.storage=ram srvros.ehci=display-probe srvros.ehci-release={key} "
                          "srvros.ehci-log-volume=0d9b53a0\n", config)
        for member in boot.EHCI_DESKTOP_FILES[:-1]:
            binary = self.root / "build/userspace" / f"{Path(member).name}.elf"
            binary.parent.mkdir(exist_ok=True)
            binary.write_bytes(member.encode())
        for mode in ("own", "flip", "wake", "ring", "present", "motion", "desktop"):
            path = self.root / "build" / f"pro81-{mode}" / "srvros.elf"
            path.parent.mkdir()
            path.write_bytes(mode.encode())
            with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                    side_effect=["test-revision\n", ""]):
                key = boot.stage(ehci_display_volume="0d9b53a0", ehci_display_mode=mode,
                                 ehci_display_run="0123456789abcdef")
            payload = self.stage / key
            version = boot.verify(payload, key)["config_version"]
            self.assertEqual(boot.EHCI_DISPLAY_RE.fullmatch(version)[2], "-" + mode)
            self.assertEqual((payload / "srvros.elf").read_bytes(), mode.encode())
            if mode == "desktop":
                self.assertTrue(version.startswith(boot.EHCI_DISPLAY_DESKTOP_VERSION))
                self.assertIsNone(boot.EHCI_DISPLAY_RE.fullmatch(version.replace("-desktop", "-motion")))
                with patch.object(boot, "PRO81_PRESENT_CHECKLIST", boot.PRO81_PRESENT_V1_CHECKLIST):
                    with self.assertRaisesRegex(ValueError, "Missing EHCI desktop checklist"):
                        boot.verify(payload, key)
                with tarfile.open(payload / "initramfs.tar") as archive:
                    self.assertEqual(tuple(archive.getnames()), boot.EHCI_DESKTOP_FILES)
                    for member in boot.EHCI_DESKTOP_FILES[:-1]:
                        self.assertEqual(archive.extractfile(member).read(), member.encode())
                    self.assertEqual(archive.extractfile(boot.EHCI_DESKTOP_FILES[-1]).read(),
                                     boot.PRO81_PRESENT_CHECKLIST)
            else:
                self.assertEqual((payload / "initramfs.tar").read_bytes(), boot.EHCI_TRIAL_INITRAMFS)
            self.assertIn(f"srvros.ehci=display-{mode} srvros.ehci-release={key} ",
                          (payload / "limine.conf").read_text())
        volume = self.root / "build/pro81-regular/srvros.exfat"
        volume.parent.mkdir()
        with volume.open("wb") as f:
            f.truncate(40 * 1024**2)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\\n", ""]):
            key = boot.stage(ehci_display_volume="0d9b53a0", ehci_display_mode="regular")
        payload = self.stage / key
        version = boot.verify(payload, key)["config_version"]
        self.assertEqual(boot.EHCI_DISPLAY_RE.fullmatch(version)[2], "-regular")
        self.assertIsNone(boot.EHCI_DISPLAY_RE.fullmatch(version.replace("v2-", "v1-")))
        self.assertEqual((payload / "srvros.elf").read_bytes(), (self.root / "build/kernel/srvros.elf").read_bytes())
        self.assertIn(f"srvros.ehci=display-regular srvros.ehci-release={key} ", (payload / "limine.conf").read_text())
        for args in (dict(ehci_display_mode="flip"), dict(ehci_display_mode="unknown"),
                     dict(ehci_display_volume="invalid"), dict(ehci_display_run="0123456789abcdef"),
                     dict(ehci_display_volume="0d9b53a0", ehci_display_run="bad"),
                     dict(ehci_display_volume="0d9b53a0", ehci_lid_volume="0d9b53a0")):
            with self.assertRaises(ValueError):
                boot.stage(**args)

    def test_ehci_lid_probe_binds_release_and_workspace(self):
        for name in ("limine-binary/BOOTX64.EFI", "kernel/srvros.elf"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True)
            path.write_bytes(b"fixture")
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""]):
            release = boot.stage(ehci_lid_volume="0d9b53a0")
        payload = self.stage / release
        self.assertEqual(boot.verify(payload, release)["config_version"],
                         boot.EHCI_LID_VERSION + "0d9b53a0")
        self.assertEqual((payload / "initramfs.tar").read_bytes(), bytes(1024))
        self.assertIn(
            f"cmdline: srvros.storage=ram srvros.ehci=lid-probe srvros.ehci-release={release} "
            "srvros.ehci-log-volume=0d9b53a0\n", (payload / "limine.conf").read_text())
        with self.assertRaises(ValueError):
            boot.stage(ehci_lid_volume="invalid")
        with self.assertRaises(ValueError):
            boot.stage(ehci_lid_volume="0d9b53a0", ehci_split_trial=True)
        with self.assertRaises(ValueError):
            boot.stage(ehci_lid_run="0123456789abcdef")
        with self.assertRaises(ValueError):
            boot.stage(ehci_lid_volume="0d9b53a0", ehci_lid_run="invalid")
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""]):
            repeated = boot.stage(ehci_lid_volume="0d9b53a0", ehci_lid_run="0123456789abcdef")
        self.assertNotEqual(repeated, release)
        self.assertEqual(boot.verify(self.stage / repeated, repeated)["config_version"],
                         boot.EHCI_LID_VERSION + "0d9b53a0-run-0123456789abcdef")
        with self.assertRaises(ValueError):
            boot.stage(ehci_lid_s3=True)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""]):
            preflight = boot.stage(ehci_lid_volume="0d9b53a0", ehci_lid_s3=True)
        self.assertNotEqual(preflight, release)
        self.assertEqual(boot.verify(self.stage / preflight, preflight)["config_version"],
                         boot.EHCI_LID_VERSION + "0d9b53a0-s3")
        self.assertIn(f"srvros.ehci=s3-preflight srvros.ehci-release={preflight}",
                      (self.stage / preflight / "limine.conf").read_text())
        with self.assertRaises(ValueError):
            boot.stage(ehci_lid_sleep=True)
        with self.assertRaises(ValueError):
            boot.stage(ehci_lid_volume="0d9b53a0", ehci_lid_s3=True, ehci_lid_sleep=True)
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""]):
            sleep = boot.stage(ehci_lid_volume="0d9b53a0", ehci_lid_sleep=True)
        self.assertNotIn(sleep, (release, preflight))
        self.assertEqual(boot.verify(self.stage / sleep, sleep)["config_version"],
                         boot.EHCI_LID_VERSION + "0d9b53a0-sleep")
        self.assertIn(f"srvros.ehci=s3-lid-sleep srvros.ehci-release={sleep}",
                      (self.stage / sleep / "limine.conf").read_text())

    def test_ehci_bcm4331_probe_binds_release_and_workspace(self):
        for name in ("limine-binary/BOOTX64.EFI", "kernel/srvros.elf"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True)
            path.write_bytes(b"fixture")
        with patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output",
                side_effect=["test-revision\n", ""]):
            release = boot.stage(ehci_bcm4331_volume="0d9b53a0")
        payload = self.stage / release
        self.assertEqual(boot.verify(payload, release)["config_version"],
                         "ram-usb-v1-macbookpro8-1-ehci-wifi4331-log-0d9b53a0")
        self.assertEqual((payload / "initramfs.tar").read_bytes(), bytes(1024))
        self.assertIn(f"srvros.ehci=wifi4331-probe srvros.ehci-release={release} srvros.ehci-log-volume=0d9b53a0",
                      (payload / "limine.conf").read_text())
        with self.assertRaises(ValueError):
            boot.stage(ehci_bcm4331_volume="0d9b53a0", ehci_ethernet_volume="0d9b53a0")
        with self.assertRaises(ValueError):
            boot.stage(ehci_bcm4331_firmware=True)
        firmware = self.root / "microcode.fw"
        firmware.write_bytes(bytes(43224))
        with patch.object(boot, "BCM4331_UCODE_SOURCE", firmware), self.assertRaisesRegex(ValueError, "microcode differs"):
            boot.stage(ehci_bcm4331_volume="0d9b53a0", ehci_bcm4331_firmware=True)
        with patch.object(boot, "BCM4331_UCODE_SOURCE", firmware), patch.object(boot, "BCM4331_UCODE_SHA256", boot.digest(firmware)), \
                patch.object(boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output", side_effect=["test-revision\n", ""]):
            candidate = boot.stage(ehci_bcm4331_volume="0d9b53a0", ehci_bcm4331_firmware=True)
            self.assertNotEqual(candidate, release)
            self.assertIn(f"srvros.ehci=wifi4331-firmware srvros.ehci-release={candidate}",
                          (self.stage / candidate / "limine.conf").read_text())
            boot.verify(self.stage / candidate, candidate)

    def test_bcm4331_dhcp_private_archive(self):
        import io
        import tarfile

        from bcm4331_station_key import ARCHIVE_NAME
        from wifi_wpa5_credentials import MAGIC

        for name in ("limine-binary/BOOTX64.EFI", "kernel/srvros.elf"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True)
            path.write_bytes(b"fixture")
        firmware = self.root / "ucode29.fw"
        firmware.write_bytes(bytes(43224))
        profile = self.root / "station.bin"
        profile.write_bytes(b"station fixture")
        key = self.root / "station.key"
        key.write_bytes(MAGIC + b"\x09" + b"Demers2.4".ljust(32, b"\0") + bytes(range(64)))
        key.chmod(0o600)
        assets = {"firmware/bcm4331-station.bin": (profile.stat().st_size, boot.digest(profile), None)}
        with tarfile.open(self.root / "build/initramfs.tar", "w") as image:
            item = tarfile.TarInfo("./srvros.exfat")
            item.size = len(b"fixture")
            image.addfile(item, io.BytesIO(b"fixture"))
        userspace = self.root / "build/userspace"
        userspace.mkdir()
        for member in boot.EHCI_DESKTOP_FILES[:-1]:
            (userspace / (Path(member).name + ".elf")).write_bytes(b"fixture")
        with patch.object(boot, "ROOT", self.root), patch.object(boot, "BCM4331_UCODE_SOURCE", firmware), \
                patch.object(boot, "BCM4331_UCODE_SHA256", boot.digest(firmware)), patch.object(boot, "BCM4331_STATION_ASSETS", assets), \
                patch.object(boot.subprocess, "check_output", side_effect=["fixture-revision\n", ""] * 4):
            release = boot.stage(ehci_bcm4331_volume="0d9b53a0", ehci_bcm4331_firmware=True,
                                 ehci_bcm4331_profile=profile, ehci_bcm4331_station=True, ehci_bcm4331_station_key=key)
            payload = self.stage / release
            self.assertIn("srvros.ehci=wifi4331-dhcp", (payload / "limine.conf").read_text())
            boot.verify(payload, release)
            with tarfile.open(payload / "initramfs.tar") as archive:
                self.assertEqual(archive.getmember(ARCHIVE_NAME).mode, 0o600)
            self.assertEqual((payload / "initramfs.tar").stat().st_mode & 0o777, 0o600)
            reconnect = boot.stage(ehci_bcm4331_volume="0d9b53a0", ehci_bcm4331_firmware=True,
                                   ehci_bcm4331_profile=profile, ehci_bcm4331_station=True,
                                   ehci_bcm4331_station_key=key, ehci_bcm4331_reconnect=True)
            self.assertNotEqual(reconnect, release)
            self.assertIn("srvros.ehci=wifi4331-reconnect", (self.stage / reconnect / "limine.conf").read_text())
            self.assertTrue(boot.verify(self.stage / reconnect, reconnect)["config_version"].startswith(boot.EHCI_BCM4331_RECONNECT))
            ordinary = boot.stage(pro81_wifi_desktop=True, ehci_bcm4331_profile=profile, ehci_bcm4331_station_key=key)
            payload = self.stage / ordinary
            self.assertEqual(boot.verify(payload, ordinary)["config_version"], boot.PRO81_WIFI_DESKTOP_VERSION)
            self.assertIn("cmdline: srvros.storage=ram srvros.ehci=trackpad\n", (payload / "limine.conf").read_text())
            with tarfile.open(payload / "initramfs.tar") as archive:
                self.assertEqual(archive.extractfile("./srvros.exfat").read(), b"fixture")
                self.assertEqual(archive.getmember(ARCHIVE_NAME).mode, 0o600)
            self.assertEqual((payload / "initramfs.tar").stat().st_mode & 0o777, 0o600)
            lid = boot.stage(ehci_lid_volume="0d9b53a0", ehci_lid_wifi=True,
                             ehci_bcm4331_profile=profile, ehci_bcm4331_station_key=key)
            payload = self.stage / lid
            verified = boot.verify(payload, lid)["config_version"]
            self.assertEqual(verified, boot.EHCI_LID_VERSION + "0d9b53a0-regular-wifi-settings")
            self.assertIn("srvros.ehci=trackpad srvros.pro81-wifi-resume-check=1", (payload / "limine.conf").read_text())
            self.assertIn("srvros.ehci=s3-regular-wifi", boot.limine_config(lid, verified.removesuffix("-settings")))
        with self.assertRaisesRegex(ValueError, "station key requires the station trial"):
            boot.stage(ehci_bcm4331_station_key=key)

    def test_wifi_channel_state_profile(self):
        v="ram-usb-wifi-fw-v75-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v75-","v74-"))
        self.assertEqual(config.replace(" srvros.wifi-channel-state=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_channel_state=True)

    def test_wifi_path_profile(self):
        v="ram-usb-wifi-fw-v74-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v74-","v73-"))
        self.assertEqual(config.replace(" srvros.wifi-path=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_path=True)

    def test_wifi_scan_profile(self):
        v="ram-usb-wifi-fw-v100-laptop-probe-01234567-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-scan=1",""),boot.limine_config("0123456789abcdef",v.replace("v100-","v99-")))
        with self.assertRaises(ValueError):boot.stage(wifi_scan=True)
        with self.assertRaises(ValueError):boot.stage(wifi_scan=True,wifi_channel_receive=True,hold_on_failure=True)

    def test_wifi_channel_receive_profile(self):
        v="ram-usb-wifi-fw-v99-laptop-probe-01234567-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-channel-receive=1",""),boot.limine_config("0123456789abcdef",v.replace("v99-","v98-")))
        with self.assertRaises(ValueError):boot.stage(wifi_channel_receive=True)
        with self.assertRaises(ValueError):boot.stage(wifi_channel_receive=True,wifi_channel_tune=True,hold_on_failure=True)

    def test_wifi_channel_tune_profile(self):
        v="ram-usb-wifi-fw-v98-laptop-probe-01234567-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-channel-tune=1",""),boot.limine_config("0123456789abcdef",v.replace("v98-","v96-")))
        with self.assertRaises(ValueError):boot.stage(wifi_channel_tune=True)
        with self.assertRaises(ValueError):boot.stage(wifi_channel_tune=True,wifi_discovery=True,hold_on_failure=True)
        with self.assertRaises(ValueError):boot.stage(wifi_channel_tune=True,wifi_discovery=True,wifi_channel_preview=True)

    def test_wifi_channel_preview_profile(self):
        v="ram-usb-wifi-fw-v97-laptop-probe-01234567-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-channel-preview=1",""),boot.limine_config("0123456789abcdef",v.replace("v97-","v96-")))
        with self.assertRaises(ValueError):boot.stage(wifi_channel_preview=True)
        with self.assertRaises(ValueError):boot.stage(wifi_channel_preview=True,wifi_discovery=True)
        with self.assertRaises(ValueError):boot.stage(wifi_channel_preview=True,wifi_discovery=True,wifi_window_long=True,hold_on_failure=True)

    def test_wifi_discovery_profile(self):
        v="ram-usb-wifi-fw-v96-laptop-probe-01234567-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-discovery=1",""),boot.limine_config("0123456789abcdef",v.replace("v96-","v95-")))
        with self.assertRaises(ValueError):boot.stage(wifi_discovery=True)
        with self.assertRaises(ValueError):boot.stage(wifi_discovery=True,wifi_window_long=True)
        with self.assertRaises(ValueError):boot.stage(wifi_discovery=True,wifi_window_long=True,wifi_window=True,wifi_poweron=True,hold_on_failure=True)

    def test_wifi_window_long_profile(self):
        v="ram-usb-wifi-fw-v95-laptop-probe-01234567-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-window-long=1",""),boot.limine_config("0123456789abcdef",v.replace("v95-","v94-")))
        with self.assertRaises(ValueError):boot.stage(wifi_window_long=True)
        with self.assertRaises(ValueError):boot.stage(wifi_window_long=True,wifi_window=True)

    def test_wifi_window_profile(self):
        v="ram-usb-wifi-fw-v94-laptop-probe-01234567-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-window=1",""),boot.limine_config("0123456789abcdef",v.replace("v94-","v92-")))
        with self.assertRaises(ValueError):boot.stage(wifi_window=True)
        with self.assertRaises(ValueError):boot.stage(wifi_window=True,wifi_poweron=True,wifi_passive=True)

    def test_wifi_passive_profile(self):
        v="ram-usb-wifi-fw-v93-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-passive=1",""),boot.limine_config("0123456789abcdef",v.replace("v93-","v92-")))
        with self.assertRaises(ValueError):boot.stage(wifi_passive=True)

    def test_wifi_poweron_profile(self):
        v="ram-usb-wifi-fw-v92-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-poweron=1",""),boot.limine_config("0123456789abcdef",v.replace("v92-","v91-")))
        with self.assertRaises(ValueError):boot.stage(wifi_poweron=True)

    def test_wifi_cal_probe_profile(self):
        v="ram-usb-wifi-fw-v91-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-cal-probe=1",""),boot.limine_config("0123456789abcdef",v.replace("v91-","v90-")))
        with self.assertRaises(ValueError):boot.stage(wifi_cal_probe=True)

    def test_wifi_mac_cycle_profile(self):
        v="ram-usb-wifi-fw-v90-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-mac-cycle=1",""),boot.limine_config("0123456789abcdef",v.replace("v90-","v89-")))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_cycle=True)
        import ast
        tree=ast.parse(Path(__file__).with_name("hardware_boot_smoke.py").read_text())
        node=next(n for n in ast.walk(tree) if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id=="wifi_firmware" for t in n.targets))
        code=compile(ast.Expression(node.value),"<actual smoke profile>","eval")
        for version,expected in [(89,True),(90,True),(91,True),(92,True),(93,True),(94,True),(95,True),(96,True),(97,True),(98,True),(99,True),(100,True),(101,True),(102,True),(103,False)]:
            self.assertEqual(eval(code,{"probe":True,"manifest":{"config_version":f"ram-usb-wifi-fw-v{version}-laptop-probe-0e535900-auto-return"}}),expected)


    def test_merged_mwait_recipes(self):
        for kind,token in (("mwait","mwait-wakeup-test"),("mwait-c3","mwait-c3-test")):
            version=f"ram-usb-v1-{kind}-laptop-probe-0e535900-auto-return"
            config=boot.limine_config("0123456789abcdef",version)
            self.assertIn("srvros.idle="+token,config)
            self.assertIn("srvros.capture=cpu-load",config)
            self.assertNotIn("srvros.wifi-",config)
        for options in (dict(mwait_deep_test=True),dict(cpu_load_capture=True,mwait_deep_test=True,mwait_wakeup_test=True),dict(cpu_load_capture=True,wifi_scan_batch=True,wifi_scan_retry=True,mwait_deep_test=True)):
            with self.assertRaises(ValueError):boot.stage(**options)

    def test_netgear_station_refuses_public_esp_before_install(self):
        self.esp.chmod(0o755)
        release = "0123456789abcdef"
        manifest = {"config_version": "ram-usb-rtl8822bu-v6-laptop-probe-12345678-auto-return"}
        with patch.object(boot, "verify", return_value=manifest), patch.object(boot, "host_uuid") as host:
            with self.assertRaisesRegex(ValueError, "Netgear WPA2 profile requires a root-only EFI mount"):
                boot.install(release)
            host.assert_not_called()
        self.assertFalse(self.base.exists())

    def test_captured_5ghz_adapter_refuses_2ghz_install(self):
        good=self.payload('accepted');boot.install(good)
        before={p:p.read_bytes() for p in [self.snippet,self.cfg,self.base/'state.json']}
        for version in [82,93,106,107]:
            v=f'ram-usb-wifi-fw-v{version}-laptop-probe-0e535900-auto-return'
            release=self.payload(f'offline-{version}',v)
            path=self.stage/release/'manifest.json';manifest=json.loads(path.read_text());manifest['config_version']=v;path.write_text(json.dumps(manifest))
            # The payload helper supplies placeholder tar bytes; firmware
            # archive validation has its own suite. Keep real hash/config and
            # band-policy validation, and forbid reaching host interaction.
            with patch('wifi_firmware_package.verify_initramfs',return_value={}):
                self.assertEqual(boot.verify(self.stage/release)['config_version'],v)
                with patch.object(boot,'host_uuid',side_effect=AssertionError('Must refuse before host interaction')):
                    with self.assertRaisesRegex(ValueError,'5GHz-only'):boot.install(release)
            self.assertFalse((self.base/release).exists())
            self.assertEqual({p:p.read_bytes() for p in before},before)

    def test_wifi_channel_diagnosis_profile(self):
        v="ram-usb-wifi-fw-v107-laptop-probe-0e535900-auto-return"
        c=boot.limine_config("0123456789abcdef",v)
        self.assertEqual(c.replace(" srvros.wifi-channel-diagnosis=1",""),boot.limine_config("0123456789abcdef",v.replace("v107-","v106-")))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v))
        for opts in [{},{"wifi_desktop_empty":True,"hold_on_failure":True}]:
            with self.assertRaises(ValueError):boot.stage(wifi_channel_diagnosis=True,**opts)
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",v.removesuffix("-auto-return"))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",v,legacy_wifi_calibration=True)

    def test_wifi_desktop_empty_profile(self):
        version="ram-usb-wifi-fw-v106-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",version)
        self.assertEqual(config.replace(" srvros.wifi-desktop-empty=1",""),boot.limine_config("0123456789abcdef",version.replace("v106-","v105-")))
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        for opts in [{},{"wifi_desktop_input":True,"hold_on_failure":True}]:
            with self.assertRaises(ValueError):boot.stage(wifi_desktop_empty=True,**opts)
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version.replace("-auto-return",""))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version,legacy_wifi_calibration=True)

    def test_wifi_desktop_input_profile(self):
        version="ram-usb-wifi-fw-v105-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",version)
        self.assertEqual(config.count("srvros.trackpad=gestures"),1)
        self.assertEqual(config.replace(" srvros.trackpad=gestures",""),boot.limine_config("0123456789abcdef",version.replace("v105-","v104-")))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version.removesuffix("-auto-return"))
        for opts in ({},dict(wifi_log_isolation=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_desktop_input=True,**opts)

    def test_wifi_log_isolation_profile(self):
        version="ram-usb-wifi-fw-v104-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",version)
        self.assertEqual(config.replace(" srvros.wifi-log-isolation=1",""),boot.limine_config("0123456789abcdef",version.replace("v104-","v103-")))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version.removesuffix("-auto-return"))
        for opts in ({},dict(wifi_desktop_trial=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_log_isolation=True,**opts)

    def test_wifi_desktop_trial_profile(self):
        parent="ram-usb-wifi-fw-v102-laptop-probe-0e535900-auto-return"
        version="ram-usb-wifi-fw-v103-laptop-probe-0e535900-auto-return"
        a=boot.limine_config("0123456789abcdef",version)
        self.assertEqual(a.replace(" srvros.wifi-desktop-trial=1",""),boot.limine_config("0123456789abcdef",parent))
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",version.removesuffix("-auto-return"))
        for opts in ({},dict(wifi_scan_batch=True,hold_on_failure=True)):
            with self.assertRaises(ValueError):boot.stage(wifi_desktop_trial=True,**opts)

    def test_wifi_scan_batch_profile(self):
        v="ram-usb-wifi-fw-v102-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-scan-batch=1",""),boot.limine_config("0123456789abcdef",v.replace("v102-","v101-")))
        with self.assertRaises(ValueError):boot.stage(wifi_scan_batch=True)
        with self.assertRaises(ValueError):boot.stage(wifi_scan_retry=True,wifi_scan_batch=True,hold_on_failure=True)
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",v.removesuffix("-auto-return"))

    def test_wifi_scan_retry_profile(self):
        v="ram-usb-wifi-fw-v101-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-scan-retry=1",""),boot.limine_config("0123456789abcdef",v.replace("v101-","v100-")))
        with self.assertRaises(ValueError):boot.stage(wifi_scan_retry=True)
        with self.assertRaises(ValueError):boot.stage(wifi_scan=True,wifi_scan_retry=True,hold_on_failure=True)
        with self.assertRaises(ValueError):boot.limine_config("0123456789abcdef",v.removesuffix("-auto-return"))

    def test_wifi_rx_lifecycle_profile(self):
        v="ram-usb-wifi-fw-v89-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-rx-lifecycle=1",""),boot.limine_config("0123456789abcdef",v.replace("v89-","v88-")))
        with self.assertRaises(ValueError):boot.stage(wifi_rx_lifecycle=True)

    def test_wifi_agc_state_profile(self):
        v="ram-usb-wifi-fw-v88-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-agc-state=1",""),boot.limine_config("0123456789abcdef",v.replace("v88-","v87-")))
        with self.assertRaises(ValueError):boot.stage(wifi_agc_state=True)

    def test_wifi_post_vco_profile(self):
        v="ram-usb-wifi-fw-v87-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-post-vco=1",""),boot.limine_config("0123456789abcdef",v.replace("v87-","v86-")))
        with self.assertRaises(ValueError):boot.stage(wifi_post_vco=True)

    def test_wifi_channel_bbp_profile(self):
        v="ram-usb-wifi-fw-v86-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-channel-bbp=1",""),boot.limine_config("0123456789abcdef",v.replace("v86-","v85-")))
        with self.assertRaises(ValueError):boot.stage(wifi_channel_bbp=True)

    def test_wifi_gain_profile(self):
        v="ram-usb-wifi-fw-v85-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-gain=1",""),boot.limine_config("0123456789abcdef",v.replace("v85-","v84-")))
        with self.assertRaises(ValueError):boot.stage(wifi_gain=True)

    def test_wifi_post_profile(self):
        v="ram-usb-wifi-fw-v84-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-post=1",""),boot.limine_config("0123456789abcdef",v.replace("v84-","v83-")))
        with self.assertRaises(ValueError):boot.stage(wifi_post=True)

    def test_wifi_synth1_profile(self):
        v="ram-usb-wifi-fw-v83-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-synth1=1",""),boot.limine_config("0123456789abcdef",v.replace("v83-","v82-")))
        with self.assertRaises(ValueError):boot.stage(wifi_synth1=True)

    def test_wifi_band2g_profile(self):
        v="ram-usb-wifi-fw-v82-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-band2g=1",""),boot.limine_config("0123456789abcdef",v.replace("v82-","v81-")))
        with self.assertRaises(ValueError):boot.stage(wifi_band2g=True)

    def test_wifi_channel_probe_profile(self):
        v="ram-usb-wifi-fw-v81-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-channel-probe=1",""),boot.limine_config("0123456789abcdef",v.replace("v81-","v80-")))
        with self.assertRaises(ValueError):boot.stage(wifi_channel_probe=True)

    def test_wifi_bbp20_profile(self):
        v="ram-usb-wifi-fw-v80-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-bbp20=1",""),boot.limine_config("0123456789abcdef",v.replace("v80-","v79-")))
        with self.assertRaises(ValueError):boot.stage(wifi_bbp20=True)

    def test_wifi_bw_observe_profile(self):
        v="ram-usb-wifi-fw-v79-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-bw-observe=1",""),boot.limine_config("0123456789abcdef",v.replace("v79-","v78-")))
        with self.assertRaises(ValueError):boot.stage(wifi_bw_observe=True)

    def test_wifi_usb_cycle_profile(self):
        v="ram-usb-wifi-fw-v78-laptop-probe-0e535900-auto-return"
        self.assertEqual(boot.limine_config("0123456789abcdef",v).replace(" srvros.wifi-usb-cycle=1",""),boot.limine_config("0123456789abcdef",v.replace("v78-","v77-")))
        with self.assertRaises(ValueError):boot.stage(wifi_usb_cycle=True)

    def test_wifi_vco_ready_profile(self):
        v="ram-usb-wifi-fw-v77-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        self.assertEqual(config.replace(" srvros.wifi-vco-ready=1",""),boot.limine_config("0123456789abcdef",v.replace("v77-","v76-")))
        with self.assertRaises(ValueError):boot.stage(wifi_vco_ready=True)

    def test_wifi_rf_wait_profile(self):
        v="ram-usb-wifi-fw-v73-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v73-","v72-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-wait=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_wait=True)

    def test_wifi_rf_cal_profile(self):
        v="ram-usb-wifi-fw-v72-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v72-","v71-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-cal=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_cal=True)

    def test_wifi_rf_trim_profile(self):
        v="ram-usb-wifi-fw-v71-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v71-","v70-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-trim=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_trim=True)

    def test_wifi_rf_g20_profile(self):
        v="ram-usb-wifi-fw-v70-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v70-","v69-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-g20=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_g20=True)

    def test_wifi_rf_vga_profile(self):
        v="ram-usb-wifi-fw-v69-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v69-","v68-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-vga=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_vga=True)

    def test_wifi_rf_bank6_profile(self):
        v="ram-usb-wifi-fw-v68-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v68-","v67-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-bank6=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_bank6=True)

    def test_wifi_rf_bank5_profile(self):
        v="ram-usb-wifi-fw-v67-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v67-","v66-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-bank5=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_bank5=True)

    def test_wifi_rf_table_profile(self):
        v="ram-usb-wifi-fw-v66-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        previous=boot.limine_config("0123456789abcdef",v.replace("v66-","v60-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-table=1",""),previous)
        for token in ("central","six","csr","write","state"):
            self.assertNotIn("srvros.wifi-rf-"+token+"=1",config)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_table=True)
        for name in ("central","six","csr","write","state"):
            with self.assertRaises(ValueError):boot.stage(wifi_rf_table=True,wifi_rf_probe=True,**{"wifi_rf_"+name:True})

    def test_wifi_rf_state_profile(self):
        v="ram-usb-wifi-fw-v65-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        self.assertIn("srvros.wifi-rf-state=1",config)
        previous=boot.limine_config("0123456789abcdef",v.replace("v65-","v64-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-state=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_state=True)

    def test_wifi_rf_write_profile(self):
        v="ram-usb-wifi-fw-v64-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        self.assertIn("srvros.wifi-rf-write=1",config)
        previous=boot.limine_config("0123456789abcdef",v.replace("v64-","v63-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-write=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_write=True)

    def test_wifi_rf_csr_profile(self):
        v="ram-usb-wifi-fw-v63-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        self.assertIn("srvros.wifi-rf-csr=1",config)
        previous=boot.limine_config("0123456789abcdef",v.replace("v63-","v62-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-csr=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_csr=True)

    def test_wifi_rf_six_profile(self):
        v="ram-usb-wifi-fw-v62-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        self.assertIn("srvros.wifi-rf-six=1",config)
        previous=boot.limine_config("0123456789abcdef",v.replace("v62-","v61-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-six=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_six=True)

    def test_wifi_rf_central_profile(self):
        v="ram-usb-wifi-fw-v61-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        self.assertIn("srvros.wifi-rf-central=1",config)
        previous=boot.limine_config("0123456789abcdef",v.replace("v61-","v60-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-central=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_central=True)

    def test_wifi_rf_probe_profile(self):
        v="ram-usb-wifi-fw-v60-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        self.assertIn("srvros.wifi-rf-probe=1",config)
        previous=boot.limine_config("0123456789abcdef",v.replace("v60-","v59-"))
        self.assertEqual(config.replace(" srvros.wifi-rf-probe=1",""),previous)
        with self.assertRaises(ValueError):boot.stage(wifi_rf_probe=True)

    def test_wifi_ant_init_profile(self):
        v="ram-usb-wifi-fw-v59-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        self.assertIn("srvros.wifi-ant-init=1",config)
        self.assertIn("srvros.wifi-ant-snapshot=1",config)
        self.assertNotIn("srvros.wifi-ant-init=1",boot.limine_config("0123456789abcdef",v.replace("v59-","v58-")))
        with self.assertRaises(ValueError):boot.stage(wifi_ant_init=True)

    def test_wifi_ant_snapshot_profile(self):
        v="ram-usb-wifi-fw-v58-laptop-probe-0e535900-auto-return"
        config=boot.limine_config("0123456789abcdef",v)
        self.assertIn("srvros.wifi-ant-snapshot=1",config)
        self.assertIn("srvros.wifi-mac-board=1",config)
        self.assertNotIn("srvros.wifi-ant-snapshot=1",boot.limine_config("0123456789abcdef",v.replace("v58-","v57-")))
        with self.assertRaises(ValueError):boot.stage(wifi_ant_snapshot=True)

    def test_v43_collision_exact_legacy_variants(self):
        version='ram-usb-v43-laptop-probe-37d8c5d0-auto-return'
        release=self.payload('legacy',version);directory=self.stage/release
        path=directory/'manifest.json';manifest=json.loads(path.read_text());manifest['config_version']=version
        for legacy in (False,True):
            config=boot.limine_config(release,version,legacy_wifi_calibration=legacy)
            for name in ('limine.conf','loader/limine.conf'):
                (directory/name).write_text(config);manifest['sha256'][name]=boot.digest(directory/name)
            path.write_text(json.dumps(manifest));self.assertEqual(boot.verify(directory)['release'],release)
        # Hash-consistent mixed copies and an unrecognized command remain invalid.
        for config in (boot.limine_config(release,version),config+'unexpected\n'):
            (directory/'loader/limine.conf').write_text(config)
            manifest['sha256']['loader/limine.conf']=boot.digest(directory/'loader/limine.conf')
            path.write_text(json.dumps(manifest))
            with self.assertRaises(ValueError):boot.verify(directory)

    def test_v44_collision_exact_legacy_variants(self):
        version='ram-usb-v44-laptop-probe-37d8c5d0-auto-return'
        release=self.payload('legacy',version);directory=self.stage/release
        path=directory/'manifest.json';manifest=json.loads(path.read_text());manifest['config_version']=version
        for legacy in (False,True):
            config=boot.limine_config(release,version,legacy_wifi_calibration=legacy)
            for name in ('limine.conf','loader/limine.conf'):
                (directory/name).write_text(config);manifest['sha256'][name]=boot.digest(directory/name)
            path.write_text(json.dumps(manifest));self.assertEqual(boot.verify(directory)['release'],release)
        # Hash-consistent mixed copies and an unrecognized command remain invalid.
        for config in (boot.limine_config(release,version),config+'unexpected\n'):
            (directory/'loader/limine.conf').write_text(config)
            manifest['sha256']['loader/limine.conf']=boot.digest(directory/'loader/limine.conf')
            path.write_text(json.dumps(manifest))
            with self.assertRaises(ValueError):boot.verify(directory)

    def test_smoke_resolves_release_before_verification(self):
        import hardware_boot_smoke as smoke
        selected = self.payload("selected")
        latest = self.payload("latest")
        for options, expected in ((["--console-check"], latest),
                                  (["--console-check", "--release", selected], selected),
                                  (["--ehci-probe", "--release", selected], selected)):
            argv = ["smoke", "--output-dir", str(self.root / "logs"), *options]
            with self.subTest(options=options), patch.object(smoke.sys, "argv", argv), \
                    patch.object(boot, "verify", side_effect=RuntimeError("reached verification")) as verify:
                with self.assertRaisesRegex(RuntimeError, "reached verification"):
                    smoke.main()
                verify.assert_called_once_with(self.stage / expected, expected)
                self.assertEqual((self.stage / "latest").read_text(), latest)
        argv = ["smoke", "--output-dir", str(self.root / "logs"), "--release", "../bad"]
        with patch.object(smoke.sys, "argv", argv), patch.object(boot, "verify") as verify, \
                contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as error:
            smoke.main()
        self.assertEqual(error.exception.code, 2)
        verify.assert_not_called()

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

    def test_basic_telemetry_profile(self):
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',desktop_basic=True,desktop_sensors=True)
        version='ram-usb-v1-telemetry-desktop-6ada85bb'
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        basic=boot.limine_config(release,'ram-usb-v53-desktop-6ada85bb')
        self.assertEqual(boot.limine_config(release,version),
                         basic.replace('srvros.desktop-release='+release,
                                       'srvros.desktop-release='+release+' srvros.sensors=cpu srvros.smc=read-only'))
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',desktop_sensors=True)

    def test_basic_pro121_display(self):
        for conflict in ('pro121_wifi_engines','pro121_wifi_start','desktop_audio','pro121_audio'):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',pro121_display=True,**{conflict:True})
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with tarfile.open(self.root/'build/initramfs.tar', 'w'):
            pass
        with patch.object(boot,'ROOT',self.root), patch.object(
                boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_display=True)
            version='ram-usb-v1-pro121-display-desktop-6ada85bb'
            self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
            cmd=boot.limine_config(release,version)
            self.assertIn('srvros.storage=ram',cmd)
            self.assertIn('srvros.bcm43602=inventory srvros.bcm43602-dma=engines srvros.pro121-display=observe',cmd)
            self.assertNotIn('srvros.bcm43602-fw=',cmd)
            self.assertNotIn('srvros.capture=',cmd)

    def test_pro121_auto(self):
        for extra in ('pro121_wake','pro121_private','pro121_wifi_start','pro121_audio','desktop_audio',
                      'air71_cpu_wake','air72_peer_idle','air_bcm4360','ap_platform_audit'):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='8adf57e0',pro121_auto=True,**{extra:True})
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',pro121_auto=True)
        for name in ('limine-binary/BOOTX64.EFI','pro121-auto/srvros.elf','pro121-auto/initramfs.tar'):
            path=self.root/'build'/name
            path.parent.mkdir(parents=True,exist_ok=True)
            path.write_text('pro121-traffic: passes= pro121-cycle: USB clean' if name.endswith('.elf') else name)
        with tarfile.open(self.root/'build/pro121-auto/initramfs.tar', 'w') as image:
            for name in ('./init','./srvros.exfat'):
                image.addfile(tarfile.TarInfo(name))
        with patch.object(boot,'ROOT',self.root), patch.object(
                boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='8adf57e0',pro121_auto=True)
            with patch.object(boot,'PRO121_WAKE_LOADER',boot.digest(self.root/'build/limine-binary/BOOTX64.EFI')):
                r=boot.stage(desktop_volume='8adf57e0',pro121_auto=True)
                v=boot.verify(self.stage/r)['config_version']
                self.assertEqual(v,'ram-usb-v1-pro121-auto-desktop-8adf57e0')
                manual=boot.limine_config(r,v.replace('-auto-', '-wake-'))
                self.assertEqual(boot.limine_config(r,v),manual.replace(
                    'cooperative-efi','cooperative-efi srvros.pro121-cycle=auto'))

    def test_pro121_wake(self):
        for extra in ('pro121_private','pro121_wifi_start','pro121_audio','desktop_audio'):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='8adf57e0',pro121_wake=True,**{extra:True})
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',pro121_wake=True)
        for name in ('limine-binary/BOOTX64.EFI','pro121-wake/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name
            path.parent.mkdir(parents=True,exist_ok=True)
            path.write_text('pro121-wake: phase=' if name.endswith('.elf') else name)
        with tarfile.open(self.root/'build/initramfs.tar', 'w'):
            pass
        with patch.object(boot,'ROOT',self.root), patch.object(
                boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='8adf57e0',pro121_wake=True)
            with patch.object(boot,'PRO121_WAKE_LOADER',boot.digest(self.root/'build/limine-binary/BOOTX64.EFI')):
                r=boot.stage(desktop_volume='8adf57e0',pro121_wake=True)
                v=boot.verify(self.stage/r)['config_version']
                self.assertEqual(v,'ram-usb-v1-pro121-wake-desktop-8adf57e0')
                self.assertEqual(boot.limine_config(r,v),boot.limine_config(r,v.replace('-wake-', '-private-')).replace(
                    'srvros.pro121-private=ram','srvros.pro121-private=ram srvros.pro121-wake=cooperative-efi'))

    def test_basic_pro121_private(self):
        for conflict in ('pro121_fences','pro121_ggtt','pro121_display','pro121_wifi_engines','pro121_wifi_start','desktop_audio','pro121_audio'):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',pro121_private=True,**{conflict:True})
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with tarfile.open(self.root/'build/initramfs.tar', 'w'):
            pass
        with patch.object(boot,'ROOT',self.root), patch.object(
                boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_private=True)
            version='ram-usb-v1-pro121-private-desktop-6ada85bb'
            self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
            cmd=boot.limine_config(release,version)
            self.assertIn('srvros.storage=ram',cmd)
            self.assertIn('srvros.bcm43602=inventory srvros.bcm43602-dma=engines srvros.pro121-display=observe srvros.pro121-ggtt=read-only srvros.pro121-fences=read-only srvros.pro121-private=ram',cmd)
            self.assertNotIn('srvros.bcm43602-fw=',cmd)
            self.assertNotIn('srvros.capture=',cmd)

    def test_basic_pro121_fences(self):
        for conflict in ('pro121_ggtt','pro121_display','pro121_wifi_engines','pro121_wifi_start','desktop_audio','pro121_audio'):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',pro121_fences=True,**{conflict:True})
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with tarfile.open(self.root/'build/initramfs.tar', 'w'):
            pass
        with patch.object(boot,'ROOT',self.root), patch.object(
                boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_fences=True)
            version='ram-usb-v1-pro121-fences-desktop-6ada85bb'
            self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
            cmd=boot.limine_config(release,version)
            self.assertIn('srvros.storage=ram',cmd)
            self.assertIn('srvros.bcm43602=inventory srvros.bcm43602-dma=engines srvros.pro121-display=observe srvros.pro121-ggtt=read-only srvros.pro121-fences=read-only',cmd)
            self.assertNotIn('srvros.bcm43602-fw=',cmd)
            self.assertNotIn('srvros.capture=',cmd)

    def test_basic_pro121_ggtt(self):
        for conflict in ('pro121_display','pro121_wifi_engines','pro121_wifi_start','desktop_audio','pro121_audio'):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',pro121_ggtt=True,**{conflict:True})
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with tarfile.open(self.root/'build/initramfs.tar', 'w'):
            pass
        with patch.object(boot,'ROOT',self.root), patch.object(
                boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_ggtt=True)
            version='ram-usb-v1-pro121-ggtt-desktop-6ada85bb'
            self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
            cmd=boot.limine_config(release,version)
            self.assertIn('srvros.storage=ram',cmd)
            self.assertIn('srvros.bcm43602=inventory srvros.bcm43602-dma=engines srvros.pro121-display=observe srvros.pro121-ggtt=read-only',cmd)
            self.assertNotIn('srvros.bcm43602-fw=',cmd)
            self.assertNotIn('srvros.capture=',cmd)

    def test_basic_pro121_power_profile(self):
        for kwargs in ({}, {'desktop_volume':'6ada85bb','desktop_audio':True},
                       {'desktop_volume':'6ada85bb','desktop_battery':True},
                       {'desktop_volume':'6ada85bb','desktop_scale':2}):
            with self.assertRaises(ValueError):
                boot.stage(pro121_power=True,**kwargs)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_power=True)
        version='ram-usb-v1-pro121-power-desktop-6ada85bb'
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        sensors=boot.limine_config(release,'ram-usb-v1-telemetry-desktop-6ada85bb')
        self.assertEqual(boot.limine_config(release,version),
                         sensors.replace('srvros.smc=read-only','srvros.smc=read-only srvros.pro121-power=read-only'))

    def test_basic_pro121_brightness_profile(self):
        for args in ({'pro121_power':True},{'desktop_brightness':True},{'desktop_battery':True},
                     {'desktop_audio':True},{'desktop_basic':True},{'desktop_scale':2}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',pro121_brightness=True,**args)
        with self.assertRaises(ValueError):
            boot.stage(pro121_brightness=True)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_brightness=True)
        version='ram-usb-v1-pro121-brightness-desktop-6ada85bb'
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        power=boot.limine_config(release,'ram-usb-v1-pro121-power-desktop-6ada85bb')
        self.assertEqual(boot.limine_config(release,version),
                         power.replace('srvros.pro121-power=read-only','srvros.pro121-power=read-only srvros.pro121-brightness=trial'))

    def test_basic_pro121_wifi_start_profile(self):
        for args in ({'pro121_wifi_halted':True},{'pro121_wifi_layout':True},{'pro121_wifi_inventory':True},{'pro121_audio':True},{'pro121_power':True},{'pro121_brightness':True},{'desktop_brightness':True},{'desktop_battery':True},
                     {'desktop_audio':True},{'desktop_basic':True},{'desktop_scale':2}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',pro121_wifi_start=True,**args)
        with self.assertRaises(ValueError):
            boot.stage(pro121_wifi_start=True)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with tarfile.open(self.root/'build/initramfs.tar', 'w'):
            pass
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',pro121_wifi_control=True,pro121_wifi_isolation=True)
        with patch.object(boot,'ROOT',self.root), patch.object(
                boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_wifi_isolation=True)
            version='ram-usb-v1-pro121-wifi-isolation-desktop-6ada85bb'
            self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
            cmd=boot.limine_config(release,version)
            self.assertIn('srvros.bcm43602=inventory srvros.bcm43602-dma=observe',cmd)
            self.assertNotIn('bcm43602-fw',cmd)
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',pro121_wifi_control=True,pro121_wifi_requesters=True)
        with patch.object(boot,'ROOT',self.root), patch.object(
                boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_wifi_requesters=True)
            version='ram-usb-v1-pro121-wifi-requesters-desktop-6ada85bb'
            self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
            cmd=boot.limine_config(release,version)
            self.assertIn('srvros.bcm43602=inventory srvros.bcm43602-dma=requesters',cmd)
            self.assertNotIn('bcm43602-fw',cmd)
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',pro121_wifi_control=True,pro121_wifi_engines=True)
        with patch.object(boot,'ROOT',self.root), patch.object(
                boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_wifi_engines=True)
            version='ram-usb-v1-pro121-wifi-engines-desktop-6ada85bb'
            self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
            cmd=boot.limine_config(release,version)
            self.assertIn('srvros.bcm43602=inventory srvros.bcm43602-dma=engines',cmd)
            self.assertNotIn('bcm43602-fw',cmd)
        data = b'x' * 635449
        with self.assertRaises(ValueError):
            boot.check_bcm43602(data)
        self.enterContext(patch.object(boot, 'BCM43602_SHA256', hashlib.sha256(data).hexdigest()))
        self.enterContext(patch.object(boot.subprocess, 'run', return_value=subprocess.CompletedProcess([], 0, data)))
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',pro121_wifi_start=True,pro121_wifi_copy=True)
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',pro121_wifi_start=True,pro121_wifi_rings=True)
        with self.assertRaises(ValueError):
            boot.stage(desktop_volume='6ada85bb',pro121_wifi_control=True,pro121_wifi_rings=True)
        for mode in ('copy', 'start', 'rings', 'control'):
            with self.subTest(mode=mode), patch.object(boot,'ROOT',self.root), patch.object(
                    boot.subprocess,'check_output',side_effect=['test-revision\n','']):
                release=boot.stage(desktop_volume='6ada85bb',**{'pro121_wifi_'+mode:True})
                version=f'ram-usb-v1-pro121-wifi-{mode}-desktop-6ada85bb'
                self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
                audio=boot.limine_config(release,'ram-usb-v1-pro121-audio-desktop-6ada85bb')
                self.assertNotIn('bcm43602',audio)
                self.assertEqual(boot.limine_config(release,version),
                                 audio.replace('srvros.audio=pro121',
                                               'srvros.audio=pro121 srvros.bcm43602=inventory srvros.bcm43602-fw='+mode))

    def test_basic_pro121_wifi_halted_profile(self):
        for args in ({'pro121_wifi_layout':True},{'pro121_wifi_inventory':True},{'pro121_audio':True},{'pro121_power':True},{'pro121_brightness':True},{'desktop_brightness':True},{'desktop_battery':True},
                     {'desktop_audio':True},{'desktop_basic':True},{'desktop_scale':2}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',pro121_wifi_halted=True,**args)
        with self.assertRaises(ValueError):
            boot.stage(pro121_wifi_halted=True)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_wifi_halted=True)
        version='ram-usb-v1-pro121-wifi-halted-desktop-6ada85bb'
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        audio=boot.limine_config(release,'ram-usb-v1-pro121-audio-desktop-6ada85bb')
        self.assertNotIn('bcm43602',audio)
        self.assertEqual(boot.limine_config(release,version),
                         audio.replace('srvros.audio=pro121','srvros.audio=pro121 srvros.bcm43602=inventory srvros.bcm43602-layout=halted'))

    def test_basic_pro121_wifi_layout_profile(self):
        for args in ({'pro121_wifi_inventory':True},{'pro121_audio':True},{'pro121_power':True},{'pro121_brightness':True},{'desktop_brightness':True},{'desktop_battery':True},
                     {'desktop_audio':True},{'desktop_basic':True},{'desktop_scale':2}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',pro121_wifi_layout=True,**args)
        with self.assertRaises(ValueError):
            boot.stage(pro121_wifi_layout=True)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_wifi_layout=True)
        version='ram-usb-v1-pro121-wifi-layout-desktop-6ada85bb'
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        audio=boot.limine_config(release,'ram-usb-v1-pro121-audio-desktop-6ada85bb')
        self.assertNotIn('bcm43602',audio)
        self.assertEqual(boot.limine_config(release,version),
                         audio.replace('srvros.audio=pro121','srvros.audio=pro121 srvros.bcm43602=inventory srvros.bcm43602-layout=trial'))

    def test_basic_pro121_wifi_inventory_profile(self):
        for args in ({'pro121_audio':True},{'pro121_power':True},{'pro121_brightness':True},{'desktop_brightness':True},{'desktop_battery':True},
                     {'desktop_audio':True},{'desktop_basic':True},{'desktop_scale':2}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',pro121_wifi_inventory=True,**args)
        with self.assertRaises(ValueError):
            boot.stage(pro121_wifi_inventory=True)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_wifi_inventory=True)
        version='ram-usb-v1-pro121-wifi-inventory-desktop-6ada85bb'
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        audio=boot.limine_config(release,'ram-usb-v1-pro121-audio-desktop-6ada85bb')
        self.assertNotIn('bcm43602',audio)
        self.assertEqual(boot.limine_config(release,version),
                         audio.replace('srvros.audio=pro121','srvros.audio=pro121 srvros.bcm43602=inventory'))

    def test_basic_pro121_audio_profile(self):
        for args in ({'pro121_power':True},{'pro121_brightness':True},{'desktop_brightness':True},{'desktop_battery':True},
                     {'desktop_audio':True},{'desktop_basic':True},{'desktop_scale':2}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_volume='6ada85bb',pro121_audio=True,**args)
        with self.assertRaises(ValueError):
            boot.stage(pro121_audio=True)
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(desktop_volume='6ada85bb',pro121_audio=True)
        version='ram-usb-v1-pro121-audio-desktop-6ada85bb'
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        panel=boot.limine_config(release,'ram-usb-v1-pro121-brightness-desktop-6ada85bb')
        self.assertEqual(boot.limine_config(release,version),
                         panel.replace('srvros.pro121-brightness=trial','srvros.pro121-brightness=trial srvros.audio=pro121'))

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

    def test_air71_automatic_samples(self):
        self.check_air71_automatic_capture('air71','battery','v31')

    def test_air71_automatic_smbus(self):
        self.check_air71_automatic_capture('air71-smbus','smbus','v46')

    def test_air71_ac_transitions(self):
        self.check_air71_automatic_capture('air71-ac','ac','v63')

    def test_air71_monitor(self):
        self.check_air71_automatic_capture('air71-monitor','monitor','v67')

    def test_air71_home_ac(self):
        self.check_air71_automatic_capture('air71-home-ac','home-ac','v68')

    def check_air71_automatic_capture(self, option, profile, version_number):
        version=f'ram-usb-v1-air71-{profile}-laptop-probe-6ada85bb-auto-return'
        for other in ('battery_smbus_files','battery_smbus','battery_air61','battery_service','battery_preflight','battery_transitions',
                      'desktop_battery','aml_capture','hold_on_failure','power_telemetry','keyboard_capture'):
            with self.assertRaises(ValueError):
                boot.stage(laptop_probe_volume='6ada85bb',battery_capture=option,**{other:True})
        with self.assertRaises(ValueError):
            boot.stage(battery_capture=option)
        with self.assertRaises(ValueError):
            boot.limine_config('0'*16,version.removesuffix('-auto-return'))
        for name in ('limine-binary/BOOTX64.EFI','acpi-air71-battery/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_capture=option)
        self.assertEqual(boot.verify(self.stage/release)['config_version'],version)
        self.assertEqual((self.stage/release/'srvros.elf').read_text(),'acpi-air71-battery/srvros.elf')
        self.assertEqual(boot.limine_config(release,version),boot.limine_config(release,version.replace(f'v1-air71-{profile}',version_number)))

    def test_air71_battery_preflight(self):
        for option in ('battery_capture','hold_on_failure','aml_capture','power_telemetry','keyboard_capture'):
            with self.assertRaises(ValueError):
                boot.stage(laptop_probe_volume='6ada85bb',battery_preflight='air71',**{option:True})
        for name in ('limine-binary/BOOTX64.EFI','kernel/srvros.elf','initramfs.tar'):
            path=self.root/'build'/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(name)
        with patch.object(boot,'ROOT',self.root), patch.object(boot.subprocess,'check_output',side_effect=['test-revision\n','']):
            release=boot.stage(laptop_probe_volume='6ada85bb',battery_preflight='air71')
        version=boot.verify(self.stage/release)['config_version']
        self.assertEqual(version,'ram-usb-v1-air71-power-laptop-probe-6ada85bb-auto-return')
        reference=boot.limine_config(release,version.replace('v1-air71-power-', 'v60-'))
        self.assertEqual(boot.limine_config(release,version),reference.replace('battery-preflight=air61','battery-preflight=air71'))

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

    def test_pro112_display_private_kernel(self):
        for name in ("limine-binary/BOOTX64.EFI", "pro112-display/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.dict(boot.os.environ, {"SRVROS_PRO112_DISPLAY": "1"}), patch.object(
                boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            with self.assertRaisesRegex(ValueError, "dedicated Retina"):
                boot.stage(workspace_volume="0e535900")
            release = boot.stage(desktop_retina=True, desktop_volume="0e535900")
        self.assertEqual((self.stage / release / "srvros.elf").read_text(), "pro112-display/srvros.elf")
        self.assertEqual(boot.verify(self.stage / release)["release"], release)

    def test_pro112_series_and_sample_are_separate(self):
        for profile, token in (("unified", "read-only"), ("home", "read-only"), ("interactive", "read-only"), ("apps", "read-only"), ("forced", "read-only"), ("live", "read-only"), ("present", "read-only"), ("broker", None), ("composite", "read-only"), ("immediate", "read-only"), ("startup", "read-only"), ("motion", "read-only"), ("dual", "read-only"), ("pair", "read-only"), ("flip", "read-only"), ("rehearse", "read-only"), ("park", "no-read"), ("wake", "no-read"), ("route", "no-read"), ("opregion", "no-read"), ("gt", "no-read"), ("bind", "no-read"), ("series", "no-read"), ("sample", "read-only")):
            kernel = {"unified": "battery-desktop", "home": "interactive"}.get(profile, profile)
            image = f"pro112-{kernel}/srvros.elf"
            for name in ("limine-binary/BOOTX64.EFI", image, "initramfs.tar"):
                path = self.root / "build" / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(name)
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_"+profile.upper(): "1"}), patch.object(
                    boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output", side_effect=["a"*40, ""]):
                with self.assertRaisesRegex(ValueError, "dedicated Retina"):
                    boot.stage(workspace_volume="0e535900")
                with patch.dict(boot.os.environ, {"SRVROS_PRO112_WINDOW": "1"}):
                    with self.assertRaisesRegex(ValueError, "Choose one"):
                        boot.stage(desktop_retina=True, desktop_volume="0e535900")
                release = boot.stage(desktop_retina=True, desktop_volume="0e535900")
            folder = self.stage / release
            self.assertEqual((folder / "srvros.elf").read_text(), image)
            self.assertEqual(boot.verify(folder)["config_version"], f"ram-usb-v1-retina-pro112-{'interactive-home-unified' if profile=='unified' else 'interactive-home' if profile=='home' else profile if profile in ('interactive', 'apps', 'forced', 'live', 'present', 'broker', 'composite', 'immediate', 'startup', 'motion', 'dual', 'pair', 'flip', 'rehearse', 'park', 'wake', 'sample') else 'series'}-desktop-0e535900")
            args = (folder / "limine.conf").read_text().split()
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-interactive=")],
                             ["srvros.pro112-interactive=full"] if profile=="unified" else ["srvros.pro112-interactive=home"] if profile=="home" else ["srvros.pro112-interactive=once"] if profile == "interactive" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-apps=")],
                             ["srvros.pro112-apps=once"] if profile == "apps" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-forced=")],
                             ["srvros.pro112-forced=once"] if profile == "forced" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-live=")],
                             ["srvros.pro112-live=once"] if profile == "live" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-present=")],
                             ["srvros.pro112-present=once"] if profile == "present" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-broker=")],
                             ["srvros.pro112-broker=ram"] if profile == "broker" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-composite=")],
                             ["srvros.pro112-composite=once"] if profile == "composite" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-immediate=")],
                             ["srvros.pro112-immediate=once"] if profile == "immediate" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-startup=")],
                             ["srvros.pro112-startup=once"] if profile == "startup" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-motion=")],
                             ["srvros.pro112-motion=once"] if profile == "motion" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-dual=")],
                             ["srvros.pro112-dual=once"] if profile == "dual" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-pair=")],
                             ["srvros.pro112-pair=once"] if profile == "pair" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-flip=")],
                             ["srvros.pro112-flip=once"] if profile == "flip" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-rehearse=")],
                             ["srvros.pro112-rehearse=once"] if profile == "rehearse" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-park=")],
                             ["srvros.pro112-park=once"] if profile == "park" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.pro112-wake=")],
                             ["srvros.pro112-wake=once"] if profile == "wake" else [])
            self.assertEqual([a for a in args if a.startswith("srvros.vtd-window=")], ["srvros.vtd-window=pro112-"+token] if token else [])

    def test_pro112_window_private_kernel(self):
        for name in ("limine-binary/BOOTX64.EFI", "pro112-window/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.dict(boot.os.environ, {"SRVROS_PRO112_WINDOW": "1"}), patch.object(
                boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            with self.assertRaisesRegex(ValueError, "dedicated Retina"):
                boot.stage(workspace_volume="0e535900")
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_DISPLAY": "1"}):
                with self.assertRaisesRegex(ValueError, "Choose one"):
                    boot.stage(desktop_retina=True, desktop_volume="0e535900")
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_ECAM": "1"}):
                with self.assertRaisesRegex(ValueError, "Choose one"):
                    boot.stage(desktop_retina=True, desktop_volume="0e535900")
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_ALIAS": "1"}):
                with self.assertRaisesRegex(ValueError, "Choose one"):
                    boot.stage(desktop_retina=True, desktop_volume="0e535900")
            release = boot.stage(desktop_retina=True, desktop_volume="0e535900")
        self.assertEqual((self.stage / release / "srvros.elf").read_text(), "pro112-window/srvros.elf")
        self.assertEqual(boot.verify(self.stage / release)["release"], release)

    def test_pro112_alias_private_kernel(self):
        for name in ("limine-binary/BOOTX64.EFI", "pro112-alias/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.dict(boot.os.environ, {"SRVROS_PRO112_ALIAS": "1"}), patch.object(
                boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            with self.assertRaisesRegex(ValueError, "dedicated Retina"):
                boot.stage(workspace_volume="0e535900")
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_DISPLAY": "1"}):
                with self.assertRaisesRegex(ValueError, "Choose one"):
                    boot.stage(desktop_retina=True, desktop_volume="0e535900")
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_ECAM": "1"}):
                with self.assertRaisesRegex(ValueError, "Choose one"):
                    boot.stage(desktop_retina=True, desktop_volume="0e535900")
            release = boot.stage(desktop_retina=True, desktop_volume="0e535900")
        self.assertEqual((self.stage / release / "srvros.elf").read_text(), "pro112-alias/srvros.elf")
        self.assertEqual(boot.verify(self.stage / release)["release"], release)

    def test_pro112_ecam_private_kernel(self):
        for name in ("limine-binary/BOOTX64.EFI", "pro112-ecam/srvros.elf", "initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        with patch.dict(boot.os.environ, {"SRVROS_PRO112_ECAM": "1"}), patch.object(
                boot, "ROOT", self.root), patch.object(boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            with self.assertRaisesRegex(ValueError, "dedicated Retina"):
                boot.stage(workspace_volume="0e535900")
            with patch.dict(boot.os.environ, {"SRVROS_PRO112_DISPLAY": "1"}):
                with self.assertRaisesRegex(ValueError, "Choose one"):
                    boot.stage(desktop_retina=True, desktop_volume="0e535900")
            release = boot.stage(desktop_retina=True, desktop_volume="0e535900")
        self.assertEqual((self.stage / release / "srvros.elf").read_text(), "pro112-ecam/srvros.elf")
        self.assertEqual(boot.verify(self.stage / release)["release"], release)

    def test_retina_trial_uses_firmware_default(self):
        version = "ram-usb-v1-retina-desktop-0e535900"
        release = self.payload("retina", version)
        path = self.stage / release / "manifest.json"
        manifest = json.loads(path.read_text()); manifest["config_version"] = version
        path.write_text(json.dumps(manifest))
        self.assertEqual(boot.verify(path.parent)["release"], release)
        cfg = boot.limine_config(release, version)
        for token in ("resolution: 2880x1800", "srvros.desktop=retina-trial",
                      "srvros.workspace-volume=0e535900", f"srvros.desktop-release={release}"):
            self.assertIn(token, cfg)
        self.assertNotIn("srvros.desktop-scale=", cfg)
        self.assertNotIn("srvros.retina-screenshot=", cfg)
        with self.assertRaises(ValueError): boot.stage(desktop_retina=True)
        for options in ({"desktop_scale": 2}, {"desktop_battery": True}, {"repeat": 2}):
            with self.assertRaises(ValueError):
                boot.stage(desktop_retina=True, desktop_volume="0e535900", **options)

    def test_retina_screenshot_recipe(self):
        version = "ram-usb-v1-retina-shot-desktop-0e535900"
        release = self.payload("retina", version)
        path = self.stage / release / "manifest.json"
        manifest = json.loads(path.read_text())
        manifest["config_version"] = version
        path.write_text(json.dumps(manifest))
        self.assertEqual(boot.verify(path.parent)["config_version"], version)
        cfg = boot.limine_config(release, version)
        for token in ("resolution: 2880x1800", "srvros.desktop=retina-trial",
                      "srvros.retina-screenshot=1", f"srvros.desktop-release={release}"):
            self.assertIn(token, cfg)
        with self.assertRaises(ValueError): boot.stage(desktop_retina_screenshot=True)
        with self.assertRaises(ValueError):
            boot.stage(desktop_retina=True, desktop_retina_screenshot=True, desktop_volume="0e535900")

    def test_scaled_audio_profile(self):
        cfg=boot.limine_config("0123456789abcdef","ram-usb-v31-desktop-37d8c5d0")
        for token in ("srvros.audio=hda","srvros.desktop-scale=2","srvros.laptop-services=brightness","resolution: 2880x1800"):
            self.assertIn(token,cfg)
        for token in ("srvros.aml=","srvros.smc=","srvros.usb-network="):
            self.assertNotIn(token,cfg)
        with self.assertRaises(ValueError): boot.stage(desktop_audio=True)

    def test_sound_trial_recipe(self):
        version = "ram-usb-v1-sound-desktop-0e535900"
        release = self.payload("sound", version)
        path = self.stage / release / "manifest.json"
        manifest = json.loads(path.read_text()); manifest["config_version"] = version
        path.write_text(json.dumps(manifest))
        self.assertEqual(boot.verify(path.parent)["config_version"], version)
        cfg = boot.limine_config(release, version)
        for token in ("resolution: 2880x1800", "srvros.desktop=retina-trial", "srvros.sound-trial=1",
                      "srvros.desktop-scale=2", "srvros.audio=hda", "srvros.workspace-volume=0e535900"):
            self.assertIn(token, cfg)
        with self.assertRaises(ValueError): boot.stage(desktop_sound_trial=True)
        with self.assertRaises(ValueError):
            boot.stage(desktop_sound_trial=True, desktop_retina=True, desktop_volume="0e535900")

    def test_scaled_brightness_profile(self):
        cfg=boot.limine_config("0123456789abcdef","ram-usb-v30-desktop-37d8c5d0")
        self.assertIn("srvros.desktop-scale=2",cfg)
        self.assertIn("srvros.laptop-services=brightness",cfg)
        self.assertIn("resolution: 2880x1800",cfg)
        for forbidden in ("srvros.audio=", "srvros.aml=", "srvros.smc="):
            self.assertNotIn(forbidden,cfg)
        with self.assertRaises(ValueError): boot.stage(desktop_brightness=True)
        with self.assertRaises(ValueError): boot.stage(desktop_volume="37d8c5d0",desktop_brightness=True)

    def test_wifi_firmware_profile(self):
        version='ram-usb-wifi-fw-v1-laptop-probe-37d8c5d0-auto-return'
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        config=boot.limine_config('0123456789abcdef',version)
        self.assertIn('srvros.capture=wifi-firmware',config)
        self.assertIn('srvros.capture-failure=reboot',config)
        self.assertNotIn('srvros.capture=battery',config)
        with self.assertRaises(ValueError):boot.stage(wifi_firmware_package=self.root)
        held=boot.limine_config('0123456789abcdef',version.removesuffix('-auto-return'))
        self.assertIn('srvros.capture=wifi-firmware',held)
        self.assertNotIn('srvros.capture-failure=reboot',held)
        self.assertEqual(config,held.replace('srvros.usb-wifi=probe','srvros.usb-wifi=probe srvros.capture-failure=reboot'))
        for other in ('wifi_capture','wifi_calibration','battery_app_files','battery_load'):
            with self.assertRaises(ValueError):boot.stage(wifi_firmware_package=self.root,laptop_probe_volume='37d8c5d0',**{other:True})

    def test_wifi_mac_startup_profile(self):
        old="ram-usb-wifi-fw-v1-laptop-probe-37d8c5d0"
        for suffix in ("", "-auto-return"):
            v2=old.replace("v1","v2")+suffix
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v2))
            original=boot.limine_config("0123456789abcdef",old+suffix)
            trial=boot.limine_config("0123456789abcdef",v2)
            self.assertNotIn("srvros.wifi-mac-startup=1",original)
            self.assertEqual(trial,original.replace("srvros.usb-wifi=probe","srvros.usb-wifi=probe srvros.wifi-mac-startup=1"))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_startup=True,laptop_probe_volume="37d8c5d0")

    def test_wifi_mcu_profile(self):
        for suffix in ('', '-auto-return'):
            v2='ram-usb-wifi-fw-v2-laptop-probe-37d8c5d0'+suffix
            v3=v2.replace('v2','v3')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v3))
            old=boot.limine_config('0123456789abcdef',v2)
            new=boot.limine_config('0123456789abcdef',v3)
            self.assertEqual(new,old.replace('srvros.wifi-mac-startup=1',
                'srvros.wifi-mac-startup=1 srvros.wifi-mcu-probe=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_mcu_probe=True)
        with self.assertRaises(ValueError):boot.stage(wifi_mcu_probe=True,wifi_firmware_package=self.root)

    def test_wifi_radio_reset_profile(self):
        for suffix in ('', '-auto-return'):
            v3='ram-usb-wifi-fw-v3-laptop-probe-37d8c5d0'+suffix
            v4=v3.replace('v3','v4')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v4))
            old=boot.limine_config('0123456789abcdef',v3)
            new=boot.limine_config('0123456789abcdef',v4)
            self.assertEqual(new,old.replace('srvros.wifi-mcu-probe=1',
                'srvros.wifi-mcu-probe=1 srvros.wifi-radio-reset=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_radio_reset=True)

    def test_wifi_write_probe_profile(self):
        for suffix in ('', '-auto-return'):
            v4='ram-usb-wifi-fw-v4-laptop-probe-37d8c5d0'+suffix
            v5=v4.replace('v4','v5')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v5))
            self.assertEqual(boot.limine_config('0123456789abcdef',v5),
                boot.limine_config('0123456789abcdef',v4).replace(
                    'srvros.wifi-radio-reset=1',
                    'srvros.wifi-radio-reset=1 srvros.wifi-write-probe=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_write_probe=True)

    def test_wifi_pair_probe_profile(self):
        for suffix in ('', '-auto-return'):
            v5='ram-usb-wifi-fw-v5-laptop-probe-37d8c5d0'+suffix
            v6=v5.replace('v5','v6')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v6))
            self.assertEqual(boot.limine_config('0123456789abcdef',v6),
                boot.limine_config('0123456789abcdef',v5).replace(
                    'srvros.wifi-write-probe=1',
                    'srvros.wifi-write-probe=1 srvros.wifi-pair-probe=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_pair_probe=True)

    def test_wifi_timing_probe_profile(self):
        for suffix in ('', '-auto-return'):
            v6='ram-usb-wifi-fw-v6-laptop-probe-37d8c5d0'+suffix
            v7=v6.replace('v6','v7')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v7))
            self.assertEqual(boot.limine_config('0123456789abcdef',v7),
                boot.limine_config('0123456789abcdef',v6).replace(
                    'srvros.wifi-pair-probe=1',
                    'srvros.wifi-pair-probe=1 srvros.wifi-timing-probe=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_timing_probe=True)

    def test_wifi_mac_basics_profile(self):
        for suffix in ('', '-auto-return'):
            v7='ram-usb-wifi-fw-v7-laptop-probe-37d8c5d0'+suffix
            v8=v7.replace('v7','v8')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v8))
            self.assertEqual(boot.limine_config('0123456789abcdef',v8),
                boot.limine_config('0123456789abcdef',v7).replace(
                    'srvros.wifi-timing-probe=1',
                    'srvros.wifi-timing-probe=1 srvros.wifi-mac-basics=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_basics=True)

    def test_wifi_mac_format_profile(self):
        for suffix in ('', '-auto-return'):
            v8='ram-usb-wifi-fw-v8-laptop-probe-37d8c5d0'+suffix
            v9=v8.replace('v8','v9')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v9))
            self.assertEqual(boot.limine_config('0123456789abcdef',v9),
                boot.limine_config('0123456789abcdef',v8).replace(
                    'srvros.wifi-mac-basics=1',
                    'srvros.wifi-mac-basics=1 srvros.wifi-mac-format=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_format=True)

    def test_wifi_bbp_ready_profile(self):
        for suffix in ('', '-auto-return'):
            v9='ram-usb-wifi-fw-v9-laptop-probe-37d8c5d0'+suffix
            v10=v9.replace('v9','v10')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v10))
            self.assertEqual(boot.limine_config('0123456789abcdef',v10),
                boot.limine_config('0123456789abcdef',v9).replace(
                    'srvros.wifi-mac-format=1',
                    'srvros.wifi-mac-format=1 srvros.wifi-bbp-ready=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_bbp_ready=True)

    def test_wifi_bbp_core_profile(self):
        for suffix in ('', '-auto-return'):
            v10='ram-usb-wifi-fw-v10-laptop-probe-37d8c5d0'+suffix
            v11=v10.replace('v10','v11')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v11))
            self.assertEqual(boot.limine_config('0123456789abcdef',v11),
                boot.limine_config('0123456789abcdef',v10).replace(
                    'srvros.wifi-bbp-ready=1',
                    'srvros.wifi-bbp-ready=1 srvros.wifi-bbp-core=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_bbp_core=True)

    def test_wifi_bbp_front_profile(self):
        for suffix in ('', '-auto-return'):
            v11='ram-usb-wifi-fw-v11-laptop-probe-37d8c5d0'+suffix
            v12=v11.replace('v11','v12')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v12))
            self.assertEqual(boot.limine_config('0123456789abcdef',v12),
                boot.limine_config('0123456789abcdef',v11).replace(
                    'srvros.wifi-bbp-core=1',
                    'srvros.wifi-bbp-core=1 srvros.wifi-bbp-front=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_bbp_front=True)

    def test_wifi_bbp_agc_profile(self):
        for suffix in ('', '-auto-return'):
            v12='ram-usb-wifi-fw-v12-laptop-probe-37d8c5d0'+suffix
            v13=v12.replace('v12','v13')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v13))
            self.assertEqual(boot.limine_config('0123456789abcdef',v13),
                boot.limine_config('0123456789abcdef',v12).replace(
                    'srvros.wifi-bbp-front=1',
                    'srvros.wifi-bbp-front=1 srvros.wifi-bbp-agc=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_bbp_agc=True)

    def test_wifi_bbp_batch_profile(self):
        for suffix in ('', '-auto-return'):
            v13='ram-usb-wifi-fw-v13-laptop-probe-37d8c5d0'+suffix
            v14=v13.replace('v13','v14')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v14))
            self.assertEqual(boot.limine_config('0123456789abcdef',v14),
                boot.limine_config('0123456789abcdef',v13).replace(
                    'srvros.wifi-bbp-agc=1',
                    'srvros.wifi-bbp-agc=1 srvros.wifi-bbp-batch=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_bbp_batch=True)

    def test_wifi_compact_profile(self):
        for suffix in ('', '-auto-return'):
            v14='ram-usb-wifi-fw-v14-laptop-probe-37d8c5d0'+suffix
            v15=v14.replace('v14','v15')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v15))
            self.assertEqual(boot.limine_config('0123456789abcdef',v15),
                boot.limine_config('0123456789abcdef',v14).replace(
                    'srvros.wifi-bbp-batch=1',
                    'srvros.wifi-bbp-batch=1 srvros.wifi-compact=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_compact=True)

    def test_wifi_agc_more_profile(self):
        for suffix in ('', '-auto-return'):
            v15='ram-usb-wifi-fw-v15-laptop-probe-37d8c5d0'+suffix
            v16=v15.replace('v15','v16')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v16))
            self.assertEqual(boot.limine_config('0123456789abcdef',v16),
                boot.limine_config('0123456789abcdef',v15).replace(
                    'srvros.wifi-compact=1',
                    'srvros.wifi-compact=1 srvros.wifi-agc-more=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_agc_more=True)

    def test_wifi_agc_next_profile(self):
        for suffix in ('', '-auto-return'):
            v16='ram-usb-wifi-fw-v16-laptop-probe-37d8c5d0'+suffix
            v17=v16.replace('v16','v17')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v17))
            self.assertEqual(boot.limine_config('0123456789abcdef',v17),
                boot.limine_config('0123456789abcdef',v16).replace(
                    'srvros.wifi-agc-more=1',
                    'srvros.wifi-agc-more=1 srvros.wifi-agc-next=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_agc_next=True)

    def test_wifi_agc_tail_profile(self):
        for suffix in ('', '-auto-return'):
            v17='ram-usb-wifi-fw-v17-laptop-probe-37d8c5d0'+suffix
            v18=v17.replace('v17','v18')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v18))
            self.assertEqual(boot.limine_config('0123456789abcdef',v18),
                boot.limine_config('0123456789abcdef',v17).replace(
                    'srvros.wifi-agc-next=1',
                    'srvros.wifi-agc-next=1 srvros.wifi-agc-tail=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_agc_tail=True)

    def test_wifi_rxc_start_profile(self):
        for suffix in ('', '-auto-return'):
            v18='ram-usb-wifi-fw-v18-laptop-probe-37d8c5d0'+suffix
            v19=v18.replace('v18','v19')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v19))
            self.assertEqual(boot.limine_config('0123456789abcdef',v19),
                boot.limine_config('0123456789abcdef',v18).replace(
                    'srvros.wifi-agc-tail=1',
                    'srvros.wifi-agc-tail=1 srvros.wifi-rxc-start=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_rxc_start=True)

    def test_wifi_rxc_tail_profile(self):
        for suffix in ('', '-auto-return'):
            v19='ram-usb-wifi-fw-v19-laptop-probe-37d8c5d0'+suffix
            v20=v19.replace('v19','v20')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v20))
            self.assertEqual(boot.limine_config('0123456789abcdef',v20),
                boot.limine_config('0123456789abcdef',v19).replace(
                    'srvros.wifi-rxc-start=1',
                    'srvros.wifi-rxc-start=1 srvros.wifi-rxc-tail=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_rxc_tail=True)

    def test_wifi_txbe_start_profile(self):
        for suffix in ('', '-auto-return'):
            v20='ram-usb-wifi-fw-v20-laptop-probe-37d8c5d0'+suffix
            v21=v20.replace('v20','v21')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v21))
            self.assertEqual(boot.limine_config('0123456789abcdef',v21),
                boot.limine_config('0123456789abcdef',v20).replace(
                    'srvros.wifi-rxc-tail=1',
                    'srvros.wifi-rxc-tail=1 srvros.wifi-txbe-start=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_txbe_start=True)

    def test_wifi_txbe_next_profile(self):
        for suffix in ('', '-auto-return'):
            v21='ram-usb-wifi-fw-v21-laptop-probe-37d8c5d0'+suffix
            v22=v21.replace('v21','v22')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v22))
            self.assertEqual(boot.limine_config('0123456789abcdef',v22),
                boot.limine_config('0123456789abcdef',v21).replace(
                    'srvros.wifi-txbe-start=1',
                    'srvros.wifi-txbe-start=1 srvros.wifi-txbe-next=1'))
        with self.assertRaises(ValueError):boot.stage(wifi_txbe_next=True)

    def test_wifi_txbe_observe_profile(self):
        for suffix in ('', '-auto-return'):
            v21='ram-usb-wifi-fw-v21-laptop-probe-37d8c5d0'+suffix
            v23=v21.replace('v21','v23')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v23))
            cfg=boot.limine_config('0123456789abcdef',v23)
            self.assertEqual(cfg,boot.limine_config('0123456789abcdef',v21).replace(
                'srvros.wifi-txbe-start=1','srvros.wifi-txbe-start=1 srvros.wifi-txbe-observe=1'))
            self.assertNotIn('srvros.wifi-txbe-next=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_txbe_observe=True)
        with self.assertRaises(ValueError):boot.stage(wifi_txbe_observe=True,wifi_txbe_start=True,wifi_txbe_next=True)

    def test_wifi_txbe_first_profile(self):
        for suffix in ('', '-auto-return'):
            v21='ram-usb-wifi-fw-v21-laptop-probe-37d8c5d0'+suffix
            v24=v21.replace('v21','v24')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v24))
            cfg=boot.limine_config('0123456789abcdef',v24)
            self.assertEqual(cfg,boot.limine_config('0123456789abcdef',v21).replace(
                'srvros.wifi-txbe-start=1','srvros.wifi-txbe-start=1 srvros.wifi-txbe-first=1'))
            self.assertNotIn('srvros.wifi-txbe-next=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-observe=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_txbe_first=True)
        for conflict in ('wifi_txbe_next','wifi_txbe_observe'):
            with self.assertRaises(ValueError):boot.stage(wifi_txbe_first=True,wifi_txbe_start=True,**{conflict:True})

    def test_wifi_txbe_second_profile(self):
        for suffix in ('', '-auto-return'):
            v21='ram-usb-wifi-fw-v21-laptop-probe-37d8c5d0'+suffix
            v25=v21.replace('v21','v25')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v25))
            cfg=boot.limine_config('0123456789abcdef',v25)
            self.assertEqual(cfg,boot.limine_config('0123456789abcdef',v21).replace(
                'srvros.wifi-txbe-start=1','srvros.wifi-txbe-start=1 srvros.wifi-txbe-second=1'))
            self.assertNotIn('srvros.wifi-txbe-next=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-observe=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-first=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_txbe_second=True)
        for conflict in ('wifi_txbe_next','wifi_txbe_observe','wifi_txbe_first'):
            with self.assertRaises(ValueError):boot.stage(wifi_txbe_second=True,wifi_txbe_start=True,**{conflict:True})

    def test_wifi_txbe_access_profile(self):
        for suffix in ('', '-auto-return'):
            v21='ram-usb-wifi-fw-v21-laptop-probe-37d8c5d0'+suffix
            v26=v21.replace('v21','v26')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v26))
            cfg=boot.limine_config('0123456789abcdef',v26)
            self.assertEqual(cfg,boot.limine_config('0123456789abcdef',v21).replace(
                'srvros.wifi-txbe-start=1','srvros.wifi-txbe-start=1 srvros.wifi-txbe-access=1'))
            self.assertNotIn('srvros.wifi-txbe-next=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-observe=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-first=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_txbe_access=True)
        for conflict in ('wifi_txbe_next','wifi_txbe_observe','wifi_txbe_first','wifi_txbe_second'):
            with self.assertRaises(ValueError):boot.stage(wifi_txbe_access=True,wifi_txbe_start=True,**{conflict:True})

    def test_wifi_txbe_direct_profile(self):
        for suffix in ('', '-auto-return'):
            v21='ram-usb-wifi-fw-v21-laptop-probe-37d8c5d0'+suffix
            v27=v21.replace('v21','v27')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v27))
            cfg=boot.limine_config('0123456789abcdef',v27)
            self.assertEqual(cfg,boot.limine_config('0123456789abcdef',v21).replace(
                'srvros.wifi-txbe-start=1','srvros.wifi-txbe-start=1 srvros.wifi-txbe-direct=1'))
            self.assertNotIn('srvros.wifi-txbe-next=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-observe=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-first=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_txbe_direct=True)
        for conflict in ('wifi_txbe_next','wifi_txbe_observe','wifi_txbe_first','wifi_txbe_second','wifi_txbe_access'):
            with self.assertRaises(ValueError):boot.stage(wifi_txbe_direct=True,wifi_txbe_start=True,**{conflict:True})

    def test_wifi_clock_profile(self):
        for suffix in ('', '-auto-return'):
            v21='ram-usb-wifi-fw-v21-laptop-probe-37d8c5d0'+suffix
            v28=v21.replace('v21','v28')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v28))
            cfg=boot.limine_config('0123456789abcdef',v28)
            self.assertEqual(cfg,boot.limine_config('0123456789abcdef',v21).replace(
                'srvros.wifi-txbe-start=1','srvros.wifi-txbe-start=1 srvros.wifi-clock=1'))
            self.assertNotIn('srvros.wifi-txbe-next=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-observe=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-first=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_clock=True)
        for conflict in ('wifi_txbe_next','wifi_txbe_observe','wifi_txbe_first','wifi_txbe_second','wifi_txbe_access','wifi_txbe_direct'):
            with self.assertRaises(ValueError):boot.stage(wifi_clock=True,wifi_txbe_start=True,**{conflict:True})

    def test_wifi_clock_direct_profile(self):
        for suffix in ('', '-auto-return'):
            v21='ram-usb-wifi-fw-v21-laptop-probe-37d8c5d0'+suffix
            v29=v21.replace('v21','v29')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v29))
            cfg=boot.limine_config('0123456789abcdef',v29)
            self.assertEqual(cfg,boot.limine_config('0123456789abcdef',v21).replace(
                'srvros.wifi-txbe-start=1','srvros.wifi-txbe-start=1 srvros.wifi-clock-direct=1'))
            self.assertNotIn('srvros.wifi-txbe-next=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-observe=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-first=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_clock_direct=True)
        for conflict in ('wifi_txbe_next','wifi_txbe_observe','wifi_txbe_first','wifi_txbe_second','wifi_txbe_access','wifi_txbe_direct','wifi_clock'):
            with self.assertRaises(ValueError):boot.stage(wifi_clock_direct=True,wifi_txbe_start=True,**{conflict:True})

    def test_wifi_clock_pair_profile(self):
        for suffix in ('', '-auto-return'):
            v21='ram-usb-wifi-fw-v21-laptop-probe-37d8c5d0'+suffix
            v30=v21.replace('v21','v30')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v30))
            cfg=boot.limine_config('0123456789abcdef',v30)
            self.assertEqual(cfg,boot.limine_config('0123456789abcdef',v21).replace(
                'srvros.wifi-txbe-start=1','srvros.wifi-txbe-start=1 srvros.wifi-clock-pair=1'))
            self.assertNotIn('srvros.wifi-txbe-next=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-observe=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-first=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_clock_pair=True)
        for conflict in ('wifi_txbe_next','wifi_txbe_observe','wifi_txbe_first','wifi_txbe_second','wifi_txbe_access','wifi_txbe_direct','wifi_clock','wifi_clock_direct'):
            with self.assertRaises(ValueError):boot.stage(wifi_clock_pair=True,wifi_txbe_start=True,**{conflict:True})

    def test_wifi_skey_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v50-laptop-probe-0e535900-auto-return')
        for flag in ('skey','dcoc','bbp-switch','bbp-after-mac'):
            self.assertIn('srvros.wifi-'+flag+'=1',config)
        self.assertNotIn('srvros.wifi-skey=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v49-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_skey=True)

    def test_wifi_wcid_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v51-laptop-probe-0e535900-auto-return')
        for flag in ('wcid','skey','dcoc','bbp-switch','bbp-after-mac'):
            self.assertIn('srvros.wifi-'+flag+'=1',config)
        self.assertNotIn('srvros.wifi-wcid=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v50-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_wcid=True)

    def test_wifi_mac_tail_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v52-laptop-probe-0e535900-auto-return')
        for flag in ('mac-tail','wcid','skey','dcoc','bbp-switch','bbp-after-mac'):
            self.assertIn('srvros.wifi-'+flag+'=1',config)
        self.assertNotIn('srvros.wifi-mac-tail=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v51-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_tail=True)

    def test_wifi_mac_board_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v57-laptop-probe-0e535900-auto-return')
        for flag in ('mac-board','mac-address-validate','mac-address','efuse-map','mac-fixed','mac-tail','wcid','skey','dcoc'):
            self.assertIn('srvros.wifi-'+flag+'=1',config)
        self.assertNotIn('srvros.wifi-mac-board=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v56-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_board=True)

    def test_wifi_mac_address_validate_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v56-laptop-probe-0e535900-auto-return')
        for flag in ('mac-address-validate','mac-address','efuse-map','mac-fixed','mac-tail','wcid','skey','dcoc'):
            self.assertIn('srvros.wifi-'+flag+'=1',config)
        self.assertNotIn('srvros.wifi-mac-address-validate=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v55-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_address_validate=True)

    def test_wifi_mac_address_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v55-laptop-probe-0e535900-auto-return')
        for flag in ('mac-address','efuse-map','mac-fixed','mac-tail','wcid','skey','dcoc'):
            self.assertIn('srvros.wifi-'+flag+'=1',config)
        self.assertNotIn('srvros.wifi-mac-address=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v54-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_address=True)

    def test_wifi_efuse_map_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v54-laptop-probe-0e535900-auto-return')
        for flag in ('efuse-map','mac-fixed','mac-tail','wcid','skey','dcoc','bbp-switch','bbp-after-mac'):
            self.assertIn('srvros.wifi-'+flag+'=1',config)
        self.assertNotIn('srvros.wifi-efuse-map=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v53-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_efuse_map=True)

    def test_wifi_mac_fixed_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v53-laptop-probe-0e535900-auto-return')
        for flag in ('mac-fixed','mac-tail','wcid','skey','dcoc','bbp-switch','bbp-after-mac'):
            self.assertIn('srvros.wifi-'+flag+'=1',config)
        self.assertNotIn('srvros.wifi-mac-fixed=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v52-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_fixed=True)

    def test_wifi_dcoc_profile(self):
        config=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v49-laptop-probe-0e535900-auto-return')
        for flag in ('dcoc','bbp-switch','bbp-after-mac','mac-ampdu','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',config)
        self.assertNotIn('srvros.wifi-dcoc=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v48-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_dcoc=True)

    def test_wifi_bbp_switch_profile(self):
        v='ram-usb-wifi-fw-v48-laptop-probe-0e535900-auto-return'
        config=boot.limine_config('0123456789abcdef',v)
        for flag in ('bbp-switch','bbp-after-mac','mac-ampdu','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',config)
        self.assertNotIn('srvros.wifi-bbp-switch=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v47-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_bbp_switch=True)

    def test_wifi_bbp_after_mac_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v47-laptop-probe-0e535900-auto-return')
        for flag in ('bbp-after-mac','mac-ampdu','mac-fce-validate','mac-fce-observe','mac-buffer','mac-policy-validate','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_bbp_after_mac=True)
        self.assertNotIn('srvros.wifi-bbp-after-mac=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v46-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_ampdu_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v46-laptop-probe-0e535900-auto-return')
        for flag in ('mac-ampdu','mac-fce-validate','mac-fce-observe','mac-buffer','mac-vht','mac-policy-validate'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_ampdu=True)
        self.assertNotIn('srvros.wifi-mac-ampdu=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v45-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_fce_validate_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v45-laptop-probe-0e535900-auto-return')
        for flag in ('mac-fce-validate','mac-fce-observe','mac-buffer','mac-vht','mac-beacon','mac-txsw','mac-contention','mac-protect','mac-policy-validate','mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_fce_validate=True)
        self.assertNotIn('srvros.wifi-mac-fce-validate=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v44-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_fce_observe_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v44-laptop-probe-0e535900-auto-return')
        for flag in ('mac-fce-observe','mac-buffer','mac-vht','mac-beacon','mac-txsw','mac-contention','mac-protect','mac-policy-validate','mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_fce_observe=True)
        self.assertNotIn('srvros.wifi-mac-fce-observe=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v43-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_buffer_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v43-laptop-probe-0e535900-auto-return')
        for flag in ('mac-buffer','mac-vht','mac-beacon','mac-txsw','mac-contention','mac-protect','mac-policy-validate','mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_buffer=True)
        self.assertNotIn('srvros.wifi-mac-buffer=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v42-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_vht_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v42-laptop-probe-0e535900-auto-return')
        for flag in ('mac-vht','mac-beacon','mac-txsw','mac-contention','mac-protect','mac-policy-validate','mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_vht=True)
        self.assertNotIn('srvros.wifi-mac-vht=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v41-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_beacon_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v41-laptop-probe-0e535900-auto-return')
        for flag in ('mac-beacon','mac-txsw','mac-contention','mac-protect','mac-policy-validate','mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_beacon=True)
        self.assertNotIn('srvros.wifi-mac-beacon=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v40-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_txsw_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v40-laptop-probe-0e535900-auto-return')
        for flag in ('mac-txsw','mac-contention','mac-protect','mac-policy-validate','mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_txsw=True)
        self.assertNotIn('srvros.wifi-mac-txsw=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v39-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_contention_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v39-laptop-probe-0e535900-auto-return')
        for flag in ('mac-contention','mac-protect','mac-policy-validate','mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_contention=True)
        self.assertNotIn('srvros.wifi-mac-contention=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v38-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_protect_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v38-laptop-probe-0e535900-auto-return')
        for flag in ('mac-protect','mac-policy-validate','mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_protect=True)
        self.assertNotIn('srvros.wifi-mac-protect=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v37-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_policy_validate_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v37-laptop-probe-0e535900-auto-return')
        for flag in ('mac-policy-validate','mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-policy-observe','mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_policy_validate=True)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_policy_validate=True,wifi_mac_policy=True,wifi_mac_policy_observe=True)
        self.assertNotIn('srvros.wifi-mac-policy-validate=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v36-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_policy_observe_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v36-laptop-probe-0e535900-auto-return')
        for flag in ('mac-policy-observe','mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_policy_observe=True)
        self.assertNotIn('srvros.wifi-mac-policy-observe=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v35-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_policy_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v35-laptop-probe-0e535900-auto-return')
        for flag in ('mac-policy','mac-route','bbp-table'):
            self.assertIn('srvros.wifi-'+flag+'=1',cfg)
        for flag in ('mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_policy=True)
        self.assertNotIn('srvros.wifi-mac-policy=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v34-laptop-probe-0e535900-auto-return'))

    def test_wifi_mac_route_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v34-laptop-probe-0e535900-auto-return')
        self.assertIn('srvros.wifi-mac-route=1',cfg)
        self.assertIn('srvros.wifi-bbp-table=1',cfg)
        for flag in ('mac-raw','mac-snapshot','clock-pair'):
            self.assertNotIn('srvros.wifi-'+flag+'=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_mac_route=True)
        for conflict in ('wifi_mac_raw','wifi_mac_snapshot'):
            with self.assertRaises(ValueError):boot.stage(wifi_mac_route=True,wifi_bbp_table=True,**{conflict:True})

    def test_wifi_mac_raw_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v33-laptop-probe-0e535900-auto-return')
        self.assertIn('srvros.wifi-mac-raw=1',cfg)
        self.assertIn('srvros.wifi-mac-snapshot=1',cfg)
        self.assertNotIn('srvros.wifi-mac-raw=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v32-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_raw=True)

    def test_wifi_mac_snapshot_profile(self):
        cfg=boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v32-laptop-probe-0e535900-auto-return')
        self.assertIn('srvros.wifi-mac-snapshot=1',cfg)
        self.assertIn('srvros.wifi-bbp-table=1',cfg)
        self.assertNotIn('srvros.wifi-clock-pair=1',cfg)
        self.assertNotIn('srvros.wifi-mac-snapshot=1',boot.limine_config('0123456789abcdef','ram-usb-wifi-fw-v31-laptop-probe-0e535900-auto-return'))
        with self.assertRaises(ValueError):boot.stage(wifi_mac_snapshot=True)

    def test_wifi_bbp_table_profile(self):
        for suffix in ('', '-auto-return'):
            v21='ram-usb-wifi-fw-v21-laptop-probe-37d8c5d0'+suffix
            v31=v21.replace('v21','v31')
            self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v31))
            cfg=boot.limine_config('0123456789abcdef',v31)
            self.assertEqual(cfg,boot.limine_config('0123456789abcdef',v21).replace(
                'srvros.wifi-txbe-start=1','srvros.wifi-txbe-start=1 srvros.wifi-bbp-table=1'))
            self.assertNotIn('srvros.wifi-txbe-next=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-observe=1',cfg)
            self.assertNotIn('srvros.wifi-txbe-first=1',cfg)
        with self.assertRaises(ValueError):boot.stage(wifi_bbp_table=True)
        for conflict in ('wifi_txbe_next','wifi_txbe_observe','wifi_txbe_first','wifi_txbe_second','wifi_txbe_access','wifi_txbe_direct','wifi_clock','wifi_clock_direct','wifi_clock_pair'):
            with self.assertRaises(ValueError):boot.stage(wifi_bbp_table=True,wifi_txbe_start=True,**{conflict:True})

    def test_wifi_calibration_profile(self):
        version="ram-usb-wifi-cal-v1-laptop-probe-37d8c5d0-auto-return"
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        cfg=boot.limine_config("0123456789abcdef",version)
        for flag in ("srvros.capture=wifi-calibration","srvros.usb-wifi=probe","srvros.capture-failure=reboot"):
            self.assertIn(flag,cfg)
        for flag in ("srvros.aml","srvros.audio","srvros.laptop-services","srvros.usb-network"):
            self.assertNotIn(flag,cfg)
        self.assertNotIn("wifi-calibration",boot.limine_config("0123456789abcdef","ram-usb-v39-laptop-probe-37d8c5d0-auto-return"))
        with self.assertRaises(ValueError): boot.stage(wifi_calibration=True)
        with self.assertRaises(ValueError): boot.stage(wifi_calibration=True,hold_on_failure=True,laptop_probe_volume="37d8c5d0")
        for other in ("wifi_capture","battery_text","battery_desktop","idle_capture","battery_controls","battery_query","battery_smbus","battery_smbus_files","battery_home","battery_home_session"):
            with self.assertRaises(ValueError): boot.stage(wifi_calibration=True,laptop_probe_volume="37d8c5d0",**{other:True})

    def test_wifi_capture_profile(self):
        version="ram-usb-v39-laptop-probe-37d8c5d0-auto-return"
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(version))
        cfg=boot.limine_config("0123456789abcdef",version)
        for flag in ("srvros.capture=wifi", "srvros.usb-wifi=probe", "srvros.capture-failure=reboot"):
            self.assertIn(flag,cfg)
        for flag in ("srvros.aml", "srvros.audio", "srvros.laptop-services", "srvros.usb-network"):
            self.assertNotIn(flag,cfg)
        self.assertNotIn("srvros.usb-wifi",boot.limine_config("0123456789abcdef","ram-usb-v19-laptop-probe-37d8c5d0-auto-return"))
        for filename in ("limine-binary/BOOTX64.EFI","kernel/srvros.elf","initramfs.tar"):
            path=self.root/"build"/filename
            path.parent.mkdir(parents=True,exist_ok=True)
            path.write_bytes(b"fixture")
        with patch.object(boot,"ROOT",self.root),patch.object(boot.subprocess,"check_output",side_effect=["test-revision\n",""]):
            release=boot.stage(wifi_capture=True,laptop_probe_volume="37d8c5d0")
        self.assertEqual(boot.verify(self.stage/release)["config_version"],version)
        with self.assertRaises(ValueError): boot.stage(wifi_capture=True)
        with self.assertRaises(ValueError): boot.stage(wifi_capture=True,hold_on_failure=True,laptop_probe_volume="37d8c5d0")
        with self.assertRaises(ValueError): boot.stage(wifi_capture=True,idle_capture=True,laptop_probe_volume="37d8c5d0")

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

    def test_failed_menu_policy_preserves_recovery_and_current(self):
        recovery = self.payload("desktop")
        boot.install()
        current = self.payload("probe")
        boot.install()
        paths = (self.snippet, self.cfg, self.base / "state.json")
        before = {path: path.read_bytes() for path in paths}
        staged = self.payload("next")

        def reject(release, previous):
            self.assertEqual((release, previous), (staged, recovery))
            self.assertIn(staged, self.snippet.read_text())
            raise ValueError("menu policy")

        with self.assertRaisesRegex(ValueError, "menu policy"):
            boot.install(staged, keep_previous=True, validate_menu=reject)
        self.assertEqual(before, {path: path.read_bytes() for path in paths})
        for release in (current, recovery):
            boot.verify(self.base / release, release)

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

    def test_pinned_recovery_retires_only_replaced_current(self):
        recovery = self.payload("desktop")
        boot.install(recovery)
        current = self.payload("first-trial")
        boot.install(current)
        unrelated = self.base / ("a" * 16)
        unrelated.mkdir()
        (unrelated / "keep").write_text("untracked")
        for version in ("second-trial", "third-trial"):
            new = self.payload(version)
            boot.install(new, keep_previous=True)
            self.assertFalse((self.base / current).exists())
            boot.install(new, keep_previous=True)
            self.assertEqual({p.name for p in self.base.iterdir() if p.is_dir()},
                             {recovery, new, unrelated.name})
            self.assertEqual((unrelated / "keep").read_text(), "untracked")
            current = new

    def test_pinned_recovery_retains_both_on_space_or_grub_failure(self):
        recovery = self.payload("desktop")
        boot.install(recovery)
        current = self.payload("first-trial")
        boot.install(current)
        new = self.payload("second-trial")
        paths = (self.snippet, self.cfg, self.base / "state.json")
        before = {p: p.read_bytes() for p in paths}
        with patch.object(boot.shutil, "disk_usage") as usage:
            usage.return_value.free = 32 * 1024 * 1024
            with self.assertRaisesRegex(RuntimeError, "32 MiB margin"):
                boot.install(new, keep_previous=True)
        self.assertFalse((self.base / new).exists())
        self.assertEqual(before, {p: p.read_bytes() for p in paths})
        self.fail_update = True
        with self.assertRaises(subprocess.CalledProcessError):
            boot.install(new, keep_previous=True)
        self.assertEqual(before, {p: p.read_bytes() for p in paths})
        for release in (current, recovery):
            boot.verify(self.base / release, release)
        self.fail_update = False
        boot.install(new, keep_previous=True)
        self.assertFalse((self.base / current).exists())
        boot.verify(self.base / recovery, recovery)
        boot.verify(self.base / new, new)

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
    def test_compact_trackpad_selects_matching_image(self):
        args = dict(workspace_volume="1234abcd", trackpad_run="0123456789abcdef", compact_trackpad=True)
        with self.assertRaises(ValueError):
            boot.stage(**args, desktop_io=True)
        with self.assertRaises(ValueError):
            boot.stage(compact_trackpad=True)
        for name in ("limine-binary/BOOTX64.EFI", "kernel/srvros.elf", "air62-desktop-image/initramfs.tar", "trackpad-capture/initramfs.tar", "trackpad-pointer/initramfs.tar"):
            path = self.root / "build" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(name.encode())
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            release = boot.stage(**args)
        directory = self.stage / release
        self.assertEqual((directory / "initramfs.tar").read_bytes(), b"trackpad-capture/initramfs.tar")
        self.assertEqual(boot.verify(directory)["config_version"], "ram-usb-v10-trackpad-1234abcd-0123456789abcdef")

        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            directory = self.stage / boot.stage(**args, pointer=True)
        self.assertEqual((directory / "initramfs.tar").read_bytes(), b"trackpad-pointer/initramfs.tar")
        self.assertEqual(boot.verify(directory)["config_version"], "ram-usb-v11-trackpad-1234abcd-0123456789abcdef")

        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            directory = self.stage / boot.stage(**args, pointer=True, gestures=True)
        self.assertEqual((directory / "initramfs.tar").read_bytes(), b"trackpad-pointer/initramfs.tar")
        self.assertEqual(boot.verify(directory)["config_version"], "ram-usb-v12-trackpad-1234abcd-0123456789abcdef")
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            directory = self.stage / boot.stage(**args, pointer=True, gestures=True, tap_typing=True)
        self.assertEqual((directory / "initramfs.tar").read_bytes(), b"trackpad-pointer/initramfs.tar")
        self.assertEqual(boot.verify(directory)["config_version"], "ram-usb-v50-trackpad-1234abcd-0123456789abcdef")
        with self.assertRaises(ValueError): boot.stage(**args,regular_trackpad=True)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            directory=self.stage/boot.stage(**args,tap_typing=True,regular_trackpad=True)
        self.assertEqual((directory/"initramfs.tar").read_bytes(),b"air62-desktop-image/initramfs.tar")
        cfg=(directory/"limine.conf").read_text()
        self.assertIn("srvros.trackpad-apps=0123456789abcdef",cfg)
        self.assertIn("srvros.trackpad-policy=0123456789abcdef",cfg)
        self.assertNotIn("srvros.trackpad=",cfg)
        with self.assertRaises(ValueError): boot.stage(**args,tap_typing=True,air62_light=True)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            directory=self.stage/boot.stage(**args,tap_typing=True,regular_trackpad=True,air62_light=True)
        cfg=(directory/"limine.conf").read_text()
        self.assertIn("srvros.trackpad-light=0123456789abcdef",cfg)
        self.assertNotIn("srvros.laptop-services=",cfg)

        self.assertNotIn("srvros.trackpad-power=",cfg)
        with self.assertRaises(ValueError): boot.stage(**args,tap_typing=True,regular_trackpad=True,air62_power=True)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            directory=self.stage/boot.stage(**args,tap_typing=True,regular_trackpad=True,air62_light=True,air62_power=True)
        cfg=(directory/"limine.conf").read_text()
        self.assertIn("srvros.trackpad-power=0123456789abcdef",cfg)
        self.assertIn("srvros.trackpad-light=0123456789abcdef",cfg)
        self.assertNotIn("srvros.battery=",cfg)

        self.assertNotIn("srvros.trackpad-sensors=",cfg)
        with self.assertRaises(ValueError): boot.stage(**args,air62_sensors=True)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            directory=self.stage/boot.stage(**args,tap_typing=True,regular_trackpad=True,
                                             air62_light=True,air62_power=True,air62_sensors=True)
        cfg=(directory/"limine.conf").read_text()
        self.assertIn("srvros.trackpad-sensors=0123456789abcdef",cfg)
        self.assertIn("srvros.trackpad-power=0123456789abcdef",cfg)
        self.assertNotIn("srvros.smc=",cfg)

        self.assertNotIn("srvros.trackpad-keys=",cfg)
        with self.assertRaises(ValueError): boot.stage(**args,air62_keys=True)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            directory=self.stage/boot.stage(**args,tap_typing=True,regular_trackpad=True,
                air62_light=True,air62_power=True,air62_sensors=True,air62_keys=True)
        cfg=(directory/"limine.conf").read_text()
        self.assertIn("srvros.trackpad-keys=0123456789abcdef",cfg)
        self.assertIn("srvros.trackpad-sensors=0123456789abcdef",cfg)
        self.assertNotIn("srvros.smc=",cfg)

        self.assertNotIn("srvros.trackpad-range=",cfg)
        with self.assertRaises(ValueError): boot.stage(**args,air62_range=True)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            directory=self.stage/boot.stage(**args,tap_typing=True,regular_trackpad=True,
                air62_light=True,air62_power=True,air62_sensors=True,air62_keys=True,air62_range=True)
        cfg=(directory/"limine.conf").read_text()
        self.assertIn("srvros.trackpad-range=0123456789abcdef",cfg)
        self.assertIn("srvros.trackpad-keys=0123456789abcdef",cfg)

        self.assertNotIn("srvros.trackpad-audio=",cfg)
        with self.assertRaises(ValueError): boot.stage(**args,air62_audio=True)
        with patch.object(boot, "ROOT", self.root), patch.object(
                boot.subprocess, "check_output", side_effect=["a"*40, ""]):
            directory=self.stage/boot.stage(**args,tap_typing=True,regular_trackpad=True,
                air62_light=True,air62_power=True,air62_sensors=True,air62_keys=True,air62_range=True,air62_audio=True)
        cfg=(directory/"limine.conf").read_text()
        self.assertIn("srvros.trackpad-audio=0123456789abcdef",cfg)
        self.assertIn("srvros.trackpad-range=0123456789abcdef",cfg)
        self.assertNotIn("srvros.audio=",cfg)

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
