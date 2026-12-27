#!/usr/bin/python3
"""Attended, offline USB-to-USB trial. Ubuntu only opens disks for reading."""
import argparse
import datetime
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import struct
import subprocess
import sys
import tempfile

from gi.repository import Gio, GLib

import selfhost_pair_grub as grub

# The writer places 33 sectors of backup metadata at the end of the medium.
IMAGE_BYTES = 208 << 20
HEADER = 34 * 512
FOOTER = 33 * 512
# Install a copy next to the machine-local pair.json and link it from Desktop.
# Keep receipts and disk identities outside the checkout.
STATE = Path(__file__).resolve().parent
FIELDS = "NAME,MAJ:MIN,TYPE,TRAN,RM,RO,SIZE,LOG-SEC,SERIAL,START,PARTUUID,UUID,FSTYPE,MOUNTPOINTS"


def require(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def output(*command):
    return subprocess.check_output(command, text=True).strip()


def save(path, data):
    with tempfile.NamedTemporaryFile(mode="w", dir=path.parent, delete=False) as f:
        json.dump(data, f, indent=2)
        f.write("\n")
        f.flush()
        os.fsync(f.fileno())
    os.replace(f.name, path)
    directory = os.open(path.parent, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(directory)
    finally:
        os.close(directory)


def layout(disk, config):
    name = disk["name"]
    require(re.fullmatch(r"sd[a-z]+", name) and disk["type"] == "disk" and
            disk["tran"] == "usb" and disk["rm"] and not disk["ro"] and
            disk["log-sec"] == 512 and disk["size"] == config["sectors"]*512 and
            not any(disk["mountpoints"]), f"Unexpected disk geometry or mount for {name}")
    children = disk.get("children", [])
    if not children:
        require(not disk["fstype"] and not disk["uuid"], f"Unexpected signature on {name}")
        return "blank"
    require(len(children) == 1, f"Unexpected partition count on {name}")
    p = children[0]
    require(p["name"] == name+"1" and p["type"] == "part" and
            p["start"] == 2048 and p["size"] == 206 << 20 and
            p["partuuid"] == config["esp_partuuid"] and p["fstype"] == "vfat" and
            p["uuid"] == config["esp_uuid"], f"Unexpected EFI partition on {name}")
    return "image"


def inventory(config):
    disks = json.loads(output("lsblk", "-bJ", "-o", FIELDS))["blockdevices"]
    result = {}
    for disk in disks:
        if disk["tran"] != "usb" or disk["type"] != "disk":
            continue
        serial = disk["serial"]
        require(serial in (config["seed"], config["target"]) and serial not in result,
                "Unexpected or duplicate USB disk. Disconnect other storage.")
        disk["layout"] = layout(disk, config)
        sysdir = Path("/sys/class/block")/disk["name"]
        disk["sequence"] = int((sysdir/"diskseq").read_text())
        result[serial] = disk

    # GRUB searches all visible media by FAT UUID, including internal disks.
    def matches(d):
        same = (d.get("uuid") or "").upper() == config["esp_uuid"].upper()
        return int(same) + sum(matches(child) for child in d.get("children", []))

    # The writer clones the FAT ID. Two known images can only enter collection.
    copies = sum(d["layout"] == "image" for d in result.values())
    require(sum(matches(d) for d in disks) == copies,
            "Duplicate EFI volume ID outside this USB pair. Disconnect other storage.")
    return result


def snapshot(devices):
    return {s: (d["name"], d["maj:min"], d["sequence"], d["layout"])
            for s, d in devices.items()}


def open_readonly(disk):
    path = "/dev/"+disk["name"]
    try:
        return os.open(path, os.O_RDONLY | os.O_EXCL)
    except PermissionError:
        pass
    bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
    result, fds = bus.call_with_unix_fd_list_sync(
        "org.freedesktop.UDisks2", "/org/freedesktop/UDisks2/block_devices/"+disk["name"],
        "org.freedesktop.UDisks2.Block", "OpenDevice",
        GLib.Variant("(sa{sv})", ("r", {"flags": GLib.Variant("i", os.O_EXCL)})),
        GLib.VariantType.new("(h)"), Gio.DBusCallFlags.ALLOW_INTERACTIVE_AUTHORIZATION,
        115000, None, None)
    return fds.get(result.unpack()[0])


def check_descriptor(fd, disk):
    info = os.fstat(fd)
    require(stat.S_ISBLK(info.st_mode) and
            info.st_rdev == os.makedev(*map(int, disk["maj:min"].split(":"))) and
            fcntl.fcntl(fd, fcntl.F_GETFL) & os.O_ACCMODE == os.O_RDONLY,
            "Unexpected device descriptor")
    # Linux BLKGETDISKSEQ, BLKGETSIZE64 and BLKSSZGET.
    for code, fmt, wanted in ((0x80081280, "Q", disk["sequence"]),
                              (0x80081272, "Q", disk["size"]), (0x1268, "I", 512)):
        require(struct.unpack(fmt, fcntl.ioctl(fd, code, bytes(struct.calcsize(fmt))))[0] == wanted,
                "Device changed or was reconnected")


def check_ranges(fd, config, blank):
    total = config["sectors"]*512
    hashes = {}
    zeros = bytes(1 << 20)
    for key, first, end in (("header", 0, HEADER), ("backup", total-FOOTER, total),
                            ("payload", HEADER, IMAGE_BYTES-FOOTER)):
        digest = hashlib.sha256()
        for pos in range(first, end, len(zeros)):
            n = min(len(zeros), end-pos)
            data = os.pread(fd, n, pos)
            require(len(data) == n, f"Short read at {pos}")
            if blank:
                require(data == zeros[:n], f"Target is not blank in the region at {pos}. Stop.")
            digest.update(data)
        hashes[key] = digest.hexdigest()
        if not blank:
            require(hashes[key] == config["sha256"][key], f"{key} differs from the verified seed")
    return hashes


def inspect(config, devices, serial, expected):
    disk = devices[serial]
    require(disk["layout"] == expected, f"Wrong layout on USB ending {serial[-4:]}")
    print(f"Reading {disk['name']} ending {serial[-4:]} ({expected}). Authenticate in Ubuntu if prompted.", flush=True)
    for part in disk.get("children", []):
        if any(part["mountpoints"]):
            require(snapshot(inventory(config)) == snapshot(devices), "USB devices changed")
            subprocess.run(["udisksctl", "unmount", "--no-user-interaction", "-b",
                            "/dev/"+part["name"]], check=True)
    fd = open_readonly(disk)
    try:
        check_descriptor(fd, disk)
        hashes = check_ranges(fd, config, expected == "blank")
        check_descriptor(fd, disk)
    finally:
        os.close(fd)
    require(snapshot(inventory(config)) == snapshot(devices), "USB devices changed during checks")
    print(f"PASS  {serial[-4:]}  {expected} verified across all {IMAGE_BYTES:,} write bytes")
    return hashes


def recovery(config):
    require(Path("/sys/class/dmi/id/product_name").read_text().strip() == config["model"],
            "Different machine")
    entries = output("efibootmgr")
    require("BootNext:" not in entries and "BootOrder: 0000," in entries and
            "Boot0000* Ubuntu" in entries and Path("/boot/efi/EFI/ubuntu/shimx64.efi").is_file(),
            "Check Ubuntu recovery or pending BootNext before testing")
    managed = Path("/boot/efi/EFI/srvros")
    require(json.loads((managed/"state.json").read_text()) == config["recovery"],
            "Installed recovery changed")
    for slot in ("current", "previous"):
        base = managed/config["recovery"][slot]
        for file, digest in json.loads((base/"manifest.json").read_text())["sha256"].items():
            require(hashlib.sha256((base/file).read_bytes()).hexdigest() == digest,
                    f"Recovery mismatch in {slot} {file}")
    return entries


def launcher():
    return "~/Desktop/" + Path(sys.argv[0]).name


def usb_path(route):
    return next((part for part in reversed(Path(route).parts)
                 if re.fullmatch(r"\d+-\d+(?:\.\d+)*", part)), "")


def describe(config, devices, identify=False):
    require(devices, "Connect either trial stick to identify it.")
    routes = {}
    for key, role in (("seed", "Original"), ("target", "Second")):
        serial = config[key]
        disk = devices.get(serial)
        if disk is None:
            print(f"{role} stick is disconnected.")
            continue
        route = (Path("/sys/class/block")/disk["name"]).resolve()
        routes[serial] = str(route)
        port = usb_path(route)
        where = f"USB path {port}" if port else "USB port unknown"
        if port and "." in port:
            where = f"hub port {port.rsplit('.', 1)[1]} ({port})"
        layout = "EFI partition" if disk["layout"] == "image" else "no partition"
        print(f"{role} stick on {where}, /dev/{disk['name']}, ending {serial[-4:]}, {layout}")
    if identify and len(devices) == 2:
        print("If the ports are unmarked, safely eject one stick in Ubuntu and remove it.")
        print(f"Run {launcher()} --identify again to identify the remaining stick.")
    return routes


def card(config, option=False, routes=None):
    def label(key):
        serial = config[key]
        port = usb_path((routes or {}).get(serial, ""))
        if "." in port:
            return f"{serial[-4:]} on hub port {port.rsplit('.', 1)[1]}"
        return serial[-4:]

    count = config["sectors"]
    first = ("Hold Option and choose external EFI Boot." if option else
             "Leave Option released. GRUB selects SrvrOS USB trial once.")
    second = ("Hold Option and choose external EFI Boot." if option else
              "Select SrvrOS USB trial manually in GRUB within five seconds.")
    checksum = ""
    if config.get("cksum"):
        checksum = f"""
   run /fat/bin/cksum /build/sdk/system/srvros.img
   STOP unless the result starts with {config['cksum']} {IMAGE_BYTES}."""
    return f"""
PHOTOGRAPH THIS CARD. Use AC. Boot {label('seed')}.
   Blank target {label('target')}.
1. {first}
   Skip current and previous. At srv> type block
   Expect TWO usb disks with {count} blocks each and ONE usbNp1.
   The disk WITH p1 is the seed. STOP if unsure. Photograph the listing.
2. Type
   run /fat/bin/sh /build/sdk/rebuild.sh usb
   Wait for USB complete, SELFHOST_COMPLETE and status=0. Photograph it.{checksum}
3. Type block again. Use ONLY the line for the disk WITHOUT a partition.
   If usb0p1 exists and usb1 is empty:  usbwrite usb1 {count} ERASE
   If usb1p1 exists and usb0 is empty:  usbwrite usb0 {count} ERASE
   Wait for usbwrite: verified and the prompt. Photograph it. Type poweroff
4. When off, remove original {label('seed')}. Keep {label('target')}.
   {second}
   Type block, then fsck /build, then fsck /fat
   Photograph the single USB disk and clean checks. Type reboot for Ubuntu.
5. Back in Ubuntu run {launcher()} with the second stick or both.
On error, photograph the last screen. Do not repeat a partial write.
Return to Ubuntu and run {launcher()} --report
If poweroff fails, reboot to Ubuntu and shut down before removing a drive.
Ubuntu is the default. Never disconnect a disk during a write.
"""


def plan(config, devices):
    seed, target = config["seed"], config["target"]
    require(all(d["serial"] == key for key, d in devices.items()), "Drive identity mismatch")
    require(target in devices, f"Connect the second drive ending {target[-4:]}")
    if devices[target]["layout"] == "image":
        require(seed not in devices or devices[seed]["layout"] == "image",
                "Unexpected blank original drive")
        return "return"
    require(seed in devices, f"Leave the blank drive connected and add the seed ending {seed[-4:]}")
    require(devices[seed]["layout"] == "image", "The seed has no EFI partition")
    return "start"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--identify", action="store_true", help="show each drive's role and hub port without opening it")
    mode.add_argument("--cleanup", action="store_true", help="remove only this trial's GRUB selection and entry")
    parser.add_argument("--option", action="store_true", help="use the Mac Option picker instead of GRUB")
    mode.add_argument("--check", action="store_true", help="check devices without offering a reboot")
    mode.add_argument("--card", action="store_true", help="display instructions only")
    mode.add_argument("--report", action="store_true", help="record a failed or incomplete attempt")
    args = parser.parse_args()
    if not (STATE/"pair.json").is_file():
        parser.error("Run the installed copy beside the private pair.json for this machine.")
    config = json.loads((STATE/"pair.json").read_text())
    if config["seed"] == config["target"] or config["sectors"] < IMAGE_BYTES//512:
        parser.error("Invalid disk pairing")
    if args.card:
        print(card(config, args.option))
        return
    if args.identify:
        try:
            describe(config, inventory(config), identify=True)
        except (RuntimeError, OSError, subprocess.CalledProcessError) as e:
            parser.error(str(e))
        return
    os.umask(0o077)
    boot = Path("/proc/sys/kernel/random/boot_id").read_text().strip()
    when = datetime.datetime.now().astimezone()
    path = STATE/(when.strftime("%Y%m%d-%H%M%S-%f")+".json")
    record = dict(when=when.isoformat(), ubuntu_boot_id=boot, config=config, reboot_requested=False)
    print("Local trial record:", path)
    record["boot_method"] = "option" if args.option else "grub"
    lock = (STATE/".trial.lock").open("a")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if args.cleanup:
            grub.cleanup(config)
            record["status"] = "GRUB cleanup complete"
            return
        for previous in sorted(STATE.glob("20*.json"), reverse=True):
            entry = json.loads(previous.read_text())
            if (entry.get("config") == config and entry.get("reboot_requested") and
                    entry.get("ubuntu_boot_id") != boot and entry.get("action") == "start"):
                record["prior_launch"] = previous.name
                print("Last matching launch:", previous.name)
                break
        record["next_entry_before"] = grub.read_env().get("next_entry", "")
        if args.report:
            record["status"] = "operator reported incomplete"
            record["notes"] = input("Last completed step and error: ")
            save(path, record)
            grub.cleanup(config)
            record["recovery"] = recovery(config)
            return
        record["recovery"] = recovery(config)
        devices = inventory(config)
        record["devices"] = devices
        record["routes"] = describe(config, devices)
        seed, target = config["seed"], config["target"]
        action = plan(config, devices)
        record["action"] = action
        if action == "return":
            record["target"] = inspect(config, devices, target, "image")
            if seed in devices:
                record["seed"] = inspect(config, devices, seed, "image")
            record["status"] = "target matches seed"
            save(path, record)
            print("All written bytes on the second drive match the verified seed.")
            if not args.check:
                grub.cleanup(config)
                record["observations"] = input("What did the build, usbwrite and target-only boot show? ")
                record["operator_saw_target_boot"] = (
                    input("Did the second drive reach srv> with the first removed? Type YES if seen: ") == "YES")
            print("Native boot evidence requires your observations or photos.")
            return
        require(not record["next_entry_before"], "GRUB has a pending one-shot selection")
        require(Path("/sys/class/power_supply/ADP1/online").read_text().strip() == "1",
                "Connect AC power")
        if config.get("cksum") or (STATE/"VM_PASS").exists():
            require((STATE/"VM_PASS").read_text().strip() == config["base"],
                    "Missing exact image rehearsal record")
        if not args.option:
            record["grub"] = grub.check(config)
        record["seed"] = inspect(config, devices, seed, "image")
        record["target"] = inspect(config, devices, target, "blank")
        record["status"] = "ready, awaiting operator"
        record["checklist"] = card(config, args.option, record["routes"])
        save(path, record)
        print(record["checklist"])
        if args.check or not sys.stdin.isatty():
            return
        if input("Card photographed and work saved? Type REBOOT to start or Enter to stop: ") != "REBOOT":
            return

        def ready():
            latest = inventory(config)
            require(snapshot(latest) == snapshot(devices), "USB devices changed, run checks again")
            require(not any(any(part["mountpoints"]) for d in latest.values()
                            for part in d.get("children", [])), "A USB disk was mounted again")
            require(recovery(config) == record["recovery"], "Boot configuration changed")
            record.update(status="attended trial requested", reboot_requested=True, checklist_captured=True)
            save(path, record)

        if args.option:
            require(not grub.read_env().get("next_entry"), "GRUB selection changed")
            ready()
            print("Hold Option and select EFI Boot.", flush=True)
            subprocess.run(["systemctl", "reboot"], check=True)
        else:
            grub.reboot(config, record["grub"], ready)
    except (Exception, KeyboardInterrupt) as e:
        record.update(status="incomplete", reboot_requested=False, error=str(e) or "interrupted")
        print("STOP:", record["error"], file=sys.stderr)
        print(f"If returning from a failed trial, run {launcher()} --report", file=sys.stderr)
        sys.exit(1)
    finally:
        save(path, record)
        lock.close()


if __name__ == "__main__":
    main()
