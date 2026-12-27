"""Account for the disposable guest's QEMU control writes and translated traffic."""
import re

from vtd_q35_supervisor import PAGE, ordered, require

EVENTS = ("pci_cfg_write", "ioapic_mem_write", "vtd_reg_write", "vtd_inv_desc",
          "vtd_dmar_translate", "vtd_dmar_fault", "vtd_ir_remap_msi_req", "vtd_ir_remap_msi",
          "vtd_ir_enable", "vtd_dmar_enable", "vtd_reset_exit")
DEVICES = ("mch 00:00.0", "VGA 00:01.0", "virtio-blk-pci 00:05.0", "edu 00:06.0", "edu 00:07.0",
           "qemu-xhci 00:14.0", "ICH9-LPC 00:1f.0", "ich9-ahci 00:1f.2", "ICH9-SMB 00:1f.3")
DMA = re.compile(r"vtd_dmar_translate dev 00:(\w\w\.\d\d) iova (0x[0-9a-f]+) -> gpa (0x[0-9a-f]+) mask 0xfff")


def enable(args, folder, tco=False):
    events = folder/"events"
    names = EVENTS + (("tco_*", "watchdog_*") if tco else ())
    events.write_text("\n".join(names)+"\n")
    args.extend(["-trace", f"events={events},file={folder/'trace'}"])


def pci(index, offset, value):
    return f"pci_cfg_write {DEVICES[index]} @{offset:#x} <- {value:#x}"


def reg(offset, value):
    return f"vtd_reg_write addr {offset:#x} size 0x4 value {value:#x}"


def descriptors(root, selective, *, include_iec=True):
    token = 0x51494452 if selective else 0x5149444e
    status = root+3*PAGE+64*selective
    values = (0x3000010031, 0x100e2, 0x14) if selective else (0x11, 0xd2, 4)
    if not include_iec:
        values = values[:2]
    return [f"vtd_inv_desc invalidate desc type {kind} high 0x0 low {word:#x}"
            for kind, word in zip(("context-cache", "iotlb", "iec"), values)] + [
        f"vtd_inv_desc invalidate desc type wait high {status:#x} low {(token << 32)+0x65:#x}"]


def msi(n):
    address = 0xfee00010+32*n
    return [f"vtd_ir_remap_msi_req addr {address:#x} data 0x0",
            f"vtd_ir_remap_msi (addr {address:#x}, data 0x0) -> (addr 0xfee00000, data {0x4061+n:#x})"]


def addresses(log, names):
    pattern = "vtd-guest: "+" ".join(name+r"=(0x[0-9a-f]+)" for name in names.split())
    found = list(re.finditer("^"+pattern+"$", log, re.M))
    require(len(found) == 1, "missing or duplicate guest " + names)
    return [int(x, 16) for x in found[0].groups()]


def fence():
    return [pci(i, 4, 0x402 if i in (3, 4, 5, 7) else 0x403) for i in range(9)]


