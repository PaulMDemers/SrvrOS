"""Strict decoder for the Pro12,1 RAM desktop's observational DMA audit."""
import re

TARGETS = [(160, "00:14.0", "xhci"), (216, "00:1b.0", "hda"),
           (1024, "04:00.0", "ahci"), (512, "02:00.0", "camera")]
FIELDS = {
    "xhci": "run halted resetting not_ready command_running",
    "hda": "link corb rirb position streams running",
    "ahci": "enabled ports start fis list_running receive_running issued_or_active",
}


def check(value, reason):
    if not value:
        raise ValueError(reason)


def decode(records, owners, functions):
    lines = iter(records)

    def read(prefix, fields):
        keys = fields.split()
        pattern = "bcm43602-" + prefix + ": " + " ".join(k + r"=(\d+)" for k in keys)
        m = re.fullmatch(pattern, next(lines, ""))
        check(m, f"Missing or malformed {prefix} record")
        return dict(zip(keys, map(int, m.groups())))

    engines = {}
    for rid, name, kind in TARGETS:
        row = read("engine", "rid command power pending")
        check(row["rid"] == rid and row["command"] == functions[name]["early"] and
              row["power"] <= 4 and row["pending"] <= 2, f"Unexpected {kind} PCI state")
        engines[kind] = dict(**row, samples=[], activity="unknown")
        if kind == "camera" or row["power"] or not row["command"] & 2:
            continue
        for i in range(2):
            sample = read(kind, "sample " + FIELDS[kind])
            check(sample.pop("sample") == i, "Wrong sample order")
            if kind == "xhci":
                check(max(sample.values()) <= 1, "Invalid USB status")
                active = sample["run"] or sample["command_running"] or not sample["halted"]
                uncertain = sample["resetting"] or sample["not_ready"]
            elif kind == "hda":
                check(1 <= sample["streams"] <= 30 and sample["running"] < 1 << sample["streams"]
                      and all(sample[k] <= 1 for k in ("link", "corb", "rirb", "position")), "Invalid HDA state")
                active = any(sample[k] for k in ("corb", "rirb", "position", "running"))
                uncertain = not sample["link"]
            else:
                masks = [sample[k] for k in FIELDS[kind].split()[2:]]
                check(sample["enabled"] <= 1 and 0 < sample["ports"] <= 255 and
                      not any(m & ~sample["ports"] for m in masks), "Invalid AHCI port mask")
                active = any(masks)
                uncertain = not sample["enabled"]
            sample["activity"] = "enabled_or_busy" if active else "unknown" if uncertain else "no_run_bits"
            engines[kind]["samples"].append(sample)
        check(next(lines, "") == f"bcm43602-engine: rid={rid} sampled=1 unmapped=1", "Missing mapping cleanup")
        states = {s["activity"] for s in engines[kind]["samples"]}
        engines[kind]["activity"] = states.pop() if len(states) == 1 else "changed"
    check(next(lines, "") == "bcm43602-engines: complete=1 camera_mmio=0 peer_writes=0"
          and next(lines, None) is None, "Incomplete or mixed engine capture")
    lines = iter([owners])
    pages = read("owners", "usb_ok usb_pages hda_ok hda_pages dma_before dma_after")
    check(pages["usb_ok"] in (0, 1) and pages["hda_ok"] in (0, 1) and
          pages["usb_pages"] + pages["hda_pages"] <= 768, "Invalid ownership record")
    check(not pages["usb_ok"] or pages["usb_pages"] >= 21, "Incomplete USB pool")
    check(not pages["hda_ok"] or pages["hda_pages"] == 189, "Incomplete HDA pool")
    if pages["usb_ok"] and pages["hda_ok"] and pages["dma_before"] == pages["dma_after"]:
        remaining = pages["dma_after"] - pages["usb_pages"] - pages["hda_pages"]
        check(remaining >= 0, "DMA tag count inconsistent")
        pages["other_tagged_pages"] = remaining
    return dict(inherited=engines, driver_pages=pages, quiescence_verified=False)


MEMORY = ("usable", "reserved", "ACPI reclaimable", "ACPI NVS", "bad memory",
          "bootloader reclaimable", "kernel/modules", "framebuffer", "reserved mapped",
          "gap", "mixed page", "unknown")
TAGS = ("free", "reserved", "general", "heap", "page table", "user", "kernel stack", "DMA", "unknown")


def decode_ssd(lines, result):
    """Compare complete aligned ranges. Never infer ownership from a reserved tag."""
    check(len(lines) == 5 and not result["translation"], "Missing SSD evidence or translation active")
    status = re.fullmatch(r"bcm43602-ssd: stable=1 wide=([01])", lines[0])
    check(status, "Unstable or invalid port 0 bases")
    ahci = result["audit"]["inherited"]["ahci"]
    check(len(ahci["samples"]) == 2 and all(row["enabled"] and row["ports"] == 1
                                          for row in ahci["samples"]), "Unexpected AHCI layout")
    pages = result["audit"]["driver_pages"]
    complete = pages["usb_ok"] and pages["hda_ok"] and "other_tagged_pages" in pages
    report = dict(address_bits=64 if status[1] == "1" else 32, ownership_verified=False)
    ranges = []
    for index, label in enumerate(("command_list", "received_fis")):
        record = re.fullmatch(rf"bcm43602-ssd: buffer={index} base=(0x[0-9a-f]+) bytes=(\d+) type=(\d+) "
                              r"begin=(0x[0-9a-f]+) end=(0x[0-9a-f]+) tag=([0-8])", lines[1+index])
        post = re.fullmatch(rf"bcm43602-ssd: buffer={index} late_tag=([0-8]) match=([012])", lines[3+index])
        check(record and post, "Missing SSD range or late ownership check")
        base, size, kind, lo, hi, tag = (int(v, 0) for v in record.groups())
        late, owner = map(int, post.groups())
        page = base & ~4095
        check(size in ((256, 4096) if index else (1024,)) and base and base % size == 0
              and base+size <= 1 << min(39, report["address_bits"]), "Invalid AHCI extent")
        check(kind < len(MEMORY) and (lo <= page and page+4096 <= hi < 1 << 64
              if kind <= 8 else lo == hi == 0), "Inconsistent memory map coverage")
        check(not owner or late == 7, "Driver page lost DMA tag")
        ranges.append((base, base+size))
        report[label] = dict(base=hex(base), end_exclusive=hex(base+size), bytes=size,
                             page=hex(page), memory=MEMORY[kind], region=[hex(lo), hex(hi)] if kind <= 8 else None,
                             early_tag=TAGS[tag], late_tag=TAGS[late],
                             allocator_exposure=kind == 0 or tag not in (1, 8) or late not in (1, 8),
                             census_match=("none" if complete else "unknown", "xHCI", "HDA")[owner])
    (a, b), (c, d) = ranges
    report["overlap"] = a < d and c < b
    report["same_page"] = a // 4096 == c // 4096
    if report["same_page"]:
        for key in ("memory", "region", "early_tag", "late_tag", "census_match"):
            check(report["command_list"][key] == report["received_fis"][key], "Conflicting SSD page records")
    return report
