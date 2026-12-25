"""Collect the Ubuntu comparison or verify a separate SrvrOS route diagnostic."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import subprocess

import pro112_fence
from pro112_binding import PIN, require

CARD, PORT, SMBUS = "0000:02:00.0", "0000:00:1c.2", "0000:00:1f.3"
ACPI = {"DMAR": PIN,
        "APIC": "5b9cee351aa26815fec5ff1667a7a2c857f1ae85382c7c952ed43dc6aff56a6d",
        "DSDT": "6df97efd56060763928f2142ffc0cab55e2deb1cf4b04164bc3ad85b31eff131"}
MESSAGES = ("DMAR: dmar1: reg_base_addr fed91000 ver 1:0 cap d2008020660462 ecap f010da",
            "DMAR-IR: IOAPIC id 2 under DRHD base  0xfed91000 IOMMU 1",
            "DMAR-IR: HPET id 0 under DRHD base 0xfed91000",
            "DMAR-IR: Enabled IRQ remapping in x2apic mode",
            "iommu: Default domain type: Translated", "DMAR: dmar1: Using Queued invalidation")


def text(path):
    return path.read_text().strip()


def snapshot():
    root = Path("/sys/class/iommu/dmar1")
    unit = root/"intel-iommu"
    require(text(Path("/sys/class/dmi/id/product_name")) == "MacBookPro11,2" and
            [text(unit/k) for k in ("address", "cap", "ecap")] ==
            ["fed91000", "d2008020660462", "f010da"], "wrong model or remapper")
    nodes = root/"devices"
    group = nodes/CARD/"iommu_group"
    devices = {}
    for p in sorted(nodes.iterdir()):
        # Conventional header only. No BAR, ECAM mapping or configuration writes.
        with (p/"config").open("rb") as f:
            h = f.read(64)
        require(len(h) == 64 and h[:2] != b"\xff\xff", "PCI header unavailable")
        devices[p.name] = dict(identity=h[:4].hex(), command=int.from_bytes(h[4:6], "little"),
                               pin=h[61], irq=int(text(p/"irq")), parent=p.resolve(strict=True).parent.name)
    irq = Path("/sys/kernel/irq/18")
    return dict(boot=text(Path("/proc/sys/kernel/random/boot_id")), devices=devices,
                group=sorted(p.name for p in (group/"devices").iterdir()), domain=text(group/"type"),
                interrupt=[text(irq/k) for k in ("chip_name", "hwirq", "type", "actions")])


def compare(first, last, messages):
    require(first == last, "changed Ubuntu route")
    require(all(messages.count(line) == 1 for line in MESSAGES), "missing or repeated DMAR evidence")
    nodes = first["devices"]
    require(len(nodes) == 22 and all(n in nodes for n in
            (PORT, CARD, SMBUS, "0000:00:14.0", "0000:04:00.0")), "include-all inventory")
    require(nodes[CARD]["parent"] == PORT and nodes[PORT]["identity"] == "8680148c" and
            first["group"] == [CARD] and first["domain"] == "DMA-FQ", "PCI route or group")
    shared = sorted(k for k, v in nodes.items() if v["irq"] == 18)
    require(shared == sorted([SMBUS, CARD]) and
            first["interrupt"] == ["IR-IO-APIC", "18", "level", "i801_smbus"], "shared GSI 18")
    for name, identity, pin in ((CARD, "e414a043", 1), (SMBUS, "8680228c", 3)):
        require(nodes[name]["pin"] == pin and nodes[name]["identity"] == identity,
                "unexpected PCI pin or source")
    return dict(ubuntu=first, boot_messages=list(MESSAGES), shared_gsi18=shared,
                bus_master_enabled=[k for k, v in nodes.items() if v["command"] & 4],
                srvros_isolation_proven=False)


def ubuntu(directory):
    for name, digest in ACPI.items():
        data = (directory/(name+".dat")).read_bytes()
        require(hashlib.sha256(data).hexdigest() == digest, "unexpected archived " + name)
    # On this pinned DSDT, PICM selects AR06 for RP03 and AR00 for PCI0.
    # Validate the corresponding live pins, interrupt controller and other user.
    first = snapshot()
    log = subprocess.check_output(["journalctl", "-k", "-b", "-o", "cat", "--no-pager",
                                   "--grep=DMAR|iommu: Default"], text=True)
    return compare(first, snapshot(), log.splitlines())


def receipts(boot, final, *, irqquiet=False):
    times = pro112_fence.states(boot, final)["checked_us"]
    apic = "ioapic: id=2 max_redir=23 phys=0x00000000fec00000 gsi_base=0"
    for log, count in ((boot, 3), (final, 4)):
        rows = [s for s in log.splitlines() if s.startswith(
            ("irq:", "pro112-serial:", "acpi: ioapic", "ioapic:", "pro112-route", "pro112-fence",
             "xhci: firmware handoff=", "workspace-log: snapshot=boot.log ",
             "workspace-log: durable snapshot=boot.log "))]
        expected = ["irq: pic masked", "acpi: ioapic id=2 addr=0x00000000fec00000 gsi_base=0",
                    apic, "pro112-serial: receive_irq=0 route=none" if irqquiet else
                    "ioapic: irq=4 gsi=4 vector=36 flags=0x0000000000000000"]
        snapshots = [s for s in rows if s.startswith("workspace-log: snapshot=boot.log ")]
        require(len(snapshots) == 1, "boot snapshot count")
        match = re.fullmatch(r"workspace-log: snapshot=boot.log monotonic_us=([1-9][0-9]*) "
                             r"total_before=[1-9][0-9]* tail_limit=262144", snapshots[0])
        require(match and times[2] < int(match[1]) < times[3], "boot snapshot outside hold")
        if count == 3:
            snapshot = snapshots[0]
            saved = int(match[1])
        else:
            require(snapshot == snapshots[0], "changed boot snapshot")
        for phase in range(count):
            route = f"pro112-route: phase={phase} gsi=18 masked=1 msi=0 rp_msi=0 denied=0"
            fence = next(s for s in rows if s.startswith(f"pro112-fence-state: phase={phase} "))
            expected.extend([route, fence] if phase else [fence, route])
            if phase == 2:
                expected.extend([next(s for s in rows if s.startswith("pro112-fence: ")),
                                 "xhci: firmware handoff=OS-owned", "irq: enabling interrupts", snapshot])
                if count == 4:
                    expected.append(f"workspace-log: durable snapshot=boot.log monotonic_us={saved}")
        if count == 4:
            expected.append(next(s for s in rows if s.startswith("pro112-fence-end: ")))
        require(rows == expected, "missing, changed or reordered route receipt")
    return dict(gsi=18, masked_samples=4, boot_snapshot_us=saved,
                hold_to_exit_us=times[3]-times[2], interrupt_enable_inside_hold=True,
                continuous_dma_proven=False, continuous_irq_proven=False)


def verify(folder):
    result = pro112_fence.verify(folder)
    result["route"] = receipts(*[(folder/f).read_text() for f in ("boot.log", "exit.log")])
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--ubuntu", type=Path, metavar="ARCHIVED_ACPI")
    group.add_argument("--session", type=Path)
    args = parser.parse_args()
    print(json.dumps(ubuntu(args.ubuntu) if args.ubuntu else verify(args.session), indent=2))