def timer(log, trace, inhibited):
    """Validate QEMU 10.2 ICH9 observations before ordinary DMA verification."""
    rows = trace.splitlines()
    start = fence()[0]
    require(rows.count(start) == 1, "ambiguous watchdog fence")
    prefix = rows.index(start)
    require(not any(r.startswith(("tco_", "watchdog_")) for r in rows[:prefix]), "prior watchdog use")
    rows = rows[prefix:]
    profile = [f"tco_io_read addr={a:#x} val={v:#x}" for a, v in ((8, 0), (4, 0), (6, 0), (18, 4))]
    count = "tco_io_read addr=0x0 val="
    initial = fence() + profile + [count+"0x0"]
    if inhibited:
        ordered(log, ["cold remapper verified twice", "TCO reboot inhibited, no arm or DMA grant", "result=pass"])
        require(rows == initial and "vtd-guest: ICH9 TCO armed" not in log, "exposure with reboot inhibited")
        return
    ordered(log, ["cold remapper verified twice", "ICH9 TCO armed before handoff, no refresh",
                  "adjacent root and IRTA", "storage phase 0", "distinct DMA payloads"])
    reload = "tco_timer_reload ticks=4 (2400 ms)"
    arm = initial + ["tco_io_write addr=0x0 val=0x4", reload, count+"0x3"] + profile
    end = ["tco_timer_expired timeouts_no=0 no_reboot=0/0", reload,
           "tco_timer_expired timeouts_no=1 no_reboot=0/0", "watchdog_perform_action action=2"]
    require(rows[:len(arm)] == arm and rows[-4:] == end, "incorrect watchdog arm or poweroff")
    body = rows[len(arm):-4]
    # Before the first storage master and again before the final DMA
    # request. Remove only these exact probes. Every other row is audited.
    first = pci(7, 4, 0x406)
    require(body.count(first) == 1, "missing first grant")
    at = body.index(first)
    previous = 3
    for pos in (at-5, len(body)-9):
        probe = body[pos:pos+5]
        require(pos >= 0 and probe[:4] == profile and len(probe) == 5 and
                probe[4] in [count+hex(i) for i in range(1, previous+1)], "missing or stale TCO countdown")
        previous = int(probe[4][-1])
    require(at < len(body)-9, "wrong watchdog probe order")
    clean = body[:at-5]+body[at:-9]+body[-4:]
    require(not any(r.startswith(("tco_", "watchdog_")) for r in clean), "extra watchdog activity")
    return "\n".join(fence()+clean)


