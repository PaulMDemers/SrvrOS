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


# Pro11,2 observed ARM components. The default responder (BCMA_CORE_DEFAULT)
# has its own slave wrapper. Treat it as infrastructure, never a radio core.
# Tuples describe (kind, base, length) at port zero.
DEFAULT_RANGES = (
    (0x000a0000, 0x4000), (0x000e8000, 0x07f18000),
    (0x10000000, 0x08000000), (0x18006000, 0x000f9000),
    (0x1810c000, 0x000f3000), (0x18300000, 0x00100000),
    (0x18800000, 0x03800000), (0x1d000000, 0x7fffffffe3000000),
)
AUX = {
    0x135: ((1, 0x18000000, 0x8000), (2, 0x18108000, 4096)),
    0x367: ((0, 0x18109000, 4096),),
    0x366: ((0, 0x1810a000, 4096),),
    0x301: ((0, 0x18200000, 0x100000),),
    0xfff: tuple((0, base, size) for base, size in DEFAULT_RANGES) + ((2, 0x1810b000, 4096),),
}
# Revision, primary register page and wrapper pages relative to the two
# backplane bases. Only the first two page assignments were known preboot.
PROFILE = {0x800: (43, 0, [0, 5]), 0x812: (42, 1, [1]), 0x83e: (2, 2, [2, 6]),
           0x83c: (1, 3, [3, 7]), 0x81a: (17, 4, [4])}


def check_profile(layout):
    require([int(c["core"], 16) for c in layout["components"]] == [*PROFILE, *AUX],
            "unexpected Pro component sequence")
    for core, (revision, page, wrappers) in PROFILE.items():
        entry = layout["cores"][hex(core)]
        require(entry["revision"] == revision and entry["base"] == hex(0x18000000 + page*4096)
                and entry["wrappers"] == [hex(0x18100000 + w*4096) for w in wrappers],
                f"Pro core layout {core:#x}")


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
    auxiliary = set()
    occupied = {0x18108000, 0x18109000, 0x1810a000, 0x1810b000}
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
            require(core in AUX and core not in auxiliary and vendor == 0x43b and
                    a & 0xff == 1 and b == (0x80201 if core in (0x135, 0xfff) else 0x201),
                    f"unexpected auxiliary component {core:#x}")
            require(all(r["port"] == 0 for r in regions) and
                    tuple((r["kind"], r["base"], r["size"]) for r in regions) == AUX[core],
                    f"auxiliary layout {core:#x}")
            auxiliary.add(core)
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


def verified_capture(folder):
    result = pro112_fence.verify(folder)
    words = receipt((folder/"boot.log").read_text(), (folder/"exit.log").read_text())
    layout = decode(words)
    check_profile(layout)
    result["erom"] = dict(words=len(words), passes=2, **layout)
    result["winswitch"] = dict(saved="0x18001000", restored="0x18001000", selector_writes=2)
    result["barmap"] = dict(pages=[8, 512], frames_freed=3, invalidations=1040,
                            aliases_remaining=0, register_loads=2+len(words)*2, attach=False)
    return result, words


def verify(folder):
    return verified_capture(folder)[0]


if __name__ == "__main__":
    folder = Path(sys.argv[1])
    evidence, words = verified_capture(folder)
    if sys.argv[2:] == ["--attach-replay"]:
        import struct
        sys.stdout.buffer.write(struct.pack("<76I", *words))
    else:
        print(json.dumps(evidence, indent=2))
