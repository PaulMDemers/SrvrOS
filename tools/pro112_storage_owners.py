"""Pro11,2 Ubuntu storage controller dependents. Read sysfs only."""
from pathlib import Path
import re

from pro112_binding import require
from pro112_peer_routes import USB, SATA
from pro112_route_hold import text

# Pinned to this returned setup. Keys use root hub product (USB 2 or 3)
# and physical port chain. Never assume a USB bus number or /dev/sdX name.
TREE = {
    "2-0": ["1d6b:0002", "09:hub"],
    "2-1": ["0bda:8176", "ff:rtl8192cu"],
    "2-8": ["0a5c:4500", "09:hub"],
    "2-8.3": ["05ac:8289", "ff:btusb", "e0:btusb", "ff:btusb", "fe:-"],
    "2-12": ["05ac:0262", "03:usbhid", "03:usbhid", "03:bcm5974"],
    "3-0": ["1d6b:0003", "09:hub"],
    "3-2": ["13fe:6700", "08:usb-storage"],
    "3-4": ["05ac:8406", "08:usb-storage"],
}


def snapshot():
    pci = Path("/sys/bus/pci/devices")
    xhci, ahci = [(pci/name).resolve(strict=True) for name in (USB, SATA)]
    tree, storage = {}, {}
    for path in Path("/sys/bus/usb/devices").iterdir():
        dev = path.resolve(strict=True)
        if xhci not in dev.parents or ":" in path.name:
            continue
        root = xhci/dev.relative_to(xhci).parts[0]
        key = f"{int(text(root/'idProduct'), 16)}-{text(dev/'devpath')}"
        require(key not in tree and text(dev/"authorized") == "1", "ambiguous or disabled USB device")
        entries = [text(dev/"idVendor")+":"+text(dev/"idProduct")]
        interfaces = sorted(p for p in dev.iterdir() if (p/"bInterfaceNumber").exists())
        require(len(interfaces) == int(text(dev/"bNumInterfaces")), "incomplete USB interfaces")
        for number, interface in enumerate(interfaces):
            require(int(text(interface/"bInterfaceNumber"), 16) == number, "changed USB interface order")
            driver = interface/"driver"
            entries.append(text(interface/"bInterfaceClass")+":"+
                           (driver.resolve(strict=True).name if driver.exists() else "-"))
            if text(interface/"bInterfaceClass") == "08":
                storage[interface] = key
        tree[key] = entries

    queues = {}
    for node in Path("/sys/block").iterdir():
        disk = node.resolve(strict=True)
        if ahci in disk.parents:
            which = "sata"
        elif xhci in disk.parents:
            matches = [name for parent, name in storage.items() if parent in disk.parents]
            require(len(matches) == 1, "unknown USB disk")
            which = matches[0]
        else:
            continue
        require(which not in queues and not any((disk/"holders").iterdir()) and
                (disk/"device/driver").resolve(strict=True).name == "sd", "ambiguous storage owner")
        queues[which] = dict(dev=text(disk/"dev"), state=text(disk/"device/state"),
                             depth=int(text(disk/"device/queue_depth")), cache=text(disk/"queue/write_cache"),
                             fua=text(disk/"queue/fua"), empty=int(text(disk/"size")) == 0)
    return dict(tree=tree, queues=queues)


def audit(before, after, disks):
    require(before == after and before["tree"] == TREE, "USB topology or storage owner changed")
    queues = before["queues"]
    require(set(queues) == {"sata", "3-2", "3-4"}, "unaccounted disk")
    devices = {q["dev"] for q in queues.values()}
    require(len(devices) == 3 and all(re.fullmatch(r"[0-9]+:[0-9]+", d) for d in devices)
            and devices.isdisjoint(d["dev"] for d in disks.values())
            and queues["sata"]["dev"] == disks["root"]["parent"] == disks["efi"]["parent"]
            and queues["3-2"]["dev"] == disks["workspace"]["parent"], "storage binding changed")
    # Python equality alone accepts True == 1 on either side.
    for sample in (before, after):
        for name, q in sample["queues"].items():
            require(type(q["depth"]) is int and q["depth"] == (32 if name == "sata" else 1)
                    and q["state"] == "running" and q["fua"] == "0" and q["empty"] is (name == "3-4")
                    and q["cache"] == ("write back" if name == "sata" else "write through"),
                    "queue or cache policy changed")
    return dict(usb_devices=len(TREE)-2, usb_interfaces=sum(len(v)-1 for v in TREE.values())-2,
                xhci_dependents=["external_wifi", "hub", "bluetooth", "topcase", "workspace", "card_reader"],
                sata_write_back=True, storage_drain_proven=False, independent_input_proven=False)