def verify(log, trace, case, observed=None):
    # The initial write to the host bridge identifies the beginning of
    # the guest's nine-device stop sequence. Never resync after a mismatch.
    rows = trace.splitlines()
    first = pci(0, 4, 0x403)
    require(rows.count(first) == 1, "ambiguous PCI fence start")
    rows = rows[rows.index(first):]
    expected = fence()
    for i in range(2):
        expected += [pci(3+i, 0x44, 0xfee00010+32*i), pci(3+i, 0x48, 0), pci(3+i, 0x4c, 0)]
    old, = addresses(log, "predecessor")
    require(0 < old < 0x20000000-2*PAGE and not old % PAGE, "bad predecessor")
    expected += [reg(0x20, old+PAGE), reg(0x18, 0x40000000), reg(0xb8, old+7), reg(0x18, 0x1000000),
                 reg(0x2c, 0xa0000000), reg(0xfc, 0x90030000 if case == "storage-stale" else 0x90000003)]
    if case not in ("storage-stale", "storage-claim-loss", "storage-unreleased"):
        expected.append(reg(0xfc, 0x90030000))
    if case not in ("storage-exclusive", "storage-tail-lost", "storage-halt-tail", "storage-halt-work",
                    "storage-halt-silent"):
        require(rows == expected, "unexpected access during incomplete handoff")
        if case == "storage-halt-drain":
            require(observed and observed[0] == old, "wrong inactive tables")
        return
    root, a, b, c, d, sata, usb = addresses(log, "arena input0 output0 input1 output1 sata usb")
    maps = {"06.00": [a, b], "07.00": [c, d], "1f.02": [sata+i*PAGE for i in range(4)],
            "14.00": [usb+i*PAGE for i in range(64)]}
    pages = [old, old+PAGE] + [root+i*PAGE for i in range(21)] + sum(maps.values(), [])
    require(len(set(pages)) == len(pages) and all(0 < x < 0x20000000 and not x % PAGE for x in pages),
            "overlapping or unaligned guest pages")
    busy = case in ("storage-halt-work", "storage-halt-silent")
    if busy or case == "storage-halt-tail":
        require(observed and observed[0] == root, "wrong active tables")
        for domain, source in enumerate(("06.00", "07.00", "1f.02", "14.00"), 1):
            if domain == 1 and not busy:
                continue
            for n, page in enumerate(maps[source]):
                offset = (4+4*domain)*PAGE+8*n
                leaf = int.from_bytes(observed[1][offset:offset+8], "little")
                require(leaf & -PAGE == page, "guest allocation differs from observed leaf")
    expected += [reg(0x20, root), reg(0x18, 0x40000000), reg(0xb8, root+PAGE+7), reg(0x18, 0x1000000),
                 reg(0x90, root+2*PAGE), reg(0x18, 0x4000000), reg(0x88, 64), *descriptors(root, False),
                 reg(0x18, 0x6000000), "vtd_ir_enable enable 1", reg(0x18, 0x86000000), "vtd_dmar_enable enable 1",
                 pci(7, 4, 0x406), pci(5, 4, 0x406), pci(3, 0x42, 0x81), pci(3, 4, 0x406),
                 pci(4, 0x42, 0x81), pci(4, 4, 0x406)]
    # Permit either order for the first two independent device completions.
    suffix = msi(0)
    if not busy:
        suffix += [pci(3, 4, 0x402), pci(3, 0x42, 0x80), reg(0x88, 128), *descriptors(root, True), *msi(1)]
    controls = [row for row in rows if not row.startswith("vtd_dmar_translate ")]
    require(any(controls == expected+msi(n)+msi(1-n)+suffix for n in range(2)),
            "unexpected control write, reset, interrupt or invalidation")
    enables = {source: rows.index(pci(i, 4, 0x406)) for source, i in
               (("06.00", 3), ("07.00", 4), ("1f.02", 7), ("14.00", 5))}
    stop = len(rows) if busy else rows.index(pci(3, 4, 0x402), len(expected))
    wait = None if busy else rows.index(suffix[-3])
    traffic = {source: [] for source in maps}
    for pos, row in enumerate(rows):
        if not row.startswith("vtd_dmar_translate "):
            continue
        match = DMA.fullmatch(row)
        require(match and match[1] in maps, "unknown DMA source or format")
        source, iova, gpa = match[1], int(match[2], 16), int(match[3], 16)
        index, offset = divmod(iova-0x400000, PAGE)
        require(pos > enables[source] and 0 <= index < len(maps[source]) and
                gpa == maps[source][index]+offset, "DMA outside active private mapping")
        traffic[source].append((index, pos))
    for n, source in enumerate(("06.00", "07.00")):
        transfers = traffic[source]
        require([i for i, _ in transfers] == [0, 1]*(1 if busy and n else 2), "missing or extra endpoint DMA")
        require(transfers[1][1] < rows.index(msi(n)[0]) < stop, "late DMA or early interrupt")
    last = traffic["06.00"]
    require(max(rows.index(msi(n)[1]) for n in (0, 1)) < last[2][1] < last[3][1] <
            rows.index(msi(0)[0], last[3][1]) < stop, "missing final work or wrong interrupt order")
    if busy:
        require(traffic["14.00"] and traffic["1f.02"], "missing pre-stall storage traffic")
        return
    peer = traffic["07.00"]
    require(stop < peer[2][1] < wait < peer[3][1] < rows.index(msi(1)[0], wait),
            "peer completion did not span retirement")
    for source in ("14.00", "1f.02"):
        positions = [p for _, p in traffic[source]]
        require(any(p < stop for p in positions) and any(stop < p < wait for p in positions),
                "missing storage traffic before invalidation")
        if case != "storage-halt-tail":
            require(any(p > wait for p in positions), "missing storage traffic after invalidation")


