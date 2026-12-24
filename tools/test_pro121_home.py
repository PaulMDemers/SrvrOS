"""Lock the native offline gate to the exact staged Home profile."""
from pathlib import Path
import subprocess
import tempfile
import unittest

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

    def test_scan_pair(self):
        kernel = (b"pro121-home: refused pro121-home-scan: v2 active= pro121-home-scan: updates= "
                  b"pro121-cache: result= wake=0 writes=0 grants=0 pro121-scan-check: active=")
        desktop = b"deskd: Pro Home scanline hints v2, shared wait 10000 us"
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
