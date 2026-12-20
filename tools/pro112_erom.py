"""Replay the two fenced EROM passes. No descriptor grants MMIO access."""
import json
import re
import sys
from pathlib import Path

import pro112_fence
import pro112_selector
import pro112_winswitch
from pro112_binding import require

# Pro BCMA revision observations plus ChipCommon and PCIe Gen2 from the Air.
CORES = {0x800: ("ChipCommon", None), 0x812: ("D11", 42), 0x83c: ("PCIe Gen2", None),
         0x83e: ("ARM CR4", 2), 0x81a: ("USB device", 17)}
ROW = re.compile(r"pro112-erom-data: index=([0-9]+) a=0x([0-9a-f]{16}) b=0x([0-9a-f]{16})")
HEADER = re.compile(r"pro112-erom: words=([1-9][0-9]{0,2}) loads=([1-9][0-9]{0,2}) match=1 writes=0 attach=0")


def decode(words):
    """Consume BCMA CI, port, address and extended size words in order."""
    require(0 < len(words) <= 256 and all(0 <= w < 0xffffffff for w in words), "ROM bounds")
    pos = 0

    def take():
        nonlocal pos
        require(pos < len(words), "truncated ROM")
        pos += 1
        return words[pos-1]

    def address():
        w = take()
        require((w & 7) == 5, "address descriptor")
        base = w & 0xfffff000
        if w & 8:
            base |= take() << 32
        code = (w >> 4) & 3
        size = 4096 << code
        if code == 3:
            desc = take()
            size = desc & 0xfffff000
            if desc & 8:
                size |= take() << 32
        require(size and base+size <= 1 << 64, "invalid address extent")
        return dict(kind=(w >> 6) & 3, port=(w >> 8) & 15, base=base, size=size)

    found = {}
    occupied = {0x1810a000}
    components = []
    while True:
        a = take()
        if a == 15:
            break
        b = take()
        require(len(components) < 32 and a & 15 == b & 15 == 1, "component pair")
        vendor, core, rev = a >> 20, (a >> 8) & 4095, b >> 24
        master, slave, mw, sw = [(b >> shift) & 31 for shift in (4, 9, 14, 19)]
        for _ in range(master):
            require(take() & 15 == 3, "master port")
        regions = []
        while pos < len(words) and words[pos] & 7 == 5:
            regions.append(address())
        components.append(dict(vendor=hex(vendor), core=hex(core), revision=rev, regions=regions))
        if core not in CORES:
            require(not (mw or sw) or (regions and regions[0]["kind"] == 1),
                    f"unexpected wrapped component {core:#x}")
            continue
        name, expected = CORES[core]
        require(vendor == 0x4bf and core not in found and rev and
                (expected is None or rev == expected), f"identity or duplicate {name}")
        require(slave and regions and regions[0]["kind"] == regions[0]["port"] == 0,
                f"primary region {name}")
        require({r["port"] for r in regions if r["kind"] == 0} == set(range(slave)),
                f"slave ports {name}")
        wrappers = [r for r in regions if r["kind"] >= 2]
        first = int(slave > 1)
        expected_ports = [(3, i) for i in range(mw)] + [(2, first+i) for i in range(sw)]
        require(wrappers and [(r["kind"], r["port"]) for r in wrappers] == expected_ports,
                f"wrapper count or order {name}")
        for region in [regions[0], *wrappers]:
            base = region["base"]
            start = 0x18100000 if region["kind"] else 0x18000000
            require(start <= base < start+0x20000 and region["size"] == 4096 and
                    base not in occupied, f"unexpected or shared page {name}")
            occupied.add(base)
        found[core] = dict(name=name, revision=rev, base=hex(regions[0]["base"]),
                           wrappers=[hex(r["base"]) for r in wrappers])
    require(pos == len(words) and found.keys() == CORES.keys(), "trailing words or missing core")
    for core, page in ((0x800, 0), (0x812, 1)):
        require(found[core]["base"] == hex(0x18000000+4096*page) and
                found[core]["wrappers"][0] == hex(0x18100000+4096*page), "ChipCommon/D11 layout")
    return dict(cores={hex(k): v for k, v in found.items()}, components=components)


def receipt(boot, final):
    times = pro112_fence.states(boot, final)["checked_us"]
    require(times[3]-times[2] >= 20000, "post-restore delay")

    def rows(text):
        return [s for s in text.splitlines() if s.startswith(
            ("pro112-fence", "pro112-switch", "pro112-selector", "pro112-cc:", "pro112-barmap", "pro112-erom"))]

    lines, full = rows(boot), rows(final)
    require(len(lines) >= 9 and len(full) == len(lines)+3 and full[:-3] == lines and
            full[-2] == pro112_winswitch.EXIT and lines[4] == pro112_selector.CHIP, "snapshot continuity")
    header = HEADER.fullmatch(lines[6])
    require(header, "ROM passes incomplete")
    count, loads = map(int, header.groups())
    require(count <= 256 and loads == count*2 and len(lines) == 8+(count+3)//4, "ROM counts")
    require(lines[5] == pro112_selector.CLEAN.replace("loads=2", f"loads={loads+2}") and
            lines[-1] == pro112_winswitch.ROUND_TRIP.replace("loads=0", f"loads={loads}"),
            "cleanup or selector restoration")
    words = []
    for row in lines[7:-1]:
        m = ROW.fullmatch(row)
        require(m and int(m[1]) == len(words), "missing or reordered ROM words")
        for value in (int(m[2], 16), int(m[3], 16)):
            words.extend((value & 0xffffffff, value >> 32))
    require(not any(words[count:]), "nonzero padding")
    return words[:count]


def verify(folder):
    result = pro112_fence.verify(folder)
    words = receipt((folder/"boot.log").read_text(), (folder/"exit.log").read_text())
    result["erom"] = dict(words=len(words), passes=2, **decode(words))
    result["winswitch"] = dict(saved="0x18001000", restored="0x18001000", selector_writes=2)
    result["barmap"] = dict(pages=[8, 512], frames_freed=3, invalidations=1040,
                            aliases_remaining=0, register_loads=2+len(words)*2, attach=False)
    return result


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