def challenge(log, trace):
    """Replay mutations only. The VM and original evidence stay unchanged."""
    start = trace.index(pci(0, 4, 0x403))
    events = trace[start:].splitlines()
    tail = events.index(reg(0x88, 128))
    dma = next(line for line in events if line.startswith("vtd_dmar_translate dev 00:06.00 "))
    changed = dma.replace("iova 0x400000", "iova 0x401000")
    partial = trace.replace(reg(0xfc, 0x90030000), reg(0xfc, 0x90010000))
    cases = [partial, trace.replace(dma, changed), trace.replace(msi(0)[1], msi(1)[1]),
             trace.replace("low 0x100e2", "low 0x100a2"), trace.replace("vtd_ir_enable enable 1\n", ""),
             "\n".join(events[:tail])]
    for pulse in ([pci(3, 4, 0x406), pci(3, 4, 0x402)], [pci(3, 0x42, 0x81), pci(3, 0x42, 0x80)],
                  [reg(0x18, 0x6000000), reg(0x18, 0x86000000)], [dma], msi(0)):
        cases.append("\n".join(events[:tail]+pulse+events[tail:]))
    for i, bad in enumerate(cases):
        try:
            verify(log, bad, "storage-exclusive")
        except RuntimeError:
            continue
        raise RuntimeError(f"accepted changed trace {i}")
    print("PASS", len(cases), "altered hardware traces refused")


def fault_page(log, trace, read):
    """Compare the guest's single FRCD against both independent QEMU accesses."""
    root, *frames = addresses(log, "arena input0 output0 input1 output1")
    base = 0xc1019000 if read else 0x400000
    require(len(set(frames)) == 4 and all(0 < f < 0x20000000 and not f % PAGE and
            f not in (base, base+PAGE) and not root <= f < root+21*PAGE for f in frames),
            "aliased DMA backing")

    def translation(index):
        source = 6+index//2
        page = base+(index % 2)*PAGE
        return f"vtd_dmar_translate dev 00:0{source}.00 iova {page:#x} -> gpa {frames[index]:#x} mask 0xfff"

    page = base if read else base+PAGE
    # QEMU splits one eight-byte transfer. The primary record can only
    # describe the page. Never derive the request offsets from that record.
    expected = [reg(0x20, root), reg(0x88, 64), *descriptors(root, False),
                *(translation(i) for i in (0, 2, 1, 3))]
    if not read:
        expected.append(translation(0))
    expected.extend([reg(0x88, 112), *descriptors(root, True, include_iec=False)])
    for offset in (8, 12):
        expected.append(f"vtd_dmar_fault sid 0x30 fault 2 addr {page+offset:#x} write {int(not read)}")
    expected.extend([translation(2), translation(3)])
    prefixes = ("vtd_dmar_translate", "vtd_dmar_fault", "vtd_inv_desc",
                "vtd_reg_write addr 0x20 ", "vtd_reg_write addr 0x88 ")
    require([s for s in trace.splitlines() if s.startswith(prefixes)] == expected,
            "unexpected DMA mapping, invalidation or fault sequence")
    prefix = "vtd-guest: primary fault "
    receipt = f"{prefix}source=0x0000000000000030 read={int(read)} page={page:#018x} reason=2"
    require([s for s in log.splitlines() if s.startswith(prefix)] == [receipt],
            "missing, ambiguous or mismatched guest primary fault")


def challenge_fault(log, trace, read):
    """Negative controls on copies of the actual guest and QEMU evidence."""
    receipt = next(s for s in log.splitlines() if s.startswith("vtd-guest: primary fault "))
    first, second = [s for s in trace.splitlines() if s.startswith("vtd_dmar_fault")]
    page = int(receipt.split("page=")[1].split()[0], 16)
    altered = [receipt.replace("0030 ", "0038 "), receipt.replace(f"read={int(read)}", f"read={int(not read)}"),
               receipt.replace(f"{page:#018x}", f"{page | 1 << 63:#018x}"), receipt+"\n"+receipt]
    tests = [(log.replace(receipt, bad), trace) for bad in altered]
    for bad in ("", second, first.replace("sid 0x30", "sid 0x38"),
                first.replace(f"{page+8:#x}", f"{page+4:#x}"), first+"\n"+first):
        tests.append((log, trace.replace(first, bad)))
    tests.append((log, trace.replace("low 0x100e2", "low 0x100a2")))
    for i, (guest, events) in enumerate(tests):
        try:
            fault_page(guest, events, read)
        except RuntimeError:
            continue
        raise RuntimeError(f"accepted altered fault evidence {i}")
    print("PASS", len(tests), "altered fault observations refused")
