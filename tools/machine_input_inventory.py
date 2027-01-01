"""Compare the catalog's topcase hint with Linux USB topology, without claiming input."""
import argparse
import os
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parents[1]
CLI = ROOT / os.environ.get("MACHINE_INVENTORY", "build/tools/machine-inventory")
CONTROLLERS = {"0x0c0330": "xhci", "0x0c0320": "ehci"}


def attribute(path, pattern):
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    try:
        value = os.read(fd, 16).removesuffix(b"\n").lower()
    finally:
        os.close(fd)
    if not re.fullmatch(pattern, value):
        raise ValueError("invalid sysfs attribute")
    return value.decode("ascii")


def controller(device):
    # USB devices can be nested behind hubs. Never skip a PCI function
    # with unknown class to use an upstream bridge's class instead.
    for parent in device.parents[:10]:
        if re.fullmatch(r"[\da-f]{4}:[\da-f]{2}:[\da-f]{2}\.[0-7]", parent.name):
            return CONTROLLERS.get(attribute(parent / "class", rb"0x[0-9a-f]{6}"))
    return None


def compare_usb(root, topcase, expected):
    match = None
    try:
        with os.scandir(root) as devices:
            for count, entry in enumerate(devices, 1):
                if count > 4096:
                    return "incomplete"
                # Exclude root hubs (usb1) and interfaces (1-2:1.0).
                if not re.fullmatch(r"[0-9]+-[0-9]+(?:\.[0-9]+)*", entry.name):
                    continue
                device = Path(entry.path).resolve(strict=True)
                vendor = attribute(device / "idVendor", rb"[0-9a-f]{4}")
                product = attribute(device / "idProduct", rb"[0-9a-f]{4}")
                if f"{vendor}:{product}" == topcase:
                    if match is not None:
                        return "ambiguous"
                    match = device
    except (OSError, RuntimeError, ValueError):
        return "incomplete"
    if match is None:
        return "missing"
    try:
        actual = controller(match)
    except (OSError, ValueError):
        return "controller-unknown"
    if not actual:
        return "controller-unknown"
    return "matched" if actual == expected else "controller-mismatch"


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--expect", metavar="MODEL")
    parser.add_argument("--dmi-root", default="/sys/class/dmi/id")
    parser.add_argument("--usb-root", default="/sys/bus/usb/devices")
    args = parser.parse_args()
    cmd = [CLI, args.dmi_root]
    if args.expect is not None:
        cmd.extend(["--expect", args.expect])
    try:
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=5)
        fields = dict(item.split("=", 1) for item in result.stdout.split())
        if fields.get("source") != "linux-dmi" or fields.get("mode") != "observation-only":
            raise ValueError("invalid inventory output")
    except (OSError, subprocess.TimeoutExpired, ValueError):
        print("source=linux-dmi status=unavailable mode=observation-only")
        return 1
    print(result.stdout, end="")
    if result.returncode or fields.get("status") != "matched":
        return 1
    status = compare_usb(args.usb_root, fields.get("topcase"), fields.get("input"))
    print(f"source=linux-usb status={status} mode=observation-only")
    return int(status != "matched")


if __name__ == "__main__":
    raise SystemExit(main())
