"""Lock the native offline gate to the exact staged Home profile."""
import io
import subprocess
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import hardware_boot as boot


class ProHomeTests(unittest.TestCase):
    def test_exclusive(self):
        for other in (dict(pro121_events=True), dict(pro121_auto=True),
                      dict(desktop_network=True), dict(desktop_scale=2),
                      dict(pro121_wifi_start=True)):
            with self.subTest(other=other), self.assertRaises(ValueError):
                boot.stage(pro121_home=True, desktop_volume="8adf57e0", **other)
        with self.assertRaises(ValueError):
            boot.stage(pro121_home=True, desktop_volume="12345678")

    kernel = (b"pro121-home: refused pro121-home-scan: v2 active= pro121-home-scan: updates= "
              b"pro121-cache: result= wake=0 writes=0 grants=0 pro121-scan-check: active=")
    desktop = b"deskd: Pro Home scanline hints v2, shared wait 10000 us"
    flip_kernel = kernel + b" pro121-flip: ready, two 2560x1600 surfaces pro121-flip: frames="
    flip_desktop = desktop + b" deskd: gfx-present begin"

    def test_home_pair(self):
        kernel, desktop = self.flip_kernel, self.flip_desktop
        with self.assertRaises(ValueError):
            boot.check_pro121_home_pair(self.kernel, desktop)
        with self.assertRaises(ValueError):
            boot.check_pro121_home_pair(kernel, self.desktop)
        boot.check_pro121_home_pair(kernel, desktop)
        # The experimental v1 build used bit 7, now owned by Pro11,2.
        with self.assertRaises(ValueError):
            boot.check_pro121_home_pair(kernel, desktop.replace(b" v2", b""))
        for wrong in (kernel.replace(b"v2 ", b""), kernel.replace(b"wake=0", b"wake=1"), kernel+b"pro121-gt:",
                      kernel+b"pro121-cycle:", kernel+b"pro121-publish:", b""):
            with self.assertRaises(ValueError):
                boot.check_pro121_home_pair(wrong, desktop)
        with self.assertRaises(ValueError):
            boot.check_pro121_home_pair(kernel, b"")

    def test_flip_stage(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(boot, "ROOT", Path(tmp)), \
                patch.object(boot, "STAGE", Path(tmp) / "stage"):
            build = boot.ROOT / "build"
            for name in ("limine-binary", "pro121-home"):
                (build / name).mkdir(parents=True)
            loader = build / "limine-binary/BOOTX64.EFI"
            loader.write_bytes(b"test loader")
            flip = build / "pro121-home/srvros.elf"
            flip.write_bytes(self.flip_kernel + b" debug")
            with tarfile.open(build / "pro121-home/initramfs.tar", "w") as image:
                image.addfile(tarfile.TarInfo("./init"))
                member = tarfile.TarInfo("./srvros.exfat")
                member.size = len(self.flip_desktop)
                image.addfile(member, io.BytesIO(self.flip_desktop))

            def strip(command, *, check):
                self.assertTrue(check)
                self.assertEqual(command[:2], ["objcopy", "--strip-debug"])
                target = Path(command[2])
                self.assertEqual(target.parent.parent, boot.STAGE)
                self.assertEqual(target.read_bytes(), flip.read_bytes())
                target.write_bytes(self.flip_kernel)

            with patch.object(boot, "PRO121_WAKE_LOADER", boot.digest(loader)), \
                    patch.object(boot.subprocess, "check_output", side_effect=["a"*40, ""]), \
                    patch.object(boot.subprocess, "run", side_effect=strip) as objcopy:
                staged = boot.STAGE / boot.stage(pro121_home=True, desktop_volume="8adf57e0")
                objcopy.assert_called_once()
            self.assertEqual((staged / "srvros.elf").read_bytes(), self.flip_kernel)
            self.assertEqual(flip.read_bytes(), self.flip_kernel + b" debug")
            self.assertEqual(boot.verify(staged)["config_version"], "ram-usb-v1-pro121-home-desktop-8adf57e0")

    def test_native_gate(self):
        version = "ram-usb-v1-pro121-home-desktop-8adf57e0"
        self.assertEqual(boot.DESKTOP_RE.fullmatch(version)[1], "8adf57e0")
        config = boot.limine_config("0123456789abcdef", version)
        line = config.split("cmdline: ")[1].splitlines()[0]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "recipe"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-I", boot.ROOT,
                            "-x", "c", "-", "-o", exe], input=b'''
#include "kernel/src/drivers/pro121_home.h"
int main(int argc, char **argv) {
    return argc != 2 || !pro121_home_recipe(argv[1]);
}
''', check=True)
            subprocess.run([exe, line], check=True)
            for bad in (line + " srvros.bcm43602-fw=start", line + " srvros.desktop=trial",
                        line.replace("8adf57e0", "12345678"), line.replace("012345", "01234G"),
                        line.replace("dma=engines", "dma=observe"), line[:-1], ""):
                self.assertEqual(subprocess.run([exe, bad]).returncode, 1, bad)
