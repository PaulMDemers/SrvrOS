#!/usr/bin/env python3
"""Build the SrvrOS npm disk or exercise a clean install from registry.npmjs.org."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from node_linux_apps import App, Reader, guest, npm_programs, pack_npm, stage_npm


# Independent expectations for the two public tarballs. Nothing from the
# installed tree or guest cache is used to populate the input image.
PACKAGES = {
    "is-odd": ("3.0.1", "sha512-CQpnWPrDwmP1+SMHXZhtLtJv90yiyVfluGsX5iNCVkrhQtU3TQHsUWPG9wkdk9Lgd5yNpAg9jQEo90CBaXgWMA=="),
    "is-number": ("6.0.0", "sha512-Wu1VHeILBK8KAWJUAiSZQX94GmOE45Rg6/538fKwiloUu21KncEkYGPqob2oSZ5mUT73vLGrHQjKw3KMPwfDzg=="),
}


def image(args):
    with tempfile.TemporaryDirectory(dir=args.build) as tmp:
        root = Path(tmp)
        npm = stage_npm(args.npm, root)
        app = root / "demo.app"
        shutil.copytree(args.app, app)
        # Exercise npm's native package installation and module resolution.
        native = root / "lane-totals"
        shutil.copytree(args.app.parent / "lane-totals", native)
        shutil.copyfile(args.addon, native / "totals.node")
        (app / "lane-totals.tgz").write_bytes(pack_npm(native))
        subprocess.run([sys.executable, Path(__file__).with_name("mk_exfat_image.py"),
                        args.build / "npm.exfat", "--node-npm",
                        *npm_programs(args), f"--bundle={npm}", f"--bundle={app}"],
                       check=True)


def verify_disk(disk):
    with disk.open("rb") as source:
        source.seek(100)
        reader = Reader(source, f"{int.from_bytes(source.read(4), 'little'):08x}")

        def child(directory, name):
            return next(entry for key, _, entry in reader.directory(*directory) if name == key)

        def read(path):
            info = (reader.root,)
            for name in ("apps/demo.app/" + path).split("/"):
                info = reader.stream_info(child(info, name))
            return json.loads(b"".join(part for _, part in reader.chunks(*info)))

        packages = read("package-lock.json")["packages"]
        for name, (version, integrity) in PACKAGES.items():
            key = f"node_modules/{name}"
            url = f"https://registry.npmjs.org/{name}/-/{name}-{version}.tgz"
            entry = packages[key]
            if (entry["version"] != version or entry["resolved"] != url or
                    entry["integrity"] != integrity or read(key + "/package.json")["version"] != version):
                raise RuntimeError(f"unexpected installation of {name}")
        native = packages["node_modules/lane-totals"]
        if (native["resolved"] != "file:lane-totals.tgz" or not native["hasInstallScript"]
                or read("node_modules/lane-totals/package.json")["main"] != "totals.node"):
            raise RuntimeError("unexpected native package installation")
        if read("report.json") != {"east": 1075, "west": 830}:
            raise RuntimeError("incorrect shipment totals")


def test(args):
    with tempfile.TemporaryDirectory(dir=args.disk.parent) as tmp:
        disk = Path(tmp) / "npm.exfat"
        shutil.copyfile(args.disk, disk)
        # npm is still resident when postinstall starts a second full Node
        # image. Use the same 1 GiB VirtIO configuration as the workspaces.
        with guest(args, disk, memory="1024M", virtio_disk=True) as (serial, _):
            check = App(serial, "/fat/apps/demo.app/check.js")
            check.finish(0, "spawn checks passed", timeout=300)
            install = App(serial, "-C /fat/apps/demo.app install --no-audit --no-fund "
                          "--no-progress --foreground-scripts --loglevel=http", program="npm")
            install.finish(0, "prepared shipping lanes", timeout=1200)
            for name, (version, _) in PACKAGES.items():
                url = f"https://registry.npmjs.org/{name}/-/{name}-{version}.tgz"
                if ("GET 200 " + url).encode() not in install.data:
                    raise RuntimeError(f"no successful registry transfer for {name}")
            app = App(serial, "/fat/apps/demo.app/report.js")
            app.finish(0, "addon checks passed", "shipment grams 1075 830", timeout=300)
        verify_disk(disk)
    print("node-npm: registry, lifecycle scripts, Node-API and exFAT readback passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(required=True)
    build = commands.add_parser("image")
    for name in ("build", "npm", "app", "addon", "sh", "env"):
        build.add_argument("--" + name, required=True, type=Path)
    build.set_defaults(run=image)
    check = commands.add_parser("test")
    check.add_argument("--disk", type=Path, required=True)
    check.add_argument("--iso", required=True)
    check.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    check.add_argument("--kvm", action="store_true")
    check.set_defaults(run=test)
    args = parser.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
